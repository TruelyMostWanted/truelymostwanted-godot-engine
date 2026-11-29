/**************************************************************************/
/*  csv_table_editor.cpp                                                  */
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

#include "csv_table_editor.h"

#include "core/input/input_event.h"
#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_grid.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/script/data_schema_lookup.h"
#include "editor/script/script_editor_base.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "editor/translations/editor_locale_dialog.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/text_edit.h"
#include "scene/main/timer.h"
#include "scene/resources/text_file.h"

Ref<Resource> CSVTableEditor::_get_edited() const {
	if (catalog.is_valid()) {
		return catalog;
	}
	return text_file.is_valid() ? Ref<Resource>(text_file) : Ref<Resource>(csv);
}

bool CSVTableEditor::_is_unsaved() const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return history_id != 0 && undo_redo->has_history(history_id) && undo_redo->is_history_unsaved(history_id);
}

void CSVTableEditor::_sync_from_text_file() {
	if (text_file.is_valid() && text_file->get_text() != synced_text) {
		synced_text = text_file->get_text();
		csv->parse(synced_text, true);
	}
}

void CSVTableEditor::_set_message(const String &p_message) {
	message = p_message;
	_update_status();
}

bool CSVTableEditor::_can_edit() {
	if (table.is_null() || table->get_location().kind == SNAME("csv_reader")) {
		return false;
	}
	if (catalog.is_valid()) {
		return true; // Edited as a resource, no text editor to keep in sync.
	}
	if (text_file.is_valid()) {
		// A TextFile is only updated when its text editor saves: unsaved text must not be overwritten.
		TextEditorBase *text_editor = DataTableActions::get_text_editor(text_file);
		const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
		if (text_edit && text_edit->get_text() != text_file->get_text()) {
			_set_message(TTR("The text editor has unsaved changes of this file. Save or discard them before editing the table."));
			return false;
		}
		_sync_from_text_file();
	} else {
		// Takes over text typed since the text editor's last idle parse, so the table edits the current text.
		(void)DataTableActions::take_over_text(csv);
	}
	if (!csv->get_error_message().is_empty()) {
		_set_message(vformat(TTR("Fix the CSV text first: %s"), csv->get_error_message()));
		return false;
	}
	return true;
}

void CSVTableEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit() || p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return;
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		_set_message(TTR("Set the key of the new row first."));
		return;
	}
	DataTableActions::set_cells(history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value });
}

void CSVTableEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_can_edit()) {
		return;
	}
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
		DataTableActions::set_cells(history_id, table, rows, columns, values, TTR("Paste Cells"));
	}
}

void CSVTableEditor::_row_add_requested(int p_row) {
	if (!_can_edit()) {
		return;
	}
	// Catalogs append keys: a new key is added at the end.
	const int row = DataTableActions::insert_row(history_id, table, p_row);
	if (row >= 0 && row < table->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void CSVTableEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit()) {
		DataTableActions::remove_rows(history_id, table, p_rows);
	}
}

void CSVTableEditor::_add_row() {
	if (table.is_valid()) {
		const Vector2i cell = grid->get_selected_cell();
		_row_add_requested(cell.y >= 0 ? cell.y + 1 : table->get_row_count());
	}
}

void CSVTableEditor::_remove_rows() {
	const PackedInt32Array rows = grid->get_selected_rows();
	if (rows.is_empty()) {
		_set_message(catalog.is_valid() ? TTR("Select the keys to remove first.") : TTR("Select the rows to remove first."));
		return;
	}
	_rows_removal_requested(rows);
}

void CSVTableEditor::_undo_redo(bool p_redo) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (history_id == 0 || !undo_redo->has_history(history_id)) {
		return;
	}
	UndoRedo *history = undo_redo->get_history_undo_redo(history_id);
	const String action = p_redo ? (history->has_redo() ? history->get_action_name(history->get_current_action() + 1) : String()) : history->get_current_action_name();
	if (p_redo ? undo_redo->redo_history(history_id) : undo_redo->undo_history(history_id)) {
		message = vformat(p_redo ? TTR("Redo: %s") : TTR("Undo: %s"), action);
	}
	_changed();
}

