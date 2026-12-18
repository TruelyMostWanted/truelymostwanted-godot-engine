/**************************************************************************/
/*  test_file_data_tree_edits.cpp                                         */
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

TEST_FORCE_LINK(test_file_data_tree_edits)

#ifdef TOOLS_ENABLED

#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_tree_model.h"

#include "modules/modules_enabled.gen.h" // For toml, yaml.

#if defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestFileDataTreeEdits {

static PackedStringArray path_of(std::initializer_list<String> p_segments) {
	PackedStringArray path;
	for (const String &segment : p_segments) {
		path.push_back(segment);
	}
	return path;
}

static Ref<EditorDataFormat> get_format(const String &p_name) {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats);
	const Ref<EditorDataFormat> format = formats->get_format(p_name);
	REQUIRE(format.is_valid());
	return format;
}

static FileDataTreeModel make_model(const String &p_format, const String &p_text) {
	FileDataTreeModel model;
	model.setup(get_format(p_format), p_text);
	REQUIRE(model.is_valid());
	return model;
}

// The result of one edit; the text is the value of an OK result.
static Ref<DataResult> run(const String &p_format, const String &p_text, const Dictionary &p_edit) {
	const Ref<DataResult> result = get_format(p_format)->edit_text(p_text, p_edit);
	REQUIRE(result.is_valid());
	return result;
}

static String edit(const String &p_format, const String &p_text, const Dictionary &p_edit) {
	const Ref<DataResult> result = run(p_format, p_text, p_edit);
	REQUIRE(result->get_error() == OK);
	return result->get_value();
}

// The segments of the children of `p_path`, in file order.
static String segments(const FileDataTreeModel &p_model, const PackedStringArray &p_path) {
	LocalVector<FileDataTreeModel::Entry> entries;
	p_model.get_children(p_path, 0, -1, entries);
	PackedStringArray names;
	for (const FileDataTreeModel::Entry &entry : entries) {
		names.push_back(entry.segment);
	}
	return String(",").join(names);
}

// Comments above keys and headers, a section with a sub-section, a file comment above the first header.
static const char *commented_text = "; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n\n[enemy]\nhp=10\n";

// An INI file with a text; null when the module is off.
static Ref<TextFile> make_ini(const String &p_text) {
	const Ref<TextFile> ini = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("INI")));
	if (ini.is_valid()) {
		ini->set_text(p_text);
		REQUIRE(ini->get_error_message().is_empty());
	}
	return ini;
}

