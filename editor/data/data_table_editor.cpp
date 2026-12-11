/**************************************************************************/
/*  data_table_editor.cpp                                                 */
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

#include "data_table_editor.h"

#include "core/input/input_event.h"
#include "core/io/config_file.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_load_task.h"
#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/number_text.h"
#include "core/io/resource_loader.h"
#include "core/io/serializer_options.h"
#include "core/io/text_data_file.h"
#include "core/io/text_file.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "core/templates/hash_map.h"
#include "editor/data/data_schema_picker.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/data_table_editor_format.h"
#include "editor/data/data_tree_editor.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_mode_switch.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/localization_catalog_editor_plugin.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/data_table_schema_lookup.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "editor/translations/editor_locale_dialog.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "servers/display/display_server.h"

// A TextFile that is no data file: a CSV opened as text in the script editor. Data files are TextFiles too (#612).
static bool _is_plain_text_file(const Object *p_object) {
	return Object::cast_to<TextFile>(p_object) && !Object::cast_to<TextDataFile>(p_object);
}

// A catalog validates by key; its table has more rows (the plural forms of a key) and the columns of the keys first.
static Ref<DataTableValidation> _get_catalog_issues(const Ref<LocalizationCatalog> &p_catalog, const Ref<DataFileTable> &p_table) {
	const Ref<DataTableValidation> issues = p_catalog->validate();
	const int key_column = p_table->find_column(SNAME("key"));
	const int context_column = p_table->find_column(SNAME("context"));
	const int plural_column = p_table->find_column(SNAME("plural"));
	const auto text = [&](int p_row, int p_column) {
		return p_column >= 0 && p_table->has_cell(p_row, p_column) ? String(p_table->get_cell(p_row, p_column)) : String();
	};
	LocalVector<int> key_rows; // The table row of each key of the catalog (a plural form repeats the key above).
	for (int row = 0; row < p_table->get_row_count(); row++) {
		const String key = text(row, key_column);
		const bool is_form = row > 0 && key == text(row - 1, key_column) && text(row, context_column) == text(row - 1, context_column) && LocalizationCatalog::get_plural_form_number(text(row, plural_column)) > 0;
		if (!key.is_empty() && !is_form) {
			key_rows.push_back(row);
		}
	}
	Ref<DataTableValidation> mapped;
	mapped.instantiate();
	for (int idx = 0; idx < issues->get_issue_count(); idx++) {
		const int row = issues->get_issue_row(idx);
		mapped->add_issue(issues->get_issue_kind(idx), issues->get_issue_message(idx), issues->get_issue_column_name(idx), issues->get_issue_path(idx), row >= 0 && row < (int)key_rows.size() ? key_rows[row] : DataTableValidation::POSITION_NONE, DataTableValidation::POSITION_NONE, issues->get_issue_line(idx));
	}
	return mapped;
}

String DataTableEditor::_get_error(const Resource *p_resource) {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(p_resource)) {
		return format->get_error_message();
	}
	return String();
}

bool DataTableEditor::is_translation_csv(const CSV *p_csv) {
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
	Ref<DataTableValidation> header_issues;
	header_issues.instantiate();
	CSV::check_translation_header(p_csv->get_header(), translation_header, header_issues.ptr());
	return translation_header.is_translation_table();
}

bool DataTableEditor::can_edit(const Object *p_object) {
	// A CSV opened as TextFile (a translation CSV in the script editor) is parsed by the dock.
	if (_is_plain_text_file(p_object)) {
		return Object::cast_to<TextFile>(p_object)->get_path().get_extension().to_lower() == "csv";
	}
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && !DataFileTable::find_tables(Ref<Resource>(const_cast<Resource *>(resource))).is_empty();
}

bool DataTableEditor::can_open_automatically(const Object *p_object) {
	if (_is_plain_text_file(p_object)) {
		return can_edit(p_object);
	}
	const Resource *resource = Object::cast_to<Resource>(p_object);
	return resource && DataFileTable::can_open_automatically(Ref<Resource>(const_cast<Resource *>(resource)));
}

DataTableEditor::OpenFile *DataTableEditor::_get_current_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

Ref<DataFileTable> DataTableEditor::_get_table() const {
	return current >= 0 && current < (int)open_files.size() ? open_files[current].table : Ref<DataFileTable>();
}

Ref<DataTableView> DataTableEditor::_get_view() const {
	return current >= 0 && current < (int)open_files.size() && open_files[current].data_file.is_valid() ? open_files[current].data_file->get_view() : Ref<DataTableView>();
}

Ref<LocalizationCatalog> DataTableEditor::_get_catalog() const {
	return current >= 0 && current < (int)open_files.size() ? Ref<LocalizationCatalog>(open_files[current].resource) : Ref<LocalizationCatalog>();
}

DataTableEditorExtension *DataTableEditor::_get_extension(const Ref<Resource> &p_resource) const {
	for (DataTableEditorExtension *extension : extensions) {
		if (extension->handles(p_resource)) {
			return extension;
		}
	}
	return nullptr;
}

HFlowContainer *DataTableEditor::get_toolbar() const {
	return container->get_toolbar();
}

Ref<Resource> DataTableEditor::get_current_resource() const {
	return current >= 0 && current < (int)open_files.size() ? open_files[current].resource : Ref<Resource>();
}

int DataTableEditor::get_current_history_id() const {
	return current >= 0 && current < (int)open_files.size() ? open_files[current].history_id : int(EditorUndoRedoManager::INVALID_HISTORY);
}

Vector<Ref<DataFileTable>> DataTableEditor::get_opened_tables() const {
	Vector<Ref<DataFileTable>> opened;
	if (current >= 0 && current < (int)open_files.size()) {
		for (const KeyValue<String, Ref<DataFileTable>> &E : open_files[current].tables) {
			opened.push_back(E.value);
		}
	}
	return opened;
}

void DataTableEditor::_set_message(const String &p_message) {
	message = p_message;
	_update_status();
}

void DataTableEditor::_sync_from_text_file() {
	// A CSV opened as TextFile: the text editor saved a new text.
	OpenFile *file = _get_current_file();
	const Ref<TextFile> text_file = file && _is_plain_text_file(file->resource.ptr()) ? Ref<TextFile>(file->resource) : Ref<TextFile>();
	if (text_file.is_valid() && file->text_csv.is_valid() && text_file->get_text() != file->synced_text) {
		file->synced_text = text_file->get_text();
		file->text_csv->parse(file->synced_text, true);
	}
}

bool DataTableEditor::_has_pending(const OpenFile &p_file) const {
	for (const KeyValue<String, Ref<DataFileTable>> &E : p_file.tables) {
		if (E.value->has_pending_changes()) {
			return true;
		}
	}
	return false;
}

bool DataTableEditor::_is_unsaved(const OpenFile &p_file) const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return (undo_redo->has_history(p_file.history_id) && undo_redo->is_history_unsaved(p_file.history_id)) || _has_pending(p_file);
}

bool DataTableEditor::_can_edit() {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null()) {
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

void DataTableEditor::_open_table(OpenFile &p_file, const DataFileTable::Location &p_location) {
	if (p_file.data_file.is_valid()) {
		return; // Shown read-only from the model's table: a DataFileTable would copy every row.
	}
	if (p_file.table.is_valid()) {
		p_file.table->get_table()->disconnect_changed(callable_mp(this, &DataTableEditor::_queue_update));
	}
	// A table with pending edits (a database) stays as it is; the others are read again.
	const String id = _get_table_id(p_location);
	Ref<DataFileTable> opened = p_file.tables.has(id) ? p_file.tables[id] : Ref<DataFileTable>();
	if (opened.is_null() || !opened->has_pending_changes()) {
		opened = DataFileTable::create_for(_get_data(p_file), p_location);
		if (opened.is_valid() && p_file.schema.is_valid()) {
			opened->set_hint_schema(p_file.schema);
		}
	}
	p_file.table = opened;
	if (opened.is_null()) {
		return;
	}
	p_file.tables[id] = opened;
	opened->get_table()->connect_changed(callable_mp(this, &DataTableEditor::_queue_update));
}

void DataTableEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<DataFileTable> table = file->table;
	if (p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return; // The text taken over has fewer rows or columns.
	}
	if (const Ref<DataTableView> view = _get_view(); view.is_valid()) {
		if (!DataTableActions::view_set_cells(file->history_id, view, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value })) {
			_set_message(TTR("Nothing changed: the cell has this value already."));
		}
		return;
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		_set_message(TTR("This cell is read-only."));
		return;
	}
	if (!DataTableActions::set_cells(file->history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value })) {
		_set_message(TTR("Nothing changed: the cell has this value already."));
	}
}

