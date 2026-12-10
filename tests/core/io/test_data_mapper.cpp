/**************************************************************************/
/*  test_data_mapper.cpp                                                  */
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

TEST_FORCE_LINK(test_data_mapper)

#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/io/resource.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

namespace TestDataMapper {

class DmItem : public Resource {
	GDCLASS(DmItem, Resource);

	String item_name;
	int price = 1;
	double unit_price = 0.5;
	int rarity = 0;
	int kind = 0;
	int value = 7;
	Color tint = Color(1, 0, 0, 1);
	Ref<DmItem> child;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &DmItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &DmItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &DmItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &DmItem::get_price);
		ClassDB::bind_method(D_METHOD("set_unit_price", "value"), &DmItem::set_unit_price);
		ClassDB::bind_method(D_METHOD("get_unit_price"), &DmItem::get_unit_price);
		ClassDB::bind_method(D_METHOD("set_rarity", "value"), &DmItem::set_rarity);
		ClassDB::bind_method(D_METHOD("get_rarity"), &DmItem::get_rarity);
		ClassDB::bind_method(D_METHOD("set_kind", "value"), &DmItem::set_kind);
		ClassDB::bind_method(D_METHOD("get_kind"), &DmItem::get_kind);
		ClassDB::bind_method(D_METHOD("set_value", "value"), &DmItem::set_value);
		ClassDB::bind_method(D_METHOD("get_value"), &DmItem::get_value);
		ClassDB::bind_method(D_METHOD("set_tint", "value"), &DmItem::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &DmItem::get_tint);
		ClassDB::bind_method(D_METHOD("set_child", "value"), &DmItem::set_child);
		ClassDB::bind_method(D_METHOD("get_child"), &DmItem::get_child);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "unit_price"), "set_unit_price", "get_unit_price");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rarity", PROPERTY_HINT_ENUM, "Common,Rare,Epic"), "set_rarity", "get_rarity");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "KIND_SWORD,KIND_SHIELD"), "set_kind", "get_kind");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "child", PROPERTY_HINT_RESOURCE_TYPE, "DmItem"), "set_child", "get_child");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_price(int p_value) { price = p_value; }
	int get_price() const { return price; }
	void set_unit_price(double p_value) { unit_price = p_value; }
	double get_unit_price() const { return unit_price; }
	void set_rarity(int p_value) { rarity = p_value; }
	int get_rarity() const { return rarity; }
	void set_kind(int p_value) { kind = p_value; }
	int get_kind() const { return kind; }
	void set_value(int p_value) { value = p_value; }
	int get_value() const { return value; }
	void set_tint(const Color &p_value) { tint = p_value; }
	Color get_tint() const { return tint; }
	void set_child(const Ref<DmItem> &p_value) { child = p_value; }
	Ref<DmItem> get_child() const { return child; }
};

class DmOther : public Resource {
	GDCLASS(DmOther, Resource);

	int amount = 3;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_amount", "value"), &DmOther::set_amount);
		ClassDB::bind_method(D_METHOD("get_amount"), &DmOther::get_amount);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "amount"), "set_amount", "get_amount");
	}

public:
	void set_amount(int p_value) { amount = p_value; }
	int get_amount() const { return amount; }
};

// Converter target: the values are one number.
class DmConverterHelper : public Object {
	GDCLASS(DmConverterHelper, Object);

public:
	Variant to_values(const Variant &p_object) const {
		Ref<DmOther> other = p_object;
		return int64_t(other->get_amount()) * 10;
	}
	Variant from_values(const Variant &p_values) const {
		Ref<DmOther> other;
		other.instantiate();
		other->set_amount(int(int64_t(p_values) / 10));
		return other;
	}
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(DmItem);
		GDREGISTER_CLASS(DmOther);
	}
}

