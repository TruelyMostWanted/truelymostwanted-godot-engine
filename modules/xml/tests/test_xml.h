/**************************************************************************/
/*  test_xml.h                                                            */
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

#include "../xml_element_tree.h"
#include "../xml_options.h"
#include "../xml_reader.h"
#include "../xml_serializer.h"
#include "../xml_writer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/text_file.h"
#include "core/io/text_values.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestXML {

static const char *const DECLARATION = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

// A resource with an int, a String, a value with parts and a list: one object of a typed array.
class XMLTestItem : public Resource {
	GDCLASS(XMLTestItem, Resource);

	int64_t id = 0;
	String label = "torch";
	Vector2 position;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "id"), &XMLTestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &XMLTestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_label", "label"), &XMLTestItem::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &XMLTestItem::get_label);
		ClassDB::bind_method(D_METHOD("set_position", "position"), &XMLTestItem::set_position);
		ClassDB::bind_method(D_METHOD("get_position"), &XMLTestItem::get_position);
		ClassDB::bind_method(D_METHOD("set_tags", "tags"), &XMLTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &XMLTestItem::get_tags);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "id"), "set_id", "get_id");
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position"), "set_position", "get_position");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
	}

public:
	void set_id(int64_t p_id) { id = p_id; }
	int64_t get_id() const { return id; }
	void set_label(const String &p_label) { label = p_label; }
	String get_label() const { return label; }
	void set_position(const Vector2 &p_position) { position = p_position; }
	Vector2 get_position() const { return position; }
	void set_tags(const PackedStringArray &p_tags) { tags = p_tags; }
	PackedStringArray get_tags() const { return tags; }
};

// A resource with a variable named `key`, which a dictionary entry of XML uses for the key.
class XMLTestKeyed : public Resource {
	GDCLASS(XMLTestKeyed, Resource);

	String key = "k";

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_key", "key"), &XMLTestKeyed::set_key);
		ClassDB::bind_method(D_METHOD("get_key"), &XMLTestKeyed::get_key);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "key"), "set_key", "get_key");
	}

public:
	void set_key(const String &p_key) { key = p_key; }
	String get_key() const { return key; }
};

static void _register_classes() {
	if (!ClassDB::class_exists("XMLTestItem")) {
		GDREGISTER_CLASS(XMLTestItem);
	}
	if (!ClassDB::class_exists("XMLTestKeyed")) {
		GDREGISTER_CLASS(XMLTestKeyed);
	}
}

static Ref<XMLOptions> _named(const String &p_name) {
	Ref<XMLOptions> options;
	options.instantiate();
	options->set_entry_name(p_name);
	return options;
}

static Dictionary _record(const String &p_id, int p_value) {
	Dictionary record;
	record["id"] = p_id;
	record["value"] = p_value;
	return record;
}

TEST_CASE("[XML] Entries are record elements below the top element named by the options") {
	Array statistics;
	statistics.push_back(_record("kills", 3));
	statistics.push_back(_record("deaths", 1));
	const Ref<XMLOptions> options = _named("stats");
	const String text = XMLSerializer::serialize(statistics, options);
	CHECK(text == String(DECLARATION) + "<stats>\n\t<record id=\"kills\" value=\"3\"/>\n\t<record id=\"deaths\" value=\"1\"/>\n</stats>\n");
	CHECK(text.find("$type") == -1);

	const Ref<DataResult> back = XMLDeserializer::try_deserialize(text, Variant(), options);
	REQUIRE(back->is_ok());
	const Array records = back->get_value();
	REQUIRE(records.size() == 2);
	CHECK(Dictionary(records[0])["id"] == "kills");
	CHECK(Dictionary(records[0])["value"] == "3");

	// The top element is `records` without a name, and the entry name is an option.
	CHECK(XMLSerializer::serialize(statistics).begins_with(String(DECLARATION) + "<records>\n"));
	Ref<XMLOptions> entry_options;
	entry_options.instantiate();
	entry_options->set_record_name("stat");
	CHECK(XMLSerializer::serialize(statistics, entry_options).contains("\t<stat id=\"kills\" value=\"3\"/>\n"));
	// A read ignores the names of the entries and of the top element, unless the options name it.
	const Ref<DataResult> renamed = XMLDeserializer::try_deserialize(XMLSerializer::serialize(statistics, entry_options), Variant());
	REQUIRE(renamed->is_ok());
	CHECK(Array(renamed->get_value()).size() == 2);
	CHECK(XMLDeserializer::try_deserialize(text, Variant(), _named("quests"))->get_error() == ERR_DOES_NOT_EXIST);
}

TEST_CASE("[XML] A nested object and a list of objects are child elements, a list of simple values one attribute text") {
	Dictionary first;
	first["id"] = "first_blood";
	first["tags"] = Array({ "melee", "metal" });
	Dictionary reward;
	reward["gold"] = 50;
	first["reward"] = reward;
	Array objectives;
	objectives.push_back(_record("a", 1));
	objectives.push_back(_record("b", 2));
	first["objectives"] = objectives;
	Dictionary second;
	second["id"] = "survivor";
	Array list;
	list.push_back(first);
	list.push_back(second);

	const String text = XMLSerializer::serialize(list);
	CHECK(text == String(DECLARATION) + "<records>\n\t<record id=\"first_blood\" tags=\"melee,metal\">\n\t\t<reward gold=\"50\"/>\n\t\t<objectives>\n\t\t\t<record id=\"a\" value=\"1\"/>\n\t\t\t<record id=\"b\" value=\"2\"/>\n\t\t</objectives>\n\t</record>\n\t<record id=\"survivor\"/>\n</records>\n");

	const Variant back = XMLDeserializer::deserialize(text, Variant());
	REQUIRE(back.get_type() == Variant::ARRAY);
	const Array records = back;
	REQUIRE(records.size() == 2);
	const Dictionary first_back = records[0];
	CHECK(first_back["id"] == "first_blood");
	CHECK(first_back["tags"] == "melee,metal"); // Without a class every value is text.
	CHECK(Dictionary(first_back["reward"])["gold"] == "50");
	const Array objectives_back = first_back["objectives"];
	REQUIRE(objectives_back.size() == 2);
	CHECK(Dictionary(objectives_back[1])["id"] == "b");
}

