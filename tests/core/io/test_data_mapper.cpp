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
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "tests/core/io/test_data_time_item.h"
#include "tests/test_tools.h"

#include "modules/modules_enabled.gen.h" // For gdscript.
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif // MODULE_GDSCRIPT_ENABLED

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

// Its variables come in steps: `rows` brings `row_0/columns`, which brings `row_0/cell_0`. `mode` changes the type of `slot/tint`.
// `held` is never more than `slot/max`, which stands before it in the list.
class DmSteps : public Resource {
	GDCLASS(DmSteps, Resource);

	LocalVector<LocalVector<int>> rows;
	int mode = 0;
	Variant tint;
	int max = 10;
	int held = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_rows", "value"), &DmSteps::set_rows);
		ClassDB::bind_method(D_METHOD("get_rows"), &DmSteps::get_rows);
		ClassDB::bind_method(D_METHOD("set_mode", "value"), &DmSteps::set_mode);
		ClassDB::bind_method(D_METHOD("get_mode"), &DmSteps::get_mode);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rows"), "set_rows", "get_rows");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "mode"), "set_mode", "get_mode");
	}

	bool _set(const StringName &p_name, const Variant &p_value) {
		const String path = p_name;
		if (path == "slot/tint") {
			tint = p_value;
			return true;
		}
		if (path == "slot/max") {
			max = p_value;
			return true;
		}
		if (path == "held") {
			held = MIN(int(p_value), max);
			return true;
		}
		const uint32_t row = path.get_slicec('/', 0).trim_prefix("row_").to_int();
		if (!path.begins_with("row_") || row >= rows.size()) {
			return false;
		}
		if (path.ends_with("/columns")) {
			rows[row].resize_initialized(int(p_value));
			return true;
		}
		const uint32_t cell = path.get_slicec('/', 1).trim_prefix("cell_").to_int();
		if (cell >= rows[row].size()) {
			return false;
		}
		rows[row][cell] = p_value;
		return true;
	}

	bool _get(const StringName &p_name, Variant &r_ret) const {
		const String path = p_name;
		if (path == "slot/tint") {
			r_ret = tint;
			return true;
		}
		if (path == "slot/max" || path == "held") {
			r_ret = path == "held" ? held : max;
			return true;
		}
		const uint32_t row = path.get_slicec('/', 0).trim_prefix("row_").to_int();
		if (!path.begins_with("row_") || row >= rows.size()) {
			return false;
		}
		if (path.ends_with("/columns")) {
			r_ret = int(rows[row].size());
			return true;
		}
		const uint32_t cell = path.get_slicec('/', 1).trim_prefix("cell_").to_int();
		if (cell >= rows[row].size()) {
			return false;
		}
		r_ret = rows[row][cell];
		return true;
	}

	void _get_property_list(List<PropertyInfo> *p_list) const {
		if (mode != 0) {
			p_list->push_back(PropertyInfo(mode == 1 ? Variant::COLOR : Variant::VECTOR4, "slot/tint"));
			p_list->push_back(PropertyInfo(Variant::INT, "slot/max"));
			p_list->push_back(PropertyInfo(Variant::INT, "held"));
		}
		for (uint32_t i = 0; i < rows.size(); i++) {
			p_list->push_back(PropertyInfo(Variant::INT, vformat("row_%d/columns", i), PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "DmSteps.Columns")); // Not registered.
			for (uint32_t j = 0; j < rows[i].size(); j++) {
				// Like the items of an OptionButton: a default value is not stored.
				p_list->push_back(PropertyInfo(Variant::INT, vformat("row_%d/cell_%d", i, j), PROPERTY_HINT_NONE, "", rows[i][j] == 0 ? PROPERTY_USAGE_EDITOR : PROPERTY_USAGE_DEFAULT));
			}
		}
	}

