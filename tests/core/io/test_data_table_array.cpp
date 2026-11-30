/**************************************************************************/
/*  test_data_table_array.cpp                                             */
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

TEST_FORCE_LINK(test_data_table_array)

#include "core/error/error_macros.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/object/class_db.h"

namespace TestDataTableArray {

class ArrayTestItem : public Resource {
	GDCLASS(ArrayTestItem, Resource);

	String item_name = "unnamed";
	int hp = 10;
	double price = 1.5;
	Vector2 offset;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &ArrayTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &ArrayTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &ArrayTestItem::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &ArrayTestItem::get_hp);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &ArrayTestItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &ArrayTestItem::get_price);
		ClassDB::bind_method(D_METHOD("set_offset", "value"), &ArrayTestItem::set_offset);
		ClassDB::bind_method(D_METHOD("get_offset"), &ArrayTestItem::get_offset);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "price"), "set_price", "get_price");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "offset"), "set_offset", "get_offset");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_hp(int p_value) { hp = p_value; }
	int get_hp() const { return hp; }
	void set_price(double p_value) { price = p_value; }
	double get_price() const { return price; }
	void set_offset(const Vector2 &p_value) { offset = p_value; }
	Vector2 get_offset() const { return offset; }
};

// A property that rejects values above 100.
class ArrayTestCapped : public Resource {
	GDCLASS(ArrayTestCapped, Resource);

	int capped = 1;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_capped", "value"), &ArrayTestCapped::set_capped);
		ClassDB::bind_method(D_METHOD("get_capped"), &ArrayTestCapped::get_capped);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "capped"), "set_capped", "get_capped");
	}

public:
	void set_capped(int p_value) { capped = MIN(p_value, 100); }
	int get_capped() const { return capped; }
};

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

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(ArrayTestItem);
		GDREGISTER_CLASS(ArrayTestCapped);
		registered = true;
	}
}

static Ref<ArrayTestItem> make_item(const String &p_name, int p_hp, double p_price) {
	Ref<ArrayTestItem> item;
	item.instantiate();
	item->set_item_name(p_name);
	item->set_hp(p_hp);
	item->set_price(p_price);
	item->set_offset(Vector2(1, 2));
	return item;
}

static TypedArray<ArrayTestItem> make_items() {
	register_test_classes();
	TypedArray<ArrayTestItem> items;
	items.push_back(make_item("Sword, long", 100, 12.5));
	items.push_back(make_item("Shield", 250, 8.25));
	items.push_back(make_item("Potion", 5, 2.0));
	return items;
}

static void check_items(const Array &p_items) {
	REQUIRE(p_items.size() == 3);
	const Ref<ArrayTestItem> sword = p_items[0];
	const Ref<ArrayTestItem> potion = p_items[2];
	REQUIRE(sword.is_valid());
	REQUIRE(potion.is_valid());
	CHECK(sword->get_item_name() == "Sword, long");
	CHECK(sword->get_hp() == 100);
	CHECK(sword->get_price() == 12.5);
	CHECK(sword->get_offset() == Vector2(1, 2));
	CHECK(potion->get_item_name() == "Potion");
	CHECK(potion->get_hp() == 5);
}

TEST_CASE("[DataTable][Array] A typed array of resources is a table and back") {
	const TypedArray<ArrayTestItem> items = make_items();
	const Ref<DataTable> table = DataTable::create_from_array(items);
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 3);
	CHECK(table->get_row_name() == "ArrayTestItem");
	REQUIRE(table->get_column_count() >= 4);
	CHECK(table->find_column("item_name") != -1);
	CHECK(table->find_column("script") == -1);
	CHECK(table->find_column("resource_name") == -1);
	CHECK(table->get_column_type(table->find_column("hp")) == Variant::INT);
	CHECK(table->get_cell(1, table->find_column("item_name")) == "Shield");
	CHECK(table->get_cell(1, table->find_column("price")) == Variant(8.25));

	TypedArray<ArrayTestItem> back;
	CHECK(table->fill_array(back) == OK);
	check_items(back);
	back.push_back(make_item("Extra", 1, 1.0));
	CHECK(table->fill_array(back) == OK); // Clears the target first.
	check_items(back);
}

