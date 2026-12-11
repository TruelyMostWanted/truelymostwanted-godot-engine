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

static Ref<DataTable> make_items(bool p_keyed) {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->set_row_name("Item");
	if (p_keyed) {
		table->add_column("Key", Variant::STRING);
	}
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Max HP", Variant::FLOAT);
	table->add_column("Tags", Variant::ARRAY);
	for (int row = 0; row < 4; row++) {
		Dictionary record{ { "Id", row }, { "Name", row == 2 ? String("  ") : vformat("Item \"%d\" <&>\n", row) }, { "Tags", Array{ "a", row } } };
		if (row != 1) {
			record["Max HP"] = row * 1.25;
		}
		if (p_keyed) {
			record["Key"] = vformat("k%d", 3 - row);
		}
		table->add_row(record);
	}
	if (p_keyed) {
		REQUIRE(table->get_schema().is_valid());
		table->get_schema()->set_key_column("Key");
	}
	return table;
}

// The text format instance of one variant for one format: each format keeps its own properties.
static Ref<Resource> format_instance(DataTable::Format p_format, int p_variant) {
	const String indent = p_variant == 1 ? String() : (p_variant == 2 ? String("	") : String("  "));
	switch (p_format) {
		case DataTable::FORMAT_JSON: {
			Ref<JSON> json;
			json.instantiate();
			json->set_indent(indent);
			json->set_root_key(p_variant == 3);
			return json;
		}
		case DataTable::FORMAT_XML: {
			Ref<XML> xml;
			xml.instantiate();
			xml->set_indent(indent);
			xml->set_declaration(p_variant != 3);
			xml->set_cell_style(p_variant == 2 ? XML::CELL_MARKUP_ATTRIBUTES : XML::CELL_MARKUP_ELEMENTS);
			return xml;
		}
		case DataTable::FORMAT_INI: {
			Ref<INI> ini;
			ini.instantiate();
			ini->set_value_style(p_variant == 3 ? INI::VALUE_SYNTAX_PLAIN : INI::VALUE_SYNTAX_GODOT_VARIANT);
			return ini;
		}
#ifdef MODULE_YAML_ENABLED
		case DataTable::FORMAT_YAML: {
			Ref<YAMLRecordFile> yaml;
			yaml.instantiate();
			yaml->set_indent(indent);
			return yaml;
		}
#endif
		default:
			break;
	}
	return Ref<Resource>();
}

// The text of the codecs before #537: the whole document built in memory, then written by the format.
static String document_text(const Ref<DataTable> &p_table, DataTable::Format p_format, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	DataTableCodecContext context;
	context.options = p_options;
	context.table_name = p_table->get_table_name();
	context.row_name = p_table->get_row_name();
	context.key_column = p_table->get_schema().is_valid() ? p_table->get_schema()->get_key_column() : StringName();
	const TableSource source(*p_table.ptr());
	Variant records;
	String text;
	String error;
	switch (p_format) {
		case DataTable::FORMAT_JSON: {
			DataTableRecords::write(source, context, records);
			const Ref<JSON> json_format = p_text_format;
			if (json_format->is_root_key()) {
				records = Dictionary{ { "Items", records } };
			}
			return JSON::stringify(records, json_format->get_indent(), p_options->is_sort_keys(), true);
		}
		case DataTable::FORMAT_INI: {
			DataTableRecords::write(source, context, records);
			Dictionary sections;
			if (records.get_type() == Variant::DICTIONARY) {
				for (const KeyValue<Variant, Variant> &entry : records.operator Dictionary()) {
					sections["Items." + String(entry.key)] = entry.value;
				}
			} else {
				const Array list = records;
				for (int row = 0; row < list.size(); row++) {
					sections["Items." + itos(row)] = list[row];
				}
			}
			const Ref<INI> ini_format = p_text_format;
			INI::write_text(sections, p_options, ini_format, text, error);
			return text;
		}
		case DataTable::FORMAT_XML: {
			const Ref<XML> xml_format = p_text_format;
			const bool attributes = xml_format->get_cell_style() == XML::CELL_MARKUP_ATTRIBUTES;
			Array rows;
			Variant value;
			for (int row = 0; row < source.get_row_count(); row++) {
				Dictionary cell_attributes;
				Array cells;
				for (int column = 0; column < source.get_column_count(); column++) {
					if (!source.get_cell(row, column, value)) {
						continue;
					}
					const String name = DataTableXml::escape_name(source.get_column_name(column));
					const String cell_text = DataTableColumn::value_to_text(value);
					if (attributes) {
						cell_attributes[name] = cell_text;
					} else {
						cells.push_back(Dictionary{ { XML::KEY_NAME, name }, { XML::KEY_ATTRIBUTES, Dictionary() }, { XML::KEY_CHILDREN, Array{ cell_text } } });
					}
				}
				rows.push_back(Dictionary{ { XML::KEY_NAME, "Item" }, { XML::KEY_ATTRIBUTES, cell_attributes }, { XML::KEY_CHILDREN, cells } });
			}
			XML::write_text(Dictionary{ { XML::KEY_NAME, "Items" }, { XML::KEY_ATTRIBUTES, Dictionary() }, { XML::KEY_CHILDREN, rows } }, p_options, xml_format, text, error);
			return text;
		}
#ifdef MODULE_YAML_ENABLED
		case DataTable::FORMAT_YAML: {
			DataTableRecords::write(source, context, records);
			YAMLRecordFile::write_text(Dictionary{ { "Items", records } }, ResourceTextSerializer::get_options(p_options, p_text_format), text, error);
			return text;
		}
#endif
#ifdef MODULE_TOML_ENABLED
		case DataTable::FORMAT_TOML: {
			DataTableRecords::write(source, context, records, true);
			TOML::write_text(Dictionary{ { "Items", records } }, text, error);
			return text;
		}
#endif
		default:
			return String();
	}
}

