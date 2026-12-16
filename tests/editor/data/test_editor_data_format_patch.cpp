/**************************************************************************/
/*  test_editor_data_format_patch.cpp                                     */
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

TEST_FORCE_LINK(test_editor_data_format_patch)

#ifdef TOOLS_ENABLED

#include "core/os/os.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

#include "modules/modules_enabled.gen.h" // For ini, xml.

#if defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestEditorDataFormatPatch {

static Ref<EditorDataFormat> get_format(const String &p_name) {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	return formats ? formats->get_format(p_name) : Ref<EditorDataFormat>();
}

static PackedStringArray path_of(std::initializer_list<const char *> p_segments) {
	PackedStringArray path;
	for (const char *segment : p_segments) {
		path.push_back(segment);
	}
	return path;
}

// The text after one edit; the edit must be done and keep the text as it was written (no warning).
static String edit_text(const Ref<EditorDataFormat> &p_format, const String &p_text, const String &p_action, const PackedStringArray &p_path, const String &p_key = String(), const Variant &p_value = Variant(), int p_index = -1) {
	const Ref<DataResult> result = p_format->edit_text(p_text, EditorDataFormat::make_edit(p_action, p_path, p_key, p_value, p_index));
	REQUIRE(result.is_valid());
	REQUIRE(result->get_error() == OK);
	CHECK(result->get_warnings().is_empty());
	return result->get_value();
}

// Comments above keys and headers, a section with a sub-section name, a file comment above the first header.
static const char *commented_text = "; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n";

TEST_CASE("[EditorDataFormat][INI][Patch] Moving a key keeps its comment and the other lines") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());

	// After the last key: the comment above hp goes with it.
	String text = edit_text(format, commented_text, "move", path_of({ "player", "hp" }), String(), Variant(), 2);
	CHECK(text == "; Game settings\n[player]\n; Display name\nname=\"Knight\"\nmana=5\n; Health points\nhp=100\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n");

	// Already there: the text stays.
	CHECK(edit_text(format, text, "move", path_of({ "player", "name" }), String(), Variant(), 0) == text);

	// Before the first key.
	text = edit_text(format, text, "move", path_of({ "player", "mana" }), String(), Variant(), 0);
	CHECK(text.begins_with("; Game settings\n[player]\nmana=5\n; Display name\nname=\"Knight\"\n; Health points\nhp=100\n\n"));
}

TEST_CASE("[EditorDataFormat][INI][Patch] Moving a section takes its comments, the blank lines stay in their places") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());

	const String moved = edit_text(format, commented_text, "move", path_of({ "enemy" }), String(), Variant(), 0);
	CHECK(moved == "[enemy]\nhp=10\n\n; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n");
	// Back to the end: the text of the start.
	CHECK(edit_text(format, moved, "move", path_of({ "enemy" }), String(), Variant(), 2) == commented_text);
}

TEST_CASE("[EditorDataFormat][INI][Patch] Moving keys and sections keeps CRLF line endings") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());
	String text = edit_text(format, "[a]\r\nx=1\r\ny=2\r\n\r\n[b]\r\nz=3\r\n", "move", path_of({ "a", "y" }), String(), Variant(), 0);
	CHECK(text == "[a]\r\ny=2\r\nx=1\r\n\r\n[b]\r\nz=3\r\n");
	text = edit_text(format, text, "move", path_of({ "a" }), String(), Variant(), 1);
	CHECK(text == "[b]\r\nz=3\r\n\r\n[a]\r\ny=2\r\nx=1\r\n");
}

TEST_CASE("[EditorDataFormat][INI][Patch] Moving a key before the first section") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());
	CHECK(edit_text(format, "; Version\nversion=2\nname=\"x\"\n\n[a]\nk=1\n", "move", path_of({ "name" }), String(), Variant(), 0) == "name=\"x\"\n; Version\nversion=2\n\n[a]\nk=1\n");
}

