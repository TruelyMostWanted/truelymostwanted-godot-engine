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
	cases.push_back({ DataTable::FORMAT_CSV, "csv", &_create<CSVRecordReader>, "Id,Name\n1,a\n2,\"b\n" });
	cases.push_back({ DataTable::FORMAT_INI, "ini", &_create<INIRecordReader>, "[Items.0]\nId=1\n[Items.1\nId=2\n" });
	cases.push_back({ DataTable::FORMAT_XML, "xml", &_create<XMLRecordReader>, "<Items><Item Id=\"1\"/><Item Id=\"2\">" });
	cases.push_back({ DataTable::FORMAT_JSON, "json", &_create<JSONRecordReader>, "[{\"Id\": 1}, {\"Id\": 2,]" });
#ifdef MODULE_YAML_ENABLED
	cases.push_back({ DataTable::FORMAT_YAML, "yaml", &_create<YAMLRecordReader>, "Items:\n  - Id: 1\n  - Id: [2\n" });
#endif
#ifdef MODULE_TOML_ENABLED
	cases.push_back({ DataTable::FORMAT_TOML, "toml", &_create<TOMLRecordReader>, "[[Items]]\nId = 1\n\n[[Items]]\nId = = 2\n" });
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
	Ref<INIRecordReader> ini = INIRecordReader::open_buffer(String("[Items.0]\nId=1\n[Items.1]\nId=2\n[Items.0.Stats]\nHp=3\n").to_utf8_buffer());
	REQUIRE(ini.is_valid());
	CHECK_FALSE(ini->is_streamed());
	CHECK(ini->read_records(5).size() == 2);
	Ref<XMLRecordReader> xml;
	xml.instantiate();
	xml->set_table_hint("Items");
	CHECK(xml->open_bytes(String("<Root><Items><Item Id=\"1\"/></Items></Root>").to_utf8_buffer(), Ref<SerializerOptions>()) == OK);
	CHECK_FALSE(xml->is_streamed());
	CHECK(int(xml->read_record()["Id"]) == 1);
	ERR_PRINT_ON;
	Ref<JSONRecordReader> json = JSONRecordReader::open_buffer(String("{\"Items\": {\"a\": {\"x\": 1}, \"b\": {\"x\": 2}}}").to_utf8_buffer());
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
	Ref<JSONRecordReader> json;
	json.instantiate();
	ERR_PRINT_OFF;
	CHECK(json->open_bytes(big.to_utf8_buffer(), options) == OK);
	CHECK(json->read_record().is_empty());
	ERR_PRINT_ON;
	CHECK(json->get_error() == ERR_OUT_OF_MEMORY);
}

static PackedByteArray utf8_bytes(const String &p_text) {
	return p_text.to_utf8_buffer();
}

// Reads every record of `p_reader` without printing errors; the number of records read.
static int read_all(const Ref<RecordReader> &p_reader) {
	int count = 0;
	ERR_PRINT_OFF;
	while (!p_reader->is_eof()) {
		if (p_reader->read_record().is_empty() && p_reader->get_error() != OK) {
			break;
		}
		count++;
	}
	ERR_PRINT_ON;
	return count;
}

TEST_CASE("[RecordReader] JSON accepts a raw line break inside a string like JSON.parse()") {
	Ref<JSONRecordReader> json = JSONRecordReader::open_buffer(utf8_bytes("[{\"d\": \"line1\nline2\"}, {\"d\": \"x\"}]"));
	REQUIRE(json.is_valid());
	CHECK(String(json->read_record()["d"]) == "line1\nline2");
	CHECK(String(json->read_record()["d"]) == "x");
	CHECK(json->get_error() == OK);
}

TEST_CASE("[RecordReader] max_record_size also bounds XML text, CSV quote pairs and unclosed markup") {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_max_record_size(64);
	const String filler = String("a").repeat(500);
	{
		// Text without '<' after a start tag.
		Ref<XMLRecordReader> xml;
		xml.instantiate();
		ERR_PRINT_OFF;
		CHECK(xml->open_bytes(utf8_bytes("<Items><Row>" + filler), options) == OK);
		CHECK(xml->read_record().is_empty());
		ERR_PRINT_ON;
		CHECK(xml->get_error() == ERR_OUT_OF_MEMORY);
	}
	{
		// Escaped quotes in one quoted cell.
		Ref<CSVRecordReader> csv;
		csv.instantiate();
		ERR_PRINT_OFF;
		CHECK(csv->open_bytes(utf8_bytes("Id,Name\n1,\"" + String("\"\"").repeat(100) + "\"\n"), options) == OK);
		CHECK(csv->read_record().is_empty());
		ERR_PRINT_ON;
		CHECK(csv->get_error() == ERR_OUT_OF_MEMORY);
	}
}

