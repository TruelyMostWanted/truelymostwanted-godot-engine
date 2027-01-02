/**************************************************************************/
/*  test_json_module.h                                                    */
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

#pragma once

#include "../json_deserializer.h"
#include "../json_edit.h"
#include "../json_formatter.h"
#include "../json_options.h"
#include "../json_reader.h"
#include "../json_serializer.h"
#include "../json_writer.h"

#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/variant/typed_dictionary.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/core/io/test_data_time_item.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestJSONModule {

class JsonTestItem : public Resource {
	GDCLASS(JsonTestItem, Resource);

	String item_name;
	int price = 1;
	double weight = 0.5;
	int rarity = 0;
	Color tint = Color(1, 0, 0, 1);
	Ref<JsonTestItem> child;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &JsonTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &JsonTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &JsonTestItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &JsonTestItem::get_price);
		ClassDB::bind_method(D_METHOD("set_weight", "value"), &JsonTestItem::set_weight);
		ClassDB::bind_method(D_METHOD("get_weight"), &JsonTestItem::get_weight);
		ClassDB::bind_method(D_METHOD("set_rarity", "value"), &JsonTestItem::set_rarity);
		ClassDB::bind_method(D_METHOD("get_rarity"), &JsonTestItem::get_rarity);
		ClassDB::bind_method(D_METHOD("set_tint", "value"), &JsonTestItem::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &JsonTestItem::get_tint);
		ClassDB::bind_method(D_METHOD("set_child", "value"), &JsonTestItem::set_child);
		ClassDB::bind_method(D_METHOD("get_child"), &JsonTestItem::get_child);
		ClassDB::bind_method(D_METHOD("set_tags", "value"), &JsonTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &JsonTestItem::get_tags);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight"), "set_weight", "get_weight");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rarity", PROPERTY_HINT_ENUM, "Common,Rare,Epic"), "set_rarity", "get_rarity");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "child", PROPERTY_HINT_RESOURCE_TYPE, "JsonTestItem"), "set_child", "get_child");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_price(int p_value) { price = p_value; }
	int get_price() const { return price; }
	void set_weight(double p_value) { weight = p_value; }
	double get_weight() const { return weight; }
	void set_rarity(int p_value) { rarity = p_value; }
	int get_rarity() const { return rarity; }
	void set_tint(const Color &p_value) { tint = p_value; }
	Color get_tint() const { return tint; }
	void set_child(const Ref<JsonTestItem> &p_value) { child = p_value; }
	Ref<JsonTestItem> get_child() const { return child; }
	void set_tags(const PackedStringArray &p_value) { tags = p_value; }
	PackedStringArray get_tags() const { return tags; }
};

class JsonTestNode : public Node {
	GDCLASS(JsonTestNode, Node);

	int price = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_price", "value"), &JsonTestNode::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &JsonTestNode::get_price);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
	}

public:
	static inline int alive = 0;

	void set_price(int p_value) { price = p_value; }
	int get_price() const { return price; }

	JsonTestNode() { alive++; }
	~JsonTestNode() { alive--; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(JsonTestItem);
		GDREGISTER_CLASS(JsonTestNode);
		registered = true;
	}
}

static Ref<JsonTestItem> make_item(const String &p_name, int p_price, int p_rarity) {
	Ref<JsonTestItem> item;
	item.instantiate();
	item->set_item_name(p_name);
	item->set_price(p_price);
	item->set_rarity(p_rarity);
	return item;
}

static String read_file(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

static void write_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

static Ref<JSONOptions> named(const String &p_name) {
	Ref<JSONOptions> options;
	options.instantiate();
	options->set_entry_name(p_name);
	return options;
}

TEST_CASE("[JSONReader] A number without point or exponent reads as int, others as float") {
	Ref<JSONReader> reader = JSONReader::open_text("[{\"a\": 3, \"b\": 3.0, \"c\": 1e2, \"d\": -7, \"e\": true, \"f\": null, \"g\": \"x\"}]");
	REQUIRE(reader->get_result()->is_ok());
	const Dictionary record = reader->read_record();
	CHECK(record["a"].get_type() == Variant::INT);
	CHECK(int(record["a"]) == 3);
	CHECK(record["b"].get_type() == Variant::FLOAT);
	CHECK(record["c"].get_type() == Variant::FLOAT);
	CHECK(int(record["d"]) == -7);
	CHECK(bool(record["e"]));
	CHECK(record["f"].get_type() == Variant::NIL);
	CHECK(String(record["g"]) == "x");
}

TEST_CASE("[JSONReader] Records stream and the end is known after the last record") {
	Ref<JSONReader> reader = JSONReader::open_text("[{\"id\": 1},\r\n{\"id\": 2},\n{\"id\": 3}]");
	int count = 0;
	while (!reader->is_eof()) {
		const Dictionary record = reader->read_record();
		count++;
		CHECK(int(record["id"]) == count);
	}
	CHECK(count == 3);
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());

	Ref<JSONReader> empty = JSONReader::open_text("[ ]");
	CHECK(empty->is_eof());
	CHECK(empty->get_result()->is_ok());
}

TEST_CASE("[JSONReader] A byte order mark is accepted and escapes are decoded") {
	const String text = String::utf8("\xEF\xBB\xBF[\"a\\u00e4\\n\\ud83d\\ude00\"]");
	Ref<JSONReader> reader = JSONReader::open_text(text);
	const String value = reader->read_record();
	CHECK(value == String::utf8("a\xC3\xA4\n\xF0\x9F\x98\x80"));
}

TEST_CASE("[JSONReader] Comments and trailing commas are refused with line and column") {
	Ref<JSONReader> comment = JSONReader::open_text("[\n  {\"a\": 1}, // note\n  {\"a\": 2}\n]");
	comment->read_record();
	CHECK(comment->is_eof());
	Ref<DataResult> result = comment->get_result();
	CHECK(result->get_error() == ERR_PARSE_ERROR);
	CHECK(result->get_error_line() == 2);
	CHECK(result->get_error_column() > 0);
	CHECK(result->get_value().get_type() == Variant::NIL);
	CHECK(comment->read_record().get_type() == Variant::NIL);

	Ref<JSONReader> block = JSONReader::open_text("/* x */ [1]");
	CHECK(block->get_result()->get_error() == ERR_PARSE_ERROR);

	Ref<JSONReader> trailing = JSONReader::open_text("[1, 2,]");
	trailing->read_records(10);
	CHECK(trailing->get_result()->get_error() == ERR_PARSE_ERROR);

	Ref<JSONReader> object_trailing = JSONReader::open_text("{\"a\": 1,}");
	object_trailing->read_record();
	CHECK(object_trailing->get_result()->get_error() == ERR_PARSE_ERROR);
}

