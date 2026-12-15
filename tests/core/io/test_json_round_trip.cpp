/**************************************************************************/
/*  test_json_round_trip.cpp                                              */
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

TEST_FORCE_LINK(test_json_round_trip)

#include "core/io/data_table.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_schema.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/serializer_options.h"
#include "core/object/class_db.h"
#include "core/variant/typed_array.h"
#include "core/variant/typed_dictionary.h"
#include "tests/test_utils.h"

// Round trips of resources through JSON text (#612). They ran on the base branch before the parsers were reworked
// and stay in the test suite: same expectations before and after.
namespace TestJsonRoundTrip {

class RtLeaf : public Resource {
	GDCLASS(RtLeaf, Resource);

	String leaf_name;
	double weight = 0.5;
	int64_t count = 1;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_leaf_name", "value"), &RtLeaf::set_leaf_name);
		ClassDB::bind_method(D_METHOD("get_leaf_name"), &RtLeaf::get_leaf_name);
		ClassDB::bind_method(D_METHOD("set_weight", "value"), &RtLeaf::set_weight);
		ClassDB::bind_method(D_METHOD("get_weight"), &RtLeaf::get_weight);
		ClassDB::bind_method(D_METHOD("set_count", "value"), &RtLeaf::set_count);
		ClassDB::bind_method(D_METHOD("get_count"), &RtLeaf::get_count);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "leaf_name"), "set_leaf_name", "get_leaf_name");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight"), "set_weight", "get_weight");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "set_count", "get_count");
	}

public:
	void set_leaf_name(const String &p_value) { leaf_name = p_value; }
	String get_leaf_name() const { return leaf_name; }
	void set_weight(double p_value) { weight = p_value; }
	double get_weight() const { return weight; }
	void set_count(int64_t p_value) { count = p_value; }
	int64_t get_count() const { return count; }
};

// A subclass: a value declared as RtLeaf that holds an RtLeafBig keeps its `$type`.
class RtLeafBig : public RtLeaf {
	GDCLASS(RtLeafBig, RtLeaf);

	int64_t size = 10;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_size", "value"), &RtLeafBig::set_size);
		ClassDB::bind_method(D_METHOD("get_size"), &RtLeafBig::get_size);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "size"), "set_size", "get_size");
	}

public:
	void set_size(int64_t p_value) { size = p_value; }
	int64_t get_size() const { return size; }
};

class RtMid : public Resource {
	GDCLASS(RtMid, Resource);

	Ref<RtLeaf> leaf;
	TypedArray<RtLeaf> leaves;
	TypedDictionary<String, int64_t> lookup;
	Variant any;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_leaf", "value"), &RtMid::set_leaf);
		ClassDB::bind_method(D_METHOD("get_leaf"), &RtMid::get_leaf);
		ClassDB::bind_method(D_METHOD("set_leaves", "value"), &RtMid::set_leaves);
		ClassDB::bind_method(D_METHOD("get_leaves"), &RtMid::get_leaves);
		ClassDB::bind_method(D_METHOD("set_lookup", "value"), &RtMid::set_lookup);
		ClassDB::bind_method(D_METHOD("get_lookup"), &RtMid::get_lookup);
		ClassDB::bind_method(D_METHOD("set_any", "value"), &RtMid::set_any);
		ClassDB::bind_method(D_METHOD("get_any"), &RtMid::get_any);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "leaf", PROPERTY_HINT_RESOURCE_TYPE, "RtLeaf"), "set_leaf", "get_leaf");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "leaves", PROPERTY_HINT_ARRAY_TYPE, "RtLeaf"), "set_leaves", "get_leaves");
		ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "lookup", PROPERTY_HINT_DICTIONARY_TYPE, "String;int"), "set_lookup", "get_lookup");
		ADD_PROPERTY(PropertyInfo(Variant::NIL, "any", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT), "set_any", "get_any");
	}

