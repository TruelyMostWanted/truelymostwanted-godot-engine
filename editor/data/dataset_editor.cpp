/**************************************************************************/
/*  dataset_editor.cpp                                                    */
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

#include "dataset_editor.h"

#include "core/input/input_event.h"
#include "core/io/csv_format.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/text_data_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/script/data_schema_lookup.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "servers/display/display_server.h"

Vector<EditorDataTable::Location> DatasetEditor::_find_tables(const Ref<Resource> &p_resource) {
	// Catalogs open in the Localization Table, databases in the Database dock.
	Vector<EditorDataTable::Location> found;
	for (const EditorDataTable::Location &location : EditorDataTable::find_tables(p_resource)) {
		if (location.kind != SNAME("catalog") && location.kind != SNAME("sqlite")) {
			found.push_back(location);
		}
	}
	return found;
}

String DatasetEditor::_get_error(const Resource *p_resource) {
	if (const JSON *json = Object::cast_to<JSON>(p_resource)) {
		return json->get_error_message();
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource)) {
		return format->get_error_message();
	}
	return String();
}

bool DatasetEditor::can_edit(const Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && !_find_tables(Ref<Resource>(const_cast<Resource *>(resource))).is_empty();
}

bool DatasetEditor::can_open_automatically(const Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && EditorDataTable::can_open_automatically(Ref<Resource>(const_cast<Resource *>(resource)));
}

DatasetEditor::OpenFile *DatasetEditor::_get_current_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

Ref<EditorDataTable> DatasetEditor::_get_table() const {
	return current >= 0 && current < (int)open_files.size() ? open_files[current].table : Ref<EditorDataTable>();
}

bool DatasetEditor::_is_unsaved(const OpenFile &p_file) const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return undo_redo->has_history(p_file.history_id) && undo_redo->is_history_unsaved(p_file.history_id);
}

bool DatasetEditor::_can_edit() {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null() || file->table->get_location().kind == SNAME("csv_reader")) {
		return false;
	}
	// Text typed in the Script tab since its last idle parse comes first, so the edit works on the current text.
	const String error = DataTableActions::take_over_text(file->resource);
	if (!error.is_empty()) {
		message = vformat(TTR("Fix the text first: %s"), error);
		_update_status();
		return false;
	}
	return true;
}

void DatasetEditor::_open_table(OpenFile &p_file, const EditorDataTable::Location &p_location) {
	if (p_file.table.is_valid()) {
		p_file.table->disconnect_changed(callable_mp(this, &DatasetEditor::_queue_update));
	}
	p_file.table = EditorDataTable::create_for(p_file.resource, p_location);
	if (p_file.table.is_null()) {
		return;
	}
	if (p_file.schema.is_valid()) {
		p_file.table->set_hint_schema(p_file.schema);
	}
	p_file.table->connect_changed(callable_mp(this, &DatasetEditor::_queue_update));
}

void DatasetEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file->table;
	if (p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return; // The text taken over has fewer rows or columns.
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		message = TTR("This cell is read-only.");
		_update_status();
		return;
	}
	DataTableActions::set_cells(file->history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value });
}

void DatasetEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file->table;
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_rows[i] < table->get_row_count() && p_columns[i] < table->get_column_count() && !table->is_cell_read_only(p_rows[i], p_columns[i])) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (!rows.is_empty()) {
		DataTableActions::set_cells(file->history_id, table, rows, columns, values, TTR("Paste Cells"));
	}
}

void DatasetEditor::_row_add_requested(int p_row) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const int row = DataTableActions::insert_row(file->history_id, file->table, p_row);
	if (row >= 0 && row < file->table->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void DatasetEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit()) {
		OpenFile *file = _get_current_file();
		DataTableActions::remove_rows(file->history_id, file->table, p_rows);
	}
}

void DatasetEditor::_add_row() {
	const Ref<EditorDataTable> table = _get_table();
	if (table.is_valid()) {
		const Vector2i cell = grid->get_selected_cell();
		_row_add_requested(cell.y >= 0 ? cell.y + 1 : table->get_row_count());
	}
}

void DatasetEditor::_remove_rows() {
	const PackedInt32Array rows = grid->get_selected_rows();
	if (rows.is_empty()) {
		message = TTR("Select the rows to remove first.");
		_update_status();
		return;
	}
	_rows_removal_requested(rows);
}

