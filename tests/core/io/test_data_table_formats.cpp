/**************************************************************************/
/*  test_data_table_formats.cpp                                           */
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

TEST_FORCE_LINK(test_data_table_formats)

#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/resource_loader.h"
#include "core/io/xml_format.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml, sqlite.

#include <cstdlib>

namespace TestDataTableFormats {

// The Item example of #471: typed columns, a nested column and an absent cell.
static Ref<DataTable> make_items() {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->set_row_name("Item");
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Price", Variant::FLOAT);
	table->add_column("Stackable", Variant::BOOL);
	table->add_column("Tags", Variant::ARRAY);
	table->add_row(Dictionary{ { "Id", 1 }, { "Name", "Sword, long" }, { "Price", 12.5 }, { "Stackable", false }, { "Tags", Array{ "weapon" } } });
	table->add_row(Dictionary{ { "Id", 2 }, { "Name", "Potion \"red\"" }, { "Price", 2.25 }, { "Stackable", true }, { "Tags", Array{ "consumable", "red" } } });
	table->add_row(Dictionary{ { "Id", 3 }, { "Name", "Shield" }, { "Stackable", false }, { "Tags", Array() } });
	return table;
}

static void check_same(const Ref<DataTable> &p_table, const Ref<DataTable> &p_expected) {
	REQUIRE(p_table.is_valid());
	REQUIRE(p_table->get_column_count() == p_expected->get_column_count());
	REQUIRE(p_table->get_row_count() == p_expected->get_row_count());
	for (int column = 0; column < p_expected->get_column_count(); column++) {
		CHECK(p_table->get_column_name(column) == p_expected->get_column_name(column));
		CHECK(p_table->get_column_type(column) == p_expected->get_column_type(column));
		for (int row = 0; row < p_expected->get_row_count(); row++) {
			CHECK(p_table->has_cell(row, column) == p_expected->has_cell(row, column));
			CHECK(p_table->get_cell(row, column) == p_expected->get_cell(row, column));
		}
	}
}

static void check_round_trip(DataTable::Format p_format) {
	const Ref<DataTable> items = make_items();
	const String text = items->to_text(p_format);
	CHECK_FALSE(text.is_empty());
	check_same(DataTable::create_from_text(text, p_format, items->get_schema()), items);
	check_same(DataTable::create_from_bytes(items->to_bytes(p_format), p_format, items->get_schema()), items);
}

TEST_CASE("[DataTable][Formats] Round trip of every core format with a schema") {
	for (DataTable::Format format : { DataTable::FORMAT_JSON, DataTable::FORMAT_CSV, DataTable::FORMAT_INI, DataTable::FORMAT_XML }) {
		INFO(DataTable::get_format_name(format));
		check_round_trip(format);
	}
}

TEST_CASE("[DataTable][Formats] Written shapes") {
	const Ref<DataTable> items = make_items();
	CHECK(items->to_text(DataTable::FORMAT_JSON).begins_with("[\n"));
	Ref<JSON> json_format;
	json_format.instantiate();
	json_format->set_root_key(true);
	CHECK(items->to_text(DataTable::FORMAT_JSON, Ref<SerializerOptions>(), json_format).contains("\"Items\": ["));
	CHECK(items->to_text(DataTable::FORMAT_CSV).begins_with("Id,Name,Price,Stackable,Tags\n1,\"Sword, long\",12.5,false,"));
	const String ini = items->to_text(DataTable::FORMAT_INI);
	CHECK(ini.contains("[Items.0]"));
	CHECK(ini.contains("[Items.2]"));
	CHECK_FALSE(ini.substr(ini.find("[Items.2]")).contains("Price="));
	const String xml = items->to_text(DataTable::FORMAT_XML);
	CHECK(xml.contains("<Items>"));
	CHECK(xml.contains("<Item>"));
	CHECK(xml.contains("<Id>1</Id>"));
	Ref<XML> xml_format;
	xml_format.instantiate();
	xml_format->set_cell_style(XML::CELL_MARKUP_ATTRIBUTES);
	CHECK(items->to_text(DataTable::FORMAT_XML, Ref<SerializerOptions>(), xml_format).contains("<Item Id=\"1\""));
	check_same(DataTable::create_from_text(items->to_text(DataTable::FORMAT_XML, Ref<SerializerOptions>(), xml_format), DataTable::FORMAT_XML, items->get_schema()), items);
	CHECK(items->get_format_issue(DataTable::FORMAT_JSON).is_empty());
	CHECK(items->get_format_issue(DataTable::FORMAT_CSV) == "column 'Tags' is nested, CSV is flat");
	CHECK(items->get_format_issue(DataTable::FORMAT_BINARY).is_empty());
}

TEST_CASE("[DataTable][Formats] Types without a schema") {
	const Ref<DataTable> items = make_items();
	for (DataTable::Format format : { DataTable::FORMAT_JSON, DataTable::FORMAT_CSV, DataTable::FORMAT_XML }) {
		INFO(DataTable::get_format_name(format));
		const Ref<DataTable> table = DataTable::create_from_text(items->to_text(format), format);
		REQUIRE(table.is_valid());
		CHECK(table->get_column_type(0) == Variant::INT);
		CHECK(table->get_column_type(1) == Variant::STRING);
		CHECK(table->get_column_type(2) == Variant::FLOAT);
		CHECK(table->get_column_type(3) == Variant::BOOL);
		CHECK(table->get_cell(1, 0) == Variant(2));
		CHECK_FALSE(table->has_cell(2, 2));
		CHECK(table->get_table_name() == (format == DataTable::FORMAT_XML ? StringName("Items") : StringName()));
	}
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_infer_types(false);
	CHECK(DataTable::create_from_text("a\n1\n", DataTable::FORMAT_CSV, Ref<DataTableSchema>(), options)->get_column_type(0) == Variant::STRING);
}

TEST_CASE("[DataTable][Formats] Merged shapes are read") {
	const Ref<DataTable> slashes = DataTable::create_from_text("[Items/0]\nId=1\n\n[Items/1]\nId=2\n[Items/1/Stats]\nhp=5\n", DataTable::FORMAT_INI);
	REQUIRE(slashes.is_valid());
	CHECK(slashes->get_table_name() == StringName("Items"));
	CHECK(slashes->get_row_count() == 2);
	CHECK(slashes->get_cell(1, slashes->find_column("Stats")) == Variant(Dictionary{ { "hp", 5 } }));
	const Ref<DataTable> attributes = DataTable::create_from_text("<units><unit name=\"knight\" hp=\"40\"/><unit name=\"archer\"/></units>", DataTable::FORMAT_XML);
	REQUIRE(attributes.is_valid());
	CHECK(attributes->get_row_name() == StringName("unit"));
	CHECK(attributes->get_cell(0, 1) == Variant(40));
	CHECK_FALSE(attributes->has_cell(1, 1));
	const Ref<DataTable> under_key = DataTable::create_from_text("{\"Items\": [{\"Id\": 1}]}", DataTable::FORMAT_JSON);
	CHECK(under_key->get_table_name() == StringName("Items"));
	CHECK(under_key->get_cell(0, 0) == Variant(1));
}

TEST_CASE("[DataTable][Formats] A dictionary of records has the column Key") {
	const Ref<DataTable> table = DataTable::create_from_text("{\"sword\": {\"Id\": 1}, \"potion\": {\"Id\": 2, \"Stack\": 10}}", DataTable::FORMAT_JSON);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->get_schema()->get_key_column() == StringName("Key"));
	CHECK(table->get_cell(1, 0) == Variant("potion"));
	CHECK(table->find_row("potion") == 1);
	CHECK(table->to_text(DataTable::FORMAT_JSON).begins_with("{"));
	CHECK(table->to_text(DataTable::FORMAT_INI).contains("[Rows.potion]"));
	for (DataTable::Format format : { DataTable::FORMAT_JSON, DataTable::FORMAT_CSV, DataTable::FORMAT_INI, DataTable::FORMAT_XML }) {
		INFO(DataTable::get_format_name(format));
		const Ref<DataTable> back = DataTable::create_from_text(table->to_text(format), format, table->get_schema());
		check_same(back, table);
		CHECK(back->get_schema()->get_key_column() == StringName("Key"));
	}
}

