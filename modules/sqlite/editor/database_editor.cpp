/**************************************************************************/
/*  database_editor.cpp                                                   */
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

#include "database_editor.h"

#include "../sqlite_statement.h"
#include "database_table_dialog.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/run/editor_run_bar.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/resources/font.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

// Rows shown by Query...: a SELECT without LIMIT can return a whole table.
static constexpr int DATABASE_EDITOR_QUERY_ROW_LIMIT = 1000;

enum DatabaseEditorSideBarButton {
	DATABASE_EDITOR_BUTTON_CLOSE,
};

// Identifiers are quoted; values are always bound parameters.
static String _database_editor_quote(const String &p_identifier) {
	return "\"" + p_identifier.replace("\"", "\"\"") + "\"";
}

static String _database_editor_cell_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return "NULL";
		case Variant::PACKED_BYTE_ARRAY:
			return vformat("[BLOB: %d bytes]", PackedByteArray(p_value).size());
		default:
			return p_value;
	}
}

Error DatabaseEditor::apply_changes(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<String> &p_key_columns, const Array &p_changes, Variant &r_failed_row, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null() || p_key_columns.is_empty() || p_changes.size() != 3, ERR_INVALID_PARAMETER);
	const Dictionary changed_rows = p_changes[0];
	const Dictionary deleted_rows = p_changes[1];
	const Array new_rows = p_changes[2];
	r_failed_row = Variant();
	r_message = String();

	const String table_sql = _database_editor_quote(p_table);
	String where;
	for (const String &key : p_key_columns) {
		// IS also matches NULL keys, which rowid tables allow in the primary key.
		where += (where.is_empty() ? "" : " AND ") + _database_editor_quote(key) + " IS ?";
	}

	// Inside the caller's transaction (Save of several tables), the caller commits or rolls back.
	const bool own_transaction = !p_database->is_in_transaction();
	Error err = own_transaction ? p_database->begin_transaction() : OK;
	for (const KeyValue<Variant, Variant> &row : deleted_rows) {
		if (err != OK) {
			break;
		}
		err = p_database->execute("DELETE FROM " + table_sql + " WHERE " + where + ";", row.key);
		r_failed_row = row.key;
	}
	for (const KeyValue<Variant, Variant> &row : changed_rows) {
		const Dictionary values = row.value;
		if (err != OK) {
			break;
		}
		if (deleted_rows.has(row.key) || values.is_empty()) {
			continue;
		}
		String assignments;
		Array params;
		for (const KeyValue<Variant, Variant> &value : values) {
			assignments += (assignments.is_empty() ? "" : ", ") + _database_editor_quote(value.key) + " = ?";
			params.push_back(value.value);
		}
		params.append_array(row.key);
		err = p_database->execute("UPDATE " + table_sql + " SET " + assignments + " WHERE " + where + ";", params);
		r_failed_row = row.key;
	}
	for (int i = 0; err == OK && i < new_rows.size(); i++) {
		const Dictionary values = new_rows[i];
		String names;
		String marks;
		Array params;
		for (const KeyValue<Variant, Variant> &value : values) {
			names += (names.is_empty() ? "" : ", ") + _database_editor_quote(value.key);
			marks += marks.is_empty() ? "?" : ", ?";
			params.push_back(value.value);
		}
		const String sql = values.is_empty() ? "INSERT INTO " + table_sql + " DEFAULT VALUES;" : vformat("INSERT INTO %s (%s) VALUES (%s);", table_sql, names, marks);
		err = p_database->execute(sql, params);
		r_failed_row = i;
	}
	if (err == OK && own_transaction) {
		err = p_database->commit();
		r_failed_row = Variant();
	}
	if (err != OK) {
		r_message = p_database->get_last_error_message();
		if (own_transaction) {
			p_database->rollback();
		}
		return err;
	}
	r_failed_row = Variant();
	return OK;
}

Vector<String> DatabaseEditor::get_key_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	Vector<String> keys;
	ERR_FAIL_COND_V(p_database.is_null(), keys);
	PackedStringArray names;
	const TypedArray<Dictionary> info = p_database->query("SELECT name, pk FROM pragma_table_info(?) ORDER BY pk;", varray(p_table));
	for (int i = 0; i < info.size(); i++) {
		const Dictionary row = info[i];
		names.push_back(String(row["name"]).to_lower());
		if (int64_t(row["pk"]) > 0) {
			keys.push_back(String(row["name"]));
		}
	}
	if (keys.is_empty()) {
		// A column named "rowid" hides the rowid; SQLite has two more names for it.
		for (const String alias : { "rowid", "_rowid_", "oid" }) {
			if (!names.has(alias)) {
				keys.push_back(alias);
				break;
			}
		}
	}
	return keys;
}

PackedStringArray DatabaseEditor::get_view_names(const Ref<SQLiteDatabase> &p_database) {
	PackedStringArray names;
	ERR_FAIL_COND_V(p_database.is_null(), names);
	const TypedArray<Dictionary> info = p_database->query("SELECT name FROM pragma_table_list WHERE schema = 'main' AND type = 'view' ORDER BY name;");
	for (int i = 0; i < info.size(); i++) {
		names.push_back(String(Dictionary(info[i])["name"]));
	}
	return names;
}

Ref<SQLiteDatabase> DatabaseEditor::_open(const String &p_database, SQLiteDatabase::OpenMode p_mode, Label *p_status) {
	// An own connection per action, closed right after: the file stays unlocked for the game and other tools.
	Ref<SQLiteDatabase> connection;
	connection.instantiate();
	if (connection->open(p_database, p_mode) != OK) {
		p_status->set_text(connection->get_last_error_message());
		return Ref<SQLiteDatabase>();
	}
	return connection;
}