void DatasetEditor::_column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button) {
	const Ref<EditorDataTable> table = _get_table();
	if (p_mouse_button != (int)MouseButton::RIGHT || table.is_null() || !grid->is_editable()) {
		return;
	}
	menu_column = p_column;
	const bool read_only = p_column < 0 || table->is_column_read_only(p_column);
	for (int id : { COLUMN_RENAME, COLUMN_REMOVE }) {
		column_menu->set_item_disabled(column_menu->get_item_index(id), read_only);
	}
	column_menu->set_item_disabled(column_menu->get_item_index(COLUMN_TYPE_FIRST), read_only);
	column_menu->set_position(grid->get_screen_position() + p_position);
	column_menu->reset_size();
	column_menu->popup();
}

void DatasetEditor::_column_menu_id_pressed(int p_id) {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null()) {
		return;
	}
	switch (p_id) {
		case COLUMN_INSERT_LEFT:
		case COLUMN_INSERT_RIGHT:
		case COLUMN_RENAME: {
			renaming_column = p_id == COLUMN_RENAME;
			if (p_id == COLUMN_INSERT_RIGHT) {
				menu_column++;
			}
			column_dialog->set_title(renaming_column ? TTR("Rename Column") : TTR("Insert Column"));
			column_name_edit->set_text(renaming_column ? String(file->table->get_column_name(menu_column)) : String());
			column_dialog->popup_centered(Size2(320, 0) * EDSCALE);
			column_name_edit->select_all();
			column_name_edit->grab_focus();
		} break;
		case COLUMN_REMOVE: {
			if (_can_edit()) {
				DataTableActions::remove_column(file->history_id, file->table, menu_column);
			}
		} break;
		default: {
			if (p_id > COLUMN_TYPE_FIRST && _can_edit()) {
				DataTableActions::retype_column(file->history_id, file->table, menu_column, Variant::Type(p_id - COLUMN_TYPE_FIRST - 1));
			}
		} break;
	}
}

