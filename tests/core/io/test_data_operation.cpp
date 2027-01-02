/**************************************************************************/
/*  test_data_operation.cpp                                               */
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

TEST_FORCE_LINK(test_data_operation)

#include "core/io/data_operation.h"
#include "core/io/data_table.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"

namespace TestDataOperation {

// Columns id (int), name (String), score (float); three rows, row 1 has no score.
static Ref<DataTable> make_table() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("name", Variant::STRING);
	table->add_column("score", Variant::FLOAT);
	Dictionary a;
	a["id"] = 1;
	a["name"] = "a";
	a["score"] = 1.5;
	Dictionary b;
	b["id"] = 2;
	b["name"] = "b";
	Dictionary c;
	c["id"] = 3;
	c["name"] = "c";
	c["score"] = 3.5;
	TypedArray<Dictionary> rows;
	rows.push_back(a);
	rows.push_back(b);
	rows.push_back(c);
	table->add_rows(rows);
	return table;
}

// SignalWatcher supports at most three arguments; cells_changed has four.
static LocalVector<Vector4i> cells_changed_events;

static void record_cells_changed(int p_row, int p_column, int p_row_count, int p_column_count) {
	cells_changed_events.push_back(Vector4i(p_row, p_column, p_row_count, p_column_count));
}

// The bytes of an operation beyond the RefCounted every object carries (MSVC: about 330 B of Object state).
static int64_t own_bytes(const Ref<DataOperation> &p_operation) {
	return p_operation->get_memory_usage() - int64_t(sizeof(RefCounted));
}

TEST_CASE("[DataOperation] Cells: apply, revert, redo, absent cells") {
	Ref<DataTable> table = make_table();
	Array values;
	values.push_back(9.25);
	values.push_back(Variant());
	Ref<DataOperation> op = DataOperation::set_cells(PackedInt32Array({ 1, 0 }), PackedInt32Array({ 2, 2 }), values);
	REQUIRE(op.is_valid());
	cells_changed_events.clear();
	table->connect("cells_changed", callable_mp_static(&record_cells_changed));
	CHECK(table->apply_operation(op) == OK);
	table->disconnect("cells_changed", callable_mp_static(&record_cells_changed));
	// One signal for the box of the changed cells.
	REQUIRE(cells_changed_events.size() == 1);
	CHECK(cells_changed_events[0] == Vector4i(0, 2, 2, 1));
	CHECK(double(table->get_cell(1, 2)) == 9.25);
	CHECK_FALSE(table->has_cell(0, 2));
	CHECK(table->revert_operation(op) == OK);
	CHECK_FALSE(table->has_cell(1, 2)); // Absent again, not 0.
	CHECK(double(table->get_cell(0, 2)) == 1.5);
	CHECK(table->apply_operation(op) == OK);
	CHECK(double(table->get_cell(1, 2)) == 9.25);
	// The concept's < 200 B is for one cell (see the next case); each more cell adds 56 B (2 indices, 2 values).
	CHECK(own_bytes(op) - 56 < 200);
}

TEST_CASE("[DataOperation] Revert tells an old null from an absent cell") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("value"); // Any Variant: null is a value of its own.
	table->add_row(Dictionary{ { "value", Variant() } });
	table->add_row(Dictionary());
	Ref<DataOperation> op = DataOperation::set_cells(PackedInt32Array({ 0, 1 }), PackedInt32Array({ 0, 0 }), Array{ 1, 2 });
	REQUIRE(table->apply_operation(op) == OK);
	REQUIRE(table->revert_operation(op) == OK);
	CHECK(table->has_cell(0, 0));
	CHECK(table->get_cell(0, 0) == Variant());
	CHECK_FALSE(table->has_cell(1, 0));
}

TEST_CASE("[DataOperation] Merge keeps the first old value") {
	Ref<DataTable> table = make_table();
	Ref<DataOperation> first = DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "x" });
	CHECK(table->apply_operation(first) == OK);
	Ref<DataOperation> next = DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "xy" });
	CHECK(table->apply_operation(next) == OK);
	CHECK(first->merge(next));
	Ref<DataOperation> other = DataOperation::set_cells(PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ "z" });
	CHECK_FALSE(first->merge(other)); // Same cell only.
	CHECK(table->revert_operation(first) == OK);
	CHECK(String(table->get_cell(0, 1)) == "a");
	CHECK(table->apply_operation(first) == OK);
	CHECK(String(table->get_cell(0, 1)) == "xy");
}

