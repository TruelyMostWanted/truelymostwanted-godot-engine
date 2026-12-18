/**************************************************************************/
/*  test_data_layout.cpp                                                  */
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

TEST_FORCE_LINK(test_data_layout)

#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/object/class_db.h"

namespace TestDataLayout {

class DlStat : public Resource {
	GDCLASS(DlStat, Resource);

	String label;
	int hp = 1;
	double speed = 1.0;
	int category = 0;
	Vector2i grid_size;
	String icon_path;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_label", "value"), &DlStat::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &DlStat::get_label);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &DlStat::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &DlStat::get_hp);
		ClassDB::bind_method(D_METHOD("set_speed", "value"), &DlStat::set_speed);
		ClassDB::bind_method(D_METHOD("get_speed"), &DlStat::get_speed);
		ClassDB::bind_method(D_METHOD("set_category", "value"), &DlStat::set_category);
		ClassDB::bind_method(D_METHOD("get_category"), &DlStat::get_category);
		ClassDB::bind_method(D_METHOD("set_grid_size", "value"), &DlStat::set_grid_size);
		ClassDB::bind_method(D_METHOD("get_grid_size"), &DlStat::get_grid_size);
		ClassDB::bind_method(D_METHOD("set_icon_path", "value"), &DlStat::set_icon_path);
		ClassDB::bind_method(D_METHOD("get_icon_path"), &DlStat::get_icon_path);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed"), "set_speed", "get_speed");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "category", PROPERTY_HINT_ENUM, "Weapon,Armor,Potion:5"), "set_category", "get_category");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "grid_size"), "set_grid_size", "get_grid_size");
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "icon_path", PROPERTY_HINT_FILE, "*.png"), "set_icon_path", "get_icon_path");
	}

public:
	void set_label(const String &p_value) { label = p_value; }
	String get_label() const { return label; }
	void set_hp(int p_value) { hp = p_value; }
	int get_hp() const { return hp; }
	void set_speed(double p_value) { speed = p_value; }
	double get_speed() const { return speed; }
	void set_category(int p_value) { category = p_value; }
	int get_category() const { return category; }
	void set_grid_size(const Vector2i &p_value) { grid_size = p_value; }
	Vector2i get_grid_size() const { return grid_size; }
	void set_icon_path(const String &p_value) { icon_path = p_value; }
	String get_icon_path() const { return icon_path; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(DlStat);
	}
}

TEST_CASE("[DataLayout] create_from_class gives the names and types") {
	register_test_classes();
	const Ref<DataLayout> layout = DataLayout::create_from_class("DlStat");
	REQUIRE(layout.is_valid());
	CHECK(layout->get_columns().size() == 6);
	CHECK(layout->get_column("label")->get_value_type() == Variant::STRING);
	CHECK(layout->get_column("hp")->get_value_type() == Variant::INT);
	CHECK(layout->get_column("speed")->get_value_type() == Variant::FLOAT);
	CHECK(layout->get_column("grid_size")->get_value_type() == Variant::VECTOR2I);
	const Ref<DataLayoutColumn> category = layout->get_column("category");
	CHECK(category->get_kind() == DataLayoutColumn::KIND_ENUM);
	CHECK(category->get_enum_names().size() == 3);
	CHECK(category->get_enum_names()[2] == "potion:5");
	CHECK(layout->get_column("icon_path")->get_kind() == DataLayoutColumn::KIND_RESOURCE_PATH);
}

TEST_CASE("[DataLayout] A selection picks the columns") {
	register_test_classes();
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties(PackedStringArray({ "hp", "speed" }));
	Ref<DataMapperOptions> options;
	options.instantiate();
	options->set_selection(selection);
	const Ref<DataLayout> layout = DataLayout::create_from_class("DlStat", options);
	REQUIRE(layout.is_valid());
	CHECK(layout->get_columns().size() == 2);
}

TEST_CASE("[DataLayout] create_from_record guesses types and keeps leading zeros as text") {
	Dictionary record;
	record["id"] = "007";
	record["count"] = "12";
	record["ratio"] = "0.5";
	record["flag"] = "true";
	record["note"] = "hello";
	record["empty"] = "";
	record["real"] = Vector2(1, 2);
	const Ref<DataLayout> layout = DataLayout::create_from_record(record);
	REQUIRE(layout.is_valid());
	CHECK(layout->get_column("id")->get_value_type() == Variant::STRING);
	CHECK(layout->get_column("count")->get_value_type() == Variant::INT);
	CHECK(layout->get_column("ratio")->get_value_type() == Variant::FLOAT);
	CHECK(layout->get_column("flag")->get_value_type() == Variant::BOOL);
	CHECK(layout->get_column("note")->get_value_type() == Variant::STRING);
	CHECK(layout->get_column("empty")->get_value_type() == Variant::NIL);
	CHECK(layout->get_column("real")->get_value_type() == Variant::VECTOR2);
}

TEST_CASE("[DataLayout] Two names that differ only in case give null") {
	Dictionary record;
	record["gridSize"] = 1;
	record["grid_size"] = 2;
	ERR_PRINT_OFF;
	CHECK(DataLayout::create_from_record(record).is_null());
	CHECK(DataLayout::create_from_class(Variant()).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataLayout] create_from_array: typed, untyped and empty") {
	register_test_classes();
	Array ints;
	ints.set_typed(Variant::INT, StringName(), Variant());
	CHECK(DataLayout::create_from_array(ints)->get_columns().size() == 1);
	CHECK(DataLayout::create_from_array(Array())->get_columns().is_empty());
	Array records;
	Dictionary record;
	record["a"] = 1;
	records.push_back(record);
	CHECK(DataLayout::create_from_array(records)->get_column("a")->get_value_type() == Variant::INT);

	// An array typed with a native class has a null typed script: the class name gives the columns, no error.
	Array stats;
	stats.set_typed(Variant::OBJECT, "DlStat", Variant());
	const Ref<DataLayout> stat_layout = DataLayout::create_from_array(stats);
	REQUIRE(stat_layout.is_valid());
	CHECK(stat_layout->get_column("hp").is_valid());
}

