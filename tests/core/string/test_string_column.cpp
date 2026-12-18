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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/random_pcg.h"
#include "core/string/string_column.h"
#include "tests/test_utils.h"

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

// The file layout of write_to(): offsets, then bytes.
static bool read_back(const StringColumn &p_column, StringColumn &r_copy) {
	const String path = TestUtils::get_temp_path("string_column.bin");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		p_column.write_to(file);
	}
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(path);
	DirAccess::remove_absolute(path);
	const uint32_t offset_bytes = (p_column.size() + 1) * sizeof(uint32_t);
	REQUIRE((uint32_t)data.size() >= offset_bytes);
	LocalVector<uint32_t> offsets;
	offsets.resize(p_column.size() + 1);
	memcpy(offsets.ptr(), data.ptr(), offset_bytes);
	LocalVector<char> bytes;
	bytes.resize(data.size() - offset_bytes);
	memcpy(bytes.ptr(), data.ptr() + offset_bytes, bytes.size());
	return r_copy.set_compact_data(std::move(offsets), std::move(bytes));
}

TEST_CASE("[StringColumn] write_to() writes the compact layout and does not change the column") {
	StringColumn column;
	column.append("one");
	column.append("two");
	column.append("");
	column.append(U"\u00e4\u20ac\U0001F600");
	column.set(0, "three");
	column.set(1, "2");
	CHECK_FALSE(column.is_compact());
	const uint32_t byte_count = column.get_byte_count();

	StringColumn copy;
	CHECK(read_back(column, copy));
	CHECK(get_all(copy) == get_all(column));
	CHECK(copy.is_compact());
	CHECK_FALSE(column.is_compact());
	CHECK(column.get_byte_count() == byte_count);

	column.compact();
	StringColumn compact_copy;
	CHECK(read_back(column, compact_copy));
	CHECK(get_all(compact_copy) == get_all(column));

	StringColumn empty;
	StringColumn empty_copy;
	CHECK(read_back(empty, empty_copy));
	CHECK(empty_copy.is_empty());
}

TEST_CASE("[StringColumn] Append the rows of another column") {
	StringColumn more;
	more.append("cc");
	more.append("");
	more.append("d");
	StringColumn column;
	column.append_rows(more);
	column.append_rows(StringColumn());
	column.append("e");
	column.append_rows(more);
	CHECK(column.is_compact());
	REQUIRE(column.size() == 7);
	CHECK(column.get(0) == "cc");
	CHECK(column.get(1).is_empty());
	CHECK(column.get(3) == "e");
	CHECK(column.get(4) == "cc");
	CHECK(column.get(6) == "d");

	// A loose column, as the target and as the source.
	column.set(1, "longer");
	REQUIRE_FALSE(column.is_compact());
	column.append_rows(more);
	REQUIRE(column.size() == 10);
	CHECK(column.get(1) == "longer");
	CHECK(column.get(9) == "d");
	more.append_rows(column);
	REQUIRE(more.size() == 13);
	CHECK(more.get(4) == "longer");
	CHECK(more.get(12) == "d");
}

TEST_CASE("[StringColumn] Compact data") {
	StringColumn column;
	column.append("one");
	column.append("two");
	column.set(0, "three");
	StringColumn copy;
	CHECK(read_back(column, copy));
	CHECK(get_all(copy) == Vector<String>({ "three", "two" }));

	StringColumn none;
	CHECK(none.set_compact_data(LocalVector<uint32_t>({ 0 }), LocalVector<char>()));
	CHECK(none.is_empty());

	StringColumn invalid;
	invalid.append("kept?");
	CHECK_FALSE(invalid.set_compact_data(LocalVector<uint32_t>({ 0, 4, 2 }), LocalVector<char>({ 'a', 'b', 'c', 'd' })));
	CHECK(invalid.is_empty());
	CHECK_FALSE(invalid.set_compact_data(LocalVector<uint32_t>({ 0, 9 }), LocalVector<char>({ 'a', 'b' })));
	CHECK_FALSE(invalid.set_compact_data(LocalVector<uint32_t>({ 1, 2 }), LocalVector<char>({ 'a', 'b' })));
	CHECK_FALSE(invalid.set_compact_data(LocalVector<uint32_t>(), LocalVector<char>()));
}

