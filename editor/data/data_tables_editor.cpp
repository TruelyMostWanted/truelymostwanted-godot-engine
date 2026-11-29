/**************************************************************************/
/*  data_tables_editor.cpp                                                */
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

#include "data_tables_editor.h"

#include "core/input/input_event.h"
#include "core/io/config_file.h"
#include "core/io/csv_format.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/serializer_options.h"
#include "core/io/text_data_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/templates/hash_map.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/data_tree_editor.h"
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
#include "editor/translations/editor_locale_dialog.h"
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
#include "scene/gui/text_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/resources/text_file.h"
#include "servers/display/display_server.h"

Vector<EditorDataTable::Location> DataTablesEditor::_find_tables(const Ref<Resource> &p_resource) {
	// Databases open in the Database dock.
	Vector<EditorDataTable::Location> found;
	for (const EditorDataTable::Location &location : EditorDataTable::find_tables(p_resource)) {
		if (location.kind != SNAME("sqlite")) {
			found.push_back(location);
		}
	}
	return found;
}

String DataTablesEditor::_get_error(const Resource *p_resource) {
	if (const JSON *json = Object::cast_to<JSON>(p_resource)) {
		return json->get_error_message();
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource)) {
		return format->get_error_message();
	}
	return String();
}

bool DataTablesEditor::is_translation_csv(const CSV *p_csv) {
	// A file imported as translation is one.
	const String path = p_csv->get_path();
	if (path.is_resource_file() && FileAccess::exists(path + ".import")) {
		Ref<ConfigFile> import_config;
		import_config.instantiate();
		if (import_config->load(path + ".import") == OK && String(import_config->get_value("remap", "importer", String())) == "csv_translation") {
			return true;
		}
	}
	// Otherwise the header decides: every column after the key column is a locale, a note (`_`) or `?context` /
	// `?plural`. One other column ("hp") makes it a data CSV, also when another column looks like a locale ("id").
	CSV::TranslationHeader translation_header;
	Ref<DataValidation> header_issues;
	header_issues.instantiate();
	CSV::check_translation_header(p_csv->get_header(), translation_header, header_issues.ptr());
	return translation_header.is_translation_table();
}

bool DataTablesEditor::can_edit(const Object *p_object) {
	// A CSV opened as TextFile (a translation CSV in the script editor) is parsed by the dock.
	if (const TextFile *text_file = Object::cast_to<TextFile>(p_object)) {
		return text_file->get_path().get_extension().to_lower() == "csv";
	}
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && !_find_tables(Ref<Resource>(const_cast<Resource *>(resource))).is_empty();
}

bool DataTablesEditor::can_open_automatically(const Object *p_object) {
	if (Object::cast_to<TextFile>(p_object)) {
		return can_edit(p_object);
	}
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && EditorDataTable::can_open_automatically(Ref<Resource>(const_cast<Resource *>(resource)));
}

DataTablesEditor::OpenFile *DataTablesEditor::_get_current_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

Ref<EditorDataTable> DataTablesEditor::_get_table() const {
	return current >= 0 && current < (int)open_files.size() ? open_files[current].table : Ref<EditorDataTable>();
}

Ref<LocalizationCatalog> DataTablesEditor::_get_catalog() const {
	return current >= 0 && current < (int)open_files.size() ? Ref<LocalizationCatalog>(open_files[current].resource) : Ref<LocalizationCatalog>();
}

void DataTablesEditor::_set_message(const String &p_message) {
	message = p_message;
	_update_status();
}

void DataTablesEditor::_sync_from_text_file() {
	// A CSV opened as TextFile: the text editor saved a new text.
	OpenFile *file = _get_current_file();
	const Ref<TextFile> text_file = file ? Ref<TextFile>(file->resource) : Ref<TextFile>();
	if (text_file.is_valid() && file->text_csv.is_valid() && text_file->get_text() != file->synced_text) {
		file->synced_text = text_file->get_text();
		file->text_csv->parse(file->synced_text, true);
	}
}

bool DataTablesEditor::_is_unsaved(const OpenFile &p_file) const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return undo_redo->has_history(p_file.history_id) && undo_redo->is_history_unsaved(p_file.history_id);
}

bool DataTablesEditor::_can_edit() {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null() || file->table->get_location().kind == SNAME("csv_reader")) {
		return false;
	}
	if (file->text_csv.is_valid()) {
		// A TextFile is only updated when its text editor saves: unsaved text must not be overwritten.
		TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
		const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
		if (text_edit && text_edit->get_text() != Ref<TextFile>(file->resource)->get_text()) {
			_set_message(TTR("The text editor has unsaved changes of this file. Save or discard them before editing the table."));
			return false;
		}
		_sync_from_text_file();
	}
	// Text typed in the Script tab since its last idle parse comes first, so the edit works on the current text.
	const String error = DataTableActions::take_over_text(_get_data(*file));
	if (!error.is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), error));
		return false;
	}
	return true;
}

