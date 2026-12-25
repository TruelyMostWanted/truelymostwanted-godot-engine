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
#include "../editor/sqlite_table_editor.h"
#include "../sqlite_database.h"
#include "../sqlite_serializer.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/label.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"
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
	CHECK(columns[0].is_primary());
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
		CHECK_MESSAGE(column.is_primary() == (column.name == "id"), column.name);
		CHECK(column.not_null == column.is_primary());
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
	id.key = SQLiteDatabaseDockSchema::Key::PRIMARY;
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
	id.key = SQLiteDatabaseDockSchema::Key::PRIMARY;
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
	CHECK(read[0].is_primary());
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

// ---- A new table as list and as SQL (#1627) ----

static SQLiteDatabaseDockSchema::TableSpec _read_table(const String &p_sql) {
	SQLiteDatabaseDockSchema::TableSpec table;
	String message;
	const Error err = SQLiteDatabaseDockSchema::read_create_sql(p_sql, table, message);
	CHECK_MESSAGE(err == OK, message);
	return table;
}

// The statement built anew, as after a change in the list. SQLite must accept it.
static String _build_anew(SQLiteDatabaseDockSchema::TableSpec p_table) {
	p_table.typed_sql = String();
	const String sql = SQLiteDatabaseDockSchema::build_create_sql(p_table);
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	CHECK_MESSAGE(database->execute(sql) == OK, sql, "\n", database->get_last_error_message());
	database->close();
	return sql;
}

static const char *SWORDS_SQL = R"(CREATE TABLE swords (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    price DECIMAL(10, 2) DEFAULT 0 CHECK (price >= 0),
    shop_id INTEGER REFERENCES shops(id) ON DELETE CASCADE,
    UNIQUE (price, shop_id)
);)";

