/**************************************************************************/
/*  test_record_readers.cpp                                               */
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

TEST_FORCE_LINK(test_record_readers)

#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/record_reader.h"
#include "core/io/xml_reader.h"
#include "core/os/memory.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/yaml_records.h"
#endif
#ifdef MODULE_TOML_ENABLED
#include "modules/toml/toml_records.h"
#endif

namespace TestRecordReaders {

struct ReaderCase {
	DataTable::Format format;
	const char *extension;
	Ref<RecordReader> (*create)();
	// A file whose second record is broken.
	const char *broken;
};

template <typename T>
static Ref<RecordReader> _create() {
	Ref<T> reader;
	reader.instantiate();
	return reader;
}

static LocalVector<ReaderCase> reader_cases() {
	LocalVector<ReaderCase> cases;
	cases.push_back({ DataTable::FORMAT_CSV, "csv", &_create<CSVReader>, "Id,Name\n1,a\n2,\"b\n" });
	cases.push_back({ DataTable::FORMAT_INI, "ini", &_create<INIReader>, "[Items.0]\nId=1\n[Items.1\nId=2\n" });
	cases.push_back({ DataTable::FORMAT_XML, "xml", &_create<XMLReader>, "<Items><Item Id=\"1\"/><Item Id=\"2\">" });
	cases.push_back({ DataTable::FORMAT_JSON, "json", &_create<JSONReader>, "[{\"Id\": 1}, {\"Id\": 2,]" });
#ifdef MODULE_YAML_ENABLED
	cases.push_back({ DataTable::FORMAT_YAML, "yaml", &_create<YAMLReader>, "Items:\n  - Id: 1\n  - Id: [2\n" });
#endif
#ifdef MODULE_TOML_ENABLED
	cases.push_back({ DataTable::FORMAT_TOML, "toml", &_create<TOMLReader>, "[[Items]]\nId = 1\n\n[[Items]]\nId = = 2\n" });
#endif
	return cases;
}

static Ref<DataTable> make_items(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->set_row_name("Item");
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Price", Variant::FLOAT);
	for (int row = 0; row < p_rows; row++) {
		table->add_row(Dictionary{ { "Id", row }, { "Name", vformat("Item \"%d\", <b>", row) }, { "Price", row * 0.5 } });
	}
	return table;
}

static String write_file(const String &p_name, const PackedByteArray &p_bytes) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
	return path;
}

// Nothing is left behind: no open record file, the buffers are freed, the file can be removed.
struct LeakCheck {
	int live = RecordWindow::live_count.get();
	uint64_t memory = Memory::get_mem_usage();
	void check(const String &p_path) const {
		CHECK(RecordWindow::live_count.get() == live);
		// Less than one chunk: the 64 KiB windows and the record buffers are gone.
		CHECK(Memory::get_mem_usage() < memory + RecordWindow::CHUNK_SIZE / 4);
		if (!p_path.is_empty()) {
			CHECK(DirAccess::remove_absolute(p_path) == OK);
		}
	}
};

static Error open_reader(const Ref<RecordReader> &p_reader, const String &p_path, const PackedByteArray *p_bytes) {
	return p_bytes ? p_reader->open_bytes(*p_bytes, Ref<SerializerOptions>()) : p_reader->open_file(p_path, Ref<SerializerOptions>());
}

