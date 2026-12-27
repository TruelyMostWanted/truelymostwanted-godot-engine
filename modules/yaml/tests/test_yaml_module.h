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

#include "../yaml.h"
#include "../yaml_deserializer.h"
#include "../yaml_options.h"
#include "../yaml_reader.h"
#include "../yaml_serializer.h"
#include "../yaml_writer.h"

#include "core/config/engine.h"
#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/variant/typed_dictionary.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#ifdef TOOLS_ENABLED

#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_tree_model.h"
#endif
#include "tests/core/io/test_failed_saves.h"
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

// Counts its instances and the ones made outside the main thread.
class YamlTestNode : public Node {
	GDCLASS(YamlTestNode, Node);

	int price = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_price", "value"), &YamlTestNode::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &YamlTestNode::get_price);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
	}

public:
	static inline int alive = 0;
	static inline int made_on_worker = 0;

	void set_price(int p_value) { price = p_value; }
	int get_price() const { return price; }

	YamlTestNode() {
		alive++;
		made_on_worker += Thread::is_main_thread() ? 0 : 1;
	}
	~YamlTestNode() { alive--; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(YamlTestItem);
		GDREGISTER_CLASS(YamlTestNode);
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

TEST_CASE("[YAMLReader] An alias of a value too deep to copy fails with its line, never a shorter value") {
	const auto read = [](int p_levels, Variant &r_document) {
		Ref<YAMLReader> reader = YAMLReader::open_text("a: &a " + String("[").repeat(p_levels) + "7" + String("]").repeat(p_levels) + "\nb: *a\n");
		reader->read_document(r_document);
		return reader->get_result();
	};
	Variant document;
	CHECK(read(101, document)->is_ok());
	Variant inner = Dictionary(document).get("b", Variant());
	for (int i = 0; i < 101; i++) {
		REQUIRE(inner.get_type() == Variant::ARRAY);
		REQUIRE(Array(inner).size() == 1);
		inner = Array(inner)[0];
	}
	CHECK(inner == Variant(7));

	const Ref<DataResult> deep = read(102, document);
	CHECK(deep->get_error() == ERR_PARSE_ERROR);
	CHECK(deep->get_error_line() == 2);
	CHECK(deep->get_error_message().contains("deeper than 101 levels"));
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

// ---- Requests: the data job of LoadRequest (#2525) ----

static void next_frame() {
	if (SceneTree *tree = SceneTree::get_singleton()) {
		tree->emit_signal(SNAME("process_frame"));
	}
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends. Returns how often its progress rose before 1.0.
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

// 0: the steps of a build without threads, 1: worker, 2: also builds on the worker. The worker again at the end.
struct RequestMode {
	static constexpr int COUNT =
#ifdef THREADS_ENABLED
			3;
#else
			1;
#endif
	Ref<YAMLOptions> options;

	explicit RequestMode(int p_mode) {
		DataRequests::set_use_worker(p_mode > 0);
		options.instantiate();
		options->set_build_on_worker(p_mode == 2);
	}
	~RequestMode() { DataRequests::set_use_worker(COUNT > 1); }
};

static Array make_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		records.push_back(Dictionary{ { "id", i }, { "name", vformat("Item number %d", i) } });
	}
	return records;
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
	wait_for_request(request); // Works without a SceneTree too, but never ends inside the call.
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	CHECK(target.size() == 2);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: 100,000 records keep their order, the progress rises in steps (REQ-12, REQ-13, REQ-14, REQ-30)") {
	const RequestMode mode(0); // The whole file loads without threads too, like on the web.
	const String path = TestUtils::get_temp_path("yaml_request_large.yaml");
	const Array records = make_records(100000);
	const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, records);
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	save->set_frame_budget_msec(2);
	CHECK(wait_for_request(save) > 1);
	CHECK(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = YAMLDeserializer::request_deserialize_from_file_into(path, target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	load->set_frame_budget_msec(2);
	CHECK(wait_for_request(load) > 1);
	CHECK(load->is_finished());
	CHECK(load->get_total_count() == 100000);
	CHECK(target == records);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: the values of the start are saved, objects build on both threads (REQ-23)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_request_objects.yaml");
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		TypedArray<YamlTestItem> items;
		for (int idx = 0; idx < 2000; idx++) {
			items.push_back(make_item(vformat("item %d", idx), idx, idx % 3));
		}
		const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, items);
		Ref<YamlTestItem>(items[1999])->set_price(-1); // Too late for the file.
		items.clear();
		wait_for_request(save);
		CHECK(save->is_finished());
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));

		TypedArray<YamlTestItem> target;
		target.push_back(make_item("old", 0, 0));
		const Ref<LoadRequest> load = YAMLDeserializer::request_deserialize_from_file_into(path, target, mode.options);
		CHECK(target.size() == 1); // Set in the last step.
		wait_for_request(load);
		CHECK(load->is_finished());
		REQUIRE(target.size() == 2000);
		bool in_order = true;
		for (int idx = 0; idx < 2000; idx++) {
			const Ref<YamlTestItem> item = target[idx];
			in_order = in_order && item.is_valid() && item->get_price() == idx && item->get_rarity() == idx % 3;
		}
		CHECK(in_order);
	}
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