void DatasetEditor::_column_dialog_confirmed() {
	const String column_name = column_name_edit->get_text().strip_edges();
	if (column_name.is_empty() || !_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file->table;
	if (table->find_column(column_name) >= 0) {
		message = vformat(TTR("The table has a column \"%s\" already."), column_name);
		_update_status();
		return;
	}
	if (renaming_column) {
		DataTableActions::rename_column(file->history_id, table, menu_column, column_name);
		return;
	}
	// CSV cells and XML attributes are text; the other formats take any value.
	const StringName kind = table->get_location().kind;
	const Variant::Type type = kind == SNAME("csv") || kind == SNAME("elements") ? Variant::STRING : Variant::NIL;
	DataTableActions::add_column(file->history_id, table, column_name, type, menu_column);
}

void DatasetEditor::_undo_redo(bool p_redo) {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (!undo_redo->has_history(file->history_id)) {
		return;
	}
	UndoRedo *history = undo_redo->get_history_undo_redo(file->history_id);
	const String action = p_redo ? (history->has_redo() ? history->get_action_name(history->get_current_action() + 1) : String()) : history->get_current_action_name();
	if (p_redo ? undo_redo->redo_history(file->history_id) : undo_redo->undo_history(file->history_id)) {
		message = vformat(p_redo ? TTR("Redo: %s") : TTR("Undo: %s"), action);
	}
	_queue_update();
}

void DatasetEditor::_save() {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	// A pending validation would replace the message of the save.
	if (!validate_timer->is_stopped()) {
		validate_timer->stop();
		_validate();
	}
	if (!DataTableActions::take_over_text(file->resource).is_empty()) {
		message = vformat(TTR("Fix the text first: %s"), _get_error(file->resource.ptr()));
		_update_status();
		return;
	}
	EditorNode::get_singleton()->save_resource(file->resource);
	TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
	if (text_editor && !_is_unsaved(*file)) {
		text_editor->tag_saved_version();
	}
}

void DatasetEditor::_export(const String &p_path) {
	const Ref<EditorDataTable> table = _get_table();
	if (table.is_null()) {
		return;
	}
	// One object per row with the typed values, or the cells as text.
	String text;
	if (export_format == TABLE_EXPORT_CSV) {
		const Ref<CSV> csv = table->to_csv();
		ERR_FAIL_COND(csv.is_null());
		text = csv->encode_to_text();
	} else {
		text = JSON::stringify(table->to_records(), "\t", false, true);
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		message = vformat(TTR("Can't write \"%s\"."), p_path);
		_update_status();
		return;
	}
	file->store_string(text);
	file.unref();
	EditorFileSystem::get_singleton()->update_file(p_path);
	message = vformat(TTR("Exported %d rows to \"%s\"."), table->get_row_count(), p_path);
	_update_status();
}

void DatasetEditor::_open_text() {
	const OpenFile *file = _get_current_file();
	if (file && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(file->resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void DatasetEditor::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	file.resource->disconnect_changed(callable_mp(this, &DatasetEditor::_resource_changed));
	if (file.table.is_valid()) {
		file.table->disconnect_changed(callable_mp(this, &DatasetEditor::_queue_update));
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo->has_history(file.history_id)) {
		undo_redo->discard_history(file.history_id);
	}
	open_files.remove_at(p_index);
	if (p_index < current || current >= (int)open_files.size()) {
		current--;
	}
	message = String();
	_queue_update();
}

void DatasetEditor::_request_close(const Vector<int> &p_indices) {
	pending_close.clear();
	PackedStringArray unsaved;
	for (int index : p_indices) {
		ERR_CONTINUE(index < 0 || index >= (int)open_files.size());
		pending_close.push_back(open_files[index].resource);
		if (_is_unsaved(open_files[index])) {
			unsaved.push_back(open_files[index].resource->get_path().get_file());
		}
	}
	if (unsaved.is_empty()) {
		_close_pending(false);
		return;
	}
	close_dialog->set_text(vformat(TTR("Save changes to the following file(s) before closing?\n%s"), String("\n").join(unsaved)));
	close_dialog->popup_centered();
}

void DatasetEditor::_close_pending(bool p_save) {
	for (const Ref<Resource> &resource : pending_close) {
		for (uint32_t idx = 0; idx < open_files.size(); idx++) {
			if (open_files[idx].resource != resource) {
				continue;
			}
			if (p_save && _is_unsaved(open_files[idx])) {
				EditorNode::get_singleton()->save_resource(resource);
			}
			_close_file(idx);
			break;
		}
	}
	pending_close.clear();
}

void DatasetEditor::_close_dialog_action(const StringName &p_action) {
	if (p_action == StringName("discard")) {
		close_dialog->hide();
		_close_pending(false);
	}
}

void DatasetEditor::_update_side_bar() {
	side_bar->clear();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		const OpenFile &file = open_files[idx];
		const String path = file.resource->get_path();
		String file_title = path.is_empty() ? vformat(TTR("[unsaved %s]"), file.resource->get_class()) : path.get_file();
		if (_is_unsaved(file)) {
			file_title += "(*)";
		}
		side_bar->add_item(file_title, EditorNode::get_singleton()->get_object_icon(file.resource.ptr(), "File"));
		side_bar->set_item_tooltip(side_bar->get_item_count() - 1, path);
	}
	if (current >= 0) {
		side_bar->select(current);
	}
}

void DatasetEditor::_update_status() {
	const OpenFile *file = current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (file) {
		parts.push_back(file->resource->get_path().get_file() + (_is_unsaved(*file) ? "(*)" : ""));
	}
	if (file && file->table.is_valid()) {
		parts.push_back(vformat(TTR("%d rows, %d columns"), file->table->get_row_count(), file->table->get_column_count()));
		parts.push_back(issue_count == 0 ? TTR("No issues") : vformat(TTR("%d issue(s): hover a marked cell"), issue_count));
	}
	status_label->set_text(String("  |  ").join(parts));
}

void DatasetEditor::_resource_changed() {
	// A message of an earlier action is stale now.
	message = String();
	_queue_update();
}

void DatasetEditor::_queue_update() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &DatasetEditor::_update).call_deferred();
	}
}