TEST_CASE("[DataTable][Array] An empty typed array gives the columns of its class") {
	register_test_classes();
	const TypedArray<ArrayTestItem> none;
	const Ref<DataTable> table = DataTable::create_from_array(none);
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 0);
	CHECK(table->find_column("item_name") != -1);
	CHECK(table->find_column("hp") != -1);

	TypedArray<ArrayTestItem> back;
	back.push_back(make_item("Old", 1, 1.0));
	CHECK(table->fill_array(back) == OK);
	CHECK(back.is_empty());
}

TEST_CASE("[DataTable][Array] An Array[Dictionary] is a list of records") {
	TypedArray<Dictionary> records;
	records.push_back(Dictionary{ { "Id", 1 }, { "Name", "knight" } });
	records.push_back(Dictionary{ { "Id", 2 } });
	const Ref<DataTable> table = DataTable::create_from_array(records);
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->has_cell(0, 1));
	CHECK_FALSE(table->has_cell(1, 1));

	TypedArray<Dictionary> back;
	CHECK(table->fill_array(back) == OK);
	REQUIRE(back.size() == 2);
	CHECK(Dictionary(back[0]) == Dictionary{ { "Id", 1 }, { "Name", "knight" } });
	CHECK(Dictionary(back[1]) == Dictionary{ { "Id", 2 } });

	Array untyped;
	CHECK(table->fill_array(untyped) == OK);
	CHECK(untyped.size() == 2);
}

TEST_CASE("[DataTable][Array] Absent cells keep the default, other cells are converted") {
	register_test_classes();
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("item_name", Variant::STRING);
	table->add_column("hp", Variant::STRING); // Text, like a CSV cell.
	table->add_column("price", Variant::INT); // Integral number for a float property.
	table->add_column("unknown", Variant::INT); // No property of this name.
	table->add_row(Dictionary{ { "item_name", "a" }, { "hp", "42" }, { "price", 3 }, { "unknown", 1 } });
	table->add_row(Dictionary{ { "item_name", "b" } });
	table->add_row(Dictionary{ { "item_name", "c" }, { "hp", "many" } });

	TypedArray<ArrayTestItem> items;
	ERR_PRINT_OFF;
	CHECK(table->fill_array(items) == OK);
	ERR_PRINT_ON;
	REQUIRE(items.size() == 3);
	const Ref<ArrayTestItem> a = items[0];
	const Ref<ArrayTestItem> b = items[1];
	const Ref<ArrayTestItem> c = items[2];
	CHECK(a->get_hp() == 42);
	CHECK(a->get_price() == 3.0);
	CHECK(b->get_hp() == 10); // Absent: the default.
	CHECK(b->get_price() == 1.5);
	CHECK(c->get_item_name() == "c");
	CHECK(c->get_hp() == 10); // Does not convert: the default.
}

TEST_CASE("[DataTable][Array] An array that is neither typed with a class nor records is refused") {
	Ref<DataTable> table;
	table.instantiate();
	TypedArray<int> numbers;
	ERR_PRINT_OFF;
	CHECK(table->fill_array(numbers) == ERR_INVALID_PARAMETER);
	CHECK(DataTable::create_from_array(numbers).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Array] save_array and load_array round trip in every core format") {
	const TypedArray<ArrayTestItem> items = make_items();
	for (const char *extension : { "json", "csv", "ini", "xml" }) {
		INFO(extension);
		const String path = String("user://test_data_table_array.") + extension;
		REQUIRE(DataTable::save_array(items, path) == OK);
		TypedArray<ArrayTestItem> back;
		REQUIRE(DataTable::load_array(path, back) == OK);
		check_items(back);
	}
	// The same file as a table.
	const Ref<DataTable> table = DataTable::load_table("user://test_data_table_array.csv");
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 3);
	CHECK(FileAccess::get_file_as_string("user://test_data_table_array.csv").begins_with("item_name,hp,price,offset\n"));
}