public:
	void set_rows(int p_value) { rows.resize(p_value); }
	int get_rows() const { return rows.size(); }
	void set_mode(int p_value) { mode = p_value; }
	int get_mode() const { return mode; }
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
		GDREGISTER_CLASS(DmSteps);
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
	CHECK(first["tint"] == "#ff0000ff");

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

	// A GDScript enum export capitalizes the names: "CATEGORY_HEAVY_ARMOR" becomes "Category Heavy Armor".
	PackedStringArray names;
	PackedInt64Array numbers;
	CHECK(DataMapper::get_enum_names(PropertyInfo(Variant::INT, "category", PROPERTY_HINT_ENUM, "Category Weapon:0,Category Heavy Armor:1"), names, numbers));
	CHECK(names == PackedStringArray({ "weapon", "heavy_armor" }));
}

#ifdef MODULE_GDSCRIPT_ENABLED
static Ref<Resource> make_scripted(const String &p_body) {
	Ref<GDScript> script = memnew(GDScript);
	script->set_source_code("extends Resource\n" + p_body);
	ERR_PRINT_OFF; // As in the tests of GDScript: a needless message comes although the script is read.
	const Error error = script->reload();
	ERR_PRINT_ON;
	REQUIRE(error == OK);
	Ref<Resource> object;
	object.instantiate();
	object->set_script(script);
	return object;
}

// A list with one object of a new script, whose only variable is `kind`.
static Array make_kinds(const String &p_names) {
	Ref<Resource> item = make_scripted("enum Kind { " + p_names + " }\n@export var kind: Kind\n");
	item->set("kind", 1);
	Array items;
	items.set_typed(Variant::OBJECT, "Resource", item->get_script());
	items.push_back(item);
	return items;
}

TEST_CASE("[SceneTree][DataMapper] Objects in one call keep their own variables and enums (#3308)") {
	GDScriptLanguage::get_singleton()->init();
	// Same class, other shader: other variables. Both scripts: same variable, same name of the enum, other values.
	Array materials;
	for (const char *name : { "glow", "speed" }) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code("shader_type canvas_item;\nuniform float " + String(name) + " = 0.0;\n");
		Ref<ShaderMaterial> material;
		material.instantiate();
		material->set_shader(shader);
		material->set_shader_parameter(name, 0.5);
		materials.push_back(material);
	}
	Ref<Resource> holder = make_scripted("@export var materials: Array\n@export var first: Array\n@export var second: Array\n");
	holder->set("materials", materials);
	holder->set("first", make_kinds("FIRE, ICE"));
	holder->set("second", make_kinds("BOOTS, HELMET"));

	Dictionary values = DataMapper::get_singleton()->to_values(holder);
	const Array plain = values["materials"];
	REQUIRE(plain.size() == 2);
	const Dictionary glow = plain[0];
	const Dictionary speed = plain[1];
	CHECK(glow["shader_parameter/glow"] == Variant(0.5));
	CHECK_FALSE(glow.has("shader_parameter/speed"));
	CHECK(speed["shader_parameter/speed"] == Variant(0.5));
	CHECK_FALSE(speed.has("shader_parameter/glow"));
	CHECK(Dictionary(Array(values["first"])[0])["kind"] == "ice");
	CHECK(Dictionary(Array(values["second"])[0])["kind"] == "helmet");

	// A new material has no shader and so no parameters: each one is read into a material that has it.
	for (int i = 0; i < 2; i++) {
		const String name = i == 0 ? "glow" : "speed";
		const Ref<ShaderMaterial> material = materials[i];
		material->set_shader_parameter(name, 0.0);
		CHECK(DataMapper::get_singleton()->from_values_into(plain[i], material) == OK);
		CHECK(material->get_shader_parameter(name) == Variant(0.5));
	}
	values.erase("materials");
	Ref<Resource>(Array(holder->get("first"))[0])->set("kind", 0);
	Ref<Resource>(Array(holder->get("second"))[0])->set("kind", 0);
	CHECK(DataMapper::get_singleton()->from_values_into(values, holder) == OK);
	CHECK(Ref<Resource>(Array(holder->get("first"))[0])->get("kind") == Variant(1));
	CHECK(Ref<Resource>(Array(holder->get("second"))[0])->get("kind") == Variant(1));
}
#endif // MODULE_GDSCRIPT_ENABLED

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

