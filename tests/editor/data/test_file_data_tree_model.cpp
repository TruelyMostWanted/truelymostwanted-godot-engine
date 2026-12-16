/**************************************************************************/
/*  test_file_data_tree_model.cpp                                         */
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

TEST_FORCE_LINK(test_file_data_tree_model)

#ifdef TOOLS_ENABLED

#include "core/io/data_layout_column.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_tree_model.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, xml.

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestFileDataTreeModel {

// A CSV file with a text; null when the module is off.
static Ref<TextFile> make_csv(const String &p_text) {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	if (csv.is_valid()) {
		csv->set_text(p_text);
		REQUIRE(csv->get_error_message().is_empty());
	}
	return csv;
}

static PackedStringArray path_of(std::initializer_list<String> p_segments) {
	PackedStringArray path;
	for (const String &segment : p_segments) {
		path.push_back(segment);
	}
	return path;
}

// The model of a text read by the registered format called `p_format`.
static FileDataTreeModel make_model(const String &p_format, const String &p_text) {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats);
	FileDataTreeModel model;
	model.setup(formats->get_format(p_format), p_text);
	REQUIRE(model.is_valid());
	return model;
}

// The text after an edit of the model.
static String edit_text(const String &p_format, const String &p_text, const Dictionary &p_edit) {
	const Ref<DataResult> result = EditorDataFormats::get_singleton()->get_format(p_format)->edit_text(p_text, p_edit);
	REQUIRE(result.is_valid());
	REQUIRE(result->get_error() == OK);
	return result->get_value();
}

static Ref<JSON> make_json(const String &p_text) {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(p_text, true) == OK);
	json->set_path_cache("res://test_file_data_tree_model.json");
	return json;
}

TEST_CASE("[FileDataTreeModel] A CSV is no tree file, a JSON is") {
	const Ref<TextFile> csv = make_csv(String());
	csv->set_path_cache("res://test_file_data_tree_model.csv");
	CHECK_FALSE(FileDataTreeModel::is_tree_file(csv));
	CHECK_FALSE(FileDataTreeModel::is_tree_file(Ref<Resource>()));
	const Ref<JSON> json = make_json(R"({"a": 1})");
	CHECK(FileDataTreeModel::is_tree_file(json));
	CHECK(FileDataTreeModel::get_format_of(json).is_valid());
	CHECK(FileDataTreeModel::get_format_of(csv).is_null());
}

TEST_CASE("[FileDataTreeModel][JSON] A whole number stays an int for edits, copy and type changes") {
	const String text = R"({"hp": 3, "speed": 2.0})";
	const FileDataTreeModel model = make_model("JSON", text);
	const Variant hp = model.get_value(path_of({ "hp" }));
	CHECK(hp.get_type() == Variant::INT);
	CHECK(String(hp) == "3");
	CHECK(model.get_value(path_of({ "speed" })).get_type() == Variant::FLOAT);
	Variant value;
	REQUIRE(FileDataTreeModel::parse_value("9", hp.get_type(), value));
	const FileDataTreeModel edited = make_model("JSON", edit_text("JSON", text, model.make_set_value(path_of({ "hp" }), value)));
	CHECK(edited.get_value(path_of({ "hp" })).get_type() == Variant::INT);
	CHECK(edited.get_value(path_of({ "hp" })) == Variant(9));
}

TEST_CASE("[FileDataTreeModel][JSON] Objects and lists of objects are nodes, the rest are attributes") {
	const FileDataTreeModel model = make_model("JSON", R"({"name": "Ada", "hp": 3, "speed": 2.5, "alive": true, "tags": ["a", "b"], "position": {"x": 4.0, "y": 2.0}, "items": [{"id": 1}, {"id": 2}]})");

	// The root holds five attributes (a short list is one of them) and two nodes.
	Vector<FileDataTreeModel::Attribute> attributes;
	model.get_attributes(PackedStringArray(), attributes);
	REQUIRE(attributes.size() == 5);
	CHECK(attributes[0].name == "name");
	CHECK(attributes[0].type == Variant::STRING);
	CHECK(attributes[1].type == Variant::INT);
	CHECK(attributes[2].type == Variant::FLOAT);
	CHECK(attributes[3].type == Variant::BOOL);
	CHECK(attributes[4].name == "tags");
	CHECK(attributes[4].type == Variant::ARRAY);

	LocalVector<FileDataTreeModel::Entry> nodes;
	model.get_nodes(PackedStringArray(), nodes);
	REQUIRE(nodes.size() == 2u);
	CHECK(nodes[0].key == "position");
	CHECK(nodes[0].kind == FileDataTreeModel::NODE_KIND_NAMED);
	CHECK(nodes[1].key == "items");
	CHECK(nodes[1].kind == FileDataTreeModel::NODE_KIND_INDEXED);

	// A list of objects is a node with numbered children; each child is a node with an attribute.
	LocalVector<FileDataTreeModel::Entry> items;
	model.get_nodes(path_of({ "items" }), items);
	REQUIRE(items.size() == 2u);
	CHECK(items[1].segment == "1");
	Vector<FileDataTreeModel::Attribute> item_attributes;
	model.get_attributes(path_of({ "items", "1" }), item_attributes);
	REQUIRE(item_attributes.size() == 1);
	CHECK(item_attributes[0].value == Variant(2));

	// position, items, items/0, items/1: the nodes of the file, the nested ones too.
	CHECK(model.count_nodes(PackedStringArray()) == 4);
	CHECK(model.count_nodes(path_of({ "items" })) == 2);
	CHECK(model.has_nodes(PackedStringArray()));
	CHECK_FALSE(model.has_nodes(path_of({ "position" })));
	CHECK(model.is_record_list(path_of({ "items" })));
	CHECK_FALSE(model.is_record_list(path_of({ "position" })));
}

