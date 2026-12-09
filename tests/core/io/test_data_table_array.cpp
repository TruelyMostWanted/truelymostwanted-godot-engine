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
#include "core/io/data_table_array.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/serializer_options.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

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

// A setter that returns a value, and an enum whose names are the same after normalizing.
class ArrayTestReturning : public Resource {
	GDCLASS(ArrayTestReturning, Resource);

	int count = 0;
	int kind = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_count", "value"), &ArrayTestReturning::set_count);
		ClassDB::bind_method(D_METHOD("get_count"), &ArrayTestReturning::get_count);
		ClassDB::bind_method(D_METHOD("set_kind", "value"), &ArrayTestReturning::set_kind);
		ClassDB::bind_method(D_METHOD("get_kind"), &ArrayTestReturning::get_kind);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "set_count", "get_count");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "A_B,AB:7,Other"), "set_kind", "get_kind");
	}

public:
	bool set_count(int p_value) {
		count = p_value;
		return true;
	}
	int get_count() const { return count; }
	void set_kind(int p_value) { kind = p_value; }
	int get_kind() const { return kind; }
};

// The fields of the #471 Item with every typed cell kind: int, float, bool, text and two enums.
class RowTestItem : public Resource {
	GDCLASS(RowTestItem, Resource);

	int id = 0;
	String item_name;
	String description;
	int item_level = 1;
	int buy_price = 0;
	int sell_price = 0;
	int required_level = 0;
	int item_type = 0;
	int rarity = 0;
	int max_stack_size = 1;
	bool tradable = false;
	double weight = 0.5;

protected:
	static void _bind_methods() {
#define ROW_PROPERTY(m_type, m_name, m_hint, m_hint_string) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &RowTestItem::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &RowTestItem::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(m_type, #m_name, m_hint, m_hint_string), "set_" #m_name, "get_" #m_name);
		ROW_PROPERTY(Variant::INT, id, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::STRING, item_name, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::STRING, description, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::INT, item_level, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::INT, buy_price, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::INT, sell_price, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::INT, required_level, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::INT, item_type, PROPERTY_HINT_ENUM, "Weapon,Armor,Potion")
		ROW_PROPERTY(Variant::INT, rarity, PROPERTY_HINT_ENUM, "Common,Uncommon,Rare:5,Epic")
		ROW_PROPERTY(Variant::INT, max_stack_size, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::BOOL, tradable, PROPERTY_HINT_NONE, "")
		ROW_PROPERTY(Variant::FLOAT, weight, PROPERTY_HINT_NONE, "")
#undef ROW_PROPERTY
	}

public:
#define ROW_ACCESSORS(m_type, m_name) \
	void set_##m_name(m_type p_value) { \
		m_name = p_value; \
	} \
	m_type get_##m_name() const { \
		return m_name; \
	}
	ROW_ACCESSORS(int, id)
	ROW_ACCESSORS(const String &, item_name)
	ROW_ACCESSORS(const String &, description)
	ROW_ACCESSORS(int, item_level)
	ROW_ACCESSORS(int, buy_price)
	ROW_ACCESSORS(int, sell_price)
	ROW_ACCESSORS(int, required_level)
	ROW_ACCESSORS(int, item_type)
	ROW_ACCESSORS(int, rarity)
	ROW_ACCESSORS(int, max_stack_size)
	ROW_ACCESSORS(bool, tradable)
	ROW_ACCESSORS(double, weight)
#undef ROW_ACCESSORS
};

// The Achievements example of the bug report: a resource in an array that holds a sub-resource array and an external resource.
class ArrayTestCondition : public Resource {
	GDCLASS(ArrayTestCondition, Resource);

	String kind = "none";
	int amount = 1;
	Ref<Resource> next;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_next", "value"), &ArrayTestCondition::set_next);
		ClassDB::bind_method(D_METHOD("get_next"), &ArrayTestCondition::get_next);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "next", PROPERTY_HINT_RESOURCE_TYPE, "ArrayTestCondition"), "set_next", "get_next");
		ClassDB::bind_method(D_METHOD("set_kind", "value"), &ArrayTestCondition::set_kind);
		ClassDB::bind_method(D_METHOD("get_kind"), &ArrayTestCondition::get_kind);
		ClassDB::bind_method(D_METHOD("set_amount", "value"), &ArrayTestCondition::set_amount);
		ClassDB::bind_method(D_METHOD("get_amount"), &ArrayTestCondition::get_amount);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "kind"), "set_kind", "get_kind");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "amount"), "set_amount", "get_amount");
	}