TEST_CASE("[SQLiteDatabaseDock] New Table: the example of the data model is read into every field (#1627)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	const SQLiteDatabaseDockSchema::TableSpec table = _read_table(SWORDS_SQL);
	CHECK(SQLiteDatabaseDockSchema::ColumnSpec().type.is_empty()); // A field left out is empty.
	CHECK(table.name == "swords");
	CHECK_FALSE(table.list_locked);
	CHECK(table.options.is_empty());
	REQUIRE(table.extra_sql.size() == 1);
	CHECK(table.extra_sql[0] == "UNIQUE (price, shop_id)");
	REQUIRE(table.columns.size() == 3);

	const SQLiteDatabaseDockSchema::ColumnSpec &id = table.columns[0];
	CHECK(id.name == "id");
	CHECK(id.type == "INTEGER");
	CHECK(id.key == Key::PRIMARY);
	CHECK(id.key_order == 1);
	CHECK(id.key_extra == "AUTOINCREMENT");
	CHECK_FALSE(id.not_null);

	const SQLiteDatabaseDockSchema::ColumnSpec &price = table.columns[1];
	CHECK(price.type == "DECIMAL(10, 2)");
	CHECK(price.default_sql == "0");
	CHECK(price.extra_sql == "CHECK (price >= 0)");
	CHECK(price.key == Key::NONE);
	CHECK(price.key_order == 0);

	const SQLiteDatabaseDockSchema::ColumnSpec &shop = table.columns[2];
	CHECK(shop.key == Key::FOREIGN);
	CHECK(shop.references_table == "shops");
	CHECK(shop.references_column == "id");
	CHECK(shop.references_extra == "ON DELETE CASCADE");
	CHECK(shop.extra_sql.is_empty());

	CHECK(_build_anew(table) == SWORDS_SQL);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: two or more primary keys are one key, in their order (REQ-4, #1627)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	SQLiteDatabaseDockSchema::TableSpec table = _read_table("CREATE TABLE stock (a INTEGER, b TEXT, c REAL, PRIMARY KEY (b, a));");
	CHECK_FALSE(table.list_locked);
	REQUIRE(table.columns.size() == 3);
	CHECK(table.columns[0].key_order == 2);
	CHECK(table.columns[1].key_order == 1);
	CHECK(table.columns[2].key == Key::NONE);
	CHECK(_build_anew(table).contains("PRIMARY KEY (b, a)"));

	// A key set in the list comes last.
	table.columns.write[2].key = Key::PRIMARY;
	CHECK(_build_anew(table).contains("PRIMARY KEY (b, a, c)"));

	// AUTOINCREMENT exists only for a single key, the name of the key stays.
	table = _read_table("CREATE TABLE t (id INTEGER CONSTRAINT pk PRIMARY KEY AUTOINCREMENT, part INTEGER);");
	CHECK_FALSE(table.list_locked);
	CHECK(_build_anew(table).contains("id INTEGER CONSTRAINT pk PRIMARY KEY AUTOINCREMENT"));
	table.columns.write[1].key = Key::PRIMARY;
	const String sql = _build_anew(table);
	CHECK(sql.contains("CONSTRAINT pk PRIMARY KEY (id, part)"));
	CHECK_FALSE(sql.contains("AUTOINCREMENT"));

	// None again: what belongs to the key goes with it, the same for the foreign key.
	table = _read_table(SWORDS_SQL);
	table.columns.write[0].key = Key::NONE;
	table.columns.write[2].key = Key::NONE;
	const String plain = _build_anew(table);
	CHECK_FALSE(plain.contains("AUTOINCREMENT"));
	CHECK_FALSE(plain.contains("REFERENCES"));
	CHECK_FALSE(plain.contains("CASCADE"));

	// The key of an existing table keeps its order in a rebuild.
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	REQUIRE(database->execute("CREATE TABLE t (a INTEGER, b TEXT, PRIMARY KEY (b, a));") == OK);
	CHECK(SQLiteDatabaseDockSchema::build_create_sql("t", SQLiteDatabaseDockSchema::get_columns(database, "t")).contains("PRIMARY KEY (b, a)"));
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] New Table: an unchanged statement stays exactly as typed (REQ-12, #1627)") {
	const String typed = "  create table  \"swords\" ( -- all swords\n\tid integer primary key,\n\n\tname text /* shown */ not null )  ;  \n";
	const SQLiteDatabaseDockSchema::TableSpec table = _read_table(typed);
	CHECK(table.name == "swords");
	CHECK(SQLiteDatabaseDockSchema::build_create_sql(table) == typed);
	CHECK(_build_anew(table) == "CREATE TABLE swords (\n    id integer PRIMARY KEY,\n    name text NOT NULL\n);");
}

TEST_CASE("[SQLiteDatabaseDock] New Table: only one CREATE TABLE is read, the rest is refused before it runs (REQ-14, #1627)") {
	struct Refused {
		const char *sql;
		const char *found;
	};
	const Refused refused[] = {
		{ "CREATE TABLE a (id); CREATE INDEX i ON a (id);", "CREATE INDEX" },
		{ "CREATE TABLE a (id); CREATE UNIQUE INDEX i ON a (id);", "CREATE UNIQUE INDEX" },
		{ "CREATE TABLE a (id); CREATE TABLE b (id);", "CREATE TABLE" },
		{ "CREATE TABLE a (trigger TEXT); DROP TABLE x;", "DROP" },
		{ "CREATE TEMP TABLE a (id);", "CREATE TEMP TABLE" },
		{ "CREATE TABLE temp.a (id);", "CREATE TEMP TABLE" },
		{ "CREATE VIRTUAL TABLE a USING fts5(b);", "CREATE VIRTUAL TABLE" },
		{ "CREATE TABLE a AS SELECT 1;", "AS SELECT" },
		{ "SELECT 1;", "SELECT" },
		{ "PRAGMA user_version = 3;", "PRAGMA" },
	};
	for (const Refused &entry : refused) {
		SQLiteDatabaseDockSchema::TableSpec table;
		table.name = "before";
		String message;
		CHECK_MESSAGE(SQLiteDatabaseDockSchema::read_create_sql(entry.sql, table, message) != OK, entry.sql);
		CHECK_MESSAGE(message.begins_with("Only one CREATE TABLE statement is allowed here."), message);
		CHECK_MESSAGE(message.contains(entry.found), message);
		CHECK(table.name == "before"); // The list stays as it was.
	}
	SQLiteDatabaseDockSchema::TableSpec table;
	String message;
	CHECK(SQLiteDatabaseDockSchema::read_create_sql(" -- nothing yet\n", table, message) != OK);
	CHECK_FALSE(message.is_empty());

	CHECK(_read_table("CREATE TABLE IF NOT EXISTS a (id);;  -- done").name == "a");
	CHECK(_read_table("/* ; */ CREATE TABLE [my; table] (\"a;b\" TEXT DEFAULT ';')").name == "my; table");

	// The message of SQLite and its line.
	int line = -1;
	CHECK(SQLiteDatabaseDockSchema::read_create_sql(U"-- Schwerter ü\nCREATE TABLE a (\n    id INTEGER,\n    kind ENUM('blade', 'axe')\n);", table, message, &line) != OK);
	CHECK(message.contains("syntax error"));
	CHECK(line == 3);
	CHECK(SQLiteDatabaseDockSchema::read_create_sql("CREATE TABLE a (id, id);", table, message, &line) != OK);
	CHECK(message.contains("duplicate column name"));
}

TEST_CASE("[SQLiteDatabaseDock] New Table: checking a statement changes no database and no file (REQ-15, #1627)") {
	const String folder = TestUtils::get_temp_path("dock_check_only");
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join("game.db");
	DirAccess::remove_absolute(path);
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(path) == OK);
	REQUIRE(database->execute("CREATE TABLE shops (id INTEGER PRIMARY KEY);") == OK);
	const String before = FileAccess::get_md5(path);

	SQLiteDatabaseDockSchema::TableSpec table = _read_table(SWORDS_SQL);
	String message;
	SQLiteDatabaseDockSchema::get_reference_targets(database, table);
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) == OK);
	CHECK(SQLiteDatabaseDockSchema::rename_column(table, 1, "cost", message) == OK);
	const String attach = "CREATE TABLE a (id); ATTACH '" + folder.path_join("other.db") + "' AS other; CREATE TABLE other.b (id);";
	CHECK(SQLiteDatabaseDockSchema::read_create_sql(attach, table, message) != OK);

	CHECK(database->get_table_names().size() == 1);
	database->close();
	CHECK(FileAccess::get_md5(path) == before);
	CHECK(DirAccess::get_files_at(folder).size() == 1);
	CHECK_FALSE(FileAccess::exists(":memory:"));
	// Windows has no file of that name in any case: SQLite itself says that the database of the check has no file.
	Ref<SQLiteDatabase> memory;
	memory.instantiate();
	REQUIRE(memory->open(":memory:") == OK);
	const TypedArray<Dictionary> files = memory->query("SELECT coalesce(file, '') AS file FROM pragma_database_list WHERE name = 'main';");
	REQUIRE(files.size() == 1);
	CHECK(String(Dictionary(files[0])["file"]).is_empty());
	memory->close();
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: a type stays as written (REQ-16, #1627)") {
	const SQLiteDatabaseDockSchema::TableSpec table = _read_table("CREATE TABLE t (a VARCHAR(50), b DECIMAL(10,2) NOT NULL, c, d unsigned big int, e TEXT enum DEFAULT 'x', f REAL DEFAULT -1.5e-3, g DEFAULT (1 + 2) NOT NULL, h BLOB DEFAULT x'00ff');");
	CHECK_FALSE(table.list_locked);
	REQUIRE(table.columns.size() == 8);
	const char *types[] = { "VARCHAR(50)", "DECIMAL(10,2)", "", "unsigned big int", "TEXT enum", "REAL", "", "BLOB" };
	const char *defaults[] = { "", "", "", "", "'x'", "-1.5e-3", "(1 + 2)", "x'00ff'" };
	for (int i = 0; i < 8; i++) {
		CHECK(table.columns[i].type == types[i]);
		CHECK(table.columns[i].default_sql == defaults[i]);
	}
	CHECK(table.columns[6].not_null);
	const String sql = _build_anew(table);
	CHECK(sql.contains("a VARCHAR(50),"));
	CHECK(sql.contains("b DECIMAL(10,2) NOT NULL,"));
	CHECK(sql.contains("    c,\n"));
}