void CSVTableEditor::_add_catalog_note(const String &p_name) {
	// A translator note column; the `_` is optional. Locales come from the locale dialog.
	const String note = p_name.strip_edges().trim_prefix("_");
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
	undo_redo->create_action_for_history(TTR("Add Note Column"), history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(catalog.ptr(), "set_note", catalog->get_key(0), String(), catalog->get_key_context(0), note);
	undo_redo->add_undo_property(catalog.ptr(), "data", catalog->get("data"));
	undo_redo->commit_action();
}

void CSVTableEditor::_add_catalog_locale(const String &p_locale) {
	if (catalog.is_null() || p_locale.is_empty()) {
		return;
	}
	if (catalog->has_locale(p_locale)) {
		_set_message(vformat(TTR("The catalog has the locale \"%s\" already."), p_locale));
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action_for_history(TTR("Add Locale"), history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(catalog.ptr(), "add_locale", p_locale);
	undo_redo->add_undo_method(catalog.ptr(), "remove_locale", p_locale);
	undo_redo->commit_action();
}

void CSVTableEditor::_remove_catalog_locale(const String &p_locale) {
	if (catalog.is_null() || !catalog->has_locale(p_locale)) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action_for_history(vformat(TTR("Remove Locale %s"), p_locale), history_id);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(catalog.ptr(), "remove_locale", p_locale);
	// The whole catalog: its texts and plural forms of the locale come back in their place.
	undo_redo->add_undo_property(catalog.ptr(), "data", catalog->get("data"));
	undo_redo->commit_action();
}

void CSVTableEditor::_column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button != (int)MouseButton::RIGHT || table.is_null() || !grid->is_editable()) {
		return;
	}
	menu_column = p_column;
	header_menu->clear();
	if (catalog.is_valid()) {
		header_menu->add_item(TTR("Add Locale..."), HEADER_ADD_LOCALE);
		header_menu->add_item(TTR("Add Note Column..."), HEADER_ADD_NOTE);
		const String locale = p_column >= 0 ? String(table->get_column_name(p_column)) : String();
		if (catalog->has_locale(locale)) {
			header_menu->add_separator();
			header_menu->add_item(vformat(TTR("Remove Locale \"%s\" from Catalog"), locale), HEADER_REMOVE_LOCALE);
		}
	} else {
		header_menu->add_item(TTR("Add Column..."), HEADER_ADD_COLUMN);
		if (p_column >= 0) {
			header_menu->add_item(TTR("Rename Column..."), HEADER_RENAME_COLUMN);
			header_menu->add_separator();
			header_menu->add_item(TTR("Remove Column"), HEADER_REMOVE_COLUMN);
		}
	}
	header_menu->set_position(grid->get_screen_position() + p_position);
	header_menu->reset_size();
	header_menu->popup();
}

void CSVTableEditor::_header_menu_id_pressed(int p_id) {
	switch (p_id) {
		case HEADER_ADD_LOCALE:
			locale_dialog->popup_locale_dialog();
			break;
		case HEADER_REMOVE_LOCALE:
			_remove_catalog_locale(table->get_column_name(menu_column));
			break;
		case HEADER_REMOVE_COLUMN:
			if (_can_edit()) {
				DataTableActions::remove_column(history_id, table, menu_column);
			}
			break;
		default: {
			name_dialog_action = p_id;
			name_dialog->set_title(p_id == HEADER_ADD_NOTE ? TTR("Add Note Column") : (p_id == HEADER_RENAME_COLUMN ? TTR("Rename Column") : TTR("Add Column")));
			name_edit->set_placeholder(p_id == HEADER_ADD_NOTE ? TTR("A translator note, such as \"max_length\"") : TTR("A locale such as \"de\", or a note such as \"_comment\""));
			name_edit->set_text(p_id == HEADER_RENAME_COLUMN ? String(table->get_column_name(menu_column)) : String());
			name_dialog->popup_centered(Size2(360, 0) * EDSCALE);
			name_edit->select_all();
			name_edit->grab_focus();
		} break;
	}
}

void CSVTableEditor::_name_dialog_confirmed() {
	const String entered = name_edit->get_text().strip_edges();
	if (entered.is_empty()) {
		return;
	}
	if (name_dialog_action == HEADER_ADD_NOTE) {
		_add_catalog_note(entered);
	} else if (_can_edit()) {
		if (table->find_column(entered) >= 0) {
			_set_message(vformat(TTR("The table has a column \"%s\" already."), entered));
		} else if (name_dialog_action == HEADER_RENAME_COLUMN) {
			DataTableActions::rename_column(history_id, table, menu_column, entered);
		} else {
			DataTableActions::add_column(history_id, table, entered, Variant::STRING, menu_column + 1);
		}
	}
}

bool CSVTableEditor::_can_drop_resource(const Point2 &p_point, const Variant &p_data) const {
	// Resource catalogs: a resource dropped on a key or locale cell writes its path (#391).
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

void CSVTableEditor::_drop_resource(const Point2 &p_point, const Variant &p_data) {
	if (!_can_drop_resource(p_point, p_data)) {
		return;
	}
	const Dictionary drop_data = p_data;
	String path;
	if (String(drop_data.get("type", String())) == "files") {
		path = PackedStringArray(drop_data["files"])[0];
	} else {
		path = Ref<Resource>(drop_data["resource"])->get_path();
	}
	if (path.is_empty() || !path.is_resource_file()) {
		_set_message(TTR("Only a resource saved in a file has a path."));
		return;
	}
	const Vector2i cell = grid->get_cell_at_position(p_point);
	DataTableActions::set_cells(history_id, table, PackedInt32Array({ cell.y }), PackedInt32Array({ cell.x }), Array{ path }, TTR("Drop Resource Path"));
}

void CSVTableEditor::_filesystem_changed() {
	const String path = catalog.is_valid() ? catalog->get_path() : edited_path;
	if (!path.is_resource_file()) {
		return;
	}
	if (!FileAccess::exists(path)) {
		// Deleted or moved outside of the editor: Save would write the old file again (#403).
		edit(Ref<Resource>());
		_set_message(vformat(TTR("\"%s\" was deleted or moved. The table is closed."), path));
		return;
	}
	if (catalog.is_null()) {
		return;
	}
	const uint64_t modified_time = FileAccess::get_modified_time(path);
	if (modified_time != catalog_modified_time) {
		// Changed outside of the table: the file wins.
		catalog_modified_time = modified_time;
		catalog->reload_from_file();
	}
	_changed(); // Moved in the FileSystem dock: the catalog has the new path.
}

void CSVTableEditor::_changed() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &CSVTableEditor::_update).call_deferred();
	}
}