TEST_CASE("[FileDataTreeModel][INI] Sections are nodes and keys are attributes") {
	const FileDataTreeModel model = make_model("INI", "volume=3\n[player]\nname=Ada\n[player/position]\nx=4.0\ngrounded=true\n");

	Vector<FileDataTreeModel::Attribute> top;
	model.get_attributes(PackedStringArray(), top);
	REQUIRE(top.size() == 1);
	CHECK(top[0].name == "volume");

	LocalVector<FileDataTreeModel::Entry> nodes;
	model.get_nodes(PackedStringArray(), nodes);
	REQUIRE(nodes.size() == 1u);
	CHECK(nodes[0].key == "player");
	Vector<FileDataTreeModel::Attribute> position;
	model.get_attributes(path_of({ "player", "position" }), position);
	REQUIRE(position.size() == 2);
	CHECK(position[0].type == Variant::FLOAT);
	CHECK(position[1].type == Variant::BOOL);
	CHECK(model.count_nodes(PackedStringArray()) == 2);
	CHECK(model.format_path(path_of({ "player", "name" })) == "[player] name");
	CHECK(model.format_path(path_of({ "player", "position", "x" })) == "[player/position] x");
	CHECK(model.format_path(path_of({ "player", "position" })) == "[player/position]");
}