// A nested Array or Dictionary is no value of the row: the Data Tree shows it.
void DataTableEditor::_cell_activated(int p_row, int p_column) {
	const OpenFile *file = _get_current_file();
	DataTreeEditor *data_tree_editor = DataTreeEditor::get_singleton();
	if (!file || file->table.is_null() || !data_tree_editor || p_row >= file->table->get_row_count() || p_column >= file->table->get_column_count()) {
		return;
	}
	const PackedStringArray path = file->table->get_cell_path(p_row, p_column);
	if (!path.is_empty()) {
		data_tree_editor->edit(_get_data(*file), DataTreeAdapter::join_path(path));
		data_tree_editor->make_visible();
	}
}

void DataTableEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<DataFileTable> table = file->table;
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	const Ref<DataTableView> view = _get_view();
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_rows[i] < table->get_row_count() && p_columns[i] < table->get_column_count() && !table->is_cell_read_only(p_rows[i], p_columns[i])) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (rows.is_empty() || !(view.is_valid() ? DataTableActions::view_set_cells(file->history_id, view, rows, columns, values, TTR("Paste Cells")) : DataTableActions::set_cells(file->history_id, table, rows, columns, values, TTR("Paste Cells")))) {
		_set_message(TTR("Nothing changed: the cells have these values already, or are read-only."));
	}
}

void DataTableEditor::_row_add_requested(int p_row) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const Ref<DataTableView> view = _get_view();
	const int row = view.is_valid() ? DataTableActions::view_insert_row(file->history_id, view, p_row) : DataTableActions::insert_row(file->history_id, file->table, p_row);
	if (row >= 0 && row < file->table->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void DataTableEditor::_row_drop_requested(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	if (p_column < 0 || p_column >= file->table->get_column_count() || file->table->is_cell_read_only(p_row, p_column)) {
		return;
	}
	const Ref<DataTableView> view = _get_view();
	Dictionary values;
	values[file->table->get_column_name(p_column)] = p_value;
	const int row = view.is_valid() ? DataTableActions::view_insert_row(file->history_id, view, p_row, values) : DataTableActions::insert_row(file->history_id, file->table, p_row, values);
	if (row >= 0 && row < file->table->get_row_count()) {
		grid->select_cell(row, p_column);
		grid->ensure_cell_visible(row, p_column);
	}
}

void DataTableEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit()) {
		OpenFile *file = _get_current_file();
		if (const Ref<DataTableView> view = _get_view(); view.is_valid()) {
			DataTableActions::view_remove_rows(file->history_id, view, p_rows);
		} else {
			DataTableActions::remove_rows(file->history_id, file->table, p_rows);
		}
	}
}

void DataTableEditor::_column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button) {
	const Ref<DataFileTable> table = _get_table();
	if (p_mouse_button != (int)MouseButton::RIGHT || table.is_null() || !grid->is_editable()) {
		return;
	}
	menu_column = p_column;
	// Catalogs: locales from the editor's locale dialog and translator note columns by name (#391). The other
	// tables edit their columns in the grid's header (_column_edit_requested).
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	if (catalog.is_null()) {
		return;
	}
	PopupMenu *menu = catalog_column_menu;
	menu->clear();
	menu->add_item(TTR("Add Locale..."), COLUMN_ADD_LOCALE);
	menu->add_item(TTR("Add Note Column..."), COLUMN_ADD_NOTE);
	const String locale = p_column >= 0 ? String(table->get_column_name(p_column)) : String();
	if (catalog->has_locale(locale)) {
		menu->add_separator();
		menu->add_item(vformat(TTR("Remove Locale \"%s\" from Catalog"), locale), COLUMN_REMOVE_LOCALE);
	}
	menu->set_position(grid->get_screen_position() + p_position);
	menu->reset_size();
	menu->popup();
}

void DataTableEditor::_column_menu_id_pressed(int p_id) {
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
		case COLUMN_ADD_NOTE: {
			column_dialog->set_title(TTR("Add Note Column"));
			column_name_edit->set_placeholder(TTR("A translator note, such as \"max_length\""));
			column_name_edit->set_text(String());
			column_dialog->popup_centered(Size2(320, 0) * EDSCALE);
			column_name_edit->grab_focus();
		} break;
		default:
			break;
	}
}

void DataTableEditor::_column_dialog_confirmed() {
	const String column_name = column_name_edit->get_text().strip_edges();
	if (column_name.is_empty()) {
		return;
	}
	_add_catalog_note(column_name);
}

// The edits of the column titles (the grid's header editing): each one is an undo action of the file.
void DataTableEditor::_column_edit_requested(int p_column, int p_action, const Variant &p_value) {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null() || _get_view().is_valid() || !_can_edit()) {
		return; // The columns of a paged file are the columns of the file.
	}
	const Ref<DataFileTable> table = file->table;
	switch (DataTableGrid::ColumnAction(p_action)) {
		case DataTableGrid::COLUMN_ACTION_RENAME:
			DataTableActions::rename_column(file->history_id, table, p_column, StringName(p_value));
			break;
		case DataTableGrid::COLUMN_ACTION_RETYPE:
			DataTableActions::retype_column(file->history_id, table, p_column, Variant::Type(int(p_value)));
			break;
		case DataTableGrid::COLUMN_ACTION_INSERT: {
			// CSV cells and XML attributes are text; the other formats take any value.
			const Dictionary column = p_value;
			const StringName kind = table->get_location().kind;
			const Variant::Type type = kind == SNAME("csv") || Object::cast_to<XML>(table->get_resource().ptr()) ? Variant::STRING : Variant::Type(int(column["type"]));
			DataTableActions::add_column(file->history_id, table, column["name"], type, p_column);
		} break;
		case DataTableGrid::COLUMN_ACTION_REMOVE:
			DataTableActions::remove_column(file->history_id, table, p_column);
			break;
		case DataTableGrid::COLUMN_ACTION_ROW_HEADER:
			_set_row_header(p_value.booleanize(), p_column);
			break;
	}
}

void DataTableEditor::_add_catalog_locale(const String &p_locale) {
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

void DataTableEditor::_add_catalog_note(const String &p_name) {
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

void DataTableEditor::_filesystem_changed() {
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
		if (_get_extension(file.resource)) {
			file.locations.clear(); // Tables changed outside the dock: found again.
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

void DataTableEditor::_undo_redo(bool p_redo) {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	// A scan of a paged file is running: the rows do not take an edit now, the step would be lost.
	if (const Ref<DataTableView> view = _get_view(); view.is_valid() && view->get_state() != DataTableView::STATE_READY) {
		message = TTR("Wait until the file is indexed or scanned: it takes no edit before.");
		_queue_update();
		return;
	}
	const String action = DataTableActions::step_history(file->history_id, p_redo);
	if (!action.is_empty()) {
		message = vformat(p_redo ? TTR("Redo: %s") : TTR("Undo: %s"), action);
	}
	_queue_update();
}

void DataTableEditor::_save() {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	// A pending validation would replace the message of the save.
	if (!validate_timer->is_stopped()) {
		validate_timer->stop();
		_validate();
	}
	_save_file(*file);
}

Error DataTableEditor::_save_file(OpenFile &p_file) {
	OpenFile *file = &p_file;
	if (file->data_file.is_valid()) {
		// Streamed in the background; the history is saved now and unsaved again if the write fails.
		const Error err = file->data_file->save();
		if (err == OK) {
			EditorUndoRedoManager::get_singleton()->set_history_as_saved(file->history_id);
			_queue_update();
		}
		return err;
	}
	// A module writes its own files (a database: the pending edits of all tables in one transaction).
	if (DataTableEditorExtension *extension = _get_extension(file->resource)) {
		Vector<Ref<DataFileTable>> pending;
		for (const KeyValue<String, Ref<DataFileTable>> &E : file->tables) {
			if (E.value->has_pending_changes()) {
				pending.push_back(E.value);
			}
		}
		if (pending.is_empty()) {
			return OK;
		}
		String result;
		const Error err = extension->save(file->resource, pending, result);
		if (err == OK) {
			// The tables read their rows again: the history's edits were relative to the old rows.
			EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
			if (undo_redo->has_history(file->history_id)) {
				undo_redo->clear_history(file->history_id);
				undo_redo->set_history_as_saved(file->history_id);
			}
		}
		_set_message(result);
		_queue_update();
		return err;
	}
	const Ref<LocalizationCatalog> catalog = Object::cast_to<LocalizationCatalog>(file->resource.ptr());
	if (catalog.is_valid()) {
		const String path = catalog->get_path();
		if (!path.is_resource_file()) {
			// Built-in or new: saved with the scene or a save dialog, reported by _resource_saved().
			EditorNode::get_singleton()->save_resource(catalog);
			return OK;
		}
		// In place (#346): a catalog file is never imported, a CSV with "Keep File" included.
		EditorNode::get_singleton()->save_resource_in_path(catalog, path);
		if (_is_unsaved(*file)) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
			return ERR_CANT_CREATE;
		}
		return OK;
	}
	if (file->text_csv.is_valid()) {
		if (!_can_edit()) {
			return ERR_UNAVAILABLE;
		}
		// The TextFile's own file: written as text, the text editor shows it as saved.
		_update(); // The TextFile and its text editor get the text of the CSV first.
		const String path = file->resource->get_path();
		Ref<FileAccess> text_access = FileAccess::open(path, FileAccess::WRITE);
		if (text_access.is_null()) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
			return ERR_CANT_CREATE;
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
		return OK;
	}
	if (!DataTableActions::take_over_text(file->resource).is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), _get_error(file->resource.ptr())));
		return ERR_PARSE_ERROR;
	}
	EditorNode::get_singleton()->save_resource(file->resource);
	TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
	if (text_editor && !_is_unsaved(*file)) {
		text_editor->tag_saved_version();
	}
	return OK;
}