TEST_CASE("[JSONReader] A named entry is read exactly or the open fails") {
	const String text = "{ \"other\": [9], \"items\": [{\"id\": 1}, {\"id\": 2}] }";
	Ref<JSONReader> reader = JSONReader::open_text(text, named("items"));
	REQUIRE(reader->get_result()->is_ok());
	CHECK(reader->read_records(10).size() == 2);

	Ref<JSONReader> missing = JSONReader::open_text(text, named("things"));
	CHECK(missing->get_result()->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(missing->is_eof());

	Ref<JSONReader> list_with_name = JSONReader::open_text("[1, 2]", named("items"));
	CHECK(list_with_name->get_result()->get_error() == ERR_DOES_NOT_EXIST);
}

TEST_CASE("[JSONReader] A top object is one record, an integer outside int64 reads as float with a warning") {
	Ref<JSONReader> reader = JSONReader::open_text("{\"big\": 123456789012345678901234567890, \"ok\": 9223372036854775807, \"twice\": 1, \"twice\": 2}");
	const Dictionary record = reader->read_record();
	CHECK(reader->is_eof());
	CHECK(record["big"].get_type() == Variant::FLOAT);
	CHECK(int64_t(record["ok"]) == INT64_MAX);
	CHECK(int(record["twice"]) == 2);
	CHECK(reader->get_result()->get_warnings().size() == 2);
}

TEST_CASE("[JSONReader] A missing file gives an error result and no record") {
	ERR_PRINT_OFF;
	Ref<JSONReader> reader = JSONReader::open("user://does_not_exist_841.json");
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(reader->get_result()->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
}

TEST_CASE("[JSONWriter] Text follows the line break rule") {
	Ref<JSONWriter> writer = JSONWriter::open_text(named("items"));
	Dictionary a;
	a["id"] = "kills";
	a["value"] = 3;
	Dictionary b;
	b["id"] = "deaths";
	b["value"] = 1;
	writer->write_record(a);
	writer->write_record(b);
	REQUIRE(writer->close() == OK);
	CHECK(writer->get_text() == "{\n\t\"items\": [\n\t\t{ \"id\": \"kills\", \"value\": 3 },\n\t\t{ \"id\": \"deaths\", \"value\": 1 }\n\t]\n}\n");

	Ref<JSONOptions> compact;
	compact.instantiate();
	compact->set_indent("");
	Ref<JSONWriter> one_line = JSONWriter::open_text(compact);
	one_line->write_record(a);
	one_line->close();
	CHECK(one_line->get_text() == "[{\"id\":\"kills\",\"value\":3}]\n");

	Ref<JSONWriter> nested = JSONWriter::open_text();
	Dictionary c;
	c["tags"] = Array({ "melee", "metal" });
	Dictionary inner;
	inner["x"] = 1;
	inner["y"] = 3;
	c["pos"] = inner;
	nested->write_record(c);
	nested->close();
	CHECK(nested->get_text() == "[\n\t{\n\t\t\"tags\": [\"melee\", \"metal\"],\n\t\t\"pos\": { \"x\": 1, \"y\": 3 }\n\t}\n]\n");

	Ref<JSONWriter> empty = JSONWriter::open_text();
	empty->close();
	CHECK(empty->get_text() == "[]\n");
}

TEST_CASE("[JSONWriter] A float keeps its point and an int stays an int") {
	Ref<JSONWriter> writer = JSONWriter::open_text();
	Array values;
	values.push_back(3);
	values.push_back(3.0);
	values.push_back(0.1);
	values.push_back("tab\there \"q\"");
	writer->write_document(values);
	writer->close();
	CHECK(writer->get_text() == "[3, 3.0, 0.1, \"tab\\there \\\"q\\\"\"]\n");
}

TEST_CASE("[JSONWriter] A named write replaces its entry in place and keeps the others") {
	const String path = TestUtils::get_temp_path("json_named_841.json");
	write_file(path, "{ \"before\": [1, 2], \"items\": [\"old\"], \"after\": { \"k\": \"v\" } }");
	{
		Ref<JSONWriter> writer = JSONWriter::open(path, named("items"));
		writer->write_record(5);
		REQUIRE(writer->close() == OK);
	}
	Ref<JSONReader> reader = JSONReader::open(path, named("items"));
	CHECK(int(reader->read_record()) == 5);
	CHECK(read_file(path).find("\"before\": [1, 2]") != -1);
	CHECK(read_file(path).find("\"after\": { \"k\": \"v\" }") != -1);
	CHECK(read_file(path).find("old") == -1);
	CHECK(read_file(path).find("\"before\"") < read_file(path).find("\"items\""));
	CHECK(read_file(path).find("\"items\"") < read_file(path).find("\"after\""));
	reader->close();

	{
		Ref<JSONWriter> writer = JSONWriter::open(path, named("added"));
		writer->write_record(Dictionary());
		REQUIRE(writer->close() == OK);
	}
	const String text = read_file(path);
	CHECK(text.find("\"items\"") != -1);
	CHECK(text.find("\"added\": [") > text.find("\"after\""));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[JSONWriter] An entry is added to the last copy that a failed move left") {
	const String path = TestUtils::get_temp_path("json_last_copy.json");
	write_file(path + ".tmp", "{ \"a\": [1], \"b\": [2] }");
	Ref<JSONWriter> writer = JSONWriter::open(path, named("a"));
	writer->write_record(3);
	CHECK(writer->close() == OK);
	for (const KeyValue<String, int> &kv : HashMap<String, int>{ { "a", 3 }, { "b", 2 } }) {
		Ref<JSONReader> reader = JSONReader::open(path, named(kv.key));
		CHECK(int(reader->read_record()) == kv.value);
		reader->close();
	}
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[JSONWriter] An invalid old file or a writer without close leaves the old file untouched") {
	const String path = TestUtils::get_temp_path("json_keep_841.json");
	write_file(path, "[1, 2, 3]");
	{
		Ref<JSONWriter> writer = JSONWriter::open(path, named("items"));
		ERR_PRINT_OFF;
		CHECK(writer->get_error() == ERR_INVALID_DATA);
		CHECK(writer->close() == ERR_INVALID_DATA);
		ERR_PRINT_ON;
	}
	CHECK(read_file(path) == "[1, 2, 3]");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	{
		Ref<JSONWriter> writer = JSONWriter::open(path);
		writer->write_record(9);
	}
	CHECK(read_file(path) == "[1, 2, 3]");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[JSONSerializer] A typed array of objects round-trips without a type marker") {
	register_test_classes();
	TypedArray<JsonTestItem> items;
	Ref<JsonTestItem> sword = make_item("sword", 120, 2);
	sword->set_tint(Color(0, 1, 0, 1));
	sword->set_weight(2.5);
	Ref<JsonTestItem> inner = make_item("gem", 5, 1);
	sword->set_child(inner);
	PackedStringArray tags;
	tags.push_back("melee");
	sword->set_tags(tags);
	items.push_back(sword);
	items.push_back(make_item("bow", 80, 0));

	const String text = JSONSerializer::serialize(items);
	CHECK(text.find("$type") == -1);
	CHECK(text.find("\"item_name\": \"sword\"") != -1);

	TypedArray<JsonTestItem> back;
	REQUIRE(JSONDeserializer::deserialize_into(text, back) == OK);
	REQUIRE(back.size() == 2);
	Ref<JsonTestItem> first = back[0];
	CHECK(first->get_item_name() == "sword");
	CHECK(first->get_price() == 120);
	CHECK(first->get_rarity() == 2);
	CHECK(first->get_tint() == Color(0, 1, 0, 1));
	CHECK(first->get_weight() == 2.5);
	REQUIRE(first->get_child().is_valid());
	CHECK(first->get_child()->get_item_name() == "gem");
	CHECK(first->get_tags().size() == 1);
	Ref<JsonTestItem> second = back[1];
	CHECK(second->get_child().is_null());

	const String path = TestUtils::get_temp_path("json_items_841.json");
	REQUIRE(JSONSerializer::serialize_to_file(path, items) == OK);
	TypedArray<JsonTestItem> from_file;
	REQUIRE(JSONDeserializer::deserialize_from_file_into(path, from_file) == OK);
	CHECK(from_file.size() == 2);
	const Array plain = JSONDeserializer::deserialize_from_file(path);
	CHECK(plain.size() == 2);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[JSONSerializer] One object, a nested list and empty values") {
	register_test_classes();
	Ref<JsonTestItem> item = make_item("solo", 7, 1);
	const String text = JSONSerializer::serialize(item);
	CHECK(text.begins_with("{"));
	Ref<JsonTestItem> back = JSONDeserializer::deserialize(text, "JsonTestItem");
	REQUIRE(back.is_valid());
	CHECK(back->get_item_name() == "solo");
	CHECK(back->get_rarity() == 1);

	Dictionary document;
	document["list"] = Array({ Array({ 1, 2 }), Array(), Dictionary() });
	document["none"] = Variant();
	document["text"] = "";
	const String plain = JSONSerializer::serialize(document);
	const Dictionary read = JSONDeserializer::deserialize(plain);
	CHECK(read["list"].operator Array().size() == 3);
	CHECK(read.has("none"));
	CHECK(read["none"].get_type() == Variant::NIL);
	CHECK(String(read["text"]).is_empty());
	CHECK(int(read["list"].operator Array()[0].operator Array()[1]) == 2);
}

TEST_CASE("[JSONDeserializer] try_ forms report the place of an error") {
	register_test_classes();
	const Ref<DataResult> syntax = JSONDeserializer::try_deserialize("[\n{\"a\": 1},\n{\"a\": }\n]");
	CHECK_FALSE(syntax->is_ok());
	CHECK(syntax->get_error() == ERR_PARSE_ERROR);
	CHECK(syntax->get_error_line() == 3);
	CHECK(syntax->get_value().get_type() == Variant::NIL);

	ERR_PRINT_OFF;
	const Ref<DataResult> missing_file = JSONDeserializer::try_deserialize_from_file("user://nope_841.json");
	ERR_PRINT_ON;
	CHECK(missing_file->get_error() == ERR_FILE_NOT_FOUND);

	TypedArray<JsonTestItem> target;
	const Ref<DataResult> wrong_name = JSONDeserializer::try_deserialize_into("{\"a\": []}", target, named("items"));
	CHECK(wrong_name->get_error() == ERR_DOES_NOT_EXIST);

	const Ref<DataResult> good = JSONDeserializer::try_deserialize("[1, 2]");
	CHECK(good->is_ok());
	CHECK(good->get_value().operator Array().size() == 2);
}

TEST_CASE("[JSONFormatter] Pretty-print and minify keep number texts and key order") {
	const String source = "{\"b\":1.50,\"a\":[1e3,2],\"c\":{\"d\":[{\"e\":null}]}}";
	const String pretty = JSONFormatter::pretty_print(source);
	CHECK(pretty == "{\n\t\"b\": 1.50,\n\t\"a\": [1e3, 2],\n\t\"c\": {\n\t\t\"d\": [\n\t\t\t{ \"e\": null }\n\t\t]\n\t}\n}\n");
	CHECK(JSONFormatter::minify(pretty) == source);
	ERR_PRINT_OFF;
	CHECK(JSONFormatter::pretty_print("[1,").is_empty());
	ERR_PRINT_ON;
}

TEST_CASE("[JSONOptions] Defaults, indent rules and the mapping sub-resource") {
	Ref<JSONOptions> options;
	options.instantiate();
	CHECK(options->get_indent() == "\t");
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->get_mapping().is_valid());
	ERR_PRINT_OFF;
	options->set_indent("x");
	ERR_PRINT_ON;
	CHECK(options->get_indent() == "\t");
	options->set_indent("  ");
	CHECK(options->get_indent() == "  ");
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());

	Ref<JSONOptions> copy = JSONOptions::copy_for_request(options);
	CHECK(copy != options);
	CHECK(copy->get_indent() == "  ");
	CHECK(copy->get_mapping() != options->get_mapping());
	CHECK(JSONOptions::create_from_project_settings()->get_indent() == "\t");
}