TEST_CASE("[SceneTree][YAML] Request: a dictionary of a converter is copied too (REQ-23)") {
	register_test_classes();
	const RequestMode mode(0); // Nothing is written before the next frame.
	const String path = TestUtils::get_temp_path("yaml_request_converter.yaml");
	DataMapper *mapper = DataMapper::get_singleton();
	REQUIRE(mapper->register_converter("YamlTestItem", callable_mp_static(&shared_to_values), callable_mp_static(&shared_from_values)) == OK);
	shared_values["price"] = 1;
	const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, make_item("shared", 0, 0));
	shared_values["price"] = 2; // Too late for the file.
	wait_for_request(save);
	CHECK(mapper->unregister_converter("YamlTestItem"));
	shared_values = Dictionary(); // Freed before the engine ends.
	CHECK(save->is_finished());
	CHECK(read_file(path) == "price: 1\n");
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: a named entry, one object, a dictionary of objects and one text as a list") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_request_targets.yaml");
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		write_file(path, "# kept\nbefore: 1\nitems:\n  - old\nafter: 2\n");
		const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, Array{ 5, 6 }, named("items"));
		wait_for_request(save);
		CHECK(save->is_finished());
		CHECK(read_file(path) == "# kept\nbefore: 1\nitems:\n  - 5\n  - 6\nafter: 2\n");
		TypedArray<int> numbers;
		wait_for_request(YAMLDeserializer::request_deserialize_from_file_into(path, numbers, named("items")));
		REQUIRE(numbers.size() == 2);
		CHECK(int(numbers[1]) == 6);

		wait_for_request(YAMLSerializer::request_serialize_to_file(path, make_item("solo", 7, 1)));
		Ref<YamlTestItem> item = make_item("old", 0, 0);
		Ref<LoadRequest> load = YAMLDeserializer::request_deserialize_from_file_into(path, item, mode.options);
		wait_for_request(load);
		CHECK(load->is_finished());
		CHECK(item->get_item_name() == "solo");
		CHECK(item->get_price() == 7);

		write_file(path, "a:\n  price: 3\nb:\n  price: 4\n");
		TypedDictionary<String, YamlTestItem> by_name;
		by_name["old"] = item;
		load = YAMLDeserializer::request_deserialize_from_file_into(path, by_name, mode.options);
		wait_for_request(load);
		CHECK(load->get_total_count() == 2); // One step per entry.
		REQUIRE(by_name.size() == 2);
		CHECK(String(by_name.get_key_at_index(0)) == "a");
		CHECK(Ref<YamlTestItem>(by_name["b"])->get_price() == 4);
		CHECK(load->get_result()->get_warnings().has("variable \"weight\" missing in 2 records"));

		write_file(path, "a, b\n");
		TypedArray<String> texts;
		wait_for_request(YAMLDeserializer::request_deserialize_from_file_into(path, texts));
		CHECK(texts == TypedArray<String>(Array{ "a", "b" }));
		write_file(path, "# nothing\n");
		load = YAMLDeserializer::request_deserialize_from_file_into(path, texts);
		wait_for_request(load);
		CHECK(load->is_finished());
		CHECK(texts.is_empty());
	}
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: cancel leaves the target and the old file as they were (REQ-18, REQ-20, REQ-43)") {
	register_test_classes();
	const RequestMode mode(0); // The first frame does a part of the work, for certain.
	const String path = TestUtils::get_temp_path("yaml_request_cancel.yaml");
	REQUIRE(YAMLSerializer::serialize_to_file(path, make_records(20000)) == OK);
	const Vector<uint8_t> old_bytes = FileAccess::get_file_as_bytes(path);

	TypedArray<YamlTestItem> list;
	const Ref<YamlTestItem> old_item = make_item("old", 1, 0);
	list.push_back(old_item);
	Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, list);
	request->set_frame_budget_msec(1);
	for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
		next_frame(); // Reading the file takes the first frame.
	}
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	request->cancel();
	next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	REQUIRE(list.size() == 1);
	CHECK(list[0] == Variant(old_item));

	request = YAMLSerializer::request_serialize_to_file(path, make_records(20000));
	request->set_frame_budget_msec(1);
	next_frame();
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	CHECK(FileAccess::exists(path + ".tmp"));
	request->cancel();
	next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(FileAccess::get_file_as_bytes(path) == old_bytes);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	write_file(path, "item_name: new\nprice: 9\n");
	Dictionary dictionary = { { "k", 1 } };
	const Ref<LoadRequest> into_dictionary = YAMLDeserializer::request_deserialize_from_file_into(path, dictionary);
	const Ref<LoadRequest> into_object = YAMLDeserializer::request_deserialize_from_file_into(path, old_item);
	into_dictionary->cancel();
	into_object->cancel();
	next_frame();
	next_frame();
	CHECK(dictionary == Dictionary{ { "k", 1 } });
	CHECK(old_item->get_item_name() == "old");
	CHECK(old_item->get_price() == 1);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: a load that fails says where and leaves the target as it was (REQ-19, REQ-28, REQ-43)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_request_broken.yaml");
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		TypedArray<YamlTestItem> list;
		list.push_back(make_item("old", 1, 0));
		const auto load = [&](const Variant &p_target) {
			const Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, p_target, mode.options);
			ERR_PRINT_OFF;
			wait_for_request(request);
			ERR_PRINT_ON;
			CHECK(request->get_state() == LoadRequest::STATE_FAILED);
			REQUIRE(request->get_result().is_valid());
			return request->get_result();
		};

		write_file(path, "- price: 1\n- price: 2\n- price: *missing\n");
		Ref<DataResult> result = load(list);
		CHECK(result->get_error() == ERR_PARSE_ERROR);
		CHECK(result->get_error_line() == 3);

		// The second record does not fit: the error names it, in a direct call too.
		write_file(path, "- price: 1\n- price: many\n- price: 3\n");
		result = load(list);
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "[1].price");
		result = YAMLDeserializer::try_deserialize_from_file_into(path, list);
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "[1].price");

		// The name fits and the price does not: the name goes back.
		Ref<YamlTestItem> item = make_item("old", 1, 0);
		CHECK(load(item)->get_error() == ERR_INVALID_DATA); // A list, no object.
		write_file(path, "item_name: new\nprice: many\n");
		result = load(item);
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "price");
		CHECK(YAMLDeserializer::try_deserialize_from_file_into(path, item)->get_error() == ERR_INVALID_DATA);
		CHECK(item->get_item_name() == "old");
		CHECK(item->get_price() == 1);
		CHECK(load(list)->get_error() == ERR_INVALID_DATA); // One object, no list.
		TypedDictionary<String, int> dictionary;
		dictionary["k"] = 1;
		result = load(dictionary);
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "[item_name]");
		CHECK(dictionary.size() == 1);
		CHECK(dictionary.has("k"));

		DirAccess::remove_file_or_error(path);
		result = load(list);
		CHECK(result->get_error() == ERR_FILE_NOT_FOUND);
		CHECK(result->get_error_message().contains(path));
		REQUIRE(list.size() == 1);
		CHECK(Ref<YamlTestItem>(list[0])->get_item_name() == "old");
	}
}

