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

TEST_CASE("[DataTableRowRanges] count_range counts the rows inside") {
	DataTableRowRanges ranges;
	ranges.add_range(10, 19);
	ranges.add_range(30, 39);
	CHECK(ranges.count_range(0, 9) == 0);
	CHECK(ranges.count_range(0, 100) == 20);
	CHECK(ranges.count_range(15, 34) == 10);
	CHECK(ranges.count_range(20, 29) == 0);
	CHECK(ranges.count_range(39, 39) == 1);
}

// The set is checked against a flag per row (the model) after every operation, a fixed seed and a few thousand operations.
TEST_CASE("[DataTableRowRanges] Random operations match a flag per row") {
	uint64_t state = 0x9E3779B97F4A7C15ULL;
	const auto next = [&](int p_bound) {
		state ^= state << 13;
		state ^= state >> 7;
		state ^= state << 17;
		return int(state % uint64_t(p_bound));
	};
	DataTableRowRanges ranges;
	Vector<bool> model;
	model.resize(60);
	model.fill(false);
	const auto check = [&](int p_op) {
		int count = 0;
		for (int row = 0; row < model.size(); row++) {
			count += model[row] ? 1 : 0;
			if (ranges.has(row) != model[row]) {
				FAIL("row ", row, " differs after operation ", p_op);
			}
		}
		REQUIRE(ranges.get_count() == count);
		REQUIRE(ranges.count_range(0, model.size() - 1) == count);
		int previous_end = -2;
		for (int i = 0; i < ranges.get_range_count(); i++) {
			const DataTableRowRanges::Range range = ranges.get_range(i);
			REQUIRE(range.first <= range.last);
			REQUIRE(range.first > previous_end + 1); // Sorted and not touching.
			previous_end = range.last;
		}
	};
	for (int op = 0; op < 4000; op++) {
		const int rows = model.size();
		switch (next(7)) {
			case 0: {
				const int a = next(rows);
				const int b = MIN(rows - 1, a + next(12));
				ranges.add_range(a, b);
				for (int row = a; row <= b; row++) {
					model.write[row] = true;
				}
			} break;
			case 1: {
				const int a = next(rows);
				const int b = MIN(rows - 1, a + next(12));
				ranges.remove_range(a, b);
				for (int row = a; row <= b; row++) {
					model.write[row] = false;
				}
			} break;
			case 2: {
				if (rows < 200) {
					const int at = next(rows + 1);
					const int count = 1 + next(5);
					ranges.insert_rows(at, count);
					for (int i = 0; i < count; i++) {
						model.insert(at, false);
					}
				}
			} break;
			case 3: {
				if (rows > 10) {
					const int at = next(rows - 1);
					const int count = MIN(1 + next(5), rows - at);
					ranges.remove_rows(at, count);
					for (int i = 0; i < count; i++) {
						model.remove_at(at);
					}
				}
			} break;
			case 4: {
				LocalVector<uint8_t> hidden;
				hidden.resize(rows);
				for (int row = 0; row < rows; row++) {
					hidden[row] = next(4) == 0 ? 1 : 0;
				}
				ranges.remove_where(hidden);
				for (int row = 0; row < rows; row++) {
					if (hidden[row]) {
						model.write[row] = false;
					}
				}
			} break;
			case 5: {
				LocalVector<int32_t> picked;
				for (int i = next(6); i > 0; i--) {
					picked.push_back(next(rows));
				}
				for (const int32_t row : picked) {
					model.write[row] = true;
				}
				ranges.add_rows(picked);
			} break;
			default: {
				const int row = next(rows);
				if (next(2) == 0) {
					ranges.add(row);
					model.write[row] = true;
				} else {
					ranges.remove(row);
					model.write[row] = false;
				}
			} break;
		}
		check(op);
	}
}

} // namespace TestDataTableRowRanges

#endif // ADVANCED_GUI_DISABLED