TEST_CASE("[DataMapper] A missing variable that stays null is no warning: formats without null leave it out (#879)") {
	register_test_classes();
	Dictionary record;
	record["item_name"] = "No child";
	record["price"] = 1;
	record["unit_price"] = 1.0;
	record["rarity"] = 0;
	record["kind"] = 0;
	record["value"] = 0;
	record["tint"] = "#ffffffff";
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(record, "DmItem");
	REQUIRE(result->is_ok());
	CHECK_MESSAGE(!String(" ").join(result->get_warnings()).contains("\"child\""), String(" ").join(result->get_warnings()));
	record.erase("price");
	const Ref<DataResult> without_price = DataMapper::get_singleton()->try_from_values(record, "DmItem");
	CHECK(String(" ").join(without_price->get_warnings()).contains("\"price\" missing in 1 records"));
}

TEST_CASE("[DataMapper] Variables that come in steps are all read, an unknown one is warned about once (#3374)") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DmSteps> steps;
	steps.instantiate();
	steps->set_rows(2);
	steps->set("row_0/columns", 2);
	steps->set("row_0/cell_1", 5);
	steps->set("row_1/columns", 1);
	steps->set("row_1/cell_0", 7);
	ErrorDetector errors;
	Dictionary values = mapper->to_values(steps);
	values["row_0/width"] = 3; // No such variable.
	const Ref<DataResult> result = mapper->try_from_values(values, "DmSteps");
	REQUIRE(result->is_ok());
	const Ref<DmSteps> back = result->get_value();
	CHECK(back->get("row_0/columns") == Variant(2));
	CHECK(back->get("row_0/cell_1") == Variant(5));
	CHECK(back->get("row_1/cell_0") == Variant(7));
	const PackedStringArray warnings = result->get_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "variable \"row_0/width\" unknown in 1 records");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DataMapper] A value is read by the type its variable has afterwards, one that does not fit costs only itself (#3374)") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	Dictionary values;
	values["rows"] = 1;
	values["mode"] = 1;
	values["slot/tint"] = "#ff0000ff";
	values["slot/max"] = 100;
	values["held"] = 80;
	Ref<DmSteps> target;
	target.instantiate();
	target->set_mode(2); // Here `slot/tint` is a Vector4.
	Ref<DataResult> result = mapper->try_from_values_into(values, target);
	CHECK(result->is_ok());
	CHECK(target->get("slot/tint") == Variant(Color(1, 0, 0, 1)));
	CHECK(target->get("held") == Variant(80)); // `slot/max` kept its place before it.

	values["mode"] = 2;
	result = mapper->try_from_values(values, "DmSteps");
	REQUIRE(result->is_ok());
	const Ref<DmSteps> back = result->get_value();
	REQUIRE(back.is_valid());
	CHECK(back->get_rows() == 1);
	CHECK(back->get("slot/tint") == Variant());
	CHECK(result->get_warnings().has("variable \"slot/tint\" does not fit its type in 1 records"));
}

TEST_CASE("[DataMapper] An object that holds itself is a cycle") {
	register_test_classes();
	Ref<DmItem> item = make_item("loop", 1, 0);
	item->set_child(item);
	const Ref<DataResult> result = DataMapper::get_singleton()->try_to_values(item);
	CHECK(result->get_error() == ERR_CYCLIC_LINK);
	item->set_child(Ref<DmItem>());
}

