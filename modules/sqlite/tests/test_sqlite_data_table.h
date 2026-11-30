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

#include "../editor/sqlite_data_table.h"
#include "../sqlite_database.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_utils.h"

namespace TestSQLiteDataTable {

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

	Vector<EditorDataTable::Location> locations;
	SQLiteDataTable::find(resource, locations);
	REQUIRE(locations.size() == 2);
	CHECK(locations[0].key == Variant("items"));
	CHECK(locations[0].row_count == 600);
	CHECK(locations[1].key == Variant("heavy"));

	// Mapping: affinity types, NULL is absent, the primary key is read only.
	Ref<SQLiteDataTable> table;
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
	table->set_cell(1, 2, 7.5);
	CHECK(table->get_cell_state(1, 2) == EditorDataTable::CELL_STATE_MODIFIED);
	CHECK(table->get_cell_state(1, 1) == EditorDataTable::CELL_STATE_NONE);
	table->remove_rows(2); // bow
	table->add_row(Dictionary{ { "name", "axe" } });
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_cell(599, 1) == Variant("axe"));
	CHECK(table->get_cell(2, 1) == Variant("item4"));
	CHECK(table->has_changes());
	CHECK(query_value(path, "SELECT weight FROM items WHERE id = 2;").get_type() == Variant::NIL);

	// New rows only at the end: another row is refused and changes nothing.
	ERR_PRINT_OFF;
	table->insert_row(0, Dictionary{ { "name", "first" } });
	ERR_PRINT_ON;
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_cell(0, 1) == Variant("sword"));
	CHECK(table->get_cell_state(0, 1) == EditorDataTable::CELL_STATE_NONE);

	// Undo restores the pending edits: the removed bow comes back as a stored row.
	const Variant before_remove = table->get_undo_snapshot();
	table->remove_rows(1, 2);
	CHECK(table->get_row_count() == 598);
	CHECK(table->get_cell(1, 1) == Variant("item5"));
	CHECK(table->restore_undo_snapshot(before_remove));
	CHECK(table->get_row_count() == 600);
	CHECK(table->get_cell(1, 2) == Variant(7.5));
	CHECK(table->get_cell(2, 1) == Variant("item4"));

	// A pending edit sorts by its value; a hint schema keeps the pending edits.
	CHECK(table->get_sorted_rows(2, DataTable::SORT_ORDER_DESCENDING)[0] == 1);
	Ref<DataTableSchema> hints;
	hints.instantiate();
	table->set_hint_schema(hints);
	CHECK(table->has_changes());
	CHECK(table->get_cell(599, 1) == Variant("axe"));

	// One transaction on Save.
	String message;
	REQUIRE(table->save_changes(message) == OK);
	CHECK_FALSE(table->has_changes());
	CHECK(double(query_value(path, "SELECT weight FROM items WHERE id = 2;")) == 7.5);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE id = 3;")) == 0);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE name = 'axe';")) == 1);
	CHECK(table->get_row_count() == 600);

	// ORDER BY in the database: the axe has the largest id.
	const PackedInt32Array order = table->get_sorted_rows(0, DataTable::SORT_ORDER_DESCENDING);
	REQUIRE(order.size() == 600);
	CHECK(order[0] == 599);
	CHECK(order[599] == 0);

	// A failing row is invalid and nothing is written.
	table->add_row(Dictionary{ { "name", "duplicate" } });
	table->set_cell(600, 0, 1); // The key of the sword: not unique.
	CHECK(table->save_changes(message) != OK);
	CHECK_FALSE(message.is_empty());
	CHECK(table->get_cell_state(600, 1) == EditorDataTable::CELL_STATE_INVALID);
	CHECK(int(query_value(path, "SELECT COUNT(*) FROM items WHERE name = 'duplicate';")) == 0);
	table->discard_changes();

	// Views are read only.
	Ref<SQLiteDataTable> view;
	view.instantiate();
	view->setup(resource, locations[1]);
	CHECK(view->get_row_count() == 2);
	CHECK(view->is_column_read_only(1));

	table.unref();
	view.unref();
	DirAccess::remove_absolute(path);
}

} // namespace TestSQLiteDataTable

#endif // TOOLS_ENABLED
