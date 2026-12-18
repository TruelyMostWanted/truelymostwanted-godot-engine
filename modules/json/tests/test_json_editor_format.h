/**************************************************************************/
/*  test_json_editor_format.h                                             */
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

#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

namespace TestJSONEditorFormat {

static Ref<EditorDataFormat> get_format() {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	return formats ? formats->get_format("JSON") : Ref<EditorDataFormat>();
}

static PackedStringArray path_of(std::initializer_list<String> p_segments) {
	PackedStringArray path;
	for (const String &segment : p_segments) {
		path.push_back(segment);
	}
	return path;
}

static String edit(const Ref<EditorDataFormat> &p_format, const String &p_text, const String &p_action, const PackedStringArray &p_path, const String &p_key = String(), const Variant &p_value = Variant(), int p_index = -1) {
	const Ref<DataResult> result = p_format->edit_text(p_text, EditorDataFormat::make_edit(p_action, p_path, p_key, p_value, p_index));
	REQUIRE(result.is_valid());
	CHECK(result->get_error() == OK);
	return result->get_value();
}

// Spelling that the serializer would change: `1.50`, `1e3`, a tab indent.
static const char *fixture = "{\n\t\"name\": \"knight\",\n\t\"hp\": 1.50,\n\t\"big\": 1e3,\n\t\"tags\": [\"a\", \"b\"],\n\t\"stats\": {\n\t\t\"atk\": 5,\n\t\t\"def\": 2\n\t}\n}\n";

TEST_CASE("[EditorDataFormat][JSON] The module registers the format with its ending") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	CHECK(format->get_format_name() == "JSON");
	CHECK(format->nests());
	CHECK(format->handles_file("res://data/items.json"));
	CHECK_FALSE(format->handles_file("res://data/items.toml"));
	CHECK(format->create_options().is_valid());
}

TEST_CASE("[EditorDataFormat][JSON] The tree comes from the unsaved text") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	const Dictionary tree = format->get_tree_from_text("{\"a\": [1, 2], \"b\": {\"c\": true}}");
	REQUIRE(tree.has("a"));
	CHECK(Array(tree["a"]).size() == 2);
	CHECK(bool(Dictionary(tree["b"])["c"]));
	ERR_PRINT_OFF;
	CHECK(format->get_tree_from_text("{\"a\": ").get_type() == Variant::NIL);
	ERR_PRINT_ON;
}

TEST_CASE("[EditorDataFormat][JSON] Set value changes only the value in the text") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	const String text = fixture;
	const String changed = edit(format, text, EditorDataFormat::ACTION_SET_VALUE, path_of({ "name" }), String(), "mage");
	CHECK(changed == text.replace("\"knight\"", "\"mage\""));
	const String deep = edit(format, text, EditorDataFormat::ACTION_SET_VALUE, path_of({ "stats", "atk" }), String(), 9);
	CHECK(deep == text.replace("\"atk\": 5", "\"atk\": 9"));
	const String list = edit(format, text, EditorDataFormat::ACTION_SET_VALUE, path_of({ "tags", "1" }), String(), "z");
	CHECK(list == text.replace("\"b\"]", "\"z\"]"));
}

TEST_CASE("[EditorDataFormat][JSON] Add, rename, remove and move keep the rest of the text") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	const String text = fixture;
	const String added = edit(format, text, EditorDataFormat::ACTION_ADD_VALUE, path_of({ "stats" }), "spd", 3);
	CHECK(added == text.replace("\"def\": 2\n", "\"def\": 2,\n\t\t\"spd\": 3\n"));
	const String renamed = edit(format, text, EditorDataFormat::ACTION_RENAME, path_of({ "stats", "def" }), "armor");
	CHECK(renamed == text.replace("\"def\"", "\"armor\""));
	const String removed = edit(format, text, EditorDataFormat::ACTION_REMOVE, path_of({ "big" }));
	CHECK(removed == text.replace("\t\"big\": 1e3,\n", ""));
	const String moved = edit(format, text, EditorDataFormat::ACTION_MOVE, path_of({ "stats", "def" }), String(), Variant(), 0);
	CHECK(moved == text.replace("\"atk\": 5,\n\t\t\"def\": 2", "\"def\": 2,\n\t\t\"atk\": 5"));
}

TEST_CASE("[EditorDataFormat][JSON] An edit that does not fit gives an error and no text") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	const String text = fixture;
	CHECK(format->edit_text(text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path_of({ "missing" }), String(), 1))->get_error() != OK);
	CHECK(format->edit_text(text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_RENAME, path_of({ "tags", "0" }), "x"))->get_error() != OK);
	CHECK(format->edit_text(text, EditorDataFormat::make_edit("explode", path_of({ "name" })))->get_error() != OK);
	CHECK(format->edit_text(text, Dictionary())->get_error() == ERR_INVALID_PARAMETER);
}

TEST_CASE("[EditorDataFormat][JSON] Write and read a file as plain values") {
	const Ref<EditorDataFormat> format = get_format();
	REQUIRE(format.is_valid());
	const String path = "user://json_editor_format_test.json";
	Dictionary values;
	values["name"] = "knight";
	values["hp"] = 12;
	const Ref<DataResult> written = format->write_file(path, values);
	REQUIRE(written.is_valid());
	CHECK(written->get_error() == OK);
	const Ref<DataResult> read = format->read_file(path);
	REQUIRE(read.is_valid());
	CHECK(read->get_error() == OK);
	const Dictionary back = read->get_value();
	CHECK(String(back["name"]) == "knight");
	CHECK(int(back["hp"]) == 12);
	CHECK(Dictionary(format->get_tree(path)).has("name"));
	DirAccess::remove_absolute(path);
	CHECK(format->get_tree(path).get_type() == Variant::NIL);
}

} // namespace TestJSONEditorFormat

#endif // TOOLS_ENABLED