DatabaseEditor::OpenDatabase *DatabaseEditor::_get_selected() {
	return database.is_empty() ? nullptr : databases.getptr(database);
}

bool DatabaseEditor::_has_changes(const OpenDatabase &p_entry) {
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : p_entry.tables) {
		if (E.value->has_changes()) {
			return true;
		}
	}
	return false;
}

bool DatabaseEditor::_has_pending(const String &p_table) const {
	const OpenDatabase *entry = database.is_empty() ? nullptr : databases.getptr(database);
	const Ref<SQLiteDataTable> *found = entry ? entry->tables.getptr(p_table) : nullptr;
	return found && (*found)->has_changes();
}

void DatabaseEditor::_reset_history(OpenDatabase *p_entry) {
	ERR_FAIL_NULL(p_entry);
	// The schema may have changed under the history: its edits would point at rows and columns that changed.
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo->has_history(p_entry->history_id)) {
		undo_redo->clear_history(p_entry->history_id);
	}
	// Tables without pending edits are read again; the pending edits of other tables stay until Save or Revert.
	Vector<String> unchanged;
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : p_entry->tables) {
		if (!E.value->has_changes()) {
			unchanged.push_back(E.key);
		}
	}
	for (const String &table_name : unchanged) {
		p_entry->tables.erase(table_name);
	}
}

void DatabaseEditor::_update_side_bar() {
	// Files gone outside the editor (another tool's save, a checkout) stay open with their pending edits until
	// they are closed or removed in the FileSystem dock.
	for (KeyValue<String, OpenDatabase> &E : databases) {
		E.value.missing = !FileAccess::exists(E.key);
	}
	side_bar_outdated = false;
	updating_side_bar = true;
	side_bar->clear();
	TreeItem *root = side_bar->create_item();
	const Ref<Texture2D> database_icon = get_editor_theme_icon(SNAME("SQLiteDatabase"));
	const Ref<Texture2D> table_icon = get_editor_theme_icon(SNAME("GridContainer"));
	const Ref<Texture2D> view_icon = get_editor_theme_icon(SNAME("GuiVisibilityVisible"));
	const Ref<Texture2D> close_icon = get_editor_theme_icon(SNAME("Close"));
	for (const KeyValue<String, OpenDatabase> &E : databases) {
		TreeItem *database_item = side_bar->create_item(root);
		database_item->set_text(0, E.value.path.get_file() + (_has_changes(E.value) ? "(*)" : ""));
		database_item->set_tooltip_text(0, E.value.path);
		database_item->set_icon(0, database_icon);
		database_item->set_metadata(0, E.key);
		database_item->add_button(0, close_icon, DATABASE_EDITOR_BUTTON_CLOSE, false, TTR("Close the database."));
		if (E.key == database && table.is_empty()) {
			database_item->select(0);
		}
		if (E.value.missing) {
			database_item->set_custom_color(0, get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
			database_item->set_tooltip_text(0, vformat(TTR("File not found: %s"), E.value.path));
			continue;
		}

		Ref<SQLiteDatabase> connection = _open(E.key, SQLiteDatabase::OPEN_MODE_READ_ONLY, status_label);
		if (connection.is_null()) {
			continue;
		}
		const PackedStringArray table_names = connection->get_table_names();
		const PackedStringArray view_names = get_view_names(connection);
		connection->close();
		for (int is_view = 0; is_view < 2; is_view++) {
			for (const String &table_name : is_view ? view_names : table_names) {
				TreeItem *item = side_bar->create_item(database_item);
				const Ref<SQLiteDataTable> *opened = E.value.tables.getptr(table_name);
				item->set_text(0, table_name + (opened && (*opened)->has_changes() ? "(*)" : ""));
				item->set_tooltip_text(0, is_view ? TTR("View: its rows are read-only.") : TTR("Table"));
				item->set_icon(0, is_view ? view_icon : table_icon);
				item->set_metadata(0, table_name);
				if (E.key == database && table_name == table) {
					item->select(0);
				}
			}
		}
	}
	updating_side_bar = false;
	_update_actions();
}

void DatabaseEditor::_update_actions() {
	const OpenDatabase *entry = _get_selected();
	const bool editable = shown.is_valid() && !view;
	const bool has_pending = entry && _has_changes(*entry);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = entry && undo_redo->has_history(entry->history_id) ? undo_redo->get_history_undo_redo(entry->history_id) : nullptr;

	PopupMenu *popup = table_menu->get_popup();
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_CREATE), entry == nullptr);
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_RENAME), table.is_empty() || view);
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_EDIT), table.is_empty() || view);
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_ADD_COLUMN), table.is_empty() || view);
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_DELETE), table.is_empty());
	popup->set_item_disabled(popup->get_item_index(TABLE_MENU_REFRESH), databases.is_empty());
	popup = values_menu->get_popup();
	popup->set_item_disabled(popup->get_item_index(VALUES_MENU_INSERT_ROW), !editable);
	popup->set_item_disabled(popup->get_item_index(VALUES_MENU_DELETE_ROWS), !editable);
	popup->set_item_disabled(popup->get_item_index(VALUES_MENU_SET_NULL), !editable);
	popup->set_item_disabled(popup->get_item_index(VALUES_MENU_UNDO), !(history && history->has_undo()));
	popup->set_item_disabled(popup->get_item_index(VALUES_MENU_REDO), !(history && history->has_redo()));
	add_button->set_disabled(!editable);
	remove_button->set_disabled(!editable);
	undo_button->set_disabled(!(history && history->has_undo()));
	redo_button->set_disabled(!(history && history->has_redo()));
	query_button->set_disabled(entry == nullptr);
	revert_button->set_disabled(!has_pending);
	save_button->set_disabled(!has_pending);

	if (databases.is_empty()) {
		empty_label->set_text(TTR("Double-click a database file (.db, .sqlite, .sqlite3, .db3) in the FileSystem dock to open it here."));
	} else if (table.is_empty()) {
		empty_label->set_text(TTR("Select a table or view in the side bar, or create one with Table > Create with SQL."));
	} else if (shown.is_valid() && shown->get_row_count() == 0) {
		empty_label->set_text(view ? TTR("No rows.") : TTR("No rows. Add one with Insert (or Ctrl+N) in the table."));
	} else {
		empty_label->set_text(String());
	}
	empty_label->set_visible(!empty_label->get_text().is_empty());
	grid->set_column_titles_visible(shown.is_valid());
}

