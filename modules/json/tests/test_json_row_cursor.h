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

#include "../json_reader.h"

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

// What the table holds: the columns with their types, values and absent cells.
static String describe_table(const Ref<DataTable> &p_table) {
	String text = vformat("rows %d key %s", p_table->get_row_count(), p_table->get_key_column());
	for (int column = 0; column < p_table->get_column_count(); column++) {
		text += vformat("\n%s %d:", p_table->get_column_name(column), p_table->get_column_type(column));
		for (int row = 0; row < p_table->get_row_count(); row++) {
			const Variant cell = p_table->get_cell(row, column);
			text += p_table->has_cell(row, column) ? vformat(" %d=%s", cell.get_type(), DataTable::value_to_text(cell)) : String(" -");
		}
	}
	return text;
}

// Reads the text with read_rows() (typed cells) and with read_chunk() and append_chunk() (a Variant per cell), `p_step` rows
// at a time: both must give the same table and the same error. Returns the table.
static Ref<DataTable> read_both_ways(const String &p_text, int p_step, const Ref<DataLayout> &p_layout, const Dictionary &p_columns, Error &r_error) {
	const JSONRowFile file(p_text);
	Ref<DataTable> tables[2];
	Error errors[2] = { OK, OK };
	for (int way = 0; way < 2; way++) {
		tables[way].instantiate();
		tables[way]->add_columns(p_columns);
		Ref<DataTableReader> reader;
		reader.instantiate();
		ERR_PRINT_OFF;
		errors[way] = reader->open(file.path, p_layout);
		while (errors[way] == OK) {
			if (way == 0) {
				errors[way] = reader->read_rows(tables[way], p_step);
			} else {
				DataTableChunk chunk;
				errors[way] = reader->read_chunk(chunk, p_step);
				if (chunk.rows > 0) {
					reader->append_chunk(tables[way], chunk);
				}
			}
		}
		ERR_PRINT_ON;
	}
	CHECK(errors[0] == errors[1]);
	CHECK(describe_table(tables[0]) == describe_table(tables[1]));
	r_error = errors[0];
	return tables[0];
}

TEST_CASE("[JSONReader][RowCursor] Typed cells give the same table as cells read one by one") {
	const char *texts[] = {
		// Every column type, spaces and line breaks between the tokens.
		"[{\"i\":1,\"f\":1.5,\"b\":true,\"s\":\"x\"},\r\n { \"i\" : -2 ,\n\"f\":2e3,\"b\" :false,\"s\":\"\" } ]",
		// Null, missing and extra keys, a column without any value, a column that appears late.
		"[{\"a\":1,\"b\":null},{\"b\":\"x\"},{},{\"c\":true,\"a\":3,\"n\":null},{\"late\":0.5}]",
		// Mixed cells: numbers, number and text, bool and number, text and bool, in both orders.
		"[{\"n\":1,\"t\":1,\"b\":true,\"x\":\"s\"},{\"n\":1.5,\"t\":\"s\",\"b\":3,\"x\":true},{\"n\":2,\"t\":2.5,\"b\":false,\"x\":7}]",
		// Nested values, alone and next to plain ones.
		"[{\"l\":[1,2],\"m\":1},{\"l\":{\"x\":1},\"m\":[3]},{\"l\":4,\"m\":null}]",
		// Keys twice: another type, null, a text.
		"[{\"a\":1,\"a\":\"x\",\"b\":\"y\",\"b\":null},{\"a\":\"z\",\"c\":1,\"c\":2}]",
		// Escapes, texts outside ASCII, large numbers.
		"[{\"s\":\"a\\n\\u00e9\",\"n\":9223372036854775807},{\"s\":\"Gr\xC3\xB6\xC3\x9Fi\",\"n\":1234567890123456789}]",
		// Errors: the rows before are in the table.
		"[{\"a\":1},{\"a\":2,\"new\":1,}]",
		"[{\"a\":1},{\"a\":2,\"a\":@}]",
		"[{\"a\":1},7]",
		"{\"hero\":{\"hp\":1},\"orc\":{\"hp\":2.5}}",
	};
	Ref<DataLayout> layout;
	layout.instantiate();
	TypedArray<DataLayoutColumn> fields;
	const Variant::Type types[] = { Variant::INT, Variant::FLOAT, Variant::BOOL, Variant::STRING, Variant::STRING_NAME };
	const char *names[] = { "a", "n", "b", "t", "s" };
	for (int i = 0; i < 5; i++) {
		Ref<DataLayoutColumn> field;
		field.instantiate();
		field->set_name(names[i]);
		field->set_value_type(types[i]);
		fields.push_back(field);
	}
	layout->set_columns(fields);
	Dictionary columns;
	columns["a"] = Variant::STRING;
	columns["n"] = Variant::INT;
	columns["own"] = Variant::FLOAT;
	for (const char *text : texts) {
		for (const int step : { 1, 2, 100 }) {
			INFO(text);
			Error error = OK;
			read_both_ways(String::utf8(text), step, Ref<DataLayout>(), Dictionary(), error);
			read_both_ways(String::utf8(text), step, layout, Dictionary(), error);
			read_both_ways(String::utf8(text), step, Ref<DataLayout>(), columns, error);
		}
	}

	Error error = OK;
	Ref<DataTable> table = read_both_ways(texts[0], 100, Ref<DataLayout>(), Dictionary(), error);
	CHECK(error == ERR_FILE_EOF);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_column_type(1) == Variant::FLOAT);
	CHECK(table->get_column_type(2) == Variant::BOOL);
	CHECK(table->get_column_type(3) == Variant::STRING);
	CHECK(table->get_cell(1, 1) == Variant(2000.0));
	// A text that is no int is absent in an int column.
	table = read_both_ways(texts[4], 100, layout, Dictionary(), error);
	CHECK_FALSE(table->has_cell(0, table->find_column("a")));
	table = read_both_ways(texts[6], 100, Ref<DataLayout>(), Dictionary(), error);
	CHECK(error == ERR_PARSE_ERROR);
	CHECK(table->get_row_count() == 1);
	CHECK(table->find_column("new") == -1);
}

