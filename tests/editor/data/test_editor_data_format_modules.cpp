/**************************************************************************/
/*  test_editor_data_format_modules.cpp                                   */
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

TEST_FORCE_LINK(test_editor_data_format_modules)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "editor/data/data_text_edit.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_BINARY_LAYOUT_ENABLED
#include "modules/binary_layout/binary_layout.h"
#endif
#ifdef MODULE_PARQUET_ENABLED
#include "core/io/resource_loader.h"
#include "editor/data/editor_data_document.h"

#include "modules/parquet/editor/parquet_table_file.h"
#include "modules/parquet/parquet_options.h"
#endif

namespace TestEditorDataFormatModules {

struct Sample {
	const char *format;
	const char *ending;
	const char *text;
};

// One sample per text format: a small mapping with a number and a text.
static const Sample samples[] = {
	{ "JSON", "json", "{\"name\": \"knight\", \"hp\": 12, \"stats\": {\"atk\": 5}}" },
	{ "INI", "ini", "[core]\nname=\"knight\"\nhp=12\n\n[extra]\nx=1\n" },
	{ "CFG", "cfg", "[core]\nname=\"knight\"\nhp=12\n\n[extra]\nx=1\n" },
	{ "CSV", "csv", "name,hp\nknight,12\nmage,7\n" },
	{ "XML", "xml", "<root><name>knight</name><hp>12</hp></root>" },
#ifdef MODULE_TOML_ENABLED
	{ "TOML", "toml", "name = \"knight\"\nhp = 12\n\n[stats]\natk = 5\n" },
#endif // MODULE_TOML_ENABLED
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "yaml", "name: knight\nhp: 12\nstats:\n  atk: 5\n" },
#endif // MODULE_YAML_ENABLED
};

static Ref<EditorDataFormat> get_format(const String &p_name) {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	return formats ? formats->get_format(p_name) : Ref<EditorDataFormat>();
}

// The path of the first value that is not a container, and how many such values the tree holds.
static bool find_leaf(const Variant &p_node, PackedStringArray &r_path) {
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		for (const Variant &key : dictionary.get_key_list()) {
			r_path.push_back(String(key));
			if (find_leaf(dictionary[key], r_path)) {
				return true;
			}
			r_path.remove_at(r_path.size() - 1);
		}
		return false;
	}
	if (p_node.get_type() == Variant::ARRAY) {
		const Array array = p_node;
		for (int i = 0; i < array.size(); i++) {
			r_path.push_back(itos(i));
			if (find_leaf(array[i], r_path)) {
				return true;
			}
			r_path.remove_at(r_path.size() - 1);
		}
		return false;
	}
	return true;
}

static int count_leaves(const Variant &p_node) {
	int count = 0;
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		for (const Variant &key : dictionary.get_key_list()) {
			count += count_leaves(dictionary[key]);
		}
		return count;
	}
	if (p_node.get_type() == Variant::ARRAY) {
		for (const Variant &item : Array(p_node)) {
			count += count_leaves(item);
		}
		return count;
	}
	return 1;
}

static PackedStringArray missing_path() {
	PackedStringArray path;
	path.push_back("no_such_key");
	path.push_back("deeper");
	return path;
}

static Variant value_at(const Variant &p_node, const PackedStringArray &p_path) {
	Variant node = p_node;
	for (const String &segment : p_path) {
		if (node.get_type() == Variant::DICTIONARY) {
			bool found = false;
			const Dictionary dictionary = node;
			for (const Variant &key : dictionary.get_key_list()) {
				if (String(key) == segment) {
					node = dictionary[key];
					found = true;
					break;
				}
			}
			if (!found) {
				return Variant();
			}
		} else if (node.get_type() == Variant::ARRAY && segment.is_valid_int() && segment.to_int() < Array(node).size()) {
			node = Array(node)[segment.to_int()];
		} else {
			return Variant();
		}
	}
	return node;
}

