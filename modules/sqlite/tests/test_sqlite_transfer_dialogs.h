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
#include "core/object/class_db.h"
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

// A registered Resource and Node with stored properties, as a game declares them (#869 Q6).
class SQLiteTransferTestItem : public Resource {
	GDCLASS(SQLiteTransferTestItem, Resource);
	String item_name;
	int hp = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &SQLiteTransferTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &SQLiteTransferTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &SQLiteTransferTestItem::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &SQLiteTransferTestItem::get_hp);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_hp(int p_value) { hp = p_value; }
	int get_hp() const { return hp; }
};

class SQLiteTransferTestUnit : public Node {
	GDCLASS(SQLiteTransferTestUnit, Node);
	int level = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_level", "value"), &SQLiteTransferTestUnit::set_level);
		ClassDB::bind_method(D_METHOD("get_level"), &SQLiteTransferTestUnit::get_level);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "level"), "set_level", "get_level");
	}

public:
	void set_level(int p_value) { level = p_value; }
	int get_level() const { return level; }
};

static void _register_transfer_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(SQLiteTransferTestItem);
		GDREGISTER_CLASS(SQLiteTransferTestUnit);
		registered = true;
	}
}

// A table with these columns; without types they have none.
static SQLiteDatabaseDockSchema::TableSpec _make_table(const String &p_name, const PackedStringArray &p_columns, const PackedStringArray &p_types = PackedStringArray()) {
	SQLiteDatabaseDockSchema::TableSpec table;
	table.name = p_name;
	for (int i = 0; i < p_columns.size(); i++) {
		SQLiteDatabaseDockSchema::ColumnSpec column;
		column.name = p_columns[i];
		column.type = i < p_types.size() ? p_types[i] : String();
		table.columns.push_back(column);
	}
	return table;
}

// Collects `p_value`, creates the table `p_table` with the collected columns (no declared types) and inserts the rows.
static Ref<SQLiteDatabase> _create_from(const String &p_path, const String &p_table, const Variant &p_value, PackedStringArray &r_columns) {
	String key;
	Array rows;
	String message;
	REQUIRE_MESSAGE(DataSaveInSQLiteDatabaseDialog::collect_rows(p_value, key, rows, r_columns, message), message);
	REQUIRE(rows.size() == 1);
	const SQLiteDatabaseDockSchema::TableSpec table = _make_table(p_table, r_columns);
	Ref<SQLiteDatabase> db = _open(p_path, SQLiteDatabase::OPEN_MODE_CREATE);
	int inserted = -1;
	CHECK_MESSAGE(DataCreateTableDialog::create_and_insert(db, table, r_columns, rows, inserted, message) == OK, message);
	CHECK(inserted == 1);
	return db;
}