TEST_CASE("[RecordReader] Unterminated tag, quote and flow value end with an error") {
	{
		Ref<XMLRecordReader> xml = XMLRecordReader::open_buffer(utf8_bytes("<Items><Item Id=\"1"));
		REQUIRE(xml.is_valid());
		CHECK(read_all(xml) == 0);
		CHECK(xml->get_error() != OK);
	}
	{
		Ref<CSVRecordReader> csv = CSVRecordReader::open_buffer(utf8_bytes("Id,Name\n1,\"abc"));
		REQUIRE(csv.is_valid());
		CHECK(read_all(csv) == 0);
		CHECK(csv->get_error() != OK);
	}
#ifdef MODULE_YAML_ENABLED
	{
		Ref<YAMLRecordReader> yaml = YAMLRecordReader::open_buffer(utf8_bytes("Items:\n  - Name: \"abc\n  - Name: b\n"));
		REQUIRE(yaml.is_valid());
		CHECK(read_all(yaml) == 0);
		CHECK(yaml->get_error() != OK);
	}
#endif
}

TEST_CASE("[RecordReader] count_records of a reader that reads whole once, and of a reopened reader") {
	ERR_PRINT_OFF;
	Ref<INIRecordReader> ini = INIRecordReader::open_buffer(utf8_bytes("[Items.0]\nId=1\n[Items.1]\nId=2\n[Items.0.Stats]\nHp=3\n"));
	ERR_PRINT_ON;
	REQUIRE(ini.is_valid());
	CHECK_FALSE(ini->is_streamed());
	CHECK_FALSE(ini->get_warning().is_empty());
	CHECK(ini->count_records() == 2);
	CHECK(ini->get_record_index() == 0);
	// The same object opened on another source: no count of the first one is left.
	Ref<JSONRecordReader> json = JSONRecordReader::open_buffer(utf8_bytes("[{\"a\": 1}, {\"a\": 2}, {\"a\": 3}]"));
	REQUIRE(json.is_valid());
	CHECK(json->count_records() == 3);
	REQUIRE(json->open_bytes(utf8_bytes("[{\"a\": 1}]"), Ref<SerializerOptions>()) == OK);
	CHECK(json->count_records() == 1);
	// Seek backwards over the record index: the same records come again.
	REQUIRE(json->open_bytes(utf8_bytes("[{\"a\": 1}, {\"a\": 2}, {\"a\": 3}]"), Ref<SerializerOptions>()) == OK);
	CHECK(int(json->read_record()["a"]) == 1);
	CHECK(int(json->read_record()["a"]) == 2);
	CHECK(json->seek_record(0) == OK);
	CHECK(int(json->read_record()["a"]) == 1);
}

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[RecordReader] TOML: quotes in comments and strings, and sub-tables apart from their record") {
	{
		// Triple quotes that start no multi-line string.
		const String text =
				"[[Items]]\nId = 1\n# \"\"\" in a comment\n"
				"[[Items]]\nId = 2\na = \"'''\"\n"
				"[[Items]]\nId = 3\nb = '\"\"\"'\n"
				"[[Items]]\nId = 4\ns = \"\"\"x \\\"\"\" y\"\"\"\n"
				"[[Items]]\nId = 5\n";
		Ref<TOMLRecordReader> toml = TOMLRecordReader::open_buffer(utf8_bytes(text));
		REQUIRE(toml.is_valid());
		CHECK(toml->is_streamed());
		CHECK(toml->count_records() == 5);
		for (int id = 1; id <= 5; id++) {
			const Dictionary record = toml->read_record();
			CHECK(int(record["Id"]) == id);
		}
		CHECK(toml->get_error() == OK);
	}
	{
		// [Items.a], [Items.b], [Items.a.sub] is valid TOML: read whole once, a keeps its sub-table.
		ERR_PRINT_OFF;
		Ref<TOMLRecordReader> toml = TOMLRecordReader::open_buffer(utf8_bytes("[Items.a]\nx = 1\n[Items.b]\nx = 2\n[Items.a.sub]\ny = 3\n"));
		ERR_PRINT_ON;
		REQUIRE(toml.is_valid());
		CHECK_FALSE(toml->is_streamed());
		CHECK(toml->count_records() == 2);
		const Dictionary first = toml->read_record();
		CHECK(String(first["Key"]) == "a");
		CHECK(Dictionary(first["sub"]).has("y"));
	}
}
#endif