TEST_CASE("[JSONSerializer] A layout file keeps the column key type and loads back") {
	Ref<DataLayoutColumn> id;
	id.instantiate();
	id->set_name("id");
	id->set_value_type(Variant::STRING);
	Ref<DataLayoutColumn> grid;
	grid.instantiate();
	grid->set_name("grid_size");
	grid->set_value_type(Variant::VECTOR2I);
	TypedArray<DataLayoutColumn> columns;
	columns.push_back(id);
	columns.push_back(grid);
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(columns);

	const String data_path = TestUtils::get_temp_path("json_layout_841.json");
	CHECK(JSONSerializer::get_layout_path(data_path).ends_with("json_layout_841_data_layout.json"));
	REQUIRE(JSONSerializer::save_layout(data_path, layout) == OK);
	const String text = read_file(JSONSerializer::get_layout_path(data_path));
	CHECK(text.find("\"type\": \"vector2i\"") != -1);
	CHECK(text.find("value_type") == -1);

	const Ref<DataResult> loaded = JSONDeserializer::try_load_layout(data_path);
	REQUIRE(loaded->is_ok());
	Ref<DataLayout> back = loaded->get_value();
	REQUIRE(back->get_columns().size() == 2);
	Ref<DataLayoutColumn> second = back->get_columns()[1];
	CHECK(second->get_value_type() == Variant::VECTOR2I);
	CHECK(String(second->get_name()) == "grid_size");

	// A layout file next to the data types plain values.
	write_file(data_path, "[{ \"id\": \"a\", \"grid_size\": { \"x\": 2, \"y\": 3 } }]");
	const Ref<DataResult> typed = JSONDeserializer::try_deserialize_from_file(data_path);
	REQUIRE(typed->is_ok());
	DirAccess::remove_file_or_error(data_path);
	DirAccess::remove_file_or_error(JSONSerializer::get_layout_path(data_path));

	const Ref<DataResult> none = JSONDeserializer::try_load_layout(data_path);
	CHECK(none->get_error() == ERR_FILE_NOT_FOUND);
}