void CSVTableEditor::_update() {
	update_queued = false;
	if (csv.is_valid()) {
		// The table, undo/redo or a script changed the data: show it in the text editor, so neither side
		// overwrites the other.
		if (text_file.is_valid()) {
			const String text = DataTableActions::get_text(csv.ptr());
			if (text != synced_text) {
				synced_text = text;
				text_file->set_text(synced_text);
				TextEditorBase *text_editor = DataTableActions::get_text_editor(text_file);
				if (text_editor) {
					text_editor->reload_text();
				}
			}
		} else {
			DataTableActions::push_text(csv);
		}
	}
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

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = history_id != 0 && undo_redo->has_history(history_id) ? undo_redo->get_history_undo_redo(history_id) : nullptr;
	add_button->set_disabled(!editable);
	add_button->set_tooltip_text(catalog.is_valid() ? TTR("Add a key at the end (Insert).") : TTR("Insert a row below the selected cell, or at the end (Insert)."));
	remove_button->set_disabled(!editable);
	remove_button->set_tooltip_text(catalog.is_valid() ? TTR("Remove the keys of the selected cells (Delete).") : TTR("Remove the rows of the selected cells (Delete)."));
	undo_button->set_disabled(!history || !history->has_undo());
	redo_button->set_disabled(!history || !history->has_redo());
	save_button->set_disabled(table.is_null());
	add_locale_button->set_visible(catalog.is_valid());
	schema_picker->set_visible(csv.is_valid() && !translation_mode);
	const Ref<Resource> edited = _get_edited();
	const String path = edited.is_valid() ? edited->get_path() : String();
	file_label->set_text(path.is_empty() ? (edited.is_valid() ? TTR("[unsaved]") : String()) : path.get_file() + (_is_unsaved() ? "(*)" : ""));
	file_label->set_tooltip_text(path);
	if (table.is_valid() && validate_timer->is_inside_tree()) {
		validate_timer->start();
	}
	_update_status();
}