public:
	void set_leaf(const Ref<RtLeaf> &p_value) { leaf = p_value; }
	Ref<RtLeaf> get_leaf() const { return leaf; }
	void set_leaves(const TypedArray<RtLeaf> &p_value) { leaves = p_value; }
	TypedArray<RtLeaf> get_leaves() const { return leaves; }
	void set_lookup(const TypedDictionary<String, int64_t> &p_value) { lookup = p_value; }
	TypedDictionary<String, int64_t> get_lookup() const { return lookup; }
	void set_any(const Variant &p_value) { any = p_value; }
	Variant get_any() const { return any; }
};

class RtTop : public Resource {
	GDCLASS(RtTop, Resource);

	Ref<RtMid> mid;
	TypedArray<RtMid> mids;
	int64_t number = 7;
	double ratio = 2.0;
	Ref<RtLeaf> first;
	Ref<RtLeaf> second;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_mid", "value"), &RtTop::set_mid);
		ClassDB::bind_method(D_METHOD("get_mid"), &RtTop::get_mid);
		ClassDB::bind_method(D_METHOD("set_mids", "value"), &RtTop::set_mids);
		ClassDB::bind_method(D_METHOD("get_mids"), &RtTop::get_mids);
		ClassDB::bind_method(D_METHOD("set_number", "value"), &RtTop::set_number);
		ClassDB::bind_method(D_METHOD("get_number"), &RtTop::get_number);
		ClassDB::bind_method(D_METHOD("set_ratio", "value"), &RtTop::set_ratio);
		ClassDB::bind_method(D_METHOD("get_ratio"), &RtTop::get_ratio);
		ClassDB::bind_method(D_METHOD("set_first", "value"), &RtTop::set_first);
		ClassDB::bind_method(D_METHOD("get_first"), &RtTop::get_first);
		ClassDB::bind_method(D_METHOD("set_second", "value"), &RtTop::set_second);
		ClassDB::bind_method(D_METHOD("get_second"), &RtTop::get_second);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mid", PROPERTY_HINT_RESOURCE_TYPE, "RtMid"), "set_mid", "get_mid");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "mids", PROPERTY_HINT_ARRAY_TYPE, "RtMid"), "set_mids", "get_mids");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "number"), "set_number", "get_number");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ratio"), "set_ratio", "get_ratio");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "first", PROPERTY_HINT_RESOURCE_TYPE, "RtLeaf"), "set_first", "get_first");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "second", PROPERTY_HINT_RESOURCE_TYPE, "RtLeaf"), "set_second", "get_second");
	}

public:
	void set_mid(const Ref<RtMid> &p_value) { mid = p_value; }
	Ref<RtMid> get_mid() const { return mid; }
	void set_mids(const TypedArray<RtMid> &p_value) { mids = p_value; }
	TypedArray<RtMid> get_mids() const { return mids; }
	void set_number(int64_t p_value) { number = p_value; }
	int64_t get_number() const { return number; }
	void set_ratio(double p_value) { ratio = p_value; }
	double get_ratio() const { return ratio; }
	void set_first(const Ref<RtLeaf> &p_value) { first = p_value; }
	Ref<RtLeaf> get_first() const { return first; }
	void set_second(const Ref<RtLeaf> &p_value) { second = p_value; }
	Ref<RtLeaf> get_second() const { return second; }
};

class RtNode : public Resource {
	GDCLASS(RtNode, Resource);

	Ref<RtNode> next;
	int64_t id = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_next", "value"), &RtNode::set_next);
		ClassDB::bind_method(D_METHOD("get_next"), &RtNode::get_next);
		ClassDB::bind_method(D_METHOD("set_id", "value"), &RtNode::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &RtNode::get_id);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "next", PROPERTY_HINT_RESOURCE_TYPE, "RtNode"), "set_next", "get_next");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "id"), "set_id", "get_id");
	}

public:
	void set_next(const Ref<RtNode> &p_value) { next = p_value; }
	Ref<RtNode> get_next() const { return next; }
	void set_id(int64_t p_value) { id = p_value; }
	int64_t get_id() const { return id; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(RtLeaf);
		GDREGISTER_CLASS(RtLeafBig);
		GDREGISTER_CLASS(RtMid);
		GDREGISTER_CLASS(RtTop);
		GDREGISTER_CLASS(RtNode);
		registered = true;
	}
}

// The options that write the `$type` of the root: the only lines that change when the option is renamed (#612).
static Ref<SerializerOptions> marker_options() {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_include_metadata(true);
	return options;
}