TEST_CASE("[RecordWriter] Output is the same as the whole-document writers") {
	LocalVector<DataTable::Format> formats = { DataTable::FORMAT_JSON, DataTable::FORMAT_INI, DataTable::FORMAT_XML };
#ifdef MODULE_YAML_ENABLED
	formats.push_back(DataTable::FORMAT_YAML);
#endif
#ifdef MODULE_TOML_ENABLED
	formats.push_back(DataTable::FORMAT_TOML);
#endif
	for (int keyed = 0; keyed < 2; keyed++) {
		const Ref<DataTable> items = make_items(keyed);
		for (int variant = 0; variant < 4; variant++) {
			for (DataTable::Format format : formats) {
				if (format == DataTable::FORMAT_XML && keyed) {
					continue;
				}
				Ref<SerializerOptions> options;
				options.instantiate();
				const Ref<Resource> text_format = format_instance(format, variant);
				INFO(vformat("%s keyed=%d variant=%d", DataTable::get_format_name(format), keyed, variant));
				CHECK(items->to_text(format, options, text_format) == document_text(items, format, options, text_format));
				// Empty tables too.
				const Ref<DataTable> empty = items->duplicate();
				if (empty->get_row_count() > 0) {
					empty->remove_rows(0, empty->get_row_count());
				}
				CHECK(empty->to_text(format, options, text_format) == document_text(empty, format, options, text_format));
			}
		}
	}
	CHECK(make_items(false)->to_text(DataTable::FORMAT_CSV).begins_with("Id,Name,Max HP,Tags\n0,\"Item \"\"0\"\" <&>\n\","));
}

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

TEST_CASE("[RecordWriter] A key issue of the table leaves the existing file untouched") {
	const String path = TestUtils::get_temp_path("record_writer_key.json");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		file->store_string("old");
	}
	const Ref<DataTable> table = make_items(true);
	table->add_row(Dictionary{ { "Key", "k3" }, { "Id", 9 } }); // k3 is the key of row 0 already.
	DataTableCodecContext context;
	context.key_column = DataTableCodecContext::KEY_COLUMN;
	const TableSource source(*table.ptr());
	Ref<JSONRecordWriter> writer = JSONRecordWriter::open(path);
	REQUIRE(writer.is_valid());
	CHECK(DataTableRecordIO::write(*writer.ptr(), source, context, true) == ERR_INVALID_DATA);
	CHECK(context.error.contains("repeated"));
	CHECK_FALSE(writer->is_open());
	CHECK(writer->get_error() == ERR_INVALID_DATA);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK(FileAccess::get_file_as_string(path) == "old");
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
