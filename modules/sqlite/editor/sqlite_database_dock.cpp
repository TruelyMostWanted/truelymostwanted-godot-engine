/**************************************************************************/
/*  sqlite_database_dock.cpp                                              */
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

#include "sqlite_database_dock.h"

#include "../sqlite_statement.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/data/data_transfer_style.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

// SQLiteDatabaseDockGrid

String SQLiteDatabaseDockGrid::_get_column_title(int p_column) const {
	if (p_column >= 0 && p_column < titles.size()) {
		return titles[p_column];
	}
	return DataTableGrid::_get_column_title(p_column);
}

String SQLiteDatabaseDockGrid::_get_column_title_suffix(int p_column) const {
	return p_column >= 0 && p_column < title_suffixes.size() ? title_suffixes[p_column] : String();
}

String SQLiteDatabaseDockGrid::_get_cell_text(int p_row, int p_column) const {
	const Ref<DataTable> grid_table = get_table();
	if (grid_table.is_valid() && grid_table->has_cell(p_row, p_column)) {
		const Variant value = grid_table->get_cell(p_row, p_column);
		if (value.get_type() == Variant::PACKED_BYTE_ARRAY) {
			return String::humanize_size(PackedByteArray(value).size()); // As the Tables dock shows bytes.
		}
	}
	return DataTableGrid::_get_cell_text(p_row, p_column);
}

bool SQLiteDatabaseDockGrid::_is_cell_italic(int p_row, int p_column) const {
	// "none" and "NULL" in the Default column of the Columns tab.
	const Ref<DataTable> grid_table = get_table();
	if (p_column == default_column && grid_table.is_valid() && grid_table->has_cell(p_row, p_column)) {
		const String text = grid_table->get_cell(p_row, p_column);
		return text == "none" || text == "NULL";
	}
	return false;
}

bool SQLiteDatabaseDockGrid::_is_cell_editable(int p_row, int p_column) const {
	return rows.is_valid() ? rows->is_cell_editable(p_row, p_column) : true;
}

Color SQLiteDatabaseDockGrid::_get_cell_background_color(int p_row, int p_column) const {
	if (rows.is_valid()) {
		if (p_row == rows->get_failed_row()) {
			return style.bad_background;
		}
		if (rows->is_cell_pending(p_row, p_column)) {
			Color color = style.accent;
			color.a = 0.22;
			return color;
		}
	}
	return DataTableGrid::_get_cell_background_color(p_row, p_column);
}

Color SQLiteDatabaseDockGrid::_get_cell_font_color(int p_row, int p_column) const {
	const Ref<DataTable> grid_table = get_table();
	if (p_column == default_column && grid_table.is_valid() && grid_table->has_cell(p_row, p_column)) {
		const String text = grid_table->get_cell(p_row, p_column);
		if (text == "none" || text == "NULL") {
			return style.text_dim;
		}
	}
	if (rows.is_valid() && grid_table.is_valid() && grid_table->has_cell(p_row, p_column)) {
		const Variant::Type type = grid_table->get_column_type(p_column);
		if (type == Variant::INT || type == Variant::FLOAT) {
			return style.number;
		}
	}
	return DataTableGrid::_get_cell_font_color(p_row, p_column);
}

String SQLiteDatabaseDockGrid::_get_cell_tooltip(int p_row, int p_column) const {
	if (rows.is_valid()) {
		if (p_row == rows->get_failed_row()) {
			return rows->get_failed_message();
		}
		if (rows->is_cell_pending(p_row, p_column)) {
			return TTR("Not saved yet.");
		}
	}
	return DataTableGrid::_get_cell_tooltip(p_row, p_column);
}

// SQLiteDatabaseDock

static Button *_sqlite_dock_button(const String &p_text, const String &p_tooltip = String()) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	return button;
}

void SQLiteDatabaseDock::_bind_methods() {
}

SQLiteDatabaseDock::Database *SQLiteDatabaseDock::_get_database() {
	return current >= 0 && current < databases.size() ? &databases.write[current] : nullptr;
}

String SQLiteDatabaseDock::get_current_path() const {
	const Database *database = _get_database();
	return database ? database->path : String();
}

const SQLiteDatabaseDock::Database *SQLiteDatabaseDock::_get_database() const {
	return current >= 0 && current < databases.size() ? &databases[current] : nullptr;
}

String SQLiteDatabaseDock::_get_table() const {
	const Database *database = _get_database();
	return database ? database->table : String();
}

bool SQLiteDatabaseDock::_is_read_only() const {
	const Database *database = _get_database();
	return !database || !database->write_error.is_empty();
}

bool SQLiteDatabaseDock::_is_view(const String &p_table) const {
	return view_names.has(p_table);
}

Ref<SQLiteDatabaseDockRows> SQLiteDatabaseDock::_get_rows(const String &p_table) {
	Database *database = _get_database();
	ERR_FAIL_NULL_V(database, Ref<SQLiteDatabaseDockRows>());
	if (!database->rows.has(p_table)) {
		Ref<SQLiteDatabaseDockRows> rows;
		rows.instantiate();
		rows->set_changed_callback(callable_mp(this, &SQLiteDatabaseDock::_rows_changed));
		rows->load(database->path, p_table);
		database->rows[p_table] = rows;
	}
	return database->rows[p_table];
}

int SQLiteDatabaseDock::_get_pending(const String &p_table) const {
	const Database *database = _get_database();
	if (!database) {
		return 0;
	}
	int count = 0;
	for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : database->rows) {
		if (p_table.is_empty() || entry.key == p_table) {
			count += entry.value->get_pending_count();
		}
	}
	return count;
}

void SQLiteDatabaseDock::_show_error(const String &p_message) {
	error_dialog->set_text(p_message);
	DataTransferStyle::popup_in_editor(error_dialog, Size2(420, 0) * EDSCALE);
}

// Databases and Tables

void SQLiteDatabaseDock::_refresh_databases() {
	database_tree->clear();
	TreeItem *root = database_tree->create_item();
	for (int i = 0; i < databases.size(); i++) {
		const String file = databases[i].path.get_file();
		if (!database_filter.is_empty() && file.findn(database_filter) < 0) {
			continue;
		}
		TreeItem *item = database_tree->create_item(root);
		item->set_metadata(0, i);
		item->set_icon(0, get_editor_theme_icon(SNAME("SQLiteDatabase")));
		item->set_text(0, file);
		item->set_text(1, databases[i].path.get_base_dir());
		item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_custom_color(1, style.text_dim);
		item->set_tooltip_text(0, databases[i].path);
		if (i == current) {
			item->select(0);
		}
	}
}

void SQLiteDatabaseDock::_refresh_tables(const String &p_select) {
	table_names.clear();
	view_names.clear();
	table_tree->clear();
	Database *database = _get_database();
	if (!database) {
		_refresh_content();
		return;
	}
	TreeItem *root = table_tree->create_item();
	// A locked or broken file opens but cannot be read: say so instead of showing an empty database (#877).
	const SQLiteDatabaseDockRows::Access access = SQLiteDatabaseDockRows::check_access(database->path);
	const String read_error = access.read_error;
	database->write_error = access.write_error;
	const Ref<SQLiteDatabase> connection = read_error.is_empty() ? SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_ONLY) : Ref<SQLiteDatabase>();
	if (read_error != database->read_error) {
		database->read_error = read_error;
		if (!read_error.is_empty()) {
			_show_error(vformat(TTR("%s cannot be read: %s\nIt may be locked by another program (a running game, a database tool). Close it, then select the database again."), database->path.get_file(), read_error));
		}
	}
	if (connection.is_valid() && read_error.is_empty()) {
		// The list is read again here, so rows that another program changed must be too: else list and grid disagree.
		Vector<String> stale;
		for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : database->rows) {
			if (entry.value->is_stale()) {
				stale.push_back(entry.key);
			}
		}
		for (const String &name : stale) {
			database->rows.erase(name);
		}
		// The tables in database order (`sqlite-dock-rows.png`), not sorted by name.
		const PackedStringArray sorted = connection->get_table_names();
		PackedStringArray tables;
		const TypedArray<Dictionary> created = connection->query("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY rowid;");
		for (int i = 0; i < created.size(); i++) {
			const String name = Dictionary(created[i]).get("name", String());
			if (sorted.has(name)) {
				tables.push_back(name);
			}
		}
		for (const String &name : sorted) {
			if (!tables.has(name)) {
				tables.push_back(name);
			}
		}
		view_names = SQLiteDatabaseDockSchema::get_view_names(connection);
		table_names = tables;
		table_names.append_array(view_names);
		database->tables = table_names;
		database->views = view_names;
		for (const String &name : table_names) {
			if (!table_filter.is_empty() && name.findn(table_filter) < 0) {
				continue;
			}
			const bool view = view_names.has(name);
			TreeItem *item = table_tree->create_item(root);
			item->set_metadata(0, name);
			item->set_icon(0, get_editor_theme_icon(SNAME("Grid")));
			item->set_icon_modulate(0, style.text_dim);
			item->set_text(0, name);
			if (view) {
				item->set_text(1, TTR("view"));
			} else {
				const int64_t count = connection->get_row_count(name);
				item->set_text(1, vformat(TTRN("%d row", "%d rows", (int)count), (int)count));
			}
			item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
			item->set_custom_color(1, style.text_dim);
			PackedStringArray lines;
			if (view) {
				lines.push_back(TTR("A view: it is listed and read, not edited."));
			} else {
				const PackedStringArray indexes = SQLiteDatabaseDockSchema::get_index_names(connection, name);
				const PackedStringArray triggers = SQLiteDatabaseDockSchema::get_trigger_names(connection, name);
				if (!indexes.is_empty()) {
					lines.push_back(TTR("Indexes:") + " " + String(", ").join(indexes));
				}
				if (!triggers.is_empty()) {
					lines.push_back(TTR("Triggers:") + " " + String(", ").join(triggers));
				}
			}
			item->set_tooltip_text(0, String("\n").join(lines));
		}
		connection->close();
	} else if (!read_error.is_empty()) {
		// Locked: the tables of the last read stay listed and the shown one stays open, marked as not readable.
		table_names = database->tables;
		view_names = database->views;
		for (const String &name : table_names) {
			TreeItem *item = table_tree->create_item(root);
			item->set_metadata(0, name);
			item->set_icon(0, get_editor_theme_icon(SNAME("Grid")));
			item->set_icon_modulate(0, style.text_dim);
			item->set_text(0, name);
			item->set_text(1, TTR("locked"));
			item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
			item->set_custom_color(1, style.text_dim);
			item->set_tooltip_text(0, read_error);
		}
		if (connection.is_valid()) {
			connection->close();
		}
	}
	if (!p_select.is_empty()) {
		database->table = p_select;
	}
	if (!table_names.has(database->table)) {
		database->table = table_names.is_empty() ? String() : table_names[0];
	}
	for (TreeItem *item = root->get_first_child(); item; item = item->get_next()) {
		if (String(item->get_metadata(0)) == database->table) {
			item->select(0);
		}
	}
	no_tables_label->set_visible(table_names.is_empty());
	_refresh_content();
}