TEST_CASE("[JSONReader][RowCursor] Typed cells at every place of the chunk border, texts after other rows") {
	// The second row crosses the border of the 64 KiB chunk at each of its bytes.
	const String row = ",\n{\"id\": 12345, \"text\": \"abc\", \"w\": -1.25, \"b\": false}";
	for (int shift = 0; shift <= row.length(); shift++) {
		const String text = "[{\"id\": 1, \"text\": \"" + String("x").repeat(65536 - 24 - shift) + "\"}" + row + row + "]";
		const JSONRowFile file(text);
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(file.path) == OK);
		Ref<DataTable> table;
		table.instantiate();
		CHECK(reader->read_rows(table, 2) == OK);
		CHECK(reader->read_rows(table, 2) == ERR_FILE_EOF);
		REQUIRE(table->get_row_count() == 3);
		for (int i = 1; i < 3; i++) {
			CHECK(table->get_cell(i, 0) == Variant(12345));
			CHECK(String(table->get_cell(i, 1)) == "abc");
			CHECK(table->get_cell(i, 2) == Variant(-1.25));
			CHECK(table->get_cell(i, 3) == Variant(false));
		}
		CHECK_FALSE(table->has_cell(0, 2));
	}
}

TEST_CASE("[JSONReader][RowCursor] An empty key and keys that are equal after decoding") {
	Error error = OK;
	// No column can have an empty name: its cells are left out, as with append_chunk().
	Ref<DataTable> table = read_both_ways("[{\"a\":1,\"\":2},{\"a\":5}]", 100, Ref<DataLayout>(), Dictionary(), error);
	CHECK(error == ERR_FILE_EOF);
	REQUIRE(table->get_row_count() == 2);
	CHECK(table->get_cell(0, 0) == Variant(1));
	CHECK(table->get_cell(1, 0) == Variant(5));
	table->add_row();
	CHECK_FALSE(table->has_cell(2, 0));
	for (const char *text : { "[{\"\":1},{\"\":2}]", "[{\"a\":\"x\",\"\":\"longer\"},{\"a\":\"y\"},{\"\":\"z\"}]", "[{\"a\":1,\"\":2.5},{\"a\":5}]" }) {
		INFO(text);
		read_both_ways(text, 100, Ref<DataLayout>(), Dictionary(), error);
		read_both_ways(text, 1, Ref<DataLayout>(), Dictionary(), error);
	}

	Ref<JSONReader> reader = JSONReader::open_text("[{\"\":1},{\"\":2},{\"\":3,\"\":4}]");
	const Array records = reader->read_records(3);
	REQUIRE(records.size() == 3);
	CHECK(Dictionary(records[1])[""] == Variant(2));
	CHECK(Dictionary(records[2])[""] == Variant(4));
	LocalVector<JSONReader::RowEntry> entries;
	LocalVector<char> texts;
	Variant other;
	reader = JSONReader::open_text("[{\"\":1},{\"\":\"\"},{\"\\u0061\":1,\"a\":2}]");
	for (int i = 0; i < 3; i++) {
		REQUIRE(reader->read_row_entries(entries, other, &texts) == 1);
		REQUIRE(entries.size() == 1); // The escaped `a` is the plain one.
	}
	CHECK(entries[0].value == Variant(2));
	CHECK(reader->get_result()->get_warnings().size() == 1);

	// FF and FE are both U+FFFD: one key, the last value (null) wins.
	const char bytes[] = "[{\"\xFF\":1,\"\xFE\":null}]";
	PackedByteArray data;
	data.resize(sizeof(bytes) - 1);
	memcpy(data.ptrw(), bytes, sizeof(bytes) - 1);
	const JSONRowFile file(data);
	ERR_PRINT_OFF;
	reader = JSONReader::open(file.path);
	REQUIRE(reader->read_row_entries(entries, other, &texts) == 1);
	ERR_PRINT_ON;
	REQUIRE(entries.size() == 1);
	CHECK_FALSE(entries[0].is_text);
	CHECK(entries[0].value == Variant());
	CHECK(reader->get_result()->get_warnings().size() == 1);
}

