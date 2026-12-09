/**************************************************************************/
/*  sqlite_data_table_panel.cpp                                           */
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

#include "sqlite_data_table_panel.h"

#include "../sqlite_statement.h"
#include "database_table_dialog.h"
#include "sqlite_table_file.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/data/data_table_actions.h"
#include "editor/docks/inspector_dock.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/run/editor_run_bar.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

// Rows shown by Run Query: a SELECT without LIMIT can return a whole table.
static constexpr int SQLITE_PANEL_QUERY_ROW_LIMIT = 1000;

// Identifiers are quoted; values are always bound parameters.
static String _sqlite_panel_quote(const String &p_identifier) {
	return "\"" + p_identifier.replace("\"", "\"\"") + "\"";
}

static String _sqlite_panel_cell_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return "NULL";
		case Variant::PACKED_BYTE_ARRAY:
			return vformat("[BLOB: %d bytes]", PackedByteArray(p_value).size());
		default:
			return p_value;
	}
}

// The path of the database file as the module opens it: globalized, so it can be written (res:// is read-only).
static String _sqlite_panel_get_path(const Ref<Resource> &p_resource) {
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_resource.ptr());
	if (!database) {
		return String();
	}
	const String path = database->get_path().is_empty() ? database->get_database_path() : database->get_path();
	return ProjectSettings::get_singleton()->globalize_path(path);
}

// An own connection per action, closed right after: the file stays unlocked for the game and other tools.
static Ref<SQLiteDatabase> _sqlite_panel_open(const String &p_path, SQLiteDatabase::OpenMode p_mode, Label *p_status) {
	Ref<SQLiteDatabase> connection;
	connection.instantiate();
	if (connection->open(p_path, p_mode) != OK) {
		if (p_status) {
			p_status->set_text(connection->get_last_error_message());
		}
		return Ref<SQLiteDatabase>();
	}
	return connection;
}

bool SQLiteDataTablePanel::handles(const Ref<Resource> &p_resource) const {
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_resource.ptr());
	return database && !database->is_built_in() && ResourceFormatLoaderSQLite::is_database_path(database->get_path());
}

String SQLiteDataTablePanel::_get_path() const {
	return _sqlite_panel_get_path(resource);
}

Ref<SQLiteDatabase> SQLiteDataTablePanel::_open(SQLiteDatabase::OpenMode p_mode, Label *p_status) const {
	return _sqlite_panel_open(_get_path(), p_mode, p_status);
}

bool SQLiteDataTablePanel::_has_pending() const {
	for (const Ref<DataFileTable> &opened : dock->get_opened_tables()) {
		if (opened->has_pending_changes()) {
			return true;
		}
	}
	return false;
}

bool SQLiteDataTablePanel::_has_pending_table() const {
	return table.is_valid() && table->has_pending_changes();
}

void SQLiteDataTablePanel::file_changed(const Ref<Resource> &p_resource, const Ref<DataFileTable> &p_table) {
	resource = p_resource;
	table = p_table;
	const bool handled = resource.is_valid();
	TabContainer *tabs = dock->get_tab_container();
	tabs->set_tab_hidden(tabs->get_tab_idx_from_control(this), !handled);
	tabs->set_tab_hidden(tabs->get_tab_idx_from_control(keys_panel), !handled);
	database_menu->set_visible(handled);
	if (!handled) {
		view = false;
		return;
	}
	const String key = _get_path() + "\n" + (table.is_valid() ? table->get_location().name : String());
	if (info_dirty || key != info_key) {
		info_key = key;
		info_dirty = false;
		_update_info();
	}
	_update_menu();
}

