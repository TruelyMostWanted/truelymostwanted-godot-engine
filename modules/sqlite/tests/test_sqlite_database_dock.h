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

#include "../editor/data_save_in_sqlite_database_dialog.h"
#include "../editor/sqlite_database_dock_rows.h"
#include "../editor/sqlite_database_dock_schema.h"
#include "../editor/sqlite_new_table_dialog.h"
#include "../sqlite_database.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "scene/gui/data_table_grid.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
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

TEST_CASE("[SQLiteDatabaseDock] Duplicate table: a trigger body that names the table acts on the copy (#877 S2)") {
	const String sql = "CREATE TRIGGER heal AFTER UPDATE ON items BEGIN UPDATE items SET hp = 1 WHERE id = new.id; INSERT INTO log VALUES ('items', new.items); END";
	const String copy = SQLiteDatabaseDockSchema::copy_object_sql(sql, "heal", "items", "items_copy");
	CHECK(copy == "CREATE TRIGGER \"items_copy_heal\" AFTER UPDATE ON \"items_copy\" BEGIN UPDATE \"items_copy\" SET hp = 1 WHERE id = new.id; INSERT INTO log VALUES ('items', new.items); END");

	Ref<SQLiteDatabase> database = _open_fresh("dock_duplicate_body.db");
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, hp INTEGER, touched INTEGER DEFAULT 0);") == OK);
	REQUIRE(database->execute("CREATE TRIGGER mark AFTER UPDATE OF hp ON items BEGIN UPDATE items SET touched = 1 WHERE id = new.id; END;") == OK);
	REQUIRE(database->execute("INSERT INTO items (hp) VALUES (5);") == OK);
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::duplicate_table(database, "items", "items_copy", message) == OK, message);
	REQUIRE(database->execute("UPDATE items_copy SET hp = 9;") == OK);
	CHECK(int64_t(Dictionary(database->query("SELECT touched FROM items_copy;")[0])["touched"]) == 1);
	CHECK(int64_t(Dictionary(database->query("SELECT touched FROM items;")[0])["touched"]) == 0); // The original is untouched.
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Rows: a value that does not fit the column is refused with the reason (#877 R7)") {
	const String path = TestUtils::get_temp_path("dock_rows_types.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, hp INTEGER, name TEXT, speed REAL);") == OK);
	REQUIRE(database->execute("INSERT INTO items (hp, name, speed) VALUES (5, 'Sword', 1.5);") == OK);
	database->close();

	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "items") == OK);
	const int hp = rows->get_table()->find_column("hp");
	const int name = rows->get_table()->find_column("name");
	const int speed = rows->get_table()->find_column("speed");
	REQUIRE(hp >= 0);
	CHECK_FALSE(rows->set_cell(0, hp, "abc"));
	CHECK(rows->get_refused_message().contains("abc"));
	CHECK(rows->get_refused_message().contains("INTEGER"));
	CHECK(int64_t(rows->get_table()->get_cell(0, hp)) == 5); // The cell keeps its old value.
	CHECK(rows->get_pending_count() == 0);
	CHECK_FALSE(rows->set_cell(0, speed, "fast"));
	CHECK_FALSE(rows->get_refused_message().is_empty());

	CHECK(rows->set_cell(0, hp, "12"));
	CHECK(rows->get_refused_message().is_empty());
	CHECK(rows->get_table()->get_cell(0, hp) == Variant(int64_t(12)));
	CHECK(rows->set_cell(0, name, 42)); // A number into a text column is stored as text.
	CHECK(rows->get_table()->get_cell(0, name) == Variant("42"));

	// A paste takes the values that fit and names the one it left out.
	CHECK(rows->set_cells(PackedInt32Array({ 0, 0 }), PackedInt32Array({ hp, speed }), Array{ "x1", "2.5" }));
	CHECK(rows->get_refused_message().contains("x1"));
	CHECK(double(rows->get_table()->get_cell(0, speed)) == doctest::Approx(2.5));

	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_READ_WRITE) == OK);
	REQUIRE(database->begin_transaction() == OK);
	String message;
	REQUIRE_MESSAGE(rows->write(database, message) == OK, message);
	REQUIRE(database->commit() == OK);
	const Dictionary stored = database->query("SELECT typeof(name) AS kind, name FROM items;")[0];
	CHECK(stored["kind"] == "text");
	CHECK(stored["name"] == "42");
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] A script is one transaction: an error keeps nothing and names the statement (#877 Y5, Y6)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_script.db");
	REQUIRE(database->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT NOT NULL);") == OK);
	SQLiteDatabaseDockSchema::ScriptResult result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("INSERT INTO t (v) VALUES ('a'); INSERT INTO t (v) VALUES (NULL); INSERT INTO t (v) VALUES ('c');"));
	CHECK_FALSE(result.error.is_empty());
	CHECK(result.error.contains("2"));
	CHECK(result.error.contains("NULL"));
	CHECK(database->query("SELECT * FROM t;").is_empty());
	CHECK_FALSE(database->is_in_transaction());

	// BEGIN and COMMIT of the script cannot split it: the error still rolls back everything.
	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("BEGIN; INSERT INTO t (v) VALUES ('a'); COMMIT; INSERT INTO t (v) VALUES (NULL);"));
	CHECK_FALSE(result.error.is_empty());
	CHECK(database->query("SELECT * FROM t;").is_empty());

	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("BEGIN; INSERT INTO t (v) VALUES ('a'); INSERT INTO t (v) VALUES ('b'); COMMIT;"));
	CHECK(result.error.is_empty());
	CHECK_FALSE(result.has_rows);
	CHECK(result.changed_rows == 2);
	CHECK(database->query("SELECT * FROM t;").size() == 2);

	// A ROLLBACK of the script keeps nothing of it; a ROLLBACK TO a savepoint only undoes its part.
	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("DELETE FROM t; ROLLBACK;"));
	CHECK_FALSE(result.error.is_empty());
	CHECK(database->query("SELECT * FROM t;").size() == 2);
	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("INSERT INTO t (v) VALUES ('c'); SAVEPOINT s; DELETE FROM t; ROLLBACK TO s; RELEASE s;"));
	CHECK_MESSAGE(result.error.is_empty(), result.error);
	CHECK(database->query("SELECT * FROM t;").size() == 3);
	CHECK_FALSE(database->is_in_transaction());
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] VACUUM runs alone without a transaction and is refused inside a script (#877)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_vacuum.db");
	REQUIRE(database->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT);") == OK);
	SQLiteDatabaseDockSchema::ScriptResult result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("VACUUM;"));
	CHECK_MESSAGE(result.error.is_empty(), result.error);
	CHECK_FALSE(database->is_in_transaction());

	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("INSERT INTO t (v) VALUES ('a'); VACUUM;"));
	CHECK(result.error.contains("VACUUM"));
	CHECK(database->query("SELECT * FROM t;").is_empty()); // Nothing of the script ran.
	CHECK_FALSE(database->is_in_transaction());
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Rows: a save that breaks NOT NULL keeps the pending rows and names the row (#877 R6)") {
	const String path = TestUtils::get_temp_path("dock_rows_not_null.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT NOT NULL);") == OK);
	REQUIRE(database->execute("INSERT INTO items (name) VALUES ('Sword');") == OK);
	database->close();

	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "items") == OK);
	rows->set_null(PackedInt32Array({ 0 }), 1);
	REQUIRE(rows->get_pending_count() == 1);
	Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	REQUIRE(connection.is_valid());
	String message;
	REQUIRE(connection->execute("BEGIN;") == OK);
	CHECK(rows->write(connection, message) != OK);
	CHECK(message.contains("NOT NULL"));
	REQUIRE(connection->execute("ROLLBACK;") == OK);
	CHECK(rows->get_pending_count() == 1); // The edit is kept to fix and save again.
	CHECK(rows->get_failed_row() == 0); // The row is marked red.
	const TypedArray<Dictionary> stored = connection->query("SELECT name FROM items;");
	REQUIRE(stored.size() == 1);
	CHECK(Dictionary(stored[0])["name"] == Variant("Sword")); // The file is unchanged.
	connection->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: columns from a layout take `id` as the key (#868)") {
	Dictionary record;
	record["id"] = 1;
	record["name"] = "Sword";
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns = SQLiteNewTableDialog::columns_from_layout(DataLayout::create_from_record(record));
	REQUIRE(columns.size() == 2);
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : columns) {
		CHECK_MESSAGE(column.key == (column.name == "id"), column.name);
		CHECK(column.not_null == column.key);
	}
	CHECK(SQLiteNewTableDialog::columns_from_layout(Ref<DataLayout>()).is_empty());
}