TEST_CASE("[JSONReader][RowCursor] Rows with many keys, in other orders and next to nested objects") {
	String text = "[";
	for (int row = 0; row < 6; row++) {
		text += row == 0 ? "{" : ",{";
		text += vformat("\"id\":%d,\"nested\":{", row);
		for (int i = 0; i < 100; i++) {
			text += vformat("%s\"n%d\":%d", i == 0 ? "" : ",", row * 100 + i, i);
		}
		text += "}";
		for (int i = 0; i < 300; i++) {
			const int key = row % 2 == 0 ? i : 299 - i;
			if (key % 7 != row) {
				text += vformat(",\"k%d\":%d", key, key * 10 + row);
			}
		}
		text += "}";
	}
	Error error = OK;
	const Ref<DataTable> table = read_both_ways(text + "]", 4, Ref<DataLayout>(), Dictionary(), error);
	CHECK(error == ERR_FILE_EOF);
	REQUIRE(table->get_row_count() == 6);
	CHECK(table->get_column_count() == 302);
	CHECK(table->get_cell(3, table->find_column("k299")) == Variant(2993));
	CHECK_FALSE(table->has_cell(5, table->find_column("k299")));
}

TEST_CASE("[JSONReader] An error after entries read in one run has the line, column and key of the value") {
	LocalVector<JSONReader::RowEntry> entries;
	LocalVector<char> texts;
	Variant other;
	const String text = String::utf8("[{\"a\": \"\xC3\xB6\",\n \"\xC3\xB6\": 1, \"c\": 2, \"bad\": trux}]");
	for (LocalVector<char> *run : { (LocalVector<char> *)nullptr, &texts }) {
		Ref<JSONReader> reader = JSONReader::open_text(text);
		CHECK(reader->read_row_entries(entries, other, run) == 0);
		CHECK(reader->get_result()->get_error() == ERR_PARSE_ERROR);
		CHECK(reader->get_result()->get_error_line() == 2);
		CHECK(reader->get_result()->get_error_column() == 28);
		CHECK(reader->get_result()->get_error_variable() == "bad");
	}
}

