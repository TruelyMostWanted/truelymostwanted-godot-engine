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

#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED

#include "../editor/sqlite_table_file.h"
#include "../sqlite_database.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "tests/test_utils.h"

namespace TestSQLiteTableFile {

static Variant query_value(const String &p_path, const String &p_sql) {
	Ref<SQLiteDatabase> db;
	db.instantiate();
	if (db->open(p_path, SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
		return Variant();
	}
	const TypedArray<Dictionary> rows = db->query(p_sql);
	db->close();
	return rows.is_empty() ? Variant() : Dictionary(rows[0]).values()[0];
}

TEST_CASE("[SQLite][Editor] Tables of a database") {
	const String path = TestUtils::get_temp_path("sqlite_data_table.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	{
		Ref<SQLiteDatabase> db;
		db.instantiate();
		REQUIRE(db->open(path) == OK);
		REQUIRE(db->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT, weight REAL);") == OK);
		REQUIRE(db->execute("INSERT INTO items VALUES (1, 'sword', 2.5), (2, 'shield', NULL), (3, 'bow', 1.0);") == OK);
		// More rows than one block.
		REQUIRE(db->execute("WITH RECURSIVE n(x) AS (SELECT 4 UNION ALL SELECT x + 1 FROM n WHERE x < 600) INSERT INTO items (id, name) SELECT x, 'item' || x FROM n;") == OK);
		REQUIRE(db->execute("CREATE VIEW heavy AS SELECT * FROM items WHERE weight > 2;") == OK);
		db->close();
	}
	Ref<SQLiteDatabase> resource;
	resource.instantiate();
	resource->set_path_cache(path);

	Vector<DataFileTable::Location> locations;
	SQLiteTableFile::find(resource, locations);
	REQUIRE(locations.size() == 2);
	CHECK(locations[0].key == Variant("items"));
	CHECK(locations[0].row_count == 600);
	CHECK(locations[1].key == Variant("heavy"));

	// Mapping: affinity types, NULL is absent, the primary key is read only.
	Ref<SQLiteTableFile> table;
	table.instantiate();
	table->setup(resource, locations[0]);
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_column_type(1) == Variant::STRING);
	CHECK(table->get_column_type(2) == Variant::FLOAT);
	CHECK(table->is_column_read_only(0));
	CHECK_FALSE(table->is_column_read_only(1));
	CHECK(table->get_cell(0, 1) == Variant("sword"));
	CHECK_FALSE(table->has_cell(1, 2));
	CHECK(table->get_cell(550, 1) == Variant("item551"));
	CHECK_FALSE(table->is_outdated());

	// Pending until saved.
	table->get_table()->set_cell(1, 2, 7.5);
	table->flush();
	CHECK(table->get_cell_state(1, 2) == DataFileTable::CELL_STATE_MODIFIED);
	CHECK(table->get_cell_state(1, 1) == DataFileTable::CELL_STATE_NONE);
	table->get_table()->remove_rows(2); // bow
	table->flush();
	table->get_table()->add_row(Dictionary{ { "name", "axe" } });
	table->flush();
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_cell(599, 1) == Variant("axe"));
	CHECK(table->get_cell(2, 1) == Variant("item4"));
	CHECK(table->has_changes());
	CHECK(query_value(path, "SELECT weight FROM items WHERE id = 2;").get_type() == Variant::NIL);