TEST_CASE("[FileDataTreeModel][XML] An edit of an attribute, a text field and an element round-trips through the model") {
	const String text = "<?xml version=\"1.0\"?>\n<!-- units -->\n<npc id=\"7\">\n\t<name>Ada</name>\n\t<stats><hp>3</hp></stats>\n</npc>\n";
	FileDataTreeModel model = make_model("XML", text);
	REQUIRE(model.get_value(path_of({ "0", "@id" })) == Variant("7"));

	String edited = edit("XML", text, model.make_set_value(path_of({ "0", "@id" }), "8"));
	edited = edit("XML", edited, model.make_set_value(path_of({ "0", "0" }), "Bea"));
	CHECK(edited == text.replace("id=\"7\"", "id=\"8\"").replace(">Ada<", ">Bea<")); // The declaration, the comment and the layout stay.
	model.setup(get_format("XML"), edited);
	REQUIRE(model.is_valid());
	CHECK(model.get_value(path_of({ "0", "@id" })) == Variant("8"));

	// A new attribute and its removal give the text back.
	const String added = edit("XML", edited, model.make_add_value(path_of({ "0" }), "rank", "2"));
	CHECK(added.contains("rank=\"2\""));
	model.setup(get_format("XML"), added);
	CHECK(model.get_value(path_of({ "0", "@rank" })) == Variant("2"));
	const String removed = edit("XML", added, model.make_remove(path_of({ "0", "@rank" })));
	model.setup(get_format("XML"), removed);
	CHECK(model.get_value(path_of({ "0", "@id" })) == Variant("8"));
	CHECK_FALSE(removed.contains("rank"));

	// An attribute and the root element get a new name in place (#879).
	const String renamed = edit("XML", text, model.make_rename(path_of({ "0", "@id" }), "key"));
	CHECK(renamed == text.replace("<npc id=", "<npc key=")); // Also `<stats>`, written on one line, stays as it is.
	model.setup(get_format("XML"), renamed);
	CHECK(edit("XML", renamed, model.make_rename(path_of({ "0" }), "unit")) == renamed.replace("<npc", "<unit").replace("/npc>", "/unit>"));
	CHECK(edit("XML", renamed, model.make_rename(path_of({ "0", "1" }), "values")) == renamed.replace("stats>", "values>"));
	// An element without content, a sibling of the same name, and a name that XML does not allow.
	const String items = "<r>\n  <a x='1'  y='2'/>\n  <b><a>1</a></b>\n</r>\n";
	model.setup(get_format("XML"), items);
	CHECK(edit("XML", items, model.make_rename(path_of({ "0", "0" }), "c")) == items.replace("<a x", "<c x"));
	CHECK(edit("XML", items, model.make_rename(path_of({ "0", "0", "@y" }), "z")) == items.replace("y=", "z="));
	CHECK(run("XML", items, model.make_rename(path_of({ "0", "0" }), "1 c"))->get_error() != OK);
}

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[FileDataTreeModel][TOML] An edit adds no headers for tables that only hold tables (#879)") {
	const String text = "title = \"Sample\"\n\n# Knight\n[stats.knight]\nhp = 100 # health\n\n[stats.knight.gear.weapon]\ndmg = 5\n\n[stats.archer]\nhp = 60\n";
	const FileDataTreeModel model = make_model("TOML", text);
	const String added = edit("TOML", text, model.make_add_value(path_of({ "stats", "knight" }), "mana", ""));
	CHECK(added == text.replace("# health\n", "# health\nmana = \"\"\n"));
	// A header the user wrote stays.
	const String own = "[stats]\n\n[stats.knight]\nhp = 100\n";
	CHECK(edit("TOML", own, make_model("TOML", own).make_add_value(path_of({ "stats", "knight" }), "mana", 1)) == own + "mana = 1\n");
}
#endif // MODULE_TOML_ENABLED

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[FileDataTreeModel][YAML] A list written on one line stays on one line (#879)") {
	const String text = "knight:\n  hp: 100\n  tags: [a,  b] # kept\nitems:\n  - tags: [x]\n    n: 1\n  - tags: [y, z]\n    n: 2\n";
	const FileDataTreeModel model = make_model("YAML", text);
	const String added = edit("YAML", text, model.make_add_value(path_of({ "knight" }), "mana", 5));
	CHECK(added.contains("\n  tags: [a,  b] # kept\n"));
	CHECK(added.contains("mana: 5"));
	CHECK(added.contains("- tags: [x]\n"));
	CHECK(added.contains("- tags: [y, z]\n"));
	// The edited list itself.
	const String item = edit("YAML", text, model.make_set_value(path_of({ "items", "1", "tags", "0" }), "new"));
	CHECK(item.contains("- tags: [new, z]\n"));
	CHECK(item.contains("- tags: [x]\n"));
}
#endif // MODULE_YAML_ENABLED

TEST_CASE("[FileDataTreeModel][XML] Move Up and Down count the attributes: the child index is the target minus the attributes") {
	const String text = "<r id=\"1\" kind=\"x\"><a/><b/><c/></r>";
	const FileDataTreeModel model = make_model("XML", text);
	// The siblings of the children are the two attributes, then the three children.
	CHECK(segments(model, path_of({ "0" })) == "@id,@kind,0,1,2");

	// Move Down on `a`: its neighbor `b` is the sibling at 3, the child index 1.
	const Dictionary down = model.make_move(path_of({ "0", "0" }), 3);
	CHECK(int(down["index"]) == 1);
	const String after_down = edit("XML", text, down);
	CHECK(after_down.find("<b/>") < after_down.find("<a/>"));
	CHECK(after_down.find("<a/>") < after_down.find("<c/>"));

	// Move Up on `c`: its neighbor `b` is the sibling at 3, the child index 1 (`a`, `c`, `b`).
	const Dictionary up = model.make_move(path_of({ "0", "2" }), 3);
	CHECK(int(up["index"]) == 1);
	const String after_up = edit("XML", text, up);
	CHECK(after_up.find("<a/>") < after_up.find("<c/>"));
	CHECK(after_up.find("<c/>") < after_up.find("<b/>"));
	CHECK(after_up.contains("id=\"1\" kind=\"x\""));

	// An element without attributes: the index stays the target.
	const FileDataTreeModel plain = make_model("XML", "<r><a/><b/></r>");
	CHECK(int(plain.make_move(path_of({ "0", "0" }), 1)["index"]) == 1);
}

TEST_CASE("[EditorDataFormat][YAML] A file of several documents patches a value and refuses every other edit") {
	const String text = "a: 1\n---\nb: 2\n";
	const Ref<EditorDataFormat> format = get_format("YAML");
	const Variant tree = format->get_tree_from_text(text);
	REQUIRE(tree.get_type() != Variant::NIL);
	// The tree holds the documents as a list: the value of the first one is at 0/a.
	const Ref<DataResult> value = run("YAML", text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path_of({ "a" }), String(), 5));
	CHECK(value->get_error() == OK);
	CHECK(String(value->get_value()) == "a: 5\n---\nb: 2\n");
	const char *actions[] = { EditorDataFormat::ACTION_RENAME, EditorDataFormat::ACTION_REMOVE, EditorDataFormat::ACTION_ADD_VALUE, EditorDataFormat::ACTION_MOVE };
	for (const char *action : actions) {
		const Ref<DataResult> refused = run("YAML", text, EditorDataFormat::make_edit(action, path_of({ "a" }), "k", 1, 0));
		CHECK_MESSAGE(refused->get_error() == ERR_UNAVAILABLE, action);
		CHECK(refused->get_value().get_type() == Variant::NIL);
	}
}