TEST_CASE("[DataTable][Formats] Load and save by extension") {
	const Ref<DataTable> items = make_items();
	for (const String extension : { "json", "csv", "tsv", "ini", "xml" }) {
		INFO(extension);
		const String path = "user://test_data_table_formats." + extension;
		REQUIRE(items->save(path) == OK);
		Ref<DataTable> loaded;
		loaded.instantiate();
		loaded->set_schema(items->get_schema());
		REQUIRE(loaded->load(path) == OK);
		check_same(loaded, items);
		DirAccess::remove_absolute(path);
	}
	const String tsv = "user://test_data_table_formats_saver.tsv";
	REQUIRE(items->save(tsv) == OK);
	CHECK(FileAccess::get_file_as_string(tsv).begins_with("Id\tName\t"));
	DirAccess::remove_absolute(tsv);
	ERR_PRINT_OFF;
	CHECK(items->save("user://test_data_table_formats.unknown") == ERR_FILE_UNRECOGNIZED);
	CHECK(DataTable::create_from_text("[1,", DataTable::FORMAT_JSON).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Formats] Reading a table does not change what the ResourceLoader returns for the file") {
	const String csv_path = "user://test_data_table_cache.csv";
	const String json_path = "user://test_data_table_cache.json";
	{
		Ref<FileAccess> file = FileAccess::open(csv_path, FileAccess::WRITE);
		file->store_string("a,b\n1,2\n");
		file = FileAccess::open(json_path, FileAccess::WRITE);
		file->store_string("[{\"a\": 1}]");
	}
	// The default cache mode, both orders: the table is read without the ResourceLoader and its cache.
	const Ref<DataTable> before = DataTable::load_table(csv_path);
	REQUIRE(before.is_valid());
	CHECK(ResourceLoader::load(csv_path).is_valid());
	CHECK(ResourceLoader::load(csv_path)->is_class("CSV"));
	CHECK(ResourceLoader::load(json_path)->is_class("JSON"));
	const Ref<DataTable> after = DataTable::load_table(json_path);
	REQUIRE(after.is_valid());
	CHECK(after->get_cell(0, 0) == Variant(1));
	CHECK(DataTable::load_table(csv_path).is_valid());
	CHECK(ResourceLoader::load(csv_path)->is_class("CSV"));
	CHECK(ResourceLoader::load(json_path)->is_class("JSON"));
	CHECK(ResourceLoader::load(json_path, "JSON").is_valid());
	DirAccess::remove_absolute(csv_path);
	DirAccess::remove_absolute(json_path);
}

static Ref<DataTable> make_floats() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Value", Variant::FLOAT);
	for (const double value : { 0.1 + 0.2, 1.0 / 3.0, 1e-300, 1.7976931348623157e308, 2.5e-200, 123456789.12345678, -2.5, 0.0 }) {
		table->add_row(Dictionary{ { "Value", value } });
	}
	return table;
}

static void check_floats(DataTable::Format p_format) {
	const Ref<DataTable> floats = make_floats();
	const Ref<DataTable> back = DataTable::create_from_text(floats->to_text(p_format), p_format, floats->get_schema());
	REQUIRE(back.is_valid());
	REQUIRE(back->get_row_count() == floats->get_row_count());
	for (int row = 0; row < floats->get_row_count(); row++) {
		INFO(row);
		CHECK((double)back->get_cell(row, 0) == (double)floats->get_cell(row, 0));
	}
}

TEST_CASE("[DataTable][Formats] Floats read back as the same number") {
	for (DataTable::Format format : { DataTable::FORMAT_JSON, DataTable::FORMAT_CSV, DataTable::FORMAT_INI, DataTable::FORMAT_XML }) {
		INFO(DataTable::get_format_name(format));
		check_floats(format);
	}
	// -0, infinity and NaN: the text formats keep them (with a schema); JSON writes -0 as 0 and NaN as null.
	Ref<DataTable> special;
	special.instantiate();
	special->add_column("Value", Variant::FLOAT);
	for (const double value : { -0.0, Math::INF, -Math::INF, Math::NaN }) {
		special->add_row(Dictionary{ { "Value", value } });
	}
	for (DataTable::Format format : { DataTable::FORMAT_CSV, DataTable::FORMAT_INI, DataTable::FORMAT_XML }) {
		INFO(DataTable::get_format_name(format));
		const Ref<DataTable> back = DataTable::create_from_text(special->to_text(format), format, special->get_schema());
		REQUIRE(back.is_valid());
		CHECK(Math::is_zero_approx((double)back->get_cell(0, 0)));
		CHECK((format == DataTable::FORMAT_INI) != std::signbit((double)back->get_cell(0, 0)));
		CHECK((double)back->get_cell(1, 0) == Math::INF);
		CHECK((double)back->get_cell(2, 0) == -Math::INF);
		CHECK(Math::is_nan((double)back->get_cell(3, 0)));
	}
	ERR_PRINT_OFF;
	const Ref<DataTable> json = DataTable::create_from_text(special->to_text(DataTable::FORMAT_JSON), DataTable::FORMAT_JSON, special->get_schema());
	ERR_PRINT_ON;
	REQUIRE(json.is_valid());
	CHECK((double)json->get_cell(0, 0) == 0.0);
	CHECK((double)json->get_cell(1, 0) == Math::INF);
	CHECK((double)json->get_cell(2, 0) == -Math::INF);
	CHECK_FALSE(json->has_cell(3, 0));
}

TEST_CASE("[DataTable][Formats] Types are inferred only from text that writes back unchanged") {
	const Ref<DataTable> table = DataTable::create_from_text("Zip,Plus,Neg,Flag,Mixed,Num\n01234,+5,-0,TRUE,007,1.5\n00501,+6,-1,true,8,2\n", DataTable::FORMAT_CSV);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_cell(0, 0) == Variant("01234"));
	CHECK(table->get_column_type(1) == Variant::STRING);
	CHECK(table->get_column_type(2) == Variant::STRING);
	CHECK(table->get_column_type(3) == Variant::STRING);
	CHECK(table->get_column_type(4) == Variant::STRING);
	CHECK(table->get_column_type(5) == Variant::FLOAT);
	CHECK(table->to_text(DataTable::FORMAT_CSV).begins_with("Zip,Plus,Neg,Flag,Mixed,Num\n01234,+5,-0,TRUE,007,1.5\n"));
}

TEST_CASE("[DataTable][Formats] CSV details") {
	// Repeated and empty headers are numbered, with a warning.
	ERR_PRINT_OFF;
	const Ref<DataTable> duplicates = DataTable::create_from_text("name,name,,name\n1,2,3,4\n", DataTable::FORMAT_CSV);
	ERR_PRINT_ON;
	REQUIRE(duplicates.is_valid());
	REQUIRE(duplicates->get_column_count() == 4);
	CHECK(duplicates->get_column_name(0) == StringName("name"));
	CHECK(duplicates->get_column_name(1) == StringName("name_2"));
	CHECK(duplicates->get_column_name(2) == StringName("column_3"));
	CHECK(duplicates->get_column_name(3) == StringName("name_3"));
	CHECK(duplicates->get_cell(0, 1) == Variant(2));
	// Quotes, delimiters and line breaks inside a value, and CRLF.
	const Ref<DataTable> quoted = DataTable::create_from_text("a,b\r\n\"x, \"\"y\"\"\nz\",2\r\n", DataTable::FORMAT_CSV);
	REQUIRE(quoted.is_valid());
	CHECK(quoted->get_row_count() == 1);
	CHECK(quoted->get_cell(0, 0) == Variant("x, \"y\"\nz"));
	// A row without a cell stays in a table of one column.
	Ref<DataTable> one;
	one.instantiate();
	one->add_column("A", Variant::INT);
	one->add_row(Dictionary{ { "A", 1 } });
	one->add_row();
	one->add_row(Dictionary{ { "A", 3 } });
	const Ref<DataTable> back = DataTable::create_from_text(one->to_text(DataTable::FORMAT_CSV), DataTable::FORMAT_CSV, one->get_schema());
	REQUIRE(back.is_valid());
	REQUIRE(back->get_row_count() == 3);
	CHECK_FALSE(back->has_cell(1, 0));
	CHECK(back->get_cell(2, 0) == Variant(3));
}