void DataTablesEditor::_open_table(OpenFile &p_file, const EditorDataTable::Location &p_location) {
	if (p_file.table.is_valid()) {
		p_file.table->disconnect_changed(callable_mp(this, &DataTablesEditor::_queue_update));
	}
	p_file.table = EditorDataTable::create_for(_get_data(p_file), p_location);
	if (p_file.table.is_null()) {
		return;
	}
	if (p_file.schema.is_valid()) {
		p_file.table->set_hint_schema(p_file.schema);
	}
	p_file.table->connect_changed(callable_mp(this, &DataTablesEditor::_queue_update));
}

void DataTablesEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file->table;
	if (p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return; // The text taken over has fewer rows or columns.
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		_set_message(_get_catalog().is_valid() ? TTR("Set the key of the new row first.") : TTR("This cell is read-only."));
		return;
	}
	if (!DataTableActions::set_cells(file->history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value })) {
		_set_message(TTR("Nothing changed: the cell has this value already."));
	}
}

void DataTablesEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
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
	if (rows.is_empty() || !DataTableActions::set_cells(file->history_id, table, rows, columns, values, TTR("Paste Cells"))) {
		_set_message(TTR("Nothing changed: the cells have these values already, or are read-only."));
	}
}

void DataTablesEditor::_row_add_requested(int p_row) {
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

void DataTablesEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit()) {
		OpenFile *file = _get_current_file();
		DataTableActions::remove_rows(file->history_id, file->table, p_rows);
	}
}

void DataTablesEditor::_add_row() {
	const Ref<EditorDataTable> table = _get_table();
	if (table.is_valid()) {
		const Vector2i cell = grid->get_selected_cell();
		_row_add_requested(cell.y >= 0 ? cell.y + 1 : table->get_row_count());
	}
}

void DataTablesEditor::_remove_rows() {
	const PackedInt32Array rows = grid->get_selected_rows();
	if (rows.is_empty()) {
		_set_message(_get_catalog().is_valid() ? TTR("Select the keys to remove first.") : TTR("Select the rows to remove first."));
		return;
	}
	_rows_removal_requested(rows);
}

void DataTablesEditor::_column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button) {
	const Ref<EditorDataTable> table = _get_table();
	if (p_mouse_button != (int)MouseButton::RIGHT || table.is_null() || !grid->is_editable()) {
		return;
	}
	menu_column = p_column;
	// Catalogs: locales from the editor's locale dialog and translator note columns by name (#391).
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	PopupMenu *menu = catalog.is_valid() ? catalog_column_menu : column_menu;
	if (catalog.is_valid()) {
		menu->clear();
		menu->add_item(TTR("Add Locale..."), COLUMN_ADD_LOCALE);
		menu->add_item(TTR("Add Note Column..."), COLUMN_ADD_NOTE);
		const String locale = p_column >= 0 ? String(table->get_column_name(p_column)) : String();
		if (catalog->has_locale(locale)) {
			menu->add_separator();
			menu->add_item(vformat(TTR("Remove Locale \"%s\" from Catalog"), locale), COLUMN_REMOVE_LOCALE);
		}
	} else {
		const bool read_only = p_column < 0 || table->is_column_read_only(p_column);
		for (int id : { COLUMN_RENAME, COLUMN_REMOVE }) {
			menu->set_item_disabled(menu->get_item_index(id), read_only);
		}
		menu->set_item_disabled(menu->get_item_index(COLUMN_TYPE_FIRST), read_only);
	}
	menu->set_position(grid->get_screen_position() + p_position);
	menu->reset_size();
	menu->popup();
}