void DatasetEditor::_update() {
	update_queued = false;
	_update_side_bar();
	OpenFile *file = _get_current_file();
	if (file) {
		// The table, undo/redo or a script changed the data: show it in the Script tab, so neither side overwrites
		// the other.
		DataTableActions::push_text(file->resource);
	}
	const Ref<EditorDataTable> table = file ? file->table : Ref<EditorDataTable>();

	table_picker->clear();
	picker_locations.clear();
	if (file) {
		picker_locations = _find_tables(file->resource);
		int selected = -1;
		for (int idx = 0; idx < picker_locations.size(); idx++) {
			if (table.is_valid() && picker_locations[idx].kind == table->get_location().kind && picker_locations[idx].key == table->get_location().key) {
				selected = idx;
			}
		}
		if (selected < 0 && table.is_valid()) {
			// A table whose last row was removed stays open: rows can be added again and undo stays reachable.
			picker_locations.push_back(table->get_location());
			selected = picker_locations.size() - 1;
		}
		for (const EditorDataTable::Location &location : picker_locations) {
			const bool shown = table.is_valid() && location.kind == table->get_location().kind && location.key == table->get_location().key;
			table_picker->add_item(vformat("%s (%d)", location.name, shown ? table->get_row_count() : location.row_count));
		}
		if (selected >= 0) {
			table_picker->select(selected);
		}
	}
	table_picker->set_visible(picker_locations.size() > 1);

	if (grid->get_table().ptr() != table.ptr()) {
		grid->set_table(table);
	}
	const bool editable = table.is_valid() && table->get_location().kind != SNAME("csv_reader");
	grid->set_editable(editable);
	for (int column = 0; table.is_valid() && column < table->get_column_count(); column++) {
		grid->set_column_editable(column, !table->is_column_read_only(column));
	}
	grid->set_visible(table.is_valid());
	empty_label->set_visible(table.is_null());
	if (!file) {
		empty_label->set_text(TTR("Open a data file in the FileSystem dock: a CSV file, or a JSON, YAML, TOML, INI or XML file with table-shaped data. Double-click it, or use \"Open in Dataset Dock\" in its context menu."));
	} else if (table.is_null()) {
		// A parse error leaves no data; the Script tab shows where.
		const String error = _get_error(file->resource.ptr());
		empty_label->set_text(error.is_empty() ? TTR("This file has no table-shaped data: an array of dictionaries (JSON, YAML, TOML), INI sections, or XML elements of one tag with attributes or text-only child elements.") : vformat(TTR("The text can't be parsed: %s"), error));
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = file && undo_redo->has_history(file->history_id) ? undo_redo->get_history_undo_redo(file->history_id) : nullptr;
	add_button->set_disabled(!editable);
	remove_button->set_disabled(!editable);
	undo_button->set_disabled(!history || !history->has_undo());
	redo_button->set_disabled(!history || !history->has_redo());
	save_button->set_disabled(!file);
	file_menu->set_disabled(!file);
	table_menu->set_disabled(table.is_null());
	schema_picker->set_visible(table.is_valid() && editable);
	schema_picker->set_edited_resource(file ? file->schema : Ref<DataSchema>());
	if (table.is_valid() && validate_timer->is_inside_tree()) {
		validate_timer->start();
	}
	_update_status();
}

void DatasetEditor::_validate() {
	const Ref<EditorDataTable> table = _get_table();
	issue_count = 0;
	if (table.is_valid()) {
		// Re-validated after every edit: the issue marks are by row and do not follow inserted rows.
		const Ref<DataValidation> result = table->validate();
		table->set_issues(result);
		issue_count = result.is_valid() ? result->get_issue_count() : 0;
	}
	_update_status();
}

void DatasetEditor::_table_menu_id_pressed(int p_id) {
	const OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	export_format = p_id;
	const String extension = p_id == TABLE_EXPORT_CSV ? "csv" : "json";
	export_dialog->clear_filters();
	export_dialog->add_filter("*." + extension, p_id == TABLE_EXPORT_CSV ? TTR("CSV File") : TTR("JSON File"));
	const String path = file->resource->get_path();
	if (path.is_resource_file()) {
		export_dialog->set_current_path(path.get_basename() + "_export." + extension);
	}
	export_dialog->set_title(p_id == TABLE_EXPORT_CSV ? TTR("Export as CSV") : TTR("Export as JSON"));
	export_dialog->popup_file_dialog();
}

void DatasetEditor::_file_menu_id_pressed(int p_id) {
	if (current < 0) {
		return;
	}
	switch (p_id) {
		case FILE_SAVE:
			_save();
			break;
		case FILE_OPEN_TEXT:
			_open_text();
			break;
		case FILE_SHOW_IN_FILESYSTEM: {
			const String path = open_files[current].resource->get_path();
			if (path.is_resource_file() && FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->navigate_to_path(path);
			}
		} break;
		case FILE_CLOSE:
			_request_close({ current });
			break;
		case FILE_CLOSE_OTHERS:
		case FILE_CLOSE_ALL: {
			Vector<int> indices;
			for (int idx = 0; idx < (int)open_files.size(); idx++) {
				if (p_id == FILE_CLOSE_ALL || idx != current) {
					indices.push_back(idx);
				}
			}
			_request_close(indices);
		} break;
	}
}

void DatasetEditor::_table_selected(int p_index) {
	OpenFile *file = _get_current_file();
	if (file && p_index >= 0 && p_index < picker_locations.size()) {
		_open_table(*file, picker_locations[p_index]);
		_queue_update();
	}
}

void DatasetEditor::_file_selected(int p_index) {
	if (p_index != current) {
		current = p_index;
		message = String();
		_queue_update();
	}
}

void DatasetEditor::_file_clicked(int p_index, const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::MIDDLE) {
		_request_close({ p_index });
	} else if (p_mouse_button == (int)MouseButton::RIGHT) {
		_file_selected(p_index);
		side_bar_menu->set_position(side_bar->get_screen_position() + p_position);
		side_bar_menu->reset_size();
		side_bar_menu->popup();
	}
}