// Whether the shown table is a view, and its keys; read when the table or the schema changes, not per edit.
void SQLiteDataTablePanel::_update_info() {
	keys_tree->clear();
	keys_label->set_text(String());
	view = false;
	if (table.is_null()) {
		keys_label->set_text(TTR("Select a table or view in the side bar."));
		return;
	}
	const Ref<SQLiteDatabase> connection = _open(SQLiteDatabase::OPEN_MODE_READ_ONLY, keys_label);
	if (connection.is_null()) {
		return;
	}
	const String name = table->get_location().name;
	view = SQLiteTableFile::get_view_names(connection).has(name);
	TreeItem *root = keys_tree->create_item();
	const TypedArray<Dictionary> primary = connection->query("SELECT name, pk FROM pragma_table_info(?) WHERE pk > 0 ORDER BY pk;", varray(name));
	for (int idx = 0; idx < primary.size(); idx++) {
		TreeItem *item = keys_tree->create_item(root);
		item->set_text(0, TTR("Primary key"));
		item->set_text(1, String(Dictionary(primary[idx])["name"]));
		item->set_text(2, primary.size() > 1 ? vformat(TTR("part %d"), idx + 1) : String());
	}
	const TypedArray<Dictionary> foreign = connection->query("SELECT \"from\", \"table\", \"to\" FROM pragma_foreign_key_list(?) ORDER BY id, seq;", varray(name));
	for (int idx = 0; idx < foreign.size(); idx++) {
		const Dictionary row = foreign[idx];
		TreeItem *item = keys_tree->create_item(root);
		item->set_text(0, TTR("Foreign key"));
		item->set_text(1, String(row["from"]));
		item->set_text(2, String(row["table"]) + "." + String(row["to"]));
	}
	if (primary.is_empty() && !view) {
		keys_label->set_text(TTR("No primary key: rows are found by their rowid."));
	} else if (view) {
		keys_label->set_text(TTR("A view: its rows are read-only."));
	}
	connection->close();
}

void SQLiteDataTablePanel::_update_menu() {
	PopupMenu *popup = database_menu->get_popup();
	const bool editable = table.is_valid() && !view;
	popup->set_item_disabled(popup->get_item_index(MENU_EDIT), !editable);
	popup->set_item_disabled(popup->get_item_index(MENU_ADD_COLUMN), !editable);
	popup->set_item_disabled(popup->get_item_index(MENU_RENAME), !editable);
	popup->set_item_disabled(popup->get_item_index(MENU_DELETE), table.is_null());
	popup->set_item_disabled(popup->get_item_index(MENU_SET_NULL), !editable);
	popup->set_item_disabled(popup->get_item_index(MENU_REVERT), !_has_pending());
}

// After a change of the schema: the dock reads the tables again and shows the table with this key.
void SQLiteDataTablePanel::_changed(const String &p_message, const Variant &p_key) {
	info_dirty = true;
	dock->reload_current_file(p_key);
	// The module uses no file locks: a running game reads res:// databases as unchanging files.
	dock->set_status_message(EditorRunBar::get_singleton()->is_playing() ? p_message + " " + TTR("Restart the running game: it may still read the old data.") : p_message);
	// The Inspector's table overview shows the tables and their row counts.
	EditorInspector *inspector = InspectorDock::get_inspector_singleton();
	const SQLiteDatabase *inspected = inspector ? Object::cast_to<SQLiteDatabase>(inspector->get_edited_object()) : nullptr;
	if (inspected && ProjectSettings::get_singleton()->globalize_path(inspected->get_path()) == _get_path()) {
		inspector->update_tree();
	}
}

Error SQLiteDataTablePanel::save(const Ref<Resource> &p_resource, const Vector<Ref<DataFileTable>> &p_tables, String &r_message) {
	bool changed_outside = false;
	for (const Ref<DataFileTable> &opened : p_tables) {
		changed_outside = changed_outside || opened->is_outdated();
	}
	String message;
	String failed_table;
	const Error err = SQLiteTableFile::save_tables(_sqlite_panel_get_path(p_resource), p_tables, message, failed_table);
	if (err != OK) {
		// Nothing was written; the edits stay pending so they can be fixed. The failed row shows as invalid.
		r_message = failed_table.is_empty() ? vformat(TTR("Not saved: %s"), message) : vformat(TTR("Not saved (table \"%s\"): %s"), failed_table, message);
		return err;
	}
	r_message = changed_outside ? TTR("Saved. The file was changed outside the editor since the dock read it: check the rows.") : TTR("Saved.");
	if (EditorRunBar::get_singleton()->is_playing()) {
		r_message += " " + TTR("Restart the running game: it may still read the old data.");
	}
	info_dirty = true;
	return OK;
}

