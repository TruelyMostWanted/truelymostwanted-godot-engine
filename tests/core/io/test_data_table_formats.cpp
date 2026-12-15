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

#include "tests/core/io/test_data_table_files.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_table_formats)

#include "core/io/csv_format.h"
#include "core/io/data_layout_column.h"
#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/resource_loader.h"
#include "core/io/xml_format.h"
#include "tests/test_utils.h"

#include <cstdlib>

namespace TestDataTableFormats {

TEST_CASE("[DataTable][Formats] validate() checks the key column") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Key", Variant::STRING);
	table->add_column("Id", Variant::INT);
	CHECK(table->validate()->is_ok());
	table->get_layout()->set_key_column("Key");
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 1 } });
	table->add_row(Dictionary{ { "Key", "b" }, { "Id", 2 } });
	CHECK(table->validate()->is_ok());
	table->add_row(Dictionary{ { "Key", "a" }, { "Id", 3 } });
	table->add_row(Dictionary{ { "Id", 4 } });
	const Ref<DataResult> result = table->validate();
	CHECK_FALSE(result->is_ok());
	REQUIRE(result->get_warnings().size() == 2);
	CHECK(result->get_warnings()[0].begins_with("Row 3:")); // The key "a" of row 3 is used by row 1.
	CHECK(result->get_warnings()[1].begins_with("Row 4:")); // Row 4 has no key.
}

TEST_CASE("[DataTable][Formats] A one-column CSV keeps an empty row") {
	const String text = CSV::stringify(Array{ Array{ "a" }, Array{ "" }, Array{ "b" } });
	CHECK(text == "a\n\"\"\nb\n");
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse(text) == OK);
	CHECK(csv->get_row_count() == 2); // The first line is the header.
}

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
	CHECK(table->get_layout()->get_key_column() == StringName("Name"));
	CHECK(table->find_row("sword") == 0);
	table->rename_column(0, "Item");
	CHECK(table->get_key_column() == StringName("Item"));
	table->set_key_column(StringName());
	CHECK(table->get_key_column() == StringName());
}

TEST_CASE("[DataTable][Formats] key_column does not change a shared schema") {
	Ref<DataLayout> shared;
	shared.instantiate();
	Ref<DataLayoutColumn> name;
	name.instantiate();
	name->set_name("Name");
	name->set_value_type(Variant::STRING);
	shared->set_columns(TypedArray<DataLayoutColumn>{ name });
	shared->set_path_cache("res://test_data_table_shared_schema.tres");
	Ref<DataTable> first;
	first.instantiate();
	first->set_layout(shared);
	Ref<DataTable> second;
	second.instantiate();
	second->set_layout(shared);
	first->add_row(Dictionary{ { "Name", "a" } });
	first->set_key_column("Name");
	CHECK(first->get_key_column() == StringName("Name"));
	CHECK(first->get_layout() != shared);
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
	table->set_value(2, "hp", 420);
	CHECK(int(table->get_value(2, "hp")) == 420);
	CHECK(int(table->get_value(1, "attack")) == 0);
	ERR_PRINT_OFF;
	CHECK(DataTable::create_matrix(levels, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::FLOAT).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Formats] Renaming the key column leaves a shared schema alone") {
	Ref<DataLayout> shared = TestDataTableFiles::layout_from_types(Dictionary{ { "id", (int)Variant::STRING }, { "hp", (int)Variant::INT } });
	shared->set_key_column("id");
	shared->set_path_cache("res://shared_test_schema.tres");
	Ref<DataTable> table;
	table.instantiate();
	table->set_layout(shared);
	table->rename_column(0, "name");
	CHECK(table->get_key_column() == StringName("name"));
	CHECK(shared->get_key_column() == StringName("id"));
	CHECK(shared->find_column("id") != -1);
	shared->set_path_cache("");
}

TEST_CASE("[DataTable][Formats] Int keys round trip in the .gdtable format") {
	const Ref<DataTable> levels = DataTable::create_matrix(Array{ 1, 2, 10 }, PackedStringArray{ "hp" }, Variant::INT, 0, "Level", Variant::INT);
	REQUIRE(levels.is_valid());
	levels->set_value(2, "hp", 20);
	const String path = TestUtils::get_temp_path("int_keys.gdtable");
	REQUIRE(levels->save(path) == OK);
	Ref<DataTable> back;
	back.instantiate();
	REQUIRE(back->load(path) == OK);
	CHECK(back->get_key_column() == StringName("Level"));
	CHECK(back->get_column_type(back->find_column("Level")) == Variant::INT);
	CHECK(int(back->get_value(2, "hp")) == 20);
	CHECK(back->find_row(10) == 2);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTable][Formats] The key cache follows set_key_column() and rename_column()") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_column("hp", Variant::INT);
	table->add_row(Dictionary{ { "name", "a" }, { "hp", 1 } });
	table->add_row(Dictionary{ { "name", "b" }, { "hp", 2 } });
	table->set_key_column("name");
	CHECK(table->find_row("b") == 1);
	table->set_key_column(StringName());
	table->add_column("label", Variant::STRING);
	table->set_cell(0, 2, "x");
	table->set_cell(1, 2, "y");
	table->set_key_column("label");
	CHECK(table->find_row("y") == 1);
	table->rename_column(2, "title");
	CHECK(table->get_key_column() == StringName("title"));
	CHECK(table->find_row("x") == 0);
}

