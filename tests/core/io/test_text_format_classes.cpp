/**************************************************************************/
/*  test_text_format_classes.cpp                                          */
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

TEST_FORCE_LINK(test_text_format_classes)

#include "core/io/csv_text.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/serializer_options.h"
#include "core/object/class_db.h"
#include "core/variant/typed_array.h"

namespace TestTextFormatClasses {

class FormatClassItem : public Resource {
	GDCLASS(FormatClassItem, Resource);

	String title;
	int64_t level = 1;
	Vector2 offset;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &FormatClassItem::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &FormatClassItem::get_title);
		ClassDB::bind_method(D_METHOD("set_level", "value"), &FormatClassItem::set_level);
		ClassDB::bind_method(D_METHOD("get_level"), &FormatClassItem::get_level);
		ClassDB::bind_method(D_METHOD("set_offset", "value"), &FormatClassItem::set_offset);
		ClassDB::bind_method(D_METHOD("get_offset"), &FormatClassItem::get_offset);

		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "level"), "set_level", "get_level");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "offset"), "set_offset", "get_offset");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_level(int64_t p_value) { level = p_value; }
	int64_t get_level() const { return level; }
	void set_offset(const Vector2 &p_value) { offset = p_value; }
	Vector2 get_offset() const { return offset; }
};

class FormatClassList : public Resource {
	GDCLASS(FormatClassList, Resource);

	TypedArray<FormatClassItem> items;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_items", "value"), &FormatClassList::set_items);
		ClassDB::bind_method(D_METHOD("get_items"), &FormatClassList::get_items);

		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items", PROPERTY_HINT_ARRAY_TYPE, "FormatClassItem"), "set_items", "get_items");
	}

public:
	void set_items(const TypedArray<FormatClassItem> &p_value) { items = p_value; }
	TypedArray<FormatClassItem> get_items() const { return items; }
};

static Dictionary read_ini(const String &p_text) {
	Dictionary data;
	String error;
	int line = 0;
	CHECK_MESSAGE(ResourceTreeMapper::read_ini_values(p_text, data, error, line) == OK, error);
	return data;
}

TEST_CASE("[ResourceTreeMapper] INI values: sections, keys before the first section and typed values") {
	const String text = "; comment\ntop=1\n\n[player]\nname=\"Ann\"\npos=Vector2(1, 2)\nplain=just text\nflags=[1, 2]\n\n[player]\nlevel=3\n";
	const Dictionary data = read_ini(text);
	CHECK(Dictionary(data[""])["top"] == Variant(1));
	const Dictionary player = data["player"];
	CHECK(player["name"] == "Ann");
	CHECK(player["pos"] == Variant(Vector2(1, 2)));
	CHECK(player["plain"] == "just text");
	CHECK(player["level"] == Variant(3)); // Repeated sections are merged.
	CHECK(player.size() == 5);
}

TEST_CASE("[ResourceTreeMapper] INI values: written and read again, typed and plain") {
	Dictionary data;
	Dictionary global;
	global["version"] = 2;
	data[""] = global;
	Dictionary audio;
	audio["volume"] = 0.5;
	audio["device"] = "Speakers (USB)";
	audio["mute"] = false;
	data["audio"] = audio;
	Dictionary video;
	video["size"] = Vector2i(1280, 720);
	data["video"] = video;

	String typed;
	String error;
	REQUIRE(ResourceTreeMapper::write_ini_values(data, ResourceTreeMapper::Options(), typed, error) == OK);
	CHECK(typed.begins_with("version=2\n"));
	CHECK(typed.contains("[audio]\n"));
	CHECK(typed.contains("device=\"Speakers (USB)\""));
	CHECK(read_ini(typed) == data);

	ResourceTreeMapper::Options plain;
	plain.ini_plain_values = true;
	String plain_text;
	REQUIRE(ResourceTreeMapper::write_ini_values(data, plain, plain_text, error) == OK);
	CHECK(plain_text.contains("mute=false"));
	const Dictionary plain_data = read_ini(plain_text);
	CHECK(Dictionary(plain_data["audio"])["device"] == "Speakers (USB)");
	CHECK(Dictionary(plain_data["audio"])["volume"] == Variant(0.5));
	CHECK(plain_data == data);
}

TEST_CASE("[ResourceTreeMapper] INI values: errors with line numbers") {
	Dictionary data;
	String error;
	int line = 0;
	CHECK(ResourceTreeMapper::read_ini_values("a=1\n[broken\n", data, error, line) == ERR_PARSE_ERROR);
	CHECK(line == 2);
	CHECK(ResourceTreeMapper::read_ini_values("[s]\nno value here\n", data, error, line) == ERR_PARSE_ERROR);
	CHECK(line == 2);
	CHECK_FALSE(error.is_empty());

	Dictionary invalid;
	invalid["section"] = 5;
	String text;
	CHECK(ResourceTreeMapper::write_ini_values(invalid, ResourceTreeMapper::Options(), text, error) == ERR_INVALID_DATA);
}

TEST_CASE("[CSVText] Cells with separators, quotes and line breaks") {
	Vector<Vector<String>> rows;
	String error;
	int line = 0;
	REQUIRE(CSVText::parse_rows("name;note\nAnn;\"a; b\"\r\n007;\"line\nbreak \"\"quoted\"\"\"\n\nCleo\n", ';', rows, error, line) == OK);
	REQUIRE(rows.size() == 4);
	CHECK(rows[1] == Vector<String>{ "Ann", "a; b" });
	CHECK(rows[2] == Vector<String>{ "007", "line\nbreak \"quoted\"" });
	CHECK(rows[3] == Vector<String>{ "Cleo" });
	CHECK(CSVText::write_row(rows[1], ';') == "Ann;\"a; b\"\n");
	CHECK(CSVText::write_row(rows[2], ';') == "007;\"line\nbreak \"\"quoted\"\"\"\n");
	CHECK(CSVText::write_row({ "a", "b c", "" }, '\t') == "a\tb c\t\n");
	// A row of one empty cell is no blank line.
	CHECK(CSVText::write_row({ "" }, ',') == "\"\"\n");
	CHECK(CSVText::parse_rows("a\n\"\"\nb\n", ',').size() == 3);

	CHECK(CSVText::parse_rows("a,b\n1,2\n3,\"open\n", ',', rows, error, line) == ERR_PARSE_ERROR);
	CHECK(line == 3);
	CHECK_FALSE(error.is_empty());
}

} // namespace TestTextFormatClasses