PackedStringArray DataTableEditor::get_unsaved_paths() const {
	PackedStringArray paths;
	for (const OpenFile &file : open_files) {
		if (_get_extension(file.resource) && _is_unsaved(file)) {
			paths.push_back(file.resource->get_path());
		}
	}
	return paths;
}

bool DataTableEditor::save_all() {
	bool saved = true;
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (_get_extension(open_files[idx].resource) && _is_unsaved(open_files[idx])) {
			saved = _save_file(open_files[idx]) == OK && saved;
		}
	}
	return saved;
}

void DataTableEditor::_export(const String &p_path) {
	// A new table has one column and one row: the nested formats store the columns only in their rows.
	Ref<DataTable> table;
	if (export_format == TABLE_NEW) {
		table.instantiate();
		table->add_column("Id", Variant::INT);
		table->add_row(Dictionary{ { "Id", 1 } });
	} else if (export_format == TABLE_NEW_MATRIX) {
		// Row keys down, column keys across, one value type; rename the keys and add rows and columns in the grid.
		const bool int_keys = matrix_key_type->get_selected_id() == Variant::INT;
		// The lists name the keys; the counts only number them when a list is empty.
		Array row_keys;
		for (const String &item : matrix_row_keys->get_text().split(",", false)) {
			const String key = item.strip_edges();
			if (key.is_empty()) {
				continue;
			}
			if (int_keys && !key.is_valid_int()) {
				EditorNode::get_singleton()->show_warning(vformat(TTR("The row key \"%s\" is not an integer."), key));
				return;
			}
			row_keys.push_back(int_keys ? Variant(NumberText::to_int(key)) : Variant(key));
		}
		for (int row = 1; row_keys.is_empty() && row <= int(matrix_rows->get_value()); row++) {
			row_keys.push_back(int_keys ? Variant(row) : Variant(vformat("row_%d", row)));
		}
		PackedStringArray column_keys;
		for (const String &item : matrix_column_keys->get_text().split(",", false)) {
			const String key = item.strip_edges();
			if (!key.is_empty() && !column_keys.has(key)) {
				column_keys.push_back(key);
			}
		}
		for (int column = 1; column_keys.is_empty() && column <= int(matrix_columns->get_value()); column++) {
			column_keys.push_back(vformat("column_%d", column));
		}
		const Variant::Type value_type = Variant::Type(matrix_value_type->get_selected_id());
		const String key_name = matrix_key_edit->get_text().strip_edges();
		Variant default_value;
		Callable::CallError error;
		Variant::construct(value_type, default_value, nullptr, 0, error);
		table = DataTable::create_matrix(row_keys, column_keys, value_type, default_value, key_name.is_empty() ? StringName() : StringName(key_name), Variant::Type(matrix_key_type->get_selected_id()));
	} else {
		const Ref<DataFileTable> file_table = _get_table();
		if (file_table.is_valid()) {
			file_table->flush();
			table = file_table->get_table();
		}
	}
	if (table.is_null()) {
		return;
	}
	// Plural forms (a PackedStringArray cell) are written as text, one line per form.
	Array rows = table->get_rows();
	bool plural = false;
	for (Variant &row : rows) {
		Dictionary record = row;
		for (const KeyValue<Variant, Variant> &cell : Dictionary(record.duplicate())) {
			if (cell.value.get_type() == Variant::PACKED_STRING_ARRAY) {
				record[cell.key] = String("\n").join(cell.value.operator PackedStringArray());
				plural = true;
			}
		}
		row = record;
	}
	if (plural) {
		Ref<DataTable> flat;
		flat.instantiate();
		flat->set_schema(table->get_schema());
		flat->set_rows(rows);
		table = flat;
	}
	if (table->save(p_path) != OK) {
		message = vformat(TTR("Can't write \"%s\"."), p_path);
		_update_status();
		return;
	}
	EditorFileSystem::get_singleton()->update_file(p_path);
	message = vformat(TTR("Saved %d rows to \"%s\"."), table->get_row_count(), p_path);
	_update_status();
}

