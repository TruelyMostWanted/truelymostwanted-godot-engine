/**************************************************************************/
/*  test_sqlite_transfer_dialogs.h                                        */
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

#include "../editor/data_create_table_dialog.h"
#include "../editor/data_insert_into_table_dialog.h"
#include "../editor/data_save_in_sqlite_database_dialog.h"
#include "../sqlite_database.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "scene/main/node.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The write decisions of the Save In SQLite Database dialogs (#868): create and insert, key handling, missing columns, collect and read-only.
namespace TestSQLiteTransferDialogs {

static String _fresh_path(const String &p_name) {
	const String path = TestUtils::get_temp_path(p_name);
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	return path;
}

static Ref<SQLiteDatabase> _open(const String &p_path, SQLiteDatabase::OpenMode p_mode) {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	REQUIRE(database->open(p_path, p_mode) == OK);
	return database;
}

static int64_t _count(const Ref<SQLiteDatabase> &p_db, const String &p_table) {
	const TypedArray<Dictionary> result = p_db->query("SELECT COUNT(*) AS n FROM \"" + p_table + "\"");
	return result.is_empty() ? -1 : int64_t(Dictionary(result[0]).get("n", -1));
}

static Dictionary _row(const Dictionary &p_values) {
	return p_values;
}

TEST_CASE("[Editor][DataCreateTableDialog] Create and Insert into an existing table writes nothing (#869 Q2)") {
	const String path = _fresh_path("transfer_q2.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE t (id INTEGER);") == OK);
	REQUIRE(db->execute("INSERT INTO t (id) VALUES (1), (2);") == OK);
	Array rows;
	rows.push_back(_row({ { "id", 5 } }));
	const PackedStringArray definitions = { "\"id\" INTEGER" };
	const PackedStringArray names = { "id" };
	const PackedStringArray entries = { "id" };
	int inserted = -1;
	String message;
	CHECK(DataCreateTableDialog::create_and_insert(db, "t", definitions, names, entries, rows, inserted, message) == ERR_ALREADY_EXISTS);
	CHECK(inserted == 0);
	CHECK(message.contains("exists already"));
	CHECK(_count(db, "t") == 2);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataInsertIntoTableDialog] Tables without all entry columns give the missing ones (#869 Q3)") {
	const PackedStringArray entries = { "id", "name", "mail" };
	const PackedStringArray lacking = { "id", "name" };
	const PackedStringArray complete = { "id", "name", "mail", "note" };
	const PackedStringArray missing = DataInsertIntoTableDialog::get_missing_columns(lacking, entries);
	REQUIRE(missing.size() == 1);
	CHECK(missing[0] == "mail");
	CHECK(DataInsertIntoTableDialog::get_missing_columns(complete, entries).is_empty());
	CHECK(DataInsertIntoTableDialog::get_missing_columns(PackedStringArray(), entries).size() == 3);
}