void SQLiteDatabaseDock::_database_selected() {
	if (updating) {
		return;
	}
	TreeItem *item = database_tree->get_selected();
	if (!item) {
		return;
	}
	if (current != int(item->get_metadata(0))) {
		current = item->get_metadata(0);
		_clear_query_result();
	}
	_refresh_tables();
}

// A result belongs to the database it ran on: another database starts with an empty Query tab.
void SQLiteDatabaseDock::_clear_query_result() {
	_show_result(SQLiteDatabaseDockSchema::ScriptResult(), 0, 0);
	query_status_label->set_text(String());
}

void SQLiteDatabaseDock::_table_selected() {
	if (updating) {
		return;
	}
	TreeItem *item = table_tree->get_selected();
	Database *database = _get_database();
	if (!item || !database) {
		return;
	}
	database->table = item->get_metadata(0);
	_refresh_content();
}

void SQLiteDatabaseDock::_table_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed() && button->get_button_index() == MouseButton::RIGHT) {
		TreeItem *item = table_tree->get_item_at_position(button->get_position());
		if (item) {
			item->select(0);
			table_menu->set_position(table_tree->get_screen_position() + button->get_position());
			table_menu->reset_size();
			table_menu->popup();
		}
	}
}

void SQLiteDatabaseDock::_table_menu_id_pressed(int p_id) {
	switch (p_id) {
		case 0:
			_rename_table_requested();
			break;
		case 1:
			_duplicate_table_requested();
			break;
		case 2:
			_delete_table_requested();
			break;
	}
}

void SQLiteDatabaseDock::_database_filter_changed(const String &p_text) {
	database_filter = p_text;
	updating = true;
	_refresh_databases();
	updating = false;
}

void SQLiteDatabaseDock::_table_filter_changed(const String &p_text) {
	table_filter = p_text;
	_refresh_tables(_get_table());
}

void SQLiteDatabaseDock::edit_path(const String &p_path) {
	if (p_path.is_empty()) {
		return;
	}
	int index = -1;
	for (int i = 0; i < databases.size(); i++) {
		if (databases[i].path == p_path) {
			index = i;
		}
	}
	if (index < 0) {
		Database database;
		database.path = p_path;
		databases.push_back(database);
		index = databases.size() - 1;
	}
	if (current != index) {
		current = index;
		_clear_query_result();
		updating = true;
		_refresh_databases();
		updating = false;
		_refresh_tables();
	} else {
		// The file may have changed outside of the dock.
		_refresh_tables(_get_table());
	}
	make_visible();
}

// Database files

void SQLiteDatabaseDock::_database_file_requested(int p_action) {
	file_action = DatabaseFileAction(p_action);
	file_dialog->clear_filters();
	file_dialog->add_filter("*.db,*.sqlite,*.sqlite3,*.db3", TTR("SQLite Database"));
	if (p_action == FILE_ACTION_NEW) {
		file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
		file_dialog->set_title(TTR("New Database"));
		file_dialog->set_current_path("user://new_database.db");
	} else {
		file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
		file_dialog->set_title(TTR("Open Database"));
	}
	file_dialog->popup_file_dialog();
}

void SQLiteDatabaseDock::_database_file_selected(const String &p_path) {
	String path = p_path;
	if (file_action == FILE_ACTION_NEW) {
		if (!SQLiteDatabaseDockSchema::is_database_file(path)) {
			path += ".db";
		}
		if (!FileAccess::exists(path)) {
			Ref<SQLiteDatabase> database;
			database.instantiate();
			if (database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) != OK) {
				_show_error(database->get_last_error_message());
				return;
			}
			database->close();
		}
	}
	edit_path(path);
}

void SQLiteDatabaseDock::_new_table_requested() {
	const Database *database = _get_database();
	if (!database) {
		return;
	}
	new_table_dialog->popup_for(database->path, String());
}

void SQLiteDatabaseDock::_table_created(const String &p_path, const String &p_table) {
	edit_path(p_path);
	Database *database = _get_database();
	if (database) {
		database->rows.erase(p_table); // Only the new table: the pending rows of the other tables stay.
	}
	_refresh_tables(p_table);
}

void SQLiteDatabaseDock::_rename_table_requested() {
	const String table = _get_table();
	if (table.is_empty()) {
		return;
	}
	_ensure_saved(table, callable_mp(this, &SQLiteDatabaseDock::_open_name_dialog).bind(int(NAME_RENAME_TABLE), TTR("Rename Table"), table, table));
}

void SQLiteDatabaseDock::_duplicate_table_requested() {
	const String table = _get_table();
	if (table.is_empty()) {
		return;
	}
	_ensure_saved(table, callable_mp(this, &SQLiteDatabaseDock::_open_name_dialog).bind(int(NAME_DUPLICATE_TABLE), TTR("Duplicate Table"), table + "_copy", table));
}

void SQLiteDatabaseDock::_delete_table_requested() {
	const String table = _get_table();
	if (table.is_empty()) {
		return;
	}
	delete_dialog->set_text(vformat(TTR("Delete the table %s with its %d rows? This cannot be undone."), table, _is_view(table) ? 0 : (int)_get_rows(table)->get_table()->get_row_count()));
	DataTransferStyle::popup_in_editor(delete_dialog, Size2());
}

void SQLiteDatabaseDock::_delete_table_confirmed() {
	Database *database = _get_database();
	const String table = _get_table();
	if (!database || table.is_empty()) {
		return;
	}
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	String message = TTR("The database can't be opened for writing.");
	Error err = ERR_CANT_OPEN;
	if (connection.is_valid()) {
		if (_is_view(table)) {
			err = connection->execute("DROP VIEW " + SQLiteDatabaseDockSchema::quote(table) + ";");
			message = connection->get_last_error_message();
		} else {
			err = SQLiteDatabaseDockSchema::delete_table(connection, table, message);
		}
		connection->close();
	}
	if (err != OK) {
		_show_error(message);
		return;
	}
	database->rows.erase(table);
	_after_structure_change(String());
}

void SQLiteDatabaseDock::_open_name_dialog(int p_action, const String &p_title, const String &p_text, const String &p_target) {
	name_action = NameAction(p_action);
	name_target = p_target;
	name_dialog->set_title(p_title);
	name_edit->set_text(p_text);
	_name_text_changed(p_text);
	DataTransferStyle::popup_in_editor(name_dialog, Size2(360, 0) * EDSCALE);
	name_edit->select_all();
	name_edit->grab_focus();
}

void SQLiteDatabaseDock::_name_text_changed(const String &p_text) {
	const String name = p_text.strip_edges();
	String problem;
	if (name.is_empty()) {
		problem = TTR("Enter a name.");
	} else if (name_action == NAME_ADD_COLUMN || name_action == NAME_RENAME_COLUMN) {
		for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : column_specs) {
			if (spec.name.to_lower() == name.to_lower() && spec.name != name_target) {
				problem = vformat(TTR("The table has a column %s already."), name);
			}
		}
	} else if (name.to_lower() != name_target.to_lower() && table_names.has(name)) {
		problem = vformat(TTR("The database has a table named %s already."), name);
	}
	name_message->set_text(problem);
	name_dialog->get_ok_button()->set_disabled(!problem.is_empty());
}

