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

#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml, sqlite.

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
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_json_root_key(true);
	CHECK(items->to_text(DataTable::FORMAT_JSON, options).contains("\"Items\": ["));
	CHECK(items->to_text(DataTable::FORMAT_CSV).begins_with("Id,Name,Price,Stackable,Tags\n1,\"Sword, long\",12.5,false,"));
	const String ini = items->to_text(DataTable::FORMAT_INI);
	CHECK(ini.contains("[Items.0]"));
	CHECK(ini.contains("[Items.2]"));
	CHECK_FALSE(ini.substr(ini.find("[Items.2]")).contains("Price="));
	const String xml = items->to_text(DataTable::FORMAT_XML);
	CHECK(xml.contains("<Items>"));
	CHECK(xml.contains("<Item>"));
	CHECK(xml.contains("<Id>1</Id>"));
	options->set_xml_cell_style(SerializerOptions::XML_CELL_STYLE_ATTRIBUTES);
	CHECK(items->to_text(DataTable::FORMAT_XML, options).contains("<Item Id=\"1\""));
	check_same(DataTable::create_from_text(items->to_text(DataTable::FORMAT_XML, options), DataTable::FORMAT_XML, items->get_schema()), items);
	CHECK(items->get_format_issue(DataTable::FORMAT_JSON).is_empty());
	CHECK(items->get_format_issue(DataTable::FORMAT_CSV) == "column 'Tags' is nested, CSV is flat");
	CHECK(items->get_format_issue(DataTable::FORMAT_BINARY) == "BINARY has no codec in this build.");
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

TEST_CASE("[DataTable][Formats] Load and save by extension, and the ResourceLoader type hint") {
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
		const Ref<DataTable> hinted = ResourceLoader::load(path, "DataTable", ResourceFormatLoader::CACHE_MODE_IGNORE);
		CHECK(hinted.is_valid());
		DirAccess::remove_absolute(path);
	}
	const String tsv = "user://test_data_table_formats_saver.tsv";
	REQUIRE(ResourceSaver::save(items, tsv) == OK);
	CHECK(FileAccess::get_file_as_string(tsv).begins_with("Id\tName\t"));
	DirAccess::remove_absolute(tsv);
	ERR_PRINT_OFF;
	CHECK(items->save("user://test_data_table_formats.unknown") == ERR_FILE_UNRECOGNIZED);
	CHECK(DataTable::create_from_text("[1,", DataTable::FORMAT_JSON).is_null());
	ERR_PRINT_ON;
}

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[DataTable][Formats] YAML") {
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
	CHECK(make_items()->to_text(DataTable::FORMAT_TOML).contains("[[Items]]"));
}
#endif

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[DataTable][Formats] SQLite") {
	check_round_trip(DataTable::FORMAT_SQLITE);
	Ref<DataTable> items = make_items();
	items->get_schema()->set_key_column("Id");
	const String sql = items->to_text(DataTable::FORMAT_SQLITE);
	CHECK(sql.begins_with("CREATE TABLE \"Items\" (\"Id\" INTEGER PRIMARY KEY, \"Name\" TEXT, \"Price\" REAL, \"Stackable\" BOOLEAN, \"Tags\" Array);\n"));
	const String path = "user://test_data_table_formats.db";
	REQUIRE(items->save(path) == OK);
	const Ref<DataTable> loaded = DataTable::load_table(path);
	check_same(loaded, items);
	CHECK(loaded->get_schema()->get_key_column() == StringName("Id"));
	CHECK(loaded->get_table_name() == StringName("Items"));
	DirAccess::remove_absolute(path);
}
#endif

} // namespace TestDataTableFormats
