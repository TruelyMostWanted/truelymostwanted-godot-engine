/**************************************************************************/
/*  test_csv.h                                                            */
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

#include "../csv_deserializer.h"
#include "../csv_layout_file.h"
#include "../csv_reader.h"
#include "../csv_serializer.h"
#include "../csv_writer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"

namespace TestCSV {

static Dictionary _record(const String &p_id, int p_power) {
	Dictionary record;
	record["id"] = p_id;
	record["power"] = p_power;
	return record;
}

TEST_CASE("[CSV] The reader reads quoted cells, a BOM, CRLF and empty lines") {
	const Ref<CSVReader> reader = CSVReader::open_text(String::utf8("\xEF\xBB\xBFid,note\r\n\r\nsword,\"a,b\"\"c\"\r\nshield,\"two\nlines\"\r\n"));
	REQUIRE(reader->is_open());
	CHECK(reader->get_column_names() == PackedStringArray({ "id", "note" }));
	Dictionary first = reader->read_record();
	CHECK(String(first["note"]) == "a,b\"c");
	Dictionary second = reader->read_record();
	CHECK(String(second["note"]) == "two\nlines");
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
}

TEST_CASE("[CSV] The reader detects the separator") {
	CHECK(CSVReader::open_text("a;b;c\n1;2;3\n")->get_separator() == ";");
	CHECK(CSVReader::open_text("a\tb\n1\t2\n")->get_separator() == "\t");
	CHECK(CSVReader::open_text("a,b\n1,2\n")->get_separator() == ",");
}

TEST_CASE("[CSV] The reader reports errors with line and column") {
	Ref<CSVReader> unclosed = CSVReader::open_text("a,b\n1,\"open\n");
	unclosed->read_record();
	CHECK(unclosed->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(unclosed->get_result()->get_error_line() == 2);
	Ref<CSVReader> duplicate = CSVReader::open_text("Grid_Size,gridSize\n1,2\n");
	CHECK_FALSE(duplicate->is_open());
	CHECK(duplicate->get_result()->get_error() == ERR_DUPLICATE_SYMBOL);
	Ref<CSVReader> wide = CSVReader::open_text("a\n1,2\n");
	wide->read_record();
	CHECK(wide->get_result()->get_error() == ERR_INVALID_DATA);
	Ref<CSVOptions> no_layout;
	no_layout.instantiate();
	no_layout->set_header(false);
	CHECK(CSVReader::open_text("1,2\n", no_layout)->get_result()->get_error() == ERR_UNCONFIGURED);
}

TEST_CASE("[CSV] The writer quotes whole cells and refuses nested values") {
	Ref<CSVWriter> writer = CSVWriter::open_text();
	Dictionary record = _record("a,b", 1);
	record["note"] = " padded";
	CHECK(writer->write_record(record) == OK);
	CHECK(writer->close() == OK);
	CHECK(writer->get_text() == "id,power,note\n\"a,b\",1,\" padded\"\n");
	Ref<CSVWriter> nested = CSVWriter::open_text();
	Dictionary bad;
	bad["inner"] = Dictionary();
	CHECK(nested->write_record(bad) == ERR_INVALID_DATA);
}

TEST_CASE("[CSV] Records round trip without a type marker") {
	Array records;
	records.push_back(_record("sword", 3));
	records.push_back(_record("shield", 5));
	const String text = CSVSerializer::serialize(records);
	CHECK(text == "id,power\nsword,3\nshield,5\n");
	CHECK_FALSE(text.contains("$type"));
	Array back = CSVDeserializer::deserialize(text);
	REQUIRE(back.size() == 2);
	CHECK(String(Dictionary(back[1])["power"]) == "5");
}

TEST_CASE("[CSV] A reserved column name stops the call and names the variable") {
	Array records;
	Dictionary record;
	record["index"] = 1;
	records.push_back(record);
	const Ref<DataResult> result = CSVSerializer::try_serialize(records);
	CHECK(result->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(result->get_error_variable() == "index");
	CHECK(result->get_value().get_type() == Variant::NIL);
}

TEST_CASE("[CSV] A list of objects is its own table") {
	Array effects;
	effects.push_back(_record("burn", 2));
	Dictionary item = _record("sword", 3);
	item["effects"] = effects;
	Array records;
	records.push_back(item);
	CHECK(CSVSerializer::try_serialize(records)->get_error() == ERR_INVALID_PARAMETER);
	const Dictionary tables = CSVSerializer::serialize_tables(records);
	REQUIRE(tables.has("data"));
	REQUIRE(tables.has("data.effects"));
	CHECK(String(tables["data.effects"]).begins_with("parent,id,power\n0,burn,2\n"));
	Array target;
	CHECK(CSVDeserializer::deserialize_tables_into(tables, target) == OK);
	REQUIRE(target.size() == 1);
	CHECK(Array(Dictionary(target[0])["effects"]).size() == 1);
}

TEST_CASE("[CSV] Files: the main file and the inner file are written together") {
	const String path = "user://csv_test_items.csv";
	Array effects;
	effects.push_back(_record("burn", 2));
	Dictionary item = _record("sword", 3);
	item["effects"] = effects;
	Array records;
	records.push_back(item);
	CHECK(CSVSerializer::serialize_to_file(path, records) == OK);
	CHECK(FileAccess::exists(path));
	CHECK(FileAccess::exists("user://csv_test_items.effects.csv"));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute("user://csv_test_items.effects.csv");
}

TEST_CASE("[CSV] A layout file round trips") {
	const String data_path = "user://csv_test_layout.csv";
	Dictionary record;
	record["id"] = "x";
	record["grid"] = 1;
	Ref<DataLayout> layout = DataLayout::create_from_record(record);
	REQUIRE(layout.is_valid());
	CHECK(CSVLayoutFile::save(data_path, layout) == OK);
	CHECK(CSVLayoutFile::exists(data_path));
	const Ref<DataResult> loaded = CSVLayoutFile::load(data_path);
	REQUIRE(loaded->is_ok());
	const Ref<DataLayout> back = loaded->get_value();
	CHECK(back->get_columns().size() == layout->get_columns().size());
	DirAccess::remove_absolute(CSVLayoutFile::get_path(data_path));
}

TEST_CASE("[CSV] CSVOptions refuses a bad separator") {
	Ref<CSVOptions> options;
	options.instantiate();
	ERR_PRINT_OFF;
	options->set_separator("ab");
	options->set_separator("\"");
	ERR_PRINT_ON;
	CHECK(options->get_separator() == "");
	options->set_separator(";");
	CHECK(options->get_separator() == ";");
}

} // namespace TestCSV