TEST_CASE("[SQLiteDatabaseDock] New Table: rules the list cannot show survive a new name (REQ-17, #1627)") {
	SQLiteDatabaseDockSchema::TableSpec table = _read_table(R"(CREATE TABLE swords (
		id INTEGER PRIMARY KEY,
		price REAL CONSTRAINT positive CHECK (price >= 0) COLLATE NOCASE, -- in gold
		tax REAL CHECK (tax <= price AND 'price' <> ''),
		total REAL GENERATED ALWAYS AS (price + tax) STORED,
		base INTEGER REFERENCES swords(id) ON DELETE SET NULL ON UPDATE SET DEFAULT DEFERRABLE INITIALLY DEFERRED UNIQUE,
		shop INTEGER,
		CHECK (swords.price < 1000),
		CONSTRAINT fk_shop FOREIGN KEY (shop) REFERENCES shops ON DELETE NO ACTION,
		FOREIGN KEY (price, tax) REFERENCES rates(a, b)
	) STRICT, WITHOUT ROWID;)");
	CHECK_FALSE(table.list_locked);
	REQUIRE(table.columns.size() == 6);
	CHECK(table.options == "STRICT, WITHOUT ROWID");
	CHECK(table.columns[1].extra_sql == "CONSTRAINT positive CHECK (price >= 0) COLLATE NOCASE");
	CHECK(table.columns[3].extra_sql == "GENERATED ALWAYS AS (price + tax) STORED");
	CHECK(table.columns[4].references_extra == "ON DELETE SET NULL ON UPDATE SET DEFAULT DEFERRABLE INITIALLY DEFERRED");
	CHECK(table.columns[4].extra_sql == "UNIQUE");
	CHECK(table.columns[5].references_table == "shops");
	CHECK(table.columns[5].references_column.is_empty());
	CHECK(table.columns[5].references_extra == "CONSTRAINT fk_shop ON DELETE NO ACTION");
	CHECK(table.extra_sql.size() == 2);

	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::rename_column(table, 1, "cost", message) == OK, message);
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::rename_column(table, 0, "sword id", message) == OK, message);
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::rename_table(table, "blades", message) == OK, message);
	CHECK(table.typed_sql.is_empty());
	CHECK(table.name == "blades");
	CHECK(table.columns[1].name == "cost");
	CHECK(table.columns[1].extra_sql == "CONSTRAINT positive CHECK (cost >= 0) COLLATE NOCASE");
	CHECK(table.columns[2].extra_sql == "CHECK (tax <= cost AND 'price' <> '')");
	CHECK(table.columns[4].references_table == "blades");
	CHECK(table.columns[4].references_column == "sword id");
	const String sql = _build_anew(table);
	CHECK(sql.contains("\"sword id\" INTEGER PRIMARY KEY"));
	CHECK(sql.contains("CONSTRAINT fk_shop REFERENCES shops ON DELETE NO ACTION"));
	CHECK(sql.contains("FOREIGN KEY (cost, tax) REFERENCES rates(a, b)"));
	CHECK(sql.contains("cost < 1000"));
	CHECK_FALSE(sql.contains("swords"));
	CHECK(sql.ends_with(") STRICT, WITHOUT ROWID;"));

	// Other changes in the list keep the rules too.
	table = _read_table(SWORDS_SQL);
	table.typed_sql = String();
	table.columns.write[1].type = "REAL";
	table.columns.write[1].not_null = true;
	table.columns.write[1].default_sql = "5";
	CHECK(_build_anew(table).contains("price REAL NOT NULL DEFAULT 5 CHECK (price >= 0)"));

	// A name that is taken changes nothing.
	CHECK(SQLiteDatabaseDockSchema::rename_column(table, 1, "id", message) != OK);
	CHECK(message.contains("duplicate column name"));
	CHECK(table.columns[1].name == "price");

	// The table has no name yet while its columns are edited.
	table.name = String();
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::rename_column(table, 1, "worth", message) == OK, message);
	CHECK(table.name.is_empty());
	CHECK(table.columns[1].extra_sql == "CHECK (worth >= 0)");
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::rename_table(table, "swords", message) == OK, message);
	CHECK(table.name == "swords");

	// A foreign key without a target yet stays one.
	table.columns.write[1].key = SQLiteDatabaseDockSchema::Key::FOREIGN;
	CHECK(SQLiteDatabaseDockSchema::rename_column(table, 1, "cost", message) == OK);
	CHECK(table.columns[1].key == SQLiteDatabaseDockSchema::Key::FOREIGN);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: a statement the list cannot rebuild locks the list and loses nothing (REQ-17, #1627)") {
	const char *locked[] = {
		"CREATE TABLE t (a INTEGER NOT NULL ON CONFLICT IGNORE);",
		"CREATE TABLE t (a INTEGER CONSTRAINT needed NOT NULL);",
		"CREATE TABLE t (a TEXT, b TEXT, PRIMARY KEY (a COLLATE NOCASE, b DESC));",
		"CREATE TABLE t (a INTEGER REFERENCES x(id) REFERENCES y(id));",
		"CREATE TABLE t (a INTEGER DEFAULT 1 DEFAULT 2);",
		"CREATE TABLE t (a INTEGER, FOREIGN KEY (a) REFERENCES x(id) CHECK (a > 0));",
	};
	for (const char *sql : locked) {
		const SQLiteDatabaseDockSchema::TableSpec table = _read_table(sql);
		CHECK_MESSAGE(table.list_locked, sql);
		CHECK(table.columns.size() >= 1);
		CHECK(SQLiteDatabaseDockSchema::build_create_sql(table) == sql);
		SQLiteDatabaseDockSchema::TableSpec renamed = table;
		String message;
		CHECK(SQLiteDatabaseDockSchema::rename_column(renamed, 0, "z", message) != OK);
		CHECK(message == "This table can only be edited in Advanced.");
	}
	const char *open[] = {
		"CREATE TABLE t (a INTEGER, PRIMARY KEY (a AUTOINCREMENT));",
		"CREATE TABLE t (a INTEGER PRIMARY KEY DESC ON CONFLICT REPLACE, b TEXT NULL UNIQUE ON CONFLICT IGNORE);",
		"CREATE TABLE t (a, b, CONSTRAINT pk PRIMARY KEY (a, b) ON CONFLICT REPLACE, UNIQUE (b) CHECK (a <> b));",
		"CREATE TABLE main.\"select\" (\"a\"\"b\" TEXT, `true` TEXT DEFAULT NULL NOT NULL, [c d] TEXT CHECK ([c d] IN ('(', '''', ',')));",
		("CREATE TABLE t (größe REAL CHECK (größe > 0), \"PRIMARY\" TEXT);"),
	};
	// Written by hand from the statements above: a rule that gets lost shows here.
	const char *rebuilt[] = {
		"CREATE TABLE t (\n    a INTEGER PRIMARY KEY AUTOINCREMENT\n);",
		"CREATE TABLE t (\n    a INTEGER PRIMARY KEY DESC ON CONFLICT REPLACE,\n    b TEXT NULL UNIQUE ON CONFLICT IGNORE\n);",
		"CREATE TABLE t (\n    a,\n    b,\n    CONSTRAINT pk PRIMARY KEY (a, b) ON CONFLICT REPLACE,\n    UNIQUE (b) CHECK (a <> b)\n);",
		"CREATE TABLE \"select\" (\n    \"a\"\"b\" TEXT,\n    \"true\" TEXT NOT NULL DEFAULT NULL,\n    \"c d\" TEXT CHECK ([c d] IN ('(', '''', ','))\n);",
		("CREATE TABLE t (\n    größe REAL CHECK (größe > 0),\n    \"PRIMARY\" TEXT\n);"),
	};
	int at = 0;
	for (const char *sql : open) {
		const SQLiteDatabaseDockSchema::TableSpec table = _read_table(String::utf8(sql));
		CHECK_FALSE_MESSAGE(table.list_locked, String::utf8(sql));
		const String anew = _build_anew(table);
		CHECK(anew == String::utf8(rebuilt[at++]));
		CHECK(_build_anew(_read_table(anew)) == anew);
	}
}