TEST_CASE("[DataMapper] A list and a Dictionary that hold themselves are an error, and so is a value nested too deep (#3221)") {
	DataMapper *mapper = DataMapper::get_singleton();
	Array list;
	list.push_back(1);
	list.push_back(list);
	Ref<DataResult> result = mapper->try_to_values(list);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable() == "[1]");
	list.clear();

	Dictionary inner;
	Dictionary outer;
	outer["inner"] = inner;
	inner["outer"] = outer;
	result = mapper->try_to_values(outer);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable() == "[inner][outer]");
	inner.clear();

	// The same list twice beside each other is no cycle.
	list.push_back(1);
	Array twice = { list, list };
	CHECK(mapper->try_to_values(twice)->get_value() == Variant(twice));

	Array deep;
	for (int i = 1; i < Variant::MAX_RECURSION_DEPTH; i++) {
		Array around;
		around.push_back(deep);
		deep = around;
	}
	CHECK(mapper->try_to_values(deep)->is_ok());
	Array too_deep;
	too_deep.push_back(deep);
	result = mapper->try_to_values(too_deep);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable().length() < 200);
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
	CHECK(rounded["tint"] == "#ff8000ff");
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

TEST_CASE("[DataMapper] Flat tables written without a key are read by one (REQ-40)") {
	const DataMapper *mapper = DataMapper::get_singleton();
	const Array records = { Dictionary{ { "id", "sword" }, { "tags", Array{ "a", "b" } } }, Dictionary{ { "id", "bow" }, { "tags", Array{ "c" } } } };
	for (const String key : { "", "id" }) { // The inner rows link to the index or to the key.
		CAPTURE(key);
		const Dictionary back = mapper->tables_to_values(mapper->values_to_tables(records, "items", key), "items", "id");
		REQUIRE(back.size() == 2);
		CHECK(Dictionary(back["sword"])["tags"] == Variant(Array{ "a", "b" }));
		CHECK(Dictionary(back["bow"])["tags"] == Variant(Array{ "c" }));
	}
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

TEST_CASE("[DataMapper] Bytes are no list: a PackedByteArray for an Array is an error (#3071)") {
	const Ref<DataResult> bytes = DataMapper::get_singleton()->try_from_values(PackedByteArray({ 1, 2 }), Variant::ARRAY);
	CHECK(bytes->get_error() == ERR_INVALID_DATA);
	CHECK(bytes->get_value().get_type() == Variant::NIL);
}

TEST_CASE("[DataResult] An error result never carries a value") {
	const Ref<DataResult> bad = DataResult::create(5, ERR_INVALID_DATA, "bad", 3, 4, "id");
	CHECK_FALSE(bad->is_ok());
	CHECK(bad->get_value().get_type() == Variant::NIL);
	const Ref<DataResult> good = DataResult::create(5, OK);
	CHECK(int(good->get_value()) == 5);
}

// ---- Value rules (#836, Values-And-Rules) ----

TEST_CASE("[DataMapper] Numbers are the shortest text that reads back, always with a decimal point") {
	CHECK(DataMapper::number_to_text(3.5) == "3.5");
	CHECK(DataMapper::number_to_text(128.0) == "128.0");
	CHECK(DataMapper::number_to_text(0.3, true) == "0.3");
	CHECK(DataMapper::number_to_text(0.1 + 0.2).to_float() == 0.1 + 0.2);
	const String big = DataMapper::number_to_text(1.0e20);
	CHECK(big.contains_char('.'));
	CHECK(big.to_float() == 1.0e20);
	CHECK(DataMapper::number_to_text(Math::INF) == "inf");
	CHECK(DataMapper::number_to_text(-Math::INF) == "-inf");
	CHECK(DataMapper::number_to_text(Math::NaN) == "nan");
}

TEST_CASE("[DataMapper] Flags are a list of names, or one text in formats without lists") {
	DataMapper *mapper = DataMapper::get_singleton();
	const PropertyInfo info(Variant::INT, "elements", PROPERTY_HINT_FLAGS, "Fire,Water,Earth");
	DataMapper::Settings settings = mapper->get_project_settings();
	settings.enum_form = DataMapperOptions::ENUM_FORM_NAME;
	const Variant list = mapper->value_to_plain(5, info, settings, "elements", nullptr);
	CHECK(list == Variant(Array({ "fire", "earth" })));
	CHECK(int64_t(mapper->plain_to_value(list, info, settings, "elements", nullptr)) == 5);
	CHECK(mapper->value_to_plain(0, info, settings, "elements", nullptr) == Variant(Array()));
	settings.text = true;
	const Variant text = mapper->value_to_plain(5, info, settings, "elements", nullptr);
	CHECK(text == Variant("fire,earth"));
	CHECK(int64_t(mapper->plain_to_value(text, info, settings, "elements", nullptr)) == 5);
	CHECK(int64_t(mapper->plain_to_value("Water", info, settings, "elements", nullptr)) == 2);
	CHECK(int64_t(mapper->plain_to_value("6", info, settings, "elements", nullptr)) == 6);
	settings.enum_form = DataMapperOptions::ENUM_FORM_NUMBER;
	CHECK(mapper->value_to_plain(5, info, settings, "elements", nullptr) == Variant(5));
	Ref<DataResult> result;
	result.instantiate();
	mapper->plain_to_value("fire,air", info, settings, "elements", result.ptr());
	CHECK_FALSE(result->is_ok());
}

TEST_CASE("[DataMapper] A list of values with parts is one text with the parts joined by a space") {
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings = mapper->get_project_settings();
	settings.text = true;
	const PackedVector2Array points = { Vector2(0, 0), Vector2(16, 0.5) };
	const PropertyInfo info(Variant::PACKED_VECTOR2_ARRAY, "points");
	const Variant text = mapper->value_to_plain(points, info, settings, "points", nullptr);
	CHECK(text == Variant("0.0 0.0,16.0 0.5"));
	CHECK(mapper->plain_to_value(text, info, settings, "points", nullptr) == Variant(points));
	Array cells;
	cells.push_back(Vector2i(0, 0));
	cells.push_back(Vector2i(16, 0));
	const Variant cells_text = mapper->value_to_plain(cells, PropertyInfo(Variant::ARRAY, "cells", PROPERTY_HINT_ARRAY_TYPE, "Vector2i"), settings, "cells", nullptr);
	CHECK(cells_text == Variant("0 0,16 0"));
	const Array back = mapper->plain_to_value(cells_text, PropertyInfo(Variant::ARRAY, "cells", PROPERTY_HINT_ARRAY_TYPE, "Vector2i"), settings, "cells", nullptr);
	REQUIRE(back.size() == 2);
	CHECK(Vector2i(back[1]) == Vector2i(16, 0));
}

TEST_CASE("[DataMapper] A resource with a file inside an object is its path") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DmItem> item = make_item("sword", 10, 0);
	Ref<DmItem> icon = make_item("icon", 1, 0);
	icon->set_path_cache("res://icons/dm_icon_836.tres");
	item->set_child(icon);
	Dictionary values = mapper->to_values(item);
	CHECK(values["child"] == Variant("res://icons/dm_icon_836.tres"));
	// The top-level object is written as a record even when it has a file.
	const Dictionary top = mapper->to_values(icon);
	CHECK(top["item_name"] == Variant("icon"));
	// A path without a file reads back as null, listed as a warning.
	const Ref<DataResult> result = mapper->try_from_values(values, "DmItem");
	REQUIRE(result->is_ok());
	const Ref<DmItem> back = result->get_value();
	CHECK(back->get_child().is_null());
	CHECK(String(" ").join(result->get_warnings()).contains("has no file at its path"));
	// An empty cell of a flat format is a null object.
	values["child"] = "";
	const Ref<DmItem> empty = mapper->from_values(values, "DmItem");
	CHECK(empty->get_child().is_null());
}

