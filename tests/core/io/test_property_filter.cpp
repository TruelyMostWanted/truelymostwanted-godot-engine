/**************************************************************************/
/*  test_property_filter.cpp                                              */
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

TEST_FORCE_LINK(test_property_filter)

#include "core/error/error_macros.h"
#include "core/io/csv_format.h"
#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/property_filter.h"
#include "core/io/serializer_options.h"
#include "core/object/class_db.h"
#include "tests/test_utils.h"

namespace TestPropertyFilter {

class FilterNested : public Resource {
	GDCLASS(FilterNested, Resource);

	String label = "none";
	int price = 1;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_label", "value"), &FilterNested::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &FilterNested::get_label);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &FilterNested::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &FilterNested::get_price);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
	}

public:
	void set_label(const String &p_value) { label = p_value; }
	String get_label() const { return label; }
	void set_price(int p_value) { price = p_value; }
	int get_price() const { return price; }
};

class FilterHolder : public Resource {
	GDCLASS(FilterHolder, Resource);

	String title = "t";
	int hp = 10;
	Vector2 offset;
	Color tint;
	Ref<FilterNested> data;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &FilterHolder::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &FilterHolder::get_title);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &FilterHolder::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &FilterHolder::get_hp);
		ClassDB::bind_method(D_METHOD("set_offset", "value"), &FilterHolder::set_offset);
		ClassDB::bind_method(D_METHOD("get_offset"), &FilterHolder::get_offset);
		ClassDB::bind_method(D_METHOD("set_tint", "value"), &FilterHolder::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &FilterHolder::get_tint);
		ClassDB::bind_method(D_METHOD("set_data", "value"), &FilterHolder::set_data);
		ClassDB::bind_method(D_METHOD("get_data"), &FilterHolder::get_data);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "offset"), "set_offset", "get_offset");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "data", PROPERTY_HINT_RESOURCE_TYPE, "FilterNested"), "set_data", "get_data");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_hp(int p_value) { hp = p_value; }
	int get_hp() const { return hp; }
	void set_offset(const Vector2 &p_value) { offset = p_value; }
	Vector2 get_offset() const { return offset; }
	void set_tint(const Color &p_value) { tint = p_value; }
	Color get_tint() const { return tint; }
	void set_data(const Ref<FilterNested> &p_value) { data = p_value; }
	Ref<FilterNested> get_data() const { return data; }
};

class FilterOuter : public Resource {
	GDCLASS(FilterOuter, Resource);

	Ref<FilterHolder> holder;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_holder", "value"), &FilterOuter::set_holder);
		ClassDB::bind_method(D_METHOD("get_holder"), &FilterOuter::get_holder);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "holder", PROPERTY_HINT_RESOURCE_TYPE, "FilterHolder"), "set_holder", "get_holder");
	}

public:
	void set_holder(const Ref<FilterHolder> &p_value) { holder = p_value; }
	Ref<FilterHolder> get_holder() const { return holder; }
};

class FilterNestedExtra : public FilterNested {
	GDCLASS(FilterNestedExtra, FilterNested);

	int bonus = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_bonus", "value"), &FilterNestedExtra::set_bonus);
		ClassDB::bind_method(D_METHOD("get_bonus"), &FilterNestedExtra::get_bonus);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "bonus"), "set_bonus", "get_bonus");
	}

public:
	void set_bonus(int p_value) { bonus = p_value; }
	int get_bonus() const { return bonus; }
};

// A resource that holds the next one of its own class: a chain deeper than MAX_FLATTEN_DEPTH.
class FilterChain : public Resource {
	GDCLASS(FilterChain, Resource);

	int value = 0;
	Ref<FilterChain> next;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_value", "value"), &FilterChain::set_value);
		ClassDB::bind_method(D_METHOD("get_value"), &FilterChain::get_value);
		ClassDB::bind_method(D_METHOD("set_next", "value"), &FilterChain::set_next);
		ClassDB::bind_method(D_METHOD("get_next"), &FilterChain::get_next);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "next", PROPERTY_HINT_RESOURCE_TYPE, "FilterChain"), "set_next", "get_next");
	}

public:
	void set_value(int p_value) { value = p_value; }
	int get_value() const { return value; }
	void set_next(const Ref<FilterChain> &p_value) { next = p_value; }
	Ref<FilterChain> get_next() const { return next; }
};

// Counts the warnings and keeps the last message.
struct WarningCounter {
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		WarningCounter *self = (WarningCounter *)p_self;
		if (p_type == ERR_HANDLER_WARNING) {
			self->count++;
			self->last = String::utf8(p_errorexp != nullptr && p_errorexp[0] != '\0' ? p_errorexp : p_error);
		}
	}
	WarningCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~WarningCounter() { remove_error_handler(&handler); }

	ErrorHandlerList handler;
	int count = 0;
	String last;
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(FilterNested);
		GDREGISTER_CLASS(FilterHolder);
		GDREGISTER_CLASS(FilterOuter);
	}
}