// ---- Requests: the data job of LoadRequest (#2522) ----

static void next_frame() {
	if (SceneTree *tree = SceneTree::get_singleton()) {
		tree->emit_signal(SNAME("process_frame"));
	}
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends. Returns how many different values its progress had before 1.0.
static int wait_for_request(const Ref<LoadRequest> &p_request) {
	int steps = 0;
	float ratio = p_request->get_ratio();
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (p_request->is_running() && OS::get_singleton()->get_ticks_msec() - start < 60000) {
		next_frame();
		const float now = p_request->get_ratio();
		CHECK(now >= ratio);
		steps += now > ratio && now < 1.0f ? 1 : 0;
		ratio = now;
		OS::get_singleton()->delay_usec(100);
	}
	REQUIRE_FALSE(p_request->is_running());
	return steps;
}

// The steps of a build without threads; the worker again at the end.
struct NoWorker {
	NoWorker() { DataRequests::set_use_worker(false); }
	~NoWorker() {
#ifdef THREADS_ENABLED
		DataRequests::set_use_worker(true);
#endif
	}
};

static Array make_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		records.push_back(Dictionary{ { "id", i }, { "name", vformat("Item number %d with a longer name", i) }, { "tags", Array{ "melee", "metal" } } });
	}
	return records;
}

TEST_CASE("[JSONDeserializer] request_ reads a typed array and reports the result") {
	register_test_classes();
	SceneTree *tree = SceneTree::get_singleton();
	if (tree != nullptr) {
		MESSAGE("A SceneTree runs the slices on process_frame; covered by the test project.");
		return;
	}
	const String path = TestUtils::get_temp_path("json_request_841.json");
	TypedArray<JsonTestItem> items;
	items.push_back(make_item("a", 1, 0));
	items.push_back(make_item("b", 2, 1));
	REQUIRE(JSONSerializer::serialize_to_file(path, items) == OK);
	TypedArray<JsonTestItem> target;
	Ref<LoadRequest> request = JSONDeserializer::request_deserialize_from_file_into(path, target);
	REQUIRE(request.is_valid());
	wait_for_request(request); // Works without a SceneTree too, but never ends inside the call.
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	CHECK(target.size() == 2);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: 100,000 records keep their order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const String path = TestUtils::get_temp_path("json_request_large.json");
	const Array records = make_records(100000);
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, records);
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	CHECK(wait_for_request(save) > 1);
	CHECK(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = JSONDeserializer::request_deserialize_from_file_into(path, target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	CHECK(wait_for_request(load) > 1);
	CHECK(load->is_finished());
	CHECK(load->get_total_count() == 100000);
	CHECK(target == records);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: the values of the start are saved, objects build on both threads (REQ-23)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("json_request_objects.json");
	for (int mode = 0; mode < 3; mode++) {
		CAPTURE(mode); // 0: no threads, 1: worker, 2: also builds on the worker.
#ifndef THREADS_ENABLED
		if (mode > 0) {
			break;
		}
#endif
		DataRequests::set_use_worker(mode > 0);
		TypedArray<JsonTestItem> items;
		for (int i = 0; i < 2000; i++) {
			items.push_back(make_item(vformat("item %d", i), i, i % 3));
		}
		const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, items);
		Ref<JsonTestItem>(items[1999])->set_price(-1); // Too late for the file.
		items.clear();
		wait_for_request(save);
		CHECK(save->is_finished());
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));

		Ref<JSONOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		TypedArray<JsonTestItem> target;
		target.push_back(make_item("old", 0, 0));
		const Ref<LoadRequest> load = JSONDeserializer::request_deserialize_from_file_into(path, target, options);
		CHECK(target.size() == 1); // Set in the last step.
		wait_for_request(load);
		CHECK(load->is_finished());
		REQUIRE(target.size() == 2000);
		bool in_order = true;
		for (int i = 0; i < 2000; i++) {
			const Ref<JsonTestItem> item = target[i];
			in_order = in_order && item.is_valid() && item->get_price() == i && item->get_rarity() == i % 3;
		}
		CHECK(in_order);
	}
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	DirAccess::remove_file_or_error(path);
}