static Ref<RtLeaf> make_leaf(const String &p_name, double p_weight, int64_t p_count) {
	Ref<RtLeaf> leaf;
	leaf.instantiate();
	leaf->set_leaf_name(p_name);
	leaf->set_weight(p_weight);
	leaf->set_count(p_count);
	return leaf;
}

static Ref<RtTop> make_top() {
	register_test_classes();
	Ref<RtTop> top;
	top.instantiate();
	for (int m = 0; m < 2; m++) {
		Ref<RtMid> mid;
		mid.instantiate();
		mid->set_leaf(make_leaf(vformat("leaf-%d", m), 1.5 + m, 10 + m));
		TypedArray<RtLeaf> leaves;
		leaves.push_back(make_leaf("a", 0.25, 1));
		Ref<RtLeafBig> big;
		big.instantiate();
		big->set_leaf_name("big");
		big->set_size(99);
		leaves.push_back(big);
		mid->set_leaves(leaves);
		TypedDictionary<String, int64_t> lookup;
		lookup["x"] = 1;
		lookup["y"] = 2 + m;
		mid->set_lookup(lookup);
		if (m == 0) {
			top->set_mid(mid);
		}
		TypedArray<RtMid> mids = top->get_mids();
		mids.push_back(mid);
		top->set_mids(mids);
	}
	top->set_number(7);
	top->set_ratio(2.0);
	return top;
}

static void check_leaf(const Ref<RtLeaf> &p_leaf, const String &p_name, double p_weight, int64_t p_count) {
	REQUIRE(p_leaf.is_valid());
	CHECK(p_leaf->get_leaf_name() == p_name);
	CHECK(p_leaf->get_weight() == p_weight);
	CHECK(p_leaf->get_count() == p_count);
}

static void check_top(const Ref<Resource> &p_resource) {
	const Ref<RtTop> top = p_resource;
	REQUIRE(top.is_valid());
	CHECK(top->get_number() == 7);
	CHECK(top->get_ratio() == 2.0);
	REQUIRE(top->get_mid().is_valid());
	check_leaf(top->get_mid()->get_leaf(), "leaf-0", 1.5, 10);
	const TypedArray<RtMid> mids = top->get_mids();
	REQUIRE(mids.size() == 2);
	for (int m = 0; m < 2; m++) {
		const Ref<RtMid> mid = mids[m];
		REQUIRE(mid.is_valid());
		check_leaf(mid->get_leaf(), vformat("leaf-%d", m), 1.5 + m, 10 + m);
		const TypedArray<RtLeaf> leaves = mid->get_leaves();
		REQUIRE(leaves.size() == 2);
		check_leaf(leaves[0], "a", 0.25, 1);
		const Ref<RtLeafBig> big = leaves[1];
		REQUIRE(big.is_valid());
		CHECK(big->get_leaf_name() == "big");
		CHECK(big->get_size() == 99);
		const TypedDictionary<String, int64_t> lookup = mid->get_lookup();
		CHECK(lookup.is_typed());
		CHECK(lookup.size() == 2);
		CHECK(int64_t(lookup["x"]) == 1);
		CHECK(int64_t(lookup["y"]) == 2 + m);
	}
}

TEST_CASE("[JSON][RoundTrip] Three levels, typed arrays, typed dictionaries and subclasses") {
	const Ref<RtTop> top = make_top();
	const String text = JSON::serialize(top, marker_options());
	CHECK(text.contains("\"$type\": \"RtTop\""));
	// Only the subclass value of a declared RtLeaf carries a type (polymorphism).
	CHECK(text.contains("\"$type\": \"RtLeafBig\""));
	CHECK_FALSE(text.contains("\"$type\": \"RtLeaf\""));
	check_top(JSON::deserialize(text));
	// A type hint replaces the `$type` of the root.
	Ref<JSON> format;
	format.instantiate();
	format->set_indent("");
	const String compact = JSON::serialize(top, Ref<SerializerOptions>(), format);
	check_top(JSON::deserialize(compact, "RtTop"));
}