TEST_CASE("[EditorDataFormat][Modules] Every text format reads a tree and applies a set and a remove edit") {
	for (const Sample &sample : samples) {
		const Ref<EditorDataFormat> format = get_format(sample.format);
		if (format.is_null()) {
			continue; // The module is switched off.
		}
		INFO(String(sample.format));
		CHECK(format->handles_file(String("res://a.") + sample.ending));
		const Variant tree = format->get_tree_from_text(sample.text);
		REQUIRE(tree.get_type() != Variant::NIL);
		PackedStringArray path;
		REQUIRE(find_leaf(tree, path));
		if (String(sample.format) == "XML") {
			path = String("children/0/children/0").split("/"); // The text of the first element, not a tag name.
		}
		const int leaves = count_leaves(tree);

		const Ref<DataResult> set = format->edit_text(sample.text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path, String(), "99"));
		REQUIRE(set.is_valid());
		REQUIRE(set->get_error() == OK);
		const Variant changed = format->get_tree_from_text(set->get_value());
		Variant got = value_at(changed, path);
		if (got.get_type() == Variant::DICTIONARY && Dictionary(got).size() == 1 && Dictionary(got).has("value")) {
			got = Dictionary(got)["value"]; // XML reads the text of an element as its `value`.
		}
		CHECK(String(got) == "99");
		CHECK(count_leaves(changed) == leaves);

		const Ref<DataResult> removed = format->edit_text(sample.text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, path));
		REQUIRE(removed.is_valid());
		REQUIRE(removed->get_error() == OK);
		CHECK(count_leaves(format->get_tree_from_text(removed->get_value())) == leaves - 1);

		ERR_PRINT_OFF;
		CHECK(format->edit_text(sample.text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, missing_path(), String(), 1))->get_error() != OK);
		ERR_PRINT_ON;
	}
}

TEST_CASE("[EditorDataFormat][Modules] Every text format writes and reads a file") {
	for (const Sample &sample : samples) {
		const Ref<EditorDataFormat> format = get_format(sample.format);
		if (format.is_null()) {
			continue;
		}
		INFO(String(sample.format));
		const String path = String("user://editor_format_modules_test.") + sample.ending;
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(sample.text);
		file.unref();
		const Variant tree = format->get_tree(path);
		REQUIRE(tree.get_type() != Variant::NIL);
		const Ref<DataResult> read = format->read_file(path);
		REQUIRE(read.is_valid());
		CHECK(read->get_error() == OK);
		const String written = String("user://editor_format_modules_test_out.") + sample.ending;
		const Ref<DataResult> write = format->write_file(written, read->get_value());
		REQUIRE(write.is_valid());
		CHECK(write->get_error() == OK);
		CHECK(count_leaves(format->get_tree(written)) == count_leaves(tree));
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(written);
	}
}

static String set_in(const char *p_format, const String &p_text, const String &p_path_a, const String &p_path_b, const Variant &p_value) {
	const Ref<EditorDataFormat> format = get_format(p_format);
	REQUIRE(format.is_valid());
	PackedStringArray path;
	path.push_back(p_path_a);
	if (!p_path_b.is_empty()) {
		path.push_back(p_path_b);
	}
	const Ref<DataResult> result = format->edit_text(p_text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path, String(), p_value));
	REQUIRE(result.is_valid());
	CHECK(result->get_error() == OK);
	return result->get_value();
}

TEST_CASE("[EditorDataFormat][TOML] A new value keeps the comments and the lines around it") {
	if (get_format("TOML").is_null()) {
		return;
	}
	const String text = "# the unit\nname = \"knight\" # tail\nhp = 12\n\n[stats]\n# strength\natk = 5\n";
	CHECK(set_in("TOML", text, "hp", "", 13) == text.replace("hp = 12", "hp = 13"));
	CHECK(set_in("TOML", text, "stats", "atk", 6) == text.replace("atk = 5", "atk = 6"));
	CHECK(set_in("TOML", text, "name", "", "mage") == text.replace("\"knight\"", "\"mage\""));
}