TEST_CASE("[DataMapper] A table that knows its types: one text per value with parts, bytes stay bytes") {
	register_test_classes();
	const DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings;
	settings.text = true;
	settings.table = true;
	const Dictionary shape = mapper->get_shape("DmItem", settings);
	CHECK(shape["item_name"] == Variant(int(Variant::STRING)));
	CHECK(shape["price"] == Variant(int(Variant::INT)));
	CHECK(shape["unit_price"] == Variant(int(Variant::FLOAT)));
	CHECK(shape["rarity"] == Variant(int(Variant::STRING)));
	CHECK(shape["tint"] == Variant(int(Variant::STRING)));
	Ref<DmItem> item;
	item.instantiate();
	CHECK(mapper->get_object_shape(item.ptr(), settings) == Variant(shape));
	settings.enum_form = DataMapperOptions::ENUM_FORM_NUMBER;
	CHECK(Dictionary(mapper->get_shape("DmItem", settings))["rarity"] == Variant(int(Variant::INT)));

	const PackedByteArray bytes = { 1, 2 };
	CHECK(mapper->value_to_plain(bytes, PropertyInfo(), settings, "", nullptr) == Variant(bytes));
	const Rect2i rect(1, 2, 3, 4);
	CHECK(mapper->value_to_plain(rect, PropertyInfo(), settings, "", nullptr) == Variant("1 2 3 4"));
	CHECK(mapper->from_values("1 2 3 4", Variant::RECT2I) == Variant(rect));
	const Color bright(2, 0, 0.3, 1);
	const Variant text = mapper->value_to_plain(bright, PropertyInfo(), settings, "", nullptr);
	CHECK(text == Variant("2.0 0.0 0.3 1.0"));
	CHECK(mapper->from_values(text, Variant::COLOR) == Variant(bright));
}