static TypedArray<FilterHolder> make_holders() {
	TypedArray<FilterHolder> holders;
	for (int i = 0; i < 2; i++) {
		Ref<FilterHolder> holder;
		holder.instantiate();
		holder->set_title(i == 0 ? "Ann" : "Bob");
		holder->set_hp(20 + i);
		holder->set_offset(Vector2(i, 2));
		Ref<FilterNested> nested;
		nested.instantiate();
		nested->set_label(i == 0 ? "sword" : "shield");
		nested->set_price(5 + i);
		holder->set_data(nested);
		holders.push_back(holder);
	}
	return holders;
}

static Ref<SerializerOptions> make_options(const PackedStringArray &p_filter, SerializerOptions::FilterRule p_mode = SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NestedLayout p_nested = SerializerOptions::NESTED_DEFAULT) {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_property_filter(p_filter);
	options->set_filter_mode(p_mode);
	options->set_nested_mode(p_nested);
	return options;
}

static PackedStringArray column_names(const Ref<DataTable> &p_table) {
	PackedStringArray names;
	for (int i = 0; i < p_table->get_column_count(); i++) {
		names.push_back(p_table->get_column_name(i));
	}
	return names;
}

TEST_CASE("[PropertyFilter] p: names and dotted paths, in filter order, duplicates once") {
	register_test_classes();
	const Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "p:hp", "title", "p:data.price", "p:hp" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "hp", "title", "data.price" }));
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_cell(0, 0) == Variant(20));
	CHECK(table->get_cell(1, 1) == "Bob");
	CHECK(table->get_cell(1, 2) == Variant(6));
}

TEST_CASE("[PropertyFilter] c: the properties a class declares itself") {
	register_test_classes();
	const Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "c:FilterHolder" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "title", "hp", "offset", "tint", "data" }));
	LocalVector<String> declared;
	CHECK(PropertyFilter::get_declared_properties("FilterNested", declared));
	CHECK(declared.size() == 2);
	CHECK_FALSE(PropertyFilter::get_declared_properties("NoSuchClassAnywhere", declared));
}

TEST_CASE("[PropertyFilter] t: the properties of a Variant type, and mixed prefixes") {
	register_test_classes();
	Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "t:Vector2", "t:int" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "offset", "hp" }));
	table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "p:title", "t:Color", "c:FilterHolder" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "title", "tint", "hp", "offset", "data" }));
}

TEST_CASE("[PropertyFilter] FILTER_EXCLUDE keeps all other stored properties") {
	register_test_classes();
	const Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "t:Color", "p:offset" }), SerializerOptions::FILTER_EXCLUDE));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "title", "hp", "data" }));
}

TEST_CASE("[PropertyFilter] An unknown entry is a warning, not an error") {
	register_test_classes();
	ERR_PRINT_OFF;
	const Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "p:nope", "c:NoClass", "t:NoType", "p:hp" })));
	ERR_PRINT_ON;
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "hp" }));
}

TEST_CASE("[PropertyFilter] An empty filter is all properties") {
	register_test_classes();
	const Ref<DataTable> filtered = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray()));
	const Ref<DataTable> plain = DataTable::create_from_array(make_holders());
	REQUIRE(filtered.is_valid());
	REQUIRE(plain.is_valid());
	CHECK(column_names(filtered) == column_names(plain));
}

TEST_CASE("[SerializerOptions][Nested] NESTED_FLATTEN makes a column per field, NESTED_OBJECT a Dictionary") {
	register_test_classes();
	Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "title", "data" }), SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NESTED_FLATTEN));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "title", "data.label", "data.price" }));
	CHECK(table->get_cell(0, 1) == "sword");
	table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "title", "data" }), SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NESTED_OBJECT));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "title", "data" }));
	const Dictionary nested = table->get_cell(1, 1);
	CHECK(nested["label"] == "shield");
	CHECK(nested["price"] == Variant(6));
}