TEST_CASE("[EditorDataFormat][YAML] A new value keeps the comments and the lines around it") {
	if (get_format("YAML").is_null()) {
		return;
	}
	const String text = "# the unit\nname: knight # tail\nhp: 12\nstats:\n  # strength\n  atk: 5\n";
	CHECK(set_in("YAML", text, "hp", "", 13) == text.replace("hp: 12", "hp: 13"));
	CHECK(set_in("YAML", text, "stats", "atk", 6) == text.replace("atk: 5", "atk: 6"));
	CHECK(set_in("YAML", text, "name", "", "mage") == text.replace("name: knight", "name: mage"));
}

TEST_CASE("[EditorDataFormat][Markdown] The tree is the outline of the headings and the text has no edits") {
	const Ref<EditorDataFormat> format = get_format("Markdown");
	if (format.is_null()) {
		return;
	}
	CHECK(format->handles_file("res://notes.md"));
	const Dictionary tree = format->get_tree_from_text("# Title\n## A\n## B\n## A\n");
	REQUIRE(tree.has("Title"));
	const Dictionary title = tree["Title"];
	CHECK(title.has("A"));
	CHECK(title.has("B"));
	CHECK(title.has("A (2)"));
	CHECK(format->edit_text("# Title\n", EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, PackedStringArray()))->get_error() == ERR_UNAVAILABLE);
}

// A text with a comment line at the top, one in the middle (above a section or a key) and one at the end. The paths are
// segments joined with `/`; an XML tree is the element tree: `children/0/children/0` is the text of the first element.
struct CommentSample {
	const char *format;
	const char *text;
	const char *leaf; // set_value and remove.
	const char *renamed; // rename.
	const char *container; // add_value and add_container.
	const char *expected[6]; // The text after each action, in the order of the list below.
};