TEST_CASE("[SQLiteDatabaseDock] Query results: unique column names, pages of 10,000 rows with the total (#877 Y1, Y4)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_pages.db");
	REQUIRE(database->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT);") == OK);
	REQUIRE(database->execute("WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 25000) INSERT INTO t (name) SELECT 'n' || x FROM n;") == OK);

	SQLiteDatabaseDockSchema::ScriptResult result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("SELECT id, id, name AS id FROM t WHERE id <= 2;"));
	REQUIRE(result.error.is_empty());
	REQUIRE(result.has_rows);
	REQUIRE(result.columns.size() == 3);
	CHECK(result.columns[1] == "id (2)");
	CHECK(result.columns[2] == "id (3)");
	CHECK(Dictionary(result.rows[1])["id (3)"] == "n2");

	result = SQLiteDatabaseDockSchema::run_script(database, SQLiteDatabaseDockSchema::split_statements("SELECT id FROM t ORDER BY id;"));
	REQUIRE(result.has_rows);
	CHECK(result.total_rows == 25000);
	CHECK(result.rows.size() == SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE);
	const SQLiteDatabaseDockSchema::ScriptResult last = SQLiteDatabaseDockSchema::read_page(database, result.result_sql, 20000);
	REQUIRE(last.error.is_empty());
	CHECK(last.total_rows == 25000);
	REQUIRE(last.rows.size() == 5000);
	CHECK(int64_t(Dictionary(last.rows[0])["id"]) == 20001);
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] New Table: a bad name or bad columns are refused with their reason (#877 O5)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_validate.db");
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY);") == OK);
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	SQLiteDatabaseDockSchema::ColumnSpec id;
	id.name = "id";
	id.type = "INTEGER";
	id.key = true;
	columns.push_back(id);
	CHECK(SQLiteDatabaseDockSchema::validate_table(database, "loot", columns).is_empty());
	CHECK_FALSE(SQLiteDatabaseDockSchema::validate_table(database, "  ", columns).is_empty());
	CHECK_FALSE(SQLiteDatabaseDockSchema::validate_table(database, "sqlite_x", columns).is_empty());
	CHECK_FALSE(SQLiteDatabaseDockSchema::validate_table(database, "items", columns).is_empty());
	CHECK_FALSE(SQLiteDatabaseDockSchema::validate_table(database, "loot", Vector<SQLiteDatabaseDockSchema::ColumnSpec>()).is_empty());
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> twice = columns;
	twice.push_back(id);
	CHECK(SQLiteDatabaseDockSchema::validate_table(database, "loot", twice).contains("id"));
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> unnamed = columns;
	unnamed.push_back(SQLiteDatabaseDockSchema::ColumnSpec());
	CHECK_FALSE(SQLiteDatabaseDockSchema::validate_table(database, "loot", unnamed).is_empty());
	CHECK_FALSE(database->has_table("loot")); // A check writes nothing.
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Rename table: indexes, triggers and foreign keys follow (#877 S1)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_rename.db");
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);") == OK);
	REQUIRE(database->execute("CREATE TABLE loot (item INTEGER REFERENCES items(id));") == OK);
	REQUIRE(database->execute("CREATE INDEX by_name ON items (name);") == OK);
	REQUIRE(database->execute("CREATE TRIGGER on_add AFTER INSERT ON items BEGIN SELECT 1; END;") == OK);
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::rename_table(database, "items", "weapons", message) == OK, message);
	CHECK(database->has_table("weapons"));
	CHECK_FALSE(database->has_table("items"));
	CHECK(SQLiteDatabaseDockSchema::get_index_names(database, "weapons").has("by_name"));
	CHECK(SQLiteDatabaseDockSchema::get_trigger_names(database, "weapons").has("on_add"));
	const Dictionary loot = database->query("SELECT sql FROM sqlite_master WHERE name = 'loot';")[0];
	CHECK(String(loot["sql"]).contains("weapons"));
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Columns: add, rename and delete keep the values (#877 S4)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_columns.db");
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT, hp INTEGER);") == OK);
	REQUIRE(database->execute("INSERT INTO items (name, hp) VALUES ('Sword', 5);") == OK);
	SQLiteDatabaseDockSchema::ColumnSpec weight;
	weight.name = "weight";
	weight.type = "REAL";
	weight.not_null = true;
	weight.default_sql = "1.5";
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::add_column(database, "items", weight, message) == OK, message);
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::rename_column(database, "items", "name", "title", message) == OK, message);
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::delete_column(database, "items", "hp", message) == OK, message);
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> after = SQLiteDatabaseDockSchema::get_columns(database, "items");
	REQUIRE(after.size() == 3);
	CHECK(after[1].name == "title");
	CHECK(after[2].name == "weight");
	CHECK(after[2].not_null);
	const Dictionary row = database->query("SELECT title, weight FROM items;")[0];
	CHECK(row["title"] == "Sword");
	CHECK(double(row["weight"]) == doctest::Approx(1.5));
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Views, indexes and triggers are listed; view rows cannot be edited (#877 S10)") {
	const String path = TestUtils::get_temp_path("dock_objects.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);") == OK);
	REQUIRE(database->execute("INSERT INTO items (name) VALUES ('Sword');") == OK);
	REQUIRE(database->execute("CREATE VIEW names AS SELECT name FROM items;") == OK);
	REQUIRE(database->execute("CREATE INDEX by_name ON items (name);") == OK);
	REQUIRE(database->execute("CREATE TRIGGER on_add AFTER INSERT ON items BEGIN SELECT 1; END;") == OK);
	CHECK(SQLiteDatabaseDockSchema::get_view_names(database) == PackedStringArray({ "names" }));
	CHECK(SQLiteDatabaseDockSchema::get_index_names(database, "items") == PackedStringArray({ "by_name" }));
	CHECK(SQLiteDatabaseDockSchema::get_trigger_names(database, "items") == PackedStringArray({ "on_add" }));
	database->close();

	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "names") == OK);
	CHECK(rows->is_view());
	REQUIRE(rows->get_table()->get_row_count() == 1);
	CHECK_FALSE(rows->is_cell_editable(0, 0));
	CHECK_FALSE(rows->is_column_editable(0));
}