TEST_CASE("[SerializerOptions][Nested] A CSV round trip flattens nested resources and reads them back") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("property_filter_flat.csv");
	const Ref<SerializerOptions> options = make_options(PackedStringArray({ "title", "data.price", "data.label" }));
	CHECK(DataTable::save_array(make_holders(), path, options) == OK);
	CHECK(FileAccess::get_file_as_string(path).begins_with("title,data.price,data.label"));
	TypedArray<FilterHolder> loaded;
	CHECK(DataTable::load_array(path, loaded, options) == OK);
	REQUIRE(loaded.size() == 2);
	const Ref<FilterHolder> second = loaded[1];
	CHECK(second->get_title() == "Bob");
	REQUIRE(second->get_data().is_valid());
	CHECK(second->get_data()->get_price() == 6);
	CHECK(second->get_data()->get_label() == "shield");
	CHECK(second->get_hp() == 10); // Not in the filter: the default.
	// Without a filter, CSV flattens by default.
	CHECK(DataTable::save_array(make_holders(), path) == OK);
	CHECK(FileAccess::get_file_as_string(path).contains("data.label"));
}

TEST_CASE("[PropertyFilter] The filter applies to Dictionary records and to a given schema") {
	register_test_classes();
	Array records;
	records.push_back(Dictionary{ { "a", 1 }, { "b", "x" }, { "c", 2.5 } });
	records.push_back(Dictionary{ { "a", 2 }, { "b", "y" }, { "c", 3.5 } });
	Ref<DataTable> table = DataTable::create_from_array(records, Ref<DataTableSchema>(), make_options(PackedStringArray({ "c", "a" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "c", "a" }));
	CHECK(table->get_cell(1, 0) == Variant(3.5));
	table = DataTable::create_from_array(records, Ref<DataTableSchema>(), make_options(PackedStringArray({ "b" }), SerializerOptions::FILTER_EXCLUDE));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "a", "c" }));
	const Ref<DataTableSchema> schema = DataTableSchema::create_from_class(make_holders());
	REQUIRE(schema.is_valid());
	table = DataTable::create_from_array(make_holders(), schema, make_options(PackedStringArray({ "hp", "title" })));
	REQUIRE(table.is_valid());
	CHECK(column_names(table) == PackedStringArray({ "hp", "title" }));
	CHECK(table->get_cell(0, 0) == Variant(20));
}

TEST_CASE("[PropertyFilter] Null options, an empty entry and a missing nested field") {
	register_test_classes();
	const Ref<DataTable> plain = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), Ref<SerializerOptions>());
	REQUIRE(plain.is_valid());
	CHECK(plain->get_column_count() == 5);
	ERR_PRINT_OFF;
	const Ref<DataTable> table = DataTable::create_from_array(make_holders(), Ref<DataTableSchema>(), make_options(PackedStringArray({ "p:", "c:", "p:data.nope", "p:hp" })));
	ERR_PRINT_ON;
	REQUIRE(table.is_valid());
	CHECK(column_names(table).has("hp"));
	CHECK_FALSE(column_names(table).has(""));
}

TEST_CASE("[SerializerOptions][Nested] A resource two levels deep is created by its declared class") {
	register_test_classes();
	TypedArray<FilterOuter> outers;
	for (int i = 0; i < 2; i++) {
		Ref<FilterOuter> outer;
		outer.instantiate();
		outer->set_holder(make_holders()[i]);
		outers.push_back(outer);
	}
	const String path = TestUtils::get_temp_path("property_filter_deep.csv");
	const Ref<SerializerOptions> options = make_options(PackedStringArray({ "holder.title", "holder.data.price" }));
	CHECK(DataTable::save_array(outers, path, options) == OK);
	TypedArray<FilterOuter> loaded;
	CHECK(DataTable::load_array(path, loaded, options) == OK);
	REQUIRE(loaded.size() == 2);
	const Ref<FilterOuter> second = loaded[1];
	REQUIRE(second->get_holder().is_valid());
	CHECK(second->get_holder()->get_title() == "Bob");
	REQUIRE(second->get_holder()->get_data().is_valid());
	CHECK(second->get_holder()->get_data()->get_price() == 6);
}

TEST_CASE("[SerializerOptions][Nested] NESTED_OBJECT omits $type for a resource of the declared class") {
	register_test_classes();
	TypedArray<FilterHolder> holders = make_holders();
	const Ref<DataTable> table = DataTable::create_from_array(holders, Ref<DataTableSchema>(), make_options(PackedStringArray({ "data" }), SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NESTED_OBJECT));
	REQUIRE(table.is_valid());
	const Dictionary same = table->get_cell(0, 0);
	CHECK_FALSE(same.has("$type"));
}

TEST_CASE("[SerializerOptions][Nested] NESTED_OBJECT writes $type for a resource of a derived class") {
	register_test_classes();
	TypedArray<FilterHolder> holders = make_holders();
	Ref<FilterNestedExtra> extra;
	extra.instantiate();
	extra->set_bonus(7);
	Ref<FilterHolder>(holders[1])->set_data(extra);
	const Ref<DataTable> table = DataTable::create_from_array(holders, Ref<DataTableSchema>(), make_options(PackedStringArray({ "data" }), SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NESTED_OBJECT));
	REQUIRE(table.is_valid());
	const Dictionary same = table->get_cell(0, 0);
	const Dictionary derived = table->get_cell(1, 0);
	CHECK_FALSE(same.has("$type"));
	REQUIRE(derived.has("$type"));
	CHECK(derived["$type"] == "FilterNestedExtra");
	CHECK(derived["bonus"] == Variant(7));
}