void DatabaseEditor::_queue_refresh() {
	if (!refresh_queued) {
		refresh_queued = true;
		callable_mp(this, &DatabaseEditor::_refresh).call_deferred();
	}
}

void DatabaseEditor::_refresh() {
	// After an edit, undo or redo: the (*) marks, the actions and the count of pending rows.
	refresh_queued = false;
	for (int column = 0; shown.is_valid() && column < shown->get_column_count(); column++) {
		grid->set_column_editable(column, !shown->is_column_read_only(column)); // Lost when the table reloads.
	}
	_update_side_bar();
}

void DatabaseEditor::_select_table(const String &p_database, const String &p_table) {
	database = p_database;
	table = p_table;
	view = false;
	shown.unref();
	OpenDatabase *entry = _get_selected();
	if (entry && !table.is_empty()) {
		const Ref<SQLiteDataTable> *opened = entry->tables.getptr(table);
		if (opened && (*opened)->is_outdated() && !(*opened)->has_changes()) {
			(*opened)->reload(); // Changed outside the dock.
		}
		if (opened) {
			shown = *opened;
		} else {
			Vector<EditorDataTable::Location> locations;
			SQLiteDataTable::find(entry->resource, locations);
			for (const EditorDataTable::Location &location : locations) {
				if (String(location.key) == table) {
					shown.instantiate();
					shown->setup(entry->resource, location);
					shown->connect_changed(callable_mp(this, &DatabaseEditor::_queue_refresh));
					entry->tables.insert(table, shown);
					break;
				}
			}
		}
		const Ref<SQLiteDatabase> connection = shown.is_valid() ? _open(database, SQLiteDatabase::OPEN_MODE_READ_ONLY, status_label) : Ref<SQLiteDatabase>();
		if (connection.is_valid()) {
			view = get_view_names(connection).has(table);
			connection->close();
		}
		if (shown.is_null()) {
			table = String(); // Removed outside the dock.
		}
	}
	grid->set_table(shown);
	grid->set_editable(shown.is_valid() && !view);
	for (int column = 0; shown.is_valid() && column < shown->get_column_count(); column++) {
		grid->set_column_editable(column, !shown->is_column_read_only(column));
	}
	_update_actions();
}

void DatabaseEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	OpenDatabase *entry = _get_selected();
	if (entry && shown.is_valid() && !shown->is_column_read_only(p_column)) {
		if (!DataTableActions::set_cells(entry->history_id, shown, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value }, TTR("Edit Cell"))) {
			status_label->set_text(TTR("Nothing changed: the cell has this value already."));
		}
	}
}

void DatabaseEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	OpenDatabase *entry = _get_selected();
	if (!entry || shown.is_null()) {
		return;
	}
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	for (int i = 0; i < p_rows.size(); i++) {
		if (!shown->is_column_read_only(p_columns[i])) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (rows.is_empty() || !DataTableActions::set_cells(entry->history_id, shown, rows, columns, values, TTR("Paste Cells"))) {
		status_label->set_text(TTR("Nothing changed: the cells have these values already, or are read-only."));
	}
}

void DatabaseEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	OpenDatabase *entry = _get_selected();
	if (entry && shown.is_valid() && !view) {
		DataTableActions::remove_rows(entry->history_id, shown, p_rows);
	}
}