TEST_CASE("[SQLiteDatabaseDock] Rows of a table without a key are edited and deleted by rowid (#877 R3)") {
	const String path = TestUtils::get_temp_path("dock_rowid.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute("CREATE TABLE log (what TEXT);") == OK);
	REQUIRE(database->execute("INSERT INTO log VALUES ('same'), ('same'), ('other');") == OK);
	database->close();

	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "log") == OK);
	REQUIRE(rows->get_table()->get_row_count() == 3);
	CHECK(rows->set_cell(1, 0, "changed"));
	rows->remove_rows(PackedInt32Array({ 0 }));
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_READ_WRITE) == OK);
	REQUIRE(database->begin_transaction() == OK);
	String message;
	REQUIRE_MESSAGE(rows->write(database, message) == OK, message);
	REQUIRE(database->commit() == OK);
	// Two equal rows: only the edited one changed and only the deleted one is gone.
	const TypedArray<Dictionary> left = database->query("SELECT what FROM log ORDER BY rowid;");
	REQUIRE(left.size() == 2);
	CHECK(Dictionary(left[0])["what"] == "changed");
	CHECK(Dictionary(left[1])["what"] == "other");
	database->close();
}

static String _make_database(const String &p_name, const String &p_sql) {
	const String path = TestUtils::get_temp_path(p_name);
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path, SQLiteDatabase::OPEN_MODE_CREATE) == OK);
	REQUIRE(database->execute(p_sql) == OK);
	database->close();
	return path;
}