static Ref<DmItem> make_item(const String &p_name, int p_price, int p_rarity) {
	Ref<DmItem> item;
	item.instantiate();
	item->set_item_name(p_name);
	item->set_price(p_price);
	item->set_rarity(p_rarity);
	return item;
}

TEST_CASE("[DataMapper] A typed array round-trips without a type marker") {
	register_test_classes();
	TypedArray<DmItem> items;
	items.push_back(make_item("sword", 10, 1));
	items.push_back(make_item("shield", 20, 2));
	const Variant values = DataMapper::get_singleton()->to_values(items);
	REQUIRE(values.get_type() == Variant::ARRAY);
	const Array array = values;
	CHECK(array.size() == 2);
	const Dictionary first = array[0];
	CHECK_FALSE(first.has("$type"));
	CHECK(first["item_name"] == "sword");
	CHECK(first["rarity"] == "rare");
	CHECK(first["tint"] == "#ff0000");

	TypedArray<DmItem> back;
	CHECK(DataMapper::get_singleton()->from_values_into(values, back) == OK);
	REQUIRE(back.size() == 2);
	Ref<DmItem> second = back[1];
	CHECK(second->get_item_name() == "shield");
	CHECK(second->get_price() == 20);
	CHECK(second->get_rarity() == 2);
}

TEST_CASE("[DataMapper] from_values builds one object from a class name and accepts text and every enum form") {
	register_test_classes();
	Dictionary values;
	values["item_name"] = "bow";
	values["price"] = "120";
	values["rarity"] = "EPIC";
	values["kind"] = "KIND_SHIELD";
	values["tint"] = "#00ff00";
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(values, "DmItem");
	REQUIRE(result->is_ok());
	Ref<DmItem> item = result->get_value();
	REQUIRE(item.is_valid());
	CHECK(item->get_price() == 120);
	CHECK(item->get_rarity() == 2);
	CHECK(item->get_kind() == 1);
	CHECK(item->get_tint() == Color(0, 1, 0, 1));

	values["rarity"] = 1;
	Ref<DmItem> by_number = DataMapper::get_singleton()->try_from_values(values, "DmItem")->get_value();
	CHECK(by_number->get_rarity() == 1);
}

TEST_CASE("[DataMapper] Enum names are lower case without the shared prefix") {
	register_test_classes();
	Ref<DmItem> item = make_item("a", 1, 0);
	item->set_kind(1);
	const Dictionary values = DataMapper::get_singleton()->try_to_values(item)->get_value();
	CHECK(values["kind"] == "shield");
}

TEST_CASE("[DataMapper] A bad value gives a DataResult with the variable") {
	register_test_classes();
	Array records;
	Dictionary good;
	good["price"] = 1;
	Dictionary bad;
	bad["price"] = "abc";
	records.push_back(good);
	records.push_back(bad);
	TypedArray<DmItem> target;
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values_into(records, target);
	CHECK_FALSE(result->is_ok());
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable() == "[1].price");
	CHECK_FALSE(result->get_error_message().is_empty());
	CHECK(target.is_empty());
}

TEST_CASE("[DataMapper] Missing and unknown variables are warnings, once per name") {
	register_test_classes();
	Array records;
	for (int i = 0; i < 3; i++) {
		Dictionary record;
		record["price"] = i;
		record["extra"] = 1;
		records.push_back(record);
	}
	TypedArray<DmItem> target;
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values_into(records, target);
	CHECK(result->is_ok());
	bool found_unknown = false;
	for (const String &warning : result->get_warnings()) {
		if (warning.contains("\"extra\"") && warning.contains("3 records")) {
			found_unknown = true;
		}
	}
	CHECK(found_unknown);
}

TEST_CASE("[DataMapper] An object that holds itself is a cycle") {
	register_test_classes();
	Ref<DmItem> item = make_item("loop", 1, 0);
	item->set_child(item);
	const Ref<DataResult> result = DataMapper::get_singleton()->try_to_values(item);
	CHECK(result->get_error() == ERR_CYCLIC_LINK);
	item->set_child(Ref<DmItem>());
}