void SQLiteDatabaseDock::_name_confirmed() {
	Database *database = _get_database();
	if (!database) {
		return;
	}
	const String name = name_edit->get_text().strip_edges();
	const String table = database->table;
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	if (connection.is_null()) {
		_show_error(TTR("The database can't be opened for writing."));
		return;
	}
	String message;
	Error err = OK;
	String select = table;
	switch (name_action) {
		case NAME_RENAME_TABLE: {
			err = SQLiteDatabaseDockSchema::rename_table(connection, name_target, name, message);
			select = name;
			database->rows.erase(name_target);
		} break;
		case NAME_DUPLICATE_TABLE: {
			err = SQLiteDatabaseDockSchema::duplicate_table(connection, name_target, name, message);
			select = name;
		} break;
		case NAME_ADD_COLUMN: {
			SQLiteDatabaseDockSchema::ColumnSpec spec;
			spec.name = name;
			err = SQLiteDatabaseDockSchema::add_column(connection, table, spec, message);
		} break;
		case NAME_RENAME_COLUMN: {
			err = SQLiteDatabaseDockSchema::rename_column(connection, table, name_target, name, message);
		} break;
	}
	connection->close();
	if (err != OK) {
		_show_error(message);
		return;
	}
	database->rows.erase(table);
	_after_structure_change(select);
}

void SQLiteDatabaseDock::_after_structure_change(const String &p_select) {
	Database *database = _get_database();
	if (database) {
		database->rows.erase(p_select);
		database->rows.erase(database->table);
	}
	_refresh_tables(p_select);
}

// Pending rows

void SQLiteDatabaseDock::_ensure_saved(const String &p_table, const Callable &p_then) {
	const int pending = _get_pending(p_table);
	if (pending == 0) {
		p_then.call();
		return;
	}
	continue_after_save = p_then;
	unsaved_table = p_table;
	unsaved_dialog->popup_for(p_table.is_empty() ? _get_database()->path.get_file() : p_table, pending);
}

bool SQLiteDatabaseDock::_save_database(Database &p_database, String &r_message, String &r_failed_table) {
	r_message = String();
	r_failed_table = String();
	Vector<Ref<SQLiteDatabaseDockRows>> changed;
	Vector<String> names;
	for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : p_database.rows) {
		if (entry.value->has_pending()) {
			changed.push_back(entry.value);
			names.push_back(entry.key);
		}
	}
	if (changed.is_empty()) {
		return true;
	}
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(p_database.path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	if (connection.is_null()) {
		r_message = TTR("The database can't be opened for writing. It may be busy or locked.");
		return false;
	}
	Error err = connection->begin_transaction();
	if (err == OK) {
		// Foreign keys are checked at COMMIT: the tables are written in any order.
		err = connection->execute("PRAGMA defer_foreign_keys = ON;");
	}
	for (int i = 0; err == OK && i < changed.size(); i++) {
		err = changed[i]->write(connection, r_message);
		r_failed_table = err == OK ? String() : names[i];
	}
	if (err == OK) {
		err = connection->commit();
		if (err != OK) {
			r_message = connection->get_last_error_message();
		}
	}
	if (err != OK) {
		if (connection->is_in_transaction()) {
			connection->rollback();
		}
		connection->close();
		return false;
	}
	connection->close();
	for (const Ref<SQLiteDatabaseDockRows> &rows : changed) {
		rows->reload();
	}
	return true;
}

void SQLiteDatabaseDock::_unsaved_save() {
	Database *database = _get_database();
	String message;
	String failed;
	if (!database || !_save_database(*database, message, failed)) {
		continue_after_save = Callable();
		_show_error(message);
		return;
	}
	_refresh_tables(database->table);
	const Callable then = continue_after_save;
	continue_after_save = Callable();
	if (then.is_valid()) {
		then.call();
	}
}

void SQLiteDatabaseDock::_unsaved_discard() {
	Database *database = _get_database();
	if (database) {
		for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : database->rows) {
			if (unsaved_table.is_empty() || entry.key == unsaved_table) {
				entry.value->discard();
			}
		}
	}
	const Callable then = continue_after_save;
	continue_after_save = Callable();
	if (then.is_valid()) {
		then.call();
	}
}

PackedStringArray SQLiteDatabaseDock::get_unsaved_paths() const {
	PackedStringArray paths;
	for (const Database &database : databases) {
		for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : database.rows) {
			if (entry.value->has_pending()) {
				paths.push_back(database.path);
				break;
			}
		}
	}
	return paths;
}

bool SQLiteDatabaseDock::save_all() {
	bool ok = true;
	for (int i = 0; i < databases.size(); i++) {
		String message;
		String failed;
		if (!_save_database(databases.write[i], message, failed)) {
			ok = false;
			current = i;
			updating = true;
			_refresh_databases();
			updating = false;
			if (!failed.is_empty()) {
				databases.write[i].table = failed;
			}
			_refresh_tables(databases[i].table);
			_show_error(message);
		}
	}
	if (ok) {
		_refresh_tables(_get_table());
	}
	return ok;
}

// Content

void SQLiteDatabaseDock::_refresh_content() {
	Database *database = _get_database();
	const bool has_table = database && !database->table.is_empty();
	content_box->set_visible(has_table);
	empty_box->set_visible(!has_table);
	if (!database) {
		empty_label->set_text(TTR("No database is open."));
		empty_hint_label->set_text(TTR("Create one with [+], or double-click a database in the FileSystem dock."));
		create_table_button->hide();
	} else if (!has_table) {
		empty_label->set_text(TTR("This database has no tables yet."));
		empty_hint_label->set_text(TTR("or use Save In SQLite Database on an array, dictionary, resource or node"));
		create_table_button->show();
	}
	if (has_table) {
		const Ref<SQLiteDatabaseDockRows> rows = _get_rows(database->table);
		rows_grid->set_rows(rows);
		rows_grid->set_table(rows->get_table());
		const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
		column_specs = connection.is_valid() ? SQLiteDatabaseDockSchema::get_columns(connection, database->table) : Vector<SQLiteDatabaseDockSchema::ColumnSpec>();
		if (connection.is_valid()) {
			connection->close();
		}
		PackedStringArray titles;
		PackedStringArray suffixes;
		for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : column_specs) {
			titles.push_back(spec.name);
			// "TEXT · key": the type and the key mark, small and in the type color.
			String suffix = spec.type;
			if (spec.is_primary()) {
				suffix += (suffix.is_empty() ? String() : String(U" · ")) + TTR("key");
			}
			suffixes.push_back(suffix);
		}
		rows_grid->set_titles(titles, suffixes);
		// The columns share the full width (`sqlite-dock-rows.png`), each at least as wide as its title.
		for (int i = 0; i < rows->get_table()->get_column_count(); i++) {
			rows_grid->set_column_expand(i, true);
		}
		_refresh_columns();
		_refresh_rows_status();
	}
	_update_buttons();
}

void SQLiteDatabaseDock::_refresh_columns() {
	columns_table.instantiate();
	columns_table->add_column("name", Variant::STRING);
	columns_table->add_column("type", Variant::STRING);
	columns_table->add_column("key", Variant::STRING);
	columns_table->add_column("not_null", Variant::STRING);
	columns_table->add_column("default", Variant::STRING);
	for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : column_specs) {
		Dictionary row;
		row["name"] = spec.name;
		row["type"] = spec.type.is_empty() ? String("TEXT") : spec.type.to_upper();
		row["key"] = spec.is_primary() ? U"●" : U"○";
		row["not_null"] = spec.not_null ? String(U"✓") : String();
		String default_text = SQLiteDatabaseDockSchema::default_sql_to_text(spec.default_sql);
		if (default_text.is_empty()) {
			default_text = spec.not_null ? String("none") : String("NULL");
		}
		row["default"] = default_text;
		columns_table->add_row(row);
	}
	columns_grid->set_table(columns_table);
	PackedStringArray titles;
	titles.push_back(TTR("Name"));
	titles.push_back(TTR("Type"));
	titles.push_back(TTR("Key"));
	titles.push_back(TTR("Not empty"));
	titles.push_back(TTR("Default"));
	columns_grid->set_titles(titles);
	// Name, Type and Default fit their content and share the free width; Key and Not empty stay narrow, so a default
	// like CURRENT_TIMESTAMP is not cut (`sqlite-dock-columns.png`).
	columns_grid->set_column_width(0, 0);
	columns_grid->set_column_expand(0, true);
	columns_grid->set_column_width(1, 0);
	columns_grid->set_column_expand(1, true);
	columns_grid->set_column_width(2, 60 * EDSCALE);
	columns_grid->set_column_width(3, 100 * EDSCALE);
	columns_grid->set_column_width(4, 0);
	columns_grid->set_column_expand(4, true);
	for (int i = 0; i < 5; i++) {
		columns_grid->set_column_editable(i, i == 0 || i == 4);
	}
	columns_grid->set_default_column(4);
}

void SQLiteDatabaseDock::_refresh_rows_status() {
	const Database *database = _get_database();
	if (!database || database->table.is_empty() || !database->rows.has(database->table)) {
		return;
	}
	const Ref<SQLiteDatabaseDockRows> rows = database->rows[database->table];
	String left;
	if (!rows->is_loaded()) {
		left = TTR("The table can't be read. The database may be busy or locked.");
	} else {
		const int count = rows->get_table()->get_row_count();
		const int column_count = rows->get_table()->get_column_count();
		left = vformat(TTRN(U"%s · %d row · ", U"%s · %d rows · ", count), database->table, count) + vformat(TTRN("%d column", "%d columns", column_count), column_count);
		if (rows->is_view()) {
			left += String(U" · ") + TTR("view, read only");
		}
		if (database->path.begins_with("user://")) {
			left += String(U" · ") + TTR("in user://");
		}
	}
	if (!database->write_error.is_empty() && database->read_error.is_empty()) {
		left += String(U" · ") + vformat(TTR("read only while it lasts: %s"), database->write_error);
	}
	rows_status_label->set_text(left);
	const int pending = _get_pending();
	rows_pending_label->set_text(pending > 0 ? vformat(TTRN("%d pending change", "%d pending changes", pending), pending) + String(U" · ") + TTR("Ctrl+S saves") : String());
}