TEST_CASE("[XML] One object alone is the top element with its attributes") {
	Dictionary record;
	record["name"] = "Ada";
	Dictionary position;
	position["x"] = 4;
	position["y"] = 2;
	record["position"] = position;
	const String text = XMLSerializer::serialize(record);
	CHECK(text == String(DECLARATION) + "<records name=\"Ada\">\n\t<position x=\"4\" y=\"2\"/>\n</records>\n");

	const Variant back = XMLDeserializer::deserialize(text, Variant());
	REQUIRE(back.get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(back)["name"] == "Ada");
	CHECK(Dictionary(Dictionary(back)["position"])["y"] == "2");
}

TEST_CASE("[XML] Attributes escape &, <, quotes and control characters; lists quote an element with a comma") {
	Dictionary record;
	record["text"] = "a & b <c> \"q\"\nline\ttab\rend";
	record["tags"] = Array({ "a,b", "c" });
	record["none"] = Array();
	record["blank"] = Array({ "" });
	record["nothing"] = Variant();
	Array list;
	list.push_back(record);
	const String text = XMLSerializer::serialize(list);
	CHECK(text.contains("text=\"a &amp; b &lt;c> &quot;q&quot;&#10;line&#9;tab&#13;end\""));
	CHECK(text.contains("tags=\"&quot;a,b&quot;,c\""));
	CHECK(text.contains("none=\"\""));
	CHECK(text.contains("blank=\"&quot;&quot;\""));
	CHECK(!text.contains("nothing"));

	const Array back = XMLDeserializer::deserialize(text, Variant());
	REQUIRE(back.size() == 1);
	CHECK(Dictionary(back[0])["text"] == "a & b <c> \"q\"\nline\ttab\rend");
	CHECK(Dictionary(back[0])["tags"] == "\"a,b\",c");
}

TEST_CASE("[XML] The indent is an option, an empty indent writes one line") {
	Array list;
	list.push_back(_record("a", 1));
	Ref<XMLOptions> options;
	options.instantiate();
	options->set_indent("");
	CHECK(XMLSerializer::serialize(list, options) == String(DECLARATION) + "<records><record id=\"a\" value=\"1\"/></records>\n");
	options->set_indent("  ");
	CHECK(XMLSerializer::serialize(list, options) == String(DECLARATION) + "<records>\n  <record id=\"a\" value=\"1\"/>\n</records>\n");
	CHECK(XMLSerializer::serialize(Array()) == String(DECLARATION) + "<records/>\n");
	const Ref<DataResult> empty = XMLDeserializer::try_deserialize(XMLSerializer::serialize(Array()), Variant());
	REQUIRE(empty->is_ok());
	CHECK(Array(empty->get_value()).is_empty());
}

TEST_CASE("[XML] Reading accepts a value as an attribute and as a child element") {
	const String text = "<items><record><id>a</id><tags>x,y</tags><reward><gold>5</gold></reward></record><record id=\"b\" tags=\"z\"/></items>";
	const Ref<DataResult> result = XMLDeserializer::try_deserialize(text, Variant());
	REQUIRE(result->is_ok());
	const Array records = result->get_value();
	REQUIRE(records.size() == 2);
	CHECK(Dictionary(records[0])["id"] == "a");
	CHECK(Dictionary(records[0])["tags"] == "x,y");
	CHECK(Dictionary(Dictionary(records[0])["reward"])["gold"] == "5");
	CHECK(Dictionary(records[1])["id"] == "b");
}

TEST_CASE("[XML] Foreign files: text, CDATA, comments, namespaces and a DOCTYPE") {
	const String text = String::chr(0xFEFF) + "<?xml version=\"1.0\"?>\r\n<!DOCTYPE root [<!ENTITY e \"x\">]>\r\n<!-- c -->\r\n<root xmlns:a=\"urn:a\">\r\n<a:item id=\"1\">hello<![CDATA[ <b> ]]></a:item>\r\n<a:item id=\"2\"/>\r\n</root>";
	const Ref<DataResult> result = XMLDeserializer::try_deserialize(text, Variant());
	REQUIRE(result->is_ok());
	CHECK(result->get_warnings().size() == 1); // The DOCTYPE is skipped, never expanded.
	const Dictionary root = result->get_value(); // A top element with an attribute is one record.
	CHECK(root["xmlns:a"] == "urn:a");
	const Array items = root["a:item"]; // A name used twice is a list.
	REQUIRE(items.size() == 2);
	CHECK(Dictionary(items[0])["id"] == "1");
	CHECK(Dictionary(items[0])["text"] == "hello <b>");
	CHECK(Dictionary(items[1])["id"] == "2");

	// An element with only text is the text; the entities and character numbers are decoded.
	const Ref<DataResult> simple = XMLDeserializer::try_deserialize("<l><record>a&amp;b&#65;&#x42;&lt;</record></l>", Variant());
	REQUIRE(simple->is_ok());
	CHECK(Array(simple->get_value())[0] == "a&bAB<");
}