TEST_CASE("[JSONReader][RowCursor] A number outside float warns once, also when its entry is read again") {
	struct WarningCounter {
		ErrorHandlerList handler;
		int count = 0;
		static void count_message(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
			if (p_type == ERR_HANDLER_WARNING && String::utf8(p_error).contains("Exponent too high")) {
				((WarningCounter *)p_self)->count++;
			}
		}
	};
	LocalVector<JSONReader::RowEntry> entries;
	LocalVector<char> texts;
	Variant other;
	for (const char *text : { "[{\"a\":1e99999}]", "[{\"a\":1,\"a\":1e99999}]", "[{\"a\":1e99999 5}]" }) {
		WarningCounter counter;
		counter.handler.errfunc = &WarningCounter::count_message;
		counter.handler.userdata = &counter;
		Ref<JSONReader> reader = JSONReader::open_text(text);
		add_error_handler(&counter.handler);
		ERR_PRINT_OFF;
		reader->read_row_entries(entries, other, &texts);
		ERR_PRINT_ON;
		remove_error_handler(&counter.handler);
		CHECK_MESSAGE(counter.count == 1, text);
	}
	// Three digits that a float can hold: the same value without a warning.
	Ref<JSONReader> reader = JSONReader::open_text("[{\"a\":1.5e-300,\"b\":2e200}]");
	REQUIRE(reader->read_row_entries(entries, other, &texts) == 1);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].value == Variant(String("1.5e-300").to_float()));
	CHECK(entries[1].value == Variant(String("2e200").to_float()));
}

TEST_CASE("[JSONReader][RowCursor] The cells of an empty key are left out with one warning") {
	struct MessageCounter {
		ErrorHandlerList handler;
		int warnings = 0;
		int errors = 0;
		static void count_message(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
			MessageCounter *self = (MessageCounter *)p_self;
			(p_type == ERR_HANDLER_WARNING ? self->warnings : self->errors)++;
		}
		MessageCounter() {
			handler.errfunc = &MessageCounter::count_message;
			handler.userdata = this;
			add_error_handler(&handler);
			ERR_PRINT_OFF;
		}
		~MessageCounter() {
			ERR_PRINT_ON;
			remove_error_handler(&handler);
		}
	};
	String many = "[{\"\":0,\"a\":0}";
	for (int i = 1; i < 500; i++) {
		many += vformat(",{\"a\":%d,\"\":\"x\"}", i);
	}
	many += "]";
	for (const String &text : { String("[{\"\":1}]"), many }) {
		const bool is_many = text == many;
		const JSONRowFile file(text);
		for (int way = 0; way < 3; way++) { // Typed cells, chunks, dictionaries.
			CAPTURE(is_many);
			CAPTURE(way);
			Ref<DataTable> table;
			table.instantiate();
			Ref<DataTableReader> reader;
			reader.instantiate();
			bool left_out = true;
			MessageCounter counter;
			Error error = reader->open(file.path);
			while (error == OK) {
				if (way == 0) {
					error = reader->read_rows(table, 100);
				} else if (way == 1) {
					DataTableChunk chunk;
					error = reader->read_chunk(chunk, 100);
					if (chunk.rows > 0) {
						reader->append_chunk(table, chunk);
					}
				} else {
					left_out = left_out && !reader->read_row().has("");
					error = reader->is_eof() ? ERR_FILE_EOF : OK;
				}
			}
			CHECK(error == ERR_FILE_EOF);
			CHECK(counter.warnings == 1);
			CHECK(counter.errors == 0);
			CHECK(left_out);
			CHECK(reader->get_row_index() == (is_many ? 500 : 1));
			if (way < 2) {
				CHECK(table->get_row_count() == (is_many ? 500 : 1));
				CHECK(table->get_column_count() == (is_many ? 1 : 0));
			}
			if (way < 2 && is_many) {
				CHECK(table->get_column_name(0) == StringName("a"));
				CHECK(table->get_cell(0, 0) == Variant(0));
				CHECK(table->get_cell(499, 0) == Variant(499));
			}
		}
	}
}

TEST_CASE("[JSONReader][RowCursor] REQ-28: A null between the rows is an error with its line, not the end") {
	const JSONRowFile file("[{\"a\":1},\nnull,\n{\"a\":2}]");
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(file.path) == OK);
	CHECK(reader->read_row().size() == 1);
	CHECK_FALSE(reader->is_eof());
	ERR_PRINT_OFF;
	CHECK(reader->read_row().is_empty());
	ERR_PRINT_ON;
	CHECK_MESSAGE(reader->get_error_message().contains("Line 2: row 2 is null, not an object."), reader->get_error_message());
}

} // namespace TestJSONRowCursor