TEST_CASE("[DataMapper] A variable named value is accepted outside the flat tables") {
	register_test_classes();
	const Dictionary values = DataMapper::get_singleton()->try_to_values(make_item("a", 1, 0))->get_value();
	CHECK(values["value"] == Variant(7));
}

TEST_CASE("[DataMapper] Settings: project, options, converter") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DmItem> item = make_item("a", 1, 1);

	Dictionary by_default = mapper->try_to_values(item)->get_value();
	CHECK(by_default["rarity"] == "rare");
	CHECK(by_default.has("unit_price"));

	Ref<DataMapperOptions> options;
	options.instantiate();
	options->set_enum_form(DataMapperOptions::ENUM_FORM_NUMBER);
	options->set_name_case(DataMapperOptions::NAME_CASE_CAMEL);
	options->set_color_form(DataMapperOptions::COLOR_FORM_PARTS);
	const Dictionary by_options = mapper->try_to_values(item, options)->get_value();
	CHECK(by_options["rarity"] == Variant(1));
	CHECK(by_options.has("unitPrice"));
	CHECK(by_options["tint"].get_type() == Variant::DICTIONARY);

	// A hex code keeps 8 bits per channel; only an HDR color is written as parts.
	item->set_tint(Color(1, 0.5, 0));
	const Dictionary rounded = mapper->try_to_values(item)->get_value();
	CHECK(rounded["tint"] == "#ff8000");
	item->set_tint(Color(2, 0, 0));
	const Dictionary hdr = mapper->try_to_values(item)->get_value();
	CHECK(hdr["tint"].get_type() == Variant::DICTIONARY);

	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_setting = settings->get_setting(DataMapperOptions::SETTING_ENUM_FORM);
	settings->set_setting(DataMapperOptions::SETTING_ENUM_FORM, int(DataMapperOptions::ENUM_FORM_NUMBER));
	settings->emit_signal("settings_changed");
	const Dictionary by_project = mapper->try_to_values(item)->get_value();
	CHECK(by_project["rarity"] == Variant(1));
	const Dictionary overridden = mapper->try_to_values(item, DataMapperOptions::create_from_project_settings())->get_value();
	CHECK(overridden["rarity"] == Variant(1));
	Ref<DataMapperOptions> engine_defaults;
	engine_defaults.instantiate();
	const Dictionary by_new = mapper->try_to_values(item, engine_defaults)->get_value();
	CHECK(by_new["rarity"] == "rare");
	settings->set_setting(DataMapperOptions::SETTING_ENUM_FORM, old_setting);
	settings->emit_signal("settings_changed");
}

TEST_CASE("[DataMapper] A selection takes only the named variables") {
	register_test_classes();
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties(PackedStringArray({ "item_name", "price" }));
	Ref<DataMapperOptions> options;
	options.instantiate();
	options->set_selection(selection);
	const Dictionary values = DataMapper::get_singleton()->try_to_values(make_item("a", 4, 0), options)->get_value();
	CHECK(values.size() == 2);
	CHECK(values.has("price"));
}

TEST_CASE("[DataMapper] A converter changes one class only") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	DmConverterHelper helper;
	CHECK_FALSE(mapper->has_converter("DmOther"));
	CHECK(mapper->register_converter("DmOther", callable_mp(&helper, &DmConverterHelper::to_values), callable_mp(&helper, &DmConverterHelper::from_values)) == OK);
	CHECK(mapper->has_converter("DmOther"));
	CHECK_FALSE(mapper->has_converter("DmItem"));

	Ref<DmOther> other;
	other.instantiate();
	CHECK(mapper->has_converter(other));
	CHECK(mapper->try_to_values(other)->get_value() == Variant(30));
	Ref<DmOther> back = mapper->try_from_values(40, "DmOther")->get_value();
	REQUIRE(back.is_valid());
	CHECK(back->get_amount() == 4);
	const Dictionary item_values = mapper->try_to_values(make_item("a", 1, 0))->get_value();
	CHECK(item_values.has("price"));

	CHECK(mapper->unregister_converter("DmOther"));
	CHECK_FALSE(mapper->unregister_converter("DmOther"));
	CHECK_FALSE(mapper->has_converter("DmOther"));
}

