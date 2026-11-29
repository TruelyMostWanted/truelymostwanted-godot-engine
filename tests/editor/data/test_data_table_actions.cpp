/**************************************************************************/
/*  test_data_table_actions.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_table_actions)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/json.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"

namespace TestDataTableActions {

static Ref<EditorDataTable> open_table(const Ref<Resource> &p_resource) {
	const Vector<EditorDataTable::Location> locations = EditorDataTable::find_tables(p_resource);
	CHECK_FALSE(locations.is_empty());
	return locations.is_empty() ? Ref<EditorDataTable>() : EditorDataTable::create_for(p_resource, locations[0]);
}

TEST_CASE("[DataTableActions] CSV edits are undone with inverse operations") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::NIL);
	CHECK_FALSE(DataTableActions::appends_rows_only(table));

	// One action per edit, applied right away.
	DataTableActions::set_cells(0, table, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), varray("90"));
	CHECK(table->get_cell(1, 1) == Variant("90"));
	CHECK(DataTableActions::insert_row(0, table, 1) == 1);
	CHECK(table->get_row_count() == 3);
	CHECK_FALSE(table->has_cell(1, 0));
	DataTableActions::remove_rows(0, table, PackedInt32Array({ 2, 0, 2 }));
	CHECK(table->get_row_count() == 1);
	DataTableActions::rename_column(0, table, 1, "health");
	CHECK(table->get_column_name(1) == StringName("health"));
	DataTableActions::remove_column(0, table, 1);
	CHECK(table->get_column_count() == 1);
	CHECK(undo_redo->get_history_count() == 5);

	// Undo brings back every row, column and value in its place.
	while (undo_redo->undo()) {
	}
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 0) == Variant("knight"));
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(table->get_cell(1, 1) == Variant("80"));
	CHECK(csv->get_cell(0, 1) == "100");

	while (undo_redo->redo()) {
	}
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_column_count() == 1);
	CHECK(table->get_cell(0, 0) == Variant());

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] Text sources are undone with their exact text") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n";
	REQUIRE(json->parse(original, true) == OK);
	Ref<EditorDataTable> table = open_table(json);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::STRING);

	DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), varray(120.0));
	CHECK(table->get_cell(0, 1) == Variant(120.0));
	DataTableActions::insert_row(0, table, 2);
	CHECK(table->get_row_count() == 3);
	CHECK(DataTableActions::get_text(json.ptr()) != original);

	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(json->get_parsed_text() == original);
	CHECK(table->get_row_count() == 2);
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(0, 1) == Variant(120.0));
	CHECK(table->get_row_count() == 2);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] History ids come from one counter") {
	const int first = DataTableActions::create_history_id();
	const int second = DataTableActions::create_history_id();
	CHECK(first <= -1000);
	CHECK(second == first - 1);
}

} // namespace TestDataTableActions

#endif // TOOLS_ENABLED