TEST_CASE("[Editor][DataInsertIntoTableDialog] An existing key is skipped and reported, or replaced (#869 Q4)") {
	const String path = _fresh_path("transfer_q4.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE k (id INTEGER PRIMARY KEY, v TEXT);") == OK);
	REQUIRE(db->execute("INSERT INTO k (id, v) VALUES (1, 'old'), (2, 'keep');") == OK);
	Array rows;
	rows.push_back(_row({ { "id", 1 }, { "v", "new" } }));
	rows.push_back(_row({ { "id", 3 }, { "v", "add" } }));
	const PackedStringArray columns = { "id", "v" };
	int inserted = -1;
	int skipped = -1;
	PackedStringArray skipped_keys;
	String message;

	CHECK(DataInsertIntoTableDialog::insert_rows(db, "k", "id", columns, rows, false, inserted, skipped, skipped_keys, message) == OK);
	CHECK(inserted == 1);
	CHECK(skipped == 1);
	REQUIRE(skipped_keys.size() == 1);
	CHECK(skipped_keys[0] == "1");
	CHECK(String(Dictionary(db->query("SELECT v FROM k WHERE id = 1")[0]).get("v", "")) == "old");
	CHECK(_count(db, "k") == 3);

	CHECK(DataInsertIntoTableDialog::insert_rows(db, "k", "id", columns, rows, true, inserted, skipped, skipped_keys, message) == OK);
	CHECK(inserted == 2);
	CHECK(skipped == 0);
	CHECK(String(Dictionary(db->query("SELECT v FROM k WHERE id = 1")[0]).get("v", "")) == "new");
	CHECK(_count(db, "k") == 3);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataCreateTableDialog] A Dictionary becomes columns and rows of the new table (#869 Q6)") {
	Dictionary dictionary;
	dictionary["a"] = 1;
	dictionary["b"] = "x";
	String key;
	Array rows;
	PackedStringArray columns;
	String message;
	REQUIRE(DataSaveInSQLiteDatabaseDialog::collect_rows(dictionary, key, rows, columns, message));
	REQUIRE(rows.size() == 1);
	CHECK(columns.has("a"));
	CHECK(columns.has("b"));

	const String path = _fresh_path("transfer_q6_dict.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	const PackedStringArray definitions = { "\"a\" INTEGER", "\"b\" TEXT" };
	int inserted = -1;
	CHECK(DataCreateTableDialog::create_and_insert(db, "d", definitions, columns, columns, rows, inserted, message) == OK);
	CHECK(inserted == 1);
	CHECK(_count(db, "d") == 1);
	CHECK(String(Dictionary(db->query("SELECT b FROM d")[0]).get("b", "")) == "x");
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}
// A plain Resource and Node map to one row; the mapper keeps no property of them here, so no column is asserted (see the report).
TEST_CASE("[Editor][DataSaveInSQLiteDatabaseDialog] A Resource and a Node collect to one row (#869 Q6)") {
	Ref<Resource> resource;
	resource.instantiate();
	String key;
	Array rows;
	PackedStringArray columns;
	String message;
	REQUIRE(DataSaveInSQLiteDatabaseDialog::collect_rows(resource, key, rows, columns, message));
	CHECK(rows.size() == 1);

	Node *node = memnew(Node);
	const bool collected = DataSaveInSQLiteDatabaseDialog::collect_rows(node, key, rows, columns, message);
	memdelete(node);
	REQUIRE(collected);
	CHECK(rows.size() == 1);
}

TEST_CASE("[Editor][DataInsertIntoTableDialog] A read-only database gives an error and no rows (#869 Q7)") {
	const String path = _fresh_path("transfer_q7_ro.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT);") == OK);
	REQUIRE(db->execute("INSERT INTO t (id, v) VALUES (1, 'a');") == OK);
	db->close();
	db.unref();

	Ref<SQLiteDatabase> readonly = _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	Array rows;
	rows.push_back(_row({ { "id", 2 }, { "v", "b" } }));
	rows.push_back(_row({ { "id", 3 }, { "v", "c" } }));
	int inserted = -1;
	int skipped = -1;
	PackedStringArray skipped_keys;
	String message;
	CHECK(DataInsertIntoTableDialog::insert_rows(readonly, "t", "id", { "id", "v" }, rows, false, inserted, skipped, skipped_keys, message) != OK);
	CHECK_FALSE(message.is_empty());
	readonly->close();
	readonly.unref();

	db = _open(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	CHECK(_count(db, "t") == 1);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataInsertIntoTableDialog] A failing row rolls back the rows before it (#869 Q7)") {
	const String path = _fresh_path("transfer_q7_partial.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT NOT NULL);") == OK);
	REQUIRE(db->execute("INSERT INTO t (id, v) VALUES (1, 'a');") == OK);
	Array rows;
	rows.push_back(_row({ { "id", 2 }, { "v", "b" } }));
	rows.push_back(_row({ { "id", 3 } }));
	int inserted = -1;
	int skipped = -1;
	PackedStringArray skipped_keys;
	String message;
	CHECK(DataInsertIntoTableDialog::insert_rows(db, "t", "id", { "id", "v" }, rows, false, inserted, skipped, skipped_keys, message) != OK);
	CHECK(inserted == 0);
	CHECK(_count(db, "t") == 1);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

} // namespace TestSQLiteTransferDialogs

#endif // TOOLS_ENABLED