void DatasetEditor::_resource_saved(Object *p_resource) {
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource.ptr() != p_resource) {
			continue;
		}
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		if (undo_redo->has_history(open_files[idx].history_id)) {
			undo_redo->set_history_as_saved(open_files[idx].history_id);
		}
		if ((int)idx == current) {
			message = vformat(TTR("Saved \"%s\"."), open_files[idx].resource->get_path());
		}
		_queue_update();
	}
}

void DatasetEditor::_schema_changed(const Ref<Resource> &p_schema) {
	OpenFile *file = _get_current_file();
	if (file) {
		file->schema = p_schema;
		if (file->table.is_valid()) {
			file->table->set_hint_schema(file->schema);
		}
		_queue_update();
	}
}

void DatasetEditor::_grid_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key_event = p_event;
	if (key_event.is_null() || !key_event->is_pressed() || key_event->is_echo()) {
		return; // Shortcuts match released keys too: Ctrl+S would save twice.
	}
	if (ED_IS_SHORTCUT("editor/save_scene", p_event)) {
		_save();
	} else if (p_event->is_action_pressed(SNAME("ui_redo"), false, true)) {
		// Before ui_undo: Ctrl+Shift+Z also matches Ctrl+Z without exact matching.
		_undo_redo(true);
	} else if (p_event->is_action_pressed(SNAME("ui_undo"), false, true)) {
		_undo_redo(false);
	} else {
		return;
	}
	grid->accept_event();
}

void DatasetEditor::_file_moved(const String &p_old_file, const String &p_new_file) {
	_update_side_bar(); // The resources have their new paths (also for moved folders).
}

void DatasetEditor::_file_removed(const String &p_file) {
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path() == p_file) {
			_close_file(idx);
		}
	}
}

void DatasetEditor::_folder_removed(const String &p_folder) {
	const String folder = p_folder.ends_with("/") ? p_folder : p_folder + "/";
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path().begins_with(folder)) {
			_close_file(idx);
		}
	}
}

void DatasetEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		if (FileSystemDock::get_singleton()) {
			FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &DatasetEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("folder_moved"), callable_mp(this, &DatasetEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &DatasetEditor::_file_removed));
			FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &DatasetEditor::_folder_removed));
		}
		EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &DatasetEditor::_resource_saved));
	} else if (p_what == NOTIFICATION_THEME_CHANGED) {
		add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
		remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		undo_button->set_button_icon(get_editor_theme_icon(SNAME("UndoRedo")));
		redo_button->set_button_icon(get_editor_theme_icon(SNAME("Redo")));
		save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
		const Variant::Type types[] = { Variant::NIL, Variant::BOOL, Variant::INT, Variant::FLOAT, Variant::STRING };
		for (int idx = 0; idx < type_menu->get_item_count() && idx < (int)std_size(types); idx++) {
			type_menu->set_item_icon(idx, get_editor_theme_icon(types[idx] == Variant::NIL ? StringName("Variant") : StringName(Variant::get_type_name(types[idx]))));
		}
	}
}

void DatasetEditor::_restore_focus(ObjectID p_focus_owner) {
	// Opening a file raises the dock without taking the keyboard focus (#464): if it moved into the dock while
	// the table was built and shown, it goes back to where the user was.
	Control *previous = ObjectDB::get_instance<Control>(p_focus_owner);
	const Viewport *viewport = get_viewport();
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (previous && previous->is_visible_in_tree() && focus_owner && is_ancestor_of(focus_owner)) {
		previous->grab_focus(true);
	}
}