static const CommentSample comment_samples[] = {
	{ "INI", "; TOP\n[core]\nname=\"knight\"\nhp   =   12\n; NEAR\n[extra]\nx=1\n; END\n", "core/name", "core/name", "core", { "; TOP\n"
																															   "[core]\n"
																															   "name=99\n"
																															   "hp   =   12\n"
																															   "; NEAR\n"
																															   "[extra]\n"
																															   "x=1\n"
																															   "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "name=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "added=5\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "name=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "[core/box]\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "renamed=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "hp   =   12\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "hp   =   12\n"
																																	 "name=\"knight\"\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n" } },
	{ "CFG", "; TOP\n[core]\nname=\"knight\"\nhp   =   12\n; NEAR\n[extra]\nx=1\n; END\n", "core/name", "core/name", "core", { "; TOP\n"
																															   "[core]\n"
																															   "name=\"99\"\n"
																															   "hp   =   12\n"
																															   "; NEAR\n"
																															   "[extra]\n"
																															   "x=1\n"
																															   "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "name=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "added=\"5\"\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "name=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "box={}\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "renamed=\"knight\"\n"
																																	 "hp   =   12\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "hp   =   12\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n",
																																	 "; TOP\n"
																																	 "[core]\n"
																																	 "hp   =   12\n"
																																	 "name=\"knight\"\n"
																																	 "; NEAR\n"
																																	 "[extra]\n"
																																	 "x=1\n"
																																	 "; END\n" } },
	{ "XML", "<!-- TOP -->\n<root>\n  <name id=\"a\">knight</name>\n  <hp>12</hp>\n  <!-- NEAR -->\n  <stats>7</stats>\n</root>\n<!-- END -->\n", "children/1", "children/0/attributes/id", "children", { "<!-- TOP -->\n"
																																																		  "<root>\n"
																																																		  "  <name id=\"a\">99</name>\n"
																																																		  "  <hp>12</hp>\n"
																																																		  "  <!-- NEAR -->\n"
																																																		  "  <stats>7</stats>\n"
																																																		  "</root>\n"
																																																		  "<!-- END -->\n",
																																																				"<!-- TOP -->\n"
																																																				"<root>\n"
																																																				"  <name id=\"a\">knight</name>\n"
																																																				"  <hp>12</hp>\n"
																																																				"  <!-- NEAR -->\n"
																																																				"  <stats>7</stats>\n"
																																																				"  <added/>\n"
																																																				"</root>\n"
																																																				"<!-- END -->\n",
																																																				"<!-- TOP -->\n"
																																																				"<root>\n"
																																																				"  <name id=\"a\">knight</name>\n"
																																																				"  <hp>12</hp>\n"
																																																				"  <!-- NEAR -->\n"
																																																				"  <stats>7</stats>\n"
																																																				"  <box/>\n"
																																																				"</root>\n"
																																																				"<!-- END -->\n",
																																																				"<!-- TOP -->\n"
																																																				"<root>\n"
																																																				"  <name renamed=\"a\">knight</name>\n"
																																																				"  <hp>12</hp>\n"
																																																				"  <!-- NEAR -->\n"
																																																				"  <stats>7</stats>\n"
																																																				"</root>\n"
																																																				"<!-- END -->\n",
																																																				"<!-- TOP -->\n"
																																																				"<root>\n"
																																																				"  <name id=\"a\">knight</name>\n"
																																																				"  <!-- NEAR -->\n"
																																																				"  <stats>7</stats>\n"
																																																				"</root>\n"
																																																				"<!-- END -->\n",
																																																				"<!-- TOP -->\n"
																																																				"<root>\n"
																																																				"  <hp>12</hp>\n"
																																																				"  <name id=\"a\">knight</name>\n"
																																																				"  <!-- NEAR -->\n"
																																																				"  <stats>7</stats>\n"
																																																				"</root>\n"
																																																				"<!-- END -->\n" } },
#ifdef MODULE_TOML_ENABLED
	{ "TOML", "# TOP\nname = \"knight\"\nhp   =   12\n\n[stats]\n# NEAR\natk = 5\n# END\n", "name", "name", "", { "# TOP\n"
																												  "name = \"99\"\n"
																												  "hp   =   12\n"
																												  "\n"
																												  "[stats]\n"
																												  "# NEAR\n"
																												  "atk = 5\n"
																												  "# END\n",
																														"# TOP\n"
																														"name = \"knight\"\n"
																														"hp   =   12\n"
																														"added = \"5\"\n"
																														"\n"
																														"[stats]\n"
																														"# NEAR\n"
																														"atk = 5\n"
																														"# END\n",
																														"# TOP\n"
																														"name = \"knight\"\n"
																														"hp   =   12\n"
																														"\n"
																														"[stats]\n"
																														"# NEAR\n"
																														"atk = 5\n"
																														"[box]\n"
																														"# END\n",
																														"# TOP\n"
																														"renamed = \"knight\"\n"
																														"hp   =   12\n"
																														"\n"
																														"[stats]\n"
																														"# NEAR\n"
																														"atk = 5\n"
																														"# END\n",
																														"# TOP\n"
																														"hp   =   12\n"
																														"\n"
																														"[stats]\n"
																														"# NEAR\n"
																														"atk = 5\n"
																														"# END\n",
																														"hp   =   12\n"
																														"# TOP\n"
																														"name = \"knight\"\n"
																														"\n"
																														"[stats]\n"
																														"# NEAR\n"
																														"atk = 5\n"
																														"# END\n" } },
#endif // MODULE_TOML_ENABLED
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "# TOP\nname: knight\nhp:   12\nstats:\n  # NEAR\n  atk: 5\n# END\n", "name", "name", "", { "# TOP\n"
																										  "name: \"99\"\n"
																										  "hp:   12\n"
																										  "stats:\n"
																										  "  # NEAR\n"
																										  "  atk: 5\n"
																										  "# END\n",
																												"# TOP\n"
																												"name: knight\n"
																												"hp:   12\n"
																												"stats:\n"
																												"  # NEAR\n"
																												"  atk: 5\n"
																												"added: \"5\"\n"
																												"# END\n",
																												"# TOP\n"
																												"name: knight\n"
																												"hp:   12\n"
																												"stats:\n"
																												"  # NEAR\n"
																												"  atk: 5\n"
																												"box: {}\n"
																												"# END\n",
																												"# TOP\n"
																												"renamed: knight\n"
																												"hp:   12\n"
																												"stats:\n"
																												"  # NEAR\n"
																												"  atk: 5\n"
																												"# END\n",
																												"# TOP\n"
																												"hp:   12\n"
																												"stats:\n"
																												"  # NEAR\n"
																												"  atk: 5\n"
																												"# END\n",
																												"hp:   12\n"
																												"# TOP\n"
																												"name: knight\n"
																												"stats:\n"
																												"  # NEAR\n"
																												"  atk: 5\n"
																												"# END\n" } },