void DatabaseEditor::_insert_row() {
	OpenDatabase *entry = _get_selected();
	if (!entry || shown.is_null() || view) {
		return;
	}
	// New rows follow the stored rows until Save.
	const int row = DataTableActions::insert_row(entry->history_id, shown, shown->get_row_count());
	if (row >= 0 && row < shown->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void DatabaseEditor::_delete_rows() {
	const PackedInt32Array rows = grid->get_selected_rows();
	if (rows.is_empty()) {
		status_label->set_text(TTR("Select the rows to delete first."));
		return;
	}
	_rows_removal_requested(rows);
}

void DatabaseEditor::_set_null() {
	OpenDatabase *entry = _get_selected();
	const Vector2i cell = grid->get_selected_cell();
	if (entry && shown.is_valid() && cell.x >= 0 && cell.y >= 0 && cell.y < shown->get_row_count() && !shown->is_column_read_only(cell.x)) {
		if (!DataTableActions::set_cells(entry->history_id, shown, PackedInt32Array({ cell.y }), PackedInt32Array({ cell.x }), Array{ Variant() }, TTR("Set NULL"))) {
			status_label->set_text(TTR("Nothing changed: the cell is NULL already."));
		}
	}
}

void DatabaseEditor::_undo_redo(bool p_redo) {
	OpenDatabase *entry = _get_selected();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (entry == nullptr || !undo_redo->has_history(entry->history_id)) {
		return;
	}
	if (p_redo) {
		undo_redo->redo_history(entry->history_id);
	} else {
		undo_redo->undo_history(entry->history_id);
	}
	_queue_refresh();
}

Error DatabaseEditor::_save_database(const String &p_database) {
	OpenDatabase *entry = databases.getptr(p_database);
	if (entry == nullptr || !_has_changes(*entry)) {
		return OK;
	}
	Ref<SQLiteDatabase> connection = _open(p_database, SQLiteDatabase::OPEN_MODE_READ_WRITE, status_label);
	if (connection.is_null()) {
		return ERR_CANT_OPEN;
	}
	// All tables in one transaction: a failing row leaves the file as it was.
	bool changed_outside = false;
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : entry->tables) {
		changed_outside = changed_outside || (E.value->has_changes() && E.value->is_outdated());
	}
	String message;
	String failed_table;
	Error err = connection->begin_transaction();
	if (err == OK) {
		// Foreign keys are checked at COMMIT: the tables are written in any order.
		err = connection->execute("PRAGMA defer_foreign_keys = ON;");
	}
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : entry->tables) {
		if (err != OK) {
			break;
		}
		if (E.value->has_changes()) {
			err = E.value->save_changes(message, connection);
			failed_table = err != OK ? E.key : failed_table;
		}
	}
	if (err == OK) {
		err = connection->commit();
	}
	if (err != OK) {
		if (message.is_empty()) {
			message = connection->get_last_error_message();
		}
		if (connection->is_in_transaction()) {
			connection->rollback();
		}
	}
	connection->close();

	if (err != OK) {
		// Nothing was written; the edits stay pending so they can be fixed. The failed row shows as invalid.
		if (!failed_table.is_empty() && (p_database != database || failed_table != table)) {
			_select_table(p_database, failed_table);
			_update_side_bar();
		}
		status_label->set_text(vformat(TTR("Not saved: %s"), message));
		return err;
	}
	// Written: the tables read their rows again. The history is cleared, its edits were relative to the old rows.
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : entry->tables) {
		if (E.value->has_changes()) {
			E.value->discard_changes();
		}
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo->has_history(entry->history_id)) {
		undo_redo->clear_history(entry->history_id);
	}
	_report_written(p_database, changed_outside ? TTR("Saved. The file was changed outside the editor since the dock read it: check the rows.") : TTR("Saved."));
	return OK;
}

void DatabaseEditor::_report_written(const String &p_database, const String &p_message) {
	_update_side_bar();
	// The module uses no file locks: a running game reads res:// databases as unchanging files.
	status_label->set_text(EditorRunBar::get_singleton()->is_playing() ? p_message + " " + TTR("Restart the running game: it may still read the old data.") : p_message);
	// The Inspector's table overview shows the tables and their row counts.
	EditorInspector *inspector = InspectorDock::get_inspector_singleton();
	const SQLiteDatabase *inspected = inspector ? Object::cast_to<SQLiteDatabase>(inspector->get_edited_object()) : nullptr;
	if (inspected && ProjectSettings::get_singleton()->globalize_path(inspected->get_path()) == p_database) {
		inspector->update_tree();
	}
}

void DatabaseEditor::_close_database(const String &p_database) {
	OpenDatabase *entry = databases.getptr(p_database);
	if (entry == nullptr) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo->has_history(entry->history_id)) {
		undo_redo->discard_history(entry->history_id);
	}
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : entry->tables) {
		E.value->disconnect_changed(callable_mp(this, &DatabaseEditor::_queue_refresh));
	}
	databases.erase(p_database);
	if (p_database == database) {
		_select_table(String(), String());
	}
	_update_side_bar();
}

void DatabaseEditor::_side_bar_selected() {
	TreeItem *item = side_bar->get_selected();
	if (updating_side_bar || item == nullptr) {
		return;
	}
	if (item->get_parent() == side_bar->get_root()) {
		_select_table(String(item->get_metadata(0)), String());
	} else {
		_select_table(String(item->get_parent()->get_metadata(0)), String(item->get_metadata(0)));
	}
}

void DatabaseEditor::_side_bar_button_clicked(TreeItem *p_item, int p_column, int p_id, MouseButton p_button) {
	if (p_button != MouseButton::LEFT || p_id != DATABASE_EDITOR_BUTTON_CLOSE) {
		return;
	}
	const String path = p_item->get_metadata(0);
	const OpenDatabase *entry = databases.getptr(path);
	if (entry && _has_changes(*entry)) {
		closing_database = path;
		close_prompt->set_text(vformat(TTR("\"%s\" has edits that are not saved. Save them before closing?"), entry->path));
		close_prompt->popup_centered();
	} else {
		_close_database(path);
	}
}

void DatabaseEditor::_close_saving() {
	// A failed save keeps the edits and the database: the status line says why.
	if (_save_database(closing_database) == OK) {
		_close_database(closing_database);
	}
}

void DatabaseEditor::_close_discarding() {
	close_prompt->hide();
	_close_database(closing_database);
}

void DatabaseEditor::_table_menu_pressed(int p_id) {
	switch (p_id) {
		case TABLE_MENU_CREATE: {
			if (sql_edit->get_text().strip_edges().is_empty()) {
				sql_edit->set_text("CREATE TABLE new_table (\n\tid INTEGER PRIMARY KEY,\n\tname TEXT NOT NULL DEFAULT ''\n);");
			}
			sql_status->set_text(TTR("Runs any SQL at once, in one transaction, and can't be undone: CREATE TABLE, CREATE VIEW, CREATE INDEX, ALTER TABLE, DROP and more. Don't use BEGIN, COMMIT or ROLLBACK."));
			sql_dialog->popup_centered_clamped(Size2(600, 360) * EDSCALE, 0.8);
			sql_edit->grab_focus();
		} break;
		case TABLE_MENU_RENAME: {
			if (_has_pending(table)) {
				status_label->set_text(TTR("Save or revert the edits of this table first."));
				return;
			}
			rename_edit->set_text(table);
			rename_dialog->popup_centered(Size2(360, 0) * EDSCALE);
			rename_edit->select_all();
			rename_edit->grab_focus();
		} break;
		case TABLE_MENU_DELETE: {
			if (_has_pending(table)) {
				status_label->set_text(TTR("Save or revert the edits of this table first."));
				return;
			}
			delete_dialog->set_text(view ? vformat(TTR("Delete the view \"%s\"? Its tables stay."), table) : vformat(TTR("Delete the table \"%s\" with all its rows? This can't be undone."), table));
			delete_dialog->popup_centered();
		} break;
		case TABLE_MENU_REFRESH: {
			_select_table(database, table);
			_update_side_bar();
		} break;
		case TABLE_MENU_OPEN: {
			open_dialog->popup_file_dialog();
		} break;
		case TABLE_MENU_EDIT:
		case TABLE_MENU_ADD_COLUMN: {
			// The change may rebuild the table: pending edits would point at rows that changed.
			if (_has_pending(table)) {
				status_label->set_text(TTR("Save or revert the edits of this table first."));
				return;
			}
			table_dialog->edit_table(database, table, p_id == TABLE_MENU_ADD_COLUMN, callable_mp(this, &DatabaseEditor::_table_dialog_applied));
		} break;
	}
}