void DataTableEditor::_open_text() {
	const OpenFile *file = _get_current_file();
	if (file && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(file->resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void DataTableEditor::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	_get_data(file)->disconnect_changed(callable_mp(this, &DataTableEditor::_resource_changed));
	if (file.table.is_valid()) {
		file.table->get_table()->disconnect_changed(callable_mp(this, &DataTableEditor::_queue_update));
	}
	if (file.data_file.is_valid()) {
		file.data_file->disconnect(SNAME("load_finished"), callable_mp(this, &DataTableEditor::_load_finished).bind(file.data_file->get_path()));
		if (const Ref<DataTableView> view = file.data_file->get_view(); view.is_valid()) {
			view->disconnect(SNAME("state_changed"), callable_mp(this, &DataTableEditor::_queue_update).unbind(1));
			view->disconnect(SNAME("progressed"), callable_mp(this, &DataTableEditor::_queue_update).unbind(1));
		}
		file.data_file->close(); // The last view cancels a running load.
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

void DataTableEditor::_request_close(const Vector<int> &p_indices) {
	pending_close.clear();
	PackedStringArray unsaved;
	for (int index : p_indices) {
		ERR_CONTINUE(index < 0 || index >= (int)open_files.size());
		pending_close.push_back(open_files[index].resource);
		// Only the last dock with the file asks: in another dock the file stays open with its edits.
		if (_is_unsaved(open_files[index]) && DataTableActions::get_history_users(open_files[index].history_id) <= 1) {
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

void DataTableEditor::_close_pending(bool p_save) {
	for (const Ref<Resource> &resource : pending_close) {
		for (uint32_t idx = 0; idx < open_files.size(); idx++) {
			if (open_files[idx].resource != resource) {
				continue;
			}
			if (p_save && _is_unsaved(open_files[idx])) {
				if (_get_extension(resource)) {
					_save_file(open_files[idx]);
				} else {
					EditorNode::get_singleton()->save_resource(resource);
				}
			}
			_close_file(idx);
			break;
		}
	}
	pending_close.clear();
}

void DataTableEditor::_close_dialog_action(const StringName &p_action) {
	if (p_action == StringName("discard")) {
		close_dialog->hide();
		_close_pending(false);
	}
}

void DataTableEditor::_update_side_bar() {
	updating_side_bar = true;
	side_bar->clear();
	TreeItem *root = side_bar->create_item();
	const bool themed = is_inside_tree(); // The icons come with the theme.
	const Ref<Texture2D> table_icon = themed ? get_editor_theme_icon(SNAME("Grid")) : Ref<Texture2D>();
	const Ref<Texture2D> close_icon = themed ? get_editor_theme_icon(SNAME("Close")) : Ref<Texture2D>();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		const OpenFile &file = open_files[idx];
		const String path = file.resource->get_path();
		String file_title = path.is_empty() ? vformat(TTR("[unsaved %s]"), file.resource->get_class()) : path.get_file();
		if (_is_unsaved(file)) {
			file_title += "(*)";
		}
		TreeItem *file_item = side_bar->create_item(root);
		file_item->set_text(0, file_title);
		file_item->set_icon(0, EditorNode::get_singleton()->get_object_icon(file.resource.ptr(), "File"));
		file_item->set_tooltip_text(0, path);
		file_item->set_metadata(0, Vector2i(idx, -1));
		if (close_icon.is_valid()) { // No theme icons while the editor quits.
			file_item->add_button(0, close_icon, 0, false, TTR("Close the file."));
		}
		const String shown_id = file.table.is_valid() ? _get_table_id(file.table->get_location()) : String();
		if ((int)idx == current && shown_id.is_empty()) {
			file_item->select(0);
		}
		// A file with one table of its own (a CSV, a catalog) is that table.
		const bool named = file.locations.size() > 1 || (file.locations.size() == 1 && (file.locations[0].kind == SNAME("document") || file.locations[0].kind == SNAME("ini") || file.locations[0].kind == SNAME("sqlite")));
		for (int table_idx = 0; named && table_idx < file.locations.size(); table_idx++) {
			const DataFileTable::Location &location = file.locations[table_idx];
			const String id = _get_table_id(location);
			const bool shown = file.table.is_valid() && id == shown_id;
			const Ref<DataFileTable> *opened = file.tables.getptr(id);
			const bool pending = opened && (*opened)->has_pending_changes();
			TreeItem *item = side_bar->create_item(file_item);
			item->set_text(0, vformat("%s (%d)", location.name.is_empty() ? TTR("(root)") : location.name, shown ? file.table->get_row_count() : location.row_count) + (pending ? "(*)" : ""));
			item->set_icon(0, table_icon);
			item->set_metadata(0, Vector2i(idx, table_idx));
			if ((int)idx == current && shown) {
				item->select(0);
			}
		}
	}
	updating_side_bar = false;
}

void DataTableEditor::_update_status() {
	const OpenFile *file = current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
	if (mode_switch) {
		mode_switch->set_document(file ? EditorDataDocument::get_for(file->resource) : Ref<EditorDataDocument>(), EditorDataDocument::tables_dock());
		mode_switch->set_unavailable(file && file->data_file.is_valid() ? TTR("This file is too large for the script editor. The dock is its editor.") : String());
	}
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (file) {
		parts.push_back(file->resource->get_path().get_file() + (_is_unsaved(*file) ? "(*)" : ""));
	}
	if (file && file->data_file.is_valid()) {
		const Ref<EditorDataFile> data_file = file->data_file;
		const int64_t rows = data_file->get_table()->get_row_count();
		if (const Ref<DataTableView> view = data_file->get_view(); view.is_valid()) {
			// Paged (#557): the rows of the page are the table, the file has its own count.
			switch (view->get_state()) {
				case DataTableView::STATE_INDEXING:
					parts.push_back(vformat(TTR("Indexing: %d%%"), int(view->get_progress() * 100.0f)));
					break;
				case DataTableView::STATE_SCANNING:
					parts.push_back(vformat(TTR("Scanning: %d%%"), int(view->get_progress() * 100.0f)));
					break;
				case DataTableView::STATE_ERROR:
					parts.push_back(TTR("The file cannot be read"));
					break;
				default:
					// The container's status shows the row count and the paged budget once.
					break;
			}
		} else if (data_file->is_reading_file()) {
			parts.push_back(TTR("Reading the file..."));
		} else if (data_file->is_loading()) {
			parts.push_back(vformat(TTR("Loading: %d rows, %d%%"), rows, int(data_file->get_progress() * 100.0f)));
		} else if (data_file->is_saving()) {
			parts.push_back(vformat(TTR("Saving: %d rows"), rows));
		} else if (data_file->get_load_error() != OK) {
			parts.push_back(vformat(TTR("Loading stopped after %d rows: %s"), rows, error_names[data_file->get_load_error()]));
		} else {
			parts.push_back(vformat(TTR("%d rows (larger than %s)"), rows, String::humanize_size(DataTableLoadTask::get_document_limit())));
		}
	}
	if (file && file->table.is_valid()) {
		const Ref<LocalizationCatalog> catalog = _get_catalog();
		if (catalog.is_valid()) {
			parts.push_back(vformat(TTR("%d keys, %d locales"), catalog->get_key_count(), catalog->get_locales().size()));
		} else {
			parts.push_back(vformat(TTR("%d columns"), file->table->get_column_count()));
		}
		if (!counts.is_empty()) {
			parts.push_back(counts);
		}
		// An edit that could not keep the comments of the file says so, as in the Data Tree dock (#477, #729).
		if (!file->table->get_text_notice().is_empty()) {
			parts.push_back(file->table->get_text_notice());
		}
	}
	container->set_status_message(String("  |  ").join(parts));
	container->update_status();
}

void DataTableEditor::_show_error(Error p_error, const String &p_reason) {
	if (p_error != OK && !p_reason.is_empty()) {
		// A resource table: the resource printed why it refused the edit; its cells show the kept values again.
		message = vformat(TTR("The edit was not applied: %s"), p_reason.replace("\n", " / "));
		return;
	}
	switch (p_error) {
		case OK:
			return;
		case ERR_ALREADY_EXISTS:
			message = TTR("This Key is used by another row: the edit was not applied.");
			break;
		case ERR_INVALID_DATA:
			message = TTR("The file's format cannot hold this edit, it was not applied.");
			break;
		case ERR_INVALID_PARAMETER:
			message = TTR("This table is a single section or node of the file: it keeps its one row, rows are not added or removed.");
			break;
		default:
			message = TTR("The edit was not applied.");
			break;
	}
}

void DataTableEditor::_resource_changed() {
	// A message of an earlier action is stale now.
	message = String();
	_queue_update();
}

void DataTableEditor::_queue_update() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &DataTableEditor::_update).call_deferred();
	}
}

void DataTableEditor::_update() {
	update_queued = false;
	OpenFile *file = _get_current_file();
	for (OpenFile &open_file : open_files) {
		// Databases keep their list (counting the rows of every table is not for every edit).
		if (open_file.data_file.is_valid()) {
			continue; // A file above the document limit is one table: no list below it (its table is no location of a resource).
		}
		if (open_file.locations.is_empty() || !_get_extension(open_file.resource)) {
			open_file.locations = DataFileTable::find_tables(_get_data(open_file));
		}
	}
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
		if (file->table.is_valid() && file->data_file.is_null()) {
			// A table whose last row was removed stays open: rows can be added again and undo stays reachable.
			bool listed = false;
			for (const DataFileTable::Location &location : file->locations) {
				listed = listed || _get_table_id(location) == _get_table_id(file->table->get_location());
			}
			if (!listed) {
				file->locations.push_back(file->table->get_location());
			}
		}
	}
	_update_side_bar();
	const Ref<DataFileTable> table = file ? file->table : Ref<DataFileTable>();
	// A file above the document limit shows the table of its model, growing while it loads.
	const Ref<EditorDataFile> data_file = file ? file->data_file : Ref<EditorDataFile>();
	const Ref<DataTable> shown = table.is_valid() ? table->get_table() : (data_file.is_valid() ? data_file->get_table() : Ref<DataTable>());

	if (grid->get_table() != shown || (!file && container->is_paged())) { // The last paged file closed: let go of its view.
		container->reset_page_size(); // A page size chosen for the last source does not carry over.
		// The source first: set_source() also sets the grid's table (none for a file above the document limit).
		grid->set_source(table);
		container->set_table(shown);
	}
	// A file above the memory budget shows one page of its view (#557): the container pages, sorts and filters it; the
	// edits stay with the dock (DataTableActions.view_*()), so every one is an undo step.
	const Ref<DataTableView> view = data_file.is_valid() ? data_file->get_view() : Ref<DataTableView>();
	if (view.is_valid() && container->get_view() != view) {
		container->attach_view(view);
	}
	// A file above the document limit is edited once it is loaded (#555).
	// A load that stopped with an error holds part of the file: it stays read-only and can't be saved.
	const bool data_file_partial = data_file.is_valid() && data_file->get_load_error() != OK;
	const bool editable = table.is_valid() && !(data_file.is_valid() && data_file->is_loading()) && !data_file_partial;
	container->set_editable(editable);
	grid->set_sortable(!(data_file.is_valid() && data_file->is_loading()));
	// Catalogs edit their locale and note columns through the column menu of the dock.
	grid->set_column_edit(view.is_valid() || _get_catalog().is_valid() ? DataTableGrid::COLUMN_PERMISSION_RESIZE : DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE | DataTableGrid::COLUMN_PERMISSION_RESIZE);
	for (int column = 0; table.is_valid() && column < table->get_column_count(); column++) {
		grid->set_column_editable(column, !table->is_column_read_only(column));
	}
	if (!file) {
		container->set_empty_text(TTR("Open a data file in the FileSystem dock: a CSV file (data or translations), a localization catalog, a database, a .gdtable file, or a JSON, YAML, TOML, INI or XML file with table-shaped data. Double-click it, or use \"Open as Table\" in its context menu."));
	} else if (table.is_null() && data_file.is_null()) {
		// A parse error leaves no data; the Script tab shows where.
		const String error = _get_error(_get_data(*file).ptr());
		container->set_empty_text(error.is_empty() ? TTR("This file has no table-shaped data: an array of dictionaries (JSON, YAML, TOML), INI sections, or XML elements of one tag with attributes or text-only child elements.") : vformat(TTR("The text can't be parsed: %s"), error));
	} else {
		container->set_empty_text(String());
	}
	if (table.is_valid()) {
		const String reason = table->get_last_error_message();
		_show_error(table->take_last_error(), reason); // A write-back that failed (a Key that is taken, a resource that said no).
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = file && undo_redo->has_history(file->history_id) ? undo_redo->get_history_undo_redo(file->history_id) : nullptr;
	container->set_undo_enabled(history && history->has_undo());
	container->set_redo_enabled(history && history->has_redo());
	add_locale_button->set_visible(_get_catalog().is_valid());
	const bool data_file_busy = data_file.is_valid() && (data_file->is_loading() || data_file->is_saving() || data_file_partial || (view.is_valid() && view->get_state() != DataTableView::STATE_READY));
	save_button->set_disabled(!file || data_file_busy);
	file_menu->set_disabled(!file);
	// A file above the document limit has no text (#554); it saves when it is not loading or saving (#555).
	for (PopupMenu *popup : { file_menu->get_popup(), side_bar_menu }) {
		popup->set_item_disabled(popup->get_item_index(FILE_SAVE), data_file_busy);
		popup->set_item_disabled(popup->get_item_index(FILE_OPEN_TEXT), data_file.is_valid());
	}
	table_menu->set_disabled(table.is_null() || view.is_valid());
	table_menu->get_popup()->set_item_disabled(table_menu->get_popup()->get_item_index(TABLE_SAVE_POT), Object::cast_to<TextLocalizationCatalog>(file ? file->resource.ptr() : nullptr) == nullptr);
	schema_picker->set_visible(table.is_valid() && editable && !file->translation && view.is_null());
	schema_picker->set_edited_resource(file ? file->schema : Ref<DataTableSchema>());
	schema_picker->set_source(table, file ? file->resource->get_path() : String());
	// The modules show their tabs and menus for the files they handle.
	for (DataTableEditorExtension *extension : extensions) {
		extension->file_changed(file && extension->handles(file->resource) ? file->resource : Ref<Resource>(), table);
	}
	int visible_tabs = 0;
	for (int tab = 0; tab < tabs->get_tab_count(); tab++) {
		visible_tabs += tabs->is_tab_hidden(tab) ? 0 : 1;
	}
	tabs->set_tabs_visible(visible_tabs > 1);
	if (visible_tabs <= 1) {
		tabs->set_current_tab(0);
	}
	if (table.is_valid() && validate_timer->is_inside_tree()) {
		validate_timer->start();
	}
	_update_status();
}

void DataTableEditor::reload_current_file(const Variant &p_key) {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo->has_history(file->history_id)) {
		undo_redo->clear_history(file->history_id);
	}
	Vector<String> unchanged;
	for (const KeyValue<String, Ref<DataFileTable>> &E : file->tables) {
		if (!E.value->has_pending_changes()) {
			unchanged.push_back(E.key);
		}
	}
	for (const String &id : unchanged) {
		file->tables.erase(id);
	}
	const String shown_id = file->table.is_valid() ? _get_table_id(file->table->get_location()) : String();
	file->locations = DataFileTable::find_tables(_get_data(*file));
	bool found = false;
	DataFileTable::Location target;
	for (const DataFileTable::Location &location : file->locations) {
		if (p_key.get_type() != Variant::NIL ? String(location.key) == String(p_key) : _get_table_id(location) == shown_id) {
			target = location;
			found = true;
			break;
		}
	}
	if (found) {
		_open_table(*file, target);
	} else if (file->table.is_valid()) {
		file->table->get_table()->disconnect_changed(callable_mp(this, &DataTableEditor::_queue_update));
		file->table.unref();
	}
	_queue_update();
}

void DataTableEditor::_validate() {
	const OpenFile *file = _get_current_file();
	const Ref<DataFileTable> table = file ? file->table : Ref<DataFileTable>();
	counts = String();
	// A file above the document limit is not validated: it would copy every row into a Dictionary on the main thread.
	if (table.is_null() || file->data_file.is_valid()) {
		_update_status();
		return;
	}
	// Re-validated after every edit: the issue marks are by row and do not follow inserted rows.
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const CSV *csv = Object::cast_to<CSV>(_get_data(*file).ptr());
	const Ref<DataTableValidation> result = catalog.is_valid() ? _get_catalog_issues(catalog, table) : (file->translation && csv ? csv->validate_translation() : table->get_table()->validate());
	// Missing translations are gaps, counted per locale, not issues (#346). In data CSVs they stay issues.
	table->set_issues(result, file->translation);
	int issue_count = 0;
	HashMap<int, int> missing; // Column -> missing translations.
	for (int idx = 0; result.is_valid() && idx < result->get_issue_count(); idx++) {
		if (file->translation && result->get_issue_kind(idx) == DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED) {
			missing[result->get_issue_column(idx)]++;
		} else {
			issue_count++;
		}
	}
	PackedStringArray missing_counts;
	if (catalog.is_valid()) {
		for (const String &locale : catalog->get_locales()) {
			missing_counts.push_back(LocalizationCatalogSummary::get_missing_text(locale, catalog->get_key_count() - catalog->get_translated_count(locale)));
		}
	} else {
		for (const KeyValue<int, int> &E : missing) {
			if (E.key >= 0 && E.key < table->get_column_count()) {
				missing_counts.push_back(LocalizationCatalogSummary::get_missing_text(table->get_column_name(E.key), E.value));
			}
		}
	}
	counts = LocalizationCatalogSummary::get_issue_text(issue_count, issue_count == 0 ? String() : TTR("hover a marked cell"));
	if (!missing_counts.is_empty()) {
		counts = vformat(TTR("Missing translations: %s"), String(", ").join(missing_counts)) + "  |  " + counts;
	}
	_update_status();
}

void DataTableEditor::_set_row_header(bool p_use, int p_column) {
	OpenFile *file = _get_current_file();
	const Ref<DataFileTable> file_table = _get_table();
	if (!file || file_table.is_null() || file_table->get_table().is_null() || !_can_edit()) {
		return;
	}
	const Ref<DataTable> table = file_table->get_table();
	const int column = p_column >= 0 ? p_column : grid->get_selected_cell().x;
	const StringName old_key = table->get_key_column();
	const StringName new_key = p_use && column >= 0 && column < table->get_column_count() ? table->get_column_name(column) : StringName();
	if (p_use && new_key == StringName()) {
		EditorToaster::get_singleton()->popup_str(TTR("Select a cell of the column that holds the row keys first."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	if (p_use && !DataTable::is_key_type(table->get_column_type(column))) {
		EditorToaster::get_singleton()->popup_str(TTR("A row header column holds String or int keys."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	if (new_key == old_key) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action_for_history(p_use ? TTR("Use Column as Row Header") : TTR("No Row Header"), file->history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(table.ptr(), "set_key_column", new_key);
	undo_redo->add_undo_method(table.ptr(), "set_key_column", old_key);
	undo_redo->commit_action();
}

void DataTableEditor::_table_menu_id_pressed(int p_id) {
	if (_get_view().is_valid()) {
		return; // The Table menu is off for a paged file: Save As would write only the page.
	}
	if (p_id == TABLE_USE_ROW_HEADER || p_id == TABLE_NO_ROW_HEADER) {
		_set_row_header(p_id == TABLE_USE_ROW_HEADER);
		return;
	}
	if (p_id == TABLE_SAVE_POT) {
		pot_dialog->popup_file_dialog();
		return;
	}
	if (p_id == TABLE_NEW_MATRIX) {
		matrix_dialog->popup_centered(Size2(460, 0) * EDSCALE);
		matrix_key_edit->grab_focus();
		matrix_key_edit->select_all();
		return;
	}
	_popup_export_dialog(p_id);
}

void DataTableEditor::_save_pot(const String &p_path) {
	const Ref<TextLocalizationCatalog> catalog = _get_catalog();
	ERR_FAIL_COND(catalog.is_null());
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Cannot write \"%s\"."), p_path), EditorToaster::SEVERITY_WARNING);
		return;
	}
	file->store_string(catalog->to_po());
	file.unref();
	EditorFileSystem::get_singleton()->update_file(p_path); // Listed in the FileSystem dock right away.
}

void DataTableEditor::_matrix_dialog_confirmed() {
	_popup_export_dialog(TABLE_NEW_MATRIX);
}

void DataTableEditor::_popup_export_dialog(int p_id) {
	const OpenFile *file = _get_current_file();
	if (!file && p_id == TABLE_SAVE_AS) {
		return;
	}
	export_format = p_id;
	// Only the formats DataTable.save() writes by the ending (a plugin format has no codec there).
	export_dialog->set_filters(DataTableEditorFormat::get_table_file_filters());
	if (file && file->resource->get_path().is_resource_file()) {
		export_dialog->set_current_path(file->resource->get_path().get_basename() + "_copy.json");
	}
	export_dialog->set_title(p_id == TABLE_NEW ? TTR("New Table") : (p_id == TABLE_NEW_MATRIX ? TTR("New Matrix Table") : TTR("Save Table As")));
	export_dialog->popup_file_dialog();
}

void DataTableEditor::_file_menu_id_pressed(int p_id) {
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

void DataTableEditor::_side_bar_selected() {
	TreeItem *item = side_bar->get_selected();
	if (updating_side_bar || !item) {
		return;
	}
	const Vector2i position = item->get_metadata(0);
	if (position.x < 0 || position.x >= (int)open_files.size()) {
		return;
	}
	if (position.x != current) {
		current = position.x;
		message = String();
	}
	OpenFile &file = open_files[current];
	if (position.y >= 0 && position.y < file.locations.size() && (file.table.is_null() || _get_table_id(file.locations[position.y]) != _get_table_id(file.table->get_location()))) {
		_open_table(file, file.locations[position.y]);
		message = String();
	}
	_queue_update();
}

void DataTableEditor::_side_bar_menu_requested(const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::RIGHT) {
		side_bar_menu->set_position(side_bar->get_screen_position() + p_position);
		side_bar_menu->reset_size();
		side_bar_menu->popup();
	}
}

void DataTableEditor::_side_bar_button_clicked(TreeItem *p_item, int p_column, int p_id, int p_mouse_button) {
	const Vector2i position = p_item->get_metadata(0);
	if (p_mouse_button == (int)MouseButton::LEFT) {
		_request_close({ position.x });
	}
}

void DataTableEditor::_resource_saved(Object *p_resource) {
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource.ptr() != p_resource) {
			continue;
		}
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		if (undo_redo->has_history(open_files[idx].history_id)) {
			undo_redo->set_history_as_saved(open_files[idx].history_id);
		}
		if (open_files[idx].table.is_valid()) {
			open_files[idx].table->clear_text_notice(); // The saved file is the encoded data now.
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

void DataTableEditor::_schema_changed(const Ref<Resource> &p_schema) {
	OpenFile *file = _get_current_file();
	if (file) {
		file->schema = p_schema;
		if (file->table.is_valid()) {
			file->table->set_hint_schema(file->schema);
		}
		_queue_update();
	}
}

void DataTableEditor::_grid_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key_event = p_event;
	if (key_event.is_null() || !key_event->is_pressed() || key_event->is_echo()) {
		return; // Shortcuts match released keys too: Ctrl+S would save twice.
	}
	if (ED_IS_SHORTCUT("editor/save_scene", p_event)) {
		_save();
		grid->accept_event();
	}
}

void DataTableEditor::_file_moved(const String &p_old_file, const String &p_new_file) {
	for (OpenFile &file : open_files) {
		for (const KeyValue<String, Ref<DataFileTable>> &E : file.tables) {
			if (_get_extension(file.resource) && !E.value->has_pending_changes()) {
				E.value->reload(); // A database table reads its file by path.
			}
		}
	}
	_queue_update(); // The resources have their new paths (also for moved folders).
}

void DataTableEditor::_file_removed(const String &p_file) {
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path() == p_file) {
			_close_file(idx);
		}
	}
}

void DataTableEditor::_folder_removed(const String &p_folder) {
	const String folder = p_folder.ends_with("/") ? p_folder : p_folder + "/";
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path().begins_with(folder)) {
			_close_file(idx);
		}
	}
}

void DataTableEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		if (FileSystemDock::get_singleton()) {
			FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &DataTableEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("folder_moved"), callable_mp(this, &DataTableEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &DataTableEditor::_file_removed));
			FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &DataTableEditor::_folder_removed));
		}
		EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &DataTableEditor::_resource_saved));
	} else if (p_what == NOTIFICATION_THEME_CHANGED) {
		save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
		DataTableActions::style_toolbar(container, this);
		_update_side_bar(); // The icons.
	}
}