TEST_CASE("[SQLiteDatabaseDock] New Table: References offers only columns a foreign key can point to (REQ-5, #2765)") {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	REQUIRE(database->execute(R"(
		CREATE TABLE shops (id INTEGER PRIMARY KEY, code TEXT UNIQUE, city TEXT, tag TEXT, a, b, name TEXT, UNIQUE (a, b));
		CREATE UNIQUE INDEX by_tag ON shops (tag) WHERE tag <> '';
		CREATE UNIQUE INDEX by_city ON shops (lower(city));
		CREATE UNIQUE INDEX by_name ON shops (name COLLATE NOCASE);
		CREATE TABLE heroes (id TEXT PRIMARY KEY, guild TEXT);
		CREATE UNIQUE INDEX by_guild ON heroes (guild);
		CREATE TABLE pairs (a, b, PRIMARY KEY (a, b));
	)") == OK);
	auto names = [](const Vector<SQLiteDatabaseDockSchema::ReferenceTarget> &p_targets) {
		PackedStringArray list;
		for (const SQLiteDatabaseDockSchema::ReferenceTarget &target : p_targets) {
			list.push_back(target.table + "." + target.column + (target.primary ? " primary" : " unique"));
		}
		return String(", ").join(list);
	};
	SQLiteDatabaseDockSchema::TableSpec table = _read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, mark TEXT UNIQUE, shop_id INTEGER);");
	table.typed_sql = String();
	table.columns.write[2].key = SQLiteDatabaseDockSchema::Key::FOREIGN; // Without a target yet.
	CHECK(names(SQLiteDatabaseDockSchema::get_reference_targets(database, table)) == "heroes.id primary, heroes.guild unique, shops.id primary, shops.code unique, swords.id primary, swords.mark unique");
	CHECK(names(SQLiteDatabaseDockSchema::get_reference_targets(Ref<SQLiteDatabase>(), table)) == "swords.id primary, swords.mark unique");
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] New Table: no target is an error, a missing one a warning (REQ-6, REQ-19, #2765)") {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	SQLiteDatabaseDockSchema::TableSpec table = _read_table(SWORDS_SQL);
	String message;
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) == OK);
	CHECK(message == "The database has no table shops yet. Create it before you add rows.");
	CHECK(SQLiteDatabaseDockSchema::check_references(Ref<SQLiteDatabase>(), table, message) == OK);
	CHECK(message.contains("shops"));

	REQUIRE(database->execute("CREATE TABLE Shops (code TEXT);") == OK);
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) == OK);
	CHECK(message.contains("shops"));
	CHECK(message.contains("no column id"));
	REQUIRE(database->execute("ALTER TABLE Shops ADD COLUMN ID INTEGER;") == OK);
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) == OK);
	CHECK_MESSAGE(message.is_empty(), message);

	table.typed_sql = String();
	table.columns.write[2].references_table = "Swords"; // The new table itself.
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) == OK);
	CHECK_MESSAGE(message.is_empty(), message);
	table.columns.write[2].references_table = String();
	CHECK(SQLiteDatabaseDockSchema::check_references(database, table, message) != OK);
	CHECK(message == "Pick what shop_id references.");
	database->close();
}

TEST_CASE("[SQLiteDatabaseDock] New Table: the columns of a class, with and without inherited ones (REQ-7, REQ-9, #1627)") {
	const Ref<Script> any = Object::cast_to<Script>(ClassDB::instantiate("GDScript"));
	if (any.is_null()) {
		return; // Built without GDScript.
	}
	any->get_language()->init();
	// Files, as in the editor: the placeholder of an inner class has no properties.
	const String folder = "user://dock_class_columns";
	DirAccess::make_dir_recursive_absolute(folder);
	const char *sources[][2] = {
		{ "base_item", "extends Resource\n@export_group(\"Stats\")\n@export var id: int\n@export var name: String\n" },
		{ "weapon", "extends \"base_item.gd\"\n@export var weight: float\n" },
		{ "sword", "extends \"weapon.gd\"\nenum Kind { BLADE, AXE }\n@export var shop_id: int\n@export var kind: Kind\n@export var sharp: bool\n@export var pos: Vector2\n" },
		{ "plain", "extends \"sword.gd\"\n" },
		{ "grouped", "extends \"base_item.gd\"\n@export var stats: int\n@export var resource: String\n" },
	};
	HashMap<String, Ref<Script>> scripts;
	for (const char *const(&source)[2] : sources) {
		const Ref<FileAccess> file = FileAccess::open(folder.path_join(source[0]) + ".gd", FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(source[1]);
	}
	for (const char *const(&source)[2] : sources) {
		scripts[source[0]] = ResourceLoader::load(folder.path_join(source[0]) + ".gd");
		REQUIRE_MESSAGE(scripts[source[0]].is_valid(), source[0]);
	}
	const Ref<Script> sword = scripts["sword"];

	auto describe = [](const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns) {
		PackedStringArray list;
		for (const SQLiteDatabaseDockSchema::ColumnSpec &column : p_columns) {
			list.push_back(column.name + " " + column.type + (column.is_primary() ? " key" : "") + (column.not_null ? " not null" : ""));
		}
		list.sort();
		return String(", ").join(list);
	};
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	PackedStringArray left_out;
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns(sword, false, columns, left_out, message) == OK, message);
	CHECK(describe(columns) == "kind TEXT enum, pos.x REAL vector2, pos.y REAL vector2, sharp INTEGER bool, shop_id INTEGER");
	left_out.sort();
	CHECK(String(", ").join(left_out) == "id, name, weight");

	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns(sword, true, columns, left_out, message) == OK, message);
	CHECK(describe(columns) == "id INTEGER key not null, kind TEXT enum, name TEXT, pos.x REAL vector2, pos.y REAL vector2, sharp INTEGER bool, shop_id INTEGER, weight REAL");
	CHECK(left_out.is_empty());

	// The editor has no real instances of a script that is no @tool.
	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	ScriptServer::set_scripting_enabled(false);
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> editor_columns;
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns(sword, true, editor_columns, left_out, message) == OK, message);
	CHECK(describe(editor_columns) == describe(columns));
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns(sword, false, editor_columns, left_out, message) == OK, message);
	ScriptServer::set_scripting_enabled(true);
	Engine::get_singleton()->set_editor_hint(editor_hint);
	CHECK(describe(editor_columns) == "kind TEXT enum, pos.x REAL vector2, pos.y REAL vector2, sharp INTEGER bool, shop_id INTEGER");
	CHECK(left_out.size() == 3);

	// A group of a base class with the name of an own property hides nothing.
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns(scripts["grouped"], false, editor_columns, left_out, message) == OK, message);
	CHECK(describe(editor_columns) == "resource TEXT, stats INTEGER");

	// An object saves into the unchanged table: no error, no added column, no warning.
	SQLiteDatabaseDockSchema::TableSpec table;
	table.name = "swords";
	table.columns = columns;
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	REQUIRE(database->execute(SQLiteDatabaseDockSchema::build_create_sql(table)) == OK);
	Ref<Resource> object;
	object.instantiate();
	object->set_script(sword);
	object->set("id", 7);
	object->set("kind", 1);
	object->set("sharp", true);
	object->set("pos", Vector2(1, 2));
	Array objects;
	objects.push_back(object);
	const Ref<DataResult> saved = SQLiteSerializer::try_serialize_to_table(database, "swords", objects);
	CHECK_MESSAGE(saved->is_ok(), saved->get_error_message());
	CHECK(saved->get_warnings().is_empty());
	CHECK(database->get_column_count("swords") == columns.size());
	const TypedArray<Dictionary> rows = database->query("SELECT * FROM swords;");
	REQUIRE(rows.size() == 1);
	CHECK(Dictionary(rows[0])["kind"] == Variant("axe"));
	CHECK(int64_t(Dictionary(rows[0])["id"]) == 7);
	database->close();

	// A class without own properties is not the same as all of them.
	CHECK(SQLiteDatabaseDockSchema::get_class_columns(scripts["plain"], false, columns, left_out, message) != OK);
	CHECK(message == "plain has no properties of its own.");

	// A native class by its name.
	CHECK_MESSAGE(SQLiteDatabaseDockSchema::get_class_columns("Gradient", true, columns, left_out, message) == OK, message);
	CHECK_FALSE(columns.is_empty());
	ERR_PRINT_OFF;
	CHECK(SQLiteDatabaseDockSchema::get_class_columns("NoSuchClass", true, columns, left_out, message) != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(message.is_empty());
	for (const char *const(&source)[2] : sources) {
		DirAccess::remove_absolute(folder.path_join(source[0]) + ".gd");
	}
	DirAccess::remove_absolute(folder);
}

