/**************************************************************************/
/*  test_extension_api_dump.cpp                                           */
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

TEST_FORCE_LINK(test_extension_api_dump)

#ifdef TOOLS_ENABLED

#include "core/extension/extension_api_dump.h"
#include "core/math/time_span.h"
#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/variant/typed_array.h"
#include "core/variant/typed_dictionary.h"

namespace TestExtensionAPIDump {

// The builtin types that godot-cpp 4.8 knows (its `gdextension/extension_api-4-8.json`). A fixed list on purpose: do not
// add a type here because this test is red, first check that an unmodified godot-cpp compiles with it.
static const char *const GODOT_CPP_TYPES[] = {
	"Nil", "bool", "int", "float", "String", "Vector2", "Vector2i", "Rect2", "Rect2i", "Vector3", "Vector3i",
	"Transform2D", "Vector4", "Vector4i", "Plane", "Quaternion", "AABB", "Basis", "Transform3D", "Projection", "Color",
	"StringName", "NodePath", "RID", "Callable", "Signal", "Dictionary", "Array", "PackedByteArray", "PackedInt32Array",
	"PackedInt64Array", "PackedFloat32Array", "PackedFloat64Array", "PackedStringArray", "PackedVector2Array",
	"PackedVector3Array", "PackedColorArray", "PackedVector4Array"
};

// Uses `TimeSpan` in every way a class can, next to members that do not.
class APIDumpProbe : public Object {
	GDCLASS(APIDumpProbe, Object);

	Array spans;
	int number = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("take_span", "span"), &APIDumpProbe::take_span);
		ClassDB::bind_method(D_METHOD("make_span"), &APIDumpProbe::make_span);
		ClassDB::bind_method(D_METHOD("take_array", "spans"), &APIDumpProbe::take_array);
		ClassDB::bind_method(D_METHOD("make_array"), &APIDumpProbe::make_array);
		ClassDB::bind_method(D_METHOD("take_keys", "spans"), &APIDumpProbe::take_keys);
		ClassDB::bind_method(D_METHOD("make_values"), &APIDumpProbe::make_values);
		ClassDB::bind_method(D_METHOD("set_spans", "value"), &APIDumpProbe::set_spans);
		ClassDB::bind_method(D_METHOD("get_spans"), &APIDumpProbe::get_spans);
		ClassDB::bind_method(D_METHOD("set_number", "value"), &APIDumpProbe::set_number);
		ClassDB::bind_method(D_METHOD("get_number"), &APIDumpProbe::get_number);

		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "spans", PROPERTY_HINT_ARRAY_TYPE, "TimeSpan"), "set_spans", "get_spans");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "spans_by_number", PROPERTY_HINT_ARRAY_TYPE, vformat("%d/%d:", Variant::TIME_SPAN, PROPERTY_HINT_NONE)), "set_spans", "get_spans");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "number"), "set_number", "get_number");

		ADD_SIGNAL(MethodInfo("span_changed", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::TIME_SPAN, "span")));
		ADD_SIGNAL(MethodInfo("number_changed", PropertyInfo(Variant::INT, "number")));

		ClassDB::add_virtual_method(get_class_static(), MethodInfo(Variant::TIME_SPAN, "_make_span"));
		ClassDB::add_virtual_method(get_class_static(), MethodInfo("_take_span", PropertyInfo(Variant::TIME_SPAN, "span")), true, { "span" });
		ClassDB::add_virtual_method(get_class_static(), MethodInfo("_take_number", PropertyInfo(Variant::INT, "number")), true, { "number" });
	}

public:
	void take_span(const TimeSpan &p_span) {}
	TimeSpan make_span() const { return TimeSpan(); }
	void take_array(const TypedArray<TimeSpan> &p_spans) {}
	TypedArray<TimeSpan> make_array() const { return TypedArray<TimeSpan>(); }
	void take_keys(const TypedDictionary<TimeSpan, int> &p_spans) {}
	TypedDictionary<String, TimeSpan> make_values() const { return TypedDictionary<String, TimeSpan>(); }
	void set_spans(const Array &p_value) { spans = p_value; }
	Array get_spans() const { return spans; }
	void set_number(int p_value) { number = p_value; }
	int get_number() const { return number; }
};

static bool is_known_type(const String &p_name) {
	for (const char *type : GODOT_CPP_TYPES) {
		if (p_name == type) {
			return true;
		}
	}
	return false;
}

static Dictionary find_entry(const Array &p_entries, const String &p_name) {
	for (const Variant &entry : p_entries) {
		const Dictionary dictionary = entry;
		if (dictionary["name"] == p_name) {
			return dictionary;
		}
	}
	return Dictionary();
}

static PackedStringArray get_names(const Dictionary &p_owner, const String &p_key) {
	PackedStringArray names;
	const Array entries = p_owner.get(p_key, Array());
	for (const Variant &entry : entries) {
		names.push_back(Dictionary(entry)["name"]);
	}
	names.sort();
	return names;
}

// The builtin types that godot-cpp does not know, with their name and number.
static HashMap<String, int> get_unknown_types() {
	HashMap<String, int> types;
	for (int i = 0; i < Variant::VARIANT_MAX; i++) {
		const String name = Variant::get_type_name(Variant::Type(i));
		if (i != Variant::OBJECT && !is_known_type(name)) {
			types[name] = i;
		}
	}
	return types;
}

// True if a type name of the dump contains one of them, for example `typeddictionary::String;TimeSpan` or `typedarray::39/0:`.
static bool has_unknown_type(const String &p_type, const HashMap<String, int> &p_unknown) {
	for (const String &part : p_type.replace_char(';', ':').split(":", false)) {
		const bool is_number = part.contains_char('/');
		const int number = part.get_slicec('/', 0).to_int();
		for (const KeyValue<String, int> &type : p_unknown) {
			if (part == type.key || (is_number && number == type.value)) {
				return true;
			}
		}
	}
	return false;
}