TEST_CASE("[SQLiteDatabaseDock] A new empty database gets a table from the New Table columns and lists it (#877 O2)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_new_empty.db");
	CHECK(database->get_table_names().is_empty());
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	SQLiteDatabaseDockSchema::ColumnSpec id;
	id.name = "id";
	id.type = "INTEGER";
	id.key = true;
	columns.push_back(id);
	SQLiteDatabaseDockSchema::ColumnSpec name;
	name.name = "name";
	columns.push_back(name);
	REQUIRE(SQLiteDatabaseDockSchema::validate_table(database, "items", columns).is_empty());
	String message;
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::create_table(database, "items", columns, message) == OK, message);
	CHECK(database->get_table_names().has("items"));
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> read = SQLiteDatabaseDockSchema::get_columns(database, "items");
	REQUIRE(read.size() == 2);
	CHECK(read[0].key);
	CHECK(read[1].name == "name");
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] A broken or truncated file names its error, not an empty database (#877 O8)") {
	const String garbage = TestUtils::get_temp_path("dock_garbage.db");
	{
		const Ref<FileAccess> file = FileAccess::open(garbage, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("This is no database, only some text that is long enough to fill a header.");
	}
	ERR_PRINT_OFF;
	const SQLiteDatabaseDockRows::Access broken = SQLiteDatabaseDockRows::check_access(garbage);
	ERR_PRINT_ON;
	CHECK_FALSE(broken.read_error.is_empty());
	CHECK_FALSE(broken.write_error.is_empty()); // Nothing can be edited either.
	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	ERR_PRINT_OFF;
	CHECK(rows->load(garbage, "items") == ERR_CANT_OPEN);
	ERR_PRINT_ON;
	CHECK_FALSE(rows->is_loaded());

	// The first 50 bytes of a real database: the header is cut off.
	const String path = _make_database("dock_truncated.db", "CREATE TABLE items (id INTEGER PRIMARY KEY);");
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(path);
	REQUIRE(bytes.size() > 50);
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		file->store_buffer(bytes.slice(0, 50));
	}
	ERR_PRINT_OFF;
	const SQLiteDatabaseDockRows::Access truncated = SQLiteDatabaseDockRows::check_access(path);
	ERR_PRINT_ON;
	CHECK_FALSE(truncated.read_error.is_empty());

	// A good file and a missing one have no error: the missing one lists nothing.
	const String good = _make_database("dock_good.db", "CREATE TABLE items (id INTEGER PRIMARY KEY);");
	CHECK(SQLiteDatabaseDockRows::check_access(good).read_error.is_empty());
	CHECK(SQLiteDatabaseDockRows::check_access(good).write_error.is_empty());
	CHECK(SQLiteDatabaseDockRows::check_access(TestUtils::get_temp_path("dock_missing.db")).read_error.is_empty());
	DirAccess::remove_absolute(garbage);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(good);
}