// ---- The control with Column List and Advanced (#1630) ----

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: every change in the list is in the SQL after switching (REQ-10, #1630)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, price REAL, shop_id INTEGER, old TEXT);"));
	editor->set_table_name("blades");
	CHECK(editor->rename_column(1, "cost"));
	CHECK(editor->set_column_type(1, "NUMERIC"));
	CHECK(editor->set_column_default(1, "5"));
	CHECK(editor->set_column_not_null(1, true));
	CHECK(editor->set_column_key(2, Key::FOREIGN));
	CHECK(editor->get_problem() == "Pick what shop_id references.");
	CHECK(editor->set_column_reference(2, "shops", "id"));
	CHECK(editor->remove_column(3));
	CHECK(editor->append_column("note"));
	CHECK_MESSAGE(editor->get_problem().is_empty(), editor->get_problem());

	CHECK(editor->set_advanced_open(true));
	CHECK(editor->is_advanced_open());
	CHECK(editor->get_sql() == R"(CREATE TABLE blades (
    id INTEGER PRIMARY KEY,
    cost NUMERIC NOT NULL DEFAULT 5,
    shop_id INTEGER REFERENCES shops(id),
    note TEXT
);)");
	memdelete(editor);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: every change in the SQL is in the list after switching (REQ-11, #1630)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY);"));
	REQUIRE(editor->set_advanced_open(true));
	editor->set_sql(String(SWORDS_SQL).replace("TABLE swords", "TABLE blades"));
	CHECK(editor->get_table().name == "blades"); // The window shows the name while Advanced is open.
	CHECK(editor->set_advanced_open(false));
	SQLiteDatabaseDockSchema::TableSpec table = editor->get_table();
	CHECK(table.name == "blades");
	REQUIRE(table.columns.size() == 3);
	CHECK(table.columns[1].type == "DECIMAL(10, 2)");
	CHECK(table.columns[2].references_table == "shops");
	CHECK(table.extra_sql.size() == 1);
	memdelete(editor);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: switching without a change keeps the text and the list (REQ-12, #1630)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE a (id INTEGER PRIMARY KEY);"));
	REQUIRE(editor->set_advanced_open(true));
	const String typed = "create table  b (id integer, -- the shop\n\tshop_id int);";
	editor->set_sql(typed);
	CHECK(editor->set_advanced_open(false));
	CHECK(editor->set_advanced_open(true));
	CHECK(editor->get_sql() == typed);
	CHECK(editor->set_advanced_open(false));

	// A foreign key without a target is not in the SQL, and still in the list.
	CHECK(editor->set_column_key(1, Key::FOREIGN));
	CHECK(editor->set_advanced_open(true));
	CHECK(editor->get_problem() == "Pick what shop_id references.");
	CHECK(editor->set_advanced_open(false));
	CHECK(editor->get_table().columns[1].key == Key::FOREIGN);
	memdelete(editor);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: an error keeps Advanced open with its text (REQ-13, #1630)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY);"));
	REQUIRE(editor->set_advanced_open(true));
	const String typed = "CREATE TABLE swords (\n    id INTEGER PRIMARY KEY,\n    kind ENUM('blade', 'axe')\n);";
	editor->set_sql(typed);
	CHECK(editor->get_problem() == "near \"'blade'\": syntax error. SQLite has no ENUM type, use TEXT.");
	CHECK_FALSE(editor->set_advanced_open(false));
	CHECK(editor->is_advanced_open());
	CHECK(editor->get_sql() == typed);
	editor->set_sql("CREATE TABLE swords (id INTEGER PRIMARY KEY, kind TEXT);");
	CHECK(editor->get_problem().is_empty());
	CHECK(editor->set_advanced_open(false));
	CHECK(editor->get_table().columns.size() == 2);
	memdelete(editor);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: the list refuses what SQLite refuses and keeps the rules (REQ-17, #1630)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY AUTOINCREMENT, price REAL CHECK (price > cost), cost REAL, name TEXT CHECK (name <> 'cost'));"));
	CHECK_FALSE(editor->append_column("Price"));
	CHECK_FALSE(editor->rename_column(1, "cost"));
	CHECK_FALSE(editor->rename_column(1, " "));
	CHECK_FALSE(editor->set_column_type(0, "TEXT")); // AUTOINCREMENT needs an INTEGER.
	CHECK(editor->get_table().columns.size() == 4);
	CHECK(editor->get_table().columns[1].name == "price");
	CHECK(editor->get_problem().is_empty());

	CHECK(editor->get_rules_naming(2) == PackedStringArray({ "CHECK (price > cost)" })); // The rule of `price`, not the text in the rule of `name`.
	CHECK(editor->get_rules_naming(1).is_empty()); // Only its own rule names it.
	CHECK(editor->get_rules_naming(3).is_empty());
	CHECK(editor->rename_column(2, "worth"));
	CHECK(editor->get_table().columns[1].extra_sql == "CHECK (price > worth)");
	CHECK(editor->set_column_key(0, Key::NONE)); // AUTOINCREMENT goes with the key.
	CHECK(editor->get_table().columns[0].key_extra.is_empty());

	// Without a name for the table the list works as well.
	editor->set_table_name("");
	CHECK(editor->rename_column(2, "cost"));
	CHECK(editor->get_table().name.is_empty());
	CHECK(editor->get_problem().is_empty());
	memdelete(editor);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: the trash button refuses a column a rule still names and shows the rule (REQ-17, #2800)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	auto shows = [editor](const String &p_text) {
		const TypedArray<Node> labels = editor->find_children("*", "Label", true, false);
		for (int i = 0; i < labels.size(); i++) {
			const Label *label = Object::cast_to<Label>(labels[i]);
			if (label && label->get_text().contains(p_text)) {
				return true;
			}
		}
		return false;
	};
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, price REAL CHECK (price > cost), cost REAL, shop_id INTEGER, note TEXT, UNIQUE (cost, shop_id));"));
	CHECK_FALSE(editor->remove_column(2));
	CHECK(editor->get_table().columns.size() == 5);
	CHECK(shows("CHECK (price > cost)"));
	CHECK(shows("UNIQUE (cost, shop_id)"));
	CHECK(editor->get_problem().is_empty()); // The table itself is still fine.

	CHECK_FALSE(editor->remove_column(3));
	CHECK_FALSE(shows("CHECK (price > cost)"));
	CHECK(shows("UNIQUE (cost, shop_id)"));

	// A column no other rule names goes, and the message with it.
	CHECK(editor->remove_column(4));
	CHECK_FALSE(shows("UNIQUE (cost, shop_id). Change"));
	CHECK(editor->remove_column(1));
	CHECK_FALSE(editor->remove_column(1)); // The table rule still names `cost`.
	CHECK(editor->get_table().extra_sql.size() == 1);
	CHECK(editor->get_table().columns.size() == 3);
	memdelete(editor);
}

// ---- The findings of the second look (#2840) ----

// The columns SQLite makes from the statement of the table, as `id, kind`.
static String _get_made_columns(const SQLiteDatabaseDockSchema::TableSpec &p_table) {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(":memory:") == OK);
	REQUIRE(database->execute(SQLiteDatabaseDockSchema::build_create_sql(p_table)) == OK);
	PackedStringArray names;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : SQLiteDatabaseDockSchema::get_columns(database, p_table.name)) {
		names.push_back(column.name);
	}
	database->close();
	return String(", ").join(names);
}