void DatabaseEditor::_values_menu_pressed(int p_id) {
	switch (p_id) {
		case VALUES_MENU_INSERT_ROW: {
			_insert_row();
		} break;
		case VALUES_MENU_DELETE_ROWS: {
			_delete_rows();
		} break;
		case VALUES_MENU_SET_NULL: {
			_set_null();
		} break;
		case VALUES_MENU_UNDO: {
			_undo_redo(false);
		} break;
		case VALUES_MENU_REDO: {
			_undo_redo(true);
		} break;
	}
}

void DatabaseEditor::_save() {
	_save_database(database);
}

void DatabaseEditor::_revert() {
	OpenDatabase *entry = _get_selected();
	if (entry == nullptr || !_has_changes(*entry)) {
		return;
	}
	// One action per table with edits; undo brings the edits back.
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : entry->tables) {
		if (E.value->has_changes()) {
			DataTableActions::run(entry->history_id, TTR("Revert Edits"), E.value, callable_mp(E.value.ptr(), &SQLiteDataTable::discard_changes), Callable());
		}
	}
	_queue_refresh();
}

void DatabaseEditor::_create_confirmed() {
	OpenDatabase *entry = _get_selected();
	ERR_FAIL_NULL(entry);
	// The SQL may drop or change any table: pending edits would point at rows that are gone.
	if (_has_changes(*entry)) {
		sql_status->set_text(TTR("Save or revert the pending edits of this database first."));
		return;
	}
	Ref<SQLiteDatabase> connection = _open(database, SQLiteDatabase::OPEN_MODE_READ_WRITE, sql_status);
	if (connection.is_null()) {
		return;
	}
	PackedStringArray before = connection->get_table_names();
	before.append_array(get_view_names(connection));
	Error err = connection->begin_transaction();
	bool ended = false; // The SQL ended the transaction itself: what ran before that is written.
	if (err == OK) {
		err = connection->execute(sql_edit->get_text());
		ended = !connection->is_in_transaction();
	}
	if (err == OK && !ended) {
		err = connection->commit();
	}
	String created;
	if (err != OK) {
		sql_status->set_text(ended ? connection->get_last_error_message() + " " + TTR("The SQL ended the transaction itself: the statements before that are written.") : connection->get_last_error_message());
		if (connection->is_in_transaction()) {
			connection->rollback();
		}
	} else {
		PackedStringArray after = connection->get_table_names();
		after.append_array(get_view_names(connection));
		for (const String &table_name : after) {
			if (!before.has(table_name)) {
				created = table_name;
				break;
			}
		}
	}
	connection->close();
	if (err != OK && !ended) {
		return; // Nothing changed; the dialog stays open with SQLite's message.
	}
	_reset_history(entry);
	_select_table(database, created.is_empty() ? table : created);
	if (err != OK) {
		_report_written(database, TTR("The SQL failed after it ended the transaction itself."));
		return;
	}
	sql_dialog->hide();
	sql_edit->set_text(String());
	_report_written(database, created.is_empty() ? TTR("SQL run.") : vformat(TTR("Created \"%s\"."), created));
}

void DatabaseEditor::_rename_confirmed() {
	const String new_name = rename_edit->get_text().strip_edges();
	if (new_name.is_empty() || new_name == table) {
		return;
	}
	Ref<SQLiteDatabase> connection = _open(database, SQLiteDatabase::OPEN_MODE_READ_WRITE, status_label);
	if (connection.is_null()) {
		return;
	}
	const Error err = connection->execute("ALTER TABLE " + _database_editor_quote(table) + " RENAME TO " + _database_editor_quote(new_name) + ";");
	const String message = connection->get_last_error_message();
	connection->close();
	if (err != OK) {
		status_label->set_text(vformat(TTR("Not renamed: %s"), message));
		return;
	}
	// The history holds edits under the old name.
	_get_selected()->tables.erase(table);
	_reset_history(_get_selected());
	_select_table(database, new_name);
	_report_written(database, vformat(TTR("Renamed to \"%s\"."), new_name));
}

void DatabaseEditor::_delete_confirmed() {
	Ref<SQLiteDatabase> connection = _open(database, SQLiteDatabase::OPEN_MODE_READ_WRITE, status_label);
	if (connection.is_null()) {
		return;
	}
	const Error err = connection->execute(String(view ? "DROP VIEW " : "DROP TABLE ") + _database_editor_quote(table) + ";");
	const String message = connection->get_last_error_message();
	connection->close();
	if (err != OK) {
		status_label->set_text(vformat(TTR("Not deleted: %s"), message));
		return;
	}
	const String deleted = table;
	_get_selected()->tables.erase(table);
	_reset_history(_get_selected());
	_select_table(database, String());
	_report_written(database, vformat(TTR("Deleted \"%s\"."), deleted));
}