TEST_CASE("[SerializerOptions][Nested] The flatten depth stops at MAX_FLATTEN_DEPTH with one warning") {
	register_test_classes();
	Ref<FilterChain> head;
	for (int i = 7; i >= 0; i--) {
		Ref<FilterChain> link;
		link.instantiate();
		link->set_value(i);
		link->set_next(head);
		head = link;
	}
	TypedArray<FilterChain> chains;
	chains.push_back(head);
	WarningCounter warnings;
	ERR_PRINT_OFF;
	const Ref<DataTable> table = DataTable::create_from_array(chains, Ref<DataTableSchema>(), make_options(PackedStringArray(), SerializerOptions::FILTER_INCLUDE_ONLY, SerializerOptions::NESTED_FLATTEN));
	ERR_PRINT_ON;
	REQUIRE(table.is_valid());
	const PackedStringArray names = column_names(table);
	int max_dots = 0;
	for (const String &name : names) {
		max_dots = MAX(max_dots, name.get_slice_count(".") - 1);
	}
	CHECK(max_dots == 4);
	CHECK(names.has("next.next.next.next.value"));
	CHECK(names.has("next.next.next.next.next")); // The resource path of the level that is not flattened.
	CHECK_FALSE(names.has("next.next.next.next.next.value"));
	CHECK(warnings.count == 1);
	CHECK(warnings.last.contains("4 levels"));
}

TEST_CASE("[SerializerOptions][Format] The format argument of a reader and writer is typed with its own format class") {
	// A script that passes another class (a JSON to a CSVRecordReader) is rejected by the analyzer (GDScript) or the compiler (C#).
	// A dynamic call cannot check the class of a Ref argument, so the bound type is the contract.
	const char *classes[][2] = { { "CSV", "CSVRecordReader" }, { "CSV", "CSVRecordWriter" }, { "INI", "INIReader" }, { "INI", "INIWriter" }, { "JSON", "JSONReader" }, { "JSON", "JSONWriter" }, { "XML", "XMLReader" }, { "XML", "XMLWriter" }, { "YAML", "YAMLReader" }, { "YAML", "YAMLWriter" } };
	for (const char *const(&pair)[2] : classes) {
		for (const char *name : { "open", "open_buffer" }) {
			const MethodBind *method = ClassDB::get_method(pair[1], name);
			if (method == nullptr) {
				continue; // YAML is a module and may be disabled.
			}
			const PropertyInfo last = method->get_argument_info(method->get_argument_count() - 1);
#ifdef DEBUG_ENABLED
			// I can check the name only in debug builds: MethodBind stores argument names only there.
			CHECK(last.name == "format");
#endif // DEBUG_ENABLED
			CHECK(last.type == Variant::OBJECT);
			CHECK(last.class_name == StringName(pair[0]));
		}
	}
}

TEST_CASE("[SerializerOptions][Format] The text options of a format instance reach the writers") {
	Ref<CSV> csv;
	csv.instantiate();
	CHECK(csv->get_delimiter() == ",");
	CHECK(csv->has_headers());
	csv->set_delimiter(";");
	Ref<SerializerOptions> options;
	options.instantiate();
	CHECK(options->get_property_filter().is_empty());
	CHECK(options->get_filter_mode() == SerializerOptions::FILTER_INCLUDE_ONLY);
	CHECK(options->get_nested_mode() == SerializerOptions::NESTED_DEFAULT);
	Array rows;
	rows.push_back(Dictionary{ { "a", 1 }, { "b", 2 } });
	CHECK(CSV::stringify(rows, options, csv).begins_with("a;b"));
	csv->apply_path_defaults("x.tsv");
	CHECK(csv->get_delimiter() == ";"); // Only a default comma becomes a tab.
	Ref<CSV> tsv;
	tsv.instantiate();
	tsv->apply_path_defaults("x.tsv");
	CHECK(tsv->get_delimiter() == "\t");
	Ref<JSON> json;
	json.instantiate();
	CHECK(json->get_indent() == "  ");
	CHECK_FALSE(json->is_root_key());
	Ref<INI> ini;
	ini.instantiate();
	CHECK(ini->get_value_style() == INI::VALUE_SYNTAX_GODOT_VARIANT);
	CHECK(ini->get_list_separator() == ".");
}

} // namespace TestPropertyFilter