#endif // MODULE_YAML_ENABLED
};

static PackedStringArray split_path(const String &p_path) {
	return p_path.is_empty() ? PackedStringArray() : p_path.split("/");
}

TEST_CASE("[EditorDataFormat] Long texts keep their comments when lines are written again (#879)") {
	// One line gone from 3000: its comment stays, like in a short text.
	String old_text;
	String new_text;
	String expected;
	for (int i = 0; i < 3000; i++) {
		const String line = vformat("key_%d = %d\n", i, i);
		old_text += vformat("# about %d\n", i) + line;
		expected += vformat("# about %d\n", i) + (i == 1500 ? String() : line);
		new_text += i == 1500 ? String() : line;
	}
	CHECK(DataTextEdit::merge_lines(old_text, new_text, DataTextEdit::COMMENTS_HASH, false) == expected);

	// One key renamed in each of 1000 records: every record has a changed line.
	old_text = String();
	new_text = String();
	for (int i = 0; i < 1000; i++) {
		const String head = vformat("id = %d\nname = \"same\"\n", i);
		old_text += vformat("[[items]]\n# note %d\n", i) + head + vformat("hp = %d # points\n\n", i % 100);
		new_text += "[[items]]\n" + head + vformat("health = %d\n", i % 100);
	}
	const String merged = DataTextEdit::merge_lines(old_text, new_text, DataTextEdit::COMMENTS_HASH, false);
	CHECK(merged == old_text.replace("hp = ", "health = ").replace(" # points", ""));
}

// A text with records, its container, and the names of its records.
struct RecordSample {
	const char *format;
	const char *text;
	const char *container;
	const char *records[3];
};

static const RecordSample record_samples[] = {
#ifdef MODULE_JSON_ENABLED
	{ "JSON", "[\n\t{\n\t\t\"id\": 1,\n\t\t\"hp\": 1.50\n\t},\n\n\t{ \"id\": 2, \"hp\": 20 },\n\t{\n\t\t\"id\": 3,\n\t\t\"hp\": 30\n\t}\n]\n", "", { "0", "1", "2" } },
	{ "JSON", "{\r\n  \"v\": 1,\r\n  \"items\": {\r\n    \"a\": {\r\n      \"id\": 1,\r\n      \"hp\": 10\r\n    },\r\n    \"b\": {\"id\": 2, \"hp\": 20},\r\n    \"c\": {\r\n      \"id\": 3,\r\n      \"hp\": 30\r\n    }\r\n  }\r\n}\r\n", "items", { "a", "b", "c" } },
	{ "JSON", "[{\"id\":1,\"hp\":10},{\"id\":2,\"hp\":20},{\"id\":3,\"hp\":30}]", "", { "0", "1", "2" } },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "# top\n- id: 1\n  hp: 10 # ten\n# second\n- id: 2\n  hp:   20\n\n- id: 3\n  hp: 30\n# end\n", "", { "0", "1", "2" } },
	{ "YAML", "v: 1\nitems:\n  - id: 1\n    hp: 10 # ten\n    tags: [a, b]\n  # second\n  - id: 2\n    hp: 20\n    tags: [c]\n  - id: 3\n    hp: 30\n    tags: []\nlast: x\n", "items", { "0", "1", "2" } },
	{ "YAML", "heroes:\n  a:\n    id: 1\n    hp: 10\n  # second\n  b:\n    id: 2\n    hp: 20\n  c:\n    id: 3\n    hp: 30\n", "heroes", { "a", "b", "c" } },
