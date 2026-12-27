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
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For json, yaml, toml.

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

// The fields of the #478 Item with every typed cell kind: int, float, bool, text and two enums.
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

// Property names as C# classes declare them.
class ArrayTestPascalCost : public Resource {
	GDCLASS(ArrayTestPascalCost, Resource);

	int unit_price = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_unit_price", "value"), &ArrayTestPascalCost::set_unit_price);
		ClassDB::bind_method(D_METHOD("get_unit_price"), &ArrayTestPascalCost::get_unit_price);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "UnitPrice"), "set_unit_price", "get_unit_price");
	}

public:
	void set_unit_price(int p_value) { unit_price = p_value; }
	int get_unit_price() const { return unit_price; }
};

class ArrayTestPascal : public Resource {
	GDCLASS(ArrayTestPascal, Resource);

	String item_name = "unnamed";
	int hp = 10;
	Ref<ArrayTestPascalCost> base_cost;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &ArrayTestPascal::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &ArrayTestPascal::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &ArrayTestPascal::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &ArrayTestPascal::get_hp);
		ClassDB::bind_method(D_METHOD("set_base_cost", "value"), &ArrayTestPascal::set_base_cost);
		ClassDB::bind_method(D_METHOD("get_base_cost"), &ArrayTestPascal::get_base_cost);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "ItemName"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "Hp"), "set_hp", "get_hp");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "BaseCost", PROPERTY_HINT_RESOURCE_TYPE, "ArrayTestPascalCost"), "set_base_cost", "get_base_cost");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_hp(int p_value) { hp = p_value; }
	int get_hp() const { return hp; }
	void set_base_cost(const Ref<ArrayTestPascalCost> &p_value) { base_cost = p_value; }
	Ref<ArrayTestPascalCost> get_base_cost() const { return base_cost; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(ArrayTestItem);
		GDREGISTER_CLASS(ArrayTestPascalCost);
		GDREGISTER_CLASS(ArrayTestPascal);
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

TEST_CASE("[DataTable][Array] A sub-resource that holds itself is cut with one warning") {
	PathGuard icon;
	const TypedArray<ArrayTestAchievement> achievements = make_achievements(icon);
	const Ref<ArrayTestCondition> condition = Ref<ArrayTestAchievement>(achievements[0])->get_conditions()[0];
	condition->set_next(condition);
	{
		ErrorCollector errors;
		ERR_PRINT_OFF;
		const Ref<DataTable> table = DataTable::create_from_array(achievements);
		ERR_PRINT_ON;
		CHECK(table.is_valid());
		int cuts = 0;
		for (const String &message : errors.messages) {
			cuts += message.contains("levels deep");
		}
		CHECK(cuts == 1);
	}
	condition->set_next(Ref<Resource>()); // Free the cycle.
}

static TypedArray<ArrayTestPascal> make_pascal_items() {
	register_test_classes();
	TypedArray<ArrayTestPascal> items;
	for (int i = 0; i < 2; i++) {
		Ref<ArrayTestPascalCost> cost;
		cost.instantiate();
		cost->set_unit_price(5 + i);
		Ref<ArrayTestPascal> item;
		item.instantiate();
		item->set_item_name(i == 0 ? "Sword" : "Shield");
		item->set_hp(40 + i);
		item->set_base_cost(cost);
		items.push_back(item);
	}
	return items;
}

static PackedStringArray get_column_names(const Ref<DataTable> &p_table) {
	PackedStringArray names;
	for (int i = 0; i < p_table->get_column_count(); i++) {
		names.push_back(p_table->get_column_name(i));
	}
	return names;
}

TEST_CASE("[DataTable][Array] Properties in PascalCase are columns in snake_case and back") {
	const TypedArray<ArrayTestPascal> items = make_pascal_items();
	const Ref<DataTable> table = DataTable::create_from_array(items);
	REQUIRE(table.is_valid());
	CHECK(get_column_names(table) == PackedStringArray({ "item_name", "hp", "base_cost" }));
	CHECK(table->get_cell(1, 0) == Variant("Shield"));
	CHECK(table->get_cell(1, 1) == Variant(41));
	CHECK(table->has_cell(0, 2));

	TypedArray<ArrayTestPascal> back;
	REQUIRE(table->fill_array(back) == OK);
	REQUIRE(back.size() == 2);
	const Ref<ArrayTestPascal> shield = back[1];
	CHECK(shield->get_item_name() == "Shield");
	CHECK(shield->get_hp() == 41);
	REQUIRE(shield->get_base_cost().is_valid());
	CHECK(shield->get_base_cost()->get_unit_price() == 6);

	const TypedArray<ArrayTestPascal> none;
	CHECK(get_column_names(DataTable::create_from_array(none)) == PackedStringArray({ "item_name", "hp", "base_cost" }));
	CHECK(Ref<ArrayTestPascal>(DataTableArrayIndex::create(items, "item_name")->get_by_key("Shield")) == Ref<ArrayTestPascal>(items[1]));
}

TEST_CASE("[DataTable][Array] The options give the name case and the selection of PascalCase properties") {
	const TypedArray<ArrayTestPascal> items = make_pascal_items();
	Ref<DataMapperOptions> options;
	options.instantiate();
	options->set_name_case(DataMapperOptions::NAME_CASE_AS_DECLARED);
	Ref<DataTable> table = DataTable::create_from_array(items, Ref<DataLayout>(), options);
	REQUIRE(table.is_valid());
	CHECK(get_column_names(table) == PackedStringArray({ "ItemName", "Hp", "BaseCost" }));
	CHECK(table->get_cell(0, 0) == Variant("Sword"));
	options->set_name_case(DataMapperOptions::NAME_CASE_CAMEL);
	table = DataTable::create_from_array(items, Ref<DataLayout>(), options);
	CHECK(get_column_names(table) == PackedStringArray({ "itemName", "hp", "baseCost" }));
	TypedArray<ArrayTestPascal> back;
	REQUIRE(table->fill_array(back) == OK);
	REQUIRE(back.size() == 2);
	CHECK(Ref<ArrayTestPascal>(back[0])->get_item_name() == "Sword");

	// The selection takes the declared name and every other case form; the columns keep the name case.
	options->set_name_case(DataMapperOptions::NAME_CASE_SNAKE);
	Ref<PropertySelection> selection;
	selection.instantiate();
	options->set_selection(selection);
	for (const char *name : { "ItemName", "item_name", "itemName" }) {
		selection->set_properties(PackedStringArray({ name, "BaseCost.UnitPrice" }));
		table = DataTable::create_from_array(items, Ref<DataLayout>(), options);
		REQUIRE(table.is_valid());
		CHECK(get_column_names(table) == PackedStringArray({ "item_name", "base_cost.unit_price" }));
		CHECK(table->get_cell(1, 0) == Variant("Shield"));
		CHECK(table->get_cell(1, 1) == Variant(6));
	}
	TypedArray<ArrayTestPascal> nested;
	REQUIRE(table->fill_array(nested) == OK);
	REQUIRE(nested.size() == 2);
	REQUIRE(Ref<ArrayTestPascal>(nested[1])->get_base_cost().is_valid());
	CHECK(Ref<ArrayTestPascal>(nested[1])->get_base_cost()->get_unit_price() == 6);

	// A layout of the caller names the columns.
	const Ref<DataLayout> layout = DataLayout::create_from_record(Dictionary{ { "item_name", "" }, { "hp", 1 } });
	table = DataTable::create_from_array(items, layout);
	REQUIRE(table.is_valid());
	CHECK(get_column_names(table) == PackedStringArray({ "item_name", "hp" }));
	CHECK(table->get_cell(1, 1) == Variant(41));
	CHECK(table->get_cell(0, 0) == Variant("Sword"));
}

[[maybe_unused]] static bool stop_at_shield(Object *p_target) {
	return String(p_target->get("ItemName")) == "Shield";
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTable][Array] A file fills objects with properties in PascalCase") {
	const Ref<DataTable> table = DataTable::create_from_array(make_pascal_items());
	REQUIRE(table.is_valid());
	const String path = TestUtils::get_temp_path("pascal.json");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(JSON::stringify(table->get_rows()));
	}
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	Ref<ArrayTestPascal> item;
	item.instantiate();
	CHECK(reader->read_object(item.ptr()) == OK);
	CHECK(item->get_item_name() == "Sword");
	CHECK(item->get_hp() == 40);
	// Another class in the same reader finds its own properties.
	Ref<ArrayTestItem> snake;
	snake.instantiate();
	CHECK(reader->read_object(snake.ptr()) == OK);
	CHECK(snake->get_item_name() == "Shield");
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->read_each_into(item.ptr(), callable_mp_static(&stop_at_shield)) == 2);
	CHECK(item->get_item_name() == "Shield");
	reader->close();
	DirAccess::remove_absolute(path);
}
#endif // MODULE_JSON_ENABLED