void DataTablesEditor::_column_menu_id_pressed(int p_id) {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null()) {
		return;
	}
	switch (p_id) {
		case COLUMN_ADD_LOCALE:
			locale_dialog->popup_locale_dialog();
			break;
		case COLUMN_REMOVE_LOCALE: {
			const Ref<LocalizationCatalog> catalog = _get_catalog();
			const String locale = menu_column >= 0 ? String(file->table->get_column_name(menu_column)) : String();
			if (catalog.is_valid() && catalog->has_locale(locale)) {
				EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
				undo_redo->create_action_for_history(vformat(TTR("Remove Locale %s"), locale), file->history_id);
				undo_redo->force_fixed_history();
				undo_redo->add_do_method(catalog.ptr(), "remove_locale", locale);
				// The whole catalog: its texts and plural forms of the locale come back in their place.
				undo_redo->add_undo_property(catalog.ptr(), "data", catalog->get("data"));
				undo_redo->commit_action();
			}
		} break;
		case COLUMN_INSERT_LEFT:
		case COLUMN_INSERT_RIGHT:
		case COLUMN_RENAME:
		case COLUMN_ADD_NOTE: {
			column_dialog_action = p_id;
			if (p_id == COLUMN_INSERT_RIGHT) {
				menu_column++;
			}
			column_dialog->set_title(p_id == COLUMN_RENAME ? TTR("Rename Column") : (p_id == COLUMN_ADD_NOTE ? TTR("Add Note Column") : TTR("Insert Column")));
			column_name_edit->set_placeholder(p_id == COLUMN_ADD_NOTE ? TTR("A translator note, such as \"max_length\"") : String());
			column_name_edit->set_text(p_id == COLUMN_RENAME ? String(file->table->get_column_name(menu_column)) : String());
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

void DataTablesEditor::_column_dialog_confirmed() {
	const String column_name = column_name_edit->get_text().strip_edges();
	if (column_name.is_empty()) {
		return;
	}
	if (column_dialog_action == COLUMN_ADD_NOTE) {
		_add_catalog_note(column_name);
		return;
	}
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file->table;
	if (table->find_column(column_name) >= 0) {
		_set_message(vformat(TTR("The table has a column \"%s\" already."), column_name));
		return;
	}
	if (column_dialog_action == COLUMN_RENAME) {
		DataTableActions::rename_column(file->history_id, table, menu_column, column_name);
		return;
	}
	// CSV cells and XML attributes are text; the other formats take any value.
	const StringName kind = table->get_location().kind;
	const Variant::Type type = kind == SNAME("csv") || kind == SNAME("elements") ? Variant::STRING : Variant::NIL;
	DataTableActions::add_column(file->history_id, table, column_name, type, menu_column);
}

void DataTablesEditor::_add_catalog_locale(const String &p_locale) {
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	if (catalog.is_null() || p_locale.is_empty()) {
		return;
	}
	if (catalog->has_locale(p_locale)) {
		_set_message(vformat(TTR("The catalog has the locale \"%s\" already."), p_locale));
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action_for_history(TTR("Add Locale"), _get_current_file()->history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(catalog.ptr(), "add_locale", p_locale);
	undo_redo->add_undo_method(catalog.ptr(), "remove_locale", p_locale);
	undo_redo->commit_action();
}

void DataTablesEditor::_add_catalog_note(const String &p_name) {
	// A translator note column; the `_` is optional.
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const String note = p_name.trim_prefix("_");
	if (catalog.is_null() || note.is_empty()) {
		return;
	}
	if (catalog->get_note_columns().has(note) || note == "key" || note == "context" || note == "plural" || note == "type") {
		_set_message(vformat(TTR("\"%s\" is a note column or a reserved name already."), note));
		return;
	}
	// Note columns exist through the notes of keys: added with an empty note of the first key.
	if (catalog->get_key_count() == 0) {
		_set_message(TTR("Add a key before adding a note column."));
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action_for_history(TTR("Add Note Column"), _get_current_file()->history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(catalog.ptr(), "set_note", catalog->get_key(0), String(), catalog->get_key_context(0), note);
	undo_redo->add_undo_property(catalog.ptr(), "data", catalog->get("data"));
	undo_redo->commit_action();
}

bool DataTablesEditor::_can_drop_resource(const Point2 &p_point, const Variant &p_data) const {
	// Resource catalogs: a resource dropped on a key or locale cell writes its path (#391).
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const Ref<EditorDataTable> table = _get_table();
	if (catalog.is_null() || !catalog->is_class("ResourceLocalizationCatalog") || table.is_null()) {
		return false;
	}
	const Vector2i cell = grid->get_cell_at_position(p_point);
	if (cell.x < 0 || cell.y < 0 || table->is_cell_read_only(cell.y, cell.x)) {
		return false;
	}
	const Dictionary drop_data = p_data;
	const String type = drop_data.get("type", String());
	return (type == "files" && !PackedStringArray(drop_data.get("files", PackedStringArray())).is_empty()) || (type == "resource" && Ref<Resource>(drop_data.get("resource", Variant())).is_valid());
}

void DataTablesEditor::_drop_resource(const Point2 &p_point, const Variant &p_data) {
	if (!_can_drop_resource(p_point, p_data)) {
		return;
	}
	const Dictionary drop_data = p_data;
	const String path = String(drop_data.get("type", String())) == "files" ? PackedStringArray(drop_data["files"])[0] : Ref<Resource>(drop_data["resource"])->get_path();
	if (path.is_empty() || !path.is_resource_file()) {
		_set_message(TTR("Only a resource saved in a file has a path."));
		return;
	}
	const Vector2i cell = grid->get_cell_at_position(p_point);
	DataTableActions::set_cells(_get_current_file()->history_id, _get_table(), PackedInt32Array({ cell.y }), PackedInt32Array({ cell.x }), Array{ path }, TTR("Drop Resource Path"));
}

void DataTablesEditor::_filesystem_changed() {
	PackedStringArray closed;
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		OpenFile &file = open_files[idx];
		const String path = file.resource->get_path();
		if (!path.is_resource_file()) {
			continue;
		}
		if (!FileAccess::exists(path)) {
			// Deleted or moved outside of the editor: Save would write the old file again (#403).
			closed.push_back(path.get_file());
			_close_file(idx);
			continue;
		}
		LocalizationCatalog *catalog = Object::cast_to<LocalizationCatalog>(file.resource.ptr());
		const uint64_t modified_time = catalog ? FileAccess::get_modified_time(path) : 0;
		if (catalog && modified_time != file.modified_time) {
			// A catalog changed outside of the table: the file wins.
			file.modified_time = modified_time;
			catalog->reload_from_file();
		}
	}
	if (!closed.is_empty()) {
		message = vformat(TTR("Deleted or moved outside of the editor, closed: %s"), String(", ").join(closed));
	}
	_queue_update(); // Moved in the FileSystem dock: the resources have their new paths.
}

void DataTablesEditor::_undo_redo(bool p_redo) {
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

void DataTablesEditor::_save() {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	// A pending validation would replace the message of the save.
	if (!validate_timer->is_stopped()) {
		validate_timer->stop();
		_validate();
	}
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	if (catalog.is_valid()) {
		const String path = catalog->get_path();
		if (!path.is_resource_file()) {
			// Built-in or new: saved with the scene or a save dialog, reported by _resource_saved().
			EditorNode::get_singleton()->save_resource(catalog);
			return;
		}
		// In place (#346): a catalog file is never imported, a CSV with "Keep File" included.
		EditorNode::get_singleton()->save_resource_in_path(catalog, path);
		if (_is_unsaved(*file)) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
		}
		return;
	}
	if (file->text_csv.is_valid()) {
		if (!_can_edit()) {
			return;
		}
		// The TextFile's own file: written as text, the text editor shows it as saved.
		_update(); // The TextFile and its text editor get the text of the CSV first.
		const String path = file->resource->get_path();
		Ref<FileAccess> text_access = FileAccess::open(path, FileAccess::WRITE);
		if (text_access.is_null()) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
			return;
		}
		text_access->store_string(Ref<TextFile>(file->resource)->get_text());
		text_access.unref();
		const uint64_t modified_time = FileAccess::get_modified_time(path);
		Ref<TextFile>(file->resource)->set_last_modified_time(modified_time);
		TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
		if (text_editor) {
			text_editor->edited_file_data.last_modified_time = modified_time; // No "changed on disk" prompt.
			text_editor->tag_saved_version();
		}
		EditorFileSystem::get_singleton()->update_file(path);
		_resource_saved(file->resource.ptr());
		return;
	}
	if (!DataTableActions::take_over_text(file->resource).is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), _get_error(file->resource.ptr())));
		return;
	}
	EditorNode::get_singleton()->save_resource(file->resource);
	TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
	if (text_editor && !_is_unsaved(*file)) {
		text_editor->tag_saved_version();
	}
}

void DataTablesEditor::_export(const String &p_path) {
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

void DataTablesEditor::_open_text() {
	const OpenFile *file = _get_current_file();
	if (file && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(file->resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void DataTablesEditor::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	_get_data(file)->disconnect_changed(callable_mp(this, &DataTablesEditor::_resource_changed));
	if (file.table.is_valid()) {
		file.table->disconnect_changed(callable_mp(this, &DataTablesEditor::_queue_update));
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (DataTableActions::release_history(file.history_id) && undo_redo->has_history(file.history_id)) {
		undo_redo->discard_history(file.history_id); // No other dock has the file open.
	}
	open_files.remove_at(p_index);
	if (p_index < current || current >= (int)open_files.size()) {
		current--;
	}
	message = String();
	_queue_update();
}

void DataTablesEditor::_request_close(const Vector<int> &p_indices) {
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

void DataTablesEditor::_close_pending(bool p_save) {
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

void DataTablesEditor::_close_dialog_action(const StringName &p_action) {
	if (p_action == StringName("discard")) {
		close_dialog->hide();
		_close_pending(false);
	}
}

void DataTablesEditor::_update_side_bar() {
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

void DataTablesEditor::_update_status() {
	const OpenFile *file = current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (file) {
		parts.push_back(file->resource->get_path().get_file() + (_is_unsaved(*file) ? "(*)" : ""));
	}
	if (file && file->table.is_valid()) {
		const Ref<LocalizationCatalog> catalog = _get_catalog();
		parts.push_back(catalog.is_valid() ? vformat(TTR("%d keys, %d locales"), file->table->get_row_count(), catalog->get_locales().size()) : vformat(TTR("%d rows, %d columns"), file->table->get_row_count(), file->table->get_column_count()));
		if (!counts.is_empty()) {
			parts.push_back(counts);
		}
	}
	status_label->set_text(String("  |  ").join(parts));
}

void DataTablesEditor::_resource_changed() {
	// A message of an earlier action is stale now.
	message = String();
	_queue_update();
}

void DataTablesEditor::_queue_update() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &DataTablesEditor::_update).call_deferred();
	}
}

void DataTablesEditor::_update() {
	update_queued = false;
	_update_side_bar();
	OpenFile *file = _get_current_file();
	if (file) {
		// The table, undo/redo or a script changed the data: show it in the Script tab, so neither side overwrites
		// the other. A TextFile gets the text of its CSV.
		const String text = file->text_csv.is_valid() ? DataTableActions::get_text(file->text_csv.ptr()) : String();
		if (file->text_csv.is_valid() && text != file->synced_text) {
			file->synced_text = text;
			Ref<TextFile>(file->resource)->set_text(text);
			TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
			if (text_editor) {
				text_editor->reload_text();
			}
		} else if (file->text_csv.is_null()) {
			DataTableActions::push_text(file->resource);
		}
	}
	const Ref<EditorDataTable> table = file ? file->table : Ref<EditorDataTable>();

	table_picker->clear();
	picker_locations.clear();
	if (file) {
		picker_locations = _find_tables(_get_data(*file));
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
		empty_label->set_text(TTR("Open a data file in the FileSystem dock: a CSV file (data or translations), a localization catalog, or a JSON, YAML, TOML, INI or XML file with table-shaped data. Double-click it, or use \"Open in Data Tables Dock\" in its context menu."));
	} else if (table.is_null()) {
		// A parse error leaves no data; the Script tab shows where.
		const String error = _get_error(_get_data(*file).ptr());
		empty_label->set_text(error.is_empty() ? TTR("This file has no table-shaped data: an array of dictionaries (JSON, YAML, TOML), INI sections, or XML elements of one tag with attributes or text-only child elements.") : vformat(TTR("The text can't be parsed: %s"), error));
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = file && undo_redo->has_history(file->history_id) ? undo_redo->get_history_undo_redo(file->history_id) : nullptr;
	const bool catalog = _get_catalog().is_valid();
	add_button->set_disabled(!editable);
	add_button->set_tooltip_text(catalog ? TTR("Add a key at the end (Insert).") : TTR("Insert a row below the selected cell, or at the end (Insert)."));
	remove_button->set_disabled(!editable);
	remove_button->set_tooltip_text(catalog ? TTR("Remove the keys of the selected cells (Delete).") : TTR("Remove the rows of the selected cells (Delete)."));
	add_locale_button->set_visible(catalog);
	undo_button->set_disabled(!history || !history->has_undo());
	redo_button->set_disabled(!history || !history->has_redo());
	save_button->set_disabled(!file);
	file_menu->set_disabled(!file);
	table_menu->set_disabled(table.is_null());
	schema_picker->set_visible(table.is_valid() && editable && !file->translation);
	schema_picker->set_edited_resource(file ? file->schema : Ref<DataSchema>());
	if (table.is_valid() && validate_timer->is_inside_tree()) {
		validate_timer->start();
	}
	_update_status();
}

void DataTablesEditor::_validate() {
	const OpenFile *file = _get_current_file();
	const Ref<EditorDataTable> table = file ? file->table : Ref<EditorDataTable>();
	counts = String();
	if (table.is_null()) {
		_update_status();
		return;
	}
	// Re-validated after every edit: the issue marks are by row and do not follow inserted rows.
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const CSV *csv = Object::cast_to<CSV>(_get_data(*file).ptr());
	const Ref<DataValidation> result = catalog.is_valid() ? catalog->validate() : (file->translation && csv ? csv->validate_translation() : table->validate());
	// Missing translations are gaps, counted per locale, not issues (#346). In data CSVs they stay issues.
	table->set_issues(result, file->translation);
	int issue_count = 0;
	HashMap<int, int> missing; // Column -> missing translations.
	for (int idx = 0; result.is_valid() && idx < result->get_issue_count(); idx++) {
		if (file->translation && result->get_issue_kind(idx) == DataValidation::ISSUE_KIND_EMPTY_REQUIRED) {
			missing[result->get_issue_column(idx)]++;
		} else {
			issue_count++;
		}
	}
	PackedStringArray missing_counts;
	if (catalog.is_valid()) {
		for (const String &locale : catalog->get_locales()) {
			missing_counts.push_back(vformat("%s: %d", locale, catalog->get_key_count() - catalog->get_translated_count(locale)));
		}
	} else {
		for (const KeyValue<int, int> &E : missing) {
			if (E.key >= 0 && E.key < table->get_column_count()) {
				missing_counts.push_back(vformat("%s: %d", table->get_column_name(E.key), E.value));
			}
		}
	}
	counts = issue_count == 0 ? TTR("No issues") : vformat(TTR("%d issue(s): hover a marked cell"), issue_count);
	if (!missing_counts.is_empty()) {
		counts = vformat(TTR("Missing translations: %s"), String(", ").join(missing_counts)) + "  |  " + counts;
	}
	_update_status();
}

void DataTablesEditor::_table_menu_id_pressed(int p_id) {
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

void DataTablesEditor::_file_menu_id_pressed(int p_id) {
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

void DataTablesEditor::_table_selected(int p_index) {
	OpenFile *file = _get_current_file();
	if (file && p_index >= 0 && p_index < picker_locations.size()) {
		_open_table(*file, picker_locations[p_index]);
		_queue_update();
	}
}

void DataTablesEditor::_file_selected(int p_index) {
	if (p_index != current) {
		current = p_index;
		message = String();
		_queue_update();
	}
}

void DataTablesEditor::_file_clicked(int p_index, const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::MIDDLE) {
		_request_close({ p_index });
	} else if (p_mouse_button == (int)MouseButton::RIGHT) {
		_file_selected(p_index);
		side_bar_menu->set_position(side_bar->get_screen_position() + p_position);
		side_bar_menu->reset_size();
		side_bar_menu->popup();
	}
}

void DataTablesEditor::_resource_saved(Object *p_resource) {
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource.ptr() != p_resource) {
			continue;
		}
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		if (undo_redo->has_history(open_files[idx].history_id)) {
			undo_redo->set_history_as_saved(open_files[idx].history_id);
		}
		const String path = open_files[idx].resource->get_path();
		const LocalizationCatalog *catalog = Object::cast_to<LocalizationCatalog>(p_resource);
		if (catalog) {
			open_files[idx].modified_time = FileAccess::get_modified_time(path);
		}
		if ((int)idx == current) {
			message = vformat(TTR("Saved \"%s\"."), path);
			if (catalog && path.get_extension().to_lower() == LocalizationCatalog::BINARY_EXTENSION && !catalog->get_note_columns().is_empty()) {
				message += " " + TTR("Translator notes are not stored in .lcat: save the catalog as CSV, JSON or another text format to keep them.");
			}
		}
		_queue_update();
	}
}

void DataTablesEditor::_schema_changed(const Ref<Resource> &p_schema) {
	OpenFile *file = _get_current_file();
	if (file) {
		file->schema = p_schema;
		if (file->table.is_valid()) {
			file->table->set_hint_schema(file->schema);
		}
		_queue_update();
	}
}

void DataTablesEditor::_grid_gui_input(const Ref<InputEvent> &p_event) {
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

void DataTablesEditor::_file_moved(const String &p_old_file, const String &p_new_file) {
	_update_side_bar(); // The resources have their new paths (also for moved folders).
}

void DataTablesEditor::_file_removed(const String &p_file) {
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path() == p_file) {
			_close_file(idx);
		}
	}
}

void DataTablesEditor::_folder_removed(const String &p_folder) {
	const String folder = p_folder.ends_with("/") ? p_folder : p_folder + "/";
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path().begins_with(folder)) {
			_close_file(idx);
		}
	}
}

void DataTablesEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		if (FileSystemDock::get_singleton()) {
			FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &DataTablesEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("folder_moved"), callable_mp(this, &DataTablesEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &DataTablesEditor::_file_removed));
			FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &DataTablesEditor::_folder_removed));
		}
		EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &DataTablesEditor::_resource_saved));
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