TEST_CASE("[FileDataTreeModel][XML] An attribute and a text-only child element are attributes of the element") {
	const FileDataTreeModel model = make_model("XML", R"(<npc id="7"><name>Ada</name><stats><hp>3</hp></stats></npc>)");

	Vector<FileDataTreeModel::Attribute> attributes;
	model.get_attributes(path_of({ "0" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[1].name == "name");
	CHECK(attributes[1].value == Variant("Ada"));
	LocalVector<FileDataTreeModel::Entry> nodes;
	model.get_nodes(path_of({ "0" }), nodes);
	REQUIRE(nodes.size() == 1u);
	CHECK(nodes[0].key == "stats");
}

TEST_CASE("[FileDataTreeModel][XML] A new or empty element has a row in the tree and takes a text in the list (#879)") {
	const FileDataTreeModel model = make_model("XML", "<npc>\n\t<name>Ada</name>\n</npc>\n");
	const String text = edit_text("XML", model.get_source(), model.make_add_container(path_of({ "0" }), "gear", FileDataTreeModel::NODE_KIND_NAMED));
	CHECK(text.contains("<gear/>"));
	const FileDataTreeModel added = make_model("XML", text);
	LocalVector<FileDataTreeModel::Entry> nodes;
	added.get_nodes(path_of({ "0" }), nodes);
	REQUIRE(nodes.size() == 1u);
	CHECK(nodes[0].key == "gear");
	const PackedStringArray gear = path_of({ "0", nodes[0].segment });
	Vector<FileDataTreeModel::Attribute> attributes;
	added.get_attributes(path_of({ "0" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[1].name == "gear");
	CHECK(attributes[1].value == Variant(""));
	CHECK(edit_text("XML", text, added.make_set_value(gear, "Bow")).contains("<gear>Bow</gear>"));
	CHECK(edit_text("XML", text, added.make_add_container(gear, "ring", FileDataTreeModel::NODE_KIND_NAMED)).contains("<ring/>"));
}

TEST_CASE("[FileDataTreeModel][XML] The own text of an element is an attribute next to its attributes") {
	const FileDataTreeModel model = make_model("XML", R"(<npc id="7">Ada<stats><hp>3</hp></stats></npc>)");
	Vector<FileDataTreeModel::Attribute> attributes;
	model.get_attributes(path_of({ "0" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[0].segment == "@id");
	CHECK(attributes[1].segment == "0"); // The text is the first child of the element.
	CHECK(attributes[1].name == "#text");
	CHECK(attributes[1].value == Variant("Ada"));
	LocalVector<FileDataTreeModel::Entry> nodes;
	model.get_nodes(path_of({ "0" }), nodes);
	REQUIRE(nodes.size() == 1u);
	CHECK(nodes[0].key == "stats");
}

TEST_CASE("[FileDataTreeModel] A DataLayout gives the types, refuses a value that does not fit and fills a new entry") {
	const String text = R"({"units": [{"hp": "3", "name": "Ada"}]})";
	const FileDataTreeModel model = make_model("JSON", text);
	Ref<DataLayout> layout;
	layout.instantiate();
	TypedArray<DataLayoutColumn> columns;
	for (int i = 0; i < 2; i++) {
		Ref<DataLayoutColumn> column;
		column.instantiate();
		column->set_name(i == 0 ? "hp" : "name");
		column->set_value_type(i == 0 ? Variant::INT : Variant::STRING);
		columns.push_back(column);
	}
	layout->set_columns(columns);

	// L1: without a layout the text "3" is a String; with it the Type column is int.
	Vector<FileDataTreeModel::Attribute> attributes;
	model.get_attributes(path_of({ "units", "0" }), attributes);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[0].type == Variant::STRING);
	attributes.clear();
	model.get_attributes(path_of({ "units", "0" }), attributes, layout);
	REQUIRE(attributes.size() == 2);
	CHECK(attributes[0].type == Variant::INT);
	CHECK(attributes[0].value == Variant(3));
	CHECK(attributes[1].type == Variant::STRING);

	// L3a: a value that does not fit the layout type is refused with the reason; a fitting one reads as the type.
	Variant value;
	const String refusal = FileDataTreeModel::read_typed_value(layout, "hp", "3", "abc", value);
	CHECK(refusal.contains("abc"));
	CHECK(refusal.contains("int"));
	CHECK(FileDataTreeModel::read_typed_value(layout, "hp", "3", "7", value).is_empty());
	CHECK(value == Variant(7));
	CHECK(FileDataTreeModel::read_typed_value(Ref<DataLayout>(), "hp", "3", "abc", value).is_empty()); // Without a layout the String takes it.
	CHECK_FALSE(FileDataTreeModel::read_typed_value(Ref<DataLayout>(), "hp", 3, "abc", value).is_empty());

	// L2: a new entry of the list starts with all variables of the layout.
	const Dictionary record = FileDataTreeModel::make_record(layout);
	REQUIRE(record.size() == 2);
	CHECK(record["hp"] == Variant(0));
	CHECK(record["name"] == Variant(String()));
	const FileDataTreeModel added = make_model("JSON", edit_text("JSON", text, model.make_add_value(path_of({ "units" }), String(), record)));
	CHECK(added.get_child_count(path_of({ "units" })) == 2);
	CHECK(added.get_value(path_of({ "units", "1", "hp" })) == Variant(0));
	CHECK(added.get_value(path_of({ "units", "1", "name" })) == Variant(String()));
	CHECK(FileDataTreeModel::make_record(Ref<DataLayout>()).is_empty());
}

TEST_CASE("[FileDataTreeModel][INI] Search goes to the node and the attribute, and says when nothing matches") {
	const FileDataTreeModel model = make_model("INI", "[knight]\nhp=100\nname=\"Sir\"\n[archer]\nhp=80\n");
	PackedStringArray node;
	String attribute;
	// A value: its node, with the attribute that holds it selected.
	REQUIRE(model.find_match("100", 0, node, attribute));
	CHECK(node == path_of({ "knight" }));
	CHECK(attribute == "hp");
	// A node name: the node itself, no attribute.
	REQUIRE(model.find_match("archer", 0, node, attribute));
	CHECK(node == path_of({ "archer" }));
	CHECK(attribute.is_empty());
	// Enter again goes on and wraps around: `hp` is in both sections.
	REQUIRE(model.find_match("hp", 1, node, attribute));
	CHECK(node == path_of({ "archer" }));
	REQUIRE(model.find_match("hp", 2, node, attribute));
	CHECK(node == path_of({ "knight" }));
	CHECK_FALSE(model.find_match("dragon", 0, node, attribute));

	FileDataTreeModel::Attribute hp;
	hp.name = "hp";
	hp.value = 100;
	CHECK(FileDataTreeModel::attribute_matches(hp, "10"));
	CHECK(FileDataTreeModel::attribute_matches(hp, ""));
	CHECK_FALSE(FileDataTreeModel::attribute_matches(hp, "archer"));
}

TEST_CASE("[FileDataTreeModel] Deleting a node with children asks first") {
	const FileDataTreeModel model = make_model("JSON", R"({"knight": {"hp": 3, "gear": {"sword": 1}}, "empty": {}})");
	const String question = model.get_delete_question(path_of({ "knight" }));
	CHECK(question.contains("knight"));
	CHECK(question.contains("2"));
	CHECK(model.get_delete_question(path_of({ "empty" })).is_empty());
	CHECK(model.get_delete_question(PackedStringArray()).is_empty());
}

TEST_CASE("[FileDataTreeModel] Values read as text and typed text becomes a value") {
	CHECK(FileDataTreeModel::get_value_text(4.0) == "4.0");
	CHECK(FileDataTreeModel::get_value_text(2.5) == "2.5");
	CHECK(FileDataTreeModel::get_value_text(3) == "3");
	CHECK(FileDataTreeModel::get_value_text(true) == String(U"\u2611"));
	CHECK(FileDataTreeModel::get_value_text(false) == String(U"\u2610"));
	CHECK(FileDataTreeModel::get_value_text(Variant()) == "null");
	CHECK(FileDataTreeModel::get_value_text(Array({ "a", 1 })) == "[\"a\",1]");

	Variant value;
	CHECK(FileDataTreeModel::parse_value(" 12 ", Variant::INT, value));
	CHECK(value == Variant(12));
	CHECK_FALSE(FileDataTreeModel::parse_value("1.5", Variant::INT, value));
	CHECK(FileDataTreeModel::parse_value("1.5", Variant::FLOAT, value));
	CHECK(value == Variant(1.5));
	CHECK(FileDataTreeModel::parse_value("TRUE", Variant::BOOL, value));
	CHECK(value == Variant(true));
	CHECK_FALSE(FileDataTreeModel::parse_value("maybe", Variant::BOOL, value));
	CHECK(FileDataTreeModel::parse_value(" keep spaces ", Variant::STRING, value));
	CHECK(value == Variant(" keep spaces "));
	CHECK(FileDataTreeModel::parse_value("[1, 2]", Variant::ARRAY, value));
	CHECK(Array(value).size() == 2);
	CHECK_FALSE(FileDataTreeModel::parse_value("{}", Variant::ARRAY, value));
}

TEST_CASE("[FileDataTreeModel] A type change keeps what can be kept") {
	Variant value;
	CHECK(FileDataTreeModel::convert_value("42", Variant::INT, value));
	CHECK(value == Variant(42));
	CHECK_FALSE(FileDataTreeModel::convert_value("abc", Variant::INT, value));
	CHECK(FileDataTreeModel::convert_value(3, Variant::FLOAT, value));
	CHECK(value.get_type() == Variant::FLOAT);
	CHECK(FileDataTreeModel::convert_value(1.9, Variant::STRING, value));
	CHECK(value == Variant("1.9"));
	CHECK(FileDataTreeModel::convert_value(true, Variant::INT, value));
	CHECK(value == Variant(1));
	CHECK(FileDataTreeModel::convert_value("x", Variant::ARRAY, value));
	CHECK(Array(value).size() == 1);
	CHECK(FileDataTreeModel::convert_value("x", Variant::NIL, value));
	CHECK(value.get_type() == Variant::NIL);
}

TEST_CASE("[FileDataTreeModel] New names are unique and long file names shorten in the middle") {
	const FileDataTreeModel model = make_model("JSON", R"({"node": 1, "node_2": 2})");
	CHECK(model.get_unique_name(PackedStringArray(), "other") == "other");
	CHECK(model.get_unique_name(PackedStringArray(), "node") == "node_3");

	CHECK(FileDataTreeModel::elide_middle("config.ini", 20) == "config.ini");
	const String elided = FileDataTreeModel::elide_middle("a_very_long_statistics_file.json", 16);
	CHECK(elided.length() == 16);
	CHECK(elided.ends_with(".json"));
	CHECK(elided.begins_with("a_very"));
	CHECK(elided.contains_char(0x2026));
}

TEST_CASE("[FileDataTreeModel] The Edit Anyway question names the node whose comments may change") {
	const String whole = FileDataTreeModel::get_comment_question("units.toml", 3);
	CHECK(whole.contains("units.toml"));
	CHECK(whole.contains("3 comments"));
	CHECK(whole.contains("Edit Anyway"));
	const String value = FileDataTreeModel::get_comment_question("units.toml", 3, "[stats.knight]");
	CHECK(value.contains("cannot be replaced on its own"));
	CHECK(value.contains("The comments of [stats.knight] may change"));
	CHECK(value.contains("3 comments"));
	CHECK(value.contains("Edit Anyway"));
}

} // namespace TestFileDataTreeModel

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