void DatabaseEditor::_table_dialog_applied(const String &p_message) {
	OpenDatabase *entry = _get_selected();
	ERR_FAIL_NULL(entry);
	entry->tables.erase(table); // The history may hold edits of columns that changed.
	_reset_history(entry);
	_select_table(database, table);
	_report_written(database, p_message);
}

void DatabaseEditor::_open_file_selected(const String &p_path) {
	edit(ProjectSettings::get_singleton()->localize_path(p_path));
	make_visible();
}

void DatabaseEditor::_open_query() {
	const OpenDatabase *entry = _get_selected();
	if (entry == nullptr) {
		return;
	}
	if (query_edit->get_text().strip_edges().is_empty() && !table.is_empty()) {
		query_edit->set_text("SELECT * FROM " + _database_editor_quote(table) + " LIMIT 100;");
	}
	query_dialog->set_title(vformat(TTR("Query: %s"), entry->path.get_file()));
	query_dialog->popup_centered_clamped(Size2(800, 500) * EDSCALE, 0.8);
	query_edit->grab_focus();
}

void DatabaseEditor::_run_query() {
	query_tree->clear();
	query_status->set_text(String());
	const String sql = query_edit->get_text().strip_edges();
	if (sql.is_empty()) {
		return;
	}
	// A read-only connection: SQLite refuses every write, whatever the SQL is.
	Ref<SQLiteDatabase> connection = _open(database, SQLiteDatabase::OPEN_MODE_READ_ONLY, query_status);
	if (connection.is_null()) {
		return;
	}
	Ref<SQLiteStatement> statement = connection->prepare(sql);
	if (statement.is_null()) {
		query_status->set_text(connection->get_last_error_message());
		connection->close();
		return;
	}
	const int column_count = statement->get_column_count();
	query_tree->set_columns(MAX(1, column_count));
	for (int c = 0; c < column_count; c++) {
		query_tree->set_column_title(c, statement->get_column_name(c));
		query_tree->set_column_clip_content(c, true);
		query_tree->set_column_custom_minimum_width(c, 80 * EDSCALE);
	}
	TreeItem *root = query_tree->create_item();
	int row_count = 0;
	bool truncated = false;
	SQLiteStatement::StepResult result = statement->step();
	while (result == SQLiteStatement::STEP_RESULT_ROW) {
		if (row_count == DATABASE_EDITOR_QUERY_ROW_LIMIT) {
			truncated = true;
			break;
		}
		TreeItem *item = query_tree->create_item(root);
		for (int c = 0; c < column_count; c++) {
			item->set_text(c, _database_editor_cell_text(statement->get_column_value(c)));
		}
		row_count++;
		result = statement->step();
	}
	if (result == SQLiteStatement::STEP_RESULT_ERROR) {
		query_status->set_text(connection->get_last_error_message());
	} else {
		query_status->set_text(truncated ? vformat(TTR("The first %d rows."), DATABASE_EDITOR_QUERY_ROW_LIMIT) : vformat(TTR("%d rows."), row_count));
	}
	statement.unref();
	connection->close();
}

void DatabaseEditor::_query_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key_event = p_event;
	if (key_event.is_valid() && key_event->is_pressed() && !key_event->is_echo() && key_event->is_command_or_control_pressed() && (key_event->get_keycode() == Key::ENTER || key_event->get_keycode() == Key::KP_ENTER)) {
		_run_query();
		query_edit->accept_event();
	}
}

void DatabaseEditor::_grid_gui_input(const Ref<InputEvent> &p_event) {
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
	} else if (key_event->is_command_or_control_pressed() && key_event->get_keycode() == Key::N) {
		_insert_row();
	} else {
		return;
	}
	grid->accept_event();
}

void DatabaseEditor::_file_removed(const String &p_file) {
	// The file is gone: its pending edits can't be saved.
	_close_database(ProjectSettings::get_singleton()->globalize_path(p_file));
}

void DatabaseEditor::_move_database(const String &p_old_path, const String &p_new_file) {
	const OpenDatabase *entry = databases.getptr(p_old_path);
	if (entry == nullptr) {
		return;
	}
	// The history refers to the tables, so it keeps working after the move; the tables keep their pending edits.
	OpenDatabase moved = *entry;
	moved.path = p_new_file;
	databases.erase(p_old_path);
	const String new_path = ProjectSettings::get_singleton()->globalize_path(p_new_file);
	moved.resource->set_path_cache(new_path);
	for (const KeyValue<String, Ref<SQLiteDataTable>> &E : moved.tables) {
		const Variant pending = E.value->get_undo_snapshot();
		E.value->reload(); // Reads the new path, which drops the pending edits.
		E.value->restore_undo_snapshot(pending);
	}
	databases.insert(new_path, moved);
	if (database == p_old_path) {
		database = new_path;
	}
	_update_side_bar();
}

void DatabaseEditor::_files_moved(const String &p_old_file, const String &p_new_file) {
	_move_database(ProjectSettings::get_singleton()->globalize_path(p_old_file), p_new_file);
}

void DatabaseEditor::_folder_moved(const String &p_old_folder, const String &p_new_folder) {
	const String old_prefix = p_old_folder.ends_with("/") ? p_old_folder : p_old_folder + "/";
	const String new_prefix = p_new_folder.ends_with("/") ? p_new_folder : p_new_folder + "/";
	HashMap<String, String> moves; // Globalized old path -> new path as opened.
	for (const KeyValue<String, OpenDatabase> &E : databases) {
		if (E.value.path.begins_with(old_prefix)) {
			moves.insert(E.key, new_prefix + E.value.path.substr(old_prefix.length()));
		}
	}
	for (const KeyValue<String, String> &E : moves) {
		_move_database(E.key, E.value);
	}
}