void DataTableEditor::_restore_focus(ObjectID p_focus_owner) {
	// Opening a file raises the dock without taking the keyboard focus (#464): if it moved into the dock while
	// the table was built and shown, it goes back to where the user was.
	Control *previous = ObjectDB::get_instance<Control>(p_focus_owner);
	const Viewport *viewport = get_viewport();
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (previous && previous->is_visible_in_tree() && focus_owner && is_ancestor_of(focus_owner)) {
		previous->grab_focus(true);
	}
}

void DataTableEditor::save_layout_to_config(Ref<ConfigFile> &p_layout, const String &p_section) const {
	p_layout->set_value(p_section, "files_split_offset", split->get_split_offset());
}

void DataTableEditor::load_layout_from_config(const Ref<ConfigFile> &p_layout, const String &p_section) {
	split->set_split_offset(p_layout->get_value(p_section, "files_split_offset", split->get_split_offset()));
}

void DataTableEditor::edit(const Ref<Resource> &p_resource, const Variant &p_document_key) {
	if (p_resource.is_null()) {
		return;
	}
	const bool has_key = p_document_key.get_type() != Variant::NIL;
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (focus_owner && !is_ancestor_of(focus_owner)) {
		// After this frame's deferred updates (the table is shown deferred) and the dock is shown.
		const Callable restore_focus = callable_mp(this, &DataTableEditor::_restore_focus).bind(focus_owner->get_instance_id());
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
		if (!can_edit(p_resource.ptr()) && !(has_key && DataTreeEditor::can_edit(p_resource.ptr()))) {
			if (p_resource->is_class("SQLiteDatabase") && p_resource->is_built_in() && sqlite_save_hint_shown != p_resource->get_instance_id()) {
				sqlite_save_hint_shown = p_resource->get_instance_id();
				EditorToaster::get_singleton()->popup_str(TTR("Save the database to a .db file first."), EditorToaster::SEVERITY_WARNING);
			}
			return;
		}
		open_files.push_back(OpenFile());
		OpenFile &file = open_files[open_files.size() - 1];
		file.resource = p_resource;
		file.history_id = DataTableActions::acquire_history(p_resource);
		const Ref<TextFile> text_file = _is_plain_text_file(p_resource.ptr()) ? Ref<TextFile>(p_resource) : Ref<TextFile>();
		if (text_file.is_valid()) {
			// Translation CSVs open as TextFile: parsed with the delimiter of their import settings.
			Ref<ConfigFile> import_config;
			import_config.instantiate();
			file.text_csv.instantiate();
			if (import_config->load(path + ".import") == OK) {
				const int delimiter = (int)import_config->get_value("params", "delimiter", 0);
				file.text_csv->set_delimiter(delimiter == 1 ? ";" : (delimiter == 2 ? "\t" : ","));
			}
			file.synced_text = text_file->get_text();
			file.text_csv->parse(file.synced_text, true);
		}
		const Ref<Resource> file_data = _get_data(file);
		const CSV *csv = Object::cast_to<CSV>(file_data.ptr());
		const bool catalog = Object::cast_to<LocalizationCatalog>(p_resource.ptr()) != nullptr;
		file.translation = catalog || (csv && is_translation_csv(csv));
		file.modified_time = catalog && path.is_resource_file() ? FileAccess::get_modified_time(path) : 0;
		if (!file.translation) {
			file.schema = EditorDataTableSchemaLookup::find_schema(path);
		}
		file.locations = DataFileTable::find_tables(file_data);
		if (file.locations.is_empty() && !has_key) {
			open_files.remove_at(open_files.size() - 1);
			return;
		}
		if (!file.locations.is_empty()) {
			_open_table(file, file.locations[0]);
		}
		file_data->connect_changed(callable_mp(this, &DataTableEditor::_resource_changed));
		index = open_files.size() - 1;
	}
	current = index;
	OpenFile &opened_file = open_files[index];
	if (opened_file.schema.is_null() && !opened_file.translation) {
		// Listed since the file was opened (a schema made in the other dock).
		opened_file.schema = EditorDataTableSchemaLookup::find_schema(path);
		if (opened_file.schema.is_valid() && opened_file.table.is_valid()) {
			opened_file.table->set_hint_schema(opened_file.schema);
		}
	}
	if (has_key) {
		// Any container of the file: the shape rule makes a table of it, also when find_tables() lists none.
		DataFileTable::Location target;
		target.kind = SNAME("document");
		target.key = p_document_key;
		target.name = String(p_document_key);
		for (const DataFileTable::Location &location : opened_file.locations) {
			if (location.kind == target.kind && String(location.key) == String(p_document_key)) {
				target = location;
				break;
			}
		}
		_open_table(opened_file, target);
	}
	message = String();
	if (large && !_get_extension(p_resource)) {
		message = vformat(TTR("Large file (%s): each edit keeps a copy of the text for undo."), String::humanize_size(FileAccess::get_size(path)));
	}
	_queue_update();
}