#endif
#ifdef MODULE_INI_ENABLED
	{ "INI", "; top\n[a]\nid=1\n; points\nhp = 10\n\n; second\n[b]\nid=2\nhp=20 ; twenty\n\n[c]\nid=3\nhp=30\n; end\n", "", { "a", "b", "c" } },
	{ "INI", "[a]\r\nid=1\r\nhp=10\r\n\r\n[b]\r\nid=2\r\nhp=20\r\n\r\n[c]\r\nid=3\r\nhp=30", "", { "a", "b", "c" } },
#endif
#ifdef MODULE_CSV_ENABLED
	{ "CSV", "id;hp\n1;10\n2;\"2;0\"\n3;30\n", "", { "0", "1", "2" } },
#endif
};

TEST_CASE("[EditorDataFormat][Modules] Edits of many records at once give the text of the same edits one by one (#879)") {
	for (const RecordSample &sample : record_samples) {
		const Ref<EditorDataFormat> format = get_format(sample.format);
		REQUIRE(format.is_valid());
		const PackedStringArray container = split_path(sample.container);
		const auto path_to = [&](const char *p_record, const String &p_key) {
			PackedStringArray path = container;
			path.push_back(p_record);
			if (!p_key.is_empty()) {
				path.push_back(p_key);
			}
			return path;
		};
		const char *const kinds[] = { "paste", "two cells", "add", "add and move", "rename", "remove" };
		for (const char *kind_name : kinds) {
			const String kind = kind_name;
			INFO(sample.text, kind);
			Vector<Dictionary> edits;
			for (const char *record : sample.records) {
				if (kind == "paste" || kind == "two cells") {
					edits.push_back(EditorDataFormat::make_edit("set_value", path_to(record, "hp"), String(), "77"));
				}
				if (kind == "two cells") {
					edits.push_back(EditorDataFormat::make_edit("set_value", path_to(record, "id"), String(), "x"));
				}
				if (kind.begins_with("add")) {
					edits.push_back(EditorDataFormat::make_edit("add_value", path_to(record, String()), "extra", "new"));
				}
				if (kind == "add and move") {
					edits.push_back(EditorDataFormat::make_edit("move", path_to(record, "extra"), String(), Variant(), 1));
				}
				if (kind == "rename") {
					edits.push_back(EditorDataFormat::make_edit("rename", path_to(record, "hp"), "health"));
				}
				if (kind == "remove") {
					edits.push_back(EditorDataFormat::make_edit("remove", path_to(record, "hp")));
				}
			}
			String expected = sample.text;
			bool possible = true;
			for (const Dictionary &edit : edits) {
				const Ref<DataResult> result = format->edit_text(expected, edit);
				possible = possible && result->is_ok();
				expected = possible ? String(result->get_value()) : expected;
			}
			REQUIRE(possible);
			String text;
			PackedStringArray warnings;
			CHECK(format->patch_records(sample.text, container, edits, Ref<Resource>(), text, warnings));
			CHECK(text == expected);
			CHECK(warnings.is_empty());
		}
	}
}