TEST_CASE("[DataMapper] Flat tables take their shape from the declared type") {
	register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	const DataMapper::Settings settings = mapper->get_project_settings();
	const Dictionary item_shape = mapper->get_shape("DmItem", settings);
	CHECK(item_shape.has("item_name"));
	CHECK(item_shape["tint"].get_type() == Variant::NIL);
	CHECK(item_shape["child"].get_type() == Variant::NIL); // An engine resource class inside is its path.

	// A list of objects inside: an empty list still gives the inner table and the same columns.
	Dictionary objective;
	objective["text"] = Variant();
	Dictionary grid;
	grid["x"] = Variant();
	grid["y"] = Variant();
	Dictionary reward;
	reward["gold"] = Variant();
	Dictionary shape;
	shape["id"] = Variant();
	shape["grid_size"] = grid;
	shape["reward"] = reward;
	shape["objectives"] = Array({ objective });
	Dictionary quest;
	quest["id"] = "q1";
	quest["grid_size"] = Variant();
	quest["reward"] = Variant();
	quest["objectives"] = Array();
	Dictionary columns;
	const Dictionary tables = mapper->values_to_tables(Array({ quest }), "quests", String(), shape, &columns);
	REQUIRE(tables.has("quests.objectives"));
	CHECK(columns["quests"] == Variant(PackedStringArray({ "index", "id", "grid_size.x", "grid_size.y", "reward.gold" })));
	CHECK(columns["quests.objectives"] == Variant(PackedStringArray({ "parent", "text" })));
	Dictionary empty_columns;
	mapper->values_to_tables(Array(), "quests", String(), shape, &empty_columns);
	CHECK(empty_columns["quests"] == columns["quests"]);

	// Reading: an object whose cells are all empty is null (the CSV case).
	const Array back = mapper->tables_to_values(tables, "quests");
	REQUIRE(back.size() == 1);
	const Dictionary record = back[0];
	CHECK(record["reward"].get_type() == Variant::NIL);
	CHECK(Array(record["objectives"]).is_empty());
}

TEST_CASE("[DataMapper] A dictionary key with a dot is escaped in flat column names") {
	DataMapper *mapper = DataMapper::get_singleton();
	CHECK(DataMapper::escape_name("a.b") == "a\\.b");
	CHECK(DataMapper::split_column("prices.a\\.b") == Vector<String>({ "prices", "a.b" }));
	Dictionary prices;
	prices["iron.sword"] = 120;
	Dictionary record;
	record["prices"] = prices;
	const Dictionary tables = mapper->values_to_tables(Array({ record }), "shop");
	const Dictionary row = Array(tables["shop"])[0];
	CHECK(row.has("prices.iron\\.sword"));
	const Dictionary back = Array(mapper->tables_to_values(tables, "shop"))[0];
	CHECK(Dictionary(back["prices"])["iron.sword"] == Variant(120));
}