TEST_CASE("[DataMapper] Bad calls") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	CHECK(mapper->try_from_values(Dictionary(), "NoSuchClass")->get_error() == ERR_INVALID_PARAMETER);
	CHECK(mapper->try_from_values_into(Array(), 5)->get_error() == ERR_INVALID_PARAMETER);
	CHECK(mapper->try_from_values(Dictionary(), Variant())->get_value().get_type() == Variant::DICTIONARY);
	ERR_PRINT_OFF;
	CHECK(mapper->register_converter(5, Callable(), Callable()) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[DataResult] The fields of create()") {
	PackedStringArray warnings;
	warnings.push_back("w");
	const Ref<DataResult> result = DataResult::create(5, ERR_PARSE_ERROR, "bad", 3, 4, "a.b", warnings);
	CHECK_FALSE(result->is_ok());
	CHECK(result->get_value() == Variant()); // An error result never carries a value.
	CHECK(result->get_error() == ERR_PARSE_ERROR);
	CHECK(result->get_error_message() == "bad");
	CHECK(result->get_error_line() == 3);
	CHECK(result->get_error_column() == 4);
	CHECK(result->get_error_variable() == "a.b");
	CHECK(result->get_warnings().size() == 1);
	CHECK(DataResult::create(Variant(), OK)->is_ok());
}

TEST_CASE("[DataMapper] Flat tables: nested lists and objects, round trip") {
	DataMapper *mapper = DataMapper::get_singleton();
	Array records;
	for (int i = 0; i < 2; i++) {
		Dictionary record;
		record["id"] = i + 1;
		Dictionary reward;
		reward["gold"] = 10 * (i + 1);
		record["reward"] = reward;
		Array tags;
		tags.push_back("a" + itos(i));
		tags.push_back("b" + itos(i));
		record["tags"] = tags;
		records.push_back(record);
	}
	const Dictionary tables = mapper->values_to_tables(records, "quests");
	REQUIRE(tables.has("quests"));
	REQUIRE(tables.has("quests.tags"));
	const Array outer = tables["quests"];
	const Dictionary row = outer[1];
	CHECK(row.has("index"));
	CHECK(row.has("reward.gold"));
	const Array inner = tables["quests.tags"];
	CHECK(inner.size() == 4);
	const Dictionary inner_row = inner[2];
	CHECK(inner_row["parent"] == Variant(1));
	CHECK(inner_row["value"] == "a1");

	const Array back = mapper->tables_to_values(tables, "quests");
	REQUIRE(back.size() == 2);
	const Dictionary second = back[1];
	CHECK(Dictionary(second["reward"])["gold"] == Variant(20));
	CHECK(Array(second["tags"]).size() == 2);
	CHECK(Array(second["tags"])[1] == "b1");
}

TEST_CASE("[DataMapper] Flat tables: reserved names, missing inner table, orphan parent") {
	DataMapper *mapper = DataMapper::get_singleton();
	Array records;
	Dictionary record;
	record["index"] = 1;
	records.push_back(record);
	ERR_PRINT_OFF;
	CHECK(mapper->values_to_tables(records, "t").is_empty());

	Array rows;
	Dictionary owner;
	owner["index"] = 0;
	rows.push_back(owner);
	Dictionary tables;
	tables["t"] = rows;
	CHECK(mapper->tables_to_values(tables, "t").get_type() == Variant::NIL);

	Array inner_rows;
	Dictionary orphan;
	orphan["parent"] = 9;
	orphan["value"] = 1;
	inner_rows.push_back(orphan);
	tables["t.list"] = inner_rows;
	CHECK(mapper->tables_to_values(tables, "t").get_type() == Variant::NIL);
	ERR_PRINT_ON;
}