void DataTablesEditor::_restore_focus(ObjectID p_focus_owner) {
	// Opening a file raises the dock without taking the keyboard focus (#464): if it moved into the dock while
	// the table was built and shown, it goes back to where the user was.
	Control *previous = ObjectDB::get_instance<Control>(p_focus_owner);
	const Viewport *viewport = get_viewport();
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (previous && previous->is_visible_in_tree() && focus_owner && is_ancestor_of(focus_owner)) {
		previous->grab_focus(true);
	}
}

void DataTablesEditor::edit(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return;
	}
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (focus_owner && !is_ancestor_of(focus_owner)) {
		// After this frame's deferred updates (the table is shown deferred) and the dock is shown.
		const Callable restore_focus = callable_mp(this, &DataTablesEditor::_restore_focus).bind(focus_owner->get_instance_id());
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
		file.history_id = DataTableActions::acquire_history(p_resource);
		const Ref<TextFile> text_file = p_resource;
		if (text_file.is_valid()) {
			// Translation CSVs open as TextFile: parsed with the delimiter of their import settings.
			Ref<ConfigFile> import_config;
			import_config.instantiate();
			Ref<SerializerOptions> options;
			options.instantiate();
			if (import_config->load(path + ".import") == OK) {
				const int delimiter = (int)import_config->get_value("params", "delimiter", 0);
				options->set_csv_delimiter(delimiter == 1 ? ";" : (delimiter == 2 ? "\t" : ","));
			}
			file.text_csv.instantiate();
			file.text_csv->set_options(options);
			file.synced_text = text_file->get_text();
			file.text_csv->parse(file.synced_text, true);
		}
		const Ref<Resource> file_data = _get_data(file);
		const CSV *csv = Object::cast_to<CSV>(file_data.ptr());
		const bool catalog = Object::cast_to<LocalizationCatalog>(p_resource.ptr()) != nullptr;
		file.translation = catalog || (csv && is_translation_csv(csv));
		file.modified_time = catalog && path.is_resource_file() ? FileAccess::get_modified_time(path) : 0;
		if (!file.translation) {
			file.schema = EditorDataSchemaLookup::find_schema(path);
		}
		const Vector<EditorDataTable::Location> tables = _find_tables(file_data);
		if (tables.is_empty()) {
			open_files.remove_at(open_files.size() - 1);
			return;
		}
		EditorDataTable::Location location = tables[0];
		if (large && location.kind == SNAME("csv") && file.text_csv.is_null()) {
			location.kind = SNAME("csv_reader"); // Read on demand, read-only.
		}
		_open_table(file, location);
		file_data->connect_changed(callable_mp(this, &DataTablesEditor::_resource_changed));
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

DataTablesEditor::DataTablesEditor() {
	singleton = this;
	set_name(TTRC("Data Tables"));
	set_icon_name("Grid");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_data_tables_bottom_panel", TTRC("Toggle Data Tables Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	side_bar = memnew(ItemList);
	side_bar->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	side_bar->set_allow_rmb_select(true);
	side_bar->set_tooltip_text(TTR("Open data files. Each file has its own undo history. Middle-click closes a file, right-click shows more."));
	side_bar->connect(SceneStringName(item_selected), callable_mp(this, &DataTablesEditor::_file_selected));
	side_bar->connect("item_clicked", callable_mp(this, &DataTablesEditor::_file_clicked));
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
		popup->connect(SceneStringName(id_pressed), callable_mp(this, &DataTablesEditor::_file_menu_id_pressed));
	}
	toolbar->add_child(file_menu);

	table_menu = memnew(MenuButton);
	table_menu->set_text(TTR("Table"));
	table_menu->set_flat(false);
	table_menu->set_theme_type_variation("FlatMenuButton");
	table_menu->get_popup()->add_item(TTR("Export as CSV..."), TABLE_EXPORT_CSV);
	table_menu->get_popup()->add_item(TTR("Export as JSON..."), TABLE_EXPORT_JSON);
	table_menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &DataTablesEditor::_table_menu_id_pressed));
	toolbar->add_child(table_menu);

	toolbar->add_child(memnew(VSeparator));
	add_button = DataTableActions::make_tool_button(TTR("Insert a row below the selected cell, or at the end (Insert)."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &DataTablesEditor::_add_row));
	toolbar->add_child(add_button);
	remove_button = DataTableActions::make_tool_button(TTR("Remove the rows of the selected cells (Delete)."));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &DataTablesEditor::_remove_rows));
	toolbar->add_child(remove_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = DataTableActions::make_tool_button(TTR("Undo the last edit of this file (Ctrl+Z in the table)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &DataTablesEditor::_undo_redo).bind(false));
	toolbar->add_child(undo_button);
	redo_button = DataTableActions::make_tool_button(TTR("Redo (Ctrl+Shift+Z in the table)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &DataTablesEditor::_undo_redo).bind(true));
	toolbar->add_child(redo_button);
	save_button = DataTableActions::make_tool_button(TTR("Save the file (Ctrl+S in the table)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DataTablesEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));

	locale_dialog = memnew(EditorLocaleDialog);
	locale_dialog->connect("locale_selected", callable_mp(this, &DataTablesEditor::_add_catalog_locale));
	add_child(locale_dialog);
	add_locale_button = DataTableActions::make_tool_button(TTR("Pick a language and optionally a script and country; the locale becomes a column. Right-click a column title for the other column actions."));
	add_locale_button->set_text(TTR("Add Locale..."));
	add_locale_button->set_visible(false);
	add_locale_button->connect(SceneStringName(pressed), callable_mp(locale_dialog, &EditorLocaleDialog::popup_locale_dialog));
	toolbar->add_child(add_locale_button);

	table_picker = memnew(OptionButton);
	table_picker->set_tooltip_text(TTR("The table of the file to show: an array of dictionaries under a top-level key, the INI sections or a list, or the XML elements of one tag."));
	table_picker->connect(SceneStringName(item_selected), callable_mp(this, &DataTablesEditor::_table_selected));
	table_picker->hide();
	toolbar->add_child(table_picker);

	grid = memnew(EditorDataGrid); // Added below the toolbar.
	toolbar->add_child(grid->create_search_bar());
	schema_picker = memnew(EditorResourcePicker);
	schema_picker->set_base_type("DataSchema");
	schema_picker->set_custom_minimum_size(Size2(200 * EDSCALE, 0));
	schema_picker->set_tooltip_text(TTR("Schema: types the cells and checks them. Found by the schema's file patterns in the project setting \"filesystem/data/schema_files\"; a schema picked here is not saved."));
	schema_picker->connect("resource_changed", callable_mp(this, &DataTablesEditor::_schema_changed));
	toolbar->add_child(schema_picker);

	grid->set_v_size_flags(SIZE_EXPAND_FILL);
	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (DataTableActions).
	grid->set_select_mode(DataGrid::SELECT_MODE_CELLS);
	grid->set_sortable(true);
	grid->set_row_numbers_visible(true);
	grid->set_column_types_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell (plural forms: one per line, Ctrl+Enter applies), Insert adds a row, Delete removes the selected rows. Right-click a column title for the column actions."));
	grid->connect("cell_edited", callable_mp(this, &DataTablesEditor::_cell_edited));
	grid->connect("cells_pasted", callable_mp(this, &DataTablesEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &DataTablesEditor::_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &DataTablesEditor::_rows_removal_requested));
	grid->connect("column_title_clicked", callable_mp(this, &DataTablesEditor::_column_title_clicked));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &DataTablesEditor::_grid_gui_input));
	grid->connect(SceneStringName(mouse_entered), callable_mp(this, &DataTablesEditor::_sync_from_text_file));
	grid->set_drag_forwarding(Callable(), callable_mp(this, &DataTablesEditor::_can_drop_resource), callable_mp(this, &DataTablesEditor::_drop_resource));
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
	type_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTablesEditor::_column_menu_id_pressed));
	column_menu->add_submenu_node_item(TTR("Change Type"), type_menu, COLUMN_TYPE_FIRST);
	column_menu->add_separator();
	column_menu->add_item(TTR("Remove Column"), COLUMN_REMOVE);
	column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTablesEditor::_column_menu_id_pressed));
	add_child(column_menu);
	catalog_column_menu = memnew(PopupMenu);
	catalog_column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTablesEditor::_column_menu_id_pressed));
	add_child(catalog_column_menu);

	// Validation runs once after a burst of edits, not per edit (large files).
	validate_timer = memnew(Timer);
	validate_timer->set_one_shot(true);
	validate_timer->set_wait_time(0.3);
	validate_timer->connect("timeout", callable_mp(this, &DataTablesEditor::_validate));
	add_child(validate_timer);

	column_dialog = memnew(ConfirmationDialog);
	column_dialog->set_title(TTR("Insert Column"));
	VBoxContainer *column_vbox = memnew(VBoxContainer);
	column_dialog->add_child(column_vbox);
	column_vbox->add_child(memnew(Label(TTR("Column name:"))));
	column_name_edit = memnew(LineEdit);
	column_vbox->add_child(column_name_edit);
	column_dialog->register_text_enter(column_name_edit);
	column_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTablesEditor::_column_dialog_confirmed));
	add_child(column_dialog);

	// Like the script editor: unsaved changes are saved, discarded or the close is canceled.
	close_dialog = memnew(ConfirmationDialog);
	close_dialog->set_title(TTR("Unsaved Changes"));
	close_dialog->set_ok_button_text(TTR("Save"));
	close_dialog->add_button(TTR("Discard"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "discard");
	close_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTablesEditor::_close_pending).bind(true));
	close_dialog->connect("custom_action", callable_mp(this, &DataTablesEditor::_close_dialog_action));
	add_child(close_dialog);

	export_dialog = memnew(EditorFileDialog);
	export_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	export_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	export_dialog->connect("file_selected", callable_mp(this, &DataTablesEditor::_export));
	add_child(export_dialog);

	// Open files follow external changes: deleted ones close, catalogs reload (#403).
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &DataTablesEditor::_filesystem_changed));

	_update();
}