TEST_CASE("[DataTable][Array] load_array of records infers the types") {
	TypedArray<Dictionary> records;
	records.push_back(Dictionary{ { "Id", 1 }, { "Name", "knight" } });
	records.push_back(Dictionary{ { "Id", 2 }, { "Name", "mage" } });
	for (const char *extension : { "csv", "json" }) {
		INFO(extension);
		const String path = String("user://test_data_table_array_records.") + extension;
		REQUIRE(DataTable::save_array(records, path) == OK);
		TypedArray<Dictionary> back;
		REQUIRE(DataTable::load_array(path, back) == OK);
		REQUIRE(back.size() == 2);
		CHECK(Dictionary(back[1]) == Dictionary{ { "Id", 2 }, { "Name", "mage" } });
	}
}

TEST_CASE("[DataTable][Array] Records with keys that are no strings are kept") {
	TypedArray<Dictionary> records;
	Dictionary record;
	record["Id"] = 1;
	record[5] = "five";
	records.push_back(record);
	const Ref<DataTable> table = DataTable::create_from_array(records);
	REQUIRE(table.is_valid());
	const int column = table->find_column("5");
	REQUIRE(column != -1);
	CHECK(table->get_cell(0, column) == "five");
	REQUIRE(DataTable::save_array(records, "user://test_data_table_array_keys.json") == OK);
	CHECK(FileAccess::get_file_as_string("user://test_data_table_array_keys.json").contains("\"5\": \"five\""));
}

TEST_CASE("[DataTable][Array] A file never sets the script or the internals of a resource") {
	register_test_classes();
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("item_name", Variant::STRING);
	table->add_column("script", Variant::STRING);
	table->add_column("resource_name", Variant::STRING);
	table->add_row(Dictionary{ { "item_name", "a" }, { "script", "res://other.gd" }, { "resource_name", "named" } });
	TypedArray<ArrayTestItem> items;
	ErrorCollector errors;
	CHECK(table->fill_array(items) == OK);
	REQUIRE(items.size() == 1);
	const Ref<ArrayTestItem> item = items[0];
	CHECK(item->get_item_name() == "a");
	CHECK(item->get_script().is_null());
	CHECK(item->get_name().is_empty());
	CHECK(errors.messages.size() == 2); // One warning per ignored column.
}

TEST_CASE("[DataTable][Array] A value the property rejects is reported once per column") {
	register_test_classes();
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("capped", Variant::INT);
	table->add_row(Dictionary{ { "capped", 50 } });
	table->add_row(Dictionary{ { "capped", 500 } });
	table->add_row(Dictionary{ { "capped", 600 } });
	TypedArray<ArrayTestCapped> items;
	ErrorCollector errors;
	CHECK(table->fill_array(items) == OK);
	REQUIRE(items.size() == 3);
	CHECK(Ref<ArrayTestCapped>(items[0])->get_capped() == 50);
	CHECK(errors.messages.size() == 1);
	CHECK(errors.messages[0].contains("2 cells"));
}
TEST_CASE("[DataTable][Array] Errors leave the target untouched") {
	TypedArray<ArrayTestItem> items = make_items();
	ERR_PRINT_OFF;
	CHECK(DataTable::load_array("user://test_data_table_array_missing.json", items) != OK);
	CHECK(DataTable::load_array("user://test_data_table_array.unknown", items) == ERR_FILE_UNRECOGNIZED);
	ERR_PRINT_ON;
	CHECK(items.size() == 3);
}

} // namespace TestDataTableArray