public:
	void set_kind(const String &p_value) { kind = p_value; }
	String get_kind() const { return kind; }
	void set_amount(int p_value) { amount = p_value; }
	int get_amount() const { return amount; }
	void set_next(const Ref<Resource> &p_value) { next = p_value; }
	Ref<Resource> get_next() const { return next; }
};

// A condition with a field of its own, to check that the class of a sub-resource is kept.
class ArrayTestEliteCondition : public ArrayTestCondition {
	GDCLASS(ArrayTestEliteCondition, ArrayTestCondition);

	int rank = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_rank", "value"), &ArrayTestEliteCondition::set_rank);
		ClassDB::bind_method(D_METHOD("get_rank"), &ArrayTestEliteCondition::get_rank);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rank"), "set_rank", "get_rank");
	}

public:
	void set_rank(int p_value) { rank = p_value; }
	int get_rank() const { return rank; }
};

class ArrayTestAchievement : public Resource {
	GDCLASS(ArrayTestAchievement, Resource);

	String title;
	Ref<Resource> icon;
	TypedArray<ArrayTestCondition> conditions;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &ArrayTestAchievement::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &ArrayTestAchievement::get_title);
		ClassDB::bind_method(D_METHOD("set_icon", "value"), &ArrayTestAchievement::set_icon);
		ClassDB::bind_method(D_METHOD("get_icon"), &ArrayTestAchievement::get_icon);
		ClassDB::bind_method(D_METHOD("set_conditions", "value"), &ArrayTestAchievement::set_conditions);
		ClassDB::bind_method(D_METHOD("get_conditions"), &ArrayTestAchievement::get_conditions);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "icon", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_icon", "get_icon");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "conditions", PROPERTY_HINT_ARRAY_TYPE, "ArrayTestCondition"), "set_conditions", "get_conditions");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_icon(const Ref<Resource> &p_value) { icon = p_value; }
	Ref<Resource> get_icon() const { return icon; }
	void set_conditions(const TypedArray<ArrayTestCondition> &p_value) { conditions = p_value; }
	TypedArray<ArrayTestCondition> get_conditions() const { return conditions; }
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
		GDREGISTER_CLASS(ArrayTestCondition);
		GDREGISTER_CLASS(ArrayTestEliteCondition);
		GDREGISTER_CLASS(ArrayTestAchievement);
		GDREGISTER_CLASS(ArrayTestReturning);
		GDREGISTER_CLASS(RowTestItem);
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
	ERR_PRINT_OFF;
	CHECK(table->fill_array(items) == OK);
	ERR_PRINT_ON;
	REQUIRE(items.size() == 1);
	const Ref<ArrayTestItem> item = items[0];
	CHECK(item->get_item_name() == "a");
	CHECK(item->get_script().is_null());
	CHECK(item->get_name().is_empty());
	CHECK(errors.messages.size() == 2); // One warning per ignored column.
}

TEST_CASE("[DataTable][Array] A setter that adjusts a value is accepted silently") {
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
	CHECK(Ref<ArrayTestCapped>(items[1])->get_capped() == 100);
	CHECK(errors.messages.size() == 0);
}

TEST_CASE("[DataTable][Array] Errors leave the target untouched") {
	TypedArray<ArrayTestItem> items = make_items();
	ERR_PRINT_OFF;
	CHECK(DataTable::load_array("user://test_data_table_array_missing.json", items) != OK);
	CHECK(DataTable::load_array("user://test_data_table_array.unknown", items) == ERR_FILE_UNRECOGNIZED);
	ERR_PRINT_ON;
	CHECK(items.size() == 3);
}

static Ref<RowTestItem> make_row(int p_id, const String &p_name, int p_type, int p_rarity) {
	Ref<RowTestItem> item;
	item.instantiate();
	item->set_id(p_id);
	item->set_item_name(p_name);
	item->set_description("A, \"quoted\" item");
	item->set_item_level(p_id * 2);
	item->set_buy_price(100 + p_id);
	item->set_sell_price(50 + p_id);
	item->set_required_level(p_id);
	item->set_item_type(p_type);
	item->set_rarity(p_rarity);
	item->set_max_stack_size(99);
	item->set_tradable(p_id % 2 == 1);
	item->set_weight(1.25 * p_id);
	return item;
}

static TypedArray<RowTestItem> make_rows() {
	register_test_classes();
	TypedArray<RowTestItem> rows;
	rows.push_back(make_row(1, "Sword", 0, 0));
	rows.push_back(make_row(2, "Plate", 1, 5));
	rows.push_back(make_row(3, "Elixir", 2, 6));
	return rows;
}