TEST_CASE("[EditorDataFormat][Modules] Comments outside an edit survive every edit action") {
	const char *const actions[] = { "set_value", "add_value", "add_container", "rename", "remove", "move" };
	for (const CommentSample &sample : comment_samples) {
		const Ref<EditorDataFormat> format = get_format(sample.format);
		if (format.is_null()) {
			continue;
		}
		const String text = sample.text;
		const bool xml = String(sample.format) == "XML";
		REQUIRE(format->get_tree_from_text(text).get_type() != Variant::NIL);
		for (const char *action_name : actions) {
			const String action = action_name;
			INFO(String(sample.format), " ", action);
			Dictionary edit;
			if (action == "set_value") {
				edit = EditorDataFormat::make_edit(action, split_path(xml ? "children/0/children/0" : sample.leaf), String(), "99");
			} else if (action == "add_value") {
				Variant value = "5";
				if (xml) {
					Dictionary element;
					element["name"] = "added";
					element["attributes"] = Dictionary();
					element["children"] = Array();
					value = element;
				}
				edit = EditorDataFormat::make_edit(action, split_path(sample.container), xml ? String() : String("added"), value);
			} else if (action == "add_container") {
				edit = EditorDataFormat::make_edit(action, split_path(xml ? "" : sample.container), "box", Dictionary());
			} else if (action == "rename") {
				edit = EditorDataFormat::make_edit(action, split_path(sample.renamed), "renamed");
			} else if (action == "remove") {
				edit = EditorDataFormat::make_edit(action, split_path(sample.leaf));
			} else {
				edit = EditorDataFormat::make_edit(action, split_path(xml ? "children/0" : sample.leaf), String(), Variant(), 1);
			}
			const Ref<DataResult> result = format->edit_text(text, edit);
			REQUIRE(result.is_valid());
			REQUIRE(result->get_error() == OK);
			const String patched = result->get_value();
			CHECK(result->get_warnings().is_empty());
			int index = 0;
			while (index < 6 && action != actions[index]) {
				index++;
			}
			CHECK(patched == String(sample.expected[index])); // The edit, and every comment and line it did not touch as it was.
			CHECK(format->get_tree_from_text(patched).get_type() != Variant::NIL);
		}
	}
}

#ifdef MODULE_BINARY_LAYOUT_ENABLED
TEST_CASE("[EditorDataFormat][Binary] A binary file is written and read with its layout and has no text") {
	const Ref<EditorDataFormat> format = get_format("Binary");
	REQUIRE(format.is_valid());
	CHECK(format->handles_file("res://a.bin"));
	CHECK(format->get_layout_class() == StringName("BinaryLayout"));
	CHECK_FALSE(format->has_text());
	CHECK(format->get_tree_from_text("a").get_type() == Variant::NIL);
	ERR_PRINT_OFF;
	CHECK(format->read_file("user://editor_format_modules_none.bin")->get_error() == ERR_UNCONFIGURED);
	ERR_PRINT_ON;

	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("hp", BinaryLayout::FIELD_INT32);
	layout->add_field("name", BinaryLayout::FIELD_TEXT, 8);
	Array records;
	Dictionary record;
	record["hp"] = 12;
	record["name"] = "knight";
	records.push_back(record);
	const String path = "user://editor_format_modules_test.bin";
	const Ref<DataResult> write = format->write_file(path, records, Ref<Resource>(), layout);
	REQUIRE(write.is_valid());
	CHECK(write->get_error() == OK);
	const Ref<DataResult> read = format->read_file(path, Ref<Resource>(), layout);
	REQUIRE(read.is_valid());
	REQUIRE(read->get_error() == OK);
	const Array back = read->get_value();
	REQUIRE(back.size() == 1);
	CHECK(Dictionary(back[0])["hp"] == Variant(12));
	CHECK(Dictionary(back[0])["name"] == Variant("knight"));
	DirAccess::remove_absolute(path);
}
#endif // MODULE_BINARY_LAYOUT_ENABLED