TEST_CASE("[DataOperation] Rows: insert and remove keep their cells") {
	Ref<DataTable> table = make_table();
	Ref<DataOperation> remove = DataOperation::remove_rows(PackedInt32Array({ 2, 0 }));
	CHECK(table->apply_operation(remove) == OK);
	REQUIRE(table->get_row_count() == 1);
	CHECK(int(table->get_cell(0, 0)) == 2);
	CHECK(table->revert_operation(remove) == OK);
	REQUIRE(table->get_row_count() == 3);
	CHECK(int(table->get_cell(0, 0)) == 1);
	CHECK(double(table->get_cell(2, 2)) == 3.5);
	CHECK_FALSE(table->has_cell(1, 2));

	Dictionary row;
	row["id"] = 7;
	TypedArray<Dictionary> rows;
	rows.push_back(row);
	Ref<DataOperation> insert = DataOperation::insert_rows(1, rows);
	CHECK(table->apply_operation(insert) == OK);
	CHECK(int(table->get_cell(1, 0)) == 7);
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->revert_operation(insert) == OK);
	CHECK(table->get_row_count() == 3);
	CHECK(table->apply_operation(insert) == OK);
	CHECK(int(table->get_cell(1, 0)) == 7);
}

TEST_CASE("[DataOperation] Order rows and revert") {
	Ref<DataTable> table = make_table();
	Ref<DataOperation> order = DataOperation::order_rows(PackedInt32Array({ 2, 0, 1 }));
	CHECK(table->apply_operation(order) == OK);
	CHECK(int(table->get_cell(0, 0)) == 3);
	CHECK_FALSE(table->has_cell(2, 2));
	CHECK(table->revert_operation(order) == OK);
	CHECK(int(table->get_cell(0, 0)) == 1);
	CHECK_FALSE(table->has_cell(1, 2));
}

TEST_CASE("[DataOperation] Columns: insert, remove, move, rename, set type") {
	Ref<DataTable> table = make_table();
	Ref<DataOperation> insert = DataOperation::insert_column("extra", Variant::BOOL, 1);
	CHECK(table->apply_operation(insert) == OK);
	CHECK(table->get_column_name(1) == StringName("extra"));
	CHECK(table->revert_operation(insert) == OK);
	CHECK(table->get_column_count() == 3);

	table->set_key_column("id");
	Ref<DataOperation> remove = DataOperation::remove_column(0);
	CHECK(table->apply_operation(remove) == OK);
	CHECK(table->find_column("id") == -1);
	CHECK(table->revert_operation(remove) == OK);
	CHECK(int(table->get_cell(2, 0)) == 3);
	CHECK(table->get_key_column() == StringName("id"));
	CHECK(table->find_row(2) == 1);

	Ref<DataOperation> move = DataOperation::move_column(0, 2);
	CHECK(table->apply_operation(move) == OK);
	CHECK(table->get_column_name(2) == StringName("id"));
	CHECK(int(table->get_cell(0, 2)) == 1);
	CHECK(table->revert_operation(move) == OK);
	CHECK(table->get_column_name(0) == StringName("id"));

	Ref<DataOperation> rename = DataOperation::rename_column(1, "title");
	CHECK(table->apply_operation(rename) == OK);
	CHECK(table->find_column("title") == 1);
	CHECK(table->revert_operation(rename) == OK);
	CHECK(table->find_column("name") == 1);

	// A lossy retype comes back with every old cell.
	Ref<DataOperation> retype = DataOperation::set_column_type(1, Variant::INT);
	ERR_PRINT_OFF;
	CHECK(table->apply_operation(retype) == OK);
	ERR_PRINT_ON;
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(table->revert_operation(retype) == OK);
	CHECK(table->get_column_type(1) == Variant::STRING);
	CHECK(String(table->get_cell(1, 1)) == "b");
}

TEST_CASE("[DataOperation] Group, LIFO and argument checks") {
	Ref<DataTable> table = make_table();
	TypedArray<DataOperation> parts;
	TypedArray<Dictionary> empty_row;
	empty_row.push_back(Dictionary());
	parts.push_back(DataOperation::insert_rows(3, empty_row));
	parts.push_back(DataOperation::set_cells(PackedInt32Array({ 3 }), PackedInt32Array({ 0 }), Array{ 4 }));
	Ref<DataOperation> paste = DataOperation::group(parts);
	CHECK(table->apply_operation(paste) == OK);
	CHECK(int(table->get_cell(3, 0)) == 4);
	CHECK(table->revert_operation(paste) == OK);
	CHECK(table->get_row_count() == 3);

	Ref<DataOperation> cell = DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ 5 });
	Ref<DataOperation> rows = DataOperation::remove_rows(PackedInt32Array({ 1 }));
	CHECK(table->apply_operation(cell) == OK);
	CHECK(table->apply_operation(rows) == OK);
	ERR_PRINT_OFF;
	CHECK(table->revert_operation(cell) == ERR_INVALID_DATA); // Not LIFO: the table has fewer rows.
	CHECK(table->apply_operation(cell) == ERR_ALREADY_IN_USE);
	CHECK(DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array(), Array()).is_null());
	CHECK(table->apply_operation(DataOperation::set_cells(PackedInt32Array({ 9 }), PackedInt32Array({ 0 }), Array{ 1 })) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(table->apply_operation(DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ Dictionary() })) == ERR_INVALID_DATA);
	CHECK(table->apply_operation(DataOperation::remove_rows(PackedInt32Array({ 5 }))) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(DataOperation::order_rows(PackedInt32Array({ 0, 0 })).is_null());
	table->set_load_running(true);
	CHECK(table->apply_operation(DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ 1 })) == ERR_BUSY);
	table->set_load_running(false);
	ERR_PRINT_ON;
	CHECK(table->revert_operation(rows) == OK);
	CHECK(table->revert_operation(cell) == OK);
	CHECK(int(table->get_cell(0, 0)) == 1);
}

