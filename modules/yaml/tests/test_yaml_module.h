/**************************************************************************/
/*  test_yaml_module.h                                                    */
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

#include "../yaml_deserializer.h"
#include "../yaml_options.h"
#include "../yaml_reader.h"
#include "../yaml_records.h"
#include "../yaml_serializer.h"
#include "../yaml_writer.h"

#include "core/config/engine.h"
#include "core/io/data_layout.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#ifdef TOOLS_ENABLED
#include "../editor/yaml_tree_adapter.h"

#include "editor/data/file_data_tree_model.h"
#endif
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestYAMLModule {

class YamlTestItem : public Resource {
	GDCLASS(YamlTestItem, Resource);

	String item_name;
	int price = 1;
	double weight = 0.5;
	int rarity = 0;
	Color tint = Color(1, 0, 0, 1);
	Ref<YamlTestItem> child;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &YamlTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &YamlTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &YamlTestItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &YamlTestItem::get_price);
		ClassDB::bind_method(D_METHOD("set_weight", "value"), &YamlTestItem::set_weight);
		ClassDB::bind_method(D_METHOD("get_weight"), &YamlTestItem::get_weight);
		ClassDB::bind_method(D_METHOD("set_rarity", "value"), &YamlTestItem::set_rarity);
		ClassDB::bind_method(D_METHOD("get_rarity"), &YamlTestItem::get_rarity);
		ClassDB::bind_method(D_METHOD("set_tint", "value"), &YamlTestItem::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &YamlTestItem::get_tint);
		ClassDB::bind_method(D_METHOD("set_child", "value"), &YamlTestItem::set_child);
		ClassDB::bind_method(D_METHOD("get_child"), &YamlTestItem::get_child);
		ClassDB::bind_method(D_METHOD("set_tags", "value"), &YamlTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &YamlTestItem::get_tags);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight"), "set_weight", "get_weight");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rarity", PROPERTY_HINT_ENUM, "Common,Rare,Epic"), "set_rarity", "get_rarity");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "child", PROPERTY_HINT_RESOURCE_TYPE, "YamlTestItem"), "set_child", "get_child");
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
	void set_child(const Ref<YamlTestItem> &p_value) { child = p_value; }
	Ref<YamlTestItem> get_child() const { return child; }
	void set_tags(const PackedStringArray &p_value) { tags = p_value; }
	PackedStringArray get_tags() const { return tags; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(YamlTestItem);
		registered = true;
	}
}