#ifdef MODULE_PARQUET_ENABLED
TEST_CASE("[EditorDataFormat][Parquet] A Parquet file is written and read without a layout and has no text") {
	const Ref<EditorDataFormat> format = get_format("Parquet");
	REQUIRE(format.is_valid());
	CHECK(format->handles_file("res://a.parquet"));
	CHECK(format->handles_file("res://a.PARQUET"));
	CHECK_FALSE(format->nests());
	CHECK_FALSE(format->has_text());
	CHECK(format->get_layout_class() == StringName());
	CHECK(format->get_tree_from_text("a").get_type() == Variant::NIL);
	CHECK(format->edit_text("a", EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, missing_path()))->get_error() == ERR_UNAVAILABLE);

	const Ref<ParquetOptions> options = format->create_options();
	REQUIRE(options.is_valid());
	CHECK(options != format->create_options());

	Array records;
	Dictionary record;
	record["hp"] = 12;
	record["name"] = "knight";
	records.push_back(record);
	const String path = "user://editor_format_modules_test.parquet";
	SUBCASE("With the Project Settings") {
		const Ref<DataResult> write = format->write_file(path, records);
		REQUIRE(write.is_valid());
		CHECK(write->get_error() == OK);
	}
	SUBCASE("With options") {
		options->set_compression(ParquetOptions::COMPRESSION_NONE);
		const Ref<DataResult> write = format->write_file(path, records, options);
		REQUIRE(write.is_valid());
		CHECK(write->get_error() == OK);
	}
	const Ref<DataResult> read = format->read_file(path);
	REQUIRE(read.is_valid());
	REQUIRE(read->get_error() == OK);
	const Array back = read->get_value();
	REQUIRE(back.size() == 1);
	CHECK(Dictionary(back[0])["hp"] == Variant(12));
	CHECK(Dictionary(back[0])["name"] == Variant("knight"));
	CHECK(Array(format->get_tree(path)).size() == 1);
	DirAccess::remove_absolute(path);

	const Ref<DataResult> missing = format->read_file(path);
	REQUIRE(missing.is_valid());
	CHECK(missing->get_error() != OK);
	CHECK(format->get_tree(path).get_type() == Variant::NIL);
}

TEST_CASE("[EditorDataFormat][Parquet] Loading a Parquet file reads no records and gives no document") {
	// Not a Parquet file inside: the loader must not look at the bytes.
	const String path = "user://editor_format_modules_file.parquet";
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("12345");
	}
	Ref<ResourceFormatLoaderParquetTableFile> loader;
	loader.instantiate();
	CHECK(loader->recognize_path(path));
	CHECK_FALSE(loader->recognize_path("user://editor_format_modules_file.bin"));
	CHECK(loader->get_resource_type(path) == "ParquetTableFile");
	CHECK(loader->get_resource_type("user://a.json") == "");
	CHECK(loader->get_resource_uid(path) == ResourceUID::INVALID_ID);

	Error error = FAILED;
	const Ref<ParquetTableFile> table_file = loader->load(path, path, &error);
	CHECK(error == OK);
	REQUIRE(table_file.is_valid());
	CHECK(table_file->get_path() == path);
	CHECK(table_file->get_file_size() == 5);
	CHECK(EditorDataDocument::get_format_of(table_file).is_null());
	CHECK_FALSE(EditorDataDocument::is_data_file(table_file));
	CHECK_FALSE(EditorDataDocument::is_supported(table_file));
	CHECK(EditorDataDocument::get_for(table_file).is_null());

	// The export takes every resource that is no `TextFile`: the type of the file decides (REQ-22).
	CHECK(ResourceLoader::get_resource_type(path) == "ParquetTableFile");

	DirAccess::remove_absolute(path);
	CHECK(table_file->get_file_size() == 0);
	CHECK(loader->load(path, path, &error).is_null());
	CHECK(error == ERR_FILE_NOT_FOUND);
}
#endif // MODULE_PARQUET_ENABLED

TEST_CASE("[EditorDataFormat][GDTable] A table file round trips as a list of records") {
	const Ref<EditorDataFormat> format = get_format("GDTable");
	REQUIRE(format.is_valid());
	CHECK(format->handles_file("res://items.gdtable"));
	const String path = "user://editor_format_modules_test.gdtable";
	Array records;
	Dictionary record;
	record["name"] = "knight";
	record["hp"] = 12;
	records.push_back(record);
	const Ref<DataResult> written = format->write_file(path, records);
	REQUIRE(written.is_valid());
	CHECK(written->get_error() == OK);
	const Ref<DataResult> read = format->read_file(path);
	REQUIRE(read.is_valid());
	REQUIRE(read->get_error() == OK);
	const Array back = read->get_value();
	REQUIRE(back.size() == 1);
	CHECK(String(Dictionary(back[0])["name"]) == "knight");
	DirAccess::remove_absolute(path);
}

} // namespace TestEditorDataFormatModules

#endif // TOOLS_ENABLED