static bool keep_reading(Object *p_target) {
	return false;
}

TEST_CASE("[DataTable][Array] The row reader sets an enum by its name, as fill_array does") {
	const String path = TestUtils::get_temp_path("enum_names.csv");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("item_name,item_type,rarity\nPlate,Armor,rare\nElixir,2,EPIC\n");
	}
	Ref<DataTableReader> reader;
	reader.instantiate();
	Ref<RowTestItem> item;
	item.instantiate();
	if (reader->open(path) == OK) { // Only with the csv module.
		CHECK(reader->read_object(item.ptr()) == OK);
		CHECK(item->get_item_type() == 1);
		CHECK(item->get_rarity() == 5);
		CHECK(reader->read_each_into(item.ptr(), callable_mp_static(&keep_reading)) == 1);
		CHECK(item->get_item_type() == 2); // A number stays a number.
		CHECK(item->get_rarity() == 6);

		// Also when the layout of the class types the column as int.
		Ref<DataTable> typed;
		typed.instantiate();
		typed->add_column("item_type", Variant::INT);
		typed->add_column("rarity", Variant::INT);
		REQUIRE(reader->open(path, typed->get_layout()) == OK);
		Ref<RowTestItem> row;
		row.instantiate();
		CHECK(reader->read_object(row.ptr()) == OK);
		CHECK(row->get_item_type() == 1);
		CHECK(row->get_rarity() == 5);
		reader->close();
	}
	DirAccess::remove_absolute(path);
}

} // namespace TestDataTableArray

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
}