static Ref<YamlTestItem> make_item(const String &p_name, int p_price, int p_rarity) {
	Ref<YamlTestItem> item;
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

static Ref<YAMLOptions> named(const String &p_name) {
	Ref<YAMLOptions> options;
	options.instantiate();
	options->set_entry_name(p_name);
	return options;
}

// The text a writer makes for one document or the given records.
static String write_records_text(const Array &p_records, const Ref<YAMLOptions> &p_options = Ref<YAMLOptions>()) {
	Ref<YAMLWriter> writer = YAMLWriter::open_text(p_options);
	writer->write_records(p_records);
	REQUIRE(writer->close() == OK);
	return writer->get_text();
}

TEST_CASE("[YAMLReader] Only true and false are booleans, only null, ~ and empty are null") {
	Ref<YAMLReader> reader = YAMLReader::open_text("a: true\nb: yes\nc: ~\nd: 0x1F\ne: +3\nf: 1_000\ng: 2001-12-14\nh: .inf\ni: 1e3\nj: null\nk: 7\nl: 3.5\nm: \"7\"\nn: True\no:\np: 12:30\nq: on\n");
	REQUIRE(reader->get_result()->is_ok());
	const Dictionary record = reader->read_record();
	CHECK(reader->is_eof());
	CHECK(record["a"].get_type() == Variant::BOOL);
	CHECK(bool(record["a"]));
	CHECK(record["b"].get_type() == Variant::STRING);
	CHECK(record["c"].get_type() == Variant::NIL);
	CHECK(record["d"].get_type() == Variant::INT);
	CHECK(int(record["d"]) == 31);
	CHECK(String(record["e"]) == "+3");
	CHECK(String(record["f"]) == "1_000");
	CHECK(String(record["g"]) == "2001-12-14");
	CHECK(record["h"].get_type() == Variant::FLOAT);
	CHECK(Math::is_inf(double(record["h"])));
	CHECK(record["i"].get_type() == Variant::FLOAT);
	CHECK(double(record["i"]) == 1000.0);
	CHECK(record["j"].get_type() == Variant::NIL);
	CHECK(record["k"].get_type() == Variant::INT);
	CHECK(record["l"].get_type() == Variant::FLOAT);
	CHECK(String(record["m"]) == "7");
	CHECK(String(record["n"]) == "True");
	CHECK(record["o"].get_type() == Variant::NIL);
	CHECK(String(record["p"]) == "12:30");
	CHECK(String(record["q"]) == "on");
}

TEST_CASE("[YAMLReader] Inline style, block texts, anchors, aliases and merge keys") {
	const String text = "base: &b\n  hp: 10\n  speed: 2\nunit:\n  <<: *b\n  hp: 20\nlist: [1, \"two\", {k: v}]\ninline: {a: 1, b: [x, y]}\ntext: |\n  line1\n  line2\nfolded: >\n  a\n  b\ncopy: *b\n";
	Ref<YAMLReader> reader = YAMLReader::open_text(text);
	REQUIRE(reader->get_result()->is_ok());
	const Dictionary record = reader->read_record();
	const Dictionary unit = record["unit"];
	CHECK(int(unit["hp"]) == 20); // Own keys win.
	CHECK(int(unit["speed"]) == 2);
	const Array list = record["list"];
	REQUIRE(list.size() == 3);
	CHECK(String(list[1]) == "two");
	CHECK(String(Dictionary(list[2])["k"]) == "v");
	CHECK(Array(Dictionary(record["inline"])["b"]).size() == 2);
	CHECK(String(record["text"]) == "line1\nline2\n");
	CHECK(String(record["folded"]) == "a b\n");
	const Dictionary copy = record["copy"];
	CHECK(int(copy["hp"]) == 10);
	// The alias is a copy, not the anchored value itself.
	Dictionary base = record["base"];
	base["hp"] = 99;
	CHECK(int(copy["hp"]) == 10);
	CHECK(reader->get_result()->get_warnings().is_empty());
}

TEST_CASE("[YAMLReader] A merge key takes a list of aliases, earlier aliases win") {
	Ref<YAMLReader> reader = YAMLReader::open_text("a: &a {x: 1, y: 1}\nb: &b {y: 2, z: 2}\nc:\n  <<: [*a, *b]\n  w: 0\n");
	const Dictionary record = reader->read_record();
	const Dictionary c = record["c"];
	CHECK(int(c["x"]) == 1);
	CHECK(int(c["y"]) == 1);
	CHECK(int(c["z"]) == 2);
	CHECK(int(c["w"]) == 0);

	Ref<YAMLReader> bad = YAMLReader::open_text("a:\n  <<: 5\n");
	CHECK(bad->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(bad->get_result()->get_error_line() == 2);
}

TEST_CASE("[YAMLReader] Tags are ignored with one warning per tag") {
	Ref<YAMLReader> reader = YAMLReader::open_text("a: !!str 5\nb: !Foo bar\nc: !Foo baz\n");
	REQUIRE(reader->get_result()->is_ok());
	const Dictionary record = reader->read_record();
	CHECK(int(record["a"]) == 5);
	CHECK(String(record["b"]) == "bar");
	CHECK(reader->get_result()->get_warnings().size() == 2);
}

TEST_CASE("[YAMLReader] The first document is read and the reader says so, read_documents gives all") {
	const String text = "- id: 1\n---\n- id: 2\n";
	Ref<YAMLReader> reader = YAMLReader::open_text(text);
	const Array records = reader->read_records(10);
	CHECK(records.size() == 1);
	CHECK(reader->is_eof());
	CHECK(reader->get_result()->get_warnings().size() == 1);

	Ref<YAMLReader> all = YAMLReader::open_text(text);
	const Array documents = all->read_documents();
	CHECK(documents.size() == 2);
	CHECK(all->is_eof());
	CHECK(all->get_result()->get_warnings().is_empty());
	CHECK(all->get_result()->is_ok());

	Ref<YAMLReader> late = YAMLReader::open_text(text);
	late->read_record();
	CHECK(late->read_documents().is_empty());
	CHECK(late->get_result()->get_error() == ERR_UNAVAILABLE);
}

TEST_CASE("[YAMLReader] A named entry is read exactly or the open fails, a top mapping is one record") {
	const String text = "title: x\nitems:\n  - id: 1\n  - id: 2\nother: [9]\n";
	Ref<YAMLReader> reader = YAMLReader::open_text(text, named("items"));
	REQUIRE(reader->get_result()->is_ok());
	CHECK(reader->read_records(10).size() == 2);

	Ref<YAMLReader> missing = YAMLReader::open_text(text, named("things"));
	CHECK(missing->get_result()->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(missing->is_eof());

	Ref<YAMLReader> list_with_name = YAMLReader::open_text("- 1\n- 2\n", named("items"));
	CHECK(list_with_name->get_result()->get_error() == ERR_DOES_NOT_EXIST);

	Ref<YAMLReader> single = YAMLReader::open_text(text);
	const Dictionary record = single->read_record();
	CHECK(single->is_eof());
	CHECK(String(record["title"]) == "x");
}

TEST_CASE("[YAMLReader] A byte order mark and CRLF are accepted, a key twice warns and the last wins") {
	Ref<YAMLReader> reader = YAMLReader::open_text(String::utf8("\xEF\xBB\xBF- a: 1\r\n  a: 2\r\n- a: 3\r\n"));
	REQUIRE(reader->get_result()->is_ok());
	const Array records = reader->read_records(10);
	REQUIRE(records.size() == 2);
	CHECK(int(Dictionary(records[0])["a"]) == 2);
	CHECK(reader->get_result()->get_warnings().size() == 1);
}

TEST_CASE("[YAMLReader] An integer outside int64 reads as float with a warning") {
	Ref<YAMLReader> reader = YAMLReader::open_text("big: 123456789012345678901234567890\nok: 9223372036854775807\n");
	const Dictionary record = reader->read_record();
	CHECK(record["big"].get_type() == Variant::FLOAT);
	CHECK(int64_t(record["ok"]) == INT64_MAX);
	CHECK(reader->get_result()->get_warnings().size() == 1);
}

TEST_CASE("[YAMLReader] Errors carry their line and column") {
	Ref<YAMLReader> indent = YAMLReader::open_text("a: 1\n b: 2\n");
	CHECK(indent->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(indent->get_result()->get_error_line() == 2);
	CHECK(indent->is_eof());
	CHECK(indent->read_record().get_type() == Variant::NIL);

	Ref<YAMLReader> complex_key = YAMLReader::open_text("? a\n: b\n");
	CHECK(complex_key->get_result()->get_error() == ERR_PARSE_ERROR);

	Ref<YAMLReader> alias = YAMLReader::open_text("a: *missing\n");
	CHECK(alias->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(alias->get_result()->get_error_line() == 1);

	ERR_PRINT_OFF;
	Ref<YAMLReader> missing_file = YAMLReader::open("user://does_not_exist_853.yaml");
	ERR_PRINT_ON;
	CHECK_FALSE(missing_file->is_open());
	CHECK(missing_file->get_result()->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(missing_file->read_record().get_type() == Variant::NIL);
}

TEST_CASE("[YAMLReader] Aliases that expand over 16 MiB fail with ERR_OUT_OF_MEMORY") {
	String text = "a: &a [\"" + String("x").repeat(1000) + "\"]\n";
	String previous = "a";
	for (const char *name : { "b", "c", "d", "e", "f" }) {
		String line = String(name) + ": &" + name + " [";
		for (int i = 0; i < 10; i++) {
			line += (i > 0 ? String(", *") : String("*")) + previous;
		}
		text += line + "]\n";
		previous = name;
	}
	Ref<YAMLReader> reader = YAMLReader::open_text(text);
	CHECK(reader->get_result()->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(reader->get_result()->get_error_line() > 1);
}

TEST_CASE("[YAMLWriter] Block style, two spaces, [] and {} for empty, null leaves the name out") {
	Dictionary first;
	first["id"] = "kills";
	first["value"] = 3;
	Dictionary second;
	second["id"] = "no";
	second["note"] = Variant();
	Array tag_list;
	tag_list.push_back("melee");
	tag_list.push_back("metal");
	second["tags"] = tag_list;
	second["empty"] = Array();
	second["none"] = Dictionary();
	second["text"] = "";
	second["float"] = 2.5;
	second["whole"] = 3.0;
	const String text = write_records_text(Array({ first, second }));
	CHECK(text == "- id: kills\n  value: 3\n- id: \"no\"\n  tags:\n    - melee\n    - metal\n  empty: []\n  none: {}\n  text: \"\"\n  float: 2.5\n  whole: 3.0\n");

	CHECK(write_records_text(Array()) == "[]\n");
	CHECK(write_records_text(Array({ Dictionary() })) == "- {}\n");
	CHECK(write_records_text(Array(), named("items")) == "items: []\n");
	CHECK(write_records_text(Array({ first }), named("items")) == "items:\n  - id: kills\n    value: 3\n");
}

TEST_CASE("[YAMLWriter] Text that would read back as something else is quoted, never a tag, anchor or document marker") {
	Dictionary record;
	record["a"] = "3";
	record["b"] = "true";
	record["c"] = "a: b";
	record["d"] = "x # y";
	record["e"] = "line\nbreak";
	record["f"] = "plain text";
	record["g"] = "2001-12-14";
	record["h"] = "yes";
	record["i"] = "-.inf";
	record["j"] = " lead";
	record["k"] = "null";
	record["l"] = "12:30";
	record["m"] = "- dash";
	const String text = write_records_text(Array({ record }));
	CHECK(text.contains("a: \"3\"\n"));
	CHECK(text.contains("b: \"true\"\n"));
	CHECK(text.contains("c: \"a: b\"\n"));
	CHECK(text.contains("d: \"x # y\"\n"));
	CHECK(text.contains("e: \"line\\nbreak\"\n"));
	CHECK(text.contains("f: plain text\n"));
	CHECK(text.contains("g: \"2001-12-14\"\n"));
	CHECK(text.contains("h: \"yes\"\n"));
	CHECK(text.contains("i: \"-.inf\"\n"));
	CHECK(text.contains("j: \" lead\"\n"));
	CHECK(text.contains("k: \"null\"\n"));
	CHECK(text.contains("l: \"12:30\"\n"));
	CHECK(text.contains("m: \"- dash\"\n"));
	CHECK_FALSE(text.contains("&"));
	CHECK_FALSE(text.contains("---"));
	CHECK_FALSE(text.contains("!!"));
	CHECK_FALSE(text.contains("|"));

	// What was written reads back as the same text.
	Ref<YAMLReader> reader = YAMLReader::open_text(text);
	const Dictionary back = Array(reader->read_records(10))[0];
	for (const Variant &key : record.keys()) {
		CHECK_MESSAGE(String(back[key]) == String(record[key]), String(key));
	}
}

TEST_CASE("[YAMLWriter] The quote style and the indent width are options") {
	Dictionary record;
	record["a"] = "3";
	record["b"] = "line\nbreak";
	record["c"] = Array({ 1, 2 });
	Ref<YAMLOptions> options;
	options.instantiate();
	options->set_quotes(YAMLOptions::QUOTE_STYLE_SINGLE);
	options->set_indent_width(4);
	const String text = write_records_text(Array({ record }), options);
	CHECK(text.contains("a: '3'\n"));
	CHECK(text.contains("b: \"line\\nbreak\"\n"));
	CHECK(text.contains("c:\n      - 1\n      - 2\n"));
}

TEST_CASE("[YAMLWriter] A named write replaces its entry in place and keeps the other entries with their comments") {
	const String path = TestUtils::get_temp_path("yaml_named_853.yaml");
	write_file(path, "# header\ntitle: Game # inline\n# the list\nitems:\n  - id: old\n# tail comment\nother:\n  a: 1\n");
	{
		Ref<YAMLWriter> writer = YAMLWriter::open(path, named("items"));
		Dictionary record;
		record["id"] = "new";
		writer->write_record(record);
		REQUIRE(writer->close() == OK);
	}
	CHECK(read_file(path) == "# header\ntitle: Game # inline\n# the list\nitems:\n  - id: new\n# tail comment\nother:\n  a: 1\n");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	{
		Ref<YAMLWriter> writer = YAMLWriter::open(path, named("added"));
		writer->write_record(Dictionary({ { "id", "x" } }));
		REQUIRE(writer->close() == OK);
	}
	const String text = read_file(path);
	CHECK(text.contains("# the list\nitems:\n  - id: new\n"));
	CHECK(text.ends_with("added:\n  - id: x\n"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[YAMLWriter] An old file that cannot be copied is refused and left untouched") {
	const String path = TestUtils::get_temp_path("yaml_keep_853.yaml");
	const char *old_files[] = { "- 1\n- 2\n", "a: 1\n---\nb: 2\n", "{a: 1}\n", "a: 1: 2\n", "items: &x\n  - a\n" };
	for (const char *old_text : old_files) {
		write_file(path, old_text);
		Ref<YAMLWriter> writer = YAMLWriter::open(path, named("items"));
		ERR_PRINT_OFF;
		CHECK_MESSAGE(writer->get_error() == ERR_INVALID_DATA, old_text);
		CHECK(writer->close() == ERR_INVALID_DATA);
		ERR_PRINT_ON;
		CHECK(read_file(path) == old_text);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}
	write_file(path, "- 1\n");
	{
		Ref<YAMLWriter> writer = YAMLWriter::open(path);
		writer->write_record(9);
	}
	CHECK(read_file(path) == "- 1\n");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[YAMLSerializer] A typed array of objects round-trips without a type marker") {
	register_test_classes();
	TypedArray<YamlTestItem> items;
	Ref<YamlTestItem> sword = make_item("sword", 120, 2);
	sword->set_tint(Color(0, 1, 0, 1));
	sword->set_weight(2.5);
	sword->set_child(make_item("gem", 5, 1));
	PackedStringArray tags;
	tags.push_back("melee");
	sword->set_tags(tags);
	items.push_back(sword);
	items.push_back(make_item("bow", 80, 0));

	const String text = YAMLSerializer::serialize(items);
	CHECK(text.find("$type") == -1);
	CHECK(text.contains("item_name: sword"));
	CHECK(text.contains("tint: \"#00ff00ff\""));
	CHECK_FALSE(text.contains("!"));

	TypedArray<YamlTestItem> back;
	REQUIRE(YAMLDeserializer::deserialize_into(text, back) == OK);
	REQUIRE(back.size() == 2);
	Ref<YamlTestItem> first = back[0];
	CHECK(first->get_item_name() == "sword");
	CHECK(first->get_price() == 120);
	CHECK(first->get_rarity() == 2);
	CHECK(first->get_tint() == Color(0, 1, 0, 1));
	CHECK(first->get_weight() == 2.5);
	REQUIRE(first->get_child().is_valid());
	CHECK(first->get_child()->get_item_name() == "gem");
	CHECK(first->get_tags().size() == 1);
	Ref<YamlTestItem> second = back[1];
	CHECK(second->get_child().is_null());

	const String path = TestUtils::get_temp_path("yaml_items_853.yaml");
	REQUIRE(YAMLSerializer::serialize_to_file(path, items) == OK);
	TypedArray<YamlTestItem> from_file;
	REQUIRE(YAMLDeserializer::deserialize_from_file_into(path, from_file) == OK);
	CHECK(from_file.size() == 2);
	const Array plain = YAMLDeserializer::deserialize_from_file(path);
	CHECK(plain.size() == 2);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[YAMLSerializer] One object, a nested list and empty values") {
	register_test_classes();
	Ref<YamlTestItem> item = make_item("solo", 7, 1);
	const String text = YAMLSerializer::serialize(item);
	CHECK(text.contains("item_name: solo\n"));
	CHECK_FALSE(text.begins_with("-"));
	Ref<YamlTestItem> back = YAMLDeserializer::deserialize(text, "YamlTestItem");
	REQUIRE(back.is_valid());
	CHECK(back->get_item_name() == "solo");
	CHECK(back->get_rarity() == 1);

	Dictionary document;
	document["list"] = Array({ Array({ 1, 2 }), Array(), Dictionary() });
	document["none"] = Variant();
	document["text"] = "";
	const String plain = YAMLSerializer::serialize(document);
	const Dictionary read = YAMLDeserializer::deserialize(plain);
	CHECK(Array(read["list"]).size() == 3);
	CHECK_FALSE(read.has("none")); // null leaves the name out.
	CHECK(String(read["text"]).is_empty());
	CHECK(int(Array(Array(read["list"])[0])[1]) == 2);
}

TEST_CASE("[YAMLDeserializer] try_ forms report the place of an error") {
	register_test_classes();
	const Ref<DataResult> syntax = YAMLDeserializer::try_deserialize("- a: 1\n- a: [2\n");
	CHECK_FALSE(syntax->is_ok());
	CHECK(syntax->get_error() == ERR_PARSE_ERROR);
	CHECK(syntax->get_error_line() > 0);
	CHECK(syntax->get_value().get_type() == Variant::NIL);

	ERR_PRINT_OFF;
	const Ref<DataResult> missing_file = YAMLDeserializer::try_deserialize_from_file("user://nope_853.yaml");
	ERR_PRINT_ON;
	CHECK(missing_file->get_error() == ERR_FILE_NOT_FOUND);

	TypedArray<YamlTestItem> target;
	const Ref<DataResult> wrong_name = YAMLDeserializer::try_deserialize_into("a: []\n", target, named("items"));
	CHECK(wrong_name->get_error() == ERR_DOES_NOT_EXIST);

	const Ref<DataResult> good = YAMLDeserializer::try_deserialize("- 1\n- 2\n");
	CHECK(good->is_ok());
	CHECK(Array(good->get_value()).size() == 2);

	// Only the first document is used.
	const Ref<DataResult> two = YAMLDeserializer::try_deserialize("- 1\n---\n- 2\n");
	CHECK(two->is_ok());
	CHECK(Array(two->get_value()).size() == 1);
	CHECK(two->get_warnings().size() == 1);
}

TEST_CASE("[YAMLOptions] Defaults, indent width rules and the mapping sub-resource") {
	Ref<YAMLOptions> options;
	options.instantiate();
	CHECK(options->get_indent_width() == 2);
	CHECK(options->get_quotes() == YAMLOptions::QUOTE_STYLE_DOUBLE);
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->get_mapping().is_valid());
	ERR_PRINT_OFF;
	options->set_indent_width(1);
	options->set_indent_width(9);
	ERR_PRINT_ON;
	CHECK(options->get_indent_width() == 2);
	options->set_indent_width(4);
	CHECK(options->get_indent_width() == 4);
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());

	Ref<YAMLOptions> copy = YAMLOptions::copy_for_request(options);
	CHECK(copy != options);
	CHECK(copy->get_indent_width() == 4);
	CHECK(copy->get_mapping() != options->get_mapping());
	CHECK(YAMLOptions::create_from_project_settings()->get_indent_width() == 2);
}

TEST_CASE("[YAMLSerializer] A layout file keeps the column key type and loads back") {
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

	const String data_path = TestUtils::get_temp_path("yaml_layout_853.yaml");
	CHECK(YAMLSerializer::get_layout_path(data_path).ends_with("yaml_layout_853_data_layout.yaml"));
	REQUIRE(YAMLSerializer::save_layout(data_path, layout) == OK);
	const String text = read_file(YAMLSerializer::get_layout_path(data_path));
	CHECK(text.contains("type: vector2i"));
	CHECK(text.find("value_type") == -1);

	const Ref<DataResult> loaded = YAMLDeserializer::try_load_layout(data_path);
	REQUIRE(loaded->is_ok());
	Ref<DataLayout> back = loaded->get_value();
	REQUIRE(back->get_columns().size() == 2);
	Ref<DataLayoutColumn> second = back->get_columns()[1];
	CHECK(second->get_value_type() == Variant::VECTOR2I);
	CHECK(String(second->get_name()) == "grid_size");

	// A layout file next to the data types plain values.
	write_file(data_path, "- id: a\n  grid_size:\n    x: 2\n    y: 3\n");
	const Ref<DataResult> typed = YAMLDeserializer::try_deserialize_from_file(data_path);
	REQUIRE(typed->is_ok());
	DirAccess::remove_file_or_error(data_path);
	DirAccess::remove_file_or_error(YAMLSerializer::get_layout_path(data_path));

	const Ref<DataResult> none = YAMLDeserializer::try_load_layout(data_path);
	CHECK(none->get_error() == ERR_FILE_NOT_FOUND);
}

TEST_CASE("[YAMLDeserializer] request_ reads a typed array and reports the result") {
	register_test_classes();
	SceneTree *tree = SceneTree::get_singleton();
	if (tree != nullptr) {
		MESSAGE("A SceneTree runs the slices on process_frame; covered by the test project.");
		return;
	}
	const String path = TestUtils::get_temp_path("yaml_request_853.yaml");
	TypedArray<YamlTestItem> items;
	items.push_back(make_item("a", 1, 0));
	items.push_back(make_item("b", 2, 1));
	REQUIRE(YAMLSerializer::serialize_to_file(path, items) == OK);
	TypedArray<YamlTestItem> target;
	Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, target);
	REQUIRE(request.is_valid());
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	CHECK(target.size() == 2);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[YAML] A .yaml file loads as a YAML resource with its text kept (#871)") {
	CHECK(ClassDB::can_instantiate("YAML"));
	CHECK(ClassDB::is_parent_class("YAML", "TextDataFile"));
	const String path = TestUtils::get_temp_path("yaml_resource_871.yaml");
	const String text = "# Units\nitems:\n  - name: knight\n    hp: 100\n";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	// The editor loader keeps the text, so saving keeps comments (ResourceFormatLoaderTextData).
	const bool was_editor = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	const Ref<YAML> yaml = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	Engine::get_singleton()->set_editor_hint(was_editor);
	REQUIRE(yaml.is_valid());
	CHECK(yaml->get_document_count() == 1);
	CHECK(yaml->get_text() == text);
	const Dictionary data = yaml->get_data();
	REQUIRE(data.has("items"));
	CHECK(int(Dictionary(Array(data["items"])[0])["hp"]) == 100);
	const Ref<Resource> copy = yaml->duplicate();
	CHECK(copy.is_valid());

	Ref<YAML> empty;
	empty.instantiate();
	CHECK(empty->parse("") == OK);
	CHECK(empty->get_data().get_type() == Variant::DICTIONARY);
	CHECK(empty->get_document_count() == 0);
	DirAccess::remove_file_or_error(path);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[YAML][DataTreeAdapter] A value edit replaces only the value; comments and flow lists stay") {
	const String text = "# Units\nstats:\n  knight:\n    hp: 100 # health\n    tags: [a, b]\n  archer:\n    hp: 80\n\n# end\n";
	Ref<YAML> yaml;
	yaml.instantiate();
	REQUIRE(yaml->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(yaml);
	REQUIRE(Object::cast_to<YAMLTreeAdapter>(adapter.ptr()) != nullptr);

	// M2: a short list is one attribute; M8: the path in YAML notation.
	Vector<FileDataTreeModel::Attribute> attributes;
	FileDataTreeModel::get_attributes(adapter.ptr(), PackedStringArray({ "stats", "knight" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[0].type == Variant::INT);
	CHECK(attributes[1].type == Variant::ARRAY);
	CHECK(adapter->format_path(PackedStringArray({ "stats", "knight" })) == "stats.knight");

	// R3: only the value changes, no notice; the same key in another node stays.
	CHECK(adapter->set_value(PackedStringArray({ "stats", "archer", "hp" }), 90) == OK);
	CHECK(yaml->get_text() == text.replace("hp: 80", "hp: 90"));
	CHECK(adapter->set_value(PackedStringArray({ "stats", "knight", "hp" }), 120) == OK);
	CHECK(adapter->set_value(PackedStringArray({ "stats", "knight", "tags" }), Array({ "a", "b", "c" })) == OK);
	CHECK(yaml->get_text() == text.replace("hp: 80", "hp: 90").replace("hp: 100 # health", "hp: 120 # health").replace("[a, b]", "[a, b, c]"));
	CHECK(adapter->get_text_notice().is_empty());
	CHECK(int(adapter->get_value(PackedStringArray({ "stats", "knight", "hp" }))) == 120);

	// R6: the inverse edits give the text back.
	CHECK(adapter->set_value(PackedStringArray({ "stats", "archer", "hp" }), 80) == OK);
	CHECK(adapter->set_value(PackedStringArray({ "stats", "knight", "hp" }), 100) == OK);
	CHECK(adapter->set_value(PackedStringArray({ "stats", "knight", "tags" }), Array({ "a", "b" })) == OK);
	CHECK(yaml->get_text() == text);
}

TEST_CASE("[YAML][DataTreeAdapter] Several documents: the first is shown, a value edit patches it, a rewrite is refused") {
	const String text = "a: 1\nb: 2\n---\nc: 3\n";
	Ref<YAML> yaml;
	yaml.instantiate();
	REQUIRE(yaml->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(yaml);
	REQUIRE(adapter.is_valid());
	// E7: the dock shows the first document (#817).
	CHECK(adapter->get_error_message().is_empty());
	CHECK(adapter->get_child_count(PackedStringArray()) == 2);
	CHECK(int(adapter->get_value(PackedStringArray({ "b" }))) == 2);
	CHECK(adapter->set_value(PackedStringArray({ "b" }), 5) == OK);
	CHECK(yaml->get_text() == "a: 1\nb: 5\n---\nc: 3\n");
	// The other documents are never lost: an edit that writes the file again is refused with the reason.
	CHECK(adapter->remove(PackedStringArray({ "a" })) == ERR_UNAVAILABLE);
	CHECK_FALSE(adapter->take_refusal().is_empty());
	CHECK(adapter->add_value(PackedStringArray(), "d", 4) == ERR_UNAVAILABLE);
	CHECK(yaml->get_text() == "a: 1\nb: 5\n---\nc: 3\n");
}

TEST_CASE("[YAML][DataTreeAdapter] A value that cannot be replaced alone waits for the question") {
	const String text = "# note\nnote: |\n  line one\n  line two\nhp: 1\n";
	Ref<YAML> yaml;
	yaml.instantiate();
	REQUIRE(yaml->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(yaml);
	REQUIRE(adapter.is_valid());
	adapter->set_rewrite_allowed(false);
	CHECK(adapter->set_value(PackedStringArray({ "note" }), "x") == ERR_SKIP);
	CHECK(yaml->get_text() == text);
	CHECK(String(adapter->get_value(PackedStringArray({ "note" }))).begins_with("line one"));
	// After "Edit Anyway" the file is written again and the notice says so.
	adapter->set_rewrite_allowed(true);
	CHECK(adapter->set_value(PackedStringArray({ "note" }), "x") == OK);
	CHECK(String(adapter->get_value(PackedStringArray({ "note" }))) == "x");
	CHECK_FALSE(adapter->get_text_notice().is_empty());
}
#endif // TOOLS_ENABLED

} // namespace TestYAMLModule