DataTablesEditor::~DataTablesEditor() {
	for (const OpenFile &file : open_files) {
		if (_get_data(file).is_valid()) {
			_get_data(file)->disconnect_changed(callable_mp(this, &DataTablesEditor::_resource_changed));
		}
		if (file.table.is_valid()) {
			file.table->disconnect_changed(callable_mp(this, &DataTablesEditor::_queue_update));
		}
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void EditorContextMenuPluginDataTables::_open_text(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	if (resource.is_valid() && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void EditorContextMenuPluginDataTables::_open_data_tables(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	// Any table, also of INI files and translation CSVs: the item names the dock it opens.
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	DataTablesEditor *data_tables_editor = DataTablesEditor::get_singleton();
	if (data_tables_editor && DataTablesEditor::can_edit(resource.ptr())) {
		data_tables_editor->edit(resource);
		data_tables_editor->make_visible();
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

void EditorContextMenuPluginDataTables::_open_data_tree(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	DataTreeEditor *data_tree_editor = DataTreeEditor::get_singleton();
	if (data_tree_editor && DataTreeEditor::can_edit(resource.ptr())) {
		data_tree_editor->edit(resource);
		data_tree_editor->make_visible();
		return;
	}
	EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" has no data tree (a CSV needs the header Path,Key,Value)."), selected[0].get_file()), EditorToaster::SEVERITY_WARNING);
}

void EditorContextMenuPluginDataTables::get_options(const OptionsData &p_data) {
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
	add_context_menu_item(TTR("Open as Text"), callable_mp(this, &EditorContextMenuPluginDataTables::_open_text), gui_base->get_editor_theme_icon(SNAME("TextFile")));
	add_context_menu_item(TTR("Open in Data Tables Dock"), callable_mp(this, &EditorContextMenuPluginDataTables::_open_data_tables), gui_base->get_editor_theme_icon(SNAME("Grid")));
	add_context_menu_item(TTR("Open in Data Tree Dock"), callable_mp(this, &EditorContextMenuPluginDataTables::_open_data_tree), gui_base->get_editor_theme_icon(SNAME("Tree")));
}

void DataTablesEditorPlugin::edit(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		data_tables_editor->edit(Ref<Resource>(resource));
	}
}

bool DataTablesEditorPlugin::handles(Object *p_object) const {
	return DataTablesEditor::can_open_automatically(p_object);
}

void DataTablesEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the side bar while other objects are edited (ARCHITECTURE.md 7.3).
	if (p_visible) {
		data_tables_editor->make_visible();
	}
}

DataTablesEditorPlugin::DataTablesEditorPlugin() {
	data_tables_editor = memnew(DataTablesEditor);
	data_tables_editor->set_custom_minimum_size(Size2(0, 250) * EDSCALE);
	EditorDockManager::get_singleton()->add_dock(data_tables_editor);
	data_tables_editor->close();

	context_menu_plugin.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, context_menu_plugin);
}