void DatasetEditor::edit(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return;
	}
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (focus_owner && !is_ancestor_of(focus_owner)) {
		// After this frame's deferred updates (the table is shown deferred) and the dock is shown.
		const Callable restore_focus = callable_mp(this, &DatasetEditor::_restore_focus).bind(focus_owner->get_instance_id());
		if (!get_tree()->is_connected(SNAME("process_frame"), restore_focus)) {
			get_tree()->connect(SNAME("process_frame"), restore_focus, CONNECT_ONE_SHOT);
		}
	}
	int index = -1;
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource == p_resource) {
			index = idx;
			break;
		}
	}
	const String path = p_resource->get_path();
	const bool large = path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > AUTO_OPEN_SIZE;
	if (index < 0) {
		if (!can_edit(p_resource.ptr())) {
			return;
		}
		open_files.push_back(OpenFile());
		OpenFile &file = open_files[open_files.size() - 1];
		file.resource = p_resource;
		file.history_id = DataTableActions::create_history_id();
		file.schema = EditorDataSchemaLookup::find_schema(path);
		const Vector<EditorDataTable::Location> tables = _find_tables(p_resource);
		EditorDataTable::Location location = tables[0];
		if (large && location.kind == SNAME("csv")) {
			location.kind = SNAME("csv_reader"); // Read on demand, read-only.
		}
		_open_table(file, location);
		p_resource->connect_changed(callable_mp(this, &DatasetEditor::_resource_changed));
		index = open_files.size() - 1;
	}
	current = index;
	message = String();
	if (large) {
		const Ref<EditorDataTable> table = _get_table();
		message = table.is_valid() && table->get_location().kind == SNAME("csv_reader") ? vformat(TTR("Large file (%s): read-only, the rows are read on demand."), String::humanize_size(FileAccess::get_size(path))) : vformat(TTR("Large file (%s): each edit keeps a copy of the text for undo."), String::humanize_size(FileAccess::get_size(path)));
	}
	_queue_update();
}