TEST_CASE("[DataTable][Formats] A dictionary of records needs a Key per row") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Key", Variant::STRING);
	table->add_column("Id", Variant::INT);
	table->get_schema()->set_key_column("Key");
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 1 } });
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 2 } });
	CHECK(table->get_format_issue(DataTable::FORMAT_JSON).contains("\"a\" of row 1 is repeated"));
	CHECK(table->get_format_issue(DataTable::FORMAT_CSV).is_empty());
	ERR_PRINT_OFF;
	CHECK(table->to_text(DataTable::FORMAT_JSON).is_empty());
	ERR_PRINT_ON;
	table->set_cell(1, 0, "b");
	CHECK(table->get_format_issue(DataTable::FORMAT_JSON).is_empty());
	table->add_row(Dictionary{ { "Id", 3 } });
	CHECK(table->get_format_issue(DataTable::FORMAT_JSON).contains("row 2 has no Key"));
	table->remove_rows(2);
	CHECK(table->to_text(DataTable::FORMAT_JSON).contains("\"b\""));
	// An INI section name cannot hold the list separator.
	table->set_cell(1, 0, "b.c");
	ERR_PRINT_OFF;
	CHECK(table->to_text(DataTable::FORMAT_INI).is_empty());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Formats] validate() checks the key column") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Key", Variant::STRING);
	table->add_column("Id", Variant::INT);
	CHECK(table->validate()->is_valid());
	table->get_schema()->set_key_column("Key");
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 1 } });
	table->add_row(Dictionary{ { "Key", "b" }, { "Id", 2 } });
	CHECK(table->validate()->is_valid());
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 3 } });
	table->add_row(Dictionary{ { "Id", 4 } });
	const Ref<DataTableValidation> result = table->validate();
	REQUIRE(result->get_issue_count() == 2);
	CHECK(result->get_issue_kind(0) == DataTableValidation::ISSUE_KIND_DUPLICATE_KEY);
	CHECK(result->get_issue_row(0) == 2);
	CHECK(result->get_issue_kind(1) == DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED);
	CHECK(result->get_issue_row(1) == 3);
}

TEST_CASE("[DataTable][Formats] A one-column CSV keeps an empty row") {
	const String text = CSV::stringify(Array{ Array{ "a" }, Array{ "" }, Array{ "b" } });
	CHECK(text == "a\n\"\"\nb\n");
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse(text) == OK);
	CHECK(csv->get_row_count() == 2); // The first line is the header.
}

TEST_CASE("[DataTable][Formats] XML names") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Max HP", Variant::INT);
	table->add_column("a_xb", Variant::STRING);
	table->add_column("1st", Variant::STRING);
	table->add_row(Dictionary{ { "Max HP", 5 }, { "a_xb", "x" }, { "1st", "y" } });
	CHECK(table->get_format_issue(DataTable::FORMAT_XML).contains("Max HP"));
	for (const int style : { 0, 1 }) {
		Ref<XML> xml_format;
		xml_format.instantiate();
		xml_format->set_cell_style(style == 0 ? XML::CELL_MARKUP_ELEMENTS : XML::CELL_MARKUP_ATTRIBUTES);
		const String xml = table->to_text(DataTable::FORMAT_XML, Ref<SerializerOptions>(), xml_format);
		CHECK(xml.contains("Max_x0020_HP"));
		check_same(DataTable::create_from_text(xml, DataTable::FORMAT_XML, table->get_schema()), table);
	}
}

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[DataTable][Formats] YAML") {
	check_floats(DataTable::FORMAT_YAML);
	check_round_trip(DataTable::FORMAT_YAML);
	const String yaml = make_items()->to_text(DataTable::FORMAT_YAML);
	CHECK(yaml.begins_with("Items:"));
	const Ref<DataTable> table = DataTable::create_from_text(yaml, DataTable::FORMAT_YAML);
	CHECK(table->get_table_name() == StringName("Items"));
	CHECK(table->get_column_type(0) == Variant::INT);
}
#endif

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[DataTable][Formats] TOML") {
	check_round_trip(DataTable::FORMAT_TOML);
	check_floats(DataTable::FORMAT_TOML);
	CHECK(make_items()->to_text(DataTable::FORMAT_TOML).contains("[[Items]]"));
}
#endif

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[DataTable][Formats] SQLite") {
	check_round_trip(DataTable::FORMAT_SQLITE);
	check_floats(DataTable::FORMAT_SQLITE);
	// Only CREATE TABLE, INSERT and SELECT run in SQL text; packed arrays keep their type.
	ERR_PRINT_OFF;
	CHECK(DataTable::create_from_text("ATTACH DATABASE 'user://test_data_table_attached.db' AS x; CREATE TABLE t (a);", DataTable::FORMAT_SQLITE).is_null());
	CHECK(DataTable::create_from_text("PRAGMA user_version = 3; CREATE TABLE t (a);", DataTable::FORMAT_SQLITE).is_null());
	ERR_PRINT_ON;
	CHECK_FALSE(FileAccess::exists("user://test_data_table_attached.db"));
	const Ref<DataTable> inserted = DataTable::create_from_text("CREATE TABLE t (a INTEGER, b PackedInt32Array); INSERT INTO t VALUES (1, 'PackedInt32Array(1, 2)');", DataTable::FORMAT_SQLITE);
	REQUIRE(inserted.is_valid());
	CHECK(inserted->get_column_type(1) == Variant::PACKED_INT32_ARRAY);
	CHECK(inserted->get_cell(0, 1) == Variant(PackedInt32Array({ 1, 2 })));
	Ref<DataTable> items = make_items();
	items->get_schema()->set_key_column("Id");
	const String sql = items->to_text(DataTable::FORMAT_SQLITE);
	CHECK(sql.begins_with("CREATE TABLE \"Items\" (\"Id\" INTEGER PRIMARY KEY, \"Name\" TEXT, \"Price\" REAL, \"Stackable\" BOOLEAN, \"Tags\" Array) WITHOUT ROWID;\n"));
	const String path = "user://test_data_table_formats.db";
	REQUIRE(items->save(path) == OK);
	const Ref<DataTable> loaded = DataTable::load_table(path);
	check_same(loaded, items);
	CHECK(loaded->get_schema()->get_key_column() == StringName("Id"));
	CHECK(loaded->get_table_name() == StringName("Items"));
	DirAccess::remove_absolute(path);
}
#endif

TEST_CASE("[DataTable] Shape rule: containers as records") {
	// An Array: one record per element, plain values are the column `value`.
	const Array list = DataTableRecords::as_records(Array{ Dictionary{ { "a", 1 } }, 5, "x" });
	REQUIRE(list.size() == 3);
	CHECK(Dictionary(list[0])["a"] == Variant(1));
	CHECK(Dictionary(list[1])["value"] == Variant(5));
	CHECK(Dictionary(list[2])["value"] == Variant("x"));
	// A Dictionary: one record per entry; read_records() puts the key in the column `Key`.
	const Dictionary map = DataTableRecords::as_records(Dictionary{ { "first", Dictionary{ { "hp", 3 } } }, { "second", 7 } });
	REQUIRE(map.size() == 2);
	CHECK(Dictionary(map["first"])["hp"] == Variant(3));
	CHECK(Dictionary(map["second"])["value"] == Variant(7));
	// Anything else is returned as it is.
	CHECK(Variant(DataTableRecords::as_records(5)) == Variant(5));
	// A single node with plain values (an Array of scalars is a value) is one row with `p_single_as_row` (#729).
	const Dictionary node = Dictionary{ { "name", "HelloWorld" }, { "age", 32 }, { "tags", Array{ 1, 2 } } };
	CHECK(DataTableRecords::is_single_record(node));
	CHECK_FALSE(DataTableRecords::is_single_record(Dictionary()));
	CHECK_FALSE(DataTableRecords::is_single_record(Dictionary{ { "a", 1 }, { "b", Array{ Dictionary() } } }));
	CHECK_FALSE(DataTableRecords::is_single_record(Array{ 1 }));
	const Array row = DataTableRecords::as_records(node, true);
	REQUIRE(row.size() == 1);
	CHECK(Dictionary(row[0])["age"] == Variant(32));
	CHECK(Dictionary(DataTableRecords::as_records(node)).size() == 3);
}

TEST_CASE("[DataTable] Text type inference of a column") {
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "32", "-4" })) == Variant::INT);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "1", "1.5" })) == Variant::FLOAT);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "true", "false" })) == Variant::BOOL);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "007" })) == Variant::STRING);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "1", "x" })) == Variant::STRING);
}

// The warnings and errors printed while it is alive.
struct ErrorCollector {
	Vector<String> messages;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ErrorCollector *>(p_self)->messages.push_back(String::utf8(p_error) + " " + String::utf8(p_message));
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCollector() { remove_error_handler(&handler); }
};