// A converter that returns a dictionary the game keeps.
inline Dictionary shared_values;
inline Variant shared_to_values(const Variant &p_item) {
	return shared_values;
}
inline Variant shared_from_values(const Variant &p_values) {
	return Variant();
}

TEST_CASE("[SceneTree][JSON] Request: a dictionary of a converter is copied too (REQ-23)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("json_request_converter.json");
	DataMapper *mapper = DataMapper::get_singleton();
	REQUIRE(mapper->register_converter("JsonTestItem", callable_mp_static(&shared_to_values), callable_mp_static(&shared_from_values)) == OK);
	shared_values["price"] = 1;
	DataRequests::set_use_worker(false); // Nothing is written before the next frame.
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, make_item("shared", 0, 0));
	shared_values["price"] = 2; // Too late for the file.
	wait_for_request(save);
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	CHECK(mapper->unregister_converter("JsonTestItem"));
	shared_values = Dictionary(); // Freed before the engine ends.
	CHECK(save->is_finished());
	CHECK(read_file(path).contains("\"price\": 1"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: a named entry, one object and a dictionary of objects") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("json_request_named.json");
	write_file(path, "{ \"before\": [1, 2], \"items\": [\"old\"], \"after\": { \"k\": \"v\" } }");
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, Array{ 5, 6 }, named("items"));
	wait_for_request(save);
	CHECK(save->is_finished());
	CHECK(read_file(path).contains("\"before\": [1, 2]"));
	CHECK(read_file(path).contains("\"after\": { \"k\": \"v\" }"));
	TypedArray<int> numbers;
	wait_for_request(JSONDeserializer::request_deserialize_from_file_into(path, numbers, named("items")));
	REQUIRE(numbers.size() == 2);
	CHECK(int(numbers[1]) == 6);

	wait_for_request(JSONSerializer::request_serialize_to_file(path, make_item("solo", 7, 1)));
	Ref<JsonTestItem> item = make_item("old", 0, 0);
	const Ref<LoadRequest> load = JSONDeserializer::request_deserialize_from_file_into(path, item);
	wait_for_request(load);
	CHECK(load->is_finished());
	CHECK(item->get_item_name() == "solo");
	CHECK(item->get_price() == 7);

	write_file(path, "{ \"a\": { \"price\": 3 }, \"b\": { \"price\": 4 } }");
	TypedDictionary<String, JsonTestItem> by_name;
	wait_for_request(JSONDeserializer::request_deserialize_from_file_into(path, by_name));
	REQUIRE(by_name.size() == 2);
	CHECK(Ref<JsonTestItem>(by_name["b"])->get_price() == 4);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: cancel leaves the target and the old file as they were (REQ-18, REQ-20, REQ-43)") {
	register_test_classes();
	const NoWorker no_worker; // The first frame does a part of the work, for certain.
	const String path = TestUtils::get_temp_path("json_request_cancel.json");
	REQUIRE(JSONSerializer::serialize_to_file(path, make_records(20000)) == OK);
	const String old_text = read_file(path);

	Array list = { 7 };
	Ref<LoadRequest> request = JSONDeserializer::request_deserialize_from_file_into(path, list);
	request->set_frame_budget_msec(1);
	for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
		next_frame(); // Reading the first block may take the whole budget.
	}
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	request->cancel();
	next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(list == Array{ 7 });

	request = JSONSerializer::request_serialize_to_file(path, make_records(20000));
	request->set_frame_budget_msec(1);
	next_frame();
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	CHECK(FileAccess::exists(path + ".tmp"));
	request->cancel();
	next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(read_file(path) == old_text);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	write_file(path, "{ \"item_name\": \"new\", \"price\": 9 }");
	Dictionary dictionary = { { "k", 1 } };
	Ref<JsonTestItem> item = make_item("old", 1, 0);
	const Ref<LoadRequest> into_dictionary = JSONDeserializer::request_deserialize_from_file_into(path, dictionary);
	const Ref<LoadRequest> into_object = JSONDeserializer::request_deserialize_from_file_into(path, item);
	into_dictionary->cancel();
	into_object->cancel();
	next_frame();
	next_frame();
	CHECK(dictionary == Dictionary{ { "k", 1 } });
	CHECK(item->get_item_name() == "old");
	CHECK(item->get_price() == 1);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: a load that fails names the line and leaves the target as it was (REQ-19, REQ-28, REQ-36, REQ-43)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("json_request_broken.json");
	TypedArray<JsonTestItem> list;
	list.push_back(make_item("old", 1, 0));
	const auto load = [&](const Variant &p_target) {
		const Ref<LoadRequest> request = JSONDeserializer::request_deserialize_from_file_into(path, p_target);
		ERR_PRINT_OFF;
		wait_for_request(request);
		ERR_PRINT_ON;
		CHECK(request->get_state() == LoadRequest::STATE_FAILED);
		REQUIRE(request->get_result().is_valid());
		return request->get_result();
	};

	write_file(path, "[\n{ \"price\": 1 },\n{ \"price\": }\n]");
	Ref<DataResult> result = load(list);
	CHECK(result->get_error() == ERR_PARSE_ERROR);
	CHECK(result->get_error_line() == 3);

	// A value that does not fit, behind a record of three lines.
	write_file(path, "[\n{\n\"price\": 1\n},\n{ \"price\": \"many\" },\n{ \"price\": 3 }\n]");
	result = load(list);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_line() == 5);
	CHECK(result->get_error_variable() == "price");
	result = JSONDeserializer::try_deserialize_from_file_into(path, list);
	CHECK(result->get_error_line() == 5);

	// The file holds a list, the target is one object.
	Ref<JsonTestItem> item = make_item("old", 1, 0);
	CHECK(load(item)->get_error_message().contains("holds a list"));
	CHECK(JSONDeserializer::try_deserialize_from_file_into(path, item)->get_error_message().contains("holds a list"));
	CHECK(JSONDeserializer::try_deserialize_from_file(path, "JsonTestItem")->get_error_message().contains("holds a list"));

	// The name fits and the price does not: the name goes back.
	write_file(path, "{ \"item_name\": \"new\", \"price\": \"many\" }");
	result = load(item);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_line() == 1);
	CHECK(result->get_error_variable() == "price");
	CHECK(item->get_item_name() == "old");
	CHECK(item->get_price() == 1);
	CHECK(load(list)->get_error() == ERR_INVALID_DATA); // One object, no list.
	TypedDictionary<String, int> dictionary;
	dictionary["k"] = 1;
	CHECK(load(dictionary)->get_error() == ERR_INVALID_DATA);
	CHECK(dictionary.size() == 1);
	CHECK(dictionary.has("k"));

	DirAccess::remove_file_or_error(path);
	CHECK(load(list)->get_error() == ERR_FILE_NOT_FOUND);
	REQUIRE(list.size() == 1);
	CHECK(Ref<JsonTestItem>(list[0])->get_item_name() == "old");
}