// parse_document(): the whole document as a tree through the format's document parser; the record position stays.
static void check_parse_document(const Ref<RecordReader> &p_reader, const String &p_text, const String &p_extension, Variant::Type p_type) {
	p_reader->set_extension(p_extension);
	REQUIRE(p_reader->open_bytes(utf8_bytes(p_text), Ref<SerializerOptions>()) == OK);
	const Dictionary first = p_reader->read_record();
	CHECK_FALSE(first.is_empty());
	const Variant document = p_reader->parse_document();
	CHECK(document.get_type() == p_type);
	CHECK(p_reader->get_error() == OK);
	CHECK(p_reader->get_record_index() == 1);
	CHECK_FALSE(p_reader->read_record().is_empty());
}

TEST_CASE("[RecordReader] parse_document() reads the whole document of every format as a tree") {
	{
		Ref<CSVRecordReader> csv;
		csv.instantiate();
		check_parse_document(csv, "Id,Name\n1,a\n2,b\n", "csv", Variant::ARRAY);
		const Array rows = csv->parse_document();
		REQUIRE(rows.size() == 2);
		CHECK(PackedStringArray(rows[1])[1] == "b");
	}
	{
		Ref<INIRecordReader> ini;
		ini.instantiate();
		check_parse_document(ini, "[Items.0]\nId=1\n[Items.0.Stats]\nHp=3\n[Items.1]\nId=2\n", "ini", Variant::DICTIONARY);
		const Dictionary sections = ini->parse_document();
		CHECK(sections.has("Items.0.Stats"));
	}
	{
		Ref<XMLRecordReader> xml;
		xml.instantiate();
		check_parse_document(xml, "<Items><Item Id=\"1\"><Tags><Tag>a</Tag></Tags></Item><Item Id=\"2\"/></Items>", "xml", Variant::DICTIONARY);
		const Dictionary root = xml->parse_document();
		CHECK(String(root[XML::KEY_NAME]) == "Items");
		CHECK(Array(root[XML::KEY_CHILDREN]).size() == 2);
	}
	{
		Ref<JSONRecordReader> json;
		json.instantiate();
		check_parse_document(json, "[{\"Id\": 1, \"Tags\": {\"a\": [1, 2]}}, {\"Id\": 2}]", "json", Variant::ARRAY);
		const Array records = json->parse_document();
		REQUIRE(records.size() == 2);
		CHECK(Array(Dictionary(Dictionary(records[0])["Tags"])["a"]).size() == 2);
	}
#ifdef MODULE_YAML_ENABLED
	{
		Ref<YAMLRecordReader> yaml;
		yaml.instantiate();
		check_parse_document(yaml, "Items:\n  - Id: 1\n    Tags: [a, b]\n  - Id: 2\n", "yaml", Variant::DICTIONARY);
		const Dictionary document = yaml->parse_document();
		CHECK(Array(document["Items"]).size() == 2);
	}
#endif
#ifdef MODULE_TOML_ENABLED
	{
		Ref<TOMLRecordReader> toml;
		toml.instantiate();
		check_parse_document(toml, "[[Items]]\nId = 1\nTags = [\"a\"]\n\n[[Items]]\nId = 2\n", "toml", Variant::DICTIONARY);
		const Dictionary document = toml->parse_document();
		CHECK(Array(document["Items"]).size() == 2);
	}
#endif
}

TEST_CASE("[RecordReader] parse_document() keeps the text properties of the format and fails with the error of the parser") {
	Ref<CSV> format;
	format.instantiate();
	format->set_delimiter(";");
	const Variant data_before = format->get_data();
	const Ref<CSVRecordReader> csv = CSVRecordReader::open_buffer(utf8_bytes("Id;Name\n1;a\n"), Ref<SerializerOptions>(), format);
	REQUIRE(csv.is_valid());
	const Array rows = csv->parse_document();
	REQUIRE(rows.size() == 1);
	CHECK(PackedStringArray(rows[0]).size() == 2);
	CHECK(format->get_data() == data_before); // The caller's instance is not changed.

	const Ref<JSONRecordReader> json = JSONRecordReader::open_buffer(utf8_bytes("[{\"Id\": 1},\n{\"Id\": 2,]"));
	REQUIRE(json.is_valid());
	ERR_PRINT_OFF;
	const Variant document = json->parse_document();
	ERR_PRINT_ON;
	CHECK(document.get_type() == Variant::NIL);
	CHECK(json->get_error() != OK);
	CHECK(json->get_error_message().begins_with("Line "));
}

} // namespace TestRecordReaders