TEST_CASE("[DataTable] A number beyond double or 64 bits infers as text and prints nothing") {
	ErrorCollector errors;
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "1e999" })) == Variant::STRING);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "-1e999" })) == Variant::STRING);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "1e400" })) == Variant::STRING);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "99999999999999999999" })) == Variant::STRING);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "-9223372036854775808", "9223372036854775807" })) == Variant::INT);
	CHECK(DataTable::infer_text_type(LocalVector<Variant>({ "1.5", "1e308" })) == Variant::FLOAT);
	const Ref<DataTable> table = DataTable::create_from_text("a,b,c\n1e999,1.5,99999999999999999999\n-1e999,2.5,1\n", DataTable::FORMAT_CSV);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_cell(0, 0) == Variant("1e999"));
	CHECK(table->get_cell(1, 0) == Variant("-1e999"));
	CHECK(table->get_column_type(1) == Variant::FLOAT);
	CHECK(table->get_column_type(2) == Variant::STRING);
	CHECK(table->get_cell(0, 2) == Variant("99999999999999999999"));

	Variant value;
	CHECK_FALSE(DataTableColumn::text_to_type(Variant::FLOAT, "1e999", value));
	CHECK_FALSE(DataTableColumn::text_to_type(Variant::INT, "99999999999999999999", value));
	CHECK(DataTableColumn::text_to_type(Variant::FLOAT, "1e-999", value));
	CHECK(double(value) == 0.0);
	CHECK(errors.messages.is_empty());
}

// The streamed load types a column that no schema types while the cells arrive (#537). The reference below states the rules of
// `infer_types` (#526) per cell and per column, independent of the load.
static Variant::Type reference_literal_type(const String &p_text) {
	if (p_text == "true" || p_text == "false") {
		return Variant::BOOL;
	}
	if (p_text.is_empty() || p_text != p_text.strip_edges() || p_text[0] == '+') {
		return Variant::STRING;
	}
	const int digits = p_text[0] == '-' ? 1 : 0;
	if (p_text.length() > digits + 1 && p_text[digits] == '0' && is_digit(p_text[digits + 1])) {
		return Variant::STRING;
	}
	if (p_text.is_valid_int()) {
		return String::num_int64(p_text.to_int()) == p_text ? Variant::INT : Variant::STRING;
	}
	// A number beyond double (`1e999`) writes back as `inf`, so it stays text (#721). The C reader does not print.
	return p_text.is_valid_float() && Math::is_finite(strtod(p_text.utf8().get_data(), nullptr)) ? Variant::FLOAT : Variant::STRING;
}

static Variant::Type reference_column_type(const Vector<String> &p_cells) {
	Variant::Type result = Variant::NIL;
	for (const String &cell : p_cells) {
		if (cell.is_empty()) {
			continue; // Absent.
		}
		const Variant::Type type = reference_literal_type(cell);
		if (result == Variant::NIL || result == type) {
			result = type;
		} else if ((result == Variant::INT || result == Variant::FLOAT) && (type == Variant::INT || type == Variant::FLOAT)) {
			result = Variant::FLOAT;
		} else {
			return Variant::STRING;
		}
	}
	return result;
}

static const char *const CELL_POOL[] = { "0", "1", "-7", "42", "007", "-0", "+5", "1.5", "1.50", "2.", ".5", "1e5", "1e999", "0.1", "-3.25",
	"12.50", "100.0", "5.00", "123456789012345678", "1234567890123456789", "9007199254740993", "-9007199254740993", "true", "false", "TRUE",
	"x", "hello world", "d\xc3\xa4s", "0.000001", "123456789.12345", "1234567890.123456", "7", "8", "1.25" };

TEST_CASE("[DataTable][Formats] A streamed CSV load infers the same column types as the rules for the whole text") {
	constexpr int COLUMNS = 9;
	constexpr int ROWS = 48;
	uint32_t state = 20260101;
	const auto next = [&state](uint32_t p_range) {
		state = state * 1664525u + 1013904223u;
		return (state >> 8) % p_range;
	};
	for (int round = 0; round < 40; round++) {
		Vector<Vector<String>> columns;
		columns.resize(COLUMNS);
		for (int column = 0; column < COLUMNS; column++) {
			// Profiles: whole numbers, numbers, numbers with one text, bools, anything.
			const int profile = column % 5;
			const uint32_t odd_row = next(ROWS);
			for (int row = 0; row < ROWS; row++) {
				String cell;
				switch (profile) {
					case 0:
						cell = next(5) == 0 ? "" : String::num_int64(int64_t(next(2000)) - 1000);
						break;
					case 1:
						cell = next(6) == 0 ? "" : (next(3) == 0 ? String::num(next(100) * 0.25) : String::num_int64(next(100)));
						break;
					case 2:
						cell = row == (int)odd_row ? String::utf8(CELL_POOL[next(sizeof(CELL_POOL) / sizeof(CELL_POOL[0]))]) : String::num_int64(next(100)) + (next(2) == 0 ? ".50" : "");
						break;
					case 3:
						cell = next(4) == 0 ? "" : (next(2) == 0 ? "true" : "false");
						if (row == (int)odd_row && next(2) == 0) {
							cell = "1";
						}
						break;
					default:
						cell = next(8) == 0 ? "" : String::utf8(CELL_POOL[next(sizeof(CELL_POOL) / sizeof(CELL_POOL[0]))]);
						break;
				}
				columns.write[column].push_back(cell);
			}
		}
		String text;
		for (int column = 0; column < COLUMNS; column++) {
			text += vformat(column == 0 ? "c%d" : ",c%d", column);
		}
		text += "\n";
		for (int row = 0; row < ROWS; row++) {
			for (int column = 0; column < COLUMNS; column++) {
				text += (column == 0 ? "" : ",") + columns[column][row];
			}
			text += "\n";
		}
		const Ref<DataTable> table = DataTable::create_from_text(text, DataTable::FORMAT_CSV);
		REQUIRE(table.is_valid());
		REQUIRE(table->get_column_count() == COLUMNS);
		REQUIRE(table->get_row_count() == ROWS);
		for (int column = 0; column < COLUMNS; column++) {
			INFO(vformat("round %d column %d", round, column));
			const Variant::Type type = reference_column_type(columns[column]);
			CHECK(table->get_column_type(column) == type);
			for (int row = 0; row < ROWS; row++) {
				const String &cell = columns[column][row];
				REQUIRE(table->has_cell(row, column) == !cell.is_empty());
				if (cell.is_empty()) {
					continue;
				}
				Variant expected = cell;
				if (type == Variant::INT) {
					expected = cell.to_int();
				} else if (type == Variant::FLOAT) {
					expected = cell.to_float();
				} else if (type == Variant::BOOL) {
					expected = cell == "true";
				}
				const Variant value = table->get_cell(row, column);
				CHECK(value.get_type() == expected.get_type());
				CHECK(value == expected);
			}
		}
	}
}

TEST_CASE("[DataTable][Formats] A column that turns to text keeps the text of its earlier cells") {
	const Ref<DataTable> csv = DataTable::create_from_text("a,b,c\n1,1.50,true\n2,2,false\n1e5,3.0,2\n9007199254740993,x,y\nx,z,w\n", DataTable::FORMAT_CSV);
	REQUIRE(csv.is_valid());
	CHECK(csv->get_column_type(0) == Variant::STRING);
	CHECK(csv->get_cell(0, 0) == Variant("1"));
	CHECK(csv->get_cell(2, 0) == Variant("1e5"));
	CHECK(csv->get_cell(3, 0) == Variant("9007199254740993"));
	CHECK(csv->get_column_type(1) == Variant::STRING);
	CHECK(csv->get_cell(0, 1) == Variant("1.50"));
	CHECK(csv->get_cell(1, 1) == Variant("2"));
	CHECK(csv->get_cell(2, 1) == Variant("3.0"));
	CHECK(csv->get_column_type(2) == Variant::STRING);
	CHECK(csv->get_cell(1, 2) == Variant("false"));
	CHECK(csv->get_cell(2, 2) == Variant("2"));
	// Gaps stay absent; the column of numbers that never meets a text stays FLOAT with the numbers.
	const Ref<DataTable> gaps = DataTable::create_from_text("a,b\n1,\n,2.50\n3,x\n4,\n", DataTable::FORMAT_CSV);
	CHECK(gaps->get_column_type(0) == Variant::INT);
	CHECK_FALSE(gaps->has_cell(1, 0));
	CHECK(gaps->get_cell(3, 0) == Variant(4));
	CHECK(gaps->get_column_type(1) == Variant::STRING);
	CHECK_FALSE(gaps->has_cell(0, 1));
	CHECK(gaps->get_cell(1, 1) == Variant("2.50"));
	const Ref<DataTable> numbers = DataTable::create_from_text("a\n1\n2.50\n3\n", DataTable::FORMAT_CSV);
	CHECK(numbers->get_column_type(0) == Variant::FLOAT);
	CHECK(numbers->get_cell(0, 0) == Variant(1.0));
	CHECK(numbers->get_cell(1, 0) == Variant(2.5));
	// The same rules for the other formats of text cells.
	const Ref<DataTable> xml = DataTable::create_from_text("<T><R><a>1</a><b>x</b></R><R><a>1.50</a><b>2</b></R><R><a>x</a></R></T>", DataTable::FORMAT_XML);
	REQUIRE(xml.is_valid());
	CHECK(xml->get_column_type(0) == Variant::STRING);
	CHECK(xml->get_cell(0, 0) == Variant("1"));
	CHECK(xml->get_cell(1, 0) == Variant("1.50"));
	CHECK(xml->get_column_type(1) == Variant::STRING);
	CHECK(xml->get_cell(1, 1) == Variant("2"));
	CHECK_FALSE(xml->has_cell(2, 1));
	const Ref<DataTable> ini = DataTable::create_from_text("[Items.0]\nn=1\nm=2\n\n[Items.1]\nn=2.50\nm=3\n\n[Items.2]\nn=x\nm=4\n", DataTable::FORMAT_INI);
	REQUIRE(ini.is_valid());
	CHECK(ini->get_column_type(ini->find_column("n")) == Variant::STRING);
	CHECK(ini->get_cell(0, ini->find_column("n")) == Variant("1"));
	CHECK(ini->get_cell(1, ini->find_column("n")) == Variant("2.5")); // INI passes the number it parsed.
	CHECK(ini->get_column_type(ini->find_column("m")) == Variant::INT);
	CHECK(ini->get_cell(2, ini->find_column("m")) == Variant(4));
}