TEST_CASE("[XML] Read errors carry their line") {
	const Ref<DataResult> mismatch = XMLDeserializer::try_deserialize("<a>\n<b>\n</a>", Variant());
	CHECK(mismatch->get_error() == ERR_PARSE_ERROR);
	CHECK(mismatch->get_error_line() == 3);
	CHECK(mismatch->get_value().get_type() == Variant::NIL);

	CHECK(XMLDeserializer::try_deserialize("<a><b/>", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(XMLDeserializer::try_deserialize("", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(XMLDeserializer::try_deserialize("<a><b c=\"&nbsp;\"/></a>", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(XMLDeserializer::try_deserialize("<a><b c=\"1\" c=\"2\"/></a>", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(XMLDeserializer::try_deserialize("<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a/>", Variant())->get_error() == ERR_INVALID_DATA);
}

TEST_CASE("[XML] Values XML cannot hold are refused and nothing is written") {
	Dictionary bad;
	bad["v"] = String::chr(1);
	const String path = TestUtils::get_temp_path("test_xml_bad.xml");
	const Ref<DataResult> control = XMLSerializer::try_serialize_to_file(path, Array({ bad }));
	CHECK(control->get_error() == ERR_INVALID_DATA);
	CHECK(control->get_error_variable() == "v");
	CHECK(!FileAccess::exists(path));
	CHECK(!FileAccess::exists(path + ".tmp"));

	Dictionary named;
	named["a b"] = 1;
	const Ref<DataResult> name = XMLSerializer::try_serialize(Array({ named }));
	CHECK(name->get_error() == ERR_INVALID_DATA);
	CHECK(name->get_error_variable() == "a b");
}

TEST_CASE("[XML] Typed objects round-trip without a type marker, parts and lists included") {
	_register_classes();
	Array items;
	for (int i = 0; i < 3; i++) {
		Ref<XMLTestItem> item;
		item.instantiate();
		item->set_id(i + 1);
		item->set_label(i == 1 ? "  spaced " : "torch");
		item->set_position(Vector2(i, 2.5));
		PackedStringArray tags;
		tags.push_back("a,b");
		tags.push_back("c");
		item->set_tags(tags);
		items.push_back(item);
	}
	const String text = XMLSerializer::serialize(items);
	CHECK(text.find("$type") == -1);
	CHECK(text.find("XMLTestItem") == -1);
	CHECK(text.contains("<position x=\"0.0\" y=\"2.5\"/>"));
	CHECK(text.contains("tags=\"&quot;a,b&quot;,c\""));

	const Array prototype(Array(), Variant::OBJECT, "XMLTestItem", Variant());
	const Ref<DataResult> back = XMLDeserializer::try_deserialize(text, prototype);
	REQUIRE(back->is_ok());
	const Array records = back->get_value();
	REQUIRE(records.size() == 3);
	const Ref<XMLTestItem> second = records[1];
	REQUIRE(second.is_valid());
	CHECK(second->get_id() == 2);
	CHECK(second->get_label() == "  spaced ");
	CHECK(second->get_position() == Vector2(1, 2.5));
	CHECK(second->get_tags().size() == 2);
	CHECK(second->get_tags()[0] == "a,b");

	// One object alone is the top element, filled into an existing object too.
	const Ref<XMLTestItem> one = XMLDeserializer::deserialize(XMLSerializer::serialize(items[0]), "XMLTestItem");
	REQUIRE(one.is_valid());
	CHECK(one->get_id() == 1);
	Ref<XMLTestItem> target;
	target.instantiate();
	CHECK(XMLDeserializer::try_deserialize_into(XMLSerializer::serialize(items[2]), target)->is_ok());
	CHECK(target->get_id() == 3);
}

TEST_CASE("[XML] A dictionary is a list of entries with the attribute key") {
	_register_classes();
	const Dictionary prototype(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::INT, StringName(), Variant());
	Dictionary prices = prototype.duplicate();
	prices["sword"] = 12;
	prices["shield"] = 3;
	const String text = XMLSerializer::serialize(prices);
	CHECK(text == String(DECLARATION) + "<records>\n\t<record key=\"sword\" value=\"12\"/>\n\t<record key=\"shield\" value=\"3\"/>\n</records>\n");
	const Ref<DataResult> back = XMLDeserializer::try_deserialize(text, prototype);
	REQUIRE(back->is_ok());
	const Dictionary prices_back = back->get_value();
	CHECK(prices_back["sword"] == Variant(12));
	CHECK(prices_back["shield"] == Variant(3));

	// A variable written as `key` clashes with the key of a dictionary entry; the same class in an array is fine.
	Ref<XMLTestKeyed> keyed;
	keyed.instantiate();
	Dictionary entries;
	entries["a"] = keyed;
	const Ref<DataResult> clash = XMLSerializer::try_serialize(entries);
	CHECK(clash->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(clash->get_error_variable() == "key");
	CHECK(XMLSerializer::try_serialize(Array({ keyed }))->is_ok());
}

TEST_CASE("[XML] A typed array of simple values is a list of records with the attribute value") {
	const Array prototype(Array(), Variant::INT, StringName(), Variant());
	Array numbers = prototype.duplicate();
	numbers.push_back(3);
	numbers.push_back(5);
	const String text = XMLSerializer::serialize(numbers);
	CHECK(text == String(DECLARATION) + "<records>\n\t<record value=\"3\"/>\n\t<record value=\"5\"/>\n</records>\n");
	const Ref<DataResult> back = XMLDeserializer::try_deserialize(text, prototype);
	REQUIRE(back->is_ok());
	const Array numbers_back = back->get_value();
	REQUIRE(numbers_back.size() == 2);
	CHECK(numbers_back[1] == Variant(5));
}

TEST_CASE("[XML] A write goes through a temp file and replaces the whole file") {
	const String path = TestUtils::get_temp_path("test_xml_file.xml");
	Array first;
	first.push_back(_record("old", 1));
	REQUIRE(XMLSerializer::serialize_to_file(path, first) == OK);
	CHECK(!FileAccess::exists(path + ".tmp"));
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text == String(DECLARATION) + "<test_xml_file>\n\t<record id=\"old\" value=\"1\"/>\n</test_xml_file>\n"); // The file name is the top element.

	// A writer that is freed without close() leaves the old file as it was.
	{
		Ref<XMLWriter> writer = XMLWriter::open(path);
		writer->write_record(_record("lost", 9));
	}
	CHECK(FileAccess::get_file_as_string(path) == text);
	CHECK(!FileAccess::exists(path + ".tmp"));

	Array second;
	second.push_back(_record("new", 2));
	REQUIRE(XMLSerializer::serialize_to_file(path, second, _named("other")) == OK);
	CHECK(FileAccess::get_file_as_string(path) == String(DECLARATION) + "<other>\n\t<record id=\"new\" value=\"2\"/>\n</other>\n");
	DirAccess::remove_absolute(path);
}

TEST_CASE("[XML] The reader returns records one at a time and reports a missing file") {
	const String path = TestUtils::get_temp_path("test_xml_reader.xml");
	Array list;
	for (int i = 0; i < 5; i++) {
		list.push_back(_record("r" + itos(i), i));
	}
	REQUIRE(XMLSerializer::serialize_to_file(path, list) == OK);
	Ref<XMLReader> reader = XMLReader::open(path);
	REQUIRE(reader->is_open());
	CHECK(!reader->is_eof());
	CHECK(Dictionary(reader->read_record())["id"] == "r0");
	CHECK(reader->read_records(2).size() == 2);
	CHECK(!reader->is_eof());
	CHECK(reader->read_records(10).size() == 2);
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
	reader->close();
	DirAccess::remove_absolute(path);

	ERR_PRINT_OFF;
	Ref<XMLReader> missing = XMLReader::open(TestUtils::get_temp_path("test_xml_missing.xml"));
	ERR_PRINT_ON;
	CHECK(!missing->is_open());
	CHECK(missing->get_result()->get_error() != OK);
	CHECK(missing->read_record().get_type() == Variant::NIL);
}

TEST_CASE("[XML] A file call writes and reads the layout file of typed objects") {
	_register_classes();
	const String path = TestUtils::get_temp_path("test_xml_layout.xml");
	Array items;
	Ref<XMLTestItem> item;
	item.instantiate();
	item->set_id(7);
	items.push_back(item);
	REQUIRE(XMLSerializer::serialize_to_file(path, items) == OK);
	const String layout_path = XMLSerializer::get_layout_path(path, String());
	CHECK(layout_path.ends_with("test_xml_layout_data_layout.xml"));
	REQUIRE(FileAccess::exists(layout_path));
	const String layout_text = FileAccess::get_file_as_string(layout_path);
	CHECK(layout_text.contains("type="));
	CHECK(!layout_text.contains("value_type"));

	// A read without a type is typed by the layout file.
	const Array records = XMLDeserializer::deserialize_from_file(path, Variant());
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["id"] == Variant(7));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[XML] The options keep their defaults and refuse what XML cannot hold") {
	Ref<XMLOptions> options;
	options.instantiate();
	CHECK(options->get_indent() == "\t");
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->get_record_name() == "record");
	CHECK(options->get_layout().is_null());
	CHECK(!options->is_build_on_worker());
	CHECK(options->get_mapping().is_valid());
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid()); // null becomes a fresh default.
	CHECK(XMLOptions::create_from_project_settings()->get_indent() == "\t");

	ERR_PRINT_OFF;
	options->set_indent("x");
	options->set_entry_name("1a");
	options->set_record_name("");
	options->set_record_name("a b");
	ERR_PRINT_ON;
	CHECK(options->get_indent() == "\t");
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->get_record_name() == "record");

	const Ref<DataResult> result = XMLSerializer::try_serialize_to_file("res://does_not_exist_dir/x.xml", Array());
	CHECK(!result->is_ok());
}

TEST_CASE("[XML] The element tree writes a parsed text back with its frame and finds the line of an error") {
	const String text = "<?xml version=\"1.0\"?>\n<!-- top -->\n<units note=\"a&amp;b\">\n\t<unit id=\"x\"/>\n\t<unit><![CDATA[ ]]></unit>\n\t<text>a &lt; b</text>\n</units>\n<!-- end -->\n";
	Dictionary root;
	XMLElementTree::Layout layout;
	String error;
	int line = 0;
	REQUIRE(XMLElementTree::parse(text, root, error, line, &layout) == OK);
	CHECK(String(root[TextValues::XML_KEY_NAME]) == "units");
	CHECK(String(Dictionary(root[TextValues::XML_KEY_ATTRIBUTES])["note"]) == "a&b");
	const Array children = root[TextValues::XML_KEY_CHILDREN];
	REQUIRE(children.size() == 3);
	CHECK(String(Dictionary(children[1])[TextValues::XML_KEY_TEXT]) == " ");
	CHECK(String(Dictionary(children[2])[TextValues::XML_KEY_TEXT]) == "a < b");
	String written;
	REQUIRE(XMLElementTree::write(root, layout, written, error) == OK);
	CHECK(written == text);

	// A new document: one line without an indentation.
	REQUIRE(XMLElementTree::write(root, "", written, error) == OK);
	CHECK(written == "<?xml version=\"1.0\" encoding=\"UTF-8\"?><units note=\"a&amp;b\"><unit id=\"x\"/><unit><![CDATA[ ]]></unit><text>a &lt; b</text></units>");

	CHECK(XMLElementTree::parse("<a>\n<b>\n</a>", root, error, line) == ERR_PARSE_ERROR);
	CHECK(line == 3);
	CHECK(error.begins_with("Line 3: "));
	CHECK(XMLElementTree::parse("<a/>\n<b/>", root, error, line) == ERR_PARSE_ERROR);
	CHECK(line == 2);
	CHECK(XMLElementTree::write(Dictionary{ { "name", "1 a" } }, "", written, error) == ERR_INVALID_DATA);
}

TEST_CASE("[XML] The data of the resource is the element tree (#879)") {
	const Ref<TextFile> xml = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("XML")));
	REQUIRE(xml.is_valid());
	xml->set_text("<level><spawn x=\"4\"/>Go</level>");
	const Dictionary spawn = { { "name", "spawn" }, { "attributes", Dictionary{ { "x", "4" } } }, { "children", Array() }, { "text", "" } };
	CHECK(xml->get("data") == Variant(Dictionary{ { "name", "level" }, { "attributes", Dictionary() }, { "children", Array{ spawn, "Go" } }, { "text", "Go" } }));

	xml->set_text("<?xml version=\"1.0\"?>\n<!-- comment -->\n<book id=\"7\" lang=\"en\">\n\t<title>Fish &amp; Chips</title>\n\t<p>Hello <b>big</b> world</p>\n\t<code><![CDATA[a < b]]></code>\n\t<empty/>\n</book>\n");
	REQUIRE(xml->get_error_message().is_empty());
	const Dictionary root = xml->get("data");
	CHECK(root["name"] == "book");
	CHECK(root["attributes"] == Variant(Dictionary{ { "id", "7" }, { "lang", "en" } }));
	const Array children = root["children"];
	REQUIRE(children.size() == 4); // Indentation between elements is dropped.
	CHECK(Dictionary(children[0])["text"] == "Fish & Chips");
	const Dictionary paragraph = children[1];
	const Array mixed = paragraph["children"];
	REQUIRE(mixed.size() == 3);
	CHECK(mixed[0] == "Hello ");
	CHECK(Dictionary(mixed[1])["name"] == "b");
	CHECK(mixed[2] == " world");
	CHECK(paragraph["text"] == "Hello  world");
	CHECK(Dictionary(children[2])["text"] == "a < b");
	CHECK(Array(Dictionary(children[3])["children"]).is_empty());

	struct Case {
		const char *text;
		int line;
	};
	const Case cases[] = {
		{ "<a>\n<b>\n</a>", 3 },
		{ "<a>\n<b/>", 1 }, // Not closed.
		{ "<a/>\n<b/>", 2 }, // Two roots.
		{ "only text", 1 },
		{ " \n", 1 },
	};
	for (const Case &c : cases) {
		xml->set_text(c.text);
		CHECK_MESSAGE(xml->get_error_line() == c.line, c.text);
		CHECK_FALSE_MESSAGE(xml->get_error_message().is_empty(), c.text);
		CHECK_MESSAGE(xml->get("data") == Variant(Dictionary()), c.text);
	}
	// White space after the root is no second root.
	for (const char *text : { "<a/>\n\n", "<a/>\r\n", "<a>x</a>\n \n" }) {
		xml->set_text(text);
		CHECK_MESSAGE(xml->get_error_message().is_empty(), text);
	}
}

TEST_CASE("[XML] The element tree written and read again is the same") {
	const String text = "<root a=\"1 &amp; 2\" b=\"line&#10;break\"><p>Hello <b>big</b> world</p><list><item>1</item><item>2</item></list><space><![CDATA[  ]]></space></root>";
	Dictionary data;
	String error;
	int line = 0;
	REQUIRE(XMLElementTree::parse(text, data, error, line) == OK);
	for (const String &indent : { String(), String("  ") }) {
		String written;
		REQUIRE(XMLElementTree::write(data, indent, written, error) == OK);
		CHECK(written.begins_with(String(DECLARATION).strip_edges()));
		CHECK(written.contains("<p>Hello <b>big</b> world</p>")); // Mixed content stays on one line.
		Dictionary back;
		REQUIRE(XMLElementTree::parse(written, back, error, line) == OK);
		CHECK(back == data);
	}
	// Without the children its text is written.
	String written;
	REQUIRE(XMLElementTree::write(Dictionary{ { "name", "note" }, { "attributes", Dictionary{ { "a", "x" } } }, { "text", "Hi <you>" } }, "", written, error) == OK);
	CHECK(written.contains("<note a=\"x\">Hi &lt;you&gt;</note>"));
}

// ---- The reader paths that take runs of bytes (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[XML] Records across the 64 KiB chunk border read like the same text read at once") {
	const String path = TestUtils::get_temp_path("test_xml_chunk.xml");
	// Every offset moves the tags, names and texts over the border; the second text has a CR LF, an entity and an umlaut.
	for (int offset = 0; offset < 48; offset += 1) {
		String text = "<list>" + String(" ").repeat(offset);
		for (int i = 0; i < 700; i++) {
			text += vformat("<record><id>%d</id><name>item &amp; %d</name><note>line one\r\nline two %s %d</note><empty></empty></record>\n", i, i, String::chr(0xE4), i);
		}
		text += "</list>";
		{
			const CharString bytes = text.utf8();
			_write_bytes(path, bytes.get_data(), bytes.length());
		}
		Ref<XMLReader> from_file = XMLReader::open(path);
		Ref<XMLReader> from_text = XMLReader::open_text(text);
		const Array a = from_file->read_records(1000);
		const Array b = from_text->read_records(1000);
		REQUIRE(a.size() == 700);
		CHECK(a == b);
		CHECK(from_file->get_result()->is_ok());
		CHECK(Dictionary(a[699])["note"] == "line one\nline two " + String::chr(0xE4) + " 699");
		CHECK(Dictionary(a[699])["name"] == "item & 699");
		CHECK(Dictionary(a[699])["empty"].get_type() == Variant::DICTIONARY);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[XML] An error behind the 64 KiB chunk border keeps its line") {
	const String path = TestUtils::get_temp_path("test_xml_chunk_error.xml");
	for (int offset = 0; offset < 8; offset++) {
		String text = "<list>" + String(" ").repeat(offset) + "\n";
		int lines = 2;
		for (int i = 0; i < 1200; i++) {
			text += vformat("<record><id>%d</id><note>some text\n</note></record>\n", i);
			lines += 2;
		}
		text += "<record><id>1</id></wrong>\n";
		{
			const CharString bytes = text.utf8();
			_write_bytes(path, bytes.get_data(), bytes.length());
		}
		Ref<XMLReader> from_file = XMLReader::open(path);
		Ref<XMLReader> from_text = XMLReader::open_text(text);
		from_file->read_records(5000);
		from_text->read_records(5000);
		const Ref<DataResult> a = from_file->get_result();
		const Ref<DataResult> b = from_text->get_result();
		CHECK(a->get_error() == ERR_PARSE_ERROR);
		CHECK(a->get_error_line() == lines);
		CHECK(b->get_error_line() == lines);
		CHECK(a->get_error_message() == "The end tag </wrong> does not match <record>.");
		CHECK(a->get_error_message() == b->get_error_message());
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[XML] CR LF, escapes, repeated names and attributes in the fast paths") {
	// A CR LF in a text is one LF, a lone CR is a LF; the strip drops the outer white space of a text with children.
	const Ref<DataResult> lines = XMLDeserializer::try_deserialize("<l><record><v>a\r\nb\rc</v><w> padded </w></record></l>", Variant());
	REQUIRE(lines->is_ok());
	const Dictionary first = Array(lines->get_value())[0];
	CHECK(first["v"] == "a\nb\nc");
	CHECK(first["w"] == " padded "); // An element with only text keeps its text as it is.

	// A name used twice becomes a list, a third entry joins it; an attribute with the name of a child warns.
	const Ref<DataResult> twice = XMLDeserializer::try_deserialize("<l><record><a>1</a><a>2</a><a>3</a><b>x</b></record></l>", Variant());
	REQUIRE(twice->is_ok());
	const Dictionary entry = Array(twice->get_value())[0];
	CHECK(Array(entry["a"]).size() == 3);
	CHECK(Array(entry["a"])[2] == "3");
	CHECK(entry["b"] == "x");
	const Ref<DataResult> clash = XMLDeserializer::try_deserialize("<l><record a=\"1\"><a>2</a><a>3</a></record></l>", Variant());
	REQUIRE(clash->is_ok());
	CHECK(clash->get_warnings().size() == 1);
	CHECK(Array(Dictionary(Array(clash->get_value())[0])["a"]).size() == 2);

	// A text next to children is the member `text`, with a warning when a child has that name.
	const Ref<DataResult> mixed = XMLDeserializer::try_deserialize("<l><record>hello <b>x</b> world</record></l>", Variant());
	REQUIRE(mixed->is_ok());
	CHECK(Dictionary(Array(mixed->get_value())[0])["text"] == "hello  world");

	// An end tag with a longer name than the open one is a mismatch, also for a name that starts the same.
	CHECK(XMLDeserializer::try_deserialize("<l><record><ab>1</abc></record></l>", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(XMLDeserializer::try_deserialize("<l><record><abc>1</ab></record></l>", Variant())->get_error() == ERR_PARSE_ERROR);
	// White space in the end tag is allowed.
	CHECK(XMLDeserializer::try_deserialize("<l><record><a>1</a ></record></l>", Variant())->is_ok());
}

TEST_CASE("[XML] Invalid UTF-8 in a text reads like Godot reads it") {
	const String path = TestUtils::get_temp_path("test_xml_utf8.xml");
	const char bytes[] = "<l><record><v>a\xFF\xC3"
						 "b</v><w>calf\xC3\xA9</w></record></l>";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<XMLReader> reader = XMLReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("a\xFF\xC3"
													  "b"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[XML] A save that fails leaves the old file as it was") {
	TestFailedSaves::check_failed_writer("failed_save.xml", Dictionary{ { "id", 1 }, { "name", "sword" } }, [](const String &p_path) {
		return XMLWriter::open(p_path);
	});
}

// ---- Requests: the data job of `LoadRequest` (#919) ----

static void _frame() {
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends; false if it does not.
static bool _wait(const Ref<LoadRequest> &p_request) {
	for (int frame = 0; frame < 20000 && p_request->is_running(); frame++) {
		_frame();
		OS::get_singleton()->delay_usec(100);
	}
	return !p_request->is_running();
}

// Like _wait(), and counts how often the progress rose before the end.
static int _count_progress(const Ref<LoadRequest> &p_request) {
	int rises = 0;
	float ratio = p_request->get_ratio();
	for (int frame = 0; frame < 20000 && p_request->is_running(); frame++) {
		_frame();
		if (p_request->is_running()) {
			CHECK(p_request->get_ratio() >= ratio);
			rises += p_request->get_ratio() > ratio ? 1 : 0;
			ratio = p_request->get_ratio();
		}
	}
	return rises;
}

static Array _numbered_records(int p_count) {
	Array records;
	for (int idx = 0; idx < p_count; idx++) {
		records.push_back(Dictionary{ { "id", idx }, { "name", "sword" } });
	}
	return records;
}

// 0: the steps of a build without threads, 1: worker, 2: also builds on the worker.
static bool _set_request_mode(int p_mode) {
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(p_mode > 0);
	return true;
#else
	return p_mode == 0;
#endif
}

TEST_CASE("[SceneTree][XML] Request: 100,000 records are saved and loaded in order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const String path = TestUtils::get_temp_path("request_many.xml");
	_set_request_mode(0);
	const Ref<LoadRequest> save = XMLSerializer::request_serialize_to_file(path, _numbered_records(100000));
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	CHECK(_count_progress(save) > 1);
	REQUIRE(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	CHECK(_count_progress(load) > 2);
	REQUIRE(load->is_finished());
	CHECK(load->get_completed_count() == 100000);
	REQUIRE(target.size() == 100000);
	int misplaced = 0;
	for (int idx = 0; idx < target.size(); idx++) {
		misplaced += String(Dictionary(target[idx])["id"]) == itos(idx) ? 0 : 1;
	}
	CHECK(misplaced == 0);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] Request: the same files and objects as a direct call, with the values of the call (REQ-23)") {
	_register_classes();
	const String path = TestUtils::get_temp_path("request_items.xml");
	const String layout_path = XMLSerializer::get_layout_path(path, String());
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Array items;
		for (int idx = 0; idx < 5; idx++) {
			Ref<XMLTestItem> item;
			item.instantiate();
			item->set_id(idx + 1);
			item->set_position(Vector2(idx, 2.5));
			item->set_tags({ "a,b", "c" });
			items.push_back(item);
		}
		REQUIRE(XMLSerializer::serialize_to_file(path, items) == OK);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
		const Vector<uint8_t> layout_bytes = FileAccess::get_file_as_bytes(layout_path);
		REQUIRE_FALSE(bytes.is_empty());
		REQUIRE_FALSE(layout_bytes.is_empty());
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(layout_path);

		const Ref<LoadRequest> save = XMLSerializer::request_serialize_to_file(path, items);
		CHECK(save->is_running());
		Ref<XMLTestItem>(items[0])->set_id(99);
		items.clear();
		REQUIRE(_wait(save));
		CHECK(save->is_finished());
		CHECK(FileAccess::get_file_as_bytes(path) == bytes);
		CHECK(FileAccess::get_file_as_bytes(layout_path) == layout_bytes);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		CHECK_FALSE(FileAccess::exists(layout_path + ".tmp"));

		Ref<XMLOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		Array target(Array(), Variant::OBJECT, "XMLTestItem", Variant());
		const Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, target, options);
		CHECK(target.is_empty());
		REQUIRE(_wait(load));
		CHECK(load->is_finished());
		REQUIRE(target.size() == 5);
		for (int idx = 0; idx < 5; idx++) {
			const Ref<XMLTestItem> item = target[idx];
			REQUIRE(item.is_valid());
			CHECK(item->get_id() == idx + 1);
			CHECK(item->get_position() == Vector2(idx, 2.5));
			CHECK(item->get_tags() == PackedStringArray({ "a,b", "c" }));
		}
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(layout_path);
	}
	_set_request_mode(1);
}

TEST_CASE("[SceneTree][XML] Request: loads into a typed dictionary and into one object, the warnings count all records") {
	_register_classes();
	const String path = TestUtils::get_temp_path("request_targets.xml");
	Dictionary entries(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "XMLTestItem", Variant());
	const Dictionary prototype = entries.duplicate();
	for (int idx = 0; idx < 3; idx++) {
		Ref<XMLTestItem> item;
		item.instantiate();
		item->set_id(idx + 1);
		entries["entry" + itos(idx)] = item;
	}
	REQUIRE(XMLSerializer::serialize_to_file(path, entries) == OK);
	Dictionary target = prototype.duplicate();
	target["old"] = entries["entry0"];
	Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, target);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	REQUIRE(target.size() == 3);
	for (int idx = 0; idx < 3; idx++) {
		CHECK(String(target.get_key_at_index(idx)) == "entry" + itos(idx));
		const Ref<XMLTestItem> item = target.get_value_at_index(idx);
		REQUIRE(item.is_valid());
		CHECK(item->get_id() == idx + 1);
	}

	REQUIRE(XMLSerializer::serialize_to_file(path, entries["entry2"]) == OK);
	Ref<XMLTestItem> object;
	object.instantiate();
	load = XMLDeserializer::request_deserialize_from_file_into(path, object);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	CHECK(object->get_id() == 3);

	TestFailedSaves::store_text(path, "<items><record id=\"1\"/><record id=\"2\"/><record id=\"3\"/></items>");
	const Array items(Array(), Variant::OBJECT, "XMLTestItem", Variant());
	const Ref<DataResult> direct = XMLDeserializer::try_deserialize_from_file_into(path, items.duplicate());
	load = XMLDeserializer::request_deserialize_from_file_into(path, items);
	REQUIRE(_wait(load));
	CHECK(items.size() == 3);
	const PackedStringArray warnings = load->get_result()->get_warnings();
	CHECK(warnings.has("variable \"label\" missing in 3 records"));
	CHECK(warnings == direct->get_warnings());
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(XMLSerializer::get_layout_path(path, String()));
}

TEST_CASE("[SceneTree][XML] Request: a load that fails keeps the target and names the line or the variable (REQ-19, REQ-28, REQ-43)") {
	_register_classes();
	const String path = TestUtils::get_temp_path("request_broken.xml");
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Ref<XMLOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, "<a>\n<b>\n</a>");
		Array target = { 7 };
		Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_PARSE_ERROR);
		CHECK(load->get_result()->get_error_line() == 3);
		CHECK(target == Array({ 7 }));

		load = XMLDeserializer::request_deserialize_from_file_into(path + ".missing", target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_FILE_NOT_FOUND);
		CHECK(load->get_result()->get_error_message().contains(path + ".missing"));
		CHECK(target == Array({ 7 }));

		// The second record does not fit.
		TestFailedSaves::store_text(path, "<items><record id=\"1\"/><record id=\"x\"/></items>");
		Array items(Array(), Variant::OBJECT, "XMLTestItem", Variant());
		Ref<XMLTestItem> item;
		item.instantiate();
		items.push_back(item);
		load = XMLDeserializer::request_deserialize_from_file_into(path, items, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(load->get_result()->get_error_variable() == "[1].id");
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));

		// One record in the attributes of the top element is no list.
		TestFailedSaves::store_text(path, "<data id=\"5\" label=\"axe\"/>");
		load = XMLDeserializer::request_deserialize_from_file_into(path, items, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(XMLDeserializer::try_deserialize_from_file_into(path, items, options)->get_error() == ERR_INVALID_DATA);
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));

		// The third variable of the object does not fit, the first two do.
		TestFailedSaves::store_text(path, "<item id=\"5\" label=\"axe\" position=\"abc\"/>");
		item->set_id(1);
		load = XMLDeserializer::request_deserialize_from_file_into(path, item, options);
		REQUIRE(_wait(load));
		ERR_PRINT_ON;
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(load->get_result()->get_error_variable() == "position");
		CHECK(item->get_id() == 1);
		CHECK(item->get_label() == "torch");
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] REQ-28: a wrong value fails with the line of its record, in a request and in a direct load") {
	_register_classes();
	const String path = TestUtils::get_temp_path("record_lines.xml");
	const Array items(Array(), Variant::OBJECT, "XMLTestItem", Variant());
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "XMLTestItem", Variant());
	Ref<XMLTestItem> object;
	object.instantiate();
	struct Case {
		const char *name; // The entry, or empty.
		const char *text;
		Variant target;
		const char *variable;
		int line;
	};
	const Case cases[] = {
		{ "", "<!-- Items -->\n<items>\n<record id=\"1\"/>\n\n<!-- Here -->\n<record\n  label=\"b\"\n  id=\"x\"/>\n<record id=\"3\"/>\n</items>\n", items, "[1].id", 6 },
		{ "items", "<items><record><id>1</id></record>\n<record>\n<id>x</id>\n</record></items>\n", items, "[1].id", 2 },
		{ "", "<numbers>\n<record value=\"1\"/>\n<record value=\"x\"/>\n</numbers>\n", numbers, "[1]", 3 },
		{ "", "<shop>\n<record key=\"a\" id=\"1\"/>\n\n<record key=\"b.c\" id=\"x\"/>\n</shop>\n", dictionary, "[b.c].id", 4 },
		// The last one of a repeated key counts, and its line.
		{ "", "<shop>\n<record key=\"a\" id=\"1\"/>\n<record key=\"b\" id=\"2\"/>\n<record key=\"a\" id=\"x\"/>\n</shop>\n", dictionary, "[a].id", 4 },
		// An entry without a key.
		{ "", "<shop>\n<record key=\"a\" id=\"1\"/>\n<record id=\"2\"/>\n</shop>\n", dictionary, "", 3 },
		{ "", "<!-- One object -->\n\n<item\n  label=\"axe\"\n  id=\"x\"/>\n", object, "id", 3 },
		{ "", "\n<item>\n<label>axe</label>\n<id>x</id>\n</item>\n", object, "id", 2 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.text);
		TestFailedSaves::store_text(path, c.text);
		const Ref<XMLOptions> options = _named(c.name);
		const Ref<DataResult> direct = XMLDeserializer::try_deserialize_from_file_into(path, c.target, options);
		CHECK(direct->get_error() == ERR_INVALID_DATA);
		CHECK(direct->get_error_line() == c.line);
		CHECK(direct->get_error_variable() == c.variable);
		CHECK(XMLDeserializer::try_deserialize_into(c.text, c.target, options)->get_error_line() == c.line);
		if (c.target.get_type() != Variant::OBJECT) {
			CHECK(XMLDeserializer::try_deserialize(c.text, c.target, options)->get_error_line() == c.line);
		}
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, c.target, options);
			REQUIRE(_wait(load));
			ERR_PRINT_ON;
			CHECK(load->get_error() == ERR_INVALID_DATA);
			CHECK(load->get_result()->get_error_line() == c.line);
			CHECK(load->get_result()->get_error_variable() == c.variable);
		}
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] REQ-19: a wrong value leaves the target as it was, in a request and in a direct load") {
	_register_classes();
	const String path = TestUtils::get_temp_path("record_kept.xml");
	Ref<XMLTestItem> item;
	item.instantiate();
	item->set_id(1);
	Array items(Array(), Variant::OBJECT, "XMLTestItem", Variant());
	items.push_back(item);
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "XMLTestItem", Variant());
	dictionary["old"] = item;
	const Pair<const char *, Variant> cases[] = {
		{ "<items><record id=\"5\"/><record id=\"x\"/></items>", items },
		{ "<items><record key=\"new\" id=\"5\"/><record key=\"old\" id=\"x\"/></items>", dictionary },
		{ "<item id=\"5\" label=\"axe\" position=\"abc\"/>", item },
	};
	const auto check_kept = [&]() {
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));
		REQUIRE(dictionary.size() == 1);
		CHECK(dictionary["old"] == Variant(item));
		CHECK(item->get_id() == 1);
		CHECK(item->get_label() == "torch");
	};
	for (const Pair<const char *, Variant> &c : cases) {
		CAPTURE(c.first);
		TestFailedSaves::store_text(path, c.first);
		CHECK(XMLDeserializer::try_deserialize_from_file_into(path, c.second)->get_error() == ERR_INVALID_DATA);
		check_kept();
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			const Ref<XMLOptions> options = _named(String());
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, c.second, options);
			REQUIRE(_wait(load));
			ERR_PRINT_ON;
			CHECK(load->get_error() == ERR_INVALID_DATA);
			check_kept();
		}
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] Request: a canceled load or save changes nothing (REQ-18, REQ-20, REQ-43)") {
	_register_classes();
	const String path = TestUtils::get_temp_path("request_cancel.xml");
	REQUIRE(XMLSerializer::serialize_to_file(path, _numbered_records(20000)) == OK);
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	_set_request_mode(0); // Without threads a frame does a part of the work: the cancel comes in the middle.
	Array list = { 7 };
	Dictionary dictionary = { { "old", 7 } };
	Ref<XMLTestItem> object;
	object.instantiate();
	for (const Variant &target : { Variant(list), Variant(dictionary), Variant(object) }) {
		const Ref<LoadRequest> load = XMLDeserializer::request_deserialize_from_file_into(path, target);
		for (int frame = 0; frame < 20000 && target.get_type() == Variant::ARRAY && load->get_completed_count() == 0; frame++) {
			_frame();
		}
		REQUIRE(load->is_running());
		load->cancel();
		for (int frame = 0; frame < 10; frame++) {
			_frame();
		}
		CHECK(load->get_state() == LoadRequest::STATE_CANCELED);
	}
	CHECK(list == Array({ 7 }));
	CHECK(dictionary.size() == 1);
	CHECK(dictionary.has("old"));
	CHECK(object->get_id() == 0);

	const Ref<LoadRequest> save = XMLSerializer::request_serialize_to_file(path, _numbered_records(30000));
	for (int frame = 0; frame < 20000 && save->get_completed_count() == 0; frame++) {
		_frame();
	}
	REQUIRE(save->is_running());
	CHECK(FileAccess::exists(path + ".tmp"));
	save->cancel();
	for (int frame = 0; frame < 10; frame++) {
		_frame();
	}
	CHECK(save->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(FileAccess::get_file_as_bytes(path) == bytes);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] Request: a save that fails keeps the old file and says what failed (REQ-21)") {
	const String path = TestUtils::get_temp_path("request_failed.xml");
	for (int mode = 0; mode < 2 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		// The second record cannot be written.
		TestFailedSaves::store_text(path, "old");
		Array records = _numbered_records(3);
		records[1] = Dictionary{ { "v", String::chr(1) } };
		ERR_PRINT_OFF;
		const Ref<LoadRequest> halfway = XMLSerializer::request_serialize_to_file(path, records);
		REQUIRE(_wait(halfway));
		ERR_PRINT_ON;
		CHECK(halfway->get_error() == ERR_INVALID_DATA);
		CHECK(halfway->get_completed_count() < 3);
		CHECK(halfway->get_result()->get_error_variable() == "v");
		CHECK(TestFailedSaves::has_text(path, "old"));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		DirAccess::remove_absolute(path);

		// A folder cannot be replaced by a file.
		REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
		ERR_PRINT_OFF;
		const Ref<LoadRequest> blocked = XMLSerializer::request_serialize_to_file(path, _numbered_records(3));
		REQUIRE(_wait(blocked));
		ERR_PRINT_ON;
		CHECK(blocked->get_state() == LoadRequest::STATE_FAILED);
		CHECK(blocked->get_result()->get_error_message().contains(path));
		CHECK(DirAccess::exists(path));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		DirAccess::remove_absolute(path);
	}
	_set_request_mode(1);
}

