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
#include "editor/data/editor_data_table_sources.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/button.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"

static String _data_table_actions_lf(const String &p_text) {
	return p_text.replace("\r\n", "\n");
}

Variant DataTableActions::_pack(const Variant &p_snapshot) {
	// A text costs 4 bytes per character as String, about 1 as UTF-8.
	return p_snapshot.get_type() == Variant::STRING ? Variant(String(p_snapshot).to_utf8_buffer()) : p_snapshot;
}

void DataTableActions::_restore(const Ref<EditorDataTable> &p_table, const Variant &p_snapshot) {
	if (p_snapshot.get_type() == Variant::PACKED_BYTE_ARRAY) {
		const PackedByteArray bytes = p_snapshot;
		p_table->restore_undo_snapshot(String::utf8(reinterpret_cast<const char *>(bytes.ptr()), bytes.size()));
		return;
	}
	p_table->restore_undo_snapshot(p_snapshot);
}

void DataTableActions::_set_cells(const Ref<EditorDataTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_values[i].get_type() == Variant::NIL) {
			p_table->erase_cell(p_rows[i], p_columns[i]);
		} else {
			p_table->set_cell(p_rows[i], p_columns[i], p_values[i]);
		}
	}
}

void DataTableActions::_insert_rows(const Ref<EditorDataTable> &p_table, const PackedInt32Array &p_rows, const Array &p_values) {
	// Ascending: each row goes back to its place. Catalog keys are appended, then moved back.
	LocalizationCatalogDataTable *catalog_table = Object::cast_to<LocalizationCatalogDataTable>(p_table.ptr());
	for (int i = 0; i < p_rows.size(); i++) {
		if (appends_rows_only(p_table)) {
			const int keys = catalog_table ? catalog_table->get_key_count() : 0;
			p_table->add_row(p_values[i]);
			if (catalog_table && catalog_table->get_key_count() > keys) {
				catalog_table->move_key_row(keys, MIN(int(p_rows[i]), keys));
			}
		} else {
			p_table->insert_row(p_rows[i], p_values[i]);
		}
	}
}

void DataTableActions::_remove_rows(const Ref<EditorDataTable> &p_table, const PackedInt32Array &p_rows) {
	// Descending: the rows before a removed row keep their index.
	for (int i = p_rows.size() - 1; i >= 0; i--) {
		p_table->remove_rows(p_rows[i], 1);
	}
}

void DataTableActions::_add_column(const Ref<EditorDataTable> &p_table, const StringName &p_name, int p_type, int p_at, const Array &p_values) {
	p_table->add_column(p_name, Variant::Type(p_type), p_at);
	for (int row = 0; row < p_values.size() && row < p_table->get_row_count(); row++) {
		if (p_values[row].get_type() != Variant::NIL) {
			p_table->set_cell(row, p_at, p_values[row]);
		}
	}
}

void DataTableActions::_remove_column(const Ref<EditorDataTable> &p_table, int p_column) {
	p_table->remove_column(p_column);
}

void DataTableActions::_rename_column(const Ref<EditorDataTable> &p_table, int p_column, const StringName &p_name) {
	p_table->rename_column(p_column, p_name);
}

void DataTableActions::_retype_column(const Ref<EditorDataTable> &p_table, int p_column, int p_type) {
	p_table->set_column_type(p_column, Variant::Type(p_type));
}

void DataTableActions::run(int p_history_id, const String &p_name, const Ref<EditorDataTable> &p_table, const Callable &p_do, const Callable &p_undo) {
	ERR_FAIL_COND(p_table.is_null());
	const Variant before = p_table->get_undo_snapshot();
	p_do.call();
	// Each file has its own history: undo in a dock never undoes an edit of another file or of the scene.
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL(history);
		history->create_action(p_name);
	}
	// The bound Ref keeps the table alive while the history refers to it.
	if (before.get_type() != Variant::NIL) {
		history->add_do_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(p_table->get_undo_snapshot())));
		history->add_undo_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(before)));
	} else {
		history->add_do_method(p_do);
		history->add_undo_method(p_undo);
	}
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
}

Array DataTableActions::_get_column_values(const Ref<EditorDataTable> &p_table, int p_column) {
	Array values;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		values.push_back(p_table->has_cell(row, p_column) ? p_table->get_cell(row, p_column) : Variant());
	}
	return values;
}

bool DataTableActions::appends_rows_only(const Ref<EditorDataTable> &p_table) {
	const StringName kind = p_table->get_location().kind;
	return kind == SNAME("catalog") || kind == SNAME("sqlite");
}