// The comments and blank lines the edit does not replace stay in the text; what the format cannot keep, it says in a warning
// (the Tree dock asks before it writes such a text, #824).
static void check_kept(const String &p_what, const String &p_old, const Ref<DataResult> &p_result, const PackedStringArray &p_kept) {
	REQUIRE_MESSAGE(p_result->get_error() == OK, p_what);
	const String text = p_result->get_value();
	for (const String &part : p_kept) {
		CHECK_MESSAGE((text.contains(part) || !p_result->get_warnings().is_empty()), vformat("%s: \"%s\" is neither kept nor warned about in %s (old text %s)", p_what, part, text.c_escape(), p_old.c_escape()));
	}
}

TEST_CASE("[EditorDataFormat][TOML] A container edit keeps the comments and blank lines or warns") {
	// A sub-container edit: the replaced block had a comment or not.
	for (int with_comment = 0; with_comment < 2; with_comment++) {
		const String text = String("title = \"Game\"\n\n[server]\n") + (with_comment ? "# the port\n" : "") + "port = 8080\n\n[other]\nx = 1\n";
		Dictionary server;
		server["port"] = 9090;
		const Ref<DataResult> result = run("TOML", text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path_of({ "server" }), String(), server));
		check_kept("sub-container", text, result, with_comment ? PackedStringArray({ "# the port", "[other]\nx = 1\n" }) : PackedStringArray({ "[other]\nx = 1\n" }));
		CHECK(String(result->get_value()).contains("port = 9090"));
	}

	// A key edit: a comment line or a trailing comment stays at a value edit and at an added key; a removed key takes its own
	// trailing comment with it.
	const char *texts[3] = { "# note\n[server]\nport = 8080\n", "[server]\nport = 8080\nname = \"a#b\"\n", "[server]\nport = 8080 # the port\n" };
	const char *comments[3] = { "# note", "name = \"a#b\"", "# the port" };
	for (int action = 0; action < 3; action++) {
		for (int c = 0; c < 3; c++) {
			Dictionary request;
			if (action == 0) {
				request = EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path_of({ "server", "port" }), String(), 9090);
			} else if (action == 1) {
				request = EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, path_of({ "server" }), "host", "x");
			} else {
				request = EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, path_of({ "server", "port" }));
			}
			const Ref<DataResult> result = run("TOML", texts[c], request);
			const bool own_comment = action == 2 && c == 2;
			check_kept(vformat("edit %d, text %d", action, c), texts[c], result, own_comment ? PackedStringArray() : PackedStringArray({ comments[c] }));
		}
	}

	// A container edit that drops a blank line.
	for (int with_blank = 0; with_blank < 2; with_blank++) {
		const String text = String("[server]\nport = 8080\n") + (with_blank ? "\n" : "") + "host = \"a\"\n\n[other]\nx = 1\n";
		Dictionary server;
		server["port"] = 9090;
		server["host"] = "a";
		const Ref<DataResult> result = run("TOML", text, EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path_of({ "server" }), String(), server));
		check_kept("blank line", text, result, PackedStringArray({ "\n\n[other]\nx = 1\n" }));
		if (with_blank) {
			CHECK_MESSAGE((String(result->get_value()).contains("9090\n\n") || String(result->get_value()).contains("\n\nhost") || !result->get_warnings().is_empty()), "The blank line inside [server] stays or is warned about.");
		}
	}
}

TEST_CASE("[EditorDataFormat][INI] Moving a section takes the sections under it") {
	const String text = commented_text;
	const FileDataTreeModel model = make_model("INI", text);
	CHECK(segments(model, PackedStringArray()) == "player,enemy");
	// [player/bag] and its comment move with [player].
	const String moved = edit("INI", text, model.make_move(path_of({ "player" }), 1));
	CHECK(moved == "[enemy]\nhp=10\n\n; Game settings\n[player]\n; Health points\nhp=100\n; Display name\nname=\"Knight\"\nmana=5\n\n; The bag\n[player/bag]\nslots=4\n");
	const FileDataTreeModel after = make_model("INI", moved);
	CHECK(segments(after, PackedStringArray()) == "enemy,player");
	CHECK(int(after.get_value(path_of({ "player", "bag", "slots" }))) == 4);
	CHECK(int(after.get_value(path_of({ "player", "hp" }))) == 100);
}