TEST_CASE("[SceneTree][YAML] REQ-28: a wrong value fails with the line of its record, in a request and in a direct load") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_record_lines.yaml");
	TypedArray<YamlTestItem> list;
	TypedArray<int> numbers;
	TypedDictionary<String, YamlTestItem> dictionary;
	const Ref<YamlTestItem> object = make_item("old", 1, 0);
	struct Case {
		const char *name; // The entry, or empty.
		const char *text;
		Variant target;
		const char *variable;
		int line;
	};
	const Case cases[] = {
		{ "", "# Items\n- item_name: a\n  price: 1\n\n-\n  item_name: |\n    b\n    c\n  price: many\n- price: 3\n", list, "[1].price", 5 },
		{ "", "[{price: 1},\n {price: 2},\n\n {item_name: c,\n  price: many}]\n", list, "[2].price", 4 },
		{ "", "- 1\n- 2\n# Here\n- many\n", numbers, "[2]", 4 },
		{ "items", "version: 2\nold:\n  - 1\n  - 2\nitems:\n  - price: 1\n  # Here\n  - item_name: b\n    price: many\nlast: [1, 2]\n", list, "[1].price", 8 },
		{ "items", "{items: [{price: 1},\n  {price: many}]}\n", list, "[1].price", 2 },
		{ "", "a:\n  price: 1\n\nb.c:\n  item_name: x\n  price: many\n", dictionary, "[b.c].price", 4 },
		{ "", "{a: {price: 1},\n b: {price: many}}\n", dictionary, "[b].price", 2 },
		// The last one of a repeated key counts, and its line.
		{ "", "a:\n  price: 1\nb:\n  price: 2\na:\n  price: many\n", dictionary, "[a].price", 5 },
		{ "shop", "a: 1\nshop:\n  a:\n    price: 1\n  b:\n    price: many\n", dictionary, "[b].price", 5 },
		// An alias has no lines of its own: the line of the key.
		{ "items", "base: &base\n  - price: many\n\nitems: *base\n", list, "[0].price", 4 },
		{ "", "# One object\n\nitem_name: new\nprice: many\n", object, "price", 3 },
		{ "hero", "a: 1\nhero:\n  item_name: new\n  price: many\n", object, "price", 2 },
		// A list is no object: the line where it starts.
		{ "", "\n- price: 1\n- price: 2\n", object, "", 2 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.text);
		write_file(path, c.text);
		const Ref<YAMLOptions> options = named(c.name);
		const Ref<DataResult> direct = YAMLDeserializer::try_deserialize_from_file_into(path, c.target, options);
		CHECK(direct->get_error() == ERR_INVALID_DATA);
		CHECK(direct->get_error_line() == c.line);
		CHECK(direct->get_error_variable() == c.variable);
		CHECK(YAMLDeserializer::try_deserialize_into(c.text, c.target, options)->get_error_line() == c.line);
		if (c.target.get_type() != Variant::OBJECT) {
			CHECK(YAMLDeserializer::try_deserialize(c.text, c.target, options)->get_error_line() == c.line);
		}
		for (int i = 0; i < RequestMode::COUNT; i++) {
			CAPTURE(i);
			const RequestMode mode(i);
			mode.options->set_entry_name(c.name);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, c.target, mode.options);
			wait_for_request(request);
			ERR_PRINT_ON;
			CHECK(request->get_error() == ERR_INVALID_DATA);
			CHECK(request->get_result()->get_error_line() == c.line);
			CHECK(request->get_result()->get_error_variable() == c.variable);
		}
	}
	CHECK(YAMLDeserializer::try_deserialize("item_name: a\nprice: many\n", "YamlTestItem")->get_error_line() == 1);
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] REQ-19: a wrong value leaves the target as it was, in a request and in a direct load") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_record_kept.yaml");
	TypedArray<YamlTestItem> list;
	const Ref<YamlTestItem> old_item = make_item("old", 1, 0);
	list.push_back(old_item);
	TypedDictionary<String, YamlTestItem> dictionary;
	dictionary["old"] = old_item;
	const Ref<YamlTestItem> object = make_item("old", 1, 0);
	const auto check_kept = [&]() {
		REQUIRE(list.size() == 1);
		CHECK(list[0] == Variant(old_item));
		REQUIRE(dictionary.size() == 1);
		CHECK(dictionary["old"] == Variant(old_item));
		CHECK(old_item->get_price() == 1);
		CHECK(object->get_item_name() == "old");
		CHECK(object->get_price() == 1);
	};
	const Pair<const char *, Variant> cases[] = {
		{ "- item_name: new\n  price: 5\n- price: many\n", list },
		{ "new:\n  price: 5\nold:\n  price: many\n", dictionary },
		{ "item_name: new\nprice: many\n", object },
	};
	for (const Pair<const char *, Variant> &c : cases) {
		CAPTURE(c.first);
		write_file(path, c.first);
		CHECK(YAMLDeserializer::try_deserialize_from_file_into(path, c.second)->get_error() == ERR_INVALID_DATA);
		check_kept();
		for (int i = 0; i < RequestMode::COUNT; i++) {
			const RequestMode mode(i);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, c.second, mode.options);
			wait_for_request(request);
			ERR_PRINT_ON;
			CHECK(request->get_error() == ERR_INVALID_DATA);
			check_kept();
		}
	}
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: nodes are built on the main thread and freed when the load fails") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("yaml_request_nodes.yaml");
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		TypedArray<YamlTestNode> nodes;
		TypedDictionary<String, YamlTestNode> by_name;
		ERR_PRINT_OFF;
		write_file(path, "- price: 1\n- price: many\n");
		const Ref<LoadRequest> failed_list = YAMLDeserializer::request_deserialize_from_file_into(path, nodes, mode.options);
		wait_for_request(failed_list);
		write_file(path, "a:\n  price: 1\nb:\n  price: many\n");
		const Ref<LoadRequest> failed_dictionary = YAMLDeserializer::request_deserialize_from_file_into(path, by_name, mode.options);
		wait_for_request(failed_dictionary);
		ERR_PRINT_ON;
		CHECK(failed_list->get_error() == ERR_INVALID_DATA);
		CHECK(failed_dictionary->get_error() == ERR_INVALID_DATA);
		CHECK(YamlTestNode::alive == 0);

		write_file(path, "- price: 1\n- price: 2\n");
		wait_for_request(YAMLDeserializer::request_deserialize_from_file_into(path, nodes, mode.options));
		CHECK(YamlTestNode::alive == 2);
		CHECK(YamlTestNode::made_on_worker == 0);
		REQUIRE(nodes.size() == 2);
		for (int idx = 0; idx < 2; idx++) {
			YamlTestNode *node = Object::cast_to<YamlTestNode>(nodes[idx]);
			REQUIRE(node != nullptr);
			CHECK(node->get_price() == idx + 1);
			memdelete(node);
		}
	}
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: a save that fails halfway leaves the old file and says why (REQ-21)") {
	const String path = TestUtils::get_temp_path("yaml_request_failed_save.yaml");
	Array deep;
	for (int i = 0; i < 300; i++) {
		deep = Array{ Variant(deep) };
	}
	Array records = make_records(10);
	records.push_back(deep);
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		write_file(path, "- 1\n- 2\n");
		const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, records);
		ERR_PRINT_OFF;
		wait_for_request(save);
		ERR_PRINT_ON;
		CHECK(save->get_state() == LoadRequest::STATE_FAILED);
		REQUIRE(save->get_result().is_valid());
		CHECK(save->get_result()->get_error() == ERR_INVALID_DATA);
		CHECK(save->get_result()->get_error_message().contains("nested deeper"));
		CHECK(read_file(path) == "- 1\n- 2\n");
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[SceneTree][YAML] Request: a direct save of the same file is busy, the request ends as normal (REQ-48)") {
	const String path = TestUtils::get_temp_path("yaml_request_busy.yaml");
	const Ref<LoadRequest> save = YAMLSerializer::request_serialize_to_file(path, Array{ 1, 2 });
	ERR_PRINT_OFF;
	CHECK(YAMLSerializer::serialize_to_file(path, Array{ 3 }) == ERR_BUSY);
	ERR_PRINT_ON;
	CHECK(YAMLSerializer::try_serialize_to_file(path, Array{ 3 })->get_error() == ERR_BUSY);
	CHECK(YAMLWriter::open(path)->write_record(3) == ERR_BUSY);
	wait_for_request(save);
	CHECK(save->is_finished());
	CHECK(read_file(path) == "- 1\n- 2\n");
	CHECK(YAMLSerializer::serialize_to_file(path, Array{ 3 }) == OK);
	CHECK(read_file(path) == "- 3\n");
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[YAML] The data of the resource is the first document, of any type (#879)") {
	Ref<YAML> yaml;
	yaml.instantiate();
	CHECK(yaml->get_data() == Variant());
	yaml->set_text("- 1\n- two\n---\nsecond: true\n");
	REQUIRE(yaml->get_error_message().is_empty());
	CHECK(yaml->get_data() == Variant(Array{ 1, "two" }));
	yaml->set_text("just text\n");
	CHECK(yaml->get_data() == Variant("just text"));
	// A text without a value is one null document.
	for (const char *text : { "", "# only a comment\n", "---\n" }) {
		yaml->set_text(text);
		CHECK_MESSAGE(yaml->get_error_message().is_empty(), text);
		CHECK_MESSAGE(yaml->get_data() == Variant(), text);
	}
}