DatasetEditor::DatasetEditor() {
	singleton = this;
	set_name(TTRC("Dataset"));
	set_icon_name("Grid");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_dataset_bottom_panel", TTRC("Toggle Dataset Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	side_bar = memnew(ItemList);
	side_bar->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	side_bar->set_allow_rmb_select(true);
	side_bar->set_tooltip_text(TTR("Open dataset files. Each file has its own undo history. Middle-click closes a file, right-click shows more."));
	side_bar->connect(SceneStringName(item_selected), callable_mp(this, &DatasetEditor::_file_selected));
	side_bar->connect("item_clicked", callable_mp(this, &DatasetEditor::_file_clicked));
	split->add_child(side_bar);

	VBoxContainer *main_vbox = memnew(VBoxContainer);
	main_vbox->set_h_size_flags(SIZE_EXPAND_FILL);
	split->add_child(main_vbox);

	// The toolbar of all data docks: menus, then the row, history and save buttons, then the table's options.
	HBoxContainer *toolbar = memnew(HBoxContainer);
	main_vbox->add_child(toolbar);

	file_menu = memnew(MenuButton);
	file_menu->set_text(TTR("File"));
	file_menu->set_flat(false);
	file_menu->set_theme_type_variation("FlatMenuButton");
	side_bar_menu = memnew(PopupMenu);
	add_child(side_bar_menu);
	for (PopupMenu *popup : { file_menu->get_popup(), side_bar_menu }) {
		popup->add_item(TTR("Save"), FILE_SAVE);
		popup->add_item(TTR("Open as Text"), FILE_OPEN_TEXT);
		popup->add_item(TTR("Show in FileSystem"), FILE_SHOW_IN_FILESYSTEM);
		popup->add_separator();
		popup->add_item(TTR("Close"), FILE_CLOSE);
		popup->add_item(TTR("Close Others"), FILE_CLOSE_OTHERS);
		popup->add_item(TTR("Close All"), FILE_CLOSE_ALL);
		popup->connect(SceneStringName(id_pressed), callable_mp(this, &DatasetEditor::_file_menu_id_pressed));
	}
	toolbar->add_child(file_menu);

	table_menu = memnew(MenuButton);
	table_menu->set_text(TTR("Table"));
	table_menu->set_flat(false);
	table_menu->set_theme_type_variation("FlatMenuButton");
	table_menu->get_popup()->add_item(TTR("Export as CSV..."), TABLE_EXPORT_CSV);
	table_menu->get_popup()->add_item(TTR("Export as JSON..."), TABLE_EXPORT_JSON);
	table_menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &DatasetEditor::_table_menu_id_pressed));
	toolbar->add_child(table_menu);

	toolbar->add_child(memnew(VSeparator));
	add_button = DataTableActions::make_tool_button(TTR("Insert a row below the selected cell, or at the end (Insert)."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &DatasetEditor::_add_row));
	toolbar->add_child(add_button);
	remove_button = DataTableActions::make_tool_button(TTR("Remove the rows of the selected cells (Delete)."));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &DatasetEditor::_remove_rows));
	toolbar->add_child(remove_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = DataTableActions::make_tool_button(TTR("Undo the last edit of this file (Ctrl+Z in the table)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &DatasetEditor::_undo_redo).bind(false));
	toolbar->add_child(undo_button);
	redo_button = DataTableActions::make_tool_button(TTR("Redo (Ctrl+Shift+Z in the table)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &DatasetEditor::_undo_redo).bind(true));
	toolbar->add_child(redo_button);
	save_button = DataTableActions::make_tool_button(TTR("Save the file (Ctrl+S in the table)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DatasetEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));

	table_picker = memnew(OptionButton);
	table_picker->set_tooltip_text(TTR("The table of the file to show: an array of dictionaries under a top-level key, the INI sections or a list, or the XML elements of one tag."));
	table_picker->connect(SceneStringName(item_selected), callable_mp(this, &DatasetEditor::_table_selected));
	table_picker->hide();
	toolbar->add_child(table_picker);

	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);
	schema_picker = memnew(EditorResourcePicker);
	schema_picker->set_base_type("DataSchema");
	schema_picker->set_custom_minimum_size(Size2(200 * EDSCALE, 0));
	schema_picker->set_tooltip_text(TTR("Schema: types the cells and checks them. Found by the schema's file patterns in the project setting \"filesystem/data/schema_files\"; a schema picked here is not saved."));
	schema_picker->connect("resource_changed", callable_mp(this, &DatasetEditor::_schema_changed));
	toolbar->add_child(schema_picker);

	grid = memnew(EditorDataGrid);
	grid->set_v_size_flags(SIZE_EXPAND_FILL);
	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (DataTableActions).
	grid->set_select_mode(DataGrid::SELECT_MODE_CELLS);
	grid->set_sortable(true);
	grid->set_row_numbers_visible(true);
	grid->set_column_types_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell, Insert adds a row, Delete removes the selected rows. Right-click a column title for the column actions."));
	grid->connect("cell_edited", callable_mp(this, &DatasetEditor::_cell_edited));
	grid->connect("cells_pasted", callable_mp(this, &DatasetEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &DatasetEditor::_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &DatasetEditor::_rows_removal_requested));
	grid->connect("column_title_clicked", callable_mp(this, &DatasetEditor::_column_title_clicked));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &DatasetEditor::_grid_gui_input));
	grid->hide();
	main_vbox->add_child(grid);

	empty_label = memnew(Label);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	empty_label->set_theme_type_variation("HeaderSmall");
	main_vbox->add_child(empty_label);

	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(status_label);

	column_menu = memnew(PopupMenu);
	column_menu->add_item(TTR("Insert Column Left..."), COLUMN_INSERT_LEFT);
	column_menu->add_item(TTR("Insert Column Right..."), COLUMN_INSERT_RIGHT);
	column_menu->add_item(TTR("Rename Column..."), COLUMN_RENAME);
	type_menu = memnew(PopupMenu);
	const Variant::Type types[] = { Variant::NIL, Variant::BOOL, Variant::INT, Variant::FLOAT, Variant::STRING };
	for (const Variant::Type type : types) {
		// + 1: the id COLUMN_TYPE_FIRST is the submenu item itself.
		type_menu->add_item(type == Variant::NIL ? TTR("Any (Variant)") : Variant::get_type_name(type), COLUMN_TYPE_FIRST + 1 + int(type));
	}
	type_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DatasetEditor::_column_menu_id_pressed));
	column_menu->add_submenu_node_item(TTR("Change Type"), type_menu, COLUMN_TYPE_FIRST);
	column_menu->add_separator();
	column_menu->add_item(TTR("Remove Column"), COLUMN_REMOVE);
	column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DatasetEditor::_column_menu_id_pressed));
	add_child(column_menu);

	// Validation runs once after a burst of edits, not per edit (large files).
	validate_timer = memnew(Timer);
	validate_timer->set_one_shot(true);
	validate_timer->set_wait_time(0.3);
	validate_timer->connect("timeout", callable_mp(this, &DatasetEditor::_validate));
	add_child(validate_timer);

	column_dialog = memnew(ConfirmationDialog);
	column_dialog->set_title(TTR("Insert Column"));
	VBoxContainer *column_vbox = memnew(VBoxContainer);
	column_dialog->add_child(column_vbox);
	column_vbox->add_child(memnew(Label(TTR("Column name:"))));
	column_name_edit = memnew(LineEdit);
	column_vbox->add_child(column_name_edit);
	column_dialog->register_text_enter(column_name_edit);
	column_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatasetEditor::_column_dialog_confirmed));
	add_child(column_dialog);

	// Like the script editor: unsaved changes are saved, discarded or the close is canceled.
	close_dialog = memnew(ConfirmationDialog);
	close_dialog->set_title(TTR("Unsaved Changes"));
	close_dialog->set_ok_button_text(TTR("Save"));
	close_dialog->add_button(TTR("Discard"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "discard");
	close_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatasetEditor::_close_pending).bind(true));
	close_dialog->connect("custom_action", callable_mp(this, &DatasetEditor::_close_dialog_action));
	add_child(close_dialog);

	export_dialog = memnew(EditorFileDialog);
	export_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	export_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	export_dialog->connect("file_selected", callable_mp(this, &DatasetEditor::_export));
	add_child(export_dialog);

	_update();
}