TEST_CASE("[JSON][RoundTrip] int and float keep their type with a type hint") {
	register_test_classes();
	Ref<RtTop> top = make_top();
	top->set_number(3);
	top->set_ratio(3.0);
	const String text = JSON::serialize(top, Ref<SerializerOptions>());
	// The float is written as a float, the integer as an integer.
	CHECK(text.contains("\"number\": 3"));
	CHECK_FALSE(text.contains("\"number\": 3.0"));
	CHECK(text.contains("\"ratio\": 3.0"));
	const Ref<RtTop> back = JSON::deserialize(text, "RtTop");
	REQUIRE(back.is_valid());
	CHECK(back->get_number() == 3);
	CHECK(back->get_ratio() == 3.0);

	// Without a declared type (a Variant property), the value keeps its number.
	Ref<RtMid> mid;
	mid.instantiate();
	mid->set_any(5);
	const Ref<RtMid> int_back = JSON::deserialize(JSON::serialize(mid, Ref<SerializerOptions>()), "RtMid");
	REQUIRE(int_back.is_valid());
	CHECK(double(int_back->get_any()) == 5.0);
	mid->set_any(5.5);
	const Ref<RtMid> float_back = JSON::deserialize(JSON::serialize(mid, Ref<SerializerOptions>()), "RtMid");
	REQUIRE(float_back.is_valid());
	CHECK(double(float_back->get_any()) == 5.5);
	CHECK(float_back->get_any().get_type() == Variant::FLOAT);
}

TEST_CASE("[JSON][RoundTrip] A shared sub-resource is written twice and read as two resources") {
	register_test_classes();
	Ref<RtTop> top;
	top.instantiate();
	const Ref<RtLeaf> shared = make_leaf("shared", 1.0, 4);
	top->set_first(shared);
	top->set_second(shared);
	const String text = JSON::serialize(top, Ref<SerializerOptions>());
	const Ref<RtTop> back = JSON::deserialize(text, "RtTop");
	REQUIRE(back.is_valid());
	check_leaf(back->get_first(), "shared", 1.0, 4);
	check_leaf(back->get_second(), "shared", 1.0, 4);
	// Documented result: the sharing is not kept; the two values are separate resources.
	CHECK(back->get_first() != back->get_second());
}

TEST_CASE("[JSON][RoundTrip] A reference cycle ends without a crash") {
	register_test_classes();
	Ref<RtNode> a;
	a.instantiate();
	Ref<RtNode> b;
	b.instantiate();
	a->set_id(1);
	b->set_id(2);
	a->set_next(b);
	b->set_next(a);
	ERR_PRINT_OFF;
	const String text = JSON::serialize(a, Ref<SerializerOptions>());
	ERR_PRINT_ON;
	// Documented result: the call returns an empty text and prints the error "contains itself (a cycle)".
	CHECK(text.is_empty());
	// Break the cycle so both resources are freed.
	a->set_next(Ref<RtNode>());
	b->set_next(Ref<RtNode>());
}

TEST_CASE("[JSON][RoundTrip] from_native and to_native keep their results") {
	register_test_classes();
	const Ref<RtLeaf> leaf = make_leaf("native", 1.25, 3);
	const Variant full = JSON::from_native(leaf, true);
	REQUIRE(full.get_type() == Variant::DICTIONARY);
	const Dictionary full_dict = full;
	CHECK(String(full_dict["type"]) == "RtLeaf");
	const Variant back = JSON::to_native(full, true);
	const Ref<RtLeaf> back_leaf = back;
	REQUIRE(back_leaf.is_valid());
	CHECK(back_leaf->get_leaf_name() == "native");
	CHECK(back_leaf->get_count() == 3);
	// Objects are not created unless allowed.
	ERR_PRINT_OFF;
	const Variant denied = JSON::to_native(full, false);
	ERR_PRINT_ON;
	CHECK(denied.get_type() != Variant::OBJECT);
}