	// Undo restores the pending edits: the removed bow comes back as a stored row.
	const Variant before_remove = table->get_undo_snapshot();
	table->get_table()->remove_rows(1, 2);
	table->flush();
	CHECK(table->get_row_count() == 598);
	CHECK(table->get_cell(1, 1) == Variant("item5"));
	CHECK(table->restore_undo_snapshot(before_remove));
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_cell(1, 2) == Variant(7.5));
	CHECK(table->get_cell(2, 1) == Variant("item4"));

	// A pending edit sorts by its value.
	CHECK(table->get_table()->get_sorted_rows(2, DataTable::SORT_ORDER_DESCENDING)[0] == 1);

	// One transaction on Save.
	String message;
	REQUIRE(table->save_changes(message) == OK);
	CHECK_FALSE(table->has_changes());
	CHECK(double(query_value(path, "SELECT weight FROM items WHERE id = 2;")) == 7.5);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE id = 3;")) == 0);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE name = 'axe';")) == 1);
	CHECK(table->get_row_count() == 600);

	// ORDER BY in the database: the axe has the largest id.
	const PackedInt32Array order = table->get_table()->get_sorted_rows(0, DataTable::SORT_ORDER_DESCENDING);
	REQUIRE(order.size() == 600);
	CHECK(order[0] == 599);
	CHECK(order[599] == 0);

	// A failing row is invalid and nothing is written.
	table->get_table()->add_row(Dictionary{ { "name", "duplicate" } });
	table->flush();
	table->get_table()->set_cell(600, 0, 1); // The key of the sword: not unique.
	table->flush();
	CHECK(table->save_changes(message) != OK);
	CHECK_FALSE(message.is_empty());
	CHECK(table->get_cell_state(600, 1) == DataFileTable::CELL_STATE_INVALID);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE name = 'duplicate';")) == 0);
	table->discard_changes();

	// Views are read only.
	Ref<SQLiteTableFile> view;
	view.instantiate();
	view->setup(resource, locations[1]);
	CHECK(view->get_row_count() == 2);
	CHECK(view->is_column_read_only(1));

	table.unref();
	view.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SQLite][Editor] Save writes the pending edits of several tables in one transaction") {
	const String path = TestUtils::get_temp_path("sqlite_data_table_save.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	{
		Ref<SQLiteDatabase> db;
		db.instantiate();
		REQUIRE(db->open(path) == OK);
		REQUIRE(db->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT NOT NULL);"
							"CREATE TABLE notes (id INTEGER PRIMARY KEY, text TEXT);"
							"INSERT INTO items VALUES (1, 'a'); INSERT INTO notes VALUES (1, 'n');") == OK);
		db->close();
	}
	Ref<SQLiteDatabase> resource;
	resource.instantiate();
	resource->set_path_cache(path);
	Vector<DataFileTable::Location> locations;
	SQLiteTableFile::find(resource, locations);
	REQUIRE(locations.size() == 2);
	Ref<SQLiteTableFile> items;
	items.instantiate();
	items->setup(resource, locations[0]);
	Ref<SQLiteTableFile> notes;
	notes.instantiate();
	notes->setup(resource, locations[1]);
	CHECK_FALSE(items->has_pending_changes());

	notes->get_table()->set_cell(0, 1, "edited");
	notes->flush();
	items->get_table()->add_row(Dictionary()); // NOT NULL name: fails.
	items->flush();
	CHECK(items->has_pending_changes());
	CHECK(notes->has_pending_changes());

	// The failing table rolls back the other one: the file is as it was and every edit stays pending.
	Vector<Ref<DataFileTable>> tables = { notes, items };
	String message;
	String failed_table;
	CHECK(SQLiteTableFile::save_tables(path, tables, message, failed_table) != OK);
	CHECK(failed_table == "items");
	CHECK(message.contains("NOT NULL"));
	CHECK(String(query_value(path, "SELECT text FROM notes WHERE id = 1;")) == "n");
	CHECK(items->has_pending_changes());
	CHECK(notes->has_pending_changes());

	// Fixed: both tables are written, nothing is pending.
	items->get_table()->set_cell(1, 1, "b");
	items->flush();
	CHECK(SQLiteTableFile::save_tables(path, tables, message, failed_table) == OK);
	CHECK(String(query_value(path, "SELECT text FROM notes WHERE id = 1;")) == "edited");
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items;")) == 2);
	CHECK_FALSE(items->has_pending_changes());
	CHECK_FALSE(notes->has_pending_changes());

	items.unref();
	notes.unref();
	DirAccess::remove_absolute(path);
}