TEST_CASE("[RecordReader] Every format: full read, early stop, broken record, close, reopen, file and buffer") {
	const Ref<DataTable> items = make_items(3000);
	for (const ReaderCase &reader_case : reader_cases()) {
		INFO(DataTable::get_format_name(reader_case.format));
		const PackedByteArray bytes = items->to_bytes(reader_case.format);
		REQUIRE_FALSE(bytes.is_empty());
		for (int buffer = 0; buffer < 2; buffer++) {
			const char *source = buffer ? "buffer" : "file";
			INFO(source);
			const String name = vformat("record_reader_%d.%s", buffer, reader_case.extension);
			{
				// Full read, then a seek back after the end reopens the source.
				const String path = write_file(name, bytes);
				LeakCheck leaks;
				{
					Ref<RecordReader> reader = reader_case.create();
					REQUIRE(open_reader(reader, path, buffer ? &bytes : nullptr) == OK);
					CHECK(reader->is_streamed());
					if (reader_case.format != DataTable::FORMAT_CSV && reader_case.format != DataTable::FORMAT_JSON) {
						CHECK(reader->get_table_name() == "Items");
					}
					const Dictionary first = reader->read_record();
					CHECK(int(first["Id"]) == 0);
					CHECK(String(first["Name"]) == "Item \"0\", <b>");
					int count = 1;
					while (!reader->is_eof()) {
						const Dictionary record = reader->read_record();
						CHECK(int(record["Id"]) == count);
						count++;
					}
					CHECK(count == 3000);
					CHECK(reader->get_error() == OK);
					CHECK(reader->count_records() == 3000);
					CHECK(reader->seek_record(2500) == OK);
					CHECK(int(reader->read_record()["Id"]) == 2500);
					CHECK(reader->seek_record(10) == OK);
					CHECK(int(reader->read_record()["Id"]) == 10);
					CHECK(reader->seek_record(3001) == ERR_FILE_EOF);
					reader->close();
					reader->close(); // Twice is harmless.
					CHECK_FALSE(reader->is_open());
					ERR_PRINT_OFF;
					CHECK(reader->read_record().is_empty());
					ERR_PRINT_ON;
					// Reopen the same object.
					REQUIRE(open_reader(reader, path, buffer ? &bytes : nullptr) == OK);
					CHECK(reader->skip_records(2) == OK);
					CHECK(int(reader->read_record()["Id"]) == 2);
				}
				leaks.check(path);
			}
			{
				// Stop after one record: freeing the reader closes the file.
				const String path = write_file(name, bytes);
				LeakCheck leaks;
				{
					Ref<RecordReader> reader = reader_case.create();
					REQUIRE(open_reader(reader, path, buffer ? &bytes : nullptr) == OK);
					CHECK_FALSE(reader->read_record().is_empty());
				}
				leaks.check(path);
			}
			{
				// A broken record: the error is kept, the file is released at once.
				PackedByteArray broken;
				const CharString text = String(reader_case.broken).utf8();
				broken.resize(text.length());
				memcpy(broken.ptrw(), text.get_data(), text.length());
				const String path = write_file(name, broken);
				LeakCheck leaks;
				{
					Ref<RecordReader> reader = reader_case.create();
					ERR_PRINT_OFF;
					LocalVector<StringName> names;
					DataTableRowCapture capture(names);
					Error err = open_reader(reader, path, buffer ? &broken : nullptr);
					while (err == OK) {
						err = reader->read_into(capture);
					}
					ERR_PRINT_ON;
					CHECK(err != ERR_FILE_EOF);
					CHECK(reader->get_error() != OK);
					CHECK(reader->get_error_line() > 0);
					CHECK_FALSE(reader->get_error_message().is_empty());
				}
				leaks.check(path);
			}
		}
	}
}

TEST_CASE("[RecordReader] Through the codecs and DataTableReader") {
	const Ref<DataTable> items = make_items(50);
	for (const ReaderCase &reader_case : reader_cases()) {
		INFO(DataTable::get_format_name(reader_case.format));
		const String path = TestUtils::get_temp_path(vformat("record_codec.%s", reader_case.extension));
		LeakCheck leaks;
		{
			REQUIRE(items->save(path) == OK);
			const Ref<DataTable> loaded = DataTable::load_table(path, items->get_schema());
			REQUIRE(loaded.is_valid());
			CHECK(loaded->get_row_count() == 50);
			CHECK(String(loaded->get_cell(49, 1)) == "Item \"49\", <b>");
			Ref<DataTableReader> reader;
			reader.instantiate();
			REQUIRE(reader->open(path, Ref<SerializerOptions>(), items->get_schema()) == OK);
			CHECK(int(reader->read_row()["Id"]) == 0);
			CHECK(reader->seek_row(40) == OK);
			CHECK(int(reader->read_row()["Id"]) == 40);
		}
		leaks.check(path);
	}
}

TEST_CASE("[RecordReader] Shapes that do not stream are read whole once") {
	ERR_PRINT_OFF;
	Ref<INIReader> ini = INIReader::open_buffer(String("[Items.0]\nId=1\n[Items.1]\nId=2\n[Items.0.Stats]\nHp=3\n").to_utf8_buffer());
	REQUIRE(ini.is_valid());
	CHECK_FALSE(ini->is_streamed());
	CHECK(ini->read_records(5).size() == 2);
	Ref<XMLReader> xml;
	xml.instantiate();
	xml->set_table_hint("Items");
	CHECK(xml->open_bytes(String("<Root><Items><Item Id=\"1\"/></Items></Root>").to_utf8_buffer(), Ref<SerializerOptions>()) == OK);
	CHECK_FALSE(xml->is_streamed());
	CHECK(int(xml->read_record()["Id"]) == 1);
	ERR_PRINT_ON;
	Ref<JSONReader> json = JSONReader::open_buffer(String("{\"Items\": {\"a\": {\"x\": 1}, \"b\": {\"x\": 2}}}").to_utf8_buffer());
	REQUIRE(json.is_valid());
	CHECK(json->is_streamed());
	CHECK(json->get_table_name() == "Items");
	const Dictionary first = json->read_record();
	CHECK(String(first["Key"]) == "a");
	CHECK(int(first["x"]) == 1);
}

TEST_CASE("[RecordReader] max_record_size") {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_max_record_size(64);
	String big = "[{\"x\": \"";
	for (int i = 0; i < 100; i++) {
		big += "a";
	}
	big += "\"}]";
	Ref<JSONReader> json;
	json.instantiate();
	ERR_PRINT_OFF;
	CHECK(json->open_bytes(big.to_utf8_buffer(), options) == OK);
	CHECK(json->read_record().is_empty());
	ERR_PRINT_ON;
	CHECK(json->get_error() == ERR_OUT_OF_MEMORY);
}

} // namespace TestRecordReaders
