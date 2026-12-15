/**************************************************************************/
/*  test_sqlite_database_dock.h                                           */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "../editor/sqlite_database_dock_rows.h"
#include "../editor/sqlite_database_dock_schema.h"
#include "../sqlite_database.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The logic of the SQLite Database dock (#877): statements, conversions, rebuilds, pending rows and the res:// rule.
namespace TestSQLiteDatabaseDock {

static Ref<SQLiteDatabase> _open_fresh(const String &p_name) {
	const String path = TestUtils::get_temp_path(p_name);
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	return database;
}

TEST_CASE("[SQLiteDatabaseDock] split_statements keeps semicolons inside text, names, comments and triggers") {
	const Vector<SQLiteDatabaseDockSchema::Statement> statements = SQLiteDatabaseDockSchema::split_statements(
			"SELECT 'a;b'; -- one; two\nSELECT \"x;y\" FROM t; /* c; */ INSERT INTO t VALUES (1);\n"
			"CREATE TRIGGER tr AFTER INSERT ON t BEGIN UPDATE t SET a = 1; END;");
	REQUIRE(statements.size() == 4);
	CHECK(statements[0].sql.contains("'a;b'"));
	CHECK_FALSE(statements[0].changes);
	CHECK(statements[2].changes);
	CHECK(statements[3].sql.contains("END"));
	CHECK(SQLiteDatabaseDockSchema::split_statements(" ; ; ").is_empty());

	const Vector<SQLiteDatabaseDockSchema::Statement> control = SQLiteDatabaseDockSchema::split_statements("BEGIN; COMMIT;");
	REQUIRE(control.size() == 2);
	CHECK(control[0].transaction);
	CHECK_FALSE(SQLiteDatabaseDockSchema::script_changes_data(control));
	CHECK(SQLiteDatabaseDockSchema::script_changes_data(SQLiteDatabaseDockSchema::split_statements("DELETE FROM t;")));
}

TEST_CASE("[SQLiteDatabaseDock] check_conversion counts the values a type change loses") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_conversion.db");
	REQUIRE(database->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT);") == OK);
	REQUIRE(database->execute("INSERT INTO t (v) VALUES ('12'), ('abc'), (NULL), ('7');") == OK);