static bool _shows_label(const Node *p_root, const String &p_text) {
	const TypedArray<Node> labels = p_root->find_children("*", "Label", true, false);
	for (int i = 0; i < labels.size(); i++) {
		const Label *label = Object::cast_to<Label>(labels[i]);
		if (label && label->get_text().contains(p_text)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[SQLiteDatabaseDock] New Table: a default value is one text or one closed pair of brackets, else plain text (REQ-10, #2840)") {
	const char *kept[] = { "'blade'", "'it''s'", "''", "''''", "(1 + 2)", "((1) + (2))", "(')')", "('a' || 'b')" };
	for (const char *text : kept) {
		CHECK(SQLiteDatabaseDockSchema::default_text_to_sql(text) == text);
	}
	const char *quoted[][2] = {
		{ "'blade', 'axe'", "'''blade'', ''axe'''" },
		{ "'a' CHECK (kind <> 'b')", "'''a'' CHECK (kind <> ''b'')'" },
		{ "(1), stock INTEGER DEFAULT (2)", "'(1), stock INTEGER DEFAULT (2)'" },
		{ "(1) -- )", "'(1) -- )'" },
		{ "'a''", "'''a'''''" },
		{ "'", "''''" },
		{ "(1", "'(1'" },
	};
	for (const char *const(&entry)[2] : quoted) {
		CHECK(SQLiteDatabaseDockSchema::default_text_to_sql(entry[0]) == entry[1]);
	}
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: the SQL makes exactly the columns of the list (REQ-10, #2840)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, kind TEXT, price REAL);"));
	for (const char *text : { "'blade', 'axe'", "(1), stock INTEGER DEFAULT (2)" }) {
		CHECK(editor->set_column_default(1, text));
		CHECK(editor->get_problem().is_empty());
		CHECK(_get_made_columns(editor->get_table()) == "id, kind, price");
	}

	// A table whose SQL has other columns than its list cannot be created, wherever the text comes from.
	SQLiteDatabaseDockSchema::TableSpec hidden = _read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, kind TEXT, price REAL);");
	hidden.typed_sql = String();
	hidden.columns.write[1].default_sql = "'blade', axe TEXT";
	editor->set_table(hidden);
	CHECK(editor->get_problem() == "The SQL has other columns than the list.");
	memdelete(editor);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: what SQLite reads behind the statement is refused before it runs (REQ-14, #2840)") {
	// The end of `/*`, a no-break space and a vertical tab are no comment and no white space for SQLite.
	const String refused[] = { "CREATE TABLE a (id); /*", String("CREATE TABLE a (id);") + String::chr(0xa0), "CREATE TABLE a (id);\v" };
	for (const String &sql : refused) {
		SQLiteDatabaseDockSchema::TableSpec table;
		String message;
		CHECK_MESSAGE(SQLiteDatabaseDockSchema::read_create_sql(sql, table, message) != OK, sql);
		CHECK_MESSAGE(message.begins_with("Only one CREATE TABLE statement is allowed here."), message);
	}
	// What is accepted runs as a whole, as Create Table does it.
	for (const char *sql : { "CREATE TABLE a (id); /* x", "CREATE TABLE a (id); /**/", "CREATE TABLE a (id);\f\r\n--" }) {
		CHECK(_get_made_columns(_read_table(sql)) == "id");
	}
}

TEST_CASE("[SQLiteDatabaseDock] New Table: a key behind another rule without a comma locks the list (REQ-11, #2840)") {
	const char *locked[] = {
		"CREATE TABLE t (a, b, UNIQUE (a) PRIMARY KEY (b));",
		"CREATE TABLE t (a, b, UNIQUE (a) CONSTRAINT pk PRIMARY KEY (b));",
		"CREATE TABLE t (a, c, CHECK (a > 0) FOREIGN KEY (c) REFERENCES x(id));",
		"CREATE TABLE t (a, b, FOREIGN KEY (a, b) REFERENCES x(c, d) PRIMARY KEY (a));",
	};
	for (const char *sql : locked) {
		const SQLiteDatabaseDockSchema::TableSpec table = _read_table(sql);
		CHECK_MESSAGE(table.list_locked, sql);
		CHECK(SQLiteDatabaseDockSchema::build_create_sql(table) == sql);
	}
	CHECK_FALSE(_read_table("CREATE TABLE t (a, b, UNIQUE (a) CHECK (b > 0));").list_locked);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: the name and ON CONFLICT of a key outlive its first column (REQ-17, #2840)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	const char *sql = "CREATE TABLE t (a INTEGER, b TEXT, c TEXT, CONSTRAINT pk PRIMARY KEY (b, a, c) ON CONFLICT REPLACE);";
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table(sql));
	CHECK(editor->set_column_key(1, Key::NONE));
	CHECK(_build_anew(editor->get_table()).contains("CONSTRAINT pk PRIMARY KEY (a, c) ON CONFLICT REPLACE"));
	CHECK(editor->remove_column(0));
	CHECK(_build_anew(editor->get_table()).contains("c TEXT CONSTRAINT pk PRIMARY KEY ON CONFLICT REPLACE"));

	editor->set_table(_read_table(sql));
	CHECK(editor->remove_column(1));
	CHECK(_build_anew(editor->get_table()).contains("CONSTRAINT pk PRIMARY KEY (a, c) ON CONFLICT REPLACE"));

	// AUTOINCREMENT belongs to its column: the other one is a TEXT.
	editor->set_table(_read_table("CREATE TABLE t (id INTEGER CONSTRAINT pk PRIMARY KEY AUTOINCREMENT, part TEXT);"));
	CHECK(editor->set_column_key(1, Key::PRIMARY));
	CHECK(editor->set_column_key(0, Key::NONE));
	CHECK(_build_anew(editor->get_table()).contains("part TEXT CONSTRAINT pk PRIMARY KEY NOT NULL"));
	memdelete(editor);
}

TEST_CASE("[SQLiteDatabaseDock] New Table: the mark names only rules of the statement (REQ-18, #2840)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	SQLiteDatabaseDockSchema::TableSpec table = _read_table("CREATE TABLE t (id INTEGER CONSTRAINT pk PRIMARY KEY AUTOINCREMENT CHECK (id > 0), part INTEGER, shop INTEGER REFERENCES shops(id) ON DELETE CASCADE);");
	CHECK(SQLiteDatabaseDockSchema::get_hidden_rules(table, 0) == PackedStringArray({ "CONSTRAINT pk AUTOINCREMENT", "CHECK (id > 0)" }));
	CHECK(SQLiteDatabaseDockSchema::get_hidden_rules(table, 1).is_empty());
	CHECK(SQLiteDatabaseDockSchema::get_hidden_rules(table, 2) == PackedStringArray({ "ON DELETE CASCADE" }));
	SQLiteDatabaseDockSchema::set_key(table.columns, 1, Key::PRIMARY);
	CHECK_FALSE(_build_anew(table).contains("AUTOINCREMENT"));
	CHECK(SQLiteDatabaseDockSchema::get_hidden_rules(table, 0) == PackedStringArray({ "CONSTRAINT pk", "CHECK (id > 0)" }));
}

TEST_CASE("[SQLiteDatabaseDock] New Table: key_order is the place in the key, 0 is not in it (DATAMODEL #1623, #2840)") {
	using Key = SQLiteDatabaseDockSchema::Key;
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns = _read_table("CREATE TABLE t (a, b, c, PRIMARY KEY (b, a));").columns;
	SQLiteDatabaseDockSchema::set_key(columns, 2, Key::PRIMARY_FOREIGN);
	CHECK(columns[0].key_order == 2);
	CHECK(columns[1].key_order == 1);
	CHECK(columns[2].key_order == 3);
	SQLiteDatabaseDockSchema::set_key(columns, 2, Key::PRIMARY); // Still in the key, at its place.
	CHECK(columns[2].key_order == 3);
	SQLiteDatabaseDockSchema::set_key(columns, 1, Key::FOREIGN);
	CHECK(columns[0].key_order == 1);
	CHECK(columns[1].key_order == 0);
	CHECK(columns[2].key_order == 2);

	Ref<DataLayout> layout = DataLayout::create_from_record(Dictionary({ { "id", 1 }, { "name", "Dawn" } }));
	columns = SQLiteNewTableDialog::columns_from_layout(layout);
	REQUIRE(columns.size() == 2);
	CHECK(columns[0].key_order == 1);
	CHECK(columns[1].key_order == 0);
}

TEST_CASE("[SceneTree][SQLiteDatabaseDock] New Table: a statement that replaces the table of a class takes its hint away (REQ-8, #2840)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY);"));
	editor->set_left_out_names({ "name" }, "Sword");
	CHECK(_shows_label(editor, "Left out: name."));
	REQUIRE(editor->set_advanced_open(true));
	CHECK(editor->set_advanced_open(false));
	CHECK(_shows_label(editor, "Left out: name.")); // Nothing typed: still the table of the class.
	REQUIRE(editor->set_advanced_open(true));
	editor->set_sql("CREATE TABLE shops (code TEXT);");
	CHECK(editor->set_advanced_open(false));
	CHECK_FALSE(_shows_label(editor, "Left out"));
	memdelete(editor);
}

TEST_CASE("[SceneTree][Editor][SQLiteDatabaseDock] New Table: a rule and a message keep the window at its planned height (REQ-20, #2965)") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_default_font_size(14); // As in the editor.
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	// The window is 464 high, 177 of it are its fields and buttons.
	const int planned = 287;
	const String long_name = String("a_long_name_").repeat(40);
	const char *sql = "CREATE TABLE swords (id INTEGER PRIMARY KEY, price REAL, CHECK (%s));";
	for (const String &rule : { String("price < 100"), "price <> '" + long_name + "'" }) {
		editor->set_table(_read_table(vformat(sql, rule)));
		CHECK_FALSE(editor->remove_column(1));
		CHECK(_shows_label(editor, "A rule still names the column price"));
		CHECK_MESSAGE(editor->get_combined_minimum_size().height <= planned, "Before the layout: ", editor->get_combined_minimum_size().height);
		SceneTree::get_singleton()->process(0);
		CHECK(_shows_label(editor, "Table rules: CHECK (price"));
		CHECK_MESSAGE(editor->get_combined_minimum_size().height <= planned, "After the layout: ", editor->get_combined_minimum_size().height);
	}
	memdelete(editor);
}

TEST_CASE("[SceneTree][Editor][SQLiteDatabaseDock] New Table: the texts of Data Type and Key end before their arrow (REQ-3, #2965)") {
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_table(_read_table("CREATE TABLE swords (id CHARACTER VARYING(255) PRIMARY KEY REFERENCES shops(id));"));
	SceneTree::get_singleton()->process(0);
	const Tree *tree = Object::cast_to<Tree>(editor->find_children("*", "Tree", true, false)[0]);
	REQUIRE(tree);
	const TreeItem *item = tree->get_root()->get_first_child();
	CHECK(item->get_text(2) == "CHARACTER VARYING(255)");
	CHECK(item->get_text(5) == "Primary + Foreign Key");
	for (const int column : { 2, 5 }) {
		const int text = tree->get_theme_font(SNAME("font"))->get_string_size(item->get_text(column), HORIZONTAL_ALIGNMENT_LEFT, -1, tree->get_theme_font_size(SNAME("font_size"))).width;
		CHECK(tree->get_column_minimum_width(column) >= text + tree->get_theme_icon(SNAME("select_arrow"))->get_width());
	}
	memdelete(editor);
}

TEST_CASE("[SceneTree][Editor][SQLiteDatabaseDock] New Table: the row for a new column shows its whole text beside a rule (#3021)") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_default_font_size(14); // The font size and the margins of the list in the editor.
	theme->set_type_variation("FileDataColumnTree", "Tree"); // Without it the list does not read the margins below.
	theme->set_constant("h_separation", "FileDataColumnTree", 7);
	theme->set_constant("inner_item_margin_left", "FileDataColumnTree", 10);
	theme->set_constant("inner_item_margin_right", "FileDataColumnTree", 10);
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	editor->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_size(Size2(600, 300)); // Narrower than the columns: Column Name has its smallest width.
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, price DECIMAL(10, 2) CHECK (price >= 0));"));
	SceneTree::get_singleton()->process(0);
	const Tree *tree = Object::cast_to<Tree>(editor->find_children("*", "Tree", true, false)[0]);
	REQUIRE(tree);
	REQUIRE(tree->get_root()->get_child_count() == 3);
	CHECK(tree->get_root()->get_child(1)->get_button_count(1) == 1); // The mark of the rule.
	TreeItem *item = tree->get_root()->get_child(2);
	REQUIRE(item->get_text(1) == "new column...");

	int needed = Math::ceil(tree->get_theme_font(SNAME("font"))->get_string_size(item->get_text(1), HORIZONTAL_ALIGNMENT_LEFT, -1, tree->get_theme_font_size(SNAME("font_size"))).width);
	for (const char *margin : { "h_separation", "inner_item_margin_left", "inner_item_margin_right" }) {
		needed += tree->get_theme_constant(margin);
	}
	int room = tree->get_column_width(1);
	CHECK_MESSAGE(room < needed, "The columns keep their width, the text needs more than Column Name has.");
	// The cell goes on over the free cells behind it, as the tree draws it.
	for (int i = 2; item->get_expand_right(1) && i < tree->get_columns() && !item->is_editable(i) && item->get_cell_mode(i) == TreeItem::CELL_MODE_STRING && item->get_text(i).is_empty(); i++) {
		room += tree->get_column_width(i);
	}
	CHECK(room >= needed);
	memdelete(editor);
}