TEST_CASE("[JSON][RoundTrip] int and float without a type hint and with a schema") {
	register_test_classes();
	// Without a type hint, the root type comes from `$type`; the declared property types keep int and float.
	Ref<RtTop> top = make_top();
	top->set_number(3);
	top->set_ratio(3.0);
	const Ref<RtTop> back = JSON::deserialize(JSON::serialize(top, marker_options()));
	REQUIRE(back.is_valid());
	CHECK(back->get_number() == 3);
	CHECK(back->get_ratio() == 3.0);

	// Plain data has no declared type: JSON numbers read as float, as in Godot.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[{\"n\": 3, \"r\": 3.0}]") == OK);
	const Dictionary row = Array(json->get_data())[0];
	CHECK(row["n"].get_type() == Variant::FLOAT);
	CHECK(row["r"].get_type() == Variant::FLOAT);

	// With a schema, the column type decides: a whole float is an int, 3.5 is not.
	Ref<DataTableSchema> schema;
	schema.instantiate();
	Ref<DataTableColumn> n_column;
	n_column.instantiate();
	n_column->set_column_name("n");
	n_column->set_value_type(Variant::INT);
	schema->add_column(n_column);
	Ref<DataTableColumn> r_column;
	r_column.instantiate();
	r_column->set_column_name("r");
	r_column->set_value_type(Variant::FLOAT);
	schema->add_column(r_column);
	CHECK(json->validate(schema)->is_valid());
	Variant typed;
	REQUIRE(DataTable::coerce(Variant::INT, row["n"], typed));
	CHECK(typed.get_type() == Variant::INT);
	CHECK(int64_t(typed) == 3);
	REQUIRE(json->parse("[{\"n\": 3.5, \"r\": 1}]") == OK);
	CHECK_FALSE(json->validate(schema)->is_valid());
}

// Counts the warnings of the resource loaders and savers about text files inside a resource file.
struct EmbeddedWarnings {
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		EmbeddedWarnings *self = (EmbeddedWarnings *)p_self;
		const String message = String::utf8(p_errorexp != nullptr && p_errorexp[0] != '\0' ? p_errorexp : p_error);
		if (p_type == ERR_HANDLER_WARNING && message.contains("inside the resource file")) {
			self->count++;
		}
	}
	EmbeddedWarnings() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~EmbeddedWarnings() { remove_error_handler(&handler); }

	ErrorHandlerList handler;
	int count = 0;
};

TEST_CASE("[JSON][RoundTrip] An old .tres holding a JSON still loads, with the warning") {
	const String path = TestUtils::get_temp_path("json_round_trip_old.tres");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[gd_resource type=\"Resource\" load_steps=2 format=3]\n\n[sub_resource type=\"JSON\" id=\"JSON_1\"]\ndata = {\n\"a\": 1\n}\n\n[resource]\nmetadata/json = SubResource(\"JSON_1\")\n");
	}
	EmbeddedWarnings warnings;
	ERR_PRINT_OFF;
	const Ref<Resource> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	ERR_PRINT_ON;
	REQUIRE(loaded.is_valid());
	const Ref<JSON> json = loaded->get_meta("json");
	REQUIRE(json.is_valid());
	CHECK(int(Dictionary(json->get_data())["a"]) == 1);
	CHECK(warnings.count == 1);
}

TEST_CASE("[JSON][RoundTrip] An embedded JSON warns when a .tres or .res is saved and loaded") {
	Ref<JSON> json;
	json.instantiate();
	Dictionary data;
	data["a"] = 1;
	json->set_data(data);
	Ref<Resource> holder;
	holder.instantiate();
	holder->set_meta("json", json);
	for (const String extension : { "tres", "res" }) {
		const String path = TestUtils::get_temp_path("json_round_trip_embedded." + extension);
		EmbeddedWarnings warnings;
		ERR_PRINT_OFF;
		const Error err = ResourceSaver::save(holder, path);
		ERR_PRINT_ON;
		REQUIRE(err == OK);
		CHECK_MESSAGE(warnings.count == 1, extension);
		ERR_PRINT_OFF;
		const Ref<Resource> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		ERR_PRINT_ON;
		REQUIRE(loaded.is_valid());
		CHECK_MESSAGE(warnings.count == 2, extension);
		const Ref<JSON> loaded_json = loaded->get_meta("json");
		REQUIRE(loaded_json.is_valid());
		CHECK(int(Dictionary(loaded_json->get_data())["a"]) == 1);
	}
}

} // namespace TestJsonRoundTrip