TEST_CASE("[DataTable][Formats] Typed cells without a schema keep their types and mixed columns stay Variants") {
	const Ref<DataTable> json = DataTable::create_from_text("[{\"a\":1,\"b\":1.5,\"c\":\"x\",\"m\":1,\"w\":2},{\"a\":2,\"b\":2,\"c\":\"y\",\"m\":\"z\",\"w\":2.5},{\"a\":3,\"c\":\"w\",\"m\":true,\"t\":true}]", DataTable::FORMAT_JSON);
	REQUIRE(json.is_valid());
	CHECK(json->get_column_type(json->find_column("a")) == Variant::INT);
	CHECK(json->get_cell(2, json->find_column("a")) == Variant(3));
	CHECK(json->get_column_type(json->find_column("b")) == Variant::FLOAT);
	CHECK(json->get_cell(1, json->find_column("b")) == Variant(2.0));
	CHECK_FALSE(json->has_cell(2, json->find_column("b")));
	CHECK(json->get_column_type(json->find_column("c")) == Variant::STRING);
	CHECK(json->get_column_type(json->find_column("m")) == Variant::NIL);
	CHECK(json->get_cell(0, json->find_column("m")).get_type() == Variant::FLOAT);
	CHECK(json->get_cell(1, json->find_column("m")) == Variant("z"));
	CHECK(json->get_cell(2, json->find_column("m")) == Variant(true));
	CHECK(json->get_column_type(json->find_column("w")) == Variant::FLOAT);
	CHECK(json->get_column_type(json->find_column("t")) == Variant::BOOL);
	CHECK_FALSE(json->has_cell(1, json->find_column("t")));
	// A column of whole numbers stays INT with a gap before the first cell and nulls and arrays make a Variant column.
	const Ref<DataTable> odd = DataTable::create_from_text("[{\"a\":1},{\"b\":2},{\"a\":3,\"b\":null},{\"a\":[1]}]", DataTable::FORMAT_JSON);
	REQUIRE(odd.is_valid());
	CHECK(odd->get_column_type(odd->find_column("a")) == Variant::NIL);
	CHECK(odd->get_cell(3, odd->find_column("a")) == Variant(Array{ 1.0 }));
	CHECK(odd->get_column_type(odd->find_column("b")) == Variant::NIL);
	CHECK_FALSE(odd->has_cell(0, odd->find_column("b")));
	CHECK(odd->get_cell(1, odd->find_column("b")) == Variant(2.0));
#ifdef MODULE_YAML_ENABLED
	const Ref<DataTable> yaml = DataTable::create_from_text("Items:\n- a: 1\n  b: 1\n  c: x\n- a: 2\n  b: 2.5\n  c: 3\n", DataTable::FORMAT_YAML);
	REQUIRE(yaml.is_valid());
	CHECK(yaml->get_column_type(yaml->find_column("a")) == Variant::INT);
	CHECK(yaml->get_column_type(yaml->find_column("b")) == Variant::NIL);
	CHECK(yaml->get_cell(0, yaml->find_column("b")) == Variant(1));
	CHECK(yaml->get_cell(0, yaml->find_column("b")).get_type() == Variant::INT);
	CHECK(yaml->get_cell(1, yaml->find_column("b")).get_type() == Variant::FLOAT);
	CHECK(yaml->get_column_type(yaml->find_column("c")) == Variant::NIL);
#endif
#ifdef MODULE_TOML_ENABLED
	const Ref<DataTable> toml = DataTable::create_from_text("[[Items]]\na = 1\nb = 1.5\nc = \"x\"\nd = true\n\n[[Items]]\na = 2\nb = 2.5\nc = \"y\"\n", DataTable::FORMAT_TOML);
	REQUIRE(toml.is_valid());
	CHECK(toml->get_column_type(toml->find_column("a")) == Variant::INT);
	CHECK(toml->get_column_type(toml->find_column("b")) == Variant::FLOAT);
	CHECK(toml->get_column_type(toml->find_column("c")) == Variant::STRING);
	CHECK(toml->get_column_type(toml->find_column("d")) == Variant::BOOL);
	CHECK_FALSE(toml->has_cell(1, toml->find_column("d")));
	CHECK(toml->get_cell(1, toml->find_column("b")) == Variant(2.5));
#endif
}

// Row header and matrix tables (#552).

static Ref<DataTable> make_armor() {
	Ref<DataTable> table = DataTable::create_matrix(Array{ "Fire", "Ice" }, PackedStringArray{ "Plate", "Leather" }, Variant::FLOAT, 1.0, "Damage");
	table->set_value("Fire", "Plate", 0.5);
	table->set_value("Ice", "Leather", 0.8);
	return table;
}

TEST_CASE("[DataTable][Formats] key_column is a proxy of the schema") {
	Ref<DataTable> table;
	table.instantiate();
	ERR_PRINT_OFF;
	table->set_key_column("Missing");
	ERR_PRINT_ON;
	CHECK(table->get_key_column() == StringName());
	table->add_column("Name", Variant::STRING);
	table->add_column("Weight", Variant::FLOAT);
	table->add_row(Dictionary{ { "Name", "sword" }, { "Weight", 3.5 } });
	ERR_PRINT_OFF;
	table->set_key_column("Weight"); // Float keys are not allowed.
	ERR_PRINT_ON;
	CHECK(table->get_key_column() == StringName());
	table->set_key_column("Name");
	CHECK(table->get_schema()->get_key_column() == StringName("Name"));
	CHECK(table->find_row("sword") == 0);
	table->rename_column(0, "Item");
	CHECK(table->get_key_column() == StringName("Item"));
	table->set_key_column(StringName());
	CHECK(table->get_key_column() == StringName());
}

TEST_CASE("[DataTable][Formats] key_column does not change a shared schema") {
	Ref<DataTableSchema> shared;
	shared.instantiate();
	Ref<DataTableColumn> name;
	name.instantiate();
	name->set_column_name("Name");
	name->set_value_type(Variant::STRING);
	shared->set_columns(TypedArray<DataTableColumn>{ name });
	shared->set_path_cache("res://test_data_table_shared_schema.tres");
	Ref<DataTable> first;
	first.instantiate();
	first->set_schema(shared);
	Ref<DataTable> second;
	second.instantiate();
	second->set_schema(shared);
	first->add_row(Dictionary{ { "Name", "a" } });
	first->set_key_column("Name");
	CHECK(first->get_key_column() == StringName("Name"));
	CHECK(first->get_schema() != shared);
	CHECK(first->get_row_count() == 1);
	CHECK(shared->get_key_column() == StringName());
	CHECK(second->get_key_column() == StringName());
	shared->set_path_cache(String());
}