TEST_CASE("[DataTable][Formats] An int key keeps its type through a .gdtable file") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("hp", Variant::INT);
	table->add_row(Dictionary{ { "id", 7 }, { "hp", 10 } });
	table->add_row(Dictionary{ { "id", 12 }, { "hp", 20 } });
	table->set_key_column("id");
	const String path = TestUtils::get_temp_path("int_key_typed.gdtable");
	REQUIRE(table->save(path) == OK);
	Ref<DataTable> back;
	back.instantiate();
	REQUIRE(back->load(path) == OK);
	CHECK(back->get_key_column() == StringName("id"));
	CHECK(back->get_column_type(back->find_column("id")) == Variant::INT);
	CHECK(back->find_row(12) == 1);
	CHECK(int(back->get_value(7, "hp")) == 10);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTableReader] The key column of a keyed file") {
	// A dictionary of records in JSON and a .gdtable with a key column are keyed, a CSV file is not.
	const String json_path = TestUtils::get_temp_path("keyed_reader.json");
	{
		Ref<FileAccess> file = FileAccess::open(json_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("{\"Fire\": {\"Plate\": 0.5, \"Leather\": 1.0}, \"Ice\": {\"Plate\": 1.0, \"Leather\": 0.8}}\n");
	}
	const String binary_path = TestUtils::get_temp_path("keyed_reader.gdtable");
	REQUIRE(make_armor()->save(binary_path) == OK);
	for (const String &path : { json_path, binary_path }) {
		INFO(path);
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK(reader->get_key_column() != StringName());
		reader->close();
		DirAccess::remove_absolute(path);
	}
	const String plain = TestUtils::get_temp_path("plain_reader.csv");
	{
		Ref<FileAccess> file = FileAccess::open(plain, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("Id,Name\n1,Sword\n");
	}
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(plain) == OK);
	CHECK(reader->get_key_column() == StringName());
	reader->close();
	DirAccess::remove_absolute(plain);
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

TEST_CASE("[DataTable][Formats] Columns that differ in case or after a dot keep their own types under a layout") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("HP", Variant::INT);
	table->add_column("hp", Variant::FLOAT);
	table->add_column("pos", Variant::STRING);
	table->add_column("pos.x", Variant::FLOAT);
	table->add_row(Dictionary{ { "HP", 7 }, { "hp", 2.5 }, { "pos", "a" }, { "pos.x", 1.5 } });
	const String path = TestUtils::get_temp_path("case_columns.gdtable");
	REQUIRE(table->save(path) == OK);

	// The layout names `hp` and `pos` only: `HP` and `pos.x` are other columns of the file.
	Dictionary types;
	types["hp"] = Variant::FLOAT;
	types["pos"] = Variant::STRING;
	const Ref<DataLayout> layout = TestDataTableFiles::layout_from_types(types);
	const Ref<DataTable> loaded = TestDataTableFiles::load_table(path, layout);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_row_count() == 1);
	CHECK(loaded->get_cell(0, loaded->find_column("HP")).get_type() == Variant::INT);
	CHECK(int(loaded->get_cell(0, loaded->find_column("HP"))) == 7);
	CHECK(loaded->get_cell(0, loaded->find_column("hp")).get_type() == Variant::FLOAT);
	CHECK(double(loaded->get_cell(0, loaded->find_column("hp"))) == 2.5);
	CHECK(String(loaded->get_cell(0, loaded->find_column("pos"))) == "a");
	CHECK(loaded->get_cell(0, loaded->find_column("pos.x")).get_type() == Variant::FLOAT);
	CHECK(double(loaded->get_cell(0, loaded->find_column("pos.x"))) == 1.5);

	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path, layout) == OK);
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	REQUIRE(columns.size() == 4);
	CHECK(Ref<DataLayoutColumn>(columns[0])->get_value_type() == Variant::INT);
	CHECK(Ref<DataLayoutColumn>(columns[1])->get_value_type() == Variant::FLOAT);
	CHECK(Ref<DataLayoutColumn>(columns[2])->get_value_type() == Variant::STRING);
	CHECK(Ref<DataLayoutColumn>(columns[3])->get_value_type() == Variant::FLOAT);
	DirAccess::remove_absolute(path);
}

} // namespace TestDataTableFormats