TEST_CASE("[SceneTree][Editor][SQLiteDatabaseDock] New Table: a menu opens directly below its cell and inside the list, with the mouse and with the keys (REQ-3, #3026)") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_root_size = root->get_size();
	root->set_size(Size2i(1000, 600));
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	root->add_child(editor);
	editor->set_size(Size2(800, 300));
	editor->set_table(_read_table("CREATE TABLE swords (id INTEGER PRIMARY KEY, shop_id INTEGER REFERENCES shops(id), price REAL);"));
	SceneTree::get_singleton()->process(0);
	Tree *tree = Object::cast_to<Tree>(editor->find_children("*", "Tree", true, false)[0]);
	REQUIRE(tree);
	TreeItem *item = tree->get_root()->get_child(1);
	REQUIRE(item->get_text(1) == "shop_id");
	Window *menu = nullptr;
	Window *references = nullptr;
	for (int i = 0; i < editor->get_child_count(); i++) {
		menu = menu ? menu : Object::cast_to<PopupMenu>(editor->get_child(i));
		references = references ? references : Object::cast_to<PopupPanel>(editor->get_child(i));
	}
	REQUIRE(menu);
	REQUIRE(references);
	for (const int column : { 2, 5, 6 }) { // Data Type, Key, References.
		Window *popup = column == 6 ? references : menu;
		// The upper left corner of the same cell in the next row.
		const Rect2 next_cell = tree->get_item_rect(item->get_next(), column);
		const Vector2i below = tree->get_screen_position() + next_cell.position;
		for (const bool mouse : { true, false }) {
			CAPTURE(column);
			CAPTURE(mouse);
			if (mouse) {
				const Point2 center = tree->get_global_position() + tree->get_item_rect(item, column).get_center();
				SEND_GUI_MOUSE_BUTTON_EVENT(center, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
				SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(center, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
			} else {
				item->select(column);
				tree->edit_selected();
			}
			REQUIRE(popup->is_visible());
			if (column == 6) {
				// Wider than its cell: the right edges are the same, the list does not leave the column list.
				const int right = popup->get_position().x + popup->get_size().width;
				CHECK(popup->get_size().width > next_cell.size.width);
				CHECK(right <= int(tree->get_screen_position().x + tree->get_size().width));
				CHECK(popup->get_position() == Vector2i(below.x + int(next_cell.size.width) - popup->get_size().width, below.y));
			} else {
				CHECK(popup->get_position() == below);
			}
			popup->hide();
			SceneTree::get_singleton()->process(0);
		}
	}
	memdelete(editor);
	root->set_size(old_root_size);
}

TEST_CASE("[SceneTree][Editor][SQLiteDatabaseDock] New Table: the list of References keeps no space for a scroll bar, a long name keeps its width (REQ-5, #3026)") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_root_size = root->get_size();
	root->set_size(Size2i(1000, 600));
	SQLiteTableEditor *editor = memnew(SQLiteTableEditor);
	root->add_child(editor);
	editor->set_size(Size2(800, 300));
	Tree *tree = Object::cast_to<Tree>(editor->find_children("*", "Tree", true, false)[0]);
	REQUIRE(tree);
	Window *popup = nullptr;
	for (int i = 0; i < editor->get_child_count(); i++) {
		popup = popup ? popup : Object::cast_to<PopupPanel>(editor->get_child(i));
	}
	REQUIRE(popup);
	Tree *list = Object::cast_to<Tree>(popup->get_child(0, false));
	REQUIRE(list);
	int bar_height = 0;
	for (int i = 0; i < list->get_child_count(true); i++) {
		const HScrollBar *bar = Object::cast_to<HScrollBar>(list->get_child(i, true));
		bar_height = bar ? int(bar->get_combined_minimum_size().height) : bar_height;
	}
	REQUIRE(bar_height > 0);

	int width = 0;
	for (const String &name : { String("swords"), String("a_long_name_").repeat(40) }) {
		editor->set_table(_read_table(vformat("CREATE TABLE %s (id INTEGER PRIMARY KEY, shop_id INTEGER REFERENCES shops(id));", name)));
		SceneTree::get_singleton()->process(0);
		tree->get_root()->get_child(1)->select(6);
		tree->edit_selected();
		REQUIRE(popup->is_visible());
		REQUIRE(list->get_root()->get_child_count() == 1);
		TreeItem *target = list->get_root()->get_child(0);
		CHECK(target->get_text(0) == name + ".id"); // Whole, also in its tooltip: only the drawn text is cut.
		const Rect2 row = list->get_item_rect(target);
		const int above = list->get_position().y + row.position.y;
		const int below = popup->get_size().height - list->get_position().y - row.get_end().y;
		CHECK_MESSAGE(below - above < bar_height, "Above the first target: ", above, ", below the last: ", below);
		width = width == 0 ? popup->get_size().width : width;
		CHECK(popup->get_size().width == width);
		CHECK(popup->get_position().x + popup->get_size().width <= int(tree->get_screen_position().x + tree->get_size().width));
		popup->hide();
		SceneTree::get_singleton()->process(0);
	}
	memdelete(editor);
	root->set_size(old_root_size);
}

} // namespace TestSQLiteDatabaseDock

#endif // TOOLS_ENABLED