TEST_CASE("[DataTable][Formats] get_value(), set_value() and has_value()") {
	const Ref<DataTable> armor = make_armor();
	CHECK(armor->get_key_column() == StringName("Damage"));
	CHECK(armor->get_column_type(0) == Variant::STRING);
	CHECK(armor->get_column_type(1) == Variant::FLOAT);
	CHECK(double(armor->get_value("Fire", "Plate")) == 0.5);
	CHECK(double(armor->get_value("Fire", "Leather")) == 1.0);
	CHECK(armor->get_value("Poison", "Plate", -1) == Variant(-1));
	CHECK(armor->get_value("Fire", "Cloth", -1) == Variant(-1));
	CHECK(armor->has_value("Ice", "Leather"));
	CHECK_FALSE(armor->has_value("Poison", "Leather"));
	// A new key adds a row, a new column takes the template type of the matrix.
	armor->set_value("Poison", "Cloth", 2);
	CHECK(armor->get_row_count() == 3);
	CHECK(armor->get_column_type(armor->find_column("Cloth")) == Variant::FLOAT);
	CHECK(double(armor->get_value("Poison", "Cloth")) == 2.0);
	CHECK_FALSE(armor->has_value("Poison", "Plate"));

	// Without a matrix template an unknown column fails.
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Level", Variant::INT);
	table->add_column("Hp", Variant::INT);
	table->set_key_column("Level");
	table->set_value(3, "Hp", 30);
	CHECK(int(table->get_value("3", "Hp")) == 30); // The key converts to the key type.
	ERR_PRINT_OFF;
	table->set_value(3, "Mana", 1);
	ERR_PRINT_ON;
	CHECK(table->find_column("Mana") == -1);
}

TEST_CASE("[DataTable][Formats] create_matrix() with int keys") {
	Array levels;
	for (int level = 1; level <= 3; level++) {
		levels.push_back(level);
	}
	const Ref<DataTable> table = DataTable::create_matrix(levels, PackedStringArray{ "hp", "attack" }, Variant::INT, 0, "Level", Variant::INT);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_schema()->get_extra_columns() == DataTableSchema::EXTRA_COLUMN_POLICY_MATCH_TEMPLATE);
	table->set_value(2, "hp", 420);
	CHECK(int(table->get_value(2, "hp")) == 420);
	CHECK(int(table->get_value(1, "attack")) == 0);
	ERR_PRINT_OFF;
	CHECK(DataTable::create_matrix(levels, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::FLOAT).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Formats] A matrix round trip in every format keeps its keys") {
	const Ref<DataTable> armor = make_armor();
	Vector<DataTable::Format> formats = { DataTable::FORMAT_JSON, DataTable::FORMAT_CSV, DataTable::FORMAT_INI, DataTable::FORMAT_XML, DataTable::FORMAT_BINARY };
#ifdef MODULE_YAML_ENABLED
	formats.push_back(DataTable::FORMAT_YAML);
#endif
#ifdef MODULE_TOML_ENABLED
	formats.push_back(DataTable::FORMAT_TOML);
#endif
	for (DataTable::Format format : formats) {
		INFO(DataTable::get_format_name(format));
		const Ref<DataTable> back = DataTable::create_from_bytes(armor->to_bytes(format), format, armor->get_schema());
		check_same(back, armor);
		CHECK(back->get_key_column() == StringName("Damage"));
		CHECK(double(back->get_value("Ice", "Leather")) == 0.8);
	}
	// The keyed formats write a dictionary of records keyed by the key column, also when it is not called Key.
	CHECK(armor->to_text(DataTable::FORMAT_JSON).begins_with("{"));
	CHECK(armor->to_text(DataTable::FORMAT_INI).contains("[Rows.Fire]"));
	CHECK(armor->to_text(DataTable::FORMAT_CSV).begins_with(",Plate,Leather"));
	// The key column of the formats without dictionaries of records is marked: CSV by the empty corner cell, XML by the root attribute.
	CHECK(armor->to_text(DataTable::FORMAT_XML).contains("key=\"Damage\""));
	const Ref<DataTable> csv_back = DataTable::create_from_text(armor->to_text(DataTable::FORMAT_CSV), DataTable::FORMAT_CSV);
	CHECK(csv_back->get_key_column() == StringName("Key"));
	const Ref<DataTable> xml_back = DataTable::create_from_text(armor->to_text(DataTable::FORMAT_XML), DataTable::FORMAT_XML);
	CHECK(xml_back->get_key_column() == StringName("Damage"));
	CHECK(double(xml_back->get_value("Ice", "Leather")) == 0.8);
	// Without a schema the keyed formats read the key column as Key; the binary format keeps its name.
	CHECK(DataTable::create_from_text(armor->to_text(DataTable::FORMAT_JSON), DataTable::FORMAT_JSON)->get_key_column() == StringName("Key"));
	CHECK(DataTable::create_from_bytes(armor->to_bytes(DataTable::FORMAT_BINARY), DataTable::FORMAT_BINARY)->get_key_column() == StringName("Damage"));
}

TEST_CASE("[DataTable][Formats] Text keys are int only without a leading zero") {
	const Ref<DataTable> levels = DataTable::create_from_text("{\"1\": {\"hp\": 10}, \"2\": {\"hp\": 20}}", DataTable::FORMAT_JSON);
	REQUIRE(levels.is_valid());
	CHECK(levels->get_key_column() == StringName("Key"));
	CHECK(levels->get_column_type(levels->find_column("Key")) == Variant::INT);
	CHECK(int(levels->get_value(2, "hp")) == 20);
	const Ref<DataTable> ids = DataTable::create_from_text("{\"007\": {\"hp\": 10}, \"2\": {\"hp\": 20}}", DataTable::FORMAT_JSON);
	REQUIRE(ids.is_valid());
	CHECK(ids->get_column_type(ids->find_column("Key")) == Variant::STRING);
	CHECK(int(ids->get_value("007", "hp")) == 10);
}

TEST_CASE("[DataTable][Formats] CSV marks the key column by an empty corner cell") {
	const Ref<DataTable> keyed = DataTable::create_from_text(",en,de\nsword,Sword,Schwert\n", DataTable::FORMAT_CSV);
	REQUIRE(keyed.is_valid());
	CHECK(keyed->get_key_column() == StringName("Key"));
	CHECK(keyed->get_value("sword", "de") == Variant("Schwert"));
	// A first column named Key stays a normal column (localization CSVs).
	const Ref<DataTable> plain = DataTable::create_from_text("Key,en\nsword,Sword\n", DataTable::FORMAT_CSV);
	REQUIRE(plain.is_valid());
	CHECK(plain->get_key_column() == StringName());
}

TEST_CASE("[DataTable][Formats] A .gdtable 1.0 file loads and the key flag is version 1.1") {
	const Ref<DataTable> armor = make_armor();
	PackedByteArray bytes = armor->to_bytes(DataTable::FORMAT_BINARY);
	REQUIRE(bytes.size() > 8);
	CHECK(bytes[6] == 1); // Minor version.
	bytes.set(6, 0);
	const Ref<DataTable> old = DataTable::create_from_bytes(bytes, DataTable::FORMAT_BINARY);
	REQUIRE(old.is_valid());
	CHECK(old->get_row_count() == 2);
}

TEST_CASE("[DataTable][Formats] The hint schema sets the column order on read") {
	const Ref<DataTableSchema> hint = DataTableSchema::create_from_data(Dictionary{ { "hp", (int)Variant::INT }, { "id", (int)Variant::INT } });
	const Ref<DataTable> table = DataTable::create_from_text("id,name,hp\n1,Archer,40\n", DataTable::FORMAT_CSV, hint);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_name(0) == StringName("hp")); // The hint columns swap places, `name` stays between them.
	CHECK(table->get_column_name(1) == StringName("name"));
	CHECK(table->get_column_name(2) == StringName("id"));
	CHECK(table->get_cell(0, 0) == Variant(40));
	CHECK(table->get_cell(0, 2) == Variant(1));
}

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[DataTable][Formats] SQLite keyed tables have no rowid") {
	const Ref<DataTable> armor = make_armor();
	CHECK(armor->to_text(DataTable::FORMAT_SQLITE).contains("\"Damage\" TEXT PRIMARY KEY, \"Plate\" REAL, \"Leather\" REAL) WITHOUT ROWID;"));
	const Ref<DataTable> ids = DataTable::create_from_text("CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT); INSERT INTO t VALUES (1, 'x');", DataTable::FORMAT_SQLITE);
	REQUIRE(ids.is_valid());
	CHECK(ids->get_key_column() == StringName()); // A rowid id stays a column.
	const Ref<DataTable> names = DataTable::create_from_text("CREATE TABLE t (name TEXT PRIMARY KEY, a TEXT); INSERT INTO t VALUES ('x', 'y');", DataTable::FORMAT_SQLITE);
	REQUIRE(names.is_valid());
	CHECK(names->get_key_column() == StringName("name"));
	const Ref<DataTable> levels = DataTable::create_from_text("CREATE TABLE t (level INTEGER PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO t VALUES (1, 10);", DataTable::FORMAT_SQLITE);
	REQUIRE(levels.is_valid());
	CHECK(levels->get_key_column() == StringName("level"));
	CHECK(int(levels->get_value(1, "hp")) == 10);
}
#endif