TEST_CASE("[EditorDataFormat][INI][Patch] Value, key and section edits keep the comments") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());
	String text = edit_text(format, commented_text, "set_value", path_of({ "player", "hp" }), String(), 90);
	CHECK(text.contains("; Health points\nhp=90\n"));
	text = edit_text(format, text, "rename", path_of({ "player", "hp" }), "health");
	CHECK(text.contains("; Health points\nhealth=90\n"));
	text = edit_text(format, text, "add_value", path_of({ "player" }), "level", 3);
	CHECK(text.contains("mana=5\nlevel=3\n"));
	text = edit_text(format, text, "remove", path_of({ "player", "mana" }));
	CHECK(text.contains("name=\"Knight\"\nlevel=3\n"));
	text = edit_text(format, text, "rename", path_of({ "enemy" }), "boss");
	CHECK(text.ends_with("[boss]\nhp=10\n"));
	CHECK(text.begins_with("; Game settings\n[player]\n; Health points\n"));

	// The same value is no change of the text.
	CHECK(edit_text(format, text, "set_value", path_of({ "player", "level" }), String(), 3) == text);
}

TEST_CASE("[EditorDataFormat][INI][Patch] Moving a section of a big file") {
	const Ref<EditorDataFormat> format = get_format("INI");
	REQUIRE(format.is_valid());
	String text = "; The file\n";
	for (int i = 0; i < 2000; i++) {
		text += vformat("; Section %d\n[section%d]\nkey=%d\nname=\"Item %d\"\n\n", i, i, i, i);
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	const String moved = edit_text(format, text, "move", path_of({ "section1999" }), String(), Variant(), 0);
	const uint64_t move_time = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(moved.begins_with("; Section 1999\n[section1999]\nkey=1999\n"));
	CHECK(moved.contains("; The file\n; Section 0\n[section0]\n"));
	print_line(vformat("INI move in a file of 2000 sections: %d ms", (int)(move_time / 1000)));
}

static const char *xml_text = "<?xml version=\"1.0\"?>\n<!-- head -->\n<npc id=\"7\"   rank='2'>\n    <name>Ada</name>\n    <!-- tail -->\n</npc>\n";

TEST_CASE("[EditorDataFormat][XML][Patch] A value edit replaces only the value, comments and layout stay") {
	const Ref<EditorDataFormat> format = get_format("XML");
	REQUIRE(format.is_valid());
	const String text = xml_text;
	const PackedStringArray id = path_of({ "attributes", "id" });
	const PackedStringArray name = path_of({ "children", "0", "children", "0" });
	const PackedStringArray rank = path_of({ "attributes", "rank" });

	String edited = edit_text(format, text, "set_value", id, String(), "8");
	CHECK(edited == text.replace("id=\"7\"", "id=\"8\""));
	edited = edit_text(format, edited, "set_value", name, String(), "Bo & Co");
	CHECK(edited == text.replace("id=\"7\"", "id=\"8\"").replace("<name>Ada</name>", "<name>Bo &amp; Co</name>"));
	edited = edit_text(format, edited, "set_value", rank, String(), "3");
	CHECK(edited.contains("rank='3'"));

	// The inverse edits give the text back.
	edited = edit_text(format, edited, "set_value", id, String(), "7");
	edited = edit_text(format, edited, "set_value", name, String(), "Ada");
	edited = edit_text(format, edited, "set_value", rank, String(), "2");
	CHECK(edited == text);
}

TEST_CASE("[EditorDataFormat][XML][Patch] The root element is never deleted or moved") {
	const Ref<EditorDataFormat> format = get_format("XML");
	REQUIRE(format.is_valid());
	const String text = xml_text;
	const PackedStringArray root;
	for (const Dictionary &edit : { EditorDataFormat::make_edit("remove", root), EditorDataFormat::make_edit("move", root, String(), Variant(), 0) }) {
		const Ref<DataResult> result = format->edit_text(text, edit);
		REQUIRE(result.is_valid());
		CHECK(result->get_error() == ERR_INVALID_PARAMETER);
		CHECK_FALSE(result->get_error_message().is_empty());
	}
}

TEST_CASE("[EditorDataFormat][XML][Patch] A long list: the value of its last element is found too") {
	const Ref<EditorDataFormat> format = get_format("XML");
	REQUIRE(format.is_valid());
	String list = "<units>\n";
	for (int i = 0; i < 100; i++) {
		list += vformat("  <unit id=\"%d\"><name>u%d</name></unit>\n", i, i);
	}
	list += "  <!-- tail -->\n</units>\n";
	String edited = edit_text(format, list, "set_value", path_of({ "children", "99", "attributes", "id" }), String(), "x");
	edited = edit_text(format, edited, "set_value", path_of({ "children", "99", "children", "0", "children", "0" }), String(), "last");
	CHECK(edited == list.replace("id=\"99\"", "id=\"x\"").replace("<name>u99</name>", "<name>last</name>"));
}

} // namespace TestEditorDataFormatPatch

#endif // MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