void CSVTableEditor::_update_status() {
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (table.is_valid()) {
		parts.push_back(catalog.is_valid() ? vformat(TTR("%d keys, %d locales"), table->get_row_count(), catalog->get_locales().size()) : vformat(TTR("%d rows, %d columns"), table->get_row_count(), table->get_column_count()));
	}
	if (!counts.is_empty()) {
		parts.push_back(counts);
	}
	status_label->set_text(String("  |  ").join(parts));
}

void CSVTableEditor::_validate() {
	counts = String();
	if (table.is_null()) {
		_update_status();
		return;
	}
	Ref<DataValidation> result;
	if (catalog.is_valid()) {
		result = catalog->validate();
	} else if (translation_mode) {
		result = csv->validate_translation();
	} else {
		result = table->validate();
	}
	// Missing translations are gaps, counted per locale, not issues (#346). In data CSVs they stay issues.
	const bool gaps = catalog.is_valid() || translation_mode;
	table->set_issues(result, gaps);
	int issue_count = 0;
	HashMap<int, int> missing; // Column -> missing translations.
	for (int i = 0; result.is_valid() && i < result->get_issue_count(); i++) {
		if (gaps && result->get_issue_kind(i) == DataValidation::ISSUE_KIND_EMPTY_REQUIRED) {
			missing[result->get_issue_column(i)]++;
		} else {
			issue_count++;
		}
	}
	PackedStringArray missing_counts;
	if (catalog.is_valid()) {
		for (const String &locale : catalog->get_locales()) {
			missing_counts.push_back(vformat("%s: %d", locale, catalog->get_key_count() - catalog->get_translated_count(locale)));
		}
	} else if (translation_mode) {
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

void CSVTableEditor::_save() {
	// A pending validation would replace the message of the save.
	if (!validate_timer->is_stopped()) {
		validate_timer->stop();
		_validate();
	}
	if (catalog.is_valid()) {
		const String path = catalog->get_path();
		if (!path.is_resource_file()) {
			// Built-in or new: saved with the scene or a save dialog, reported by _resource_saved().
			EditorNode::get_singleton()->save_resource(catalog);
			return;
		}
		// In place (#346): a catalog file is never imported, a CSV with "Keep File" included.
		EditorNode::get_singleton()->save_resource_in_path(catalog, path);
		if (_is_unsaved()) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
		}
		return;
	}
	if (csv.is_null() || !_can_edit()) {
		return;
	}
	TextEditorBase *text_editor = DataTableActions::get_text_editor(_get_edited());
	if (text_file.is_valid()) {
		const String path = text_file->get_path();
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		if (file.is_null()) {
			_set_message(vformat(TTR("Can't save \"%s\"."), path));
			return;
		}
		file->store_string(text_file->get_text());
		file.unref();
		const uint64_t modified_time = FileAccess::get_modified_time(path);
		text_file->set_last_modified_time(modified_time);
		if (text_editor) {
			text_editor->edited_file_data.last_modified_time = modified_time; // No "changed on disk" prompt.
		}
		EditorFileSystem::get_singleton()->update_file(path);
		_resource_saved(text_file.ptr());
	} else {
		EditorNode::get_singleton()->save_resource(csv);
	}
	if (text_editor) {
		text_editor->tag_saved_version();
	}
}

void CSVTableEditor::_resource_saved(Object *p_resource) {
	if (!p_resource || p_resource != _get_edited().ptr()) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (history_id != 0 && undo_redo->has_history(history_id)) {
		undo_redo->set_history_as_saved(history_id);
	}
	const String path = Object::cast_to<Resource>(p_resource)->get_path();
	message = vformat(TTR("Saved \"%s\"."), path);
	if (catalog.is_valid()) {
		catalog_modified_time = FileAccess::get_modified_time(path);
		edited_path = path; // A new catalog has its path now.
		if (path.get_extension().to_lower() == LocalizationCatalog::BINARY_EXTENSION && !catalog->get_note_columns().is_empty()) {
			message += " " + TTR("Translator notes are not stored in .lcat: save the catalog as CSV, JSON or another text format to keep them.");
		}
	}
	_changed();
}

void CSVTableEditor::_schema_changed(const Ref<Resource> &p_schema) {
	schema = p_schema;
	if (table.is_valid()) {
		table->set_hint_schema(schema);
	}
	_changed();
}

void CSVTableEditor::_grid_gui_input(const Ref<InputEvent> &p_event) {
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

bool CSVTableEditor::is_translation_csv(const CSV *p_csv) {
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

bool CSVTableEditor::can_edit(const Object *p_object) {
	if (Object::cast_to<LocalizationCatalog>(p_object)) {
		return true;
	}
	// Data CSVs open in the Dataset dock (#436).
	if (const CSV *csv_resource = Object::cast_to<CSV>(p_object)) {
		return is_translation_csv(csv_resource);
	}
	const TextFile *text_file = Object::cast_to<TextFile>(p_object);
	return text_file && text_file->get_path().get_extension().to_lower() == "csv";
}

void CSVTableEditor::_file_moved(const String &p_old_file, const String &p_new_file) {
	if (!edited_path.is_empty() && p_old_file == edited_path) {
		edited_path = p_new_file;
		_changed();
	}
}

void CSVTableEditor::_file_removed(const String &p_file) {
	if (!edited_path.is_empty() && p_file == edited_path) {
		edit(Ref<Resource>());
		close();
	}
}

void CSVTableEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		if (FileSystemDock::get_singleton()) {
			FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &CSVTableEditor::_file_moved));
			FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &CSVTableEditor::_file_removed));
		}
		EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &CSVTableEditor::_resource_saved));
	} else if (p_what == NOTIFICATION_THEME_CHANGED) {
		add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
		remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		undo_button->set_button_icon(get_editor_theme_icon(SNAME("UndoRedo")));
		redo_button->set_button_icon(get_editor_theme_icon(SNAME("Redo")));
		save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
		add_locale_button->set_button_icon(get_editor_theme_icon(SNAME("Translation")));
	}
}

