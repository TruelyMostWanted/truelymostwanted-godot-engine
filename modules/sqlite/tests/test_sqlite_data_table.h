/**************************************************************************/
/*  test_sqlite_data_table.h                                              */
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

#include "../sqlite_database.h"

#include "core/io/data_table.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "tests/core/io/test_data_table_files.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The SQLite row cursor (DataTableReader): a database has no DataTable writer, so the fixtures are made with SQL.
namespace TestSQLiteDataTable {

static String _make_database(const String &p_name, const String &p_sql) {
	const String path = TestUtils::get_temp_path(p_name);
	DirAccess::remove_absolute(path);
	Ref<SQLiteDatabase> db;
	db.instantiate();
	REQUIRE(db->open(path) == OK);
	REQUIRE(db->execute(p_sql) == OK);
	db->close();
	return path;
}

TEST_CASE("[SQLite][DataTableReader] The cursor steps through the table, seeks and reports a bad seek") {
	String sql = "CREATE TABLE numbers (n INTEGER, text TEXT);";
	for (int i = 0; i < 20; i++) {
		sql += i % 7 == 0 ? vformat("INSERT INTO numbers (n) VALUES (%d);", i) : vformat("INSERT INTO numbers VALUES (%d, '%d');", i, i);
	}
	const String path = _make_database("reader_numbers.db", sql);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == 20);
	CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
	CHECK(reader->seek_row(15) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 15 }, { "text", "15" } });
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(21) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->get_row_index() == 16);
	CHECK(reader->read_row() == Dictionary{ { "n", 16 }, { "text", "16" } });
	reader.unref();
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[SQLite][DataTableReader] Keyed tables have no rowid") {
	const String ids = _make_database("keys_ids.db", "CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT); INSERT INTO t VALUES (1, 'x');");
	const String names = _make_database("keys_names.db", "CREATE TABLE t (name TEXT PRIMARY KEY, a TEXT); INSERT INTO t VALUES ('x', 'y');");
	const String levels = _make_database("keys_levels.db", "CREATE TABLE t (level INTEGER PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO t VALUES (1, 10);");
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(ids) == OK);
	CHECK(reader->get_key_column() == StringName()); // A rowid id stays a column.
	REQUIRE(reader->open(names) == OK);
	CHECK(reader->get_key_column() == StringName("name"));
	REQUIRE(reader->open(levels) == OK);
	CHECK(reader->get_key_column() == StringName("level"));
	CHECK(reader->read_row() == Dictionary{ { "level", 1 }, { "hp", 10 } });
	reader->close();
	for (const String &path : { ids, names, levels }) {
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[SQLite][DataTableReader] A WITHOUT ROWID table with a key that is no int fails to read") {
	// INTEGER affinity keeps the text 'x': the key cell of the second row cannot be read.
	const String path = _make_database("keys_bad.db", "CREATE TABLE levels (level INTEGER PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO levels VALUES (1, 10); INSERT INTO levels VALUES ('x', 20);");
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->read_row() == Dictionary{ { "level", 1 }, { "hp", 10 } });
	ERR_PRINT_OFF;
	CHECK(reader->read_row().is_empty());
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open()); // A read error closes the reader.
	reader->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLite][DataTable] A read table finds its rows by the int key") {
	const String path = _make_database("keys_read.db", "CREATE TABLE t (level INTEGER PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO t VALUES (1, 10); INSERT INTO t VALUES (2, 20);");
	const Ref<DataTable> table = TestDataTableFiles::read_table(path);
	REQUIRE(table.is_valid());
	CHECK(table->get_key_column() == StringName("level"));
	CHECK(table->get_column_type(table->find_column("level")) == Variant::INT);
	CHECK(int(table->get_value(1, "hp")) == 10);
	CHECK(int(table->get_value(2, "hp")) == 20);
	CHECK(table->find_row(2) == 1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLite][DataTable] A layout types a text key of the database as int") {
	// The database stores the key as TEXT; the layout says it is an int.
	const String path = _make_database("keys_typed.db", "CREATE TABLE t (level TEXT PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO t VALUES ('1', 10); INSERT INTO t VALUES ('12', 20);");
	Dictionary types;
	types["level"] = Variant::INT;
	types["hp"] = Variant::INT;
	const Ref<DataLayout> layout = TestDataTableFiles::layout_from_types(types);
	layout->set_key_column("level");
	const Ref<DataTable> table = TestDataTableFiles::read_table(path, layout);
	REQUIRE(table.is_valid());
	CHECK(table->get_key_column() == StringName("level"));
	CHECK(table->get_column_type(table->find_column("level")) == Variant::INT);
	CHECK(table->find_row(12) == 1);
	CHECK(int(table->get_value(1, "hp")) == 10);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLite][DataTableReader] Typed cells give the same table as cells read one by one") {
	// SQLite keeps the type of each value: a text in an INTEGER column, a NULL, a BLOB, a column without a type.
	const String path = _make_database("typed_cells.db", "CREATE TABLE t (i INTEGER, r REAL, s TEXT, b BOOLEAN, d BLOB, any);"
														 "INSERT INTO t VALUES (1, 1.5, 'x', 1, x'0102', 1);"
														 "INSERT INTO t VALUES ('word', 2, NULL, 0, NULL, 'text');"
														 "INSERT INTO t VALUES (NULL, NULL, '', NULL, x'', 2.5);");
	for (const int step : { 1, 2, 10 }) {
		const Ref<DataTable> table = TestDataTableFiles::read_table_both_ways(path, step);
		REQUIRE(table->get_row_count() == 3);
		CHECK(table->get_cell(0, 0) == Variant(1));
		CHECK_FALSE(table->has_cell(1, 2));
	}
	DirAccess::remove_absolute(path);
}

} // namespace TestSQLiteDataTable
