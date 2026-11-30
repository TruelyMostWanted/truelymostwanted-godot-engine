/**************************************************************************/
/*  test_string_column.cpp                                                */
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

TEST_FORCE_LINK(test_string_column)

#include "core/string/string_column.h"

namespace TestStringColumn {

static Vector<String> get_all(const StringColumn &p_column) {
	Vector<String> result;
	for (uint32_t row = 0; row < p_column.size(); row++) {
		result.push_back(p_column.get(row));
	}
	return result;
}

TEST_CASE("[StringColumn] Append, get and set") {
	StringColumn column;
	CHECK(column.is_empty());
	column.append("Hello");
	column.append(String());
	column.append(U"Grüße, 世界 🙂");
	CHECK(column.size() == 3);
	CHECK(column.get(0) == "Hello");
	CHECK(column.get(1).is_empty());
	CHECK(column.get_length(1) == 0);
	CHECK(column.get(2) == U"Grüße, 世界 🙂");
	CHECK(column.get_length(2) == (uint32_t)String(U"Grüße, 世界 🙂").utf8().length());
	CHECK(column.is_compact());
	CHECK(column.equals(0, "Hello", 5));
	CHECK_FALSE(column.equals(0, "Hell", 4));

	// Same length and the last row: in place, still compact.
	column.set(0, "Howdy");
	column.set(2, "Last row grows");
	CHECK(column.is_compact());
	CHECK(column.get_waste() == 0);
	CHECK(get_all(column) == Vector<String>({ "Howdy", "", "Last row grows" }));

	// Longer in the middle: appended, the old bytes are waste until compaction.
	column.set(1, "Middle");
	CHECK(get_all(column) == Vector<String>({ "Howdy", "Middle", "Last row grows" }));
	column.set(1, "Mid");
	CHECK_FALSE(column.is_compact());
	CHECK(column.get_waste() == 3);
	column.compact();
	CHECK(column.is_compact());
	CHECK(column.get_waste() == 0);
	CHECK(column.get_byte_count() == 5 + 3 + 14);
	CHECK(get_all(column) == Vector<String>({ "Howdy", "Mid", "Last row grows" }));
}

TEST_CASE("[StringColumn] Insert and remove rows") {
	StringColumn column;
	column.append("a");
	column.append("bb");
	column.append("ccc");
	column.insert_rows(1, 2);
	CHECK(get_all(column) == Vector<String>({ "a", "", "", "bb", "ccc" }));
	CHECK(column.is_compact());
	column.set(2, "new");
	column.insert_rows(0, 1);
	CHECK(get_all(column) == Vector<String>({ "", "a", "", "new", "bb", "ccc" }));
	column.remove_rows(1, 3);
	CHECK(get_all(column) == Vector<String>({ "", "bb", "ccc" }));
	column.resize(5);
	CHECK(get_all(column) == Vector<String>({ "", "bb", "ccc", "", "" }));
	column.resize(2);
	CHECK(get_all(column) == Vector<String>({ "", "bb" }));
	column.append("tail");
	CHECK(get_all(column) == Vector<String>({ "", "bb", "tail" }));
	column.compact();
	CHECK(get_all(column) == Vector<String>({ "", "bb", "tail" }));
	column.remove_rows(0, 3);
	CHECK(column.is_empty());
	CHECK(column.get_byte_count() == 0);

	// Removing the last rows of a compact column truncates it.
	column.append("x");
	column.append("yy");
	column.remove_rows(1, 1);
	CHECK(column.is_compact());
	CHECK(column.get_byte_count() == 1);
}

TEST_CASE("[StringColumn] Compacts itself when more than half is waste") {
	StringColumn column;
	for (int i = 0; i < 100; i++) {
		column.append("0123456789");
	}
	CHECK(column.get_byte_count() == 1000);
	// Rewriting every row longer from the front: the buffer never holds much more than twice the texts.
	for (int pass = 0; pass < 3; pass++) {
		for (uint32_t row = 0; row < column.size(); row++) {
			column.set(row, vformat("%s-%d", column.get(row), pass));
			CHECK(column.get_waste() <= column.get_byte_count() / 2);
		}
	}
	CHECK(column.get(42) == "0123456789-0-1-2");
	column.compact();
	CHECK(column.get_byte_count() == 1600);
	CHECK(column.get_memory_usage() == 1600 + 101 * sizeof(uint32_t));
}

TEST_CASE("[StringColumn] Compact data") {
	StringColumn column;
	column.append("one");
	column.append("two");
	column.set(0, "three");
	LocalVector<uint32_t> offsets(column.get_offsets());
	LocalVector<char> bytes(column.get_bytes());
	CHECK(column.is_compact());
	CHECK(offsets.size() == 3);
	CHECK(offsets[2] == 8);

	StringColumn copy;
	CHECK(copy.set_compact_data(std::move(offsets), std::move(bytes)));
	CHECK(get_all(copy) == Vector<String>({ "three", "two" }));

	StringColumn invalid;
	invalid.append("kept?");
	CHECK_FALSE(invalid.set_compact_data(LocalVector<uint32_t>({ 0, 4, 2 }), LocalVector<char>({ 'a', 'b', 'c', 'd' })));
	CHECK(invalid.is_empty());
}

} // namespace TestStringColumn