TEST_CASE("[DataTable][Formats] Int keys round trip in the .gdtable and CSV formats") {
	const Ref<DataTable> levels = DataTable::create_matrix(Array{ 1, 2, 10 }, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::INT);
	REQUIRE(levels.is_valid());
	levels->set_value(2, "hp", 20);
	for (DataTable::Format format : { DataTable::FORMAT_BINARY, DataTable::FORMAT_CSV }) {
		INFO(DataTable::get_format_name(format));
		const Ref<DataTable> back = DataTable::create_from_bytes(levels->to_bytes(format), format, levels->get_schema());
		REQUIRE(back.is_valid());
		CHECK(back->get_key_column() == StringName("Level"));
		CHECK(back->get_column_type(back->find_column("Level")) == Variant::INT);
		CHECK(int(back->get_value(2, "hp")) == 20);
	}
}

TEST_CASE("[DataTable][Formats] The key cache follows set_key_column() and rename_column()") {
	const Ref<DataTable> table = DataTable::create_from_text(",hp\na,1\nb,2\n", DataTable::FORMAT_CSV);
	REQUIRE(table.is_valid());
	CHECK(table->find_row("b") == 1);
	table->set_key_column(StringName());
	table->add_column("name", Variant::STRING);
	table->set_cell(0, 2, "x");
	table->set_cell(1, 2, "y");
	table->set_key_column("name");
	CHECK(table->find_row("y") == 1);
	table->rename_column(2, "label");
	CHECK(table->get_key_column() == StringName("label"));
	CHECK(table->find_row("x") == 0);
}

TEST_CASE("[DataTable][Formats] Renaming the key column leaves a shared schema alone") {
	Ref<DataTableSchema> shared = DataTableSchema::create_from_data(Dictionary{ { "id", (int)Variant::STRING }, { "hp", (int)Variant::INT } });
	shared->set_key_column("id");
	shared->set_path_cache("res://shared_test_schema.tres");
	Ref<DataTable> table;
	table.instantiate();
	table->set_schema(shared);
	table->rename_column(0, "name");
	CHECK(table->get_key_column() == StringName("name"));
	CHECK(shared->get_key_column() == StringName("id"));
	CHECK(shared->find_column("id") != -1);
	shared->set_path_cache("");
}

TEST_CASE("[DataTableReader] The key column of a keyed file") {
	const Ref<DataTable> armor = make_armor();
	for (const String extension : { "json", "csv", "gdtable", "xml" }) {
		INFO(extension);
		const String path = TestUtils::get_temp_path("keyed_reader." + extension);
		REQUIRE(armor->save(path) == OK);
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK(reader->get_key_column() != StringName());
		reader->close();
		DirAccess::remove_absolute(path);
	}
	const String plain = TestUtils::get_temp_path("plain_reader.csv");
	REQUIRE(make_items()->save(plain) == OK);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(plain) == OK);
	CHECK(reader->get_key_column() == StringName());
	reader->close();
	DirAccess::remove_absolute(plain);
}

TEST_CASE("[DataTable][Formats] Two key flags in a .gdtable file: the first wins") {
	const Ref<DataTable> levels = DataTable::create_matrix(Array{ 1, 2 }, PackedStringArray{ "hp" }, Variant::INT, 5, "Level", Variant::INT);
	REQUIRE(levels.is_valid());
	PackedByteArray bytes = levels->to_bytes(DataTable::FORMAT_BINARY);
	// The column header is: length (4 bytes), name, type (1 byte), flags (1 byte). Flag the `hp` column as a key too.
	const uint8_t name[] = { 'h', 'p' };
	int flags_at = -1;
	for (int i = 4; i + 4 < bytes.size() && flags_at == -1; i++) {
		if (bytes[i] == name[0] && bytes[i + 1] == name[1] && bytes[i - 4] == 2 && bytes[i - 3] == 0) {
			flags_at = i + 3;
		}
	}
	REQUIRE(flags_at != -1);
	bytes.set(flags_at, bytes[flags_at] | 8); // COLUMN_KEY.
	const Ref<DataTable> back = DataTable::create_from_bytes(bytes, DataTable::FORMAT_BINARY);
	REQUIRE(back.is_valid());
	CHECK(back->get_key_column() == StringName("Level"));
	CHECK(back->find_row(2) == 1);
}