bool DataTableEditor::_open_large_file(const String &p_path) {
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].data_file.is_valid() && open_files[idx].data_file->get_path() == p_path) {
			current = idx;
			message = String();
			_queue_update();
			return true;
		}
	}
	const Ref<EditorDataFile> data_file = EditorDataFile::open(p_path);
	if (data_file.is_null()) {
		return false;
	}
	open_files.push_back(OpenFile());
	OpenFile &file = open_files[open_files.size() - 1];
	file.resource = data_file->get_table();
	file.data_file = data_file;
	file.table = data_file->get_file_table();
	file.history_id = DataTableActions::acquire_history(file.resource);
	// Every appended chunk emits `changed`: the dock redraws at most once per frame.
	file.resource->connect_changed(callable_mp(this, &DataTableEditor::_resource_changed));
	data_file->connect(SNAME("load_finished"), callable_mp(this, &DataTableEditor::_load_finished).bind(p_path));
	if (const Ref<DataTableView> view = data_file->get_view(); view.is_valid()) {
		// The page changes with every sort, filter and page turn: redraw once per frame.
		view->connect(SNAME("state_changed"), callable_mp(this, &DataTableEditor::_queue_update).unbind(1));
		view->connect(SNAME("progressed"), callable_mp(this, &DataTableEditor::_queue_update).unbind(1));
	}
	data_file->connect(SNAME("save_finished"), callable_mp(this, &DataTableEditor::_large_file_saved).bind(file.history_id, p_path));
	current = open_files.size() - 1;
	message = String();
	_queue_update();
	return true;
}