TEST_CASE("[SQLiteDatabaseDock] A write-protected file is read but not written while it lasts (#877 O10)") {
	const String path = _make_database("dock_read_only.db", "CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT); INSERT INTO items (name) VALUES ('Sword');");
	if (FileAccess::set_read_only_attribute(path, true) != OK) {
		DirAccess::remove_absolute(path);
		return; // The platform has no read-only attribute.
	}
	ERR_PRINT_OFF;
	const SQLiteDatabaseDockRows::Access access = SQLiteDatabaseDockRows::check_access(path);
	ERR_PRINT_ON;
	CHECK(access.read_error.is_empty());
	CHECK_FALSE(access.write_error.is_empty()); // The dock turns editing off and says why in the status line.
	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	CHECK(rows->load(path, "items") == OK); // The rows are still shown.
	CHECK(rows->get_table()->get_row_count() == 1);

	// Writable again: the next check turns editing back on.
	REQUIRE(FileAccess::set_read_only_attribute(path, false) == OK);
	CHECK(SQLiteDatabaseDockRows::check_access(path).write_error.is_empty());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLiteDatabaseDock] New Table and Save In SQLite Database say before the write that a file is read-only (#868)") {
	// A new file in a folder that takes files: no problem, and the check leaves no file behind.
	const String folder = OS::get_singleton()->get_user_data_dir();
	CHECK(DataSaveInSQLiteDatabaseDialog::check_write_access(folder.path_join("dock_new_file.db")).is_empty());
	CHECK_FALSE(FileAccess::exists(folder.path_join(".sqlite_write_probe.tmp")));
	CHECK_FALSE(FileAccess::exists(folder.path_join("dock_new_file.db")));

	const String path = _make_database("dock_write_access.db", "CREATE TABLE items (id INTEGER PRIMARY KEY);");
	CHECK(DataSaveInSQLiteDatabaseDialog::check_write_access(path).is_empty());
	if (FileAccess::set_read_only_attribute(path, true) != OK) {
		DirAccess::remove_absolute(path);
		return; // The platform has no read-only attribute.
	}
	ERR_PRINT_OFF;
	const String problem = DataSaveInSQLiteDatabaseDialog::check_write_access(path);
	const String path_problem = DataSaveInSQLiteDatabaseDialog::check_database_path(path);
	ERR_PRINT_ON;
	CHECK(problem.contains("dock_write_access.db"));
	CHECK(problem.contains("read-only"));
	CHECK(path_problem == problem); // Save In SQLite Database: Create disabled with the reason.
	REQUIRE(FileAccess::set_read_only_attribute(path, false) == OK);
	CHECK(DataSaveInSQLiteDatabaseDialog::check_database_path(path).is_empty());
	DirAccess::remove_absolute(path);

	// A game: res:// is read-only, said before any write.
	CHECK_FALSE(DataSaveInSQLiteDatabaseDialog::check_database_path("res://dock_game.db").is_empty());
}