void SQLiteDataTablePanel::_database_menu_pressed(int p_id) {
	if (resource.is_null()) {
		return;
	}
	const String name = table.is_valid() ? table->get_location().name : String();
	switch (p_id) {
		case MENU_RENAME: {
			if (_has_pending_table()) {
				dock->set_status_message(TTR("Save or revert the edits of this table first."));
				return;
			}
			rename_edit->set_text(name);
			rename_dialog->popup_centered(Size2(360, 0) * EDSCALE);
			rename_edit->select_all();
			rename_edit->grab_focus();
		} break;
		case MENU_DELETE: {
			if (_has_pending_table()) {
				dock->set_status_message(TTR("Save or revert the edits of this table first."));
				return;
			}
			delete_dialog->set_text(view ? vformat(TTR("Delete the view \"%s\"? Its tables stay."), name) : vformat(TTR("Delete the table \"%s\" with all its rows? This can't be undone."), name));
			delete_dialog->popup_centered();
		} break;
		case MENU_EDIT:
		case MENU_ADD_COLUMN: {
			// The change may rebuild the table: pending edits would point at rows that changed.
			if (_has_pending_table()) {
				dock->set_status_message(TTR("Save or revert the edits of this table first."));
				return;
			}
			table_dialog->edit_table(_get_path(), name, p_id == MENU_ADD_COLUMN, callable_mp(this, &SQLiteDataTablePanel::_table_dialog_applied));
		} break;
		case MENU_SET_NULL: {
			const Vector2i cell = dock->get_container()->get_grid()->get_selected_cell();
			if (table.is_valid() && cell.x >= 0 && cell.y >= 0 && cell.y < table->get_row_count() && !table->is_column_read_only(cell.x)) {
				if (!DataTableActions::set_cells(dock->get_current_history_id(), table, PackedInt32Array({ cell.y }), PackedInt32Array({ cell.x }), Array{ Variant() }, TTR("Set NULL"))) {
					dock->set_status_message(TTR("Nothing changed: the cell is NULL already."));
				}
			}
		} break;
		case MENU_REVERT: {
			// One action per table with edits; undo brings the edits back.
			for (const Ref<DataFileTable> &opened : dock->get_opened_tables()) {
				SQLiteTableFile *file = Object::cast_to<SQLiteTableFile>(opened.ptr());
				if (file && file->has_changes()) {
					DataTableActions::run(dock->get_current_history_id(), TTR("Revert Edits"), opened, callable_mp(file, &SQLiteTableFile::discard_changes), Callable());
				}
			}
		} break;
	}
}

void SQLiteDataTablePanel::_run_query() {
	query_tree->clear();
	sql_status->set_text(String());
	const String sql = sql_edit->get_text().strip_edges();
	if (sql.is_empty() && table.is_valid()) {
		sql_edit->set_text("SELECT * FROM " + _sqlite_panel_quote(table->get_location().name) + " LIMIT 100;");
		return;
	}
	if (sql.is_empty() || resource.is_null()) {
		return;
	}
	// A read-only connection: SQLite refuses every write, whatever the SQL is.
	Ref<SQLiteDatabase> connection = _open(SQLiteDatabase::OPEN_MODE_READ_ONLY, sql_status);
	if (connection.is_null()) {
		return;
	}
	Ref<SQLiteStatement> statement = connection->prepare(sql);
	if (statement.is_null()) {
		sql_status->set_text(connection->get_last_error_message());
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
		if (row_count == SQLITE_PANEL_QUERY_ROW_LIMIT) {
			truncated = true;
			break;
		}
		TreeItem *item = query_tree->create_item(root);
		for (int c = 0; c < column_count; c++) {
			item->set_text(c, _sqlite_panel_cell_text(statement->get_column_value(c)));
		}
		row_count++;
		result = statement->step();
	}
	if (result == SQLiteStatement::STEP_RESULT_ERROR) {
		sql_status->set_text(connection->get_last_error_message());
	} else {
		sql_status->set_text(truncated ? vformat(TTR("The first %d rows."), SQLITE_PANEL_QUERY_ROW_LIMIT) : vformat(TTR("%d rows."), row_count));
	}
	statement.unref();
	connection->close();
}

