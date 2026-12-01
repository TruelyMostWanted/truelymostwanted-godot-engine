/**************************************************************************/
/*  test_data_table_row_ranges.cpp                                        */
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

TEST_FORCE_LINK(test_data_table_row_ranges)

#ifndef ADVANCED_GUI_DISABLED

#include "scene/gui/data_table_row_ranges.h"

namespace TestDataTableRowRanges {

static PackedInt32Array rows_of(const DataTableRowRanges &p_ranges) {
	PackedInt32Array rows;
	rows.resize(p_ranges.get_count());
	p_ranges.get_rows(rows.ptrw());
	return rows;
}

TEST_CASE("[DataTableRowRanges] Adding merges touching ranges") {
	DataTableRowRanges ranges;
	CHECK(ranges.is_empty());
	ranges.add_range(10, 19);
	ranges.add_range(30, 39);
	CHECK(ranges.get_range_count() == 2);
	CHECK(ranges.get_count() == 20);
	ranges.add_range(20, 29); // Fills the gap: one range.
	CHECK(ranges.get_range_count() == 1);
	CHECK(ranges.get_count() == 30);
	ranges.add_range(15, 25); // Inside: nothing changes.
	CHECK(ranges.get_count() == 30);
	ranges.add(9);
	ranges.add(40);
	CHECK(ranges.get_range_count() == 1);
	CHECK(ranges.get_range(0).first == 9);
	CHECK(ranges.get_range(0).last == 40);
	CHECK(ranges.has(9));
	CHECK(ranges.has(40));
	CHECK_FALSE(ranges.has(8));
	CHECK_FALSE(ranges.has(41));
}

TEST_CASE("[DataTableRowRanges] Removing splits ranges") {
	DataTableRowRanges ranges;
	ranges.set_all(100000);
	CHECK(ranges.get_count() == 100000);
	CHECK(ranges.get_range_count() == 1);
	ranges.remove(500);
	CHECK(ranges.get_range_count() == 2);
	CHECK(ranges.get_count() == 99999);
	CHECK_FALSE(ranges.has(500));
	CHECK(ranges.has(499));
	CHECK(ranges.has(501));
	ranges.remove_range(0, 2000);
	CHECK(ranges.get_range_count() == 1);
	CHECK(ranges.get_count() == 100000 - 2001);
	ranges.remove_range(5, 3); // Empty.
	CHECK(ranges.get_count() == 100000 - 2001);
	ranges.clear();
	CHECK(ranges.is_empty());
}

TEST_CASE("[DataTableRowRanges] Rows inserted and removed shift the ranges") {
	DataTableRowRanges ranges;
	ranges.add_range(2, 6);
	ranges.add_range(10, 12);

	SUBCASE("Inserting inside a range splits it, the new rows are not selected") {
		ranges.insert_rows(4, 2);
		CHECK(rows_of(ranges) == PackedInt32Array({ 2, 3, 6, 7, 8, 12, 13, 14 }));
		CHECK(ranges.get_count() == 8);
	}

	SUBCASE("Inserting before moves everything") {
		ranges.insert_rows(0, 3);
		CHECK(rows_of(ranges) == PackedInt32Array({ 5, 6, 7, 8, 9, 13, 14, 15 }));
	}

	SUBCASE("Removing rows between two ranges joins them") {
		CHECK(ranges.remove_rows(7, 3) == 0);
		CHECK(rows_of(ranges) == PackedInt32Array({ 2, 3, 4, 5, 6, 7, 8, 9 }));
		CHECK(ranges.get_range_count() == 1);
	}

	SUBCASE("Removing selected rows reports them") {
		CHECK(ranges.remove_rows(5, 6) == 3); // Rows 5, 6 and 10 were selected.
		CHECK(rows_of(ranges) == PackedInt32Array({ 2, 3, 4, 5, 6 }));
	}
}

TEST_CASE("[DataTableRowRanges] Hidden rows leave the selection and select all skips them") {
	DataTableRowRanges ranges;
	LocalVector<uint8_t> hidden;
	hidden.resize_initialized(10);
	hidden[3] = 1;
	hidden[4] = 1;
	hidden[9] = 1;

	ranges.set_visible(10, hidden);
	CHECK(rows_of(ranges) == PackedInt32Array({ 0, 1, 2, 5, 6, 7, 8 }));
	CHECK(ranges.get_range_count() == 2);

	ranges.set_all(10);
	CHECK(ranges.remove_where(hidden) == 3);
	CHECK(rows_of(ranges) == PackedInt32Array({ 0, 1, 2, 5, 6, 7, 8 }));

	LocalVector<uint8_t> none;
	ranges.set_visible(10, none);
	CHECK(ranges.get_count() == 10);
	CHECK(ranges.get_range_count() == 1);
}

TEST_CASE("[DataTableRowRanges] Unordered rows are added as runs") {
	DataTableRowRanges ranges;
	LocalVector<int32_t> rows;
	for (int row : { 9, 3, 4, 5, 3, 20, 8 }) {
		rows.push_back(row);
	}
	ranges.add_rows(rows);
	CHECK(rows_of(ranges) == PackedInt32Array({ 3, 4, 5, 8, 9, 20 }));
	CHECK(ranges.get_range_count() == 3);
}

} // namespace TestDataTableRowRanges

#endif // ADVANCED_GUI_DISABLED