TEST_CASE("[DataMapper] A value with parts is a record of its parts and reads back, also from a list") {
	DataMapper *mapper = DataMapper::get_singleton();
	const Dictionary size = mapper->to_values(Vector2i(3, 4));
	CHECK(size.size() == 2);
	CHECK(int(size["x"]) == 3);
	CHECK(int(size["y"]) == 4);
	const Dictionary rect = mapper->to_values(Rect2(1, 2, 3, 4));
	CHECK(Dictionary(rect["position"]).has("x"));
	CHECK(double(Dictionary(rect["size"])["y"]) == 4.0);
	CHECK(Rect2(mapper->from_values(rect, int(Variant::RECT2))) == Rect2(1, 2, 3, 4));
	const Transform3D transform(Basis(Vector3(1, 2, 3), Vector3(4, 5, 6), Vector3(7, 8, 9)), Vector3(10, 11, 12));
	CHECK(Transform3D(mapper->from_values(mapper->to_values(transform), int(Variant::TRANSFORM3D))).is_equal_approx(transform));
	Array list;
	list.push_back(5);
	list.push_back(6);
	CHECK(Vector2i(mapper->from_values(list, int(Variant::VECTOR2I))) == Vector2i(5, 6));
}

TEST_CASE("[DataMapper] A list of simple values has one text form") {
	Array list;
	list.push_back("a");
	list.push_back("b,c");
	list.push_back(" d");
	list.push_back("say \"hi\"");
	list.push_back("");
	const String text = DataMapper::list_to_text(list);
	CHECK(text == "a,\"b,c\",\" d\",\"say \"\"hi\"\"\",\"\"");
	CHECK(DataMapper::text_to_list(text) == list);
	CHECK(DataMapper::text_to_list("").is_empty());
	CHECK(DataMapper::text_to_list("1, 2,3").size() == 3);
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings = mapper->get_project_settings();
	settings.text = true;
	const Variant written = mapper->value_to_plain(PackedStringArray({ "x", "y,z" }), PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), settings, "tags", nullptr);
	CHECK(written == Variant("x,\"y,z\""));
	const Variant read = mapper->plain_to_value(written, PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), settings, "tags", nullptr);
	CHECK(read == Variant(PackedStringArray({ "x", "y,z" })));
	const Variant whole = mapper->plain_to_value("a,b", PropertyInfo(Variant::STRING, "name"), settings, "name", nullptr);
	CHECK(whole == Variant("a,b"));
}

TEST_CASE("[DataMapper] PackedByteArray is Base64 text and reads back") {
	DataMapper *mapper = DataMapper::get_singleton();
	PackedByteArray bytes;
	bytes.push_back(1);
	bytes.push_back(2);
	bytes.push_back(255);
	const Variant text = mapper->to_values(bytes);
	CHECK(text.get_type() == Variant::STRING);
	CHECK(String(text) == "AQL/");
	CHECK(PackedByteArray(mapper->from_values(text, int(Variant::PACKED_BYTE_ARRAY))) == bytes);
	CHECK(PackedByteArray(mapper->from_values(Array({ 1, 2, 255 }), int(Variant::PACKED_BYTE_ARRAY))) == bytes);
}

TEST_CASE("[DataResult] An error result never carries a value") {
	const Ref<DataResult> bad = DataResult::create(5, ERR_INVALID_DATA, "bad", 3, 4, "id");
	CHECK_FALSE(bad->is_ok());
	CHECK(bad->get_value().get_type() == Variant::NIL);
	const Ref<DataResult> good = DataResult::create(5, OK);
	CHECK(int(good->get_value()) == 5);
}

} // namespace TestDataMapper