TEST_CASE("[SceneTree][XML] Request: a direct save of the same file is busy, the request ends as normal (REQ-48)") {
	const String path = TestUtils::get_temp_path("request_busy.xml");
	_set_request_mode(0);
	const Ref<LoadRequest> save = XMLSerializer::request_serialize_to_file(path, _numbered_records(3));
	ERR_PRINT_OFF;
	CHECK(XMLSerializer::serialize_to_file(path, _numbered_records(1)) == ERR_BUSY);
	ERR_PRINT_ON;
	const Ref<DataResult> busy = XMLSerializer::try_serialize_to_file(path, _numbered_records(1));
	CHECK(busy->get_error() == ERR_BUSY);
	CHECK(busy->get_error_message().contains(path));
	const Ref<XMLWriter> writer = XMLWriter::open(path);
	CHECK(writer->write_record(Dictionary{ { "id", 9 } }) == ERR_BUSY);
	CHECK(writer->close() == ERR_BUSY);
	REQUIRE(_wait(save));
	CHECK(save->is_finished());
	CHECK(Array(XMLDeserializer::deserialize_from_file(path, Variant::ARRAY)).size() == 3);
	CHECK(XMLSerializer::serialize_to_file(path, _numbered_records(1)) == OK);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][XML] Request: nodes of a load that is canceled or fails are freed (REQ-18, REQ-19)") {
	const String path = TestUtils::get_temp_path("request_nodes.xml");
	String records = "<items>";
	for (int idx = 0; idx < 20000; idx++) {
		records += String("<record process_priority=\"1\"/>\n");
	}
	const Dictionary by_name(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "Node", Variant());
	_set_request_mode(0); // The first frames do a part of the work, for certain.
	int before = 0;
	for (int round = 0; round < 2; round++) { // The first round fills the caches.
		before = ObjectDB::get_object_count();
		TypedArray<Node> nodes;
		TestFailedSaves::store_text(path, records + "</items>");
		Ref<LoadRequest> request = XMLDeserializer::request_deserialize_from_file_into(path, nodes);
		request->set_frame_budget_msec(1);
		for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
			_frame();
		}
		CHECK(request->is_running());
		CHECK(request->get_completed_count() > 0);
		request->cancel();
		_frame();

		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, records + "<record process_priority=\"x\"/>" + "</items>");
		request = XMLDeserializer::request_deserialize_from_file_into(path, nodes);
		CHECK(_wait(request));
		CHECK(request->get_error() == ERR_INVALID_DATA);
		TestFailedSaves::store_text(path, "<data><entry key=\"a\" process_priority=\"1\"/><entry key=\"b\" process_priority=\"x\"/></data>");
		request = XMLDeserializer::request_deserialize_from_file_into(path, by_name);
		CHECK(_wait(request));
		CHECK(request->get_error() == ERR_INVALID_DATA);
		ERR_PRINT_ON;
		request.unref();
		_frame();
		CHECK(nodes.is_empty());
		CHECK(by_name.is_empty());
	}
	CHECK(ObjectDB::get_object_count() == before);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

} // namespace TestXML