// Any SQL at once, in one transaction (CREATE TABLE, CREATE VIEW, CREATE INDEX, ALTER TABLE, DROP, INSERT ...).
void SQLiteDataTablePanel::_run_sql() {
	const String sql = sql_edit->get_text().strip_edges();
	if (sql.is_empty() || resource.is_null()) {
		return;
	}
	// The SQL may drop or change any table: pending edits would point at rows that are gone.
	if (_has_pending()) {
		sql_status->set_text(TTR("Save or revert the pending edits of this database first."));
		return;
	}
	Ref<SQLiteDatabase> connection = _open(SQLiteDatabase::OPEN_MODE_READ_WRITE, sql_status);
	if (connection.is_null()) {
		return;
	}
	PackedStringArray before = connection->get_table_names();
	before.append_array(SQLiteTableFile::get_view_names(connection));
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
		after.append_array(SQLiteTableFile::get_view_names(connection));
		for (const String &table_name : after) {
			if (!before.has(table_name)) {
				created = table_name;
				break;
			}
		}
	}
	connection->close();
	if (err != OK && !ended) {
		return; // Nothing changed; SQLite's message stays.
	}
	if (err != OK) {
		_changed(TTR("The SQL failed after it ended the transaction itself."), Variant());
		return;
	}
	sql_edit->set_text(String());
	sql_status->set_text(created.is_empty() ? TTR("SQL run.") : vformat(TTR("Created \"%s\"."), created));
	_changed(created.is_empty() ? TTR("SQL run.") : vformat(TTR("Created \"%s\"."), created), created.is_empty() ? Variant() : Variant(created));
}

void SQLiteDataTablePanel::_rename_confirmed() {
	const String old_name = table.is_valid() ? table->get_location().name : String();
	const String new_name = rename_edit->get_text().strip_edges();
	if (new_name.is_empty() || new_name == old_name) {
		return;
	}
	Ref<SQLiteDatabase> connection = _open(SQLiteDatabase::OPEN_MODE_READ_WRITE, nullptr);
	if (connection.is_null()) {
		dock->set_status_message(TTR("Not renamed: the database can't be opened for writing."));
		return;
	}
	const Error err = connection->execute("ALTER TABLE " + _sqlite_panel_quote(old_name) + " RENAME TO " + _sqlite_panel_quote(new_name) + ";");
	const String message = connection->get_last_error_message();
	connection->close();
	if (err != OK) {
		dock->set_status_message(vformat(TTR("Not renamed: %s"), message));
		return;
	}
	_changed(vformat(TTR("Renamed to \"%s\"."), new_name), new_name);
}

void SQLiteDataTablePanel::_delete_confirmed() {
	const String name = table.is_valid() ? table->get_location().name : String();
	Ref<SQLiteDatabase> connection = _open(SQLiteDatabase::OPEN_MODE_READ_WRITE, nullptr);
	if (connection.is_null()) {
		dock->set_status_message(TTR("Not deleted: the database can't be opened for writing."));
		return;
	}
	const Error err = connection->execute(String(view ? "DROP VIEW " : "DROP TABLE ") + _sqlite_panel_quote(name) + ";");
	const String message = connection->get_last_error_message();
	connection->close();
	if (err != OK) {
		dock->set_status_message(vformat(TTR("Not deleted: %s"), message));
		return;
	}
	// The table is gone: the dock shows none until another is picked.
	_changed(vformat(TTR("Deleted \"%s\"."), name), String("\n"));
}

void SQLiteDataTablePanel::_table_dialog_applied(const String &p_message) {
	_changed(p_message, table.is_valid() ? Variant(table->get_location().name) : Variant());
}

void SQLiteDataTablePanel::_sql_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key_event = p_event;
	if (key_event.is_valid() && key_event->is_pressed() && !key_event->is_echo() && key_event->is_command_or_control_pressed() && (key_event->get_keycode() == Key::ENTER || key_event->get_keycode() == Key::KP_ENTER)) {
		_run_query();
		sql_edit->accept_event();
	}
}

void SQLiteDataTablePanel::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		database_menu->set_button_icon(get_editor_theme_icon(SNAME("SQLiteDatabase")));
	}
}