TEST_CASE("[DataMapper] unwrap_value_records gives the values of a typed Array of simple values (#868 S3)") {
	Array type;
	type.set_typed(Variant::INT, StringName(), Variant());
	Dictionary one, two;
	one["value"] = 1;
	two["value"] = 2;
	Array records;
	records.push_back(one);
	records.push_back(two);
	const Variant values = DataMapper::unwrap_value_records(records, type);
	CHECK(values.get_type() == Variant::ARRAY);
	CHECK(Array(values).size() == 2);
	CHECK(Array(values)[0] == Variant(1));
	CHECK(Array(values)[1] == Variant(2));
	// Anything else stays as it is: an untyped list, a record with more than `value`, a typed list of vectors.
	CHECK(DataMapper::unwrap_value_records(records, Array()) == Variant(records));
	Dictionary wide = one.duplicate();
	wide["name"] = "x";
	Array mixed;
	mixed.push_back(wide);
	CHECK(DataMapper::unwrap_value_records(mixed, type) == Variant(mixed));
	Array vectors;
	vectors.set_typed(Variant::VECTOR2, StringName(), Variant());
	CHECK(DataMapper::unwrap_value_records(records, vectors) == Variant(records));
}

TEST_CASE("[DataMapper] A TimeSpan and a DateTime are their fixed text and read back") {
	DataMapper *mapper = DataMapper::get_singleton();
	const DateTime event = DateTime::from_unix_microseconds(DataTimeItem::EVENT);
	const struct {
		Variant value;
		Variant::Type type;
		String text;
	} cases[] = {
		{ TimeSpan::from_hours(4), Variant::TIME_SPAN, "04:00:00" },
		{ TimeSpan::from_hours(-2), Variant::TIME_SPAN, "-02:00:00" },
		{ TimeSpan::from_microseconds(INT64_MAX), Variant::TIME_SPAN, "106751991.04:00:54.775807" },
		{ TimeSpan::from_microseconds(INT64_MIN), Variant::TIME_SPAN, "-106751991.04:00:54.775808" },
		{ event, Variant::DATE_TIME, "2026-12-24T17:30:00Z" },
		{ DateTime(), Variant::DATE_TIME, "" },
	};
	for (const auto &entry : cases) {
		INFO(entry.text);
		const Ref<DataResult> written = mapper->try_to_values(entry.value);
		CHECK(written->is_ok());
		CHECK(written->get_value() == Variant(entry.text));
		const Ref<DataResult> read = mapper->try_from_values(entry.text, entry.type);
		CHECK(read->is_ok());
		CHECK(read->get_value().get_type() == entry.type);
		CHECK(read->get_value() == entry.value);
	}
	// The same moment, written with another offset.
	CHECK(mapper->try_from_values("2026-12-24T18:30:00+01:00", Variant::DATE_TIME)->get_value() == Variant(event));

	const TypedArray<DataTimeItem> items = DataTimeItem::create_records();
	const Ref<DataResult> values = mapper->try_to_values(items);
	REQUIRE(values->is_ok());
	const Dictionary first = Array(values->get_value())[0];
	CHECK(first["wait"] == Variant("04:00:00"));
	CHECK(first["at"] == Variant("2026-12-24T17:30:00Z"));
	TypedArray<DataTimeItem> back;
	CHECK(mapper->from_values_into(values->get_value(), back) == OK);
	CHECK(DataTimeItem::are_records(back));
}