TEST_CASE("[SceneTree][JSON] Request: the nodes of a typed dictionary are freed when the load fails or is canceled") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("json_request_nodes.json");
	TypedDictionary<String, JsonTestNode> by_name;

	write_file(path, "{ \"a\": { \"price\": 1 }, \"b\": { \"price\": 2 }, \"c\": { \"price\": \"many\" } }");
	const Ref<LoadRequest> failed = JSONDeserializer::request_deserialize_from_file_into(path, by_name);
	ERR_PRINT_OFF;
	wait_for_request(failed);
	ERR_PRINT_ON;
	CHECK(failed->get_state() == LoadRequest::STATE_FAILED);
	REQUIRE(failed->get_result().is_valid());
	CHECK(failed->get_result()->get_error_line() == 1);
	CHECK(failed->get_result()->get_error_variable() == "[c].price");
	CHECK(by_name.is_empty());
	CHECK(JsonTestNode::alive == 0);

	// A load that ends well keeps its nodes, in the order of the file.
	write_file(path, "{ \"b\": { \"price\": 1 }, \"a\": { \"price\": 2 } }");
	const Ref<LoadRequest> done = JSONDeserializer::request_deserialize_from_file_into(path, by_name);
	wait_for_request(done);
	CHECK(done->is_finished());
	CHECK(JsonTestNode::alive == 2);
	REQUIRE(by_name.size() == 2);
	CHECK(by_name.keys() == Array{ "b", "a" });
	for (const Variant &value : by_name.values()) {
		JsonTestNode *node = Object::cast_to<JsonTestNode>(value);
		REQUIRE(node != nullptr);
		CHECK(node->get_price() > 0);
		memdelete(node);
	}
	by_name.clear();

	const NoWorker no_worker; // The cancel comes in the middle of the build, for certain.
	Dictionary entries;
	for (int i = 0; i < 20000; i++) {
		entries[vformat("node_%d", i)] = Dictionary{ { "price", i } };
	}
	REQUIRE(JSONSerializer::serialize_to_file(path, entries) == OK);
	const Ref<LoadRequest> canceled = JSONDeserializer::request_deserialize_from_file_into(path, by_name);
	canceled->set_frame_budget_msec(1);
	for (int frame = 0; frame < 100 && JsonTestNode::alive == 0; frame++) {
		next_frame(); // Reading the file may take the whole budget.
	}
	CHECK(canceled->is_running());
	CHECK(JsonTestNode::alive > 0);
	canceled->cancel();
	next_frame();
	CHECK(canceled->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(by_name.is_empty());
	CHECK(JsonTestNode::alive == 0);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: a save that fails halfway leaves the old file and says why (REQ-21)") {
	const String path = TestUtils::get_temp_path("json_request_failed_save.json");
	write_file(path, "[1, 2, 3]");
	Array deep;
	for (int i = 0; i < 520; i++) {
		deep = Array{ Variant(deep) };
	}
	Array records = make_records(10);
	records.push_back(deep);
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, records);
	ERR_PRINT_OFF;
	wait_for_request(save);
	ERR_PRINT_ON;
	CHECK(save->get_state() == LoadRequest::STATE_FAILED);
	REQUIRE(save->get_result().is_valid());
	CHECK(save->get_result()->get_error() == ERR_INVALID_DATA);
	CHECK(save->get_result()->get_error_message().contains("nested deeper"));
	CHECK(read_file(path) == "[1, 2, 3]");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: a save keeps values nested deeper than 100 levels (REQ-23)") {
	const String path = TestUtils::get_temp_path("json_request_deep.json");
	Variant deep = "end";
	for (int i = 0; i < 300; i++) {
		deep = i % 2 == 0 ? Variant(Array{ deep }) : Variant(Dictionary{ { "a", deep } });
	}
	const Array records = { deep };
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, records);
	wait_for_request(save);
	CHECK(save->is_finished());
	CHECK(read_file(path).strip_edges() == JSONSerializer::serialize(records).strip_edges());
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSON] Request: a direct save of the same file is busy (REQ-48)") {
	const String path = TestUtils::get_temp_path("json_request_busy.json");
	const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, Array{ 1, 2 });
	ERR_PRINT_OFF;
	CHECK(JSONSerializer::serialize_to_file(path, Array{ 3 }) == ERR_BUSY);
	ERR_PRINT_ON;
	CHECK(JSONSerializer::try_serialize_to_file(path, Array{ 3 })->get_error() == ERR_BUSY);
	CHECK(JSONWriter::open(path)->write_record(3) == ERR_BUSY);
	wait_for_request(save);
	CHECK(save->is_finished());
	CHECK(read_file(path) == "[\n\t1,\n\t2\n]\n");
	CHECK(JSONSerializer::serialize_to_file(path, Array{ 3 }) == OK);
	CHECK(read_file(path) == "[\n\t3\n]\n");
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][JSONEdit] The check marks the error line") {
	// A CodeEdit needs its theme from the tree before it draws a line color.
	JSONEdit *edit = memnew(JSONEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_text("[\n1,\n}\n]");
	edit->check();
	CHECK(edit->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(edit->get_result()->get_error_line() == 3);
	CHECK(edit->get_line_background_color(2).a > 0);
	// The mark moves with its line: the next check leaves no old mark behind.
	edit->insert_line_at(0, "");
	CHECK(edit->get_line_background_color(3).a > 0);
	edit->remove_text(3, 0, 4, 0);
	edit->check();
	CHECK_FALSE(edit->get_result()->is_ok());
	int marks = 0;
	for (int i = 0; i < edit->get_line_count(); i++) {
		marks += edit->get_line_background_color(i).a > 0 ? 1 : 0;
	}
	CHECK(marks == 1);
	edit->set_text("[\n1,\n}\n]");
	edit->check();
	// Valid text set from code: the old mark goes at once and the next check is clean.
	edit->set_text("[\n1,\n2\n]");
	CHECK(edit->get_line_background_color(2) == Color(0, 0, 0, 0));
	edit->check();
	CHECK(edit->get_result()->is_ok());
	CHECK(edit->get_result()->get_error_line() == 0);
	CHECK(edit->get_line_background_color(2) == Color(0, 0, 0, 0));
	memdelete(edit);
}

// ---- The reader paths that take a whole string or number from the chunk (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[JSONReader] Records across the 64 KiB chunk border read as written") {
	const String path = TestUtils::get_temp_path("test_json_chunk.json");
	// Every offset moves strings and numbers over the border.
	for (int offset = 0; offset < 48; offset++) {
		String text = "[" + String(" ").repeat(offset);
		Array expected;
		for (int i = 0; i < 600; i++) {
			text += vformat("%s{\"id\":%d,\"name\":\"Item %d\",\"price\":%d.25,\"on\":true,\"note\":\"a\\tb \\\"q\\\" %s\",\"neg\":-%d,\"big\":123456789012345678901234,\"exp\":1.5e3,\"none\":null}\n", i == 0 ? "" : ",", i, i, i, String::chr(0xE4), i);
			Dictionary record;
			record["id"] = i;
			record["name"] = vformat("Item %d", i);
			record["price"] = i + 0.25;
			record["on"] = true;
			record["note"] = vformat("a\tb \"q\" %s", String::chr(0xE4));
			record["neg"] = -i;
			record["big"] = 123456789012345678901234.0;
			record["exp"] = 1500.0;
			record["none"] = Variant();
			expected.push_back(record);
		}
		text += "]";
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<JSONReader> reader = JSONReader::open(path);
		const Array records = reader->read_records(1000);
		REQUIRE(records.size() == 600);
		CHECK(records == expected);
		CHECK(reader->get_result()->is_ok());
		CHECK(reader->get_result()->get_warnings().size() == 1); // The integer outside int64, once.
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[JSONReader] An error behind the 64 KiB chunk border keeps its line and column") {
	const String path = TestUtils::get_temp_path("test_json_chunk_error.json");
	for (int offset = 0; offset < 8; offset++) {
		String text = "[\n";
		int lines = 2;
		for (int i = 0; i < 2000; i++) {
			text += vformat("{\"id\":%d,\"name\":\"Item %d\"},\n", i, i);
			lines++;
		}
		const String bad = String(" ").repeat(offset) + "{\"ae\":\"" + String::chr(0xE4) + "\",\"x\":@}";
		text += bad;
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<JSONReader> reader = JSONReader::open(path);
		reader->read_records(5000);
		const Ref<DataResult> result = reader->get_result();
		CHECK(result->get_error() == ERR_PARSE_ERROR);
		CHECK(result->get_error_line() == lines);
		CHECK(result->get_error_column() == bad.find("@") + 1); // Characters, not bytes.
		CHECK(result->get_error_message() == "Unexpected character, expected a value.");
		CHECK(result->get_error_variable() == "x");
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[JSONReader] Numbers, strings with escapes, repeated keys and the errors of odd ones") {
	Ref<JSONReader> reader = JSONReader::open_text("[{\"a\":-0,\"b\":0,\"c\":1e2,\"d\":1E-2,\"e\":0.1,\"f\":-12.5e+1,\"g\":123456789012345678,\"h\":\"\\u00e4\\n\\/\",\"a\":7}]");
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	const Dictionary r = records[0];
	CHECK(r["a"] == Variant(7)); // The last one wins, with a warning.
	CHECK(r["b"] == Variant(0));
	CHECK(r["c"] == Variant(100.0));
	CHECK(r["d"] == Variant(0.01));
	CHECK(r["e"] == Variant(0.1));
	CHECK(r["f"] == Variant(-125.0));
	CHECK(r["g"] == Variant(int64_t(123456789012345678)));
	CHECK(r["h"] == String::chr(0xE4) + "\n/");
	CHECK(reader->get_result()->get_warnings().size() == 1);

	const char *bad[] = { "[01]", "[-]", "[1.]", "[1e]", "[\"a\nb\"]", "[\"\\q\"]", "[trxe]", "[{\"a\":1,}]" };
	for (const char *text : bad) {
		Ref<JSONReader> broken = JSONReader::open_text(text);
		broken->read_records(2);
		CHECK_MESSAGE(broken->get_result()->get_error() == ERR_PARSE_ERROR, text);
	}
	Ref<JSONReader> leading = JSONReader::open_text("[01]");
	leading->read_records(2);
	CHECK(leading->get_result()->get_error_message() == "A number cannot have a leading zero.");
	CHECK(leading->get_result()->get_error_column() == 3);
}

TEST_CASE("[JSONReader] Invalid UTF-8 in a string reads like Godot reads it") {
	const String path = TestUtils::get_temp_path("test_json_utf8.json");
	const char bytes[] = "[{\"v\":\"x\xFF\xC3y\",\"w\":\"calf\xC3\xA9\"}]";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<JSONReader> reader = JSONReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("x\xFF\xC3y"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[JSONReader] The entries of a record keep the first place and the last value of a key") {
	Ref<JSONReader> reader = JSONReader::open_text("[{\"a\":1,\"b\":null,\"a\":2,\"c\":[1,{\"d\":2}],\"b\":\"x\"},5,{\"b\":3}]");
	LocalVector<JSONReader::RowEntry> entries;
	Variant other;
	REQUIRE(reader->read_row_entries(entries, other) == 1);
	REQUIRE(entries.size() == 3);
	CHECK(*entries[0].name == StringName("a"));
	CHECK(entries[0].value == Variant(2));
	CHECK(*entries[1].name == StringName("b"));
	CHECK(entries[1].value == "x");
	CHECK(*entries[2].name == StringName("c"));
	CHECK(Array(entries[2].value).size() == 2);
	CHECK(reader->get_result()->get_warnings().size() == 2);
	REQUIRE(reader->read_row_entries(entries, other) == 2);
	CHECK(other == Variant(5));
	REQUIRE(reader->read_row_entries(entries, other) == 1);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].value == Variant(3));
	CHECK(reader->read_row_entries(entries, other) == 0);
	CHECK(reader->get_result()->is_ok());
}

TEST_CASE("[JSONReader] A record with more keys than the key cache holds, and an error in a record, read as entries") {
	String text = "[{";
	for (int i = 0; i < 100; i++) {
		text += vformat("%s\"key%d\":%d", i == 0 ? "" : ",", i, i);
	}
	text += ",\"key99\":-1},{\"key0\":7,\"key99\":8}]";
	Ref<JSONReader> reader = JSONReader::open_text(text);
	LocalVector<JSONReader::RowEntry> entries;
	Variant other;
	REQUIRE(reader->read_row_entries(entries, other) == 1);
	REQUIRE(entries.size() == 100);
	CHECK(entries[99].value == Variant(-1));
	CHECK(*entries[99].name == StringName("key99"));
	REQUIRE(reader->read_row_entries(entries, other) == 1);
	REQUIRE(entries.size() == 2);
	CHECK(*entries[1].name == StringName("key99"));
	CHECK(entries[1].value == Variant(8));

	Ref<JSONReader> broken = JSONReader::open_text("[{\"a\":1},{\"a\":@}]");
	REQUIRE(broken->read_row_entries(entries, other) == 1);
	CHECK(broken->read_row_entries(entries, other) == 0);
	CHECK(broken->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(broken->get_result()->get_error_column() == 15);
	CHECK(broken->get_result()->get_error_variable() == "a");
}

TEST_CASE("[JSONWriter] A save that fails leaves the old file as it was") {
	TestFailedSaves::check_failed_writer("failed_save.json", Dictionary{ { "id", 1 }, { "name", "sword" } }, [](const String &p_path) {
		return JSONWriter::open(p_path);
	});
}

TEST_CASE("[JSONSerializer] A TimeSpan and a DateTime of an object round-trip as text") {
	const String text = JSONSerializer::serialize(DataTimeItem::create_records());
	CHECK(text.contains("\"wait\": \"-02:00:00\""));
	CHECK(text.contains("\"at\": \"2026-12-24T17:30:00Z\""));
	TypedArray<DataTimeItem> back;
	CHECK(JSONDeserializer::deserialize_into(text, back) == OK);
	CHECK(DataTimeItem::are_records(back));
}

// A converter that returns an object of another class.
inline Variant wrong_from_values(const Variant &p_values) {
	return Ref<RefCounted>(memnew(RefCounted));
}

TEST_CASE("[SceneTree][JSON] A converter of another class fails and leaves the target, also with as many values as before (REQ-19)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("wrong_class.json");
	DataMapper *mapper = DataMapper::get_singleton();
	REQUIRE(mapper->register_converter("JsonTestItem", callable_mp_static(&shared_to_values), callable_mp_static(&wrong_from_values)) == OK);
	const Ref<JsonTestItem> old = memnew(JsonTestItem);
	TypedArray<JsonTestItem> list;
	list.push_back(old);
	TypedDictionary<String, JsonTestItem> by_name;
	by_name["a"] = old;
	ERR_PRINT_OFF;
	TestFailedSaves::store_text(path, "[{\"price\": 1}]");
	CHECK(JSONDeserializer::try_deserialize_from_file_into(path, list)->get_error() == ERR_INVALID_DATA);
	Ref<LoadRequest> request = JSONDeserializer::request_deserialize_from_file_into(path, list);
	wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	TestFailedSaves::store_text(path, "{\"a\": {\"price\": 1}}");
	CHECK(JSONDeserializer::try_deserialize_from_file_into(path, by_name)->get_error() == ERR_INVALID_DATA);
	request = JSONDeserializer::request_deserialize_from_file_into(path, by_name);
	wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(mapper->unregister_converter("JsonTestItem"));
	REQUIRE(list.size() == 1);
	CHECK(list[0] == Variant(old));
	REQUIRE(by_name.size() == 1);
	CHECK(by_name["a"] == Variant(old));
	DirAccess::remove_absolute(path);
}

// The errors printed while it is alive.
struct ErrorCollector {
	Vector<String> errors;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ErrorCollector *>(p_self)->errors.push_back(String::utf8(p_message && *p_message ? p_message : p_error)); // The text a person reads, not the condition of ERR_FAIL_COND_MSG().
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorCollector() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[SceneTree][JSON] Request: the texts of an error in the Debugger (REQ-19, REQ-26)") {
	const String path = TestUtils::get_temp_path("json_request_texts.json");
	TestFailedSaves::store_text(path, "[\n{\"price\": 1}\n{\"price\": 2}]");
	DataRequests::set_use_worker(false); // The save below still runs when the direct one comes.
	Array target;
	Vector<String> errors;
	{
		const ErrorCollector console;
		const Ref<LoadRequest> load = JSONDeserializer::request_deserialize_from_file_into(path, target);
		load->set_frame_budget_msec(-5);
		wait_for_request(load);
		const Ref<LoadRequest> save = JSONSerializer::request_serialize_to_file(path, Array{ 1 });
		CHECK(JSONSerializer::try_serialize_to_file(path, Array{ 2 })->get_error_message() == vformat("Saving \"%s\" failed: a background save writes this file. Use request_serialize_to_file(), it waits.", path));
		wait_for_request(save);
		errors = console.errors;
	}
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	CHECK(errors.has("frame_budget_msec cannot be negative (-5)."));
	CHECK_MESSAGE(errors.has(vformat("Loading \"%s\" failed in line 3: expected a comma or a closing bracket. The target was not changed.", path)), String("\n").join(errors));
	DirAccess::remove_absolute(path);
}

} // namespace TestJSONModule