#ifdef TOOLS_ENABLED
static FileDataTreeModel yaml_model(const String &p_text) {
	FileDataTreeModel model;
	model.setup(EditorDataFormats::get_singleton()->get_format("YAML"), p_text);
	REQUIRE(model.is_valid());
	return model;
}

static String yaml_edit(const String &p_text, const Dictionary &p_edit) {
	const Ref<DataResult> result = EditorDataFormats::get_singleton()->get_format("YAML")->edit_text(p_text, p_edit);
	REQUIRE(result.is_valid());
	REQUIRE(result->get_error() == OK);
	return result->get_value();
}

TEST_CASE("[YAML][EditorDataFormat] A value edit replaces only the value; comments and flow lists stay") {
	const String text = "# Units\nstats:\n  knight:\n    hp: 100 # health\n    tags: [a, b]\n  archer:\n    hp: 80\n\n# end\n";
	const FileDataTreeModel model = yaml_model(text);

	// M2: a short list is one attribute; M8: the path in YAML notation.
	Vector<FileDataTreeModel::Attribute> attributes;
	model.get_attributes(PackedStringArray({ "stats", "knight" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[0].type == Variant::INT);
	CHECK(attributes[1].type == Variant::ARRAY);
	CHECK(model.format_path(PackedStringArray({ "stats", "knight" })) == "stats.knight");

	// R3: only the value changes; the same key in another node stays.
	String edited = yaml_edit(text, model.make_set_value(PackedStringArray({ "stats", "archer", "hp" }), 90));
	CHECK(edited == text.replace("hp: 80", "hp: 90"));
	edited = yaml_edit(edited, model.make_set_value(PackedStringArray({ "stats", "knight", "hp" }), 120));
	edited = yaml_edit(edited, model.make_set_value(PackedStringArray({ "stats", "knight", "tags" }), Array({ "a", "b", "c" })));
	CHECK(edited == text.replace("hp: 80", "hp: 90").replace("hp: 100 # health", "hp: 120 # health").replace("[a, b]", "[a, b, c]"));
	CHECK(int(yaml_model(edited).get_value(PackedStringArray({ "stats", "knight", "hp" }))) == 120);

	// R6: the inverse edits give the text back.
	edited = yaml_edit(edited, model.make_set_value(PackedStringArray({ "stats", "archer", "hp" }), 80));
	edited = yaml_edit(edited, model.make_set_value(PackedStringArray({ "stats", "knight", "hp" }), 100));
	edited = yaml_edit(edited, model.make_set_value(PackedStringArray({ "stats", "knight", "tags" }), Array({ "a", "b" })));
	CHECK(edited == text);
}

TEST_CASE("[YAML][EditorDataFormat] Several documents: the first is shown and a value edit patches it") {
	const String text = "a: 1\nb: 2\n---\nc: 3\n";
	const FileDataTreeModel model = yaml_model(text);
	// E7: the dock shows the first document (#810).
	CHECK(model.get_child_count(PackedStringArray()) == 2);
	CHECK(int(model.get_value(PackedStringArray({ "b" }))) == 2);
	CHECK(yaml_edit(text, model.make_set_value(PackedStringArray({ "b" }), 5)) == "a: 1\nb: 5\n---\nc: 3\n");
}

TEST_CASE("[YAML][EditorDataFormat] A value that cannot be replaced alone is written again with a warning") {
	const String text = "# note\nnote: |\n  line one\n  line two\nhp: 1\n";
	const FileDataTreeModel model = yaml_model(text);
	CHECK(String(model.get_value(PackedStringArray({ "note" }))).begins_with("line one"));
	const Ref<DataResult> result = EditorDataFormats::get_singleton()->get_format("YAML")->edit_text(text, model.make_set_value(PackedStringArray({ "note" }), "x"));
	REQUIRE(result.is_valid());
	CHECK(result->get_error() == OK);
	CHECK(String(yaml_model(result->get_value()).get_value(PackedStringArray({ "note" }))) == "x");
}
#endif // TOOLS_ENABLED

// ---- The parser paths that read a line without general scanning (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[YAMLReader] Records of a file over 64 KiB read like the same text read from memory") {
	const String path = TestUtils::get_temp_path("test_yaml_chunk.yaml");
	// Every offset moves the lines over the border; the lines mix plain, quoted, escaped and non-ASCII values.
	for (int offset = 0; offset < 48; offset++) {
		String text = "# " + String("x").repeat(offset) + "\n";
		for (int i = 0; i < 600; i++) {
			text += vformat("- id: %d\n  name: \"Item %d\"\n  price: %d.5\n  on: true\n  note: 'it''s %d'\n  esc: \"a\\tb %d\"\n  umlaut: \"%s %d\"\n  plain: some text %d\n", i, i, i, i, i, String::chr(0xE4), i, i);
		}
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<YAMLReader> from_file = YAMLReader::open(path);
		Ref<YAMLReader> from_text = YAMLReader::open_text(text);
		const Array a = from_file->read_records(1000);
		const Array b = from_text->read_records(1000);
		REQUIRE(a.size() == 600);
		CHECK(a == b);
		CHECK(from_file->get_result()->is_ok());
		const Dictionary last = a[599];
		CHECK(last["id"] == Variant(599));
		CHECK(last["name"] == "Item 599");
		CHECK(last["price"] == Variant(599.5));
		CHECK(last["on"] == Variant(true));
		CHECK(last["note"] == "it's 599");
		CHECK(last["esc"] == "a\tb 599");
		CHECK(last["umlaut"] == String::chr(0xE4) + " 599");
		CHECK(last["plain"] == "some text 599");
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[YAMLReader] An error behind 64 KiB of a file keeps its line and column") {
	const String path = TestUtils::get_temp_path("test_yaml_chunk_error.yaml");
	for (int offset = 0; offset < 8; offset++) {
		String text = "# " + String("x").repeat(offset) + "\n";
		int lines = 1;
		for (int i = 0; i < 1500; i++) {
			text += vformat("- id: %d\n  name: \"Item %d\"\n", i, i);
			lines += 2;
		}
		text += "  broken: [1, 2\n";
		lines++;
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<YAMLReader> from_file = YAMLReader::open(path);
		Ref<YAMLReader> from_text = YAMLReader::open_text(text);
		const Ref<DataResult> a = from_file->get_result();
		const Ref<DataResult> b = from_text->get_result();
		CHECK(a->get_error() == ERR_PARSE_ERROR);
		CHECK(a->get_error_line() >= lines);
		CHECK(a->get_error_line() == b->get_error_line());
		CHECK(a->get_error_column() == b->get_error_column());
		CHECK(a->get_error_message() == b->get_error_message());
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[YAMLReader] CR LF, escapes, quotes, repeated keys and plain values with a colon or comment") {
	Ref<YAMLReader> reader = YAMLReader::open_text("- a: 1\r\n  b: -7\r\n  c: '#'\r\n  d: \"x\\ny\"\r\n  a: 2\r\n  e: 10:30\r\n  f: a#b\r\n  g: 12 # c\r\n  h: 007\r\n  i: +5\r\n  j: ~\r\n  k:\r\n  l: 1.50\r\n  m: 9223372036854775807\r\n  n: 1234567890123456789\r\n  o: folded\r\n    more\r\n");
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	const Dictionary r = records[0];
	CHECK(r["a"] == Variant(2)); // The last one wins, with a warning.
	CHECK(r["b"] == Variant(-7));
	CHECK(r["c"] == "#");
	CHECK(r["d"] == "x\ny");
	CHECK(r["e"] == "10:30");
	CHECK(r["f"] == "a#b");
	CHECK(r["g"] == Variant(12));
	CHECK(r["h"] == Variant(7));
	CHECK(r["i"] == "+5");
	CHECK(r["j"].get_type() == Variant::NIL);
	CHECK(r["k"].get_type() == Variant::NIL);
	CHECK(r["l"] == Variant(1.5));
	CHECK(r["m"] == Variant(INT64_MAX));
	CHECK(r["n"] == Variant(int64_t(1234567890123456789)));
	CHECK(r["o"] == "folded more");
	CHECK(reader->get_result()->get_warnings().size() == 1);
}

TEST_CASE("[YAMLReader] Invalid UTF-8 in a file reads like Godot reads it") {
	const String path = TestUtils::get_temp_path("test_yaml_utf8.yaml");
	const char bytes[] = "- v: \"x\xFF\xC3y\"\n  w: calf\xC3\xA9\n";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<YAMLReader> reader = YAMLReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("x\xFF\xC3y"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[YAMLReader] Records with more keys than the key cache holds, and an empty key") {
	String text;
	for (int row = 0; row < 3; row++) {
		for (int i = 0; i < 1000; i++) {
			text += vformat("%skey%d: %d\n", i == 0 ? "- " : "  ", i, i + row);
		}
	}
	Ref<YAMLReader> reader = YAMLReader::open_text(text);
	const Array records = reader->read_records(10);
	REQUIRE(records.size() == 3);
	for (int row = 0; row < 3; row++) {
		const Dictionary record = records[row];
		REQUIRE(record.size() == 1000);
		CHECK(String(record["key999"]) == itos(999 + row));
		CHECK(String(record["key0"]) == itos(row));
	}

	// The empty key is no plain key the cache keeps.
	Ref<YAMLReader> empty = YAMLReader::open_text("- \"\": 1\n  a: 2\n- : 3\n  a: 4\n- : 5\n");
	const Array rows = empty->read_records(5);
	REQUIRE(rows.size() == 3);
	CHECK(Dictionary(rows[0])[""] == Variant(1));
	CHECK(Dictionary(rows[1])[""] == Variant(3));
	CHECK(Dictionary(rows[2])[""] == Variant(5));
}

TEST_CASE("[YAMLWriter] A save that fails leaves the old file as it was") {
	TestFailedSaves::check_failed_writer("failed_save.yaml", Dictionary{ { "id", 1 }, { "name", "sword" } }, [](const String &p_path) {
		return YAMLWriter::open(p_path);
	});
}

// A converter that returns an object of another class.
inline Variant wrong_from_values(const Variant &p_values) {
	return Ref<RefCounted>(memnew(RefCounted));
}

TEST_CASE("[SceneTree][YAML] A converter of another class fails and leaves the target, also with as many values as before (REQ-19)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("wrong_class.yaml");
	DataMapper *mapper = DataMapper::get_singleton();
	REQUIRE(mapper->register_converter("YamlTestItem", callable_mp_static(&shared_to_values), callable_mp_static(&wrong_from_values)) == OK);
	const Ref<YamlTestItem> old = memnew(YamlTestItem);
	TypedArray<YamlTestItem> list;
	list.push_back(old);
	TypedDictionary<String, YamlTestItem> by_name;
	by_name["a"] = old;
	ERR_PRINT_OFF;
	TestFailedSaves::store_text(path, "- price: 1\n");
	CHECK(YAMLDeserializer::try_deserialize_from_file_into(path, list)->get_error() == ERR_INVALID_DATA);
	Ref<LoadRequest> request = YAMLDeserializer::request_deserialize_from_file_into(path, list);
	wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	TestFailedSaves::store_text(path, "a:\n  price: 1\n");
	CHECK(YAMLDeserializer::try_deserialize_from_file_into(path, by_name)->get_error() == ERR_INVALID_DATA);
	request = YAMLDeserializer::request_deserialize_from_file_into(path, by_name);
	wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(mapper->unregister_converter("YamlTestItem"));
	REQUIRE(list.size() == 1);
	CHECK(list[0] == Variant(old));
	REQUIRE(by_name.size() == 1);
	CHECK(by_name["a"] == Variant(old));
	DirAccess::remove_absolute(path);
}

} // namespace TestYAMLModule