TEST_CASE("[DataTable][Array] load_array fills every field of an item class in every format") {
	const TypedArray<RowTestItem> rows = make_rows();
	LocalVector<String> extensions = { "json", "csv", "ini", "xml", "gdtable" };
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
	for (const String &extension : extensions) {
		INFO(extension);
		const String path = "user://test_data_table_rows." + extension;
		REQUIRE(DataTable::save_array(rows, path) == OK);
		TypedArray<RowTestItem> back;
		ErrorCollector errors;
		REQUIRE(DataTable::load_array(path, back) == OK);
		CHECK(errors.messages.size() == 0);
		REQUIRE(back.size() == 3);
		for (int i = 0; i < 3; i++) {
			const Ref<RowTestItem> expected = rows[i];
			const Ref<RowTestItem> item = back[i];
			REQUIRE(item.is_valid());
			CHECK(item->get_id() == expected->get_id());
			CHECK(item->get_item_name() == expected->get_item_name());
			CHECK(item->get_description() == expected->get_description());
			CHECK(item->get_item_level() == expected->get_item_level());
			CHECK(item->get_buy_price() == expected->get_buy_price());
			CHECK(item->get_sell_price() == expected->get_sell_price());
			CHECK(item->get_required_level() == expected->get_required_level());
			CHECK(item->get_item_type() == expected->get_item_type());
			CHECK(item->get_rarity() == expected->get_rarity());
			CHECK(item->get_max_stack_size() == expected->get_max_stack_size());
			CHECK(item->get_tradable() == expected->get_tradable());
			CHECK(item->get_weight() == expected->get_weight());
		}
	}
}