void DataTableEditor::_load_finished(Error p_error, const String &p_path) {
	if (p_error != OK && p_error != ERR_SKIP) {
		// Not silent: a large file that is no table (or broken) says why.
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" can't be shown as a table: %s."), p_path.get_file(), error_names[p_error]), EditorToaster::SEVERITY_WARNING);
	}
	_queue_update();
}

void DataTableEditor::_large_file_saved(Error p_error, int p_history_id, const String &p_path) {
	if (p_error != OK) {
		EditorUndoRedoManager::get_singleton()->set_history_as_unsaved(p_history_id);
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" could not be saved: %s. The file on disk is unchanged."), p_path.get_file(), error_names[p_error]), EditorToaster::SEVERITY_ERROR);
	} else if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	_queue_update();
}

DataTableEditor::DataTableEditor() {
	singleton = this;
	set_name(TTRC("Data Tables"));
	set_icon_name("Grid");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_data_table_bottom_panel", TTRC("Toggle Data Tables Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	split = memnew(HSplitContainer);
	add_child(split);

	// The open files with their tables.
	side_bar = memnew(Tree);
	side_bar->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	side_bar->set_hide_root(true);
	side_bar->set_allow_rmb_select(true);
	side_bar->set_tooltip_text(TTR("Open data files with their tables. Each file has its own undo history. Right-click shows more."));
	side_bar->connect(SceneStringName(item_selected), callable_mp(this, &DataTableEditor::_side_bar_selected));
	side_bar->connect("item_mouse_selected", callable_mp(this, &DataTableEditor::_side_bar_menu_requested));
	side_bar->connect("button_clicked", callable_mp(this, &DataTableEditor::_side_bar_button_clicked));
	split->add_child(side_bar);

	// The rows of the table; the modules add tabs next to them (the tab bar shows only then).
	tabs = memnew(TabContainer);
	tabs->set_h_size_flags(SIZE_EXPAND_FILL);
	tabs->set_tabs_visible(false);
	split->add_child(tabs);

	grid = memnew(EditorDataTableGrid);
	container = memnew(DataTableContainer(grid));
	container->set_name(TTRC("Rows"));
	container->set_toolbar_buttons(DataTableContainer::TOOLBAR_ADD_ROW | DataTableContainer::TOOLBAR_REMOVE_ROWS | DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO);
	container->connect("undo_requested", callable_mp(this, &DataTableEditor::_undo_requested));
	container->connect("redo_requested", callable_mp(this, &DataTableEditor::_redo_requested));
	tabs->add_child(container);

	// The toolbar of the container (add, remove, undo, redo) gets the menus in front and the file actions after.
	HFlowContainer *toolbar = container->get_toolbar();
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
		popup->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableEditor::_file_menu_id_pressed));
	}
	toolbar->add_child(file_menu);
	toolbar->move_child(file_menu, 0);

	table_menu = memnew(MenuButton);
	table_menu->set_text(TTR("Table"));
	table_menu->set_flat(false);
	table_menu->set_theme_type_variation("FlatMenuButton");
	table_menu->get_popup()->add_item(TTR("New Table..."), TABLE_NEW);
	table_menu->get_popup()->add_item(TTR("New Matrix Table..."), TABLE_NEW_MATRIX);
	table_menu->get_popup()->add_item(TTR("Save Table As..."), TABLE_SAVE_AS);
	table_menu->get_popup()->add_item(TTR("Save POT..."), TABLE_SAVE_POT);
	table_menu->get_popup()->set_item_tooltip(table_menu->get_popup()->get_item_index(TABLE_SAVE_POT), TTR("Writes a gettext template of the keys, contexts, plural keys and translator notes."));
	table_menu->get_popup()->add_separator();
	table_menu->get_popup()->add_item(TTR("Use Column as Row Header"), TABLE_USE_ROW_HEADER);
	table_menu->get_popup()->add_item(TTR("No Row Header"), TABLE_NO_ROW_HEADER);
	table_menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableEditor::_table_menu_id_pressed));
	toolbar->add_child(table_menu);
	toolbar->move_child(table_menu, 1);
	mode_switch = memnew(FileDataModeSwitch); // View Mode and Edit Mode, at the left of the toolbar (#871).
	toolbar->add_child(mode_switch);
	toolbar->move_child(mode_switch, 0);

	save_button = DataTableActions::make_tool_button(TTR("Save the file (Ctrl+S in the table)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DataTableEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));

	locale_dialog = memnew(EditorLocaleDialog);
	locale_dialog->connect("locale_selected", callable_mp(this, &DataTableEditor::_add_catalog_locale));
	add_child(locale_dialog);
	add_locale_button = DataTableActions::make_tool_button(TTR("Pick a language and optionally a script and country; the locale becomes a column. Right-click a column title for the other column actions."));
	add_locale_button->set_text(TTR("Add Locale..."));
	add_locale_button->set_visible(false);
	add_locale_button->connect(SceneStringName(pressed), callable_mp(locale_dialog, &EditorLocaleDialog::popup_locale_dialog));
	toolbar->add_child(add_locale_button);

	schema_picker = memnew(EditorDataSchemaPicker);
	schema_picker->connect("resource_changed", callable_mp(this, &DataTableEditor::_schema_changed));
	toolbar->add_child(schema_picker);

	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (DataTableActions).
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
	grid->set_sortable(true);
	grid->set_row_header(DataTableGrid::ROW_HEADER_AUTO);
	grid->set_column_types_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell (a list of texts: one per line, Ctrl+Enter applies), Insert adds a row, Delete removes the selected rows. Double-click a column title to rename it, click its type to change it, right-click it for the column actions."));
	grid->connect("cell_edited", callable_mp(this, &DataTableEditor::_cell_edited));
	grid->connect("cell_activated", callable_mp(this, &DataTableEditor::_cell_activated));
	grid->connect("cells_pasted", callable_mp(this, &DataTableEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &DataTableEditor::_row_add_requested));
	grid->connect("row_drop_requested", callable_mp(this, &DataTableEditor::_row_drop_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &DataTableEditor::_rows_removal_requested));
	grid->connect("column_title_clicked", callable_mp(this, &DataTableEditor::_column_title_clicked));
	grid->connect("column_edit_requested", callable_mp(this, &DataTableEditor::_column_edit_requested));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &DataTableEditor::_grid_gui_input));
	grid->connect(SceneStringName(mouse_entered), callable_mp(this, &DataTableEditor::_sync_from_text_file));

	catalog_column_menu = memnew(PopupMenu);
	catalog_column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableEditor::_column_menu_id_pressed));
	add_child(catalog_column_menu);

	// Validation runs once after a burst of edits, not per edit (large files).
	validate_timer = memnew(Timer);
	validate_timer->set_one_shot(true);
	validate_timer->set_wait_time(0.3);
	validate_timer->connect("timeout", callable_mp(this, &DataTableEditor::_validate));
	add_child(validate_timer);

	column_dialog = memnew(ConfirmationDialog);
	column_dialog->set_title(TTR("Add Note Column"));
	VBoxContainer *column_vbox = memnew(VBoxContainer);
	column_dialog->add_child(column_vbox);
	column_vbox->add_child(memnew(Label(TTR("Column name:"))));
	column_name_edit = memnew(LineEdit);
	column_vbox->add_child(column_name_edit);
	column_dialog->register_text_enter(column_name_edit);
	column_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTableEditor::_column_dialog_confirmed));
	add_child(column_dialog);

	// New Matrix Table: the name and type of the key column, the type of the values and the size.
	matrix_dialog = memnew(ConfirmationDialog);
	matrix_dialog->set_title(TTR("New Matrix Table"));
	matrix_dialog->set_ok_button_text(TTR("Create and Save..."));
	GridContainer *matrix_grid = memnew(GridContainer);
	matrix_grid->set_columns(2);
	matrix_dialog->add_child(matrix_grid);
	matrix_grid->add_child(memnew(Label(TTR("Key column:"))));
	matrix_key_edit = memnew(LineEdit);
	matrix_key_edit->set_text("Key");
	matrix_key_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	matrix_dialog->register_text_enter(matrix_key_edit);
	matrix_grid->add_child(matrix_key_edit);
	matrix_grid->add_child(memnew(Label(TTR("Key type:"))));
	matrix_key_type = memnew(OptionButton);
	matrix_key_type->add_item(TTR("String"), Variant::STRING);
	matrix_key_type->add_item(TTR("Int"), Variant::INT);
	matrix_grid->add_child(matrix_key_type);
	matrix_grid->add_child(memnew(Label(TTR("Value type:"))));
	matrix_value_type = memnew(OptionButton);
	for (const Variant::Type type : { Variant::FLOAT, Variant::INT, Variant::BOOL, Variant::STRING, Variant::COLOR, Variant::VECTOR2 }) {
		matrix_value_type->add_item(Variant::get_type_name(type), type);
	}
	matrix_grid->add_child(matrix_value_type);
	matrix_grid->add_child(memnew(Label(TTR("Row keys:"))));
	matrix_row_keys = memnew(LineEdit);
	matrix_row_keys->set_placeholder(TTR("a, b, c"));
	matrix_row_keys->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	matrix_row_keys->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	matrix_grid->add_child(matrix_row_keys);
	matrix_grid->add_child(memnew(Label(TTR("Column keys:"))));
	matrix_column_keys = memnew(LineEdit);
	matrix_column_keys->set_placeholder(TTR("x, y, z"));
	matrix_column_keys->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	matrix_grid->add_child(matrix_column_keys);
	matrix_grid->add_child(memnew(Label(TTR("Rows (without row keys):"))));
	matrix_rows = memnew(SpinBox);
	matrix_rows->set_min(1);
	matrix_rows->set_max(10000);
	matrix_rows->set_value(2);
	matrix_grid->add_child(matrix_rows);
	matrix_grid->add_child(memnew(Label(TTR("Columns (without column keys):"))));
	matrix_columns = memnew(SpinBox);
	matrix_columns->set_min(1);
	matrix_columns->set_max(1000);
	matrix_columns->set_value(2);
	matrix_grid->add_child(matrix_columns);
	matrix_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTableEditor::_matrix_dialog_confirmed));
	add_child(matrix_dialog);

	// Like the script editor: unsaved changes are saved, discarded or the close is canceled.
	close_dialog = memnew(ConfirmationDialog);
	close_dialog->set_title(TTR("Unsaved Changes"));
	close_dialog->set_ok_button_text(TTR("Save"));
	close_dialog->add_button(TTR("Discard"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "discard");
	close_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTableEditor::_close_pending).bind(true));
	close_dialog->connect("custom_action", callable_mp(this, &DataTableEditor::_close_dialog_action));
	add_child(close_dialog);

	export_dialog = memnew(EditorFileDialog);
	export_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	export_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	export_dialog->connect("file_selected", callable_mp(this, &DataTableEditor::_export));
	add_child(export_dialog);

	pot_dialog = memnew(EditorFileDialog);
	pot_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
	pot_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	pot_dialog->add_filter("*.pot", TTR("gettext Template"));
	pot_dialog->connect("file_selected", callable_mp(this, &DataTableEditor::_save_pot));
	add_child(pot_dialog);

	// Open files follow external changes: deleted ones close, catalogs reload (#403).
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &DataTableEditor::_filesystem_changed));

	// The modules add their tabs and menus.
	for (const DataTableEditorExtension::CreateFunc create : extension_factories) {
		extensions.push_back(create(this));
	}

	_update();
}

