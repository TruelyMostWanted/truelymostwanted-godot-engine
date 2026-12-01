/**************************************************************************/
/*  data_table_actions.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "data_table_actions.h"

#include "core/io/json.h"
#include "core/io/text_data_format.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_file_table.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"

static String _data_table_actions_lf(const String &p_text) {
	return p_text.replace("\r\n", "\n");
}

Variant DataTableActions::_pack(const Variant &p_snapshot) {
	// A text costs 4 bytes per character as String, about 1 as UTF-8.
	return p_snapshot.get_type() == Variant::STRING ? Variant(String(p_snapshot).to_utf8_buffer()) : p_snapshot;
}

void DataTableActions::_restore(const Ref<DataFileTable> &p_table, const Variant &p_snapshot) {
	if (p_snapshot.get_type() == Variant::PACKED_BYTE_ARRAY) {
		const PackedByteArray bytes = p_snapshot;
		p_table->restore_undo_snapshot(String::utf8(reinterpret_cast<const char *>(bytes.ptr()), bytes.size()));
		return;
	}
	p_table->restore_undo_snapshot(p_snapshot);
}

void DataTableActions::_apply(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation) {
	p_table->get_table()->apply_operation(p_operation);
	p_table->flush();
}

void DataTableActions::_revert(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const PackedInt32Array &p_origin) {
	p_table->get_table()->revert_operation(p_operation);
	const LocalVector<int32_t> &rows = p_operation->get_rows();
	for (int i = 0; i < p_origin.size() && i < (int)rows.size(); i++) {
		p_table->set_row_origin(rows[i], p_origin[i]);
	}
	p_table->flush();
}

UndoRedo *DataTableActions::_get_history(int p_history_id) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (!undo_redo) {
		return test_undo_redo;
	}
	return undo_redo->has_history(p_history_id) ? undo_redo->get_history_undo_redo(p_history_id) : nullptr;
}

bool DataTableActions::_merge(int p_history_id, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation) {
	LastCell *last = last_cells.getptr(p_history_id);
	const UndoRedo *history = _get_history(p_history_id);
	if (!last || !history || last->table != p_table->get_instance_id() || history->get_version() != last->version || !last->operation->is_applied()) {
		return false;
	}
	// A saved step stays as it was saved: the edit after a save is a step of its own.
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && !undo_redo->is_history_unsaved(p_history_id)) {
		return false;
	}
	if (!last->operation->merge(p_operation)) {
		return false;
	}
	// The merged step keeps its first old value; the table gets the new value now.
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		return false;
	}
	p_table->flush();
	return true;
}

int DataTableActions::acquire_history(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND_V(p_resource.is_null(), create_history_id());
	const uint64_t key = p_resource->get_instance_id();
	SharedHistory *history = shared_histories.getptr(key);
	if (!history) {
		history = &shared_histories.insert(key, SharedHistory{ create_history_id(), 0 })->value;
	}
	history->users++;
	return history->id;
}

bool DataTableActions::release_history(int p_history_id) {
	for (KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			if (--kv.value.users > 0) {
				return false;
			}
			shared_histories.erase(kv.key);
			last_cells.erase(p_history_id);
			return true;
		}
	}
	return true;
}

int DataTableActions::get_history_users(int p_history_id) {
	for (const KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			return kv.value.users;
		}
	}
	return 0;
}

String DataTableActions::step_history(int p_history_id, bool p_redo) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		history = undo_redo->has_history(p_history_id) ? undo_redo->get_history_undo_redo(p_history_id) : nullptr;
	}
	if (!history || (p_redo ? !history->has_redo() : !history->has_undo())) {
		return String();
	}
	const String action = p_redo ? history->get_action_name(history->get_current_action() + 1) : history->get_current_action_name();
	bool done = false;
	if (undo_redo) {
		done = p_redo ? undo_redo->redo_history(p_history_id) : undo_redo->undo_history(p_history_id);
	} else {
		done = p_redo ? history->redo() : history->undo();
	}
	return done ? action : String();
}

bool DataTableActions::run(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Callable &p_do, const Callable &p_undo) {
	ERR_FAIL_COND_V(p_table.is_null(), false);
	const Variant before = p_table->get_undo_snapshot();
	p_do.call();
	p_table->flush();
	const Variant after = before.get_type() != Variant::NIL ? p_table->get_undo_snapshot() : Variant();
	if (before.get_type() != Variant::NIL && after == before) {
		return false; // Nothing changed: no action in the history.
	}
	// Each file has its own history: undo in a dock never undoes an edit of another file or of the scene.
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	// The bound Ref keeps the table alive while the history refers to it.
	if (before.get_type() != Variant::NIL) {
		history->add_do_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(after)));
		history->add_undo_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(before)));
	} else {
		history->add_do_method(callable_mp_static(&DataTableActions::_call).bind(p_table, p_do));
		history->add_undo_method(callable_mp_static(&DataTableActions::_call).bind(p_table, p_undo));
	}
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	return true;
}

void DataTableActions::_call(const Ref<DataFileTable> &p_table, const Callable &p_callable) {
	p_callable.call();
	p_table->flush();
}

bool DataTableActions::apply(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation) {
	ERR_FAIL_COND_V(p_table.is_null() || p_operation.is_null(), false);
	// Removed rows keep their origin in the action, next to the operation (the operation knows no origin).
	PackedInt32Array origin;
	if (p_operation->get_kind() == DataOperation::KIND_ROWS && p_operation->is_removal()) {
		for (int row : p_operation->get_rows()) {
			origin.push_back(p_table->get_row_origin(row));
		}
	}
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		return false;
	}
	p_table->flush();
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	// The bound Refs keep the table and the operation alive while the history refers to them.
	history->add_do_method(callable_mp_static(&DataTableActions::_apply).bind(p_table, p_operation));
	history->add_undo_method(callable_mp_static(&DataTableActions::_revert).bind(p_table, p_operation, origin));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	if (p_operation->get_kind() == DataOperation::KIND_CELLS && p_operation->get_rows().size() == 1) {
		last_cells[p_history_id] = LastCell{ p_operation, p_table->get_instance_id(), history->get_version() };
	} else {
		last_cells.erase(p_history_id);
	}
	return true;
}

bool DataTableActions::set_cells(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	ERR_FAIL_COND_V(p_table.is_null() || p_rows.size() != p_columns.size() || p_rows.size() != p_values.size(), false);
	// Only the cells whose value (or type) changes.
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	for (int i = 0; i < p_rows.size(); i++) {
		const Variant old_value = p_table->has_cell(p_rows[i], p_columns[i]) ? p_table->get_cell(p_rows[i], p_columns[i]) : Variant();
		if (old_value.get_type() != p_values[i].get_type() || old_value != p_values[i]) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (rows.is_empty()) {
		return false;
	}
	const Ref<DataOperation> operation = DataOperation::set_cells(rows, columns, values);
	if (rows.size() == 1 && _merge(p_history_id, p_table, operation)) {
		return true;
	}
	const String action = p_name.is_empty() ? (rows.size() == 1 ? TTR("Set Cell") : TTR("Paste Cells")) : p_name;
	return apply(p_history_id, action, p_table, operation);
}

int DataTableActions::insert_row(int p_history_id, const Ref<DataFileTable> &p_table, int p_row) {
	ERR_FAIL_COND_V(p_table.is_null(), -1);
	const int row = CLAMP(p_row, 0, p_table->get_row_count());
	TypedArray<Dictionary> rows;
	rows.push_back(Dictionary());
	apply(p_history_id, TTR("Insert Row"), p_table, DataOperation::insert_rows(row, rows));
	return row;
}

void DataTableActions::remove_rows(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows) {
	ERR_FAIL_COND(p_table.is_null());
	PackedInt32Array rows;
	for (int row : p_rows) {
		if (row >= 0 && row < p_table->get_row_count()) {
			rows.push_back(row);
		}
	}
	if (rows.is_empty()) {
		return;
	}
	const Ref<DataOperation> operation = DataOperation::remove_rows(rows);
	apply(p_history_id, operation->get_rows().size() == 1 ? TTR("Remove Row") : TTR("Remove Rows"), p_table, operation);
}

void DataTableActions::add_column(int p_history_id, const Ref<DataFileTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND(p_table.is_null() || p_name.is_empty());
	const int at = p_at < 0 ? p_table->get_column_count() : MIN(p_at, p_table->get_column_count());
	apply(p_history_id, TTR("Add Column"), p_table, DataOperation::insert_column(p_name, p_type, at));
}

void DataTableActions::remove_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	apply(p_history_id, TTR("Remove Column"), p_table, DataOperation::remove_column(p_column));
}

void DataTableActions::rename_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, const StringName &p_name) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_name.is_empty() || p_name == p_table->get_column_name(p_column)) {
		return;
	}
	apply(p_history_id, TTR("Rename Column"), p_table, DataOperation::rename_column(p_column, p_name));
}

void DataTableActions::retype_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, Variant::Type p_type) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_type == p_table->get_column_type(p_column)) {
		return;
	}
	apply(p_history_id, TTR("Change Column Type"), p_table, DataOperation::set_column_type(p_column, p_type));
}

String DataTableActions::get_text(const Resource *p_resource) {
	if (const JSON *json = Object::cast_to<JSON>(p_resource)) {
		const String text = json->get_parsed_text();
		// Full precision: numbers the edit did not touch keep their value.
		return text.is_empty() ? JSON::stringify(json->get_data(), "\t", false, true) : text;
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource)) {
		const String text = format->get_parsed_text();
		return text.is_empty() ? format->encode_to_text() : text;
	}
	return String();
}

TextEditorBase *DataTableActions::get_text_editor(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || !ScriptEditor::get_singleton()) {
		return nullptr;
	}
	return Object::cast_to<TextEditorBase>(ScriptEditor::get_singleton()->get_script_container()->get_resource_editor(p_resource));
}

String DataTableActions::take_over_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	JSON *json = Object::cast_to<JSON>(p_resource.ptr());
	TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource.ptr());
	if (text_edit && text_edit->get_text() != _data_table_actions_lf(get_text(p_resource.ptr()))) {
		if (json) {
			json->parse(text_edit->get_text(), true);
			json->emit_changed(); // JSON.parse() emits no `changed`: the table rebuilds with it.
		} else if (format) {
			format->parse(text_edit->get_text(), true); // Emits `changed`.
		}
	}
	if (json) {
		return json->get_error_message();
	}
	return format ? format->get_error_message() : String();
}

void DataTableActions::push_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	// Reloading the same text would parse it again and emit `changed`: only a different text is pushed.
	if (text_edit && text_edit->get_text() != _data_table_actions_lf(get_text(p_resource.ptr()))) {
		text_editor->reload_text();
	}
}

void DataTableActions::style_toolbar(DataTableContainer *p_container, const Control *p_theme_owner) {
	struct ToolbarButton {
		Button *button;
		const char *icon;
		String tooltip;
	};
	const ToolbarButton buttons[] = {
		{ p_container->get_add_button(), "Add", TTR("Add a row after the selected one (Insert).") },
		{ p_container->get_remove_button(), "Remove", TTR("Remove the selected rows (Delete).") },
		{ p_container->get_undo_button(), "RotateLeft", vformat(TTR("Undo (%s)."), ED_GET_SHORTCUT("ui_undo")->get_as_text()) },
		{ p_container->get_redo_button(), "RotateRight", vformat(TTR("Redo (%s)."), ED_GET_SHORTCUT("ui_redo")->get_as_text()) },
	};
	for (const ToolbarButton &entry : buttons) {
		entry.button->set_theme_type_variation(SceneStringName(FlatButton));
		entry.button->set_button_icon(p_theme_owner->get_editor_theme_icon(entry.icon));
		entry.button->set_text(String());
		entry.button->set_tooltip_text(entry.tooltip);
	}
}

Button *DataTableActions::make_tool_button(const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	button->set_tooltip_text(p_tooltip);
	return button;
}