TEST_CASE("[DataLayout] Columns are found in any name case, a part by its first segment") {
	Dictionary record;
	record["grid_size"] = Vector2i(1, 2);
	const Ref<DataLayout> layout = DataLayout::create_from_record(record);
	CHECK(layout->find_column("grid_size") == 0);
	CHECK(layout->find_column("GridSize") == 0);
	CHECK(layout->find_column("gridSize") == 0);
	CHECK(layout->find_column("grid_size.x") == 0);
	CHECK(layout->find_column("other") == -1);
	CHECK(layout->get_column("other").is_null());
}

TEST_CASE("[DataLayout] convert_values types text and reports a bad cell, reading goes on") {
	register_test_classes();
	const Ref<DataLayout> layout = DataLayout::create_from_class("DlStat");
	Array records;
	for (int i = 0; i < 3; i++) {
		Dictionary record;
		record["label"] = "x" + itos(i);
		record["hp"] = i == 1 ? "abc" : itos(10 + i);
		record["speed"] = "1.5";
		record["category"] = "armor";
		record["unknown"] = "kept";
		records.push_back(record);
	}
	const Ref<DataResult> result = layout->convert_values(records);
	REQUIRE(result->is_ok());
	const Array typed = result->get_value();
	REQUIRE(typed.size() == 3);
	const Dictionary first = typed[0];
	CHECK(first["hp"] == Variant(10));
	CHECK(first["speed"] == Variant(1.5));
	CHECK(first["category"] == "armor");
	CHECK(first["unknown"] == "kept");
	const Dictionary second = typed[1];
	CHECK(second["hp"] == "abc");
	REQUIRE(result->get_warnings().size() == 1);
	CHECK(result->get_warnings()[0].contains("hp"));
	CHECK(result->get_warnings()[0].contains("record 1"));

	CHECK(layout->convert_values(5)->get_error() == ERR_INVALID_PARAMETER);
	Dictionary one;
	one["hp"] = "7";
	CHECK(Dictionary(layout->convert_values(one)->get_value())["hp"] == Variant(7));
}

TEST_CASE("[DataLayout] The column value_type and kind are written as names and read back") {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	column->set_name("grid_size");
	column->set_value_type(Variant::VECTOR2I);
	column->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
	const Dictionary values = DataMapper::get_singleton()->try_to_values(column)->get_value();
	CHECK(values["value_type"] == "vector2i");
	CHECK(values["kind"] == "resource_path");
	Ref<DataLayoutColumn> back = DataMapper::get_singleton()->try_from_values(values, "DataLayoutColumn")->get_value();
	REQUIRE(back.is_valid());
	CHECK(back->get_value_type() == Variant::VECTOR2I);
	CHECK(back->get_kind() == DataLayoutColumn::KIND_RESOURCE_PATH);
	CHECK(back->get_name() == StringName("grid_size"));
}

TEST_CASE("[DataLayoutColumn] TYPE_MAX is refused and the property info follows the kind") {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	ERR_PRINT_OFF;
	column->set_value_type(Variant::VARIANT_MAX);
	ERR_PRINT_ON;
	CHECK(column->get_value_type() == Variant::NIL);
	column->set_name("category");
	column->set_value_type(Variant::INT);
	column->set_kind(DataLayoutColumn::KIND_ENUM);
	column->set_enum_names(PackedStringArray({ "weapon", "armor" }));
	const Dictionary info = column->get_property_info();
	CHECK(int(info["hint"]) == int(PROPERTY_HINT_ENUM));
	CHECK(info["hint_string"] == "weapon,armor");
}

TEST_CASE("[DataLayout] convert_values types the parts of transforms and other math values") {
	Dictionary sample;
	sample["xf"] = Transform3D();
	sample["box"] = Rect2i();
	const Ref<DataLayout> layout = DataLayout::create_from_record(sample);
	Dictionary record;
	record["xf.origin.x"] = "5.5";
	record["xf.basis.y.z"] = "2";
	record["box.size.x"] = "7";
	const Dictionary typed = layout->convert_values(record)->get_value();
	CHECK(double(typed["xf.origin.x"]) == 5.5);
	CHECK(double(typed["xf.basis.y.z"]) == 2.0);
	CHECK(typed["box.size.x"].get_type() == Variant::INT);
	CHECK(int(typed["box.size.x"]) == 7);
}

TEST_CASE("[DataLayout] An array typed Dictionary gives the columns of its records (#868 no. 19)") {
	TypedArray<Dictionary> records;
	Dictionary record;
	record["node_path"] = "Spawn0";
	record["hp"] = 10;
	records.push_back(record);
	const Ref<DataLayout> layout = DataLayout::create_from_array(records);
	REQUIRE(layout.is_valid());
	CHECK(layout->find_column("node_path") >= 0);
	CHECK(layout->find_column("hp") >= 0);
	CHECK(layout->find_column("value") < 0);
}

} // namespace TestDataLayout
