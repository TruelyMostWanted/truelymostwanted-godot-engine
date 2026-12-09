/**************************************************************************/
/*  test_resource_data_transfer.cpp                                       */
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

TEST_FORCE_LINK(test_resource_data_transfer)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/object/class_db.h"
#include "editor/data/resource_data_transfer.h"

namespace TestResourceDataTransfer {

typedef ResourceTextSerializer RTS;

class ResourceDataTransferTestItem : public Resource {
	GDCLASS(ResourceDataTransferTestItem, Resource);

	String item_name;
	int64_t hp = 10;
	double speed = 1.0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &ResourceDataTransferTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &ResourceDataTransferTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &ResourceDataTransferTestItem::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &ResourceDataTransferTestItem::get_hp);
		ClassDB::bind_method(D_METHOD("set_speed", "value"), &ResourceDataTransferTestItem::set_speed);
		ClassDB::bind_method(D_METHOD("get_speed"), &ResourceDataTransferTestItem::get_speed);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed"), "set_speed", "get_speed");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_hp(int64_t p_value) { hp = p_value; }
	int64_t get_hp() const { return hp; }
	void set_speed(double p_value) { speed = p_value; }
	double get_speed() const { return speed; }
};

class ResourceDataTransferTestList : public Resource {
	GDCLASS(ResourceDataTransferTestList, Resource);

	TypedArray<ResourceDataTransferTestItem> entries;
	int unused = 3;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_entries", "value"), &ResourceDataTransferTestList::set_entries);
		ClassDB::bind_method(D_METHOD("get_entries"), &ResourceDataTransferTestList::get_entries);
		ClassDB::bind_method(D_METHOD("set_unused", "value"), &ResourceDataTransferTestList::set_unused);
		ClassDB::bind_method(D_METHOD("get_unused"), &ResourceDataTransferTestList::get_unused);
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, "ResourceDataTransferTestItem"), "set_entries", "get_entries");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "unused"), "set_unused", "get_unused");
	}

public:
	void set_entries(const TypedArray<ResourceDataTransferTestItem> &p_value) { entries = p_value; }
	TypedArray<ResourceDataTransferTestItem> get_entries() const { return entries; }
	void set_unused(int p_value) { unused = p_value; }
	int get_unused() const { return unused; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(ResourceDataTransferTestItem);
		GDREGISTER_CLASS(ResourceDataTransferTestList);
		registered = true;
	}
}

static Ref<ResourceDataTransferTestItem> make_item(const String &p_name, int64_t p_hp) {
	register_test_classes();
	Ref<ResourceDataTransferTestItem> item;
	item.instantiate();
	item->set_item_name(p_name);
	item->set_hp(p_hp);
	return item;
}

TEST_CASE("[ResourceDataTransfer] Arrays that are tables") {
	register_test_classes();
	Array items;
	items.set_typed(Variant::OBJECT, "ResourceDataTransferTestItem", Variant());
	CHECK(ResourceDataTransfer::is_table_array(items)); // Also when empty.
	Array records;
	CHECK_FALSE(ResourceDataTransfer::is_table_array(records)); // Untyped and empty.
	records.push_back(Dictionary{ { "a", 1 } });
	CHECK(ResourceDataTransfer::is_table_array(records));
	records.push_back(1);
	CHECK_FALSE(ResourceDataTransfer::is_table_array(records));
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	CHECK_FALSE(ResourceDataTransfer::is_table_array(numbers));
	CHECK_FALSE(ResourceDataTransfer::is_table_array(Variant(5)));
}

TEST_CASE("[ResourceDataTransfer] Table of a resource") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Id", Variant::INT);
	table->add_row(Dictionary{ { "Id", 1 } });
	CHECK(ResourceDataTransfer::get_resource_table(table) == table);
	CHECK(ResourceDataTransfer::get_resource_table(make_item("a", 1)).is_null());
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("Id,Name\n1,knight\n2,mage\n") == OK);
	const Ref<DataTable> csv_table = ResourceDataTransfer::get_resource_table(csv);
	REQUIRE(csv_table.is_valid());
	CHECK(csv_table->get_row_count() == 2);
	// A table is written as records, not in its storage form.
	CHECK(csv_table->to_text(DataTable::FORMAT_JSON).contains("\"Name\": \"knight\""));
	CHECK(ResourceDataTransfer::get_table_format(RTS::FORMAT_CSV) == DataTable::FORMAT_CSV);
}

TEST_CASE("[ResourceDataTransfer] CSV import: a property is in the file by presence, not by value") {
	register_test_classes();
	RTS::Options options = RTS::get_options(Ref<SerializerOptions>());
	String error;
	Vector<ResourceDataTransfer::Change> changes;

	Ref<ResourceDataTransferTestList> full;
	full.instantiate();
	TypedArray<ResourceDataTransferTestItem> entries;
	entries.push_back(make_item("knight", 100));
	full->set_entries(entries);
	String full_text;
	REQUIRE(RTS::write_format(RTS::FORMAT_CSV, full, options, full_text, error) == OK);

	Ref<ResourceDataTransferTestList> empty;
	empty.instantiate();
	String empty_text;
	REQUIRE(RTS::write_format(RTS::FORMAT_CSV, empty, options, empty_text, error) == OK);

	// The list is in the file, the other property is not (it keeps its value, also when the file would equal the default).
	empty->set_unused(9);
	REQUIRE(ResourceDataTransfer::get_import_changes(empty, RTS::FORMAT_CSV, full_text, changes, error) == OK);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].property == StringName("entries"));

	// A file with no rows empties the list: the default value of the property counts as in the file.
	REQUIRE(ResourceDataTransfer::get_import_changes(full, RTS::FORMAT_CSV, empty_text, changes, error) == OK);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].property == StringName("entries"));
	CHECK(Array(changes[0].new_value).is_empty());
}
TEST_CASE("[ResourceDataTransfer] Import diff") {
	const Ref<ResourceDataTransferTestItem> item = make_item("knight", 100);
	Vector<ResourceDataTransfer::Change> changes;
	String error;

	// Only the keys of the file: a missing key keeps its value.
	REQUIRE(ResourceDataTransfer::get_import_changes(item, RTS::FORMAT_JSON, R"({"hp": 120, "speed": 1.0})", changes, error) == OK);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].property == StringName("hp"));
	CHECK(int(changes[0].old_value) == 100);
	CHECK(int(changes[0].new_value) == 120);

	// A key set to the class default still counts (read exactly from the file).
	REQUIRE(ResourceDataTransfer::get_import_changes(item, RTS::FORMAT_JSON, R"({"item_name": ""})", changes, error) == OK);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].new_value == Variant(""));

	// A file that does not parse fails.
	ERR_PRINT_OFF;
	CHECK(ResourceDataTransfer::get_import_changes(item, RTS::FORMAT_JSON, "{", changes, error) != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(error.is_empty());
}

} // namespace TestResourceDataTransfer

#endif // TOOLS_ENABLED