TEST_CASE("[SQLiteDatabaseDock] A failed rebuild of a table with UNIQUE, CHECK and a foreign key changes nothing (#877 S6)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_rebuild_rollback.db");
	REQUIRE(database->execute("CREATE TABLE teams (id INTEGER PRIMARY KEY);") == OK);
	REQUIRE(database->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT UNIQUE, hp INTEGER CHECK (hp >= 0), team INTEGER REFERENCES teams(id));") == OK);
	REQUIRE(database->execute("INSERT INTO teams VALUES (1); INSERT INTO t VALUES (1, 'a', 5, 1), (2, 'b', NULL, 1);") == OK);
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> before = SQLiteDatabaseDockSchema::get_columns(database, "t");
	REQUIRE(before.size() == 4);
	const String sql_before = Dictionary(database->query("SELECT sql FROM sqlite_master WHERE name = 't';")[0])["sql"];

	// hp becomes NOT NULL: the copy of row 2 fails, the whole rebuild is rolled back.
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> rebuilt = before;
	rebuilt.write[2].not_null = true;
	PackedStringArray old_names;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : before) {
		old_names.push_back(column.name);
	}
	String message;
	CHECK(SQLiteDatabaseDockSchema::rebuild_table(database, "t", rebuilt, old_names, message) != OK);
	CHECK_FALSE(message.is_empty());
	CHECK_FALSE(database->is_in_transaction());
	CHECK(Dictionary(database->query("SELECT sql FROM sqlite_master WHERE name = 't';")[0])["sql"] == Variant(sql_before));
	CHECK(database->get_table_names().size() == 2); // No table of the rebuild is left.
	CHECK(database->query("SELECT * FROM t;").size() == 2);
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Only a script that changes data asks first (#877 Y3)") {
	using Schema = SQLiteDatabaseDockSchema;
	CHECK_FALSE(Schema::script_changes_data(Schema::split_statements("SELECT * FROM t;")));
	CHECK_FALSE(Schema::script_changes_data(Schema::split_statements("SELECT 1; VALUES (2); EXPLAIN SELECT 3;")));
	CHECK_FALSE(Schema::script_changes_data(Schema::split_statements("BEGIN; COMMIT;")));
	CHECK_FALSE(Schema::script_changes_data(Schema::split_statements("PRAGMA user_version;")));
	CHECK(Schema::script_changes_data(Schema::split_statements("PRAGMA user_version = 3;")));
	CHECK(Schema::script_changes_data(Schema::split_statements("SELECT 1; DELETE FROM t;")));
	CHECK(Schema::script_changes_data(Schema::split_statements("WITH x AS (SELECT 1) INSERT INTO t SELECT * FROM x;")));
	CHECK_FALSE(Schema::script_changes_data(Schema::split_statements("WITH x AS (SELECT 1) SELECT * FROM x;")));
	CHECK(Schema::script_changes_data(Schema::split_statements("CREATE TABLE u (a); DROP TABLE u;")));
}