// The pending SQLite edits of undo and redo (#555): the edits are DataOperations, the pending statements the
// difference to the stored rows.
TEST_CASE("[SQLite][Editor] Pending edits follow undo and redo") {
	const String path = TestUtils::get_temp_path("sqlite_data_table_undo.db");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	{
		Ref<SQLiteDatabase> db;
		db.instantiate();
		REQUIRE(db->open(path) == OK);
		REQUIRE(db->execute("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);") == OK);
		REQUIRE(db->execute("INSERT INTO items VALUES (1, 'sword'), (2, 'shield'), (3, 'bow');") == OK);
		db->close();
	}
	Ref<SQLiteDatabase> resource;
	resource.instantiate();
	resource->set_path_cache(path);
	Vector<DataFileTable::Location> locations;
	SQLiteTableFile::find(resource, locations);
	REQUIRE(locations.size() == 1);
	Ref<SQLiteTableFile> table;
	table.instantiate();
	table->setup(resource, locations[0]);
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;

	SUBCASE("Undo to the stored value drops the UPDATE") {
		CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "axe" }));
		CHECK(table->has_changes());
		CHECK(undo_redo->undo());
		CHECK(table->get_cell(0, 1) == Variant("sword"));
		CHECK_FALSE(table->has_changes());
	}
	SUBCASE("Undo of a remove brings the stored row back, no INSERT") {
		DataTableActions::remove_rows(0, table, PackedInt32Array({ 1 }));
		CHECK(table->get_row_count() == 2);
		CHECK(table->has_changes());
		CHECK(undo_redo->undo());
		CHECK(table->get_row_count() == 3);
		CHECK(table->get_cell(1, 1) == Variant("shield"));
		CHECK_FALSE(table->has_changes());
	}
	SUBCASE("A removed new row is neither inserted nor deleted") {
		const int row = DataTableActions::insert_row(0, table, 3);
		CHECK(table->has_changes());
		DataTableActions::remove_rows(0, table, PackedInt32Array({ row }));
		CHECK_FALSE(table->has_changes());
	}
	SUBCASE("Redo of a remove gives the DELETE again, redo of an insert stays one INSERT") {
		DataTableActions::remove_rows(0, table, PackedInt32Array({ 1 }));
		CHECK(undo_redo->undo());
		CHECK_FALSE(table->has_changes());
		CHECK(undo_redo->redo());
		CHECK(table->get_row_count() == 2);
		CHECK(table->has_changes());
		String message;
		REQUIRE(table->save_changes(message) == OK);
		CHECK(query_value(path, "SELECT COUNT(*) FROM items;") == Variant(2));
		CHECK(query_value(path, "SELECT COUNT(*) FROM items WHERE id = 2;") == Variant(0));
		const int row = DataTableActions::insert_row(0, table, 2);
		CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ row }), PackedInt32Array({ 1 }), Array{ "axe" }));
		CHECK(undo_redo->undo());
		CHECK(undo_redo->undo());
		CHECK(undo_redo->redo());
		CHECK(undo_redo->redo());
		REQUIRE(table->save_changes(message) == OK);
		CHECK(query_value(path, "SELECT COUNT(*) FROM items;") == Variant(3));
	}
	SUBCASE("An edited new row stays one INSERT") {
		const int row = DataTableActions::insert_row(0, table, 3);
		CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ row }), PackedInt32Array({ 1 }), Array{ "axe" }));
		String message;
		REQUIRE(table->save_changes(message) == OK);
		CHECK(query_value(path, "SELECT COUNT(*) FROM items;") == Variant(4));
		CHECK(query_value(path, "SELECT name FROM items WHERE id = 4;") == Variant("axe"));
	}

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

} // namespace TestSQLiteTableFile

#endif // TOOLS_ENABLED