void SQLiteDatabaseDock::_rows_changed() {
	if (updating) {
		return;
	}
	const Database *database = _get_database();
	if (database && database->rows.has(database->table)) {
		const Ref<SQLiteDatabaseDockRows> rows = database->rows[database->table];
		if (rows_grid->get_table() != rows->get_table()) {
			rows_grid->set_rows(rows);
			rows_grid->set_table(rows->get_table());
		}
		rows_grid->queue_redraw();
	}
	_refresh_rows_status();
	_update_buttons();
}

void SQLiteDatabaseDock::_update_buttons() {
	const Database *database = _get_database();
	const bool read_only = _is_read_only();
	const String table = _get_table();
	const bool has_table = !table.is_empty();
	const bool view = has_table && _is_view(table);
	table_add_button->set_disabled(!database);
	table_rename_button->set_disabled(!has_table || read_only || view);
	table_duplicate_button->set_disabled(!has_table || read_only || view);
	table_delete_button->set_disabled(!has_table || read_only);

	Ref<SQLiteDatabaseDockRows> rows;
	if (database && has_table && database->rows.has(table)) {
		rows = database->rows[table];
	}
	const bool can_edit = rows.is_valid() && rows->is_loaded() && !read_only && !view;
	rows_grid->set_editable(can_edit);
	add_row_button->set_disabled(!can_edit);
	duplicate_row_button->set_disabled(!can_edit || rows_grid->get_selected_row_count() == 0);
	delete_row_button->set_disabled(!can_edit || rows_grid->get_selected_row_count() == 0);
	set_null_button->set_disabled(!can_edit || rows_grid->get_selected_row_count() == 0 || !rows->is_column_editable(rows_grid->get_selected_cell().x));
	undo_button->set_disabled(rows.is_null() || !rows->can_undo());
	redo_button->set_disabled(rows.is_null() || !rows->can_redo());

	const bool can_change = has_table && !read_only && !view;
	const int selected = _get_selected_column();
	add_column_button->set_disabled(!can_change);
	rename_column_button->set_disabled(!can_change || selected < 0);
	change_type_button->set_disabled(!can_change || selected < 0);
	delete_column_button->set_disabled(!can_change || selected < 0 || column_specs.size() < 2);
	move_up_button->set_disabled(!can_change || selected <= 0);
	move_down_button->set_disabled(!can_change || selected < 0 || selected >= column_specs.size() - 1);
	columns_grid->set_editable(can_change);
	run_button->set_disabled(!database);
}

void SQLiteDatabaseDock::_set_page(int p_page) {
	page = Page(p_page);
	for (int i = 0; i < PAGE_MAX; i++) {
		pages[i]->set_visible(i == p_page);
		tab_buttons[i]->set_pressed_no_signal(i == p_page);
	}
	_update_buttons();
}

// Rows

void SQLiteDatabaseDock::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	const Ref<SQLiteDatabaseDockRows> rows = _get_rows(_get_table());
	rows->set_cell(p_row, p_column, p_value, p_value.get_type() != Variant::NIL);
	_show_refused(rows);
}

void SQLiteDatabaseDock::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	const Ref<SQLiteDatabaseDockRows> rows = _get_rows(_get_table());
	rows->set_cells(p_rows, p_columns, p_values);
	_show_refused(rows);
}

void SQLiteDatabaseDock::_cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message) {
	// The grid refuses a text that is no value of a typed column (`abc` into INTEGER) before the rows see it (R7).
	const Ref<SQLiteDatabaseDockRows> rows = _get_rows(_get_table());
	String message = p_message;
	if (rows.is_valid() && p_columns.size() == 1) {
		Variant value;
		const String reason = rows->convert_value(p_columns[0], p_texts[0], value);
		message = reason.is_empty() ? message : reason; // Says it in SQL types.
	}
	EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
}

void SQLiteDatabaseDock::_show_refused(const Ref<SQLiteDatabaseDockRows> &p_rows) {
	// A value that does not fit the column is refused with the reason; the cell keeps its old value (#877).
	if (p_rows.is_valid() && !p_rows->get_refused_message().is_empty()) {
		EditorToaster::get_singleton()->popup_str(p_rows->get_refused_message(), EditorToaster::SEVERITY_WARNING);
		rows_grid->queue_redraw();
	}
}

void SQLiteDatabaseDock::_add_row() {
	const Ref<SQLiteDatabaseDockRows> rows = _get_rows(_get_table());
	const PackedInt32Array selected = rows_grid->get_selected_rows();
	const int at = selected.is_empty() ? rows->get_table()->get_row_count() : selected[selected.size() - 1] + 1;
	const int row = rows->add_row(at);
	rows_grid->select_row(rows_grid->get_view_row(row) >= 0 ? row : 0);
	rows_grid->ensure_cell_visible(row, 0);
}

void SQLiteDatabaseDock::_row_add_requested(int p_row) {
	if (!add_row_button->is_disabled()) {
		const int row = _get_rows(_get_table())->add_row(p_row);
		rows_grid->select_row(row);
		rows_grid->ensure_cell_visible(row, 0);
	}
}

void SQLiteDatabaseDock::_duplicate_rows() {
	_get_rows(_get_table())->duplicate_rows(rows_grid->get_selected_rows());
}

void SQLiteDatabaseDock::_delete_rows() {
	_get_rows(_get_table())->remove_rows(rows_grid->get_selected_rows());
}

void SQLiteDatabaseDock::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (!delete_row_button->is_disabled()) {
		_get_rows(_get_table())->remove_rows(p_rows);
	}
}

void SQLiteDatabaseDock::_set_null() {
	_get_rows(_get_table())->set_null(rows_grid->get_selected_rows(), rows_grid->get_selected_cell().x);
}

void SQLiteDatabaseDock::_undo() {
	_get_rows(_get_table())->undo();
}

void SQLiteDatabaseDock::_redo() {
	_get_rows(_get_table())->redo();
}

void SQLiteDatabaseDock::_row_filter_changed(const String &p_text) {
	rows_grid->set_filter(p_text);
}

// Columns

int SQLiteDatabaseDock::_get_selected_column() const {
	const PackedInt32Array selected = columns_grid->get_selected_rows();
	return selected.is_empty() ? -1 : selected[0];
}

void SQLiteDatabaseDock::_column_cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_button) {
	_update_buttons();
	if (p_button != int(MouseButton::LEFT) || p_row < 0 || p_row >= column_specs.size() || _is_read_only() || _is_view(_get_table())) {
		return;
	}
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> specs = column_specs;
	PackedStringArray old_names;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : specs) {
		old_names.push_back(spec.name);
	}
	String reason;
	String blocked_reason;
	if (p_column == 2) {
		blocked_reason = vformat(TTR("The key of %s cannot change."), _get_table());
		SQLiteDatabaseDockSchema::set_key(specs, p_row, specs[p_row].is_primary() ? SQLiteDatabaseDockSchema::Key::NONE : SQLiteDatabaseDockSchema::Key::PRIMARY);
		reason = specs[p_row].is_primary() ? vformat(TTR("%s becomes part of the key."), specs[p_row].name) : vformat(TTR("%s leaves the key."), specs[p_row].name);
	} else if (p_column == 3) {
		specs.write[p_row].not_null = !specs[p_row].not_null;
		reason = specs[p_row].not_null ? vformat(TTR("%s must not be empty."), specs[p_row].name) : vformat(TTR("%s may be empty."), specs[p_row].name);
	} else {
		return;
	}
	_prepare_rebuild(specs, old_names, reason, blocked_reason);
}

void SQLiteDatabaseDock::_column_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (p_row < 0 || p_row >= column_specs.size()) {
		return;
	}
	const String text = String(p_value).strip_edges();
	if (p_column == 0) {
		if (text.is_empty() || text == column_specs[p_row].name) {
			return;
		}
		_ensure_saved(_get_table(), callable_mp(this, &SQLiteDatabaseDock::_apply_rename_column).bind(column_specs[p_row].name, text));
	} else if (p_column == 4) {
		Vector<SQLiteDatabaseDockSchema::ColumnSpec> specs = column_specs;
		PackedStringArray old_names;
		for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : specs) {
			old_names.push_back(spec.name);
		}
		specs.write[p_row].default_sql = (text == "none" || text == "NULL") ? String() : SQLiteDatabaseDockSchema::default_text_to_sql(text);
		_prepare_rebuild(specs, old_names, vformat(TTR("The default of %s changes."), specs[p_row].name));
	}
}