TEST_CASE("[EditorDataFormat][INI] Moving an item of a list of sections keeps the comments of every item") {
	const String text = "; Items\n[Items/0]\n; The sword\nName=\"Sword\"\n\n[Items/1]\nName=\"Shield\"\n\n[Items/2]\n; Wooden\nName=\"Bow\"\n";
	const FileDataTreeModel model = make_model("INI", text);
	const String moved = edit("INI", text, model.make_move(path_of({ "Items", "2" }), 0));
	const FileDataTreeModel after = make_model("INI", moved);
	CHECK(after.get_value(path_of({ "Items", "0", "Name" })) == Variant("Bow"));
	CHECK(after.get_value(path_of({ "Items", "1", "Name" })) == Variant("Sword"));
	CHECK(after.get_value(path_of({ "Items", "2", "Name" })) == Variant("Shield"));
	CHECK(moved.contains("; Wooden"));
	CHECK(moved.contains("; The sword"));
	CHECK(moved.contains("; Items"));

	// Back down: the same items as at the start.
	const String back = edit("INI", moved, make_model("INI", moved).make_move(path_of({ "Items", "0" }), 2));
	const FileDataTreeModel restored = make_model("INI", back);
	CHECK(restored.get_value(path_of({ "Items", "0", "Name" })) == Variant("Sword"));
	CHECK(restored.get_value(path_of({ "Items", "2", "Name" })) == Variant("Bow"));
}

TEST_CASE("[EditorDataFormat][INI] Moving an item of a list of keys keeps the comment of the key") {
	const String text = "; Tags\n[Tags]\n; first\n0=\"a\"\n1=\"b\"\n2=\"c\"\n";
	const FileDataTreeModel model = make_model("INI", text);
	const String moved = edit("INI", text, model.make_move(path_of({ "Tags", "0" }), 2));
	CHECK(moved.contains("; first\n0=\"a\""));
	CHECK(moved.begins_with("; Tags\n[Tags]\n"));
	const FileDataTreeModel after = make_model("INI", moved);
	Vector<FileDataTreeModel::Attribute> attributes;
	after.get_attributes(path_of({ "Tags" }), attributes);
	REQUIRE(attributes.size() == 3);
	CHECK(attributes[2].name == "0"); // The key moved to the end, with its value.
	CHECK(attributes[2].value == Variant("a"));
}

TEST_CASE("[EditorDataFormat][INI] A move the text cannot show changes nothing and loses nothing") {
	// A sub-section is listed after the keys of its section: it cannot come first in the text.
	const FileDataTreeModel model = make_model("INI", commented_text);
	const Ref<DataResult> result = run("INI", commented_text, model.make_move(path_of({ "player", "bag" }), 0));
	REQUIRE(result->get_error() == OK);
	CHECK(String(result->get_value()) == commented_text); // The dock says "Nothing changed".
	const FileDataTreeModel after = make_model("INI", result->get_value());
	CHECK(int(after.get_value(path_of({ "player", "bag", "slots" }))) == 4);
	CHECK(int(after.get_value(path_of({ "player", "hp" }))) == 100);
}

TEST_CASE("[FileDataTreeModel][INI] Insert and Delete of the top sections are undone with the exact text") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String text = "[Audiobus.Master]\nvolume_db=0.0\n\n[Audiobus.Music]\nvolume_db=-6.0\n\n[Window]\nwidth=1280\nheight=720\n";
	const Ref<TextFile> ini = make_ini(text);
	ini->set_path_cache("res://test_file_data_tree_edits.ini");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(ini);
	REQUIRE(document.is_valid());
	FileDataTreeModel model = make_model("INI", document->get_text());

	// Insert a section, delete the first one, undo twice: every section and key comes back (#729 finding 4).
	const String inserted = edit("INI", document->get_text(), model.make_add_container(PackedStringArray(), "Extra", FileDataTreeModel::NODE_KIND_NAMED));
	CHECK(document->commit_text(inserted, "Insert Node"));
	model.setup(get_format("INI"), document->get_text());
	const String deleted = edit("INI", document->get_text(), model.make_remove(path_of({ "Audiobus.Master" })));
	CHECK(document->commit_text(deleted, "Delete Node"));
	CHECK_FALSE(document->get_text().contains("Audiobus.Master"));
	CHECK(document->get_text().contains("[Window]\nwidth=1280\nheight=720\n"));
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(document->get_text() == text);
	CHECK(undo_redo->redo());
	CHECK(undo_redo->redo());
	CHECK_FALSE(document->get_text().contains("Audiobus.Master"));
	while (undo_redo->undo()) {
	}
	CHECK(document->get_text() == text);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

} // namespace TestFileDataTreeEdits

#endif // MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