void CSVTableEditor::edit(const Ref<Resource> &p_resource) {
	if (p_resource.is_valid() && p_resource == _get_edited()) {
		_changed();
		return;
	}
	const Callable changed = callable_mp(this, &CSVTableEditor::_changed);
	if (csv.is_valid()) {
		csv->disconnect_changed(changed);
	}
	if (catalog.is_valid()) {
		catalog->disconnect_changed(changed);
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (text_file.is_valid() && history_id != 0 && undo_redo->has_history(history_id)) {
		// The history of a TextFile refers to the CSV parsed from it, which is parsed anew when it opens again.
		undo_redo->discard_history(history_id);
		histories.erase(edited_path);
	}
	table.unref();
	csv.unref();
	text_file.unref();
	schema.unref();
	translation_mode = false;
	message = String();
	counts = String();
	catalog = p_resource;
	edited_path = p_resource.is_valid() ? p_resource->get_path() : String();
	history_id = 0;
	if (p_resource.is_valid()) {
		const int *known = edited_path.is_empty() ? nullptr : histories.getptr(edited_path);
		history_id = known ? *known : DataTableActions::create_history_id();
		if (!edited_path.is_empty()) {
			histories[edited_path] = history_id;
		}
	}
	empty_label->set_text(TTR("Open a translation CSV or a localization catalog in the FileSystem dock."));

	EditorDataTable::Location location;
	location.name = edited_path.get_file();
	if (catalog.is_valid()) {
		catalog->connect_changed(changed);
		catalog_modified_time = edited_path.is_resource_file() ? FileAccess::get_modified_time(edited_path) : 0;
		location.kind = SNAME("catalog");
		table = EditorDataTable::create_for(catalog, location);
		_changed();
		return;
	}
	text_file = p_resource;
	csv = p_resource;
	if (text_file.is_valid()) {
		// Translation CSVs open as TextFile: parse them with the delimiter of their import settings.
		Ref<ConfigFile> import_config;
		import_config.instantiate();
		Ref<SerializerOptions> options;
		options.instantiate();
		if (import_config->load(edited_path + ".import") == OK) {
			const int delimiter = (int)import_config->get_value("params", "delimiter", 0);
			options->set_csv_delimiter(delimiter == 1 ? ";" : (delimiter == 2 ? "\t" : ","));
		}
		csv.instantiate();
		csv->set_options(options);
		synced_text = String();
		_sync_from_text_file();
	}
	if (csv.is_null()) {
		_changed();
		return;
	}
	csv->connect_changed(changed);

	// The header decides, not the importer: a data CSV with a Keep File or CSV Translation import has no translations to check.
	CSV::TranslationHeader translation_header;
	Ref<DataValidation> header_issues;
	header_issues.instantiate();
	CSV::check_translation_header(csv->get_header(), translation_header, header_issues.ptr());
	translation_mode = translation_header.has_known_language;
	if (!translation_mode) {
		schema = EditorDataSchemaLookup::find_schema(edited_path);
	}
	schema_picker->set_edited_resource(schema);
	const bool large = edited_path.is_resource_file() && FileAccess::exists(edited_path) && FileAccess::get_size(edited_path) > EditorDataTable::AUTO_OPEN_SIZE;
	location.kind = large ? SNAME("csv_reader") : SNAME("csv"); // Large files: read on demand, read-only.
	table = EditorDataTable::create_for(csv, location);
	if (table.is_valid() && schema.is_valid()) {
		table->set_hint_schema(schema);
	}
	if (large) {
		message = vformat(TTR("Large file (%s): read-only, the rows are read on demand."), String::humanize_size(FileAccess::get_size(edited_path)));
	}
	_changed();
}

CSVTableEditor::CSVTableEditor() {
	singleton = this;
	set_name(TTRC("Localization Table"));
	set_icon_name("TextFile");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_csv_table_bottom_panel", TTRC("Toggle Localization Table Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	VBoxContainer *main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	// The toolbar of all data docks: the file, then the row, history and save buttons, then the table's options.
	HBoxContainer *toolbar = memnew(HBoxContainer);
	main_vbox->add_child(toolbar);
	file_label = memnew(Label);
	file_label->set_mouse_filter(MOUSE_FILTER_PASS);
	toolbar->add_child(file_label);
	toolbar->add_child(memnew(VSeparator));

	add_button = DataTableActions::make_tool_button(String());
	add_button->connect(SceneStringName(pressed), callable_mp(this, &CSVTableEditor::_add_row));
	toolbar->add_child(add_button);
	remove_button = DataTableActions::make_tool_button(String());
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &CSVTableEditor::_remove_rows));
	toolbar->add_child(remove_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = DataTableActions::make_tool_button(TTR("Undo the last edit of this file (Ctrl+Z in the table)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &CSVTableEditor::_undo_redo).bind(false));
	toolbar->add_child(undo_button);
	redo_button = DataTableActions::make_tool_button(TTR("Redo (Ctrl+Shift+Z in the table)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &CSVTableEditor::_undo_redo).bind(true));
	toolbar->add_child(redo_button);
	save_button = DataTableActions::make_tool_button(TTR("Save the file (Ctrl+S in the table)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &CSVTableEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));

	// Catalogs: locales from the editor's locale dialog, translator note columns by name (#391).
	locale_dialog = memnew(EditorLocaleDialog);
	locale_dialog->connect("locale_selected", callable_mp(this, &CSVTableEditor::_add_catalog_locale));
	add_child(locale_dialog);
	add_locale_button = DataTableActions::make_tool_button(TTR("Pick a language and optionally a script and country; the locale becomes a column. Right-click a column title for the other column actions."));
	add_locale_button->set_text(TTR("Add Locale..."));
	add_locale_button->set_visible(false);
	add_locale_button->connect(SceneStringName(pressed), callable_mp(locale_dialog, &EditorLocaleDialog::popup_locale_dialog));
	toolbar->add_child(add_locale_button);

	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);
	schema_picker = memnew(EditorResourcePicker);
	schema_picker->set_base_type("DataSchema");
	schema_picker->set_custom_minimum_size(Size2(200 * EDSCALE, 0));
	schema_picker->set_tooltip_text(TTR("Schema: types the cells and checks them. Found by the schema's file patterns in the project setting \"filesystem/data/schema_files\"; a schema picked here is not saved."));
	schema_picker->connect("resource_changed", callable_mp(this, &CSVTableEditor::_schema_changed));
	toolbar->add_child(schema_picker);

	grid = memnew(EditorDataGrid);
	grid->set_v_size_flags(SIZE_EXPAND_FILL);
	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (DataTableActions).
	grid->set_select_mode(DataGrid::SELECT_MODE_CELLS);
	grid->set_sortable(true);
	grid->set_row_numbers_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell (plural forms: one per line, Ctrl+Enter applies), Insert adds a row, Delete removes the selected rows. Right-click a column title for the column actions."));
	grid->connect("cell_edited", callable_mp(this, &CSVTableEditor::_cell_edited));
	grid->connect("cells_pasted", callable_mp(this, &CSVTableEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &CSVTableEditor::_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &CSVTableEditor::_rows_removal_requested));
	grid->connect("column_title_clicked", callable_mp(this, &CSVTableEditor::_column_title_clicked));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &CSVTableEditor::_grid_gui_input));
	grid->connect(SceneStringName(mouse_entered), callable_mp(this, &CSVTableEditor::_sync_from_text_file));
	grid->set_drag_forwarding(Callable(), callable_mp(this, &CSVTableEditor::_can_drop_resource), callable_mp(this, &CSVTableEditor::_drop_resource));
	grid->hide();
	main_vbox->add_child(grid);

	empty_label = memnew(Label(TTR("Open a translation CSV or a localization catalog in the FileSystem dock.")));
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

	header_menu = memnew(PopupMenu);
	header_menu->connect(SceneStringName(id_pressed), callable_mp(this, &CSVTableEditor::_header_menu_id_pressed));
	add_child(header_menu);

	name_dialog = memnew(ConfirmationDialog);
	VBoxContainer *name_vbox = memnew(VBoxContainer);
	name_dialog->add_child(name_vbox);
	name_vbox->add_child(memnew(Label(TTR("Name:"))));
	name_edit = memnew(LineEdit);
	name_vbox->add_child(name_edit);
	name_dialog->register_text_enter(name_edit);
	name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &CSVTableEditor::_name_dialog_confirmed));
	add_child(name_dialog);

	// Validation runs once after a burst of edits, not per edit (large files).
	validate_timer = memnew(Timer);
	validate_timer->set_one_shot(true);
	validate_timer->set_wait_time(0.3);
	validate_timer->connect("timeout", callable_mp(this, &CSVTableEditor::_validate));
	add_child(validate_timer);

	// An open catalog follows external changes of its file (#403).
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &CSVTableEditor::_filesystem_changed));
}

CSVTableEditor::~CSVTableEditor() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void CSVTableEditorPlugin::edit(Object *p_object) {
	table_editor->edit(Ref<Resource>(Object::cast_to<Resource>(p_object)));
}

bool CSVTableEditorPlugin::handles(Object *p_object) const {
	return CSVTableEditor::can_edit(p_object);
}

void CSVTableEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the dock stays at the last table while other objects are edited (ARCHITECTURE.md 7.3).
	if (p_visible) {
		table_editor->make_visible();
	}
}

CSVTableEditorPlugin::CSVTableEditorPlugin() {
	table_editor = memnew(CSVTableEditor);
	table_editor->set_custom_minimum_size(Size2(0, 250) * EDSCALE);
	EditorDockManager::get_singleton()->add_dock(table_editor);
	table_editor->close();
}