void SQLiteDatabaseDock::_apply_rename_column(const String &p_column, const String &p_new_name) {
	Database *database = _get_database();
	if (!database) {
		return;
	}
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	String message = TTR("The database can't be opened for writing.");
	Error err = ERR_CANT_OPEN;
	if (connection.is_valid()) {
		err = SQLiteDatabaseDockSchema::rename_column(connection, database->table, p_column, p_new_name, message);
		connection->close();
	}
	if (err != OK) {
		_show_error(message);
		_refresh_columns();
		return;
	}
	_after_structure_change(database->table);
}

void SQLiteDatabaseDock::_add_column() {
	const String table = _get_table();
	String name = "column";
	int number = 1;
	bool taken = true;
	while (taken) {
		name = number == 1 ? String("column") : vformat("column_%d", number);
		taken = false;
		for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : column_specs) {
			taken = taken || spec.name == name;
		}
		number++;
	}
	_ensure_saved(table, callable_mp(this, &SQLiteDatabaseDock::_open_name_dialog).bind(int(NAME_ADD_COLUMN), TTR("Add Column"), name, String()));
}

void SQLiteDatabaseDock::_rename_column_requested() {
	const int selected = _get_selected_column();
	if (selected < 0 || selected >= column_specs.size()) {
		return;
	}
	const String name = column_specs[selected].name;
	_ensure_saved(_get_table(), callable_mp(this, &SQLiteDatabaseDock::_open_name_dialog).bind(int(NAME_RENAME_COLUMN), TTR("Rename Column"), name, name));
}

void SQLiteDatabaseDock::_change_type_requested() {
	const int selected = _get_selected_column();
	if (selected < 0 || selected >= column_specs.size()) {
		return;
	}
	_ensure_saved(_get_table(), callable_mp(this, &SQLiteDatabaseDock::_show_change_type).bind(column_specs[selected].name));
}

void SQLiteDatabaseDock::_show_change_type(const String &p_column) {
	const Ref<SQLiteDatabase> connection = _open_unchanged();
	if (connection.is_valid()) {
		connection->close();
		pending_select_column = -1;
		change_type_dialog->popup_for(_get_database()->path, _get_table(), column_specs, p_column);
	}
}

void SQLiteDatabaseDock::_type_confirmed() {
	_run_plan(change_type_dialog->get_plan());
}

void SQLiteDatabaseDock::_delete_column_requested() {
	const int selected = _get_selected_column();
	if (selected < 0 || selected >= column_specs.size()) {
		return;
	}
	_ensure_saved(_get_table(), callable_mp(this, &SQLiteDatabaseDock::_show_delete_column).bind(column_specs[selected].name));
}

void SQLiteDatabaseDock::_show_delete_column(const String &p_column) {
	const Ref<SQLiteDatabase> connection = _open_unchanged();
	if (connection.is_null()) {
		return;
	}
	pending_select_column = -1;
	pending_plan = SQLiteDatabaseDockSchema::plan_delete_column(connection, _get_table(), p_column);
	connection->close();
	const String reason = pending_plan.is_possible() ? vformat(TTR("Delete the column %s of the table %s with its values?"), p_column, _get_table()) : vformat(TTR("The column %s cannot be deleted."), p_column);
	rebuild_dialog->popup_for(vformat(TTR(U"Delete Column · %s"), p_column), reason, TTR("Delete Column"), pending_plan);
}

void SQLiteDatabaseDock::_move_column(int p_direction) {
	const int selected = _get_selected_column();
	const int target = selected + p_direction;
	if (selected < 0 || target < 0 || target >= column_specs.size()) {
		return;
	}
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> specs = column_specs;
	PackedStringArray old_names;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : specs) {
		old_names.push_back(spec.name);
	}
	SWAP(specs.write[selected], specs.write[target]);
	const String old_name = old_names[selected];
	old_names.set(selected, old_names[target]);
	old_names.set(target, old_name);
	_prepare_rebuild(specs, old_names, vformat(TTR("The column %s moves."), column_specs[selected].name));
	pending_select_column = target;
}

void SQLiteDatabaseDock::_prepare_rebuild(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns, const PackedStringArray &p_old_names, const String &p_reason, const String &p_blocked_reason) {
	// The columns wait in members: a Callable cannot carry them.
	pending_columns = p_columns;
	pending_old_names = p_old_names;
	pending_select_column = -1;
	_ensure_saved(_get_table(), callable_mp(this, &SQLiteDatabaseDock::_request_rebuild).bind(p_reason, p_blocked_reason));
}

void SQLiteDatabaseDock::_request_rebuild(const String &p_reason, const String &p_blocked_reason) {
	const Ref<SQLiteDatabase> connection = _open_unchanged();
	if (connection.is_null()) {
		return;
	}
	pending_plan = SQLiteDatabaseDockSchema::plan_rebuild(connection, _get_table(), pending_columns, pending_old_names);
	connection->close();
	const String reason = pending_plan.is_possible() || p_blocked_reason.is_empty() ? p_reason : p_blocked_reason;
	rebuild_dialog->popup_for(vformat(TTR(U"Rebuild Table · %s"), _get_table()), reason, TTR("Rebuild Table"), pending_plan);
}

// A connection to plan a change of the shown columns, or null after a message. When another program changed the columns they are
// read again and nothing is planned: a column the dock does not know yet would count as deleted.
Ref<SQLiteDatabase> SQLiteDatabaseDock::_open_unchanged() {
	const Database *database = _get_database();
	if (!database) {
		return Ref<SQLiteDatabase>();
	}
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_null()) {
		_show_error(TTR("The database can't be read."));
		return connection;
	}
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> now = SQLiteDatabaseDockSchema::get_columns(connection, database->table);
	bool same = now.size() == column_specs.size();
	for (int i = 0; same && i < now.size(); i++) {
		const SQLiteDatabaseDockSchema::ColumnSpec &shown = column_specs[i];
		same = now[i].name == shown.name && now[i].type == shown.type && now[i].key_order == shown.key_order && now[i].not_null == shown.not_null && now[i].default_sql == shown.default_sql;
	}
	if (!same) {
		connection->close();
		_after_structure_change(database->table);
		_show_error(TTR("The database changed in the meantime. Nothing was changed here. Try again."));
		return Ref<SQLiteDatabase>();
	}
	return connection;
}

void SQLiteDatabaseDock::_run_plan(const SQLiteDatabaseDockSchema::TableChangePlan &p_plan) {
	const Database *database = _get_database();
	if (!database || !p_plan.is_possible()) {
		return; // The dialog had only Close.
	}
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	String message = TTR("The database can't be opened for writing.");
	Error err = ERR_CANT_OPEN;
	if (connection.is_valid()) {
		err = SQLiteDatabaseDockSchema::rebuild_table(connection, p_plan, message);
		connection->close();
	}
	if (err != OK) {
		if (err == ERR_BUSY) {
			_after_structure_change(database->table); // Show what is there now.
		}
		_show_error(message);
		return;
	}
	_after_structure_change(database->table);
	if (pending_select_column >= 0) {
		columns_grid->select_row(pending_select_column);
		pending_select_column = -1;
	}
}

void SQLiteDatabaseDock::_rebuild_confirmed() {
	_run_plan(pending_plan);
}

// Query

void SQLiteDatabaseDock::_update_history_menu() {
	PopupMenu *menu = history_button->get_popup();
	menu->clear();
	for (int i = 0; i < history.size(); i++) {
		String line = history[i].strip_edges().replace("\n", " ");
		if (line.length() > 80) {
			line = line.left(80) + U"…";
		}
		menu->add_item(line, i);
	}
	history_button->set_disabled(history.is_empty());
}

void SQLiteDatabaseDock::_history_id_pressed(int p_id) {
	if (p_id >= 0 && p_id < history.size()) {
		query_edit->set_text(history[p_id]);
	}
}

void SQLiteDatabaseDock::_query_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && (key->get_keycode() == Key::ENTER || key->get_keycode() == Key::KP_ENTER) && key->is_command_or_control_pressed()) {
		_run_requested();
		query_edit->accept_event();
	}
}

void SQLiteDatabaseDock::_run_requested() {
	if (!_get_database()) {
		return;
	}
	pending_script = query_edit->get_text();
	const Vector<SQLiteDatabaseDockSchema::Statement> statements = SQLiteDatabaseDockSchema::split_statements(pending_script);
	if (statements.is_empty()) {
		return;
	}
	if (!SQLiteDatabaseDockSchema::script_changes_data(statements)) {
		_run_script();
		return;
	}
	if (_is_read_only()) {
		const Database *database = _get_database();
		query_status_label->set_text(database ? vformat(TTR("Not run: the database is read only while it lasts: %s"), database->write_error) : String());
		return;
	}
	// Pending rows are settled first, then the question.
	_ensure_saved(String(), callable_mp(this, &SQLiteDatabaseDock::_ask_run));
}

void SQLiteDatabaseDock::_ask_run() {
	DataTransferStyle::popup_in_editor(run_dialog, Size2());
}

void SQLiteDatabaseDock::_run_confirmed() {
	_run_script();
}