TEST_CASE("[SQLiteDatabaseDock] CREATE and DROP in a script change the listed tables (#877 Y8)") {
	Ref<SQLiteDatabase> database = _open_fresh("dock_script_tables.db");
	REQUIRE(database->execute("CREATE TABLE old (id INTEGER PRIMARY KEY);") == OK);
	const Vector<SQLiteDatabaseDockSchema::Statement> statements = SQLiteDatabaseDockSchema::split_statements("CREATE TABLE loot (id INTEGER PRIMARY KEY, name TEXT); DROP TABLE old;");
	CHECK(SQLiteDatabaseDockSchema::script_changes_data(statements)); // The dock reads the tables again after it.
	const SQLiteDatabaseDockSchema::ScriptResult result = SQLiteDatabaseDockSchema::run_script(database, statements);
	CHECK_MESSAGE(result.error.is_empty(), result.error);
	CHECK(database->get_table_names().has("loot"));
	CHECK_FALSE(database->get_table_names().has("old"));
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] Rows read a file changed outside again; a save writes only the edited cells (#877 R9)") {
	const String path = _make_database("dock_outside.db", "CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT, hp INTEGER); INSERT INTO items (name, hp) VALUES ('Sword', 10);");
	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "items") == OK);
	{
		Ref<SQLiteDatabase> outside = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
		REQUIRE(outside.is_valid());
		REQUIRE(outside->execute("UPDATE items SET hp = 99;") == OK);
		outside->close();
	}
	CHECK_MESSAGE(rows->is_stale(), "Also within the same second and with the same number of rows.");
	rows->reload(); // Nothing pending: the dock reloads on focus.
	CHECK_FALSE(rows->is_stale());
	CHECK(int64_t(rows->get_table()->get_cell(0, 2)) == 99);

	// With a pending edit the dock asks first; a save never writes the older values of the other cells.
	CHECK(rows->set_cell(0, 1, "Axe"));
	{
		Ref<SQLiteDatabase> outside = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
		REQUIRE(outside->execute("UPDATE items SET hp = 7;") == OK);
		outside->close();
	}
	CHECK_FALSE_MESSAGE(rows->is_stale(), "A pending edit is never thrown away.");
	Ref<SQLiteDatabase> connection = SQLiteDatabaseDockRows::open_connection(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	REQUIRE(connection.is_valid());
	String message;
	CHECK_MESSAGE(rows->write(connection, message) == OK, message);
	const TypedArray<Dictionary> stored = connection->query("SELECT name, hp FROM items;");
	REQUIRE(stored.size() == 1);
	CHECK(Dictionary(stored[0])["name"] == Variant("Axe"));
	CHECK(int64_t(Dictionary(stored[0])["hp"]) == 7);
	connection->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] The Rows filter shows the matching rows of the table (#877 R10)") {
	const String path = _make_database("dock_filter.db", "CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT); INSERT INTO items (name) VALUES ('Sword'), ('Shield'), ('Bow');");
	Ref<SQLiteDatabaseDockRows> rows;
	rows.instantiate();
	REQUIRE(rows->load(path, "items") == OK);
	DataTableGrid *grid = memnew(DataTableGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(rows->get_table());
	SceneTree::get_singleton()->get_root()->add_child(grid);
	CHECK(grid->get_shown_row_count() == 3);
	grid->set_filter("s"); // Sword, Shield, not Bow.
	CHECK(grid->get_shown_row_count() == 2);
	grid->set_filter("bow");
	CHECK(grid->get_shown_row_count() == 1);
	CHECK(grid->get_table_row(0) == 2);
	grid->set_filter("");
	CHECK(grid->get_shown_row_count() == 3);
	memdelete(grid);
	DirAccess::remove_absolute(path);
}

} // namespace TestSQLiteDatabaseDock

#endif // TOOLS_ENABLED