TEST_CASE("[DataTable][Array] Enums are read by name, by value and by any spelling") {
	register_test_classes();
	Ref<FileAccess> file = FileAccess::open("user://test_data_table_rows_enums.csv", FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("id,item_type,rarity\n1,ARMOR,rare\n2,potion,Epic\n3,2,5\n4,Unknown,Common\n");
	file.unref();
	TypedArray<RowTestItem> items;
	Ref<DataTableValidation> validation;
	validation.instantiate();
	REQUIRE(DataTable::load_array("user://test_data_table_rows_enums.csv", items, Ref<SerializerOptions>(), validation) == OK);
	REQUIRE(items.size() == 4);
	CHECK(Ref<RowTestItem>(items[0])->get_item_type() == 1);
	CHECK(Ref<RowTestItem>(items[0])->get_rarity() == 5); // Explicit value in the hint.
	CHECK(Ref<RowTestItem>(items[1])->get_item_type() == 2);
	CHECK(Ref<RowTestItem>(items[1])->get_rarity() == 6);
	CHECK(Ref<RowTestItem>(items[2])->get_item_type() == 2);
	CHECK(Ref<RowTestItem>(items[2])->get_rarity() == 5);
	CHECK(Ref<RowTestItem>(items[3])->get_item_type() == 0); // A name that is no member keeps the default.
	CHECK(Ref<RowTestItem>(items[3])->get_rarity() == 0);
	bool found_mismatch = false;
	for (int i = 0; i < validation->get_issue_count(); i++) {
		found_mismatch = found_mismatch || (validation->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_TYPE_MISMATCH && validation->get_issue_column_name(i) == "item_type" && validation->get_issue_row(i) == 3);
	}
	CHECK(found_mismatch);
}

TEST_CASE("[DataTable][Array] Missing and extra columns go into the validation and print nothing") {
	register_test_classes();
	Ref<FileAccess> file = FileAccess::open("user://test_data_table_rows_columns.csv", FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("id,item_name,color\n7,Axe,red\n");
	file.unref();
	TypedArray<RowTestItem> items;
	Ref<DataTableValidation> validation;
	validation.instantiate();
	{
		ErrorCollector errors;
		REQUIRE(DataTable::load_array("user://test_data_table_rows_columns.csv", items, Ref<SerializerOptions>(), validation) == OK);
		CHECK(errors.messages.size() == 0);
	}
	REQUIRE(items.size() == 1);
	CHECK(Ref<RowTestItem>(items[0])->get_id() == 7);
	CHECK(Ref<RowTestItem>(items[0])->get_weight() == 0.5); // Missing column: the default.
	int unknown = 0;
	int missing = 0;
	for (int i = 0; i < validation->get_issue_count(); i++) {
		unknown += validation->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_UNKNOWN_COLUMN && validation->get_issue_column_name(i) == "color";
		missing += validation->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_MISSING_COLUMN;
	}
	CHECK(unknown == 1);
	CHECK(missing == 10); // Twelve properties, two in the file.
	// Without a validation the extra column is a warning, the missing ones are silent.
	TypedArray<RowTestItem> again;
	ErrorCollector warnings;
	ERR_PRINT_OFF;
	REQUIRE(DataTable::load_array("user://test_data_table_rows_columns.csv", again) == OK);
	ERR_PRINT_ON;
	CHECK(warnings.messages.size() == 1);
}

TEST_CASE("[DataTable][Array] Typed cells honor the setter of the property") {
	register_test_classes();
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("capped", Variant::INT);
	table->add_row(Dictionary{ { "capped", 50 } });
	table->add_row(Dictionary{ { "capped", 500 } });
	table->add_row(Dictionary{ { "capped", 600 } });
	REQUIRE(table->save("user://test_data_table_rows_capped.gdtable") == OK);
	TypedArray<ArrayTestCapped> items;
	ErrorCollector errors;
	REQUIRE(DataTable::load_array("user://test_data_table_rows_capped.gdtable", items) == OK);
	REQUIRE(items.size() == 3);
	CHECK(Ref<ArrayTestCapped>(items[0])->get_capped() == 50);
	CHECK(Ref<ArrayTestCapped>(items[1])->get_capped() == 100); // The setter ran.
	CHECK(errors.messages.size() == 0);
}

TEST_CASE("[DataTable][Array] DataTableArrayIndex finds elements by key and follows changes") {
	TypedArray<RowTestItem> rows = make_rows();
	const Ref<DataTableArrayIndex> index = DataTableArrayIndex::create(rows, "id");
	REQUIRE(index.is_valid());
	CHECK(Ref<RowTestItem>(index->get_by_key(2))->get_item_name() == "Plate");
	CHECK(Ref<RowTestItem>(index->get_by_key("3"))->get_item_name() == "Elixir"); // Keys are compared as text.
	CHECK(index->get_by_key(9).get_type() == Variant::NIL);
	CHECK_FALSE(index->has_key(9));
	rows.push_back(make_row(9, "Bow", 0, 0));
	CHECK(index->has_key(9));
	Ref<RowTestItem>(rows[0])->set_id(40);
	CHECK(index->get_by_key(1).get_type() == Variant::NIL); // The element no longer has this key: the index is built again.
	const Ref<RowTestItem> sword = index->get_by_key(40);
	REQUIRE(sword.is_valid());
	CHECK(sword->get_item_name() == "Sword");
	ERR_PRINT_OFF;
	CHECK(DataTableArrayIndex::create(rows).is_null()); // No key column given or set.
	TypedArray<int> numbers;
	CHECK(DataTableArrayIndex::create(numbers, "id").is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Array] A setter that returns a value does not write through a null return") {
	register_test_classes();
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("count", Variant::INT);
	table->add_row(Dictionary{ { "count", 5 } });
	REQUIRE(table->save("user://test_data_table_rows_returning.gdtable") == OK);
	TypedArray<ArrayTestReturning> items;
	REQUIRE(DataTable::load_array("user://test_data_table_rows_returning.gdtable", items) == OK);
	REQUIRE(items.size() == 1);
	CHECK(Ref<ArrayTestReturning>(items[0])->get_count() == 5);
}

TEST_CASE("[DataTable][Array] Enum names that are the same after normalizing keep the first and warn") {
	register_test_classes();
	Ref<FileAccess> file = FileAccess::open("user://test_data_table_rows_enum.csv", FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("kind\nab\n");
	file.unref();
	TypedArray<ArrayTestReturning> items;
	ErrorCollector errors;
	ERR_PRINT_OFF;
	REQUIRE(DataTable::load_array("user://test_data_table_rows_enum.csv", items) == OK);
	ERR_PRINT_ON;
	REQUIRE(items.size() == 1);
	CHECK(Ref<ArrayTestReturning>(items[0])->get_kind() == 0); // "A_B" is the first.
	CHECK(errors.messages.size() == 1);
}

TEST_CASE("[DataTable][Array] The validation is ignored for Dictionary targets") {
	Ref<FileAccess> file = FileAccess::open("user://test_data_table_rows_records.csv", FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("id,name\n1,Axe\n");
	file.unref();
	TypedArray<Dictionary> records;
	Ref<DataTableValidation> validation;
	validation.instantiate();
	ErrorCollector errors;
	REQUIRE(DataTable::load_array("user://test_data_table_rows_records.csv", records, Ref<SerializerOptions>(), validation) == OK);
	CHECK(records.size() == 1);
	CHECK(validation->get_issue_count() == 0);
	CHECK(errors.messages.size() == 0);
}

TEST_CASE("[DataTable][Array] DataTableArrayIndex ignores null and empty keys") {
	TypedArray<RowTestItem> rows = make_rows();
	Ref<RowTestItem> unnamed;
	unnamed.instantiate();
	rows.push_back(unnamed);
	const Ref<DataTableArrayIndex> index = DataTableArrayIndex::create(rows, "item_name");
	REQUIRE(index.is_valid());
	CHECK_FALSE(index->has_key(Variant()));
	CHECK_FALSE(index->has_key(""));
	CHECK(index->has_key("Plate"));
}

static const char *ACHIEVEMENT_ICON = "res://array_test_icon.tres";
static const char *ICON_SECRET = "icon-secret-field";

// Frees the path of a resource, also when a REQUIRE fails.
struct PathGuard {
	Ref<Resource> resource;
	~PathGuard() {
		if (resource.is_valid()) {
			resource->set_path("");
		}
	}
};

// One achievement with one condition (a sub-resource) and an icon (a resource in a file with a stored property, as
// an imported texture has).
static TypedArray<ArrayTestAchievement> make_achievements(PathGuard &r_icon) {
	register_test_classes();
	Ref<ArrayTestCondition> icon;
	icon.instantiate();
	icon->set_kind(ICON_SECRET);
	icon->set_path(ACHIEVEMENT_ICON, true);
	r_icon.resource = icon;
	Ref<ArrayTestCondition> condition;
	condition.instantiate();
	condition->set_kind("kills");
	condition->set_amount(25);
	TypedArray<ArrayTestCondition> conditions;
	conditions.push_back(condition);
	Ref<ArrayTestAchievement> achievement;
	achievement.instantiate();
	achievement->set_title("Slayer");
	achievement->set_icon(icon);
	achievement->set_conditions(conditions);
	TypedArray<ArrayTestAchievement> achievements;
	achievements.push_back(achievement);
	return achievements;
}

static void check_achievements(const Array &p_achievements) {
	REQUIRE(p_achievements.size() == 1);
	const Ref<ArrayTestAchievement> achievement = p_achievements[0];
	REQUIRE(achievement.is_valid());
	CHECK(achievement->get_title() == "Slayer");
	REQUIRE(achievement->get_icon().is_valid());
	CHECK(achievement->get_icon()->get_path() == ACHIEVEMENT_ICON);
	REQUIRE(achievement->get_conditions().size() == 1);
	const Ref<ArrayTestCondition> condition = achievement->get_conditions()[0];
	REQUIRE(condition.is_valid());
	CHECK(condition->is_built_in());
	CHECK(condition->get_kind() == "kills");
	CHECK(condition->get_amount() == 25);
	CHECK(condition->get_next().is_null());
}

TEST_CASE("[DataTable][Array] Sub-resources are written as data and external resources as their path") {
	PathGuard icon;
	const TypedArray<ArrayTestAchievement> achievements = make_achievements(icon);
	LocalVector<String> extensions = { "json", "ini", "csv", "xml" };
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
	for (const String &extension : extensions) {
		INFO(extension);
		const String path = "user://test_data_table_achievements." + extension;
		REQUIRE(DataTable::save_array(achievements, path) == OK);
		const String text = FileAccess::get_file_as_string(path);
		CHECK(text.contains(ACHIEVEMENT_ICON));
		CHECK(text.contains("kills"));
		CHECK_FALSE(text.contains(ICON_SECRET)); // The fields of a resource in a file are not written, only its path.
		CHECK_FALSE(text.contains("Object("));
		CHECK_FALSE(text.contains("<ArrayTestCondition"));
		CHECK_FALSE(text.contains(".ctex"));
		TypedArray<ArrayTestAchievement> back;
		REQUIRE(DataTable::load_array(path, back) == OK);
		check_achievements(back);
	}
	const String json = FileAccess::get_file_as_string("user://test_data_table_achievements.json");
	CHECK(json.contains("\"amount\""));
	CHECK(json.contains("\"kind\""));
}

TEST_CASE("[DataTable][Array] Create Table keeps sub-resources as records and external resources as paths") {
	PathGuard icon;
	const TypedArray<ArrayTestAchievement> achievements = make_achievements(icon);
	const Ref<DataTable> table = DataTable::create_from_array(achievements);
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_cell(0, table->find_column("title")) == "Slayer");
	CHECK(table->get_cell(0, table->find_column("icon")) == ACHIEVEMENT_ICON);
	CHECK(table->get_column_type(table->find_column("icon")) == Variant::STRING); // Only paths: the path column stays.
	const Array conditions = table->get_cell(0, table->find_column("conditions"));
	REQUIRE(conditions.size() == 1);
	REQUIRE(conditions[0].get_type() == Variant::DICTIONARY);
	const Dictionary condition = conditions[0];
	CHECK(condition["kind"] == "kills");
	CHECK(condition["amount"] == Variant(25));
	TypedArray<ArrayTestAchievement> back;
	CHECK(table->fill_array(back) == OK);
	check_achievements(back);
}

TEST_CASE("[DataTable][Array] A subclass and a null element of a sub-resource array come back as they were") {
	PathGuard icon;
	const TypedArray<ArrayTestAchievement> achievements = make_achievements(icon);
	const Ref<ArrayTestAchievement> achievement = achievements[0];
	Ref<ArrayTestEliteCondition> elite;
	elite.instantiate();
	elite->set_kind("boss");
	elite->set_rank(3);
	TypedArray<ArrayTestCondition> conditions = achievement->get_conditions();
	conditions.insert(0, elite);
	conditions.insert(1, Variant());
	achievement->set_conditions(conditions);
	for (const char *extension : { "json", "ini" }) {
		INFO(extension);
		const String path = String("user://test_data_table_achievements_sub.") + extension;
		REQUIRE(DataTable::save_array(achievements, path) == OK);
		TypedArray<ArrayTestAchievement> back;
		ErrorCollector errors;
		REQUIRE(DataTable::load_array(path, back) == OK);
		CHECK(errors.messages.size() == 0);
		REQUIRE(back.size() == 1);
		const TypedArray<ArrayTestCondition> back_conditions = Ref<ArrayTestAchievement>(back[0])->get_conditions();
		REQUIRE(back_conditions.size() == 3);
		const Ref<ArrayTestEliteCondition> back_elite = back_conditions[0];
		REQUIRE(back_elite.is_valid());
		CHECK(back_elite->get_kind() == "boss");
		CHECK(back_elite->get_rank() == 3);
		CHECK(back_conditions[1].get_type() == Variant::NIL);
		const Ref<ArrayTestCondition> base = back_conditions[2];
		REQUIRE(base.is_valid());
		CHECK(base->get_class() == "ArrayTestCondition");
		CHECK(base->get_kind() == "kills");
	}
}

TEST_CASE("[DataTable][Array] A sub-resource that holds itself is cut with one warning") {
	PathGuard icon;
	const TypedArray<ArrayTestAchievement> achievements = make_achievements(icon);
	const Ref<ArrayTestCondition> condition = Ref<ArrayTestAchievement>(achievements[0])->get_conditions()[0];
	condition->set_next(condition);
	{
		ErrorCollector errors;
		const Ref<DataTable> table = DataTable::create_from_array(achievements);
		CHECK(table.is_valid());
		int cuts = 0;
		for (const String &message : errors.messages) {
			cuts += message.contains("levels deep");
		}
		CHECK(cuts == 1);
	}
	condition->set_next(Ref<Resource>()); // Free the cycle.
}

// How an element holds a resource in the mixed-column cases: none, a resource in a file, a built-in resource.
enum MixedForm {
	MIXED_NULL,
	MIXED_FILE,
	MIXED_EMBEDDED,
};

static const MixedForm MIXED_CASES[][4] = {
	{ MIXED_FILE, MIXED_FILE, MIXED_FILE, MIXED_FILE },
	{ MIXED_EMBEDDED, MIXED_EMBEDDED, MIXED_EMBEDDED, MIXED_EMBEDDED },
	{ MIXED_FILE, MIXED_EMBEDDED, MIXED_EMBEDDED, MIXED_FILE },
	{ MIXED_EMBEDDED, MIXED_FILE, MIXED_FILE, MIXED_EMBEDDED },
	{ MIXED_NULL, MIXED_EMBEDDED, MIXED_FILE, MIXED_NULL },
	{ MIXED_NULL, MIXED_EMBEDDED, MIXED_NULL, MIXED_EMBEDDED },
};
static const char *MIXED_CASE_NAMES[] = { "all in files", "all built in", "file first", "built-in first", "nulls, mixed", "nulls, built in" };

// The resource of row `p_row`: a built-in condition holds the resource in a file as its own `next` in odd rows.
static Ref<Resource> make_mixed_value(MixedForm p_form, int p_row, const Ref<Resource> &p_file) {
	if (p_form == MIXED_FILE) {
		return p_file;
	}
	if (p_form == MIXED_NULL) {
		return Ref<Resource>();
	}
	Ref<ArrayTestCondition> embedded;
	embedded.instantiate();
	embedded->set_kind(vformat("embedded-%d", p_row));
	embedded->set_amount(10 + p_row);
	if (p_row % 2 == 1) {
		embedded->set_next(p_file);
	}
	return embedded;
}

static void check_mixed_value(const Ref<Resource> &p_value, MixedForm p_form, int p_row) {
	INFO("row ", p_row);
	if (p_form == MIXED_NULL) {
		CHECK(p_value.is_null());
		return;
	}
	REQUIRE(p_value.is_valid());
	if (p_form == MIXED_FILE) {
		CHECK(p_value->get_path() == ACHIEVEMENT_ICON);
		return;
	}
	const Ref<ArrayTestCondition> embedded = p_value;
	REQUIRE(embedded.is_valid());
	CHECK(embedded->is_built_in());
	CHECK(embedded->get_class() == "ArrayTestCondition");
	CHECK(embedded->get_kind() == vformat("embedded-%d", p_row));
	CHECK(embedded->get_amount() == 10 + p_row);
	if (p_row % 2 == 1) {
		REQUIRE(embedded->get_next().is_valid());
		CHECK(embedded->get_next()->get_path() == ACHIEVEMENT_ICON);
	} else {
		CHECK(embedded->get_next().is_null());
	}
}

// Rows of conditions (`next` is declared as the class of its resources: CSV and INI flatten it when all are built in)
// and of achievements (`icon` is declared as Resource: never flattened).
static void make_mixed_rows(const MixedForm *p_forms, const Ref<Resource> &p_file, TypedArray<ArrayTestCondition> &r_conditions, TypedArray<ArrayTestAchievement> &r_achievements) {
	for (int row = 0; row < 4; row++) {
		Ref<ArrayTestCondition> condition;
		condition.instantiate();
		condition->set_kind(vformat("row-%d", row));
		condition->set_next(make_mixed_value(p_forms[row], row, p_file));
		r_conditions.push_back(condition);
		Ref<ArrayTestAchievement> achievement;
		achievement.instantiate();
		achievement->set_title(vformat("row-%d", row));
		achievement->set_icon(make_mixed_value(p_forms[row], row, p_file));
		r_achievements.push_back(achievement);
	}
}

static void check_mixed_rows(const MixedForm *p_forms, const Array &p_conditions, const Array &p_achievements) {
	REQUIRE(p_conditions.size() == 4);
	REQUIRE(p_achievements.size() == 4);
	for (int row = 0; row < 4; row++) {
		const Ref<ArrayTestCondition> condition = p_conditions[row];
		REQUIRE(condition.is_valid());
		CHECK(condition->get_kind() == vformat("row-%d", row));
		check_mixed_value(condition->get_next(), p_forms[row], row);
		const Ref<ArrayTestAchievement> achievement = p_achievements[row];
		REQUIRE(achievement.is_valid());
		CHECK(achievement->get_title() == vformat("row-%d", row));
		check_mixed_value(achievement->get_icon(), p_forms[row], row);
	}
}

TEST_CASE("[DataTable][Array] A column of resources in files and built-in ones keeps each cell in its own form") {
	PathGuard file;
	make_achievements(file); // The resource in a file.
	LocalVector<String> extensions = { "json", "csv", "ini", "cfg", "xml" };
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
	for (int index = 0; index < int(sizeof(MIXED_CASES) / sizeof(MIXED_CASES[0])); index++) {
		INFO(MIXED_CASE_NAMES[index]);
		const MixedForm *forms = MIXED_CASES[index];
		TypedArray<ArrayTestCondition> conditions;
		TypedArray<ArrayTestAchievement> achievements;
		make_mixed_rows(forms, file.resource, conditions, achievements);
		for (const String &extension : extensions) {
			INFO(extension);
			const String conditions_path = "user://test_data_table_mixed_conditions." + extension;
			const String achievements_path = "user://test_data_table_mixed_achievements." + extension;
			REQUIRE(DataTable::save_array(conditions, conditions_path) == OK);
			REQUIRE(DataTable::save_array(achievements, achievements_path) == OK);
			for (const String &path : { conditions_path, achievements_path }) {
				const String text = FileAccess::get_file_as_string(path);
				CHECK_FALSE(text.contains(ICON_SECRET)); // A resource in a file is only its path, never its fields.
				CHECK_FALSE(text.contains("res://{"));
			}
			TypedArray<ArrayTestCondition> back_conditions;
			TypedArray<ArrayTestAchievement> back_achievements;
			ErrorCollector errors;
			REQUIRE(DataTable::load_array(conditions_path, back_conditions) == OK);
			REQUIRE(DataTable::load_array(achievements_path, back_achievements) == OK);
			CHECK(errors.messages.size() == 0);
			check_mixed_rows(forms, back_conditions, back_achievements);
		}
		// The DataTable: Create Table and back, in every nested mode.
		for (const SerializerOptions::NestedLayout mode : { SerializerOptions::NESTED_DEFAULT, SerializerOptions::NESTED_FLATTEN, SerializerOptions::NESTED_OBJECT, SerializerOptions::NESTED_PATH }) {
			INFO("DataTable, nested mode ", int(mode));
			Ref<SerializerOptions> options;
			options.instantiate();
			options->set_nested_mode(mode);
			const Ref<DataTable> conditions_table = DataTable::create_from_array(conditions, Ref<DataTableSchema>(), options);
			const Ref<DataTable> achievements_table = DataTable::create_from_array(achievements, Ref<DataTableSchema>(), options);
			REQUIRE(conditions_table.is_valid());
			REQUIRE(achievements_table.is_valid());
			TypedArray<ArrayTestCondition> back_conditions;
			TypedArray<ArrayTestAchievement> back_achievements;
			ErrorCollector errors;
			CHECK(conditions_table->fill_array(back_conditions) == OK);
			CHECK(achievements_table->fill_array(back_achievements) == OK);
			CHECK(errors.messages.size() == 0);
			check_mixed_rows(forms, back_conditions, back_achievements);
		}
	}
}

TEST_CASE("[DataTable][Array] A record written as the text of a path column is read back as the resource") {
	// Files written before the fix: a built-in resource in a column of paths, as record text.
	PathGuard file;
	make_achievements(file);
	Ref<FileAccess> csv = FileAccess::open("user://test_data_table_mixed_old.csv", FileAccess::WRITE);
	REQUIRE(csv.is_valid());
	csv->store_string("title,icon\nfirst,res://array_test_icon.tres\nsecond,\"{ \"\"$type\"\": \"\"ArrayTestCondition\"\", \"\"kind\"\": \"\"embedded-1\"\", \"\"amount\"\": 11, \"\"next\"\": \"\"res://array_test_icon.tres\"\" }\"\n");
	csv.unref();
	TypedArray<ArrayTestAchievement> back;
	ErrorCollector errors;
	REQUIRE(DataTable::load_array("user://test_data_table_mixed_old.csv", back) == OK);
	CHECK(errors.messages.size() == 0);
	REQUIRE(back.size() == 2);
	check_mixed_value(Ref<ArrayTestAchievement>(back[0])->get_icon(), MIXED_FILE, 0);
	check_mixed_value(Ref<ArrayTestAchievement>(back[1])->get_icon(), MIXED_EMBEDDED, 1);
}

TEST_CASE("[DataTable][Array] A path inside a record that does not load or is of another class leaves the field null with a warning") {
	PathGuard file;
	make_achievements(file);
	PathGuard other;
	other.resource = make_item("other", 1, 1.0);
	other.resource->set_path("res://array_test_other_item.tres", true);
	Ref<FileAccess> csv = FileAccess::open("user://test_data_table_record_paths.csv", FileAccess::WRITE);
	REQUIRE(csv.is_valid());
	csv->store_string("title,icon\n"
					  "missing,\"{ \"\"$type\"\": \"\"ArrayTestCondition\"\", \"\"kind\"\": \"\"a\"\", \"\"next\"\": \"\"res://array_test_missing.tres\"\" }\"\n"
					  "other,\"{ \"\"$type\"\": \"\"ArrayTestCondition\"\", \"\"kind\"\": \"\"b\"\", \"\"next\"\": \"\"res://array_test_other_item.tres\"\" }\"\n");
	csv.unref();
	TypedArray<ArrayTestAchievement> back;
	ErrorCollector errors;
	REQUIRE(DataTable::load_array("user://test_data_table_record_paths.csv", back) == OK);
	REQUIRE(back.size() == 2);
	const char *kinds[] = { "a", "b" };
	for (int row = 0; row < 2; row++) {
		INFO("row ", row);
		const Ref<ArrayTestCondition> icon = Ref<ArrayTestAchievement>(back[row])->get_icon();
		REQUIRE(icon.is_valid()); // The record is kept; only its field is left out.
		CHECK(icon->get_kind() == kinds[row]);
		CHECK(icon->get_next().is_null());
	}
	int warnings = 0;
	for (const String &message : errors.messages) {
		warnings += message.contains("The column \"icon\": 2 cells");
	}
	CHECK(warnings == 1);
}

} // namespace TestDataTableArray