void SQLiteDatabaseDock::_run_script() {
	Database *database = _get_database();
	if (!database) {
		return;
	}
	const Vector<SQLiteDatabaseDockSchema::Statement> statements = SQLiteDatabaseDockSchema::split_statements(pending_script);
	const bool changes = SQLiteDatabaseDockSchema::script_changes_data(statements);
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, changes ? SQLiteDatabase::OPEN_MODE_READ_WRITE : SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_null()) {
		query_status_label->set_text(TTR("The database can't be opened. It may be busy or locked."));
		return;
	}

	// The script is one transaction; the last statement that returns rows is the result, one page of it (#877).
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	const SQLiteDatabaseDockSchema::ScriptResult script_result = SQLiteDatabaseDockSchema::run_script(connection, statements);
	connection->close();
	const double msec = (OS::get_singleton()->get_ticks_usec() - start) / 1000.0;

	// Remember the statement; the last HISTORY_SIZE are kept.
	const int existing = history.find(pending_script);
	if (existing >= 0) {
		history.remove_at(existing);
	}
	history.insert(0, pending_script);
	while (history.size() > HISTORY_SIZE) {
		history.remove_at(history.size() - 1);
	}
	EditorSettings::get_singleton()->set_project_metadata("sqlite_database_dock", "history", history);
	_update_history_menu();

	_show_result(script_result, 0, msec);
	if (script_result.error.is_empty() && !script_result.has_rows) {
		query_status_label->set_text(TTR("Done") + (changes ? String(U" · ") + vformat(TTRN("%d row changed", "%d rows changed", (int)script_result.changed_rows), (int)script_result.changed_rows) : String()) + vformat(U" · %s ms", String::num(msec, 1)));
	}
	if (changes) {
		// The statement may have changed any table: the rows are read again.
		database->rows.clear();
		_refresh_tables(database->table);
	}
}

void SQLiteDatabaseDock::_show_result(const SQLiteDatabaseDockSchema::ScriptResult &p_result, int64_t p_offset, double p_msec) {
	result_sql = p_result.has_rows ? p_result.result_sql : String();
	result_offset = p_offset;
	result_total = p_result.has_rows ? p_result.total_rows : 0;
	result_previous_button->set_visible(result_total > SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE);
	result_next_button->set_visible(result_total > SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE);
	result_previous_button->set_disabled(result_offset <= 0);
	result_next_button->set_disabled(result_offset + SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE >= result_total);
	if (!p_result.error.is_empty()) {
		result_grid->set_table(Ref<DataTable>());
		query_status_label->set_text(p_result.error);
		return;
	}
	if (!p_result.has_rows) {
		result_grid->set_table(Ref<DataTable>());
		return;
	}
	Ref<DataTable> table;
	table.instantiate();
	for (const String &name : p_result.columns) {
		table->add_column(name, Variant::NIL);
	}
	table->set_rows(p_result.rows);
	result_grid->set_table(table);
	for (int i = 0; i < table->get_column_count(); i++) {
		result_grid->set_column_width(i, 0);
		result_grid->set_column_expand(i, true); // Full width, as drawn.
	}
	String text = vformat(TTRN("%d row", "%d rows", (int)result_total), (int)result_total);
	if (result_total > SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE) {
		const int64_t last = MIN(result_offset + SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE, result_total);
		text += vformat(TTR(" · rows %d to %d"), (int)result_offset + 1, (int)last);
	}
	query_status_label->set_text(text + vformat(U" · %s ms · ", String::num(p_msec, 1)) + TTR("read-only result"));
}

void SQLiteDatabaseDock::_result_page(int p_direction) {
	Database *database = _get_database();
	if (!database || result_sql.is_empty()) {
		return;
	}
	const int64_t offset = CLAMP(result_offset + p_direction * SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE, int64_t(0), MAX(result_total - 1, int64_t(0)));
	const Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(database->path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_null()) {
		query_status_label->set_text(TTR("The database can't be opened. It may be busy or locked."));
		return;
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	const SQLiteDatabaseDockSchema::ScriptResult page_result = SQLiteDatabaseDockSchema::read_page(connection, result_sql, offset);
	connection->close();
	_show_result(page_result, offset, (OS::get_singleton()->get_ticks_usec() - start) / 1000.0);
}

// Style, notifications and the tree

void SQLiteDatabaseDock::_apply_style() {
	// The controls get their look from the editor theme (type variations); this reads the palette for single items.
	style = SQLiteDatabaseDockStyle::make(this);
	for (SQLiteDatabaseDockGrid *grid : { rows_grid, columns_grid, result_grid }) {
		grid->set_style(style);
		SQLiteDatabaseDockStyle::style_grid(grid);
	}
	SQLiteDatabaseDockStyle::style_line_edit(database_filter_edit);
	SQLiteDatabaseDockStyle::style_line_edit(table_filter_edit);
	SQLiteDatabaseDockStyle::style_line_edit(row_filter_edit);
	SQLiteDatabaseDockStyle::style_tree(database_tree, true);
	SQLiteDatabaseDockStyle::style_tree(table_tree, true);
	for (Button *button : { database_add_button, database_open_button, table_add_button, table_rename_button, table_duplicate_button, table_delete_button, add_row_button, duplicate_row_button, delete_row_button, set_null_button, undo_button, redo_button, add_column_button, rename_column_button, change_type_button, delete_column_button, move_up_button, move_down_button }) {
		SQLiteDatabaseDockStyle::style_button(button);
	}
	SQLiteDatabaseDockStyle::style_button(create_table_button, true);
	SQLiteDatabaseDockStyle::style_button(run_button, true);
	SQLiteDatabaseDockStyle::style_button(history_button, false);
	for (int i = 0; i < PAGE_MAX; i++) {
		SQLiteDatabaseDockStyle::style_button(tab_buttons[i], false, true);
	}
	for (PanelContainer *bar : { database_head, table_head, rows_toolbar, columns_toolbar, query_toolbar }) {
		SQLiteDatabaseDockStyle::style_bar(bar, SNAME("FileDataHeadBar"));
	}
	SQLiteDatabaseDockStyle::style_bar(tab_bar, SNAME("FileDataTabBar"));
	for (PanelContainer *bar : { rows_status_bar, columns_note_bar, query_status_bar }) {
		SQLiteDatabaseDockStyle::style_bar(bar, SNAME("FileDataTitleBar"));
	}
	SQLiteDatabaseDockStyle::style_bar(left_panel, SNAME("FileDataPanel"));
	SQLiteDatabaseDockStyle::style_bar(right_panel, SNAME("FileDataPanel"));
	for (Label *label : { database_head_label, table_head_label }) {
		SQLiteDatabaseDockStyle::style_label(label, SNAME("FileDataSmallHeadLabel"));
	}
	for (Label *label : { rows_status_label, rows_pending_label, columns_note_label, query_status_label, query_hint_label, empty_hint_label }) {
		SQLiteDatabaseDockStyle::style_label(label, SNAME("FileDataSmallDimLabel"));
	}
	SQLiteDatabaseDockStyle::style_label(no_tables_label, SNAME("FileDataDimLabel"));
	SQLiteDatabaseDockStyle::style_label(empty_label, SNAME("FileDataLabel"));
	query_edit->set_theme_type_variation(SNAME("FileDataQueryEdit"));
	// Three lines of SQL and their padding without a scroll bar (`sqlite-dock-query.png`); the result starts below.
	query_edit->set_custom_minimum_size(Size2(0, query_edit->get_line_height() * 3 + 24 * EDSCALE));
	query_edit->set_syntax_highlighter(style.make_sql_highlighter());

	database_add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	table_add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	move_up_button->set_button_icon(get_editor_theme_icon(SNAME("MoveUp")));
	move_down_button->set_button_icon(get_editor_theme_icon(SNAME("MoveDown")));
	run_button->set_button_icon(get_editor_theme_icon(SNAME("Play")));
	history_button->set_button_icon(get_editor_theme_icon(SNAME("GuiDropdown")));
	history_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	history_button->set_expand_icon(false);
	_refresh_databases();
	_refresh_tables(_get_table());
}

void SQLiteDatabaseDock::_check_disk_changes() {
	for (int i = 0; i < databases.size(); i++) {
		const Database &database = databases[i];
		if (database.change_mark == 0 || SQLiteDatabaseDockRows::get_change_mark(database.path) == database.change_mark) {
			continue;
		}
		bool pending = false;
		for (const KeyValue<String, Ref<SQLiteDatabaseDockRows>> &entry : database.rows) {
			pending = pending || entry.value->has_pending();
		}
		if (!pending) {
			_reload_database(i);
		} else if (i == current) {
			databases.write[i].change_mark = 0; // Asked once; the answer reloads.
			_ensure_saved(String(), callable_mp(this, &SQLiteDatabaseDock::_reload_database).bind(i));
		}
	}
}

void SQLiteDatabaseDock::_reload_database(int p_index) {
	ERR_FAIL_INDEX(p_index, databases.size());
	Database &database = databases.write[p_index];
	database.rows.clear();
	database.change_mark = SQLiteDatabaseDockRows::get_change_mark(database.path);
	if (p_index == current) {
		_refresh_tables(database.table);
	}
}

void SQLiteDatabaseDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_APPLICATION_FOCUS_OUT: {
			for (Database &database : databases) {
				database.change_mark = SQLiteDatabaseDockRows::get_change_mark(database.path);
			}
		} break;
		case NOTIFICATION_APPLICATION_FOCUS_IN: {
			_check_disk_changes();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (database_tree) {
				updating = true;
				_apply_style();
				updating = false;
			}
		} break;
	}
}