TEST_CASE("[StringColumn] Texts of every UTF-8 width and long texts") {
	const String texts[] = { "ascii", U"\u00e4\u00f6", U"\u20ac\u4e2d", U"\U0001F600\U0001F680", String() };
	StringColumn column;
	for (const String &text : texts) {
		column.append(text);
	}
	String long_ascii;
	for (int i = 0; i < 700; i++) {
		long_ascii += String::chr('a' + i % 26);
	}
	column.append(long_ascii);
	column.append(long_ascii + U"\u00e4");
	for (uint32_t row = 0; row < 5; row++) {
		CHECK(column.get(row) == texts[row]);
	}
	CHECK(column.get(5) == long_ascii);
	CHECK(column.get(6) == long_ascii + U"\u00e4");
	column.set(1, U"\U0001F600");
	column.set(0, U"\u20ac");
	CHECK(column.get(0) == U"\u20ac");
	CHECK(column.get(1) == U"\U0001F600");
}

TEST_CASE("[StringColumn] Last row, removing every row and aliasing") {
	StringColumn column;
	column.append("first");
	column.append("last");
	column.set(1, nullptr, 0);
	CHECK(column.get(1).is_empty());
	CHECK(column.get_length(1) == 0);
	column.set(1, "again");
	CHECK(column.get(1) == "again");

	// A pointer into the column survives the reallocation that growing the column causes.
	column.set(1, column.get_ptr(0), column.get_length(0));
	CHECK(column.get(1) == "first");
	for (int i = 0; i < 200; i++) {
		column.append(column.get_ptr(0), column.get_length(0));
	}
	CHECK(column.size() == 202);
	CHECK(column.get(201) == "first");

	column.remove_rows(0, column.size());
	CHECK(column.is_empty());
	CHECK(column.get_byte_count() == 0);
	CHECK(column.get_memory_usage() < 1024);
	column.append("x");
	CHECK(get_all(column) == Vector<String>({ "x" }));
}

TEST_CASE("[StringColumn] Random operations match a Vector of Strings") {
	RandomPCG rng(530);
	const String pool[] = { "", "a", "abc", "0123456789", U"\u00e4\u00f6\u00fc", U"\u20ac uro", U"\U0001F600 smile", "a longer text with some more characters in it" };
	StringColumn column;
	Vector<String> reference;
	for (int step = 0; step < 2000; step++) {
		const uint32_t size = reference.size();
		const String &text = pool[rng.rand(8)];
		switch (rng.rand(7)) {
			case 0:
				column.append(text);
				reference.push_back(text);
				break;
			case 1:
				if (size > 0) {
					const uint32_t row = rng.rand(size);
					column.set(row, text);
					reference.write[row] = text;
				}
				break;
			case 2: {
				const uint32_t at = rng.rand(size + 1);
				const uint32_t count = rng.rand(4);
				column.insert_rows(at, count);
				for (uint32_t i = 0; i < count; i++) {
					reference.insert(at, String());
				}
			} break;
			case 3:
				if (size > 0) {
					const uint32_t at = rng.rand(size);
					const uint32_t count = rng.rand(MIN(size - at, 4u) + 1);
					column.remove_rows(at, count);
					for (uint32_t i = 0; i < count; i++) {
						reference.remove_at(at);
					}
				}
				break;
			case 4: {
				const uint32_t new_size = rng.rand(size + 3);
				column.resize(new_size);
				reference.resize(new_size);
			} break;
			case 5:
				if (rng.rand(10) == 0) {
					column.compact();
					CHECK(column.is_compact());
					CHECK(column.get_waste() == 0);
				}
				break;
			default:
				if (size > 1) {
					// A text from the column itself.
					const uint32_t from = rng.rand(size);
					const uint32_t row = rng.rand(size);
					column.set(row, column.get_ptr(from), column.get_length(from));
					reference.write[row] = reference[from];
				}
				break;
		}
		REQUIRE(column.size() == (uint32_t)reference.size());
		CHECK(column.get_waste() <= column.get_byte_count() / 2);
		if (step % 50 == 0) {
			for (uint32_t row = 0; row < column.size(); row++) {
				REQUIRE(column.get(row) == reference[row]);
				REQUIRE(column.get_length(row) == (uint32_t)reference[row].utf8().length());
			}
		}
	}
	CHECK(get_all(column) == reference);
	StringColumn copy;
	CHECK(read_back(column, copy));
	CHECK(get_all(copy) == reference);
}

} // namespace TestStringColumn