// Goes through the whole dump, so a new kind of entry is checked too.
static void find_unknown_types(const Variant &p_value, const String &p_path, const HashMap<String, int> &p_unknown, PackedStringArray &r_found) {
	if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		for (const Variant &element : array) {
			find_unknown_types(element, p_path, p_unknown, r_found);
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		const String path = p_path + "/" + String(dictionary.get("name", ""));
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			const String key = kv.key;
			if ((key == "type" || key.ends_with("_type")) && has_unknown_type(kv.value, p_unknown)) {
				r_found.push_back(path + ": " + String(kv.value));
			}
			find_unknown_types(kv.value, path, p_unknown, r_found);
		}
	}
}

static void register_probe() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(APIDumpProbe);
	}
}

TEST_CASE("[ExtensionAPIDump] Holds only the builtin types that godot-cpp knows") {
	const Dictionary api = GDExtensionAPIDump::generate_extension_api();

	const Array builtin_classes = api["builtin_classes"];
	CHECK(builtin_classes.size() == int(std_size(GODOT_CPP_TYPES)));
	for (const Variant &entry : builtin_classes) {
		const String name = Dictionary(entry)["name"];
		CHECK_MESSAGE(is_known_type(name), vformat("builtin_classes: %s", name));
	}

	const Array sizes = api["builtin_class_sizes"];
	CHECK(sizes.size() == 4);
	for (const Variant &configuration : sizes) {
		const Array types = Dictionary(configuration)["sizes"];
		// `Object` and `Variant` have a size, but no entry in `builtin_classes`.
		CHECK(types.size() == int(std_size(GODOT_CPP_TYPES)) + 2);
		for (const Variant &entry : types) {
			const String name = Dictionary(entry)["name"];
			CHECK_MESSAGE((is_known_type(name) || name == "Object" || name == "Variant"), vformat("builtin_class_sizes: %s", name));
		}
	}

	const Array offsets = api["builtin_class_member_offsets"];
	CHECK(offsets.size() == 4);
	for (const Variant &configuration : offsets) {
		const Array types = Dictionary(configuration)["classes"];
		for (const Variant &entry : types) {
			const String name = Dictionary(entry)["name"];
			CHECK_MESSAGE(is_known_type(name), vformat("builtin_class_member_offsets: %s", name));
		}
	}
}

TEST_CASE("[ExtensionAPIDump] Leaves out everything that uses a type of this fork") {
	register_probe();
	const Dictionary api = GDExtensionAPIDump::generate_extension_api();

	const HashMap<String, int> unknown = get_unknown_types();
	CHECK(unknown.has("TimeSpan"));
	PackedStringArray found;
	find_unknown_types(api, "", unknown, found);
	CHECK_MESSAGE(found.is_empty(), String("\n").join(found));

	const Dictionary probe = find_entry(api["classes"], "APIDumpProbe");
	REQUIRE_FALSE(probe.is_empty());
	// `set_spans()` and `get_spans()` are bound with a plain `Array`, so they stay.
	CHECK(get_names(probe, "methods") == PackedStringArray({ "_take_number", "get_number", "get_spans", "set_number", "set_spans" }));
	CHECK(get_names(probe, "signals") == PackedStringArray({ "number_changed" }));
	CHECK(get_names(probe, "properties") == PackedStringArray({ "number" }));
}

TEST_CASE("[ExtensionAPIDump] Keeps the API of Godot and the classes of this fork") {
	const Dictionary api = GDExtensionAPIDump::generate_extension_api();

	const Dictionary vector2 = find_entry(api["builtin_classes"], "Vector2");
	CHECK(get_names(vector2, "members") == PackedStringArray({ "x", "y" }));
	CHECK(get_names(vector2, "methods").has("length"));
	CHECK(get_names(vector2, "operators").has("+"));
	CHECK(Array(vector2["constructors"]).size() == 4);

	const Dictionary node_2d = find_entry(api["classes"], "Node2D");
	const Dictionary get_position = find_entry(node_2d["methods"], "get_position");
	REQUIRE_FALSE(get_position.is_empty());
	CHECK(Dictionary(get_position["return_value"])["type"] == "Vector2");
	CHECK(get_names(node_2d, "properties").has("position"));

	// `String % TimeSpan` goes, the other operators of `String` stay.
	bool formats_int = false;
	const Dictionary string = find_entry(api["builtin_classes"], "String");
	const Array operators = string["operators"];
	for (const Variant &entry : operators) {
		const Dictionary op = entry;
		formats_int = formats_int || (op["name"] == "%" && op.get("right_type", "") == "int");
	}
	CHECK(formats_int);

#ifndef ADVANCED_GUI_DISABLED
	const Dictionary picker = find_entry(api["classes"], "TimeSpanPicker");
	REQUIRE_FALSE(picker.is_empty());
	CHECK_FALSE(get_names(picker, "methods").is_empty());
	CHECK_FALSE(get_names(picker, "methods").has("set_value"));
	CHECK_FALSE(get_names(picker, "properties").has("value"));
#endif // ADVANCED_GUI_DISABLED

	const Dictionary variant_type = find_entry(api["global_enums"], "Variant.Type");
	const Dictionary type_time_span = find_entry(variant_type["values"], "TYPE_TIME_SPAN");
	REQUIRE_FALSE(type_time_span.is_empty());
	CHECK(int(type_time_span["value"]) == Variant::TIME_SPAN);
}

} // namespace TestExtensionAPIDump

#endif // TOOLS_ENABLED