TEST_CASE("[Editor][DataCreateTableDialog] Create and Insert into an existing table writes nothing (#869 Q2)") {
	const String path = _fresh_path("transfer_q2.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE t (id INTEGER);") == OK);
	REQUIRE(db->execute("INSERT INTO t (id) VALUES (1), (2);") == OK);
	Array rows;
	rows.push_back(_row({ { "id", 5 } }));
	const PackedStringArray entries = { "id" };
	int inserted = -1;
	String message;
	CHECK(DataCreateTableDialog::create_and_insert(db, _make_table("t", entries, { "INTEGER" }), entries, rows, inserted, message) == ERR_ALREADY_EXISTS);
	CHECK(inserted == 0);
	CHECK(message.contains("exists already"));
	CHECK(_count(db, "t") == 2);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataCreateTableDialog] A table written as SQL keeps its rules and takes the rows, all or none (#2800)") {
	const String path = _fresh_path("transfer_2800.db");
	SQLiteDatabaseDockSchema::TableSpec table;
	String message;
	const String sql = "CREATE TABLE swords (id INTEGER PRIMARY KEY AUTOINCREMENT, price DECIMAL(10, 2) CHECK (price >= 0), note TEXT DEFAULT 'none');";
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::read_create_sql(sql, table, message) == OK, message);
	const PackedStringArray entries = { "id", "price", "unknown" };
	Array rows;
	rows.push_back(_row({ { "id", 1 }, { "price", 5 }, { "unknown", 7 } }));
	rows.push_back(_row({ { "id", 2 }, { "price", -1 }, { "unknown", 7 } }));
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	int inserted = -1;

	// The second row breaks the CHECK: neither the table nor the first row stays.
	CHECK(DataCreateTableDialog::create_and_insert(db, table, entries, rows, inserted, message) != OK);
	CHECK(inserted == 0);
	CHECK_MESSAGE(message.contains("CHECK"), message);
	CHECK_FALSE(db->has_table("swords"));

	rows.remove_at(1);
	CHECK_MESSAGE(DataCreateTableDialog::create_and_insert(db, table, entries, rows, inserted, message) == OK, message);
	CHECK(inserted == 1);
	CHECK(String(Dictionary(db->query("SELECT note FROM swords")[0]).get("note", "")) == "none");
	CHECK(db->execute("INSERT INTO swords (price) VALUES (-1);") != OK);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataCreateTableDialog] Entries fill the columns SQLite means, whatever the case of the name (#2840)") {
	const String path = _fresh_path("transfer_case.db");
	SQLiteDatabaseDockSchema::TableSpec table;
	String message;
	REQUIRE_MESSAGE(SQLiteDatabaseDockSchema::read_create_sql("CREATE TABLE swords (Id INTEGER PRIMARY KEY, Name TEXT, price REAL);", table, message) == OK, message);
	Array rows;
	rows.push_back(_row({ { "id", 7 }, { "name", "Dawn" }, { "Price", 1.5 }, { "price", 2.5 } }));
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	int inserted = -1;
	CHECK_MESSAGE(DataCreateTableDialog::create_and_insert(db, table, { "id", "name", "Price", "price" }, rows, inserted, message) == OK, message);
	CHECK(inserted == 1);
	const TypedArray<Dictionary> stored = db->query("SELECT Id, Name, price FROM swords;");
	REQUIRE(stored.size() == 1);
	CHECK(int64_t(Dictionary(stored[0]).get("Id", -1)) == 7);
	CHECK(Dictionary(stored[0]).get("Name", "") == Variant("Dawn"));
	CHECK(double(Dictionary(stored[0]).get("price", -1)) == 2.5); // The same name first.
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
	int inserted = -1;
	CHECK(DataCreateTableDialog::create_and_insert(db, _make_table("d", columns, { "INTEGER", "TEXT" }), columns, rows, inserted, message) == OK);
	CHECK(inserted == 1);
	CHECK(_count(db, "d") == 1);
	CHECK(String(Dictionary(db->query("SELECT b FROM d")[0]).get("b", "")) == "x");
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
}
TEST_CASE("[Editor][DataCreateTableDialog] A registered Resource and Node become a table with their variables as columns (#869 Q6)") {
	_register_transfer_classes();
	Ref<SQLiteTransferTestItem> item;
	item.instantiate();
	item->set_item_name("Sword");
	item->set_hp(12);
	const String path = _fresh_path("transfer_q6_classes.db");
	PackedStringArray columns;
	Ref<SQLiteDatabase> db = _create_from(path, "items", item, columns);
	CHECK(columns.has("item_name"));
	CHECK(columns.has("hp"));
	const TypedArray<Dictionary> items = db->query("SELECT item_name, hp FROM items");
	REQUIRE(items.size() == 1);
	CHECK(Dictionary(items[0]).get("item_name", "") == Variant("Sword"));
	CHECK(int64_t(Dictionary(items[0]).get("hp", -1)) == 12);

	SQLiteTransferTestUnit *unit = memnew(SQLiteTransferTestUnit);
	unit->set_name("Knight");
	unit->set_level(7);
	db->close();
	db.unref();
	DirAccess::remove_absolute(path);
	db = _create_from(path, "units", unit, columns);
	memdelete(unit);
	CHECK(columns.has("level"));
	const TypedArray<Dictionary> units = db->query("SELECT level FROM units");
	REQUIRE(units.size() == 1);
	CHECK(int64_t(Dictionary(units[0]).get("level", -1)) == 7);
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

TEST_CASE("[Editor][DataInsertIntoTableDialog] A database held by a data request gives an error and no rows (#869 Q7)") {
	// The VFS has no file locks (one connection per file and process): the lock a user can meet is a running data request.
	const String path = _fresh_path("transfer_q7_held.db");
	Ref<SQLiteDatabase> db = _open(path, SQLiteDatabase::OPEN_MODE_CREATE);
	REQUIRE(db->execute("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT);") == OK);
	REQUIRE(db->execute("INSERT INTO t (id, v) VALUES (1, 'a');") == OK);
	Ref<RefCounted> holder;
	holder.instantiate();
	db->set_held_by(holder->get_instance_id());
	Array rows;
	rows.push_back(_row({ { "id", 2 }, { "v", "b" } }));
	int inserted = -1;
	int skipped = -1;
	PackedStringArray skipped_keys;
	String message;
	CHECK(DataInsertIntoTableDialog::insert_rows(db, "t", "id", { "id", "v" }, rows, false, inserted, skipped, skipped_keys, message) == ERR_BUSY);
	CHECK(inserted == 0);
	CHECK_FALSE(message.is_empty());
	const PackedStringArray names = { "id", "v" };
	CHECK(DataCreateTableDialog::create_and_insert(db, _make_table("u", names, { "INTEGER", "TEXT" }), names, rows, inserted, message) == ERR_BUSY);
	CHECK(inserted == 0);
	CHECK_FALSE(message.is_empty());
	db->set_held_by(ObjectID());
	CHECK(_count(db, "t") == 1);
	CHECK_FALSE(db->has_table("u"));
	CHECK_FALSE(db->is_in_transaction());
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
