/**************************************************************************/
/*  test_record_writers.cpp                                               */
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

TEST_FORCE_LINK(test_record_writers)

#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_schema.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/xml_format.h"
#include "core/io/xml_writer.h"
#include "core/os/memory.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/yaml_records.h"
#endif
#ifdef MODULE_TOML_ENABLED
#include "modules/toml/toml.h"
#endif

namespace TestRecordWriters {

class TableSource : public DataTableRowSource {
	const DataTable &table;

public:
	explicit TableSource(const DataTable &p_table) :
			table(p_table) {}
	virtual int get_column_count() const override { return table.get_column_count(); }
	virtual StringName get_column_name(int p_column) const override { return table.get_column_name(p_column); }
	virtual Variant::Type get_column_type(int p_column) const override { return table.get_column_type(p_column); }
	virtual int get_row_count() const override { return table.get_row_count(); }
	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		if (!table.has_cell(p_row, p_column)) {
			return false;
		}
		r_value = table.get_cell(p_row, p_column);
		return true;
	}
};

TEST_CASE("[RecordWriter] Atomic file, freed writer, errors, close twice, buffer mode") {
	const String path = TestUtils::get_temp_path("record_writer.json");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		file->store_string("old");
	}
	const int live = RecordWindow::live_count.get();
	const uint64_t memory = Memory::get_mem_usage();
	{
		// Freed after one record: the document is closed and complete.
		Ref<JSONRecordWriter> writer = JSONRecordWriter::open(path);
		REQUIRE(writer.is_valid());
		CHECK(FileAccess::get_file_as_string(path) == "old"); // Written to path.tmp until close().
		CHECK(writer->write_record(Dictionary{ { "a", 1 } }) == OK);
	}
	CHECK(JSON::parse_string(FileAccess::get_file_as_string(path)) == Variant(Array{ Dictionary{ { "a", 1.0 } } }));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	{
		// A repeated key: the error stays, the temporary file goes, the file is untouched.
		Ref<JSONRecordWriter> writer = JSONRecordWriter::open(path);
		writer->set_key_column("k");
		CHECK(writer->write_record(Dictionary{ { "k", "a" } }) == OK);
		ERR_PRINT_OFF;
		CHECK(writer->write_record(Dictionary{ { "k", "a" } }) == ERR_INVALID_DATA);
		CHECK(writer->write_record(Dictionary{ { "k", "b" } }) != OK);
		ERR_PRINT_ON;
		CHECK(writer->get_error() == ERR_INVALID_DATA);
		CHECK_FALSE(writer->is_open());
		CHECK(writer->close() == ERR_INVALID_DATA);
		CHECK(writer->close() == ERR_INVALID_DATA);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}
	CHECK(JSON::parse_string(FileAccess::get_file_as_string(path)) == Variant(Array{ Dictionary{ { "a", 1.0 } } }));
	{
		Ref<CSVRecordWriter> writer = CSVRecordWriter::open_buffer();
		writer->set_columns({ "a", "b" });
		CHECK(writer->write_row(Array{ 1, "x, y" }) == OK);
		CHECK(writer->write_record(Dictionary{ { "b", "" } }) == OK);
		CHECK(writer->write_comment("no") == ERR_UNAVAILABLE);
		CHECK(writer->close() == OK);
		CHECK(writer->get_text() == "a,b\n1,\"x, y\"\n,\"\"\n");
		CHECK(writer->get_record_count() == 2);
	}
	{
		// XMLRecordWriter keeps its element API.
		Ref<XMLRecordWriter> writer;
		writer.instantiate();
		writer->begin_element("a");
		writer->write_element("b", "1");
		writer->end_all();
		CHECK(writer->get_output() == "<a>\n  <b>1</b>\n</a>\n");
	}
	CHECK(RecordWindow::live_count.get() == live);
	CHECK(Memory::get_mem_usage() < memory + RecordWindow::CHUNK_SIZE / 4);
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[RecordWriter] Misuse: row without columns, freed CSV writer with columns, clear() of a file writer") {
	// A row without set_columns() is refused, the writer stays usable.
	Ref<CSVRecordWriter> csv = CSVRecordWriter::open_buffer();
	ERR_PRINT_OFF;
	CHECK(csv->write_row(Array{ 1 }) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(csv->is_open());
	csv->set_columns({ "a" });
	CHECK(csv->write_row(Array{ 1 }) == OK);
	// A CSV writer freed without a record writes its header.
	const String path = TestUtils::get_temp_path("record_writer_header.csv");
	{
		Ref<CSVRecordWriter> writer = CSVRecordWriter::open(path);
		writer->set_columns({ "a", "b" });
	}
	CHECK(FileAccess::get_file_as_string(path) == "a,b\n");
	CHECK(DirAccess::remove_absolute(path) == OK);
	// A non-ASCII delimiter cannot be read back: refused.
	Ref<CSV> csv_format;
	csv_format.instantiate();
	csv_format->set_delimiter(String::utf8("ä"));
	Ref<CSVRecordWriter> utf8_writer = CSVRecordWriter::open_buffer(Ref<SerializerOptions>(), csv_format);
	utf8_writer->set_columns({ "a" });
	ERR_PRINT_OFF;
	CHECK(utf8_writer->write_row(Array{ 1 }) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	// clear() on a writer that writes a file does not finalize the file.
	const String xml_path = TestUtils::get_temp_path("record_writer_clear.xml");
	{
		Ref<FileAccess> file = FileAccess::open(xml_path, FileAccess::WRITE);
		file->store_string("old");
	}
	{
		Ref<XMLRecordWriter> writer;
		writer.instantiate();
		CHECK(writer->open_file(xml_path, Ref<SerializerOptions>()) == OK);
		ERR_PRINT_OFF;
		writer->clear();
		ERR_PRINT_ON;
		CHECK(writer->is_open());
		CHECK(FileAccess::get_file_as_string(xml_path) == "old");
		writer->abort("test");
	}
	CHECK(FileAccess::get_file_as_string(xml_path) == "old");
	CHECK_FALSE(FileAccess::exists(xml_path + ".tmp"));
	CHECK(DirAccess::remove_absolute(xml_path) == OK);
}

} // namespace TestRecordWriters