void DataTableActions::set_cells(int p_history_id, const Ref<EditorDataTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	ERR_FAIL_COND(p_table.is_null() || p_rows.size() != p_columns.size() || p_rows.size() != p_values.size());
	Array old_values;
	for (int i = 0; i < p_rows.size(); i++) {
		old_values.push_back(p_table->has_cell(p_rows[i], p_columns[i]) ? p_table->get_cell(p_rows[i], p_columns[i]) : Variant());
	}
	const String action = p_name.is_empty() ? (p_rows.size() == 1 ? TTR("Set Cell") : TTR("Paste Cells")) : p_name;
	run(p_history_id, action, p_table, callable_mp_static(&DataTableActions::_set_cells).bind(p_table, p_rows, p_columns, p_values), callable_mp_static(&DataTableActions::_set_cells).bind(p_table, p_rows, p_columns, old_values));
}

int DataTableActions::insert_row(int p_history_id, const Ref<EditorDataTable> &p_table, int p_row) {
	ERR_FAIL_COND_V(p_table.is_null(), -1);
	const int row = appends_rows_only(p_table) ? p_table->get_row_count() : CLAMP(p_row, 0, p_table->get_row_count());
	const PackedInt32Array rows = { row };
	Array values;
	values.push_back(Dictionary());
	run(p_history_id, TTR("Insert Row"), p_table, callable_mp_static(&DataTableActions::_insert_rows).bind(p_table, rows, values), callable_mp_static(&DataTableActions::_remove_rows).bind(p_table, rows));
	return row;
}

void DataTableActions::remove_rows(int p_history_id, const Ref<EditorDataTable> &p_table, const PackedInt32Array &p_rows) {
	ERR_FAIL_COND(p_table.is_null());
	PackedInt32Array rows;
	for (int row : p_rows) {
		if (row >= 0 && row < p_table->get_row_count() && !rows.has(row)) {
			rows.push_back(row);
		}
	}
	if (rows.is_empty()) {
		return;
	}
	rows.sort();
	Array values;
	for (int row : rows) {
		values.push_back(p_table->get_row(row));
	}
	run(p_history_id, rows.size() == 1 ? TTR("Remove Row") : TTR("Remove Rows"), p_table, callable_mp_static(&DataTableActions::_remove_rows).bind(p_table, rows), callable_mp_static(&DataTableActions::_insert_rows).bind(p_table, rows, values));
}

void DataTableActions::add_column(int p_history_id, const Ref<EditorDataTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND(p_table.is_null() || p_name.is_empty());
	const int at = p_at < 0 ? p_table->get_column_count() : MIN(p_at, p_table->get_column_count());
	run(p_history_id, TTR("Add Column"), p_table, callable_mp_static(&DataTableActions::_add_column).bind(p_table, p_name, int(p_type), at, Array()), callable_mp_static(&DataTableActions::_remove_column).bind(p_table, at));
}

void DataTableActions::remove_column(int p_history_id, const Ref<EditorDataTable> &p_table, int p_column) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	const Array values = _get_column_values(p_table, p_column);
	run(p_history_id, TTR("Remove Column"), p_table, callable_mp_static(&DataTableActions::_remove_column).bind(p_table, p_column), callable_mp_static(&DataTableActions::_add_column).bind(p_table, p_table->get_column_name(p_column), int(p_table->get_column_type(p_column)), p_column, values));
}

void DataTableActions::rename_column(int p_history_id, const Ref<EditorDataTable> &p_table, int p_column, const StringName &p_name) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_name.is_empty() || p_name == p_table->get_column_name(p_column)) {
		return;
	}
	run(p_history_id, TTR("Rename Column"), p_table, callable_mp_static(&DataTableActions::_rename_column).bind(p_table, p_column, p_name), callable_mp_static(&DataTableActions::_rename_column).bind(p_table, p_column, p_table->get_column_name(p_column)));
}

void DataTableActions::retype_column(int p_history_id, const Ref<EditorDataTable> &p_table, int p_column, Variant::Type p_type) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_type == p_table->get_column_type(p_column)) {
		return;
	}
	run(p_history_id, TTR("Change Column Type"), p_table, callable_mp_static(&DataTableActions::_retype_column).bind(p_table, p_column, int(p_type)), callable_mp_static(&DataTableActions::_retype_column).bind(p_table, p_column, int(p_table->get_column_type(p_column))));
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

Button *DataTableActions::make_tool_button(const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	button->set_tooltip_text(p_tooltip);
	return button;
}