	const SQLiteDatabaseDockSchema::ConversionReport report = SQLiteDatabaseDockSchema::check_conversion(database, "t", "v", "INTEGER");
	CHECK(report.total == 4);
	CHECK(report.lost == 1);
	REQUIRE(report.examples.size() == 1);
	CHECK(report.examples[0] == "\"abc\"");
	CHECK(SQLiteDatabaseDockSchema::check_conversion(database, "t", "v", "TEXT").lost == 0);
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] rebuild_table reorders, retypes and keeps the values") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_rebuild.db");
	REQUIRE(database->execute("CREATE TABLE t (a TEXT PRIMARY KEY, b TEXT, c TEXT);") == OK);
	REQUIRE(database->execute("INSERT INTO t VALUES ('k1', '5', 'x'), ('k2', 'no', 'y');") == OK);

	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns = SQLiteDatabaseDockSchema::get_columns(database, "t");
	REQUIRE(columns.size() == 3);
	CHECK(columns[0].key);
	// New order c, a, b; b becomes INTEGER.
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> rebuilt;
	rebuilt.push_back(columns[2]);
	rebuilt.push_back(columns[0]);
	rebuilt.push_back(columns[1]);
	rebuilt.write[2].type = "INTEGER";
	PackedStringArray old_names;
	old_names.push_back("c");
	old_names.push_back("a");
	old_names.push_back("b");
	String message;
	REQUIRE(SQLiteDatabaseDockSchema::rebuild_table(database, "t", rebuilt, old_names, message) == OK);

	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> after = SQLiteDatabaseDockSchema::get_columns(database, "t");
	REQUIRE(after.size() == 3);
	CHECK(after[0].name == "c");
	CHECK(after[2].name == "b");
	CHECK(after[2].type == "INTEGER");
	const TypedArray<Dictionary> rows = database->query("SELECT c, a, b FROM t ORDER BY a;");
	REQUIRE(rows.size() == 2);
	CHECK(Dictionary(rows[0])["c"] == "x");
	CHECK(int64_t(Dictionary(rows[0])["b"]) == 5);
	// "no" does not convert and becomes NULL.
	CHECK(Dictionary(rows[1])["b"].get_type() == Variant::NIL);
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Duplicate table copies the indexes and triggers onto the copy (#877)") {
	CHECK(SQLiteDatabaseDockSchema::copy_object_sql("CREATE UNIQUE INDEX \"by_name\" ON \"items\" (name)", "by_name", "items", "items_copy") == "CREATE UNIQUE INDEX \"items_copy_by_name\" ON \"items_copy\" (name)");
	CHECK(SQLiteDatabaseDockSchema::copy_object_sql("CREATE INDEX by_hp ON items(hp)", "by_hp", "items", "copy") == "CREATE INDEX \"copy_by_hp\" ON \"copy\"(hp)");
	CHECK(SQLiteDatabaseDockSchema::copy_object_sql("CREATE VIEW v AS SELECT 1", "v", "items", "copy").is_empty());

	Ref<SQLiteDatabase> database = _open_fresh("dock_duplicate.db");
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT, hp INTEGER);") == OK);
	REQUIRE(database->execute("CREATE TABLE log (what TEXT);") == OK);
	REQUIRE(database->execute("CREATE UNIQUE INDEX by_name ON items (name);") == OK);
	REQUIRE(database->execute("CREATE TRIGGER on_add AFTER INSERT ON items BEGIN INSERT INTO log VALUES (new.name); END;") == OK);
	REQUIRE(database->execute("INSERT INTO items (name, hp) VALUES ('Sword', 5);") == OK);
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::duplicate_table(database, "items", "items_copy", message) == OK, message);
	const TypedArray<Dictionary> objects = database->query("SELECT name FROM sqlite_master WHERE tbl_name = 'items_copy' AND type IN ('index', 'trigger') ORDER BY name;");
	REQUIRE(objects.size() == 2);
	CHECK(Dictionary(objects[0])["name"] == "items_copy_by_name");
	CHECK(Dictionary(objects[1])["name"] == "items_copy_on_add");
	// The copied unique index refuses a second Sword; the copied trigger writes the log.
	ERR_PRINT_OFF;
	CHECK(database->execute("INSERT INTO items_copy (name, hp) VALUES ('Sword', 1);") != OK);
	ERR_PRINT_ON;
	REQUIRE(database->execute("INSERT INTO items_copy (name, hp) VALUES ('Shield', 3);") == OK);
	CHECK(database->query("SELECT what FROM log WHERE what = 'Shield';").size() == 1);
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Rows: pending count, undo and redo") {
	const String path = TestUtils::get_temp_path("dock_rows.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE stats (id TEXT PRIMARY KEY, value INTEGER);") == OK);
	REQUIRE(database->execute("INSERT INTO stats VALUES ('kills', 3), ('deaths', 1);") == OK);
	database->close();

	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "stats") == OK);
	REQUIRE(rows->get_table()->get_row_count() == 2);
	// Rows in rowid order (`sqlite-dock-rows.png`), not sorted by the key.
	CHECK(String(rows->get_table()->get_cell(0, 0)) == "kills");
	CHECK(rows->get_pending_count() == 0);
	CHECK_FALSE(rows->can_undo());

	CHECK(rows->set_cell(0, 1, 9));
	CHECK(rows->get_pending_count() == 1);
	CHECK(rows->can_undo());
	rows->add_row(2);
	CHECK(rows->get_pending_count() == 2);
	PackedInt32Array removed;
	removed.push_back(1);
	rows->remove_rows(removed);
	CHECK(rows->get_pending_count() == 3);

	CHECK(rows->undo());
	CHECK(rows->get_pending_count() == 2);
	CHECK(rows->undo());
	CHECK(rows->undo());
	CHECK(rows->get_pending_count() == 0);
	CHECK(int64_t(rows->get_table()->get_cell(0, 1)) == 3);
	CHECK_FALSE(rows->can_undo());
	CHECK(rows->can_redo());
	CHECK(rows->redo());
	CHECK(int64_t(rows->get_table()->get_cell(0, 1)) == 9);
	CHECK(rows->get_pending_count() == 1);

	// Rows are read in rowid order: kills (3) is row 0. A new edit clears the redo history; NULL is an absent cell.
	PackedInt32Array first;
	first.push_back(0);
	rows->set_null(first, 1);
	CHECK_FALSE(rows->can_redo());
	CHECK_FALSE(rows->get_table()->has_cell(0, 1));

	// Saving writes the change; the stored rows are then the pending base.
	Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	REQUIRE(connection.is_valid());
	String message;
	REQUIRE(connection->execute("BEGIN;") == OK);
	REQUIRE(rows->write(connection, message) == OK);
	REQUIRE(connection->execute("COMMIT;") == OK);
	connection->close();
	rows->reload();
	CHECK(rows->get_pending_count() == 0);
	CHECK_FALSE(rows->get_table()->has_cell(0, 1));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLiteDatabaseDock] Rows: a new row without a TEXT key is refused, an INTEGER key is filled by SQLite") {
	const String path = TestUtils::get_temp_path("dock_rows_keys.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE kv (key TEXT PRIMARY KEY, value TEXT);") == OK);
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);") == OK);
	REQUIRE(database->execute("INSERT INTO kv VALUES ('a', '1');") == OK);
	database->close();

	Ref<SQLiteDatabaseDockRows> kv;
	kv.instantiate();
	REQUIRE(kv->load(path, "kv") == OK);
	PackedInt32Array first;
	first.push_back(0);
	kv->duplicate_rows(first); // The copy has no key.
	Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	REQUIRE(connection.is_valid());
	String message;
	REQUIRE(connection->execute("BEGIN;") == OK);
	CHECK(kv->write(connection, message) == ERR_INVALID_DATA);
	CHECK(message.contains("key"));
	REQUIRE(connection->execute("ROLLBACK;") == OK);
	CHECK(connection->get_row_count("kv") == 1);

	CHECK(kv->set_cell(1, 0, "b"));
	REQUIRE(connection->execute("BEGIN;") == OK);
	CHECK(kv->write(connection, message) == OK);
	REQUIRE(connection->execute("COMMIT;") == OK);
	CHECK(connection->get_row_count("kv") == 2);

	Ref<SQLiteDatabaseDockRows> items;
	items.instantiate();
	REQUIRE(items->load(path, "items") == OK);
	items->add_row(0);
	REQUIRE(connection->execute("BEGIN;") == OK);
	CHECK(items->write(connection, message) == OK);
	REQUIRE(connection->execute("COMMIT;") == OK);
	CHECK(connection->get_row_count("items") == 1);
	connection->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLiteDatabaseDock] res:// is writable in the editor and read-only in a game") {
	const String project_dir = "res://sqlite_dock_editor_test.db";
	Ref<SQLiteDatabase> database;
	database.instantiate();
	// A game (no editor): refused.
	CHECK(database->open(project_dir, SQLiteDatabase::OPEN_MODE_CREATE) == ERR_FILE_NO_PERMISSION);
	CHECK_FALSE(FileAccess::exists(project_dir));

	Engine::get_singleton()->set_editor_hint(true);
	const Error error = database->open(project_dir, SQLiteDatabase::OPEN_MODE_CREATE);
	if (error == OK) {
		CHECK(database->execute("CREATE TABLE t (a INTEGER);") == OK);
		database->close();
		DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(project_dir));
	}
	Engine::get_singleton()->set_editor_hint(false);
	// The editor allows the path; whether the test run has a writable project folder is not part of the rule.
	CHECK(error != ERR_FILE_NO_PERMISSION);
}

} // namespace TestSQLiteDatabaseDock

#endif // TOOLS_ENABLED