DataTableEditor::~DataTableEditor() {
	for (const OpenFile &file : open_files) {
		if (_get_data(file).is_valid()) {
			_get_data(file)->disconnect_changed(callable_mp(this, &DataTableEditor::_resource_changed));
		}
		if (file.table.is_valid()) {
			file.table->get_table()->disconnect_changed(callable_mp(this, &DataTableEditor::_queue_update));
		}
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

bool DataTableEditor::open_large(const String &p_path, bool p_toast) {
	if (!EditorDataFile::is_large(p_path)) {
		return false;
	}
	DataTableEditor *data_table_editor = DataTableEditor::get_singleton();
	if (data_table_editor == nullptr || !data_table_editor->_open_large_file(p_path)) {
		return false; // The caller opens the file as before (the console has the error).
	}
	data_table_editor->make_visible();
	if (p_toast) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" is larger than the document limit: it opens in the Data Tables dock."), p_path.get_file()), EditorToaster::SEVERITY_INFO);
	}
	return true;
}

void EditorContextMenuPluginDataTable::_open_text(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	// A file above the document limit is too large for the text editor (a 14 MiB line hangs it): the dock shows it.
	if (EditorDataFile::is_large(selected[0])) {
		const String size = String::humanize_size(FileAccess::get_size(selected[0]));
		if (DataTableEditor::open_large(selected[0])) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" is too large for the text editor (%s); it opens in the Data Tables dock."), selected[0].get_file(), size), EditorToaster::SEVERITY_INFO);
		} else {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" is too large for the text editor (%s) and can't be opened as a table."), selected[0].get_file(), size), EditorToaster::SEVERITY_WARNING);
		}
		return;
	}
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	if (resource.is_valid() && ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(resource, true)) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void EditorContextMenuPluginDataTable::_open_data_table(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	if (DataTableEditor::open_large(selected[0], false)) {
		return;
	}
	// Any table, also of INI files and translation CSVs: the item names the dock it opens.
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	DataTableEditor *data_table_editor = DataTableEditor::get_singleton();
	if (data_table_editor && DataTableEditor::can_edit(resource.ptr())) {
		data_table_editor->edit(resource);
		data_table_editor->make_visible();
		return;
	}
	String message = vformat(TTR("\"%s\" has no table-shaped data."), selected[0].get_file());
	const TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr());
	const String error = format ? format->get_error_message() : String();
	if (resource.is_null() || !error.is_empty()) {
		message = vformat(TTR("\"%s\" can't be parsed: %s"), selected[0].get_file(), error);
	}
	EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
}

void EditorContextMenuPluginDataTable::_open_data_tree(const Dictionary &p_data) {
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	ERR_FAIL_COND(selected.size() != 1);
	if (DataTableEditor::open_large(selected[0], true)) {
		return;
	}
	const Ref<Resource> resource = ResourceLoader::load(selected[0]);
	DataTreeEditor *data_tree_editor = DataTreeEditor::get_singleton();
	if (data_tree_editor && DataTreeEditor::can_edit(resource.ptr())) {
		data_tree_editor->edit(resource);
		data_tree_editor->make_visible();
		return;
	}
	EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" has no data tree (a CSV needs the header Path,Key,Value)."), selected[0].get_file()), EditorToaster::SEVERITY_WARNING);
}

void EditorContextMenuPluginDataTable::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	const PackedStringArray selected = p_data.get("selected_files", PackedStringArray());
	if (selected.size() != 1) {
		return;
	}
	// By the type the file loads as, without loading it (a large file opens only when the item is used).
	const String type = ResourceLoader::get_resource_type(selected[0]);
	Control *gui_base = EditorNode::get_singleton()->get_gui_base();
	if (type == "SQLiteDatabase" || type == "DataTable") {
		add_context_menu_item(TTR("Open as Table"), callable_mp(this, &EditorContextMenuPluginDataTable::_open_data_table), gui_base->get_editor_theme_icon(SNAME("Grid")));
		return;
	}
	if (!ClassDB::is_parent_class(type, "TextDataFile")) {
		return;
	}
	add_context_menu_item(TTR("Open as Text"), callable_mp(this, &EditorContextMenuPluginDataTable::_open_text), gui_base->get_editor_theme_icon(SNAME("TextFile")));
	add_context_menu_item(TTR("Open as Table"), callable_mp(this, &EditorContextMenuPluginDataTable::_open_data_table), gui_base->get_editor_theme_icon(SNAME("Grid")));
	// A CSV has a data tree only in path form: the first line is read, the file is not loaded.
	if (!ClassDB::is_parent_class(type, "CSV") || has_path_header(selected[0])) {
		add_context_menu_item(TTR("Open as Tree"), callable_mp(this, &EditorContextMenuPluginDataTable::_open_data_tree), gui_base->get_editor_theme_icon(SNAME("Tree")));
	}
}

bool EditorContextMenuPluginDataTable::has_path_header(const String &p_path) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	const String line = file->get_line().trim_prefix(String::chr(0xFEFF)).strip_edges();
	for (const String &delimiter : { String(","), String(";"), String("\t") }) {
		const PackedStringArray header = line.split(delimiter);
		if (header.size() == 3 && header[0].strip_edges().to_lower() == "path" && header[1].strip_edges().to_lower() == "key" && header[2].strip_edges().to_lower() == "value") {
			return true; // CSVTreeAdapter::is_path_form() on the loaded file.
		}
	}
	return false;
}

void DataTableEditorPlugin::edit(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		data_table_editor->edit(Ref<Resource>(resource));
	}
}

bool DataTableEditorPlugin::handles(Object *p_object) const {
	// Data text files with a table open in the Tables dock (#873); this dock keeps catalogs, databases and resources.
	if (FileDataTablesDock::can_show(p_object)) {
		return false;
	}
	return DataTableEditor::can_open_automatically(p_object);
}

void DataTableEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the side bar while other objects are edited (ARCHITECTURE.md 7.3).
	if (p_visible) {
		data_table_editor->make_visible();
	}
}

DataTableEditorPlugin::DataTableEditorPlugin() {
	data_table_editor = memnew(DataTableEditor);
	data_table_editor->set_custom_minimum_size(Size2(0, 250) * EDSCALE);
	EditorDockManager::get_singleton()->add_dock(data_table_editor);
	data_table_editor->close();

	context_menu_plugin.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, context_menu_plugin);
}