DataTableEditorExtension *SQLiteDataTablePanel::create(DataTableEditor *p_dock) {
	return memnew(SQLiteDataTablePanel(p_dock));
}

SQLiteDataTablePanel::SQLiteDataTablePanel(DataTableEditor *p_dock) {
	dock = p_dock;
	set_name(TTRC("SQL"));

	// The SQL tab: the text, its buttons, the result of a query.
	HBoxContainer *buttons = memnew(HBoxContainer);
	add_child(buttons);
	Button *query_button = memnew(Button(TTR("Run Query")));
	query_button->set_tooltip_text(TTR("Run a read-only SELECT (Ctrl+Enter). SQLite refuses every write on this connection."));
	query_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDataTablePanel::_run_query));
	buttons->add_child(query_button);
	Button *sql_button = memnew(Button(TTR("Run SQL")));
	sql_button->set_tooltip_text(TTR("Runs any SQL at once, in one transaction, and can't be undone: CREATE TABLE, CREATE VIEW, CREATE INDEX, ALTER TABLE, DROP and more. Don't use BEGIN, COMMIT or ROLLBACK."));
	sql_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDataTablePanel::_run_sql));
	buttons->add_child(sql_button);
	sql_status = memnew(Label);
	sql_status->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	sql_status->set_h_size_flags(SIZE_EXPAND_FILL);
	buttons->add_child(sql_status);
	sql_edit = memnew(TextEdit);
	sql_edit->set_custom_minimum_size(Size2(0, 80) * EDSCALE);
	sql_edit->set_placeholder(TTR("SELECT * FROM table_name LIMIT 100;"));
	sql_edit->connect(SceneStringName(gui_input), callable_mp(this, &SQLiteDataTablePanel::_sql_gui_input));
	add_child(sql_edit);
	query_tree = memnew(Tree);
	query_tree->set_hide_root(true);
	query_tree->set_column_titles_visible(true);
	query_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(query_tree);

	// The Keys tab.
	keys_panel = memnew(VBoxContainer);
	keys_panel->set_name(TTRC("Keys"));
	keys_tree = memnew(Tree);
	keys_tree->set_columns(3);
	keys_tree->set_hide_root(true);
	keys_tree->set_column_titles_visible(true);
	keys_tree->set_column_title(0, TTR("Kind"));
	keys_tree->set_column_title(1, TTR("Column"));
	keys_tree->set_column_title(2, TTR("References"));
	keys_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	keys_panel->add_child(keys_tree);
	keys_label = memnew(Label);
	keys_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	keys_panel->add_child(keys_label);

	TabContainer *tabs = dock->get_tab_container();
	tabs->add_child(this);
	tabs->add_child(keys_panel);

	// The Database menu in the toolbar of the table.
	database_menu = memnew(MenuButton);
	database_menu->set_text(TTR("Database"));
	database_menu->set_flat(false);
	database_menu->set_theme_type_variation("FlatMenuButton");
	database_menu->set_visible(false);
	PopupMenu *popup = database_menu->get_popup();
	popup->add_item(TTR("Edit Table..."), MENU_EDIT);
	popup->add_item(TTR("Add Column..."), MENU_ADD_COLUMN);
	popup->add_item(TTR("Rename..."), MENU_RENAME);
	popup->add_item(TTR("Delete..."), MENU_DELETE);
	popup->add_separator();
	popup->add_item(TTR("Set Cell to NULL"), MENU_SET_NULL);
	popup->add_item(TTR("Revert Pending Edits"), MENU_REVERT);
	popup->connect(SceneStringName(id_pressed), callable_mp(this, &SQLiteDataTablePanel::_database_menu_pressed));
	HFlowContainer *toolbar = dock->get_toolbar();
	toolbar->add_child(database_menu);
	toolbar->move_child(database_menu, 2);

	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_title(TTR("Rename Table"));
	rename_edit = memnew(LineEdit);
	rename_dialog->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDataTablePanel::_rename_confirmed));
	add_child(rename_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTR("Delete"));
	delete_dialog->set_ok_button_text(TTR("Delete"));
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDataTablePanel::_delete_confirmed));
	add_child(delete_dialog);

	table_dialog = memnew(DatabaseTableDialog);
	add_child(table_dialog);
}