void DatabaseEditor::_folder_removed(const String &p_folder) {
	const String prefix = p_folder.ends_with("/") ? p_folder : p_folder + "/";
	Vector<String> removed;
	for (const KeyValue<String, OpenDatabase> &E : databases) {
		if (E.value.path.begins_with(prefix)) {
			removed.push_back(E.key);
		}
	}
	for (const String &path : removed) {
		_close_database(path);
	}
}

void DatabaseEditor::_filesystem_changed() {
	// Reading every open database on each scan (every scene save) is wasted work while the dock is hidden.
	if (is_visible_in_tree()) {
		_update_side_bar();
	} else {
		side_bar_outdated = true;
	}
}

void DatabaseEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &DatabaseEditor::_file_removed));
				FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &DatabaseEditor::_files_moved));
				FileSystemDock::get_singleton()->connect(SNAME("folder_moved"), callable_mp(this, &DatabaseEditor::_folder_moved));
				FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &DatabaseEditor::_folder_removed));
			}
			if (EditorFileSystem::get_singleton()) {
				// Database files removed, or tables changed, outside the editor.
				EditorFileSystem::get_singleton()->connect(SNAME("filesystem_changed"), callable_mp(this, &DatabaseEditor::_filesystem_changed));
			}
			save_button->set_tooltip_text(vformat(TTR("Write the pending edits of the database in one transaction (%s in the table)."), ED_GET_SHORTCUT("editor/save_scene")->get_as_text()));
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			_update_side_bar(); // The icons.
			add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
			undo_button->set_button_icon(get_editor_theme_icon(SNAME("UndoRedo")));
			redo_button->set_button_icon(get_editor_theme_icon(SNAME("Redo")));
			revert_button->set_button_icon(get_editor_theme_icon(SNAME("Reload")));
			save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (side_bar_outdated && is_visible_in_tree()) {
				_update_side_bar();
			}
		} break;
	}
}

void DatabaseEditor::edit(const String &p_path, const String &p_table) {
	const String global_path = ProjectSettings::get_singleton()->globalize_path(p_path);
	if (!databases.has(global_path)) {
		OpenDatabase entry;
		entry.path = p_path;
		entry.resource.instantiate();
		entry.resource->set_path_cache(global_path);
		entry.history_id = DataTableActions::create_history_id();
		databases.insert(global_path, entry);
	}
	// Inspecting the open database again keeps the shown table.
	if (global_path != database || (!p_table.is_empty() && p_table != table)) {
		_select_table(global_path, p_table);
	}
	_update_side_bar();
}

PackedStringArray DatabaseEditor::get_unsaved_paths() const {
	PackedStringArray paths;
	for (const KeyValue<String, OpenDatabase> &E : databases) {
		if (_has_changes(E.value)) {
			paths.push_back(E.value.path);
		}
	}
	return paths;
}

bool DatabaseEditor::save_all() {
	Vector<String> paths;
	for (const KeyValue<String, OpenDatabase> &E : databases) {
		paths.push_back(E.key);
	}
	bool saved = true;
	for (const String &path : paths) {
		saved = _save_database(path) == OK && saved;
	}
	return saved;
}