TEST_CASE("[DataTable][Formats] INI: one table per section prefix") {
	const String text = "; audio\n[Audiobus.Master]\nvolume_db=0.0\n\n[Audiobus.Music]\nvolume_db=-6.0\nmuted=true\n\n; the window\n[Window]\nwidth=1280\n";
	const String path = "user://test_data_table_ini_tables.ini";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	CHECK(DataTable::get_file_table_names(path) == PackedStringArray({ "Audiobus", "Window" }));

	// Empty table_name: the first table, with the section names as String keys.
	Ref<DataTable> buses;
	buses.instantiate();
	REQUIRE(buses->load(path) == OK);
	CHECK(buses->get_table_name() == StringName("Audiobus"));
	CHECK(buses->get_row_count() == 2);
	CHECK(buses->get_key_column() == StringName("Key"));
	CHECK(buses->get_cell(1, buses->find_column("Key")) == Variant("Music"));
	CHECK(double(buses->get_cell(1, buses->find_column("volume_db"))) == doctest::Approx(-6.0));

	// A section without a separator: a table with one row and no key column.
	Ref<DataTable> window;
	window.instantiate();
	window->set_table_name("Window");
	REQUIRE(window->load(path) == OK);
	CHECK(window->get_table_name() == StringName("Window"));
	CHECK(window->get_row_count() == 1);
	CHECK(window->find_column("Key") == -1);
	CHECK(window->get_cell(0, window->find_column("width")) == Variant(1280));

	// A name that is no table of the file reads the first one, like SQLite.
	Ref<DataTable> unknown;
	unknown.instantiate();
	unknown->set_table_name("Nothing");
	REQUIRE(unknown->load(path) == OK);
	CHECK(unknown->get_table_name() == StringName("Audiobus"));

	// Writing one table replaces its sections only: the other table and the comments stay.
	buses->set_cell(0, buses->find_column("volume_db"), -3.0);
	REQUIRE(buses->save(path) == OK);
	const String saved = FileAccess::get_file_as_string(path);
	CHECK(saved.begins_with("; audio\n[Audiobus.Master]\n"));
	CHECK(saved.ends_with("\n\n; the window\n[Window]\nwidth=1280\n"));
	CHECK(DataTable::get_file_table_names(path) == PackedStringArray({ "Audiobus", "Window" }));
	window->set_cell(0, window->find_column("width"), 1920);
	REQUIRE(window->save(path) == OK);
	CHECK(FileAccess::get_file_as_string(path).ends_with("; the window\n[Window]\nwidth=1920\n"));
	Ref<DataTable> again;
	again.instantiate();
	REQUIRE(again->load(path) == OK);
	CHECK(double(again->get_cell(0, again->find_column("volume_db"))) == doctest::Approx(-3.0));

	// A new table is appended; a list keeps int keys.
	Ref<DataTable> items = DataTable::create_from_text("[Items.0]\nId=1\n\n[Items.1]\nId=2\n", DataTable::FORMAT_INI);
	REQUIRE(items.is_valid());
	CHECK(items->find_column("Key") == -1);
	CHECK(items->get_row_count() == 2);
	REQUIRE(items->save(path) == OK);
	CHECK(DataTable::get_file_table_names(path) == PackedStringArray({ "Audiobus", "Window", "Items" }));
	CHECK(FileAccess::get_file_as_string(path).ends_with("width=1920\n\n[Items.0]\nId=1\n\n[Items.1]\nId=2\n"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTable][Formats] INI: sections named item_1, item_2 are the rows of the table item") {
	// #823 decision of 2026-12-15: a name without `.` or `/` that ends in `_<digits>` is a row of the table before the
	// underscore. A name with `.` or `/` keeps the old rule, so `[level_2.0]` stays a row of `level_2`.
	const String text = "; items\n[item_1]\nname=\"sword\"\nhp=5\n\n[item_2]\nname=\"shield\"\nhp=3\n\n[item_a]\nname=\"axe\"\n\n[level_2.0]\nid=7\n";
	const String path = "user://test_data_table_ini_underscore.ini";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	CHECK(INIRecordReader::get_section_table("item_1") == "item");
	CHECK(INIRecordReader::get_section_table("item_01") == "item");
	CHECK(INIRecordReader::get_section_table("my_item_12") == "my_item");
	CHECK(INIRecordReader::get_section_table("item_a") == "item_a"); // Not a number: a section of its own.
	CHECK(INIRecordReader::get_section_table("item_") == "item_");
	CHECK(INIRecordReader::get_section_table("_1") == "_1"); // No name before the underscore.
	CHECK(INIRecordReader::get_section_table("level_2.0") == "level_2");
	CHECK(INIRecordReader::get_section_table("items/0") == "items");
	CHECK(DataTable::get_file_table_names(path) == PackedStringArray({ "item", "item_a", "level_2" }));

	Ref<DataTable> items;
	items.instantiate();
	items->set_table_name("item");
	REQUIRE(items->load(path) == OK);
	CHECK(items->get_row_count() == 2);
	CHECK(items->find_column("Key") == -1); // Numbered: an int list, as `[items.0]`.
	CHECK(items->get_cell(1, items->find_column("name")) == Variant("shield"));

	// An edit keeps the names of the sections: the file counts from 1, so does the writer.
	items->set_cell(0, items->find_column("hp"), 6);
	REQUIRE(items->save(path) == OK);
	String saved = FileAccess::get_file_as_string(path);
	CHECK(saved == text.replace("hp=5", "hp=6"));
	// A new row is the next number with the same underscore.
	Dictionary bow;
	bow["name"] = "bow";
	bow["hp"] = 2;
	items->add_row(bow);
	REQUIRE(items->save(path) == OK);
	saved = FileAccess::get_file_as_string(path);
	CHECK(saved.contains("[item_3]\nname=\"bow\"\nhp=2\n"));
	CHECK(saved.contains("[item_1]\nname=\"sword\"\nhp=6\n"));
	CHECK(saved.contains("[item_a]\nname=\"axe\"\n"));
	CHECK(saved.contains("[level_2.0]\nid=7\n"));
	Ref<DataTable> again;
	again.instantiate();
	again->set_table_name("item");
	REQUIRE(again->load(path) == OK);
	CHECK(again->get_row_count() == 3);

	// A lone `[player_1]` is a table of one row too, read the same way.
	Ref<DataTable> player = DataTable::create_from_text("[player_1]\nname=\"hero\"\n", DataTable::FORMAT_INI);
	REQUIRE(player.is_valid());
	CHECK(player->get_table_name() == StringName("player"));
	CHECK(player->get_row_count() == 1);
	// Gaps, leading zeros and a bare `[item]` next to the rows: one cell edit changes its line only.
	for (const String &other : { String("[item_5]\nhp=5\n\n[item_9]\nhp=9\n"), String("[item_01]\nhp=5\n\n[item_02]\nhp=9\n"), String("[item]\nnote=\"all\"\n\n[item_1]\nhp=5\n\n[item_2]\nhp=9\n") }) {
		INFO(other);
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(other);
		}
		Ref<DataTable> rows;
		rows.instantiate();
		rows->set_table_name("item");
		REQUIRE(rows->load(path) == OK);
		REQUIRE(rows->get_row_count() == 2);
		rows->set_cell(1, rows->find_column("hp"), 10);
		REQUIRE(rows->save(path) == OK);
		CHECK(FileAccess::get_file_as_string(path) == other.replace("hp=9", "hp=10"));
	}

	// A file that counts from 0 keeps counting from 0.
	Ref<DataTable> zero = DataTable::create_from_text("[slot_0]\nid=1\n\n[slot_1]\nid=2\n", DataTable::FORMAT_INI);
	REQUIRE(zero.is_valid());
	CHECK(zero->get_row_count() == 2);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTable][Formats] INI: saving one table keeps the comments inside it") {
	const String master = "[Audiobus.Master]\n; master volume\nvolume_db = 0.0\nmuted=false\n; end of master\n\n";
	const String music = "; the music bus\n[Audiobus.Music]\nvolume_db=-6.0\n; music is loud\nmuted=true\n\n";
	const String text = "; audio settings\n" + master + music + "; the window\n[Window]\n; size\nwidth=1280\n";
	const String path = "user://test_data_table_ini_comments.ini";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	Ref<DataTable> buses;
	buses.instantiate();
	buses->set_table_name("Audiobus");
	REQUIRE(buses->load(path) == OK);
	REQUIRE(buses->get_row_count() == 2);

	// Nothing changed: the text stays byte for byte, `volume_db = 0.0` too.
	REQUIRE(buses->save(path) == OK);
	CHECK(FileAccess::get_file_as_string(path) == text);

	// A changed value changes its line only; the comment above the key stays.
	buses->set_cell(1, buses->find_column("volume_db"), -3.0);
	buses->set_cell(1, buses->find_column("muted"), false);
	REQUIRE(buses->save(path) == OK);
	String expected = text.replace("volume_db=-6.0", "volume_db=-3.0").replace("muted=true", "muted=false");
	CHECK(FileAccess::get_file_as_string(path) == expected);

	// A new row adds its section only.
	Dictionary sfx;
	sfx["Key"] = "Sfx";
	sfx["volume_db"] = -1.0;
	buses->add_row(sfx);
	REQUIRE(buses->save(path) == OK);
	expected = expected.replace("muted=false\n\n; the window", "muted=false\n\n[Audiobus.Sfx]\nvolume_db=-1.0\n\n; the window");
	CHECK(FileAccess::get_file_as_string(path) == expected);

	// A removed row takes its section with it; the comments of the others stay.
	buses->remove_rows(0);
	REQUIRE(buses->save(path) == OK);
	expected = expected.replace(master, "");
	CHECK(FileAccess::get_file_as_string(path) == expected);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTable][Formats] A CSV int key is read with a schema") {
	Dictionary columns;
	columns["id"] = (int)Variant::INT;
	columns["hp"] = (int)Variant::INT;
	const Ref<DataTableSchema> hint = DataTableSchema::create_from_data(columns);
	hint->set_key_column("id");
	const Ref<DataTable> table = DataTable::create_from_text("id,hp\n7,10\n12,20\n", DataTable::FORMAT_CSV, hint);
	REQUIRE(table.is_valid());
	CHECK(table->get_key_column() == StringName("id"));
	CHECK(table->get_column_type(table->find_column("id")) == Variant::INT);
	CHECK(table->find_row(12) == 1);
	CHECK(int(table->get_value(7, "hp")) == 10);
}

TEST_CASE("[DataTable][Formats] create_matrix() with duplicate and non-convertible keys") {
	const Ref<DataTable> twice = DataTable::create_matrix(Array{ 1, 1, 2 }, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::INT);
	REQUIRE(twice.is_valid());
	CHECK(twice->get_row_count() == 3);
	CHECK(twice->find_row(1) == 0); // The first row of a repeated key wins.
	CHECK(twice->find_row(2) == 2);
	ERR_PRINT_OFF;
	const Ref<DataTable> bad = DataTable::create_matrix(Array{ 1, "abc", 3 }, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::INT);
	ERR_PRINT_ON;
	REQUIRE(bad.is_valid());
	CHECK(bad->get_row_count() == 3);
	CHECK(!bad->has_cell(1, 0)); // The key that is no int is absent: the row has no key.
	CHECK(bad->find_row(3) == 2);
	CHECK(bad->find_row("abc") == -1);
}

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[DataTable][Formats] A WITHOUT ROWID table with a key that is no int fails to read") {
	// INTEGER affinity keeps the text 'x': the key cell of the second row cannot be read.
	ERR_PRINT_OFF;
	const Ref<DataTable> table = DataTable::create_from_text("CREATE TABLE levels (level INTEGER PRIMARY KEY, hp INTEGER) WITHOUT ROWID; INSERT INTO levels VALUES (1, 10); INSERT INTO levels VALUES ('x', 20);", DataTable::FORMAT_SQLITE);
	ERR_PRINT_ON;
	CHECK(table.is_null());
}
#endif

} // namespace TestDataTableFormats
