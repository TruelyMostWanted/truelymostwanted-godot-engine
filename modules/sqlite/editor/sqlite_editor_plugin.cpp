/**************************************************************************/
/*  sqlite_editor_plugin.cpp                                              */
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

#include "sqlite_editor_plugin.h"

#include "../sqlite_database.h"
#include "sqlite_database_dock.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/data/editor_data_document.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

// Above this file size, rows are counted on demand: COUNT(*) reads the whole table.
static constexpr int64_t ROW_COUNT_SIZE_LIMIT = 16 * 1024 * 1024;

// SQLiteTableOverview

void SQLiteTableOverview::_update() {
	tree->clear();

	// An own read-only connection, closed right after reading: the file stays unchanged and unlocked.
	Ref<SQLiteDatabase> database;
	database.instantiate();
	if (database->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
		summary_label->set_text(database->get_last_error_message());
		return;
	}

	const int64_t file_size = FileAccess::get_size(path);
	const bool count_on_demand = file_size > ROW_COUNT_SIZE_LIMIT;
	const PackedStringArray tables = database->get_table_names();
	TreeItem *root = tree->create_item();
	for (const String &table : tables) {
		const TypedArray<SQLiteColumn> columns = database->get_columns(table);
		PackedStringArray lines;
		for (int i = 0; i < columns.size(); i++) {
			const Ref<SQLiteColumn> column = columns[i];
			String line = column->get_name();
			if (!column->get_declared_type().is_empty()) {
				line += " " + column->get_declared_type();
			}
			if (column->get_primary_key_index() > 0) {
				line += " PRIMARY KEY";
			}
			if (column->is_not_null()) {
				line += " NOT NULL";
			}
			if (!column->get_default_value().is_empty()) {
				line += " DEFAULT " + column->get_default_value();
			}
			lines.push_back(line);
		}

		TreeItem *item = tree->create_item(root);
		// "name (rows)", like the side bar of the SQLite Database dock; the columns are in the tooltip.
		item->set_text(0, vformat("%s (%s)", table, count_on_demand ? String("?") : itos(database->get_row_count(table))));
		item->set_metadata(0, table);
		String tooltip = String("\n").join(lines);
		if (count_on_demand) {
			tooltip += "\n\n" + TTR("Double-click to count the rows.");
		}
		item->set_tooltip_text(0, tooltip);
	}
	database->close();

	summary_label->set_text(vformat(TTRN("%d table, %s", "%d tables, %s", tables.size()), tables.size(), String::humanize_size(file_size)));
}

void SQLiteTableOverview::_count_rows() {
	TreeItem *item = tree->get_selected();
	if (item == nullptr) {
		return;
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	if (database->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK) {
		const String table = item->get_metadata(0);
		item->set_text(0, vformat("%s (%d)", table, database->get_row_count(table)));
	}
}

void SQLiteTableOverview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// The tables change in the SQLite Database dock or outside of the editor.
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->connect(SNAME("filesystem_changed"), callable_mp(this, &SQLiteTableOverview::_update));
			}
			_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->disconnect(SNAME("filesystem_changed"), callable_mp(this, &SQLiteTableOverview::_update));
			}
		} break;
	}
}

SQLiteTableOverview::SQLiteTableOverview(const String &p_path) {
	path = p_path;

	summary_label = memnew(Label);
	summary_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(summary_label);

	// No dock button: the SQLite Database dock opens with the file (SQLiteEditorPlugin::handles(), #464).
	tree = memnew(Tree);
	tree->set_hide_root(true);
	tree->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	tree->connect("item_activated", callable_mp(this, &SQLiteTableOverview::_count_rows));
	add_child(tree);
}

// EditorInspectorPluginSQLite

bool EditorInspectorPluginSQLite::can_handle(Object *p_object) {
	return Object::cast_to<SQLiteDatabase>(p_object) != nullptr;
}

void EditorInspectorPluginSQLite::parse_begin(Object *p_object) {
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_object);
	ERR_FAIL_NULL(database);
	// The tables live in a database file; is_built_in() is also true without a path.
	if (!database->is_built_in() && ResourceFormatLoaderSQLite::is_database_path(database->get_path())) {
		add_custom_control(memnew(SQLiteTableOverview(database->get_path())));
		return;
	}
	Label *hint = memnew(Label);
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	hint->set_text(TTR("Save the database to a .db file first. It has no database file yet: save it as .db, .sqlite, .sqlite3 or .db3 to create an empty database, then select the file to see and edit its tables in the SQLite Database dock."));
	add_custom_control(hint);
}

// SQLiteEditorPlugin

void SQLiteEditorPlugin::edit(Object *p_object) {
	// The dock stays at the last database when something else is edited (ARCHITECTURE.md 7.3).
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_object);
	if (handles(p_object)) {
		dock->edit_path(database->get_path());
	}
}

bool SQLiteEditorPlugin::handles(Object *p_object) const {
	// Double-click on a database file, with or without tables; a database without a file has nothing to show.
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_object);
	return database && !database->is_built_in() && ResourceFormatLoaderSQLite::is_database_path(database->get_path());
}

void SQLiteEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the dock closes with its own close button.
	if (p_visible) {
		dock->make_visible();
	}
}

String SQLiteEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	// The edits belong to database files, not to scenes: asked only when the editor quits.
	if (!p_for_scene.is_empty()) {
		return String();
	}
	const PackedStringArray paths = dock->get_unsaved_paths();
	return paths.is_empty() ? String() : TTR("Save the pending edits of these databases before closing?") + "\n" + String("\n").join(paths);
}

void SQLiteEditorPlugin::save_external_data() {
	if (EditorDataDocument::is_quitting()) {
		return; // Quitting without saving drops the pending edits.
	}
	// A failed save keeps the edits pending, so get_unsaved_status() asks again; the dock shows why.
	if (!dock->save_all()) {
		dock->make_visible();
	}
}

SQLiteEditorPlugin::SQLiteEditorPlugin() {
	dock = memnew(SQLiteDatabaseDock);
	EditorDockManager::get_singleton()->add_dock(dock);
	dock->close();

	Ref<EditorInspectorPluginSQLite> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