DatasetEditor::~DatasetEditor() {
	for (const OpenFile &file : open_files) {
		if (file.resource.is_valid()) {
			file.resource->disconnect_changed(callable_mp(this, &DatasetEditor::_resource_changed));
		}
		if (file.table.is_valid()) {
			file.table->disconnect_changed(callable_mp(this, &DatasetEditor::_queue_update));
		}
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void EditorContextMenuPluginDataset::_open_text(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	if (resource.is_valid() && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void EditorContextMenuPluginDataset::_open_dataset(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	// Any table, also of INI files and translation CSVs: the item names the dock it opens.
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	DatasetEditor *dataset_editor = DatasetEditor::get_singleton();
	if (dataset_editor && DatasetEditor::can_edit(resource.ptr())) {
		dataset_editor->edit(resource);
		dataset_editor->make_visible();
		return;
	}
	String message = vformat(TTR("\"%s\" has no table-shaped data."), selected[0].get_file());
	const JSON *json = Object::cast_to<JSON>(resource.ptr());
	const TextDataFormat *format = Object::cast_to<TextDataFormat>(resource.ptr());
	const String error = json ? json->get_error_message() : (format ? format->get_error_message() : String());
	if (resource.is_null() || !error.is_empty()) {
		message = vformat(TTR("\"%s\" can't be parsed: %s"), selected[0].get_file(), error);
	}
	EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
}

void EditorContextMenuPluginDataset::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	if (selected.size() != 1) {
		return;
	}
	// By the type the file loads as, without loading it (a large file opens only when the item is used).
	const String type = ResourceLoader::get_resource_type(selected[0]);
	if (type != "JSON" && !ClassDB::is_parent_class(type, "TextDataFormat")) {
		return;
	}
	Control *gui_base = EditorNode::get_singleton()->get_gui_base();
	add_context_menu_item(TTR("Open as Text"), callable_mp(this, &EditorContextMenuPluginDataset::_open_text), gui_base->get_editor_theme_icon(SNAME("TextFile")));
	add_context_menu_item(TTR("Open in Dataset Dock"), callable_mp(this, &EditorContextMenuPluginDataset::_open_dataset), gui_base->get_editor_theme_icon(SNAME("Grid")));
}

void DatasetEditorPlugin::edit(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		dataset_editor->edit(Ref<Resource>(resource));
	}
}

bool DatasetEditorPlugin::handles(Object *p_object) const {
	return DatasetEditor::can_open_automatically(p_object);
}

void DatasetEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the side bar while other objects are edited (ARCHITECTURE.md 7.3).
	if (p_visible) {
		dataset_editor->make_visible();
	}
}

DatasetEditorPlugin::DatasetEditorPlugin() {
	dataset_editor = memnew(DatasetEditor);
	dataset_editor->set_custom_minimum_size(Size2(0, 250) * EDSCALE);
	EditorDockManager::get_singleton()->add_dock(dataset_editor);
	dataset_editor->close();

	context_menu_plugin.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, context_menu_plugin);
}
