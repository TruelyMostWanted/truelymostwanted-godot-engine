/**************************************************************************/
/*  test_json_row_cursor.h                                                */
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

#include "core/io/data_table.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include <cmath>

// The rows of a .json file through DataTableReader (json_row_cursor.cpp). Ported from the tests of the old JSON record reader (#879).
namespace TestJSONRowCursor {

struct JSONRowFile {
	String path;

	explicit JSONRowFile(const PackedByteArray &p_bytes) {
		path = TestUtils::get_temp_path("json_row_cursor.json");
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(p_bytes);
	}
	explicit JSONRowFile(const String &p_text) :
			JSONRowFile(p_text.to_utf8_buffer()) {}
	~JSONRowFile() { DirAccess::remove_absolute(path); }
};

// Every row of the text; `r_error` is the error of the reader or OK.
static Array read_json_rows(const String &p_text, Error &r_error) {
	const JSONRowFile file(p_text);
	Ref<DataTableReader> reader;
	reader.instantiate();
	Array rows;
	ERR_PRINT_OFF;
	r_error = reader->open(file.path);
	while (r_error == OK && !reader->is_eof()) {
		const Dictionary row = reader->read_row();
		r_error = row.is_empty() ? ERR_PARSE_ERROR : OK;
		if (r_error == OK) {
			rows.push_back(row);
		}
	}
	ERR_PRINT_ON;
	return rows;
}

TEST_CASE("[JSONReader][RowCursor] Values keep their type, escapes are decoded, null is an absent cell") {
	Error error = OK;
	Array rows = read_json_rows("[{\"a\":1,\"b\":\"x\\\"y\\\\z\\n\\u00e9\\ud83d\\ude00\",\"c\":true,\"d\":null,\"e\":-2.5e3},{\"a\":2,\"b\":\"\",\"c\":false}]", error);
	REQUIRE(error == OK);
	REQUIRE(rows.size() == 2);
	const Dictionary first = rows[0];
	CHECK(first["a"] == Variant(1));
	CHECK(String(first["b"]) == String::utf8("x\"y\\z\n\xC3\xA9\xF0\x9F\x98\x80"));
	CHECK(first["c"] == Variant(true));
	CHECK_FALSE(first.has("d"));
	CHECK(first["e"] == Variant(-2500.0));
	CHECK(String(Dictionary(rows[1])["b"]).is_empty());

	// Nested values stay one cell.
	rows = read_json_rows("[\r\n  {\"a\": 1, \"n\": {\"x\": 1}},\r\n  {\"a\": 2, \"n\": [1, 2]}\r\n]\r\n", error);
	REQUIRE(rows.size() == 2);
	CHECK(Dictionary(Dictionary(rows[0])["n"])["x"] == Variant(1));
	CHECK(Array(Dictionary(rows[1])["n"]).size() == 2);

	// A number with a fraction or an exponent is a float, with spaces and signs.
	rows = read_json_rows("[{\"a\": 1, \"b\": -1.5, \"c\" : 2e3 ,\"d\":0.1,\"e\":1E-2},{\"a\":-3,\"b\":0.0,\"c\":-0.0,\"d\":123456789012345.5,\"e\":1.5e+300}]", error);
	REQUIRE(error == OK);
	REQUIRE(rows.size() == 2);
	const Dictionary numbers = rows[0];
	CHECK(numbers["a"].get_type() == Variant::INT);
	CHECK(numbers["c"] == Variant(2000.0));
	CHECK(numbers["d"] == Variant(0.1));
	CHECK(numbers["e"] == Variant(0.01));
	const Dictionary large = rows[1];
	CHECK(std::signbit(double(large["c"])));
	CHECK(large["d"] == Variant(123456789012345.5));
	CHECK(large["e"] == Variant(1.5e+300));
}

TEST_CASE("[JSONReader][RowCursor] A list below one key, a byte order mark, names outside ASCII, no final line break") {
	Error error = OK;
	Array rows = read_json_rows("{\"Items\":[{\"a\":1.5,\"b\":\"x\"},{\"a\":2,\"b\":\"y\"}]}", error);
	REQUIRE(rows.size() == 2);
	CHECK(String(Dictionary(rows[1])["b"]) == "y");

	rows = read_json_rows(String::utf8("\xEF\xBB\xBF[{\"Gr\xC3\xB6\xC3\x9F"
									   "e\": 3}]"),
			error);
	REQUIRE(rows.size() == 1);
	CHECK(Dictionary(rows[0])[String::utf8("Gr\xC3\xB6\xC3\x9F"
										   "e")] == Variant(3));

	rows = read_json_rows("[]", error);
	CHECK(error == OK);
	CHECK(rows.is_empty());
}

TEST_CASE("[JSONReader][RowCursor] Records longer than the chunk of the reader") {
	String text = "[";
	for (int i = 0; i < 4; i++) {
		text += vformat("%s{\"id\": %d, \"text\": \"%s\"}", i > 0 ? ",\n" : "", i, String("abcdefgh").repeat(12000));
	}
	Error error = OK;
	const Array rows = read_json_rows(text + "]", error);
	REQUIRE(error == OK);
	REQUIRE(rows.size() == 4);
	CHECK(Dictionary(rows[3])["id"] == Variant(3));
	CHECK(String(Dictionary(rows[3])["text"]).length() == 96000);
}

TEST_CASE("[JSONReader][RowCursor] Seek goes forward, back and refuses a row after the end") {
	const JSONRowFile file(String("[{\"a\": 1}, {\"a\": 2}, {\"a\": 3}]"));
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(file.path) == OK);
	CHECK(reader->get_row_count() == -1);
	CHECK(reader->read_row()["a"] == Variant(1));
	CHECK(reader->seek_row(2) == OK);
	CHECK(reader->read_row()["a"] == Variant(3));
	CHECK(reader->is_eof());
	CHECK(reader->seek_row(0) == OK);
	CHECK(reader->read_row()["a"] == Variant(1));
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(7) != OK);
	ERR_PRINT_ON;
	CHECK(reader->read_row()["a"] == Variant(2)); // The reader stays at its row.
	reader->close();
}

TEST_CASE("[JSONReader][RowCursor] A broken file gives the rows before the error, then fails") {
	struct Case {
		const char *text;
		int rows;
	};
	const Case cases[] = {
		{ "[{\"a\":1},{\"a\":2,]", 1 },
		{ "[{\"a\":1},{\"a\":\"unclosed}]", 1 },
		{ "[{\"a\":1},{\"a\":", 1 },
		{ "[{\"a\":trux},{\"a\":2}]", 0 },
		{ "[{\"a\":1},7]", 1 }, // Not an object.
	};
	for (const Case &test_case : cases) {
		Error error = OK;
		const Array rows = read_json_rows(test_case.text, error);
		CHECK_MESSAGE(error != OK, test_case.text);
		CHECK_MESSAGE(rows.size() == test_case.rows, test_case.text);
	}
}

} // namespace TestJSONRowCursor