void SQLiteDatabaseDock::shortcut_input(const Ref<InputEvent> &p_event) {
	if (!is_visible_in_tree() || !p_event->is_pressed()) {
		return;
	}
	Control *focus = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
	if (!focus || !is_ancestor_of(focus) || Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus)) {
		return;
	}
	if (ED_IS_SHORTCUT("ui_undo", p_event)) {
		_undo();
		accept_event();
	} else if (ED_IS_SHORTCUT("ui_redo", p_event)) {
		_redo();
		accept_event();
	}
}

SQLiteDatabaseDock::SQLiteDatabaseDock() {
	singleton = this;
	set_name(TTRC("SQLite Database"));
	set_icon_name("SQLiteDatabase");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_sqlite_database_bottom_panel", TTRC("Toggle SQLite Database Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 320) * EDSCALE);
	set_process_shortcut_input(true);

	history = EditorSettings::get_singleton()->get_project_metadata("sqlite_database_dock", "history", PackedStringArray());

	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	// Left: Databases above Tables.
	left_panel = memnew(PanelContainer);
	left_panel->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	split->add_child(left_panel);
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_theme_type_variation(SNAME("FileDataStack"));
	left_panel->add_child(left);
	_build_left(left);

	// Right: tabs and pages, or the empty state.
	right_panel = memnew(PanelContainer);
	right_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(right_panel);
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_theme_type_variation(SNAME("FileDataStack"));
	right_panel->add_child(right);

	content_box = memnew(VBoxContainer);
	content_box->set_theme_type_variation(SNAME("FileDataStack"));
	content_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	right->add_child(content_box);

	tab_bar = memnew(PanelContainer);
	content_box->add_child(tab_bar);
	HBoxContainer *tabs = memnew(HBoxContainer);
	tabs->set_theme_type_variation(SNAME("FileDataTightRow"));
	tab_bar->add_child(tabs);
	tab_group.instantiate();
	const String tab_names[PAGE_MAX] = { TTR("Rows"), TTR("Columns"), TTR("Query") };
	for (int i = 0; i < PAGE_MAX; i++) {
		tab_buttons[i] = _sqlite_dock_button(tab_names[i]);
		tab_buttons[i]->set_toggle_mode(true);
		tab_buttons[i]->set_button_group(tab_group);
		tab_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_set_page).bind(i));
		tabs->add_child(tab_buttons[i]);
		pages[i] = memnew(VBoxContainer);
		pages[i]->set_theme_type_variation(SNAME("FileDataStack"));
		pages[i]->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		content_box->add_child(pages[i]);
	}
	_build_rows_page(pages[PAGE_ROWS]);
	_build_columns_page(pages[PAGE_COLUMNS]);
	_build_query_page(pages[PAGE_QUERY]);

	empty_box = memnew(VBoxContainer);
	empty_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	empty_box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	empty_box->set_theme_type_variation(SNAME("FileDataEmptyBox"));
	right->add_child(empty_box);
	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_box->add_child(empty_label);
	create_table_button = _sqlite_dock_button(String(U"+ ") + TTR("Create Table"));
	create_table_button->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
	create_table_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_new_table_requested));
	empty_box->add_child(create_table_button);
	empty_hint_label = memnew(Label);
	empty_hint_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_box->add_child(empty_hint_label);

	// Dialogs.
	new_table_dialog = memnew(SQLiteNewTableDialog);
	new_table_dialog->connect("table_created", callable_mp(this, &SQLiteDatabaseDock::_table_created));
	add_child(new_table_dialog);
	change_type_dialog = memnew(SQLiteDatabaseDockChangeTypeDialog);
	change_type_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDock::_type_confirmed));
	add_child(change_type_dialog);
	unsaved_dialog = memnew(SQLiteDatabaseDockUnsavedDialog);
	unsaved_dialog->connect("save_requested", callable_mp(this, &SQLiteDatabaseDock::_unsaved_save));
	unsaved_dialog->connect("discard_requested", callable_mp(this, &SQLiteDatabaseDock::_unsaved_discard));
	add_child(unsaved_dialog);

	name_dialog = memnew(ConfirmationDialog);
	name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDock::_name_confirmed));
	add_child(name_dialog);
	VBoxContainer *name_box = memnew(VBoxContainer);
	name_dialog->add_child(name_box);
	name_edit = memnew(LineEdit);
	name_edit->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteDatabaseDock::_name_text_changed));
	name_box->add_child(name_edit);
	name_message = memnew(Label);
	name_box->add_child(name_message);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_ok_button_text(TTR("Delete"));
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDock::_delete_table_confirmed));
	add_child(delete_dialog);
	rebuild_dialog = memnew(SQLiteDatabaseDockRebuildDialog);
	rebuild_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDock::_rebuild_confirmed));
	add_child(rebuild_dialog);
	run_dialog = memnew(ConfirmationDialog);
	run_dialog->set_text(TTR("This changes data or tables of the database. Run it?"));
	run_dialog->set_ok_button_text(TTR("Run"));
	run_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDock::_run_confirmed));
	add_child(run_dialog);
	error_dialog = memnew(AcceptDialog);
	error_dialog->set_title(TTR("SQLite Database"));
	add_child(error_dialog);
	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	file_dialog->connect("file_selected", callable_mp(this, &SQLiteDatabaseDock::_database_file_selected));
	add_child(file_dialog);

	tab_buttons[PAGE_ROWS]->set_pressed_no_signal(true);
	_set_page(PAGE_ROWS);
	_update_history_menu();
	_refresh_content();
}

SQLiteDatabaseDock::~SQLiteDatabaseDock() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

// Building the dock

PanelContainer *SQLiteDatabaseDock::_make_bar(VBoxContainer *p_parent) {
	PanelContainer *bar = memnew(PanelContainer);
	p_parent->add_child(bar);
	return bar;
}

void SQLiteDatabaseDock::_build_left(VBoxContainer *p_left) {
	// Databases.
	VBoxContainer *database_pane = memnew(VBoxContainer);
	database_pane->set_theme_type_variation(SNAME("FileDataStack"));
	database_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_left->add_child(database_pane);
	database_head = _make_bar(database_pane);
	HBoxContainer *database_row = memnew(HBoxContainer);
	database_row->set_theme_type_variation(SNAME("FileDataToolRow"));
	database_head->add_child(database_row);
	database_head_label = memnew(Label(TTR("Databases").to_upper()));
	database_head_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	database_row->add_child(database_head_label);
	database_add_button = _sqlite_dock_button(String(), TTR("Create a database."));
	database_add_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_database_file_requested).bind(int(FILE_ACTION_NEW)));
	database_row->add_child(database_add_button);
	database_open_button = _sqlite_dock_button(TTR("Open..."), TTR("Open a database file."));
	database_open_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_database_file_requested).bind(int(FILE_ACTION_OPEN)));
	database_row->add_child(database_open_button);

	MarginContainer *database_filter_margin = memnew(MarginContainer);
	database_filter_margin->set_theme_type_variation(SNAME("FileDataFilterMargin"));
	database_pane->add_child(database_filter_margin);
	database_filter_edit = memnew(LineEdit);
	database_filter_edit->set_placeholder(TTR("Filter"));
	database_filter_edit->set_clear_button_enabled(false);
	database_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteDatabaseDock::_database_filter_changed));
	database_filter_margin->add_child(database_filter_edit);

	database_tree = memnew(Tree);
	database_tree->set_columns(2);
	database_tree->set_hide_root(true);
	database_tree->set_column_expand(0, true);
	database_tree->set_column_expand(1, false);
	database_tree->set_column_custom_minimum_width(1, 90 * EDSCALE);
	database_tree->set_select_mode(Tree::SELECT_ROW); // The selection covers the name and the path or row count.
	database_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	database_tree->connect("item_selected", callable_mp(this, &SQLiteDatabaseDock::_database_selected));
	database_pane->add_child(database_tree);

	// Tables.
	VBoxContainer *table_pane = memnew(VBoxContainer);
	table_pane->set_theme_type_variation(SNAME("FileDataStack"));
	table_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_left->add_child(table_pane);
	table_head = _make_bar(table_pane);
	HBoxContainer *table_row = memnew(HBoxContainer);
	table_row->set_theme_type_variation(SNAME("FileDataToolRow"));
	table_head->add_child(table_row);
	table_head_label = memnew(Label(TTR("Tables").to_upper()));
	table_head_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	table_row->add_child(table_head_label);
	table_add_button = _sqlite_dock_button(String(), TTR("Add a table."));
	table_add_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_new_table_requested));
	table_row->add_child(table_add_button);
	table_rename_button = _sqlite_dock_button(TTR("Rename"), TTR("Rename the selected table."));
	table_rename_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_rename_table_requested));
	table_row->add_child(table_rename_button);
	table_duplicate_button = _sqlite_dock_button(TTR("Duplicate"), TTR("Copy the selected table with its rows."));
	table_duplicate_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_duplicate_table_requested));
	table_row->add_child(table_duplicate_button);
	table_delete_button = _sqlite_dock_button(TTR("Delete"), TTR("Delete the selected table."));
	table_delete_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_delete_table_requested));
	table_row->add_child(table_delete_button);

	MarginContainer *table_filter_margin = memnew(MarginContainer);
	table_filter_margin->set_theme_type_variation(SNAME("FileDataFilterMargin"));
	table_pane->add_child(table_filter_margin);
	table_filter_edit = memnew(LineEdit);
	table_filter_edit->set_placeholder(TTR("Filter"));
	table_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteDatabaseDock::_table_filter_changed));
	table_filter_margin->add_child(table_filter_edit);

	table_tree = memnew(Tree);
	table_tree->set_columns(2);
	table_tree->set_hide_root(true);
	table_tree->set_column_expand(0, true);
	table_tree->set_column_expand(1, false);
	table_tree->set_column_custom_minimum_width(1, 90 * EDSCALE);
	table_tree->set_select_mode(Tree::SELECT_ROW); // The selection covers the name and the path or row count.
	table_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	table_tree->connect("item_selected", callable_mp(this, &SQLiteDatabaseDock::_table_selected));
	table_tree->connect(SceneStringName(gui_input), callable_mp(this, &SQLiteDatabaseDock::_table_gui_input));
	table_pane->add_child(table_tree);
	no_tables_label = memnew(Label(TTR("No tables")));
	no_tables_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	no_tables_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	table_pane->add_child(no_tables_label);
	no_tables_label->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	no_tables_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);

	table_menu = memnew(PopupMenu);
	table_menu->add_item(TTR("Rename"), 0);
	table_menu->add_item(TTR("Duplicate"), 1);
	table_menu->add_item(TTR("Delete"), 2);
	table_menu->connect(SceneStringName(id_pressed), callable_mp(this, &SQLiteDatabaseDock::_table_menu_id_pressed));
	add_child(table_menu);
}