TEST_CASE("[DataOperation] One cell at 100,000 rows") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	PackedInt64Array numbers;
	numbers.resize(100000);
	for (int i = 0; i < numbers.size(); i++) {
		numbers.set(i, i);
	}
	REQUIRE(table->set_column_values(0, numbers) == OK);
	numbers = PackedInt64Array(); // No copy keeps the column shared.
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	Ref<DataOperation> op = DataOperation::set_cells(PackedInt32Array({ 50000 }), PackedInt32Array({ 0 }), Array{ 1000 });
	CHECK(table->apply_operation(op) == OK);
	CHECK(table->revert_operation(op) == OK);
	CHECK(table->apply_operation(op) == OK);
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - start;
	MESSAGE(vformat("Edit, undo and redo of one cell at 100,000 rows: %d us, operation %d bytes (%d B RefCounted + %d B own).", usec, op->get_memory_usage(), int64_t(sizeof(RefCounted)), own_bytes(op)));
	CHECK(int(table->get_cell(50000, 0)) == 1000);
	CHECK(own_bytes(op) < 200);
}

TEST_CASE("[DataOperation] Kept bytes are estimated before the apply") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	PackedInt64Array numbers;
	numbers.resize(100000);
	for (int i = 0; i < numbers.size(); i++) {
		numbers.set(i, i);
	}
	REQUIRE(table->set_column_values(0, numbers) == OK);
	numbers = PackedInt64Array();

	// A removed int column keeps 8 bytes per row.
	Ref<DataOperation> column = DataOperation::remove_column(0);
	const int64_t estimate = column->estimate_kept_bytes(table.ptr());
	CHECK(estimate >= 800000);
	CHECK(estimate < 800000 + 4096);
	CHECK(table->apply_operation(column) == OK);
	CHECK(column->get_memory_usage() == estimate);
	CHECK(table->revert_operation(column) == OK);

	// Removed rows: their share of each column.
	PackedInt32Array rows;
	for (int i = 0; i < 10000; i++) {
		rows.push_back(i);
	}
	Ref<DataOperation> remove = DataOperation::remove_rows(rows);
	const int64_t rows_estimate = remove->estimate_kept_bytes(table.ptr());
	CHECK(rows_estimate >= 80000);
	CHECK(rows_estimate < 80000 + 64 * 1024); // Plus the row list (4 B per row).
	MESSAGE(vformat("Kept for undo, estimated before the apply: remove a column of 100,000 int rows %d B, remove 10,000 of the rows %d B.", estimate, rows_estimate));

	// A group adds its parts; a cell edit keeps only its values.
	Ref<DataOperation> cell = DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ 5 });
	CHECK(cell->estimate_kept_bytes(table.ptr()) == cell->get_memory_usage());
	Ref<DataOperation> both = DataOperation::group(TypedArray<DataOperation>({ cell, DataOperation::remove_column(0) }));
	CHECK(both->estimate_kept_bytes(table.ptr()) > estimate);
}

TEST_CASE("[DataOperation] check() tells the reason without printing") {
	Ref<DataTable> table = make_table();
	String message;
	Ref<DataOperation> rename = DataOperation::rename_column(0, "name");
	CHECK(rename->check(table.ptr(), &message) == ERR_ALREADY_EXISTS);
	CHECK(message.contains("name"));
	Ref<DataOperation> cell = DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "not a number" });
	CHECK(cell->check(table.ptr(), &message) == ERR_INVALID_DATA);
	Dictionary row;
	row["level"] = 3;
	Ref<DataOperation> insert = DataOperation::insert_rows(0, TypedArray<Dictionary>({ row }));
	CHECK(insert->check(table.ptr(), &message) == ERR_INVALID_PARAMETER); // An unknown key: nothing changes.
	CHECK(table->get_row_count() == 3);
	CHECK(DataOperation::rename_column(0, "key")->check(table.ptr()) == OK);
}

} // namespace TestDataOperation