TEST_CASE("[DataMapper] A format may keep bytes and dates as they are, each on its own (#3264)") {
	const DataMapper *mapper = DataMapper::get_singleton();
	const PackedByteArray bytes = { 1, 2, 255 };
	const TypedArray<DataTimeItem> items = DataTimeItem::create_records(); // `at` is 2026-12-24T17:30:00Z.
	const Variant date = Object::cast_to<DataTimeItem>(items[0])->get("at");
	REQUIRE(date.get_type() == Variant::DATE_TIME);
	Dictionary source;
	source["list"] = Array{ bytes, date };
	source["object"] = items[0];
	source[date] = 1;

	for (int i = 0; i < 4; i++) {
		const bool keep_bytes = i & 1;
		const bool keep_dates = i & 2;
		CAPTURE(keep_bytes);
		CAPTURE(keep_dates);
		const Variant saved_bytes = keep_bytes ? Variant(bytes) : Variant("AQL/");
		const Variant saved_date = keep_dates ? date : Variant("2026-12-24T17:30:00Z");

		bool needs_copy = true;
		const Ref<DataResult> result = mapper->to_values_for_save(source, Ref<DataMapperOptions>(), needs_copy, keep_bytes, keep_dates);
		REQUIRE(result->is_ok());
		CHECK_FALSE(needs_copy);
		const Dictionary values = result->get_value();
		CHECK(values["list"] == Variant(Array{ saved_bytes, saved_date }));
		CHECK(Dictionary(values["object"])["at"] == saved_date);
		CHECK(values.has("2026-12-24T17:30:00Z")); // A key is always text.

		DataMapper::Settings settings;
		settings.keep_bytes = keep_bytes;
		settings.keep_dates = keep_dates;
		CHECK(mapper->value_to_plain(source["list"], PropertyInfo(), settings, "list", nullptr) == values["list"]);
	}
	for (const Variant &value : { Variant(bytes), date }) { // From a format with types of its own they are no text.
		CHECK(mapper->from_values_for_load(value, int(Variant::STRING), Ref<DataMapperOptions>(), [](Dictionary &) { return String(); })->get_error() == ERR_INVALID_DATA);
	}
}

TEST_CASE("[DataMapper] A wrong text of a TimeSpan or DateTime is an error in the DataResult, not in the console") {
	DataTimeItem::create_records(); // Registers the class.
	ErrorDetector errors;
	const struct {
		String variable;
		Variant value;
	} cases[] = {
		{ "wait", "4 hours" },
		{ "wait", "" },
		{ "wait", 4 },
		{ "wait", "106751991.04:00:54.775808" }, // One microsecond too much.
		{ "wait", "999999999.00:00:00" },
		{ "at", "24.12.2026" },
		{ "at", "2026-02-30" },
		{ "at", "0001-01-01T00:00:00+01:00" }, // Before the earliest date.
	};
	for (const auto &entry : cases) {
		INFO(String(entry.value));
		Dictionary values;
		values[entry.variable] = entry.value;
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(values, "DataTimeItem");
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == entry.variable);
	}
	CHECK_FALSE(errors.has_error);
}

} // namespace TestDataMapper

TEST_CASE("[DataMapper] A typed value of the declared type passes through plain_to_value") {
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings;
	Ref<DataResult> result;
	result.instantiate();
	const PropertyInfo vector_info(Variant::VECTOR2, "position");
	const Variant vector = mapper->plain_to_value(Vector2(5, 6), vector_info, settings, "position", result.ptr());
	CHECK(result->is_ok());
	CHECK(vector == Variant(Vector2(5, 6)));
	const PropertyInfo color_info(Variant::COLOR, "color");
	CHECK(mapper->plain_to_value(Color(0.25, 0.5, 0.75, 1), color_info, settings, "color", result.ptr()) == Variant(Color(0.25, 0.5, 0.75, 1)));
	CHECK(result->is_ok());
	const PropertyInfo object_info(Variant::OBJECT, "res", PROPERTY_HINT_RESOURCE_TYPE, "Resource");
	Ref<Resource> resource;
	resource.instantiate();
	const Variant object = mapper->plain_to_value(resource, object_info, settings, "res", result.ptr());
	CHECK(result->is_ok());
	CHECK(object.get_validated_object() == resource.ptr());
}