void SQLiteDatabaseDock::_build_rows_page(VBoxContainer *p_page) {
	rows_toolbar = _make_bar(p_page);
	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->set_theme_type_variation(SNAME("FileDataToolRow"));
	rows_toolbar->add_child(toolbar);
	add_row_button = _sqlite_dock_button(String(U"+ ") + TTR("Row"), TTR("Insert a row below the selected one."));
	add_row_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_add_row));
	toolbar->add_child(add_row_button);
	duplicate_row_button = _sqlite_dock_button(TTR("Duplicate"), TTR("Copy the selected rows. The key of a copy is typed in."));
	duplicate_row_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_duplicate_rows));
	toolbar->add_child(duplicate_row_button);
	delete_row_button = _sqlite_dock_button(TTR("Delete"), TTR("Delete the selected rows."));
	delete_row_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_delete_rows));
	toolbar->add_child(delete_row_button);
	set_null_button = _sqlite_dock_button(TTR("Set NULL"), TTR("Set the selected cells to NULL."));
	set_null_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_set_null));
	toolbar->add_child(set_null_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = _sqlite_dock_button(U"↶", TTR("Undo"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_undo));
	toolbar->add_child(undo_button);
	redo_button = _sqlite_dock_button(U"↷", TTR("Redo"));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_redo));
	toolbar->add_child(redo_button);
	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);
	row_filter_edit = memnew(LineEdit);
	row_filter_edit->set_placeholder(TTR("Filter rows"));
	row_filter_edit->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
	row_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteDatabaseDock::_row_filter_changed));
	toolbar->add_child(row_filter_edit);

	rows_grid = memnew(SQLiteDatabaseDockGrid);
	rows_grid->set_commit_edits(false);
	rows_grid->set_row_header(DataTableGrid::ROW_HEADER_NUMBERS);
	rows_grid->set_column_types_visible(false);
	rows_grid->set_absent_text("NULL");
	rows_grid->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	rows_grid->connect("cell_edited", callable_mp(this, &SQLiteDatabaseDock::_cell_edited));
	rows_grid->connect("cells_pasted", callable_mp(this, &SQLiteDatabaseDock::_cells_pasted));
	rows_grid->connect("cells_refused", callable_mp(this, &SQLiteDatabaseDock::_cells_refused));
	rows_grid->connect("selection_changed", callable_mp(this, &SQLiteDatabaseDock::_update_buttons));
	rows_grid->connect("rows_removal_requested", callable_mp(this, &SQLiteDatabaseDock::_rows_removal_requested));
	rows_grid->connect("row_add_requested", callable_mp(this, &SQLiteDatabaseDock::_row_add_requested));
	p_page->add_child(rows_grid);

	rows_status_bar = _make_bar(p_page);
	HBoxContainer *status = memnew(HBoxContainer);
	rows_status_bar->add_child(status);
	rows_status_label = memnew(Label);
	rows_status_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	rows_status_label->set_clip_text(true);
	status->add_child(rows_status_label);
	rows_pending_label = memnew(Label);
	status->add_child(rows_pending_label);
}

void SQLiteDatabaseDock::_build_columns_page(VBoxContainer *p_page) {
	columns_toolbar = _make_bar(p_page);
	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->set_theme_type_variation(SNAME("FileDataToolRow"));
	columns_toolbar->add_child(toolbar);
	add_column_button = _sqlite_dock_button(String(U"+ ") + TTR("Column"), TTR("Add a column at the end."));
	add_column_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_add_column));
	toolbar->add_child(add_column_button);
	rename_column_button = _sqlite_dock_button(TTR("Rename"), TTR("Rename the selected column."));
	rename_column_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_rename_column_requested));
	toolbar->add_child(rename_column_button);
	change_type_button = _sqlite_dock_button(TTR("Change Type..."), TTR("Change the type of the selected column. The dialog shows how many values cannot be converted."));
	change_type_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_change_type_requested));
	toolbar->add_child(change_type_button);
	delete_column_button = _sqlite_dock_button(TTR("Delete"), TTR("Delete the selected column."));
	delete_column_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_delete_column_requested));
	toolbar->add_child(delete_column_button);
	move_up_button = _sqlite_dock_button(String(), TTR("Move the column up. This rebuilds the table."));
	move_up_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_move_column).bind(-1));
	toolbar->add_child(move_up_button);
	move_down_button = _sqlite_dock_button(String(), TTR("Move the column down. This rebuilds the table."));
	move_down_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_move_column).bind(1));
	toolbar->add_child(move_down_button);

	columns_grid = memnew(SQLiteDatabaseDockGrid);
	columns_grid->set_commit_edits(false);
	columns_grid->set_sortable(false);
	columns_grid->set_row_header(DataTableGrid::ROW_HEADER_NUMBERS);
	columns_grid->set_column_types_visible(false);
	columns_grid->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	columns_grid->connect("cell_clicked", callable_mp(this, &SQLiteDatabaseDock::_column_cell_clicked));
	columns_grid->connect("cell_edited", callable_mp(this, &SQLiteDatabaseDock::_column_cell_edited));
	columns_grid->connect("selection_changed", callable_mp(this, &SQLiteDatabaseDock::_update_buttons));
	p_page->add_child(columns_grid);

	columns_note_bar = _make_bar(p_page);
	columns_note_label = memnew(Label(TTR("Changes to columns run at once and cannot be undone. A change that rebuilds the table asks first and names everything that cannot stay.")));
	columns_note_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	columns_note_label->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	columns_note_bar->add_child(columns_note_label);
}

void SQLiteDatabaseDock::_build_query_page(VBoxContainer *p_page) {
	query_toolbar = _make_bar(p_page);
	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->set_theme_type_variation(SNAME("FileDataToolRow"));
	query_toolbar->add_child(toolbar);
	run_button = _sqlite_dock_button(TTR("Run"), TTR("Run the statements (Ctrl+Enter)."));
	run_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_run_requested));
	toolbar->add_child(run_button);
	history_button = memnew(MenuButton);
	history_button->set_text(TTR("History"));
	history_button->set_tooltip_text(TTR("The last statements that ran."));
	history_button->set_flat(false);
	history_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &SQLiteDatabaseDock::_history_id_pressed));
	toolbar->add_child(history_button);
	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);
	query_hint_label = memnew(Label(TTR("Statements that change data ask first")));
	toolbar->add_child(query_hint_label);

	query_edit = memnew(CodeEdit);
	query_edit->set_custom_minimum_size(Size2(0, 80) * EDSCALE);
	query_edit->set_draw_line_numbers(false);
	query_edit->set_line_folding_enabled(false);
	query_edit->set_draw_breakpoints_gutter(false);
	query_edit->set_draw_bookmarks_gutter(false);
	query_edit->set_draw_executing_lines_gutter(false);
	query_edit->set_text("SELECT * FROM ");
	query_edit->connect(SceneStringName(gui_input), callable_mp(this, &SQLiteDatabaseDock::_query_gui_input));
	p_page->add_child(query_edit);

	result_grid = memnew(SQLiteDatabaseDockGrid);
	result_grid->set_commit_edits(false);
	result_grid->set_editable(false);
	result_grid->set_row_header(DataTableGrid::ROW_HEADER_NUMBERS);
	result_grid->set_column_types_visible(false);
	result_grid->set_absent_text("NULL");
	result_grid->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_page->add_child(result_grid);

	query_status_bar = _make_bar(p_page);
	query_status_label = memnew(Label);
	query_status_bar->add_child(query_status_label);
	// Results of more than RESULT_PAGE_SIZE rows come in pages (#877).
	result_previous_button = memnew(Button(TTR("Previous Page")));
	result_previous_button->set_visible(false);
	result_previous_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_result_page).bind(-1));
	query_status_bar->add_child(result_previous_button);
	result_next_button = memnew(Button(TTR("Next Page")));
	result_next_button->set_visible(false);
	result_next_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDock::_result_page).bind(1));
	query_status_bar->add_child(result_next_button);
}