DatabaseEditor::DatabaseEditor() {
	singleton = this;
	set_name(TTRC("Database"));
	set_icon_name("SQLiteDatabase");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_database_bottom_panel", TTRC("Toggle Database Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	VBoxContainer *main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	main_vbox->add_child(toolbar);

	table_menu = memnew(MenuButton);
	table_menu->set_text(TTR("Table"));
	table_menu->set_switch_on_hover(true);
	PopupMenu *popup = table_menu->get_popup();
	popup->add_item(TTR("Open Database..."), TABLE_MENU_OPEN);
	popup->add_separator();
	popup->add_item(TTR("Create with SQL..."), TABLE_MENU_CREATE);
	popup->add_item(TTR("Edit Table..."), TABLE_MENU_EDIT);
	popup->add_item(TTR("Add Column..."), TABLE_MENU_ADD_COLUMN);
	popup->add_item(TTR("Rename..."), TABLE_MENU_RENAME);
	popup->add_item(TTR("Delete..."), TABLE_MENU_DELETE);
	popup->add_separator();
	popup->add_item(TTR("Refresh"), TABLE_MENU_REFRESH);
	popup->connect(SceneStringName(id_pressed), callable_mp(this, &DatabaseEditor::_table_menu_pressed));
	toolbar->add_child(table_menu);

	// Plain items: shortcuts in a PopupMenu would take Ctrl+Z from the rest of the editor; the table handles the keys.
	values_menu = memnew(MenuButton);
	values_menu->set_text(TTR("Values"));
	values_menu->set_switch_on_hover(true);
	popup = values_menu->get_popup();
	popup->add_item(TTR("Insert Row (Ctrl+N in the table)"), VALUES_MENU_INSERT_ROW);
	popup->add_item(TTR("Delete Rows"), VALUES_MENU_DELETE_ROWS);
	popup->add_item(TTR("Set NULL"), VALUES_MENU_SET_NULL);
	popup->add_separator();
	popup->add_item(TTR("Undo"), VALUES_MENU_UNDO);
	popup->add_item(TTR("Redo"), VALUES_MENU_REDO);
	popup->connect(SceneStringName(id_pressed), callable_mp(this, &DatabaseEditor::_values_menu_pressed));
	toolbar->add_child(values_menu);

	query_button = memnew(Button(TTR("Query...")));
	query_button->set_flat(true);
	query_button->set_tooltip_text(TTR("Run a read-only SELECT on the database."));
	query_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_open_query));
	toolbar->add_child(query_button);

	// The toolbar of all data docks: menus, then the row, history and save buttons.
	toolbar->add_child(memnew(VSeparator));
	add_button = DataTableActions::make_tool_button(TTR("Insert a row at the end (Insert or Ctrl+N in the table)."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_insert_row));
	toolbar->add_child(add_button);
	remove_button = DataTableActions::make_tool_button(TTR("Delete the selected rows (Delete)."));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_delete_rows));
	toolbar->add_child(remove_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = DataTableActions::make_tool_button(TTR("Undo the last edit of this database (Ctrl+Z in the table)."));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_undo_redo).bind(false));
	toolbar->add_child(undo_button);
	redo_button = DataTableActions::make_tool_button(TTR("Redo (Ctrl+Shift+Z in the table)."));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_undo_redo).bind(true));
	toolbar->add_child(redo_button);
	revert_button = DataTableActions::make_tool_button(TTR("Discard the pending edits of the database (can be undone)."));
	revert_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_revert));
	toolbar->add_child(revert_button);
	save_button = DataTableActions::make_tool_button(String());
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DatabaseEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));
	grid = memnew(EditorDataGrid); // Added below the toolbar.
	toolbar->add_child(grid->create_search_bar());

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(split);

	side_bar = memnew(Tree);
	side_bar->set_custom_minimum_size(Size2(200 * EDSCALE, 0));
	side_bar->set_hide_root(true);
	side_bar->connect(SceneStringName(item_selected), callable_mp(this, &DatabaseEditor::_side_bar_selected));
	side_bar->connect("button_clicked", callable_mp(this, &DatabaseEditor::_side_bar_button_clicked));
	split->add_child(side_bar);

	grid->set_h_size_flags(SIZE_EXPAND_FILL);
	grid->set_commit_edits(false); // Every edit becomes an undo action of the database (DataTableActions).
	grid->set_select_mode(DataGrid::SELECT_MODE_CELLS);
	grid->set_sortable(true);
	grid->set_row_numbers_visible(true);
	grid->set_column_types_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell; edits stay pending (marked) until Save. Click a column title to sort."));
	grid->connect("cell_edited", callable_mp(this, &DatabaseEditor::_cell_edited));
	grid->connect("cells_pasted", callable_mp(this, &DatabaseEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &DatabaseEditor::_insert_row).unbind(1));
	grid->connect("rows_removal_requested", callable_mp(this, &DatabaseEditor::_rows_removal_requested));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &DatabaseEditor::_grid_gui_input));
	split->add_child(grid);
	// Shown on the empty table.
	empty_label = memnew(Label);
	empty_label->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	empty_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_theme_type_variation("HeaderSmall");
	grid->add_child(empty_label);

	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	main_vbox->add_child(status_label);

	close_prompt = memnew(ConfirmationDialog);
	close_prompt->set_title(TTR("Unsaved Edits"));
	close_prompt->set_ok_button_text(TTR("Save"));
	close_prompt->add_button(TTR("Discard"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "discard");
	close_prompt->connect(SceneStringName(confirmed), callable_mp(this, &DatabaseEditor::_close_saving));
	close_prompt->connect("custom_action", callable_mp(this, &DatabaseEditor::_close_discarding).unbind(1));
	add_child(close_prompt);

	sql_dialog = memnew(ConfirmationDialog);
	sql_dialog->set_title(TTR("Create with SQL"));
	sql_dialog->set_ok_button_text(TTR("Run"));
	sql_dialog->set_hide_on_ok(false); // Stays open on an SQL error.
	VBoxContainer *sql_vbox = memnew(VBoxContainer);
	sql_dialog->add_child(sql_vbox);
	sql_edit = memnew(TextEdit);
	sql_edit->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	sql_edit->set_v_size_flags(SIZE_EXPAND_FILL);
	sql_vbox->add_child(sql_edit);
	sql_status = memnew(Label);
	sql_status->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	sql_vbox->add_child(sql_status);
	sql_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatabaseEditor::_create_confirmed));
	add_child(sql_dialog);

	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_title(TTR("Rename Table"));
	rename_edit = memnew(LineEdit);
	rename_dialog->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatabaseEditor::_rename_confirmed));
	add_child(rename_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTR("Delete"));
	delete_dialog->set_ok_button_text(TTR("Delete"));
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatabaseEditor::_delete_confirmed));
	add_child(delete_dialog);

	table_dialog = memnew(DatabaseTableDialog);
	add_child(table_dialog);

	open_dialog = memnew(EditorFileDialog);
	open_dialog->set_title(TTR("Open Database"));
	open_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	open_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	open_dialog->add_filter("*.db, *.sqlite, *.sqlite3, *.db3", TTR("SQLite Database"));
	open_dialog->connect("file_selected", callable_mp(this, &DatabaseEditor::_open_file_selected));
	add_child(open_dialog);

	query_dialog = memnew(AcceptDialog);
	query_dialog->set_ok_button_text(TTR("Run"));
	query_dialog->set_hide_on_ok(false);
	VBoxContainer *query_vbox = memnew(VBoxContainer);
	query_dialog->add_child(query_vbox);
	query_edit = memnew(TextEdit);
	query_edit->set_custom_minimum_size(Size2(0, 100) * EDSCALE);
	query_vbox->add_child(query_edit);
	query_tree = memnew(Tree);
	query_tree->set_hide_root(true);
	query_tree->set_column_titles_visible(true);
	query_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	query_vbox->add_child(query_tree);
	query_status = memnew(Label);
	query_status->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	query_vbox->add_child(query_status);
	query_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DatabaseEditor::_run_query));
	query_edit->connect(SceneStringName(gui_input), callable_mp(this, &DatabaseEditor::_query_gui_input));
	query_edit->set_tooltip_text(TTR("Ctrl+Enter runs the query."));
	add_child(query_dialog);
}

DatabaseEditor::~DatabaseEditor() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
