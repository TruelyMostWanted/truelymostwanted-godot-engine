/**************************************************************************/
/*  test_data_file_editor.cpp                                             */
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

TEST_FORCE_LINK(test_data_file_editor)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_saver.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/gui/code_editor.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/script/text_editor.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/text_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, toml, xml, yaml.

#ifdef MODULE_TOML_ENABLED
#include "modules/toml/editor/toml_syntax_highlighter.h"
#endif
#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/editor/yaml_syntax_highlighter.h"
#endif

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestDataFileEditor {

// A CSV file with a text; null when the module is off.
static Ref<TextFile> make_csv(const String &p_text) {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	if (csv.is_valid()) {
		csv->set_text(p_text);
		REQUIRE(csv->get_error_message().is_empty());
	}
	return csv;
}

// Colors of one line, by column, from a highlighter attached to a TextEdit with `p_text`.
[[maybe_unused]] static Vector<Dictionary> highlight_lines(const Ref<EditorSyntaxHighlighter> &p_highlighter, const String &p_text) {
	TextEdit *text_edit = memnew(TextEdit);
	SceneTree::get_singleton()->get_root()->add_child(text_edit);
	text_edit->set_text(p_text);
	text_edit->set_syntax_highlighter(p_highlighter);
	Vector<Dictionary> lines;
	for (int i = 0; i < text_edit->get_line_count(); i++) {
		lines.push_back(p_highlighter->get_line_syntax_highlighting(i));
	}
	memdelete(text_edit);
	return lines;
}

[[maybe_unused]] static Color color_at(const Dictionary &p_colors, int p_column) {
	return Dictionary(p_colors[p_column]).get("color", Color());
}

[[maybe_unused]] static bool columns_ascending(const Dictionary &p_colors) {
	int previous = -1;
	for (const Variant &key : p_colors.keys()) {
		if (int(key) <= previous) {
			return false;
		}
		previous = key;
	}
	return true;
}

TEST_CASE("[Editor][DataFileEditor] CSV columns and a quoted cell over two lines") {
	Ref<EditorCSVSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	const Vector<Dictionary> lines = highlight_lines(highlighter, "a,b,c\n\"x\ny,1\",z\n");
	REQUIRE(lines.size() >= 3);

	// Column 0, delimiter, column 1, delimiter, column 2.
	CHECK(lines[0].keys() == Array{ 0, 1, 2, 3, 4 });
	// Line 2 continues the quoted cell of column 0 (the comma inside quotes is no delimiter), then column 1.
	CHECK(lines[2].keys() == Array{ 0, 4, 5 });
	CHECK(color_at(lines[2], 0) == color_at(lines[0], 0));
	CHECK(color_at(lines[2], 5) == color_at(lines[0], 2));
}

TEST_CASE("[Editor][DataFileEditor] XML tags, attributes and a comment over two lines") {
	Ref<EditorXMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	const Vector<Dictionary> lines = highlight_lines(highlighter, "<a x=\"1\"><!-- c\nd --></a>");
	REQUIRE(lines.size() == 2);

	CHECK(columns_ascending(lines[0]));
	CHECK(lines[0].has(1)); // Tag name.
	CHECK(lines[0].has(3)); // Attribute name.
	CHECK(lines[0].has(5)); // Value.
	CHECK(lines[0].has(9)); // Comment start.
	// The second line starts inside the comment; `</a>` after it has the tag color again.
	CHECK(color_at(lines[1], 0) == color_at(lines[0], 9));
	CHECK(lines[1].has(7));
	CHECK(color_at(lines[1], 7) == color_at(lines[0], 1));
}

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[Editor][DataFileEditor] TOML tables and keys") {
	Ref<EditorTOMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	const Vector<Dictionary> lines = highlight_lines(highlighter, "[server]\nport = 80 # comment\n");
	REQUIRE(lines.size() >= 2);
	CHECK(lines[0].has(0));
	CHECK(lines[1].has(0));
	CHECK(lines[1].has(4)); // End of the key.
	CHECK(columns_ascending(lines[1]));
}
#endif // MODULE_TOML_ENABLED

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[Editor][DataFileEditor] YAML keys, also in sequence items") {
	Ref<EditorYAMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	const Vector<Dictionary> lines = highlight_lines(highlighter, "name: Sword\n- id: 1\nplain text\n");
	REQUIRE(lines.size() >= 3);
	CHECK(lines[0].has(0));
	CHECK(lines[0].has(4)); // The colon ends the key.
	CHECK(lines[1].has(2)); // The key after `- `.
	CHECK(color_at(lines[1], 2) == color_at(lines[0], 0));
	CHECK(columns_ascending(lines[1]));
}
#endif // MODULE_YAML_ENABLED

// The validation of TextEditor is protected; the test calls it directly.
class TestTextEditor : public TextEditor {
public:
	void validate() { _validate_script(); }
	explicit TestTextEditor(bool p_json) :
			TextEditor(p_json) {}
};

// The marked lines of the text, 0-based.
static Vector<int> get_marked_lines(const CodeEdit *p_edit) {
	Vector<int> lines;
	for (int i = 0; i < p_edit->get_line_count(); i++) {
		if (p_edit->get_line_background_color(i).a > 0) {
			lines.push_back(i);
		}
	}
	return lines;
}

// A text with its first error on line `line` (1-based), and a text without an error, per format.
struct TextCheckCase {
	const char *format;
	const char *ending;
	const char *broken;
	int line;
	const char *valid;
};

static const TextCheckCase TEXT_CHECK_CASES[] = {
	{ "CFG", "cfg", "[a]\nx=1\ny=[1, }\n", 3, "[a]\nx=1\ny=[1, 2]\n" },
	{ "CSV", "csv", "a,b\n1,2\n\"x\n", 3, "a,b\n1,2\n" },
	{ "CSV", "tsv", "a\tb\n1\t2\n\"x\n", 3, "a\tb\n1\t2\n" },
	{ "INI", "ini", "[a]\nx=1\nno entry\n", 3, "[a]\nx=1\n" },
	{ "JSON", "json", "{\n\"a\": 1,\n\"b\": }\n}", 3, "{\n\"a\": 1\n}" },
#ifdef MODULE_TOML_ENABLED
	{ "TOML", "toml", "a = 1\nb = [1, 2]\nc = \n", 3, "a = 1\n" },
#endif // MODULE_TOML_ENABLED
#ifdef MODULE_XML_ENABLED
	{ "XML", "xml", "<a>\n<b>\n</a>\n", 3, "<a>\n<b/>\n</a>\n" },
#endif // MODULE_XML_ENABLED
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "yaml", "a: 1\nb: 2\nc: [1, }\n", 3, "a: 1\nb: [1, 2]\n" },
#endif // MODULE_YAML_ENABLED
};

TEST_CASE("[Editor][DataFileEditor] Each format names the line of the first error, the Script tab marks it (#879)") {
	// The shortcut that the script editor registers; the status bar of the code editor reads it.
	ED_SHORTCUT("script_text_editor/goto_line", TTRC("Go to Line..."), KeyModifierMask::CMD_OR_CTRL | Key::G);
	REQUIRE(EditorDataFormats::get_singleton() != nullptr);
	for (const TextCheckCase &test_case : TEXT_CHECK_CASES) {
		INFO(String(test_case.ending));
		const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton()->get_format(test_case.format);
		if (format.is_null()) {
			continue; // The module is not in this build.
		}
		const Ref<DataResult> broken = format->check_text(test_case.broken);
		CHECK_FALSE(broken->is_ok());
		CHECK(broken->get_error_line() == test_case.line);
		CHECK_FALSE(broken->get_error_message().is_empty());
		CHECK_FALSE(broken->get_error_message().begins_with("Line "));
		CHECK(format->check_text(test_case.valid)->is_ok());

		const bool json = String(test_case.ending) == "json";
		TestTextEditor *editor = memnew(TestTextEditor(json));
		SceneTree::get_singleton()->get_root()->add_child(editor);
		CodeEdit *edit = editor->get_code_editor()->get_text_editor();
		CHECK(edit->is_class("JSONEdit") == json);
		Ref<TextFile> file;
		if (String(test_case.ending) == "tsv") {
			file = make_csv(String()); // No format takes this ending: the class of the file decides.
		} else {
			file.instantiate();
		}
		file->set_path_cache(String("user://text_check.") + test_case.ending);
		editor->set_edited_resource(file);

		edit->set_text(test_case.broken);
		editor->validate();
		CHECK(get_marked_lines(edit) == Vector<int>{ test_case.line - 1 });
		CHECK(editor->get_code_editor()->get_error_pos().x == test_case.line - 1);

		// The mark moves with its line; the next check leaves only the new one.
		edit->insert_line_at(0, "");
		editor->validate();
		CHECK(get_marked_lines(edit).size() <= 1);

		edit->set_text(test_case.broken);
		editor->validate();
		edit->set_text(test_case.valid);
		editor->validate();
		CHECK(get_marked_lines(edit).is_empty());

		// An empty text and a text above the limit of the live check have no error.
		edit->set_text("\n");
		editor->validate();
		CHECK(get_marked_lines(edit).is_empty());
		const Variant previous = EDITOR_GET("text_editor/data_files/live_parse_max_size_mb");
		EditorSettings::get_singleton()->set("text_editor/data_files/live_parse_max_size_mb", 0);
		edit->set_text(test_case.broken);
		editor->validate();
		CHECK(get_marked_lines(edit).is_empty());
		EditorSettings::get_singleton()->set("text_editor/data_files/live_parse_max_size_mb", previous);
		memdelete(editor);
	}

	// A format without a check: unavailable, no error line.
	Ref<EditorDataFormat> plain;
	plain.instantiate();
	CHECK(plain->check_text("x")->get_error() == ERR_UNAVAILABLE);
	CHECK(plain->check_text("x")->get_error_line() == 0);
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[Editor][DataFileEditor] A data file that is not saved yet is checked by the format of its class (#879)") {
	ED_SHORTCUT("script_text_editor/goto_line", TTRC("Go to Line..."), KeyModifierMask::CMD_OR_CTRL | Key::G);
	TestTextEditor *editor = memnew(TestTextEditor(false));
	SceneTree::get_singleton()->get_root()->add_child(editor);
	CodeEdit *edit = editor->get_code_editor()->get_text_editor();
	const Ref<TextFile> csv = make_csv(String());
	editor->set_edited_resource(csv);
	edit->set_text("a,b\n\"x\n");
	editor->validate();
	CHECK(get_marked_lines(edit) == Vector<int>{ 1 });
	memdelete(editor);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[Editor][DataFileEditor] Save All of a file open in a Script tab keeps its time and history: no reload (#871)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	ED_SHORTCUT("script_text_editor/goto_line", TTRC("Go to Line..."), KeyModifierMask::CMD_OR_CTRL | Key::G);
	const String path = "user://test_script_tab_save_all.json";
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[1]\n");
	}
	Ref<JSON> json;
	json.instantiate();
	json->parse("[1]\n", true);
	json->set_path_cache(path);
	TestTextEditor *editor = memnew(TestTextEditor(true));
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_edited_resource(json);
	editor->edited_file_data.path = path;
	editor->edited_file_data.last_modified_time = 0; // Older than the disk: only a save of this file may move it on.
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	const int history_id = EditorDataDocument::acquire_history(json);
	document->mark_saved();
	REQUIRE(document->commit_text("[2]\n"));
	REQUIRE(document->is_unsaved());

	// Save All of the editor, not the Script tab, writes the file (EditorNode::_save_all_scenes).
	CHECK(EditorDataDocument::save_all() == 1);
	CHECK(FileAccess::get_file_as_string(path) == "[2]\n");
	CHECK(editor->edited_file_data.last_modified_time == FileAccess::get_modified_time(path));
	CHECK_FALSE(editor->is_unsaved());
	CHECK(undo_redo->has_undo()); // The history is kept: Ctrl+Z still gives [1] back.
	CHECK(editor->get_code_editor()->get_text_editor()->get_text() == "[2]\n");

	memdelete(editor);
	EditorDataDocument::release_history(history_id);
	DirAccess::remove_absolute(path);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[SceneTree][Editor][DataFileEditor] A dock edit replaces only the changed lines: caret, folds and marks stay (#879)") {
	const String text = "{\n\t\"a\": {\n\t\t\"x\": 1\n\t},\n\t\"b\": 2,\n\t\"c\": 3,\n\t\"d\": 4\n}\n";
	Ref<JSON> json;
	json.instantiate();
	json->parse(text, true);
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	ED_SHORTCUT("script_text_editor/goto_line", "Go to Line"); // The Script tab makes it in the editor.
	TextEditor *editor = memnew(TextEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_edited_resource(json);
	CodeEdit *te = editor->get_code_editor()->get_text_editor();
	REQUIRE(te->get_text() == text);

	te->set_caret_line(6);
	te->set_caret_column(2);
	te->set_line_background_color(6, Color(1, 0, 0));
	te->set_line_as_bookmarked(7, true);
	const String texts[] = {
		text.replace("\"b\": 2", "\"b\": 20"), // One line changed.
		text.replace("\t\"b\": 2,\n", ""), // Removed.
		text.replace("\t\"b\": 2,\n", "\t\"b\": 2,\n\t\"b2\": 2,\n\t\"b3\": 2,\n"), // Added.
		text.replace("\"b\": 2", "\"b\": [\n1,\n2]"), // One line to three.
		"\n\n" + text, // At the start.
		text + "\n", // At the end.
		text.strip_edges(),
		text.replace("\n", "\r\n"),
	};
	for (const String &next : texts) {
		INFO(next);
		document->commit_text(next);
		CHECK(te->get_text() == next.remove_char('\r'));
		CHECK(te->get_line(te->get_caret_line()) == "\t\"d\": 4"); // The caret, the mark and the bookmark go with their lines.
		CHECK(te->get_caret_column() == 2);
		CHECK(te->get_line_background_color(te->get_caret_line()) == Color(1, 0, 0));
		CHECK(te->is_line_bookmarked(te->get_caret_line() + 1));
		CHECK_FALSE(te->has_undo()); // The undo of the tab is the one of the document.
		CHECK_FALSE(document->undo().is_empty());
		CHECK(te->get_text() == text);
		CHECK(te->get_caret_line() == 6);
	}
	// A fold outside the edit stays folded.
	te->set_line_folding_enabled(true);
	te->fold_line(1);
	REQUIRE(te->is_line_folded(1));
	document->commit_text(texts[0]);
	CHECK(te->is_line_folded(1));
	document->commit_text(text);
	CHECK(te->is_line_folded(1));
	te->unfold_line(1);
	// A table edit arrives through reload_text().
	SIGNAL_WATCH(te, "text_set");
	EditorDataDocument::set_text_of(json, texts[2]);
	editor->reload_text();
	CHECK(te->get_text() == texts[2]);
	CHECK(te->get_caret_line() == 8);
	EditorDataDocument::set_text_of(json, text);
	editor->reload_text();
	CHECK(te->get_text() == text);
	SIGNAL_CHECK_FALSE("text_set"); // The whole text was never set again.
	SIGNAL_UNWATCH(te, "text_set");
	// The caret inside the changed line keeps its place; nothing in common sets the whole text.
	te->set_caret_line(4);
	te->set_caret_column(3);
	document->commit_text(texts[0]);
	CHECK(te->get_caret_line() == 4);
	CHECK(te->get_caret_column() == 3);
	document->commit_text("[1]");
	CHECK(te->get_text() == "[1]");

	memdelete(editor);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[SceneTree][Editor][DataFileEditor] The text is shown once, when the editor is in the tree") {
	Ref<TextFile> file;
	file.instantiate();
	file->set_text("a\nb\n");
	ED_SHORTCUT("script_text_editor/goto_line", "Go to Line"); // The Script tab makes it in the editor.
	TextEditor *editor = memnew(TextEditor);
	CodeEdit *text_edit = editor->get_code_editor()->get_text_editor();
	SIGNAL_WATCH(text_edit, "text_set");
	editor->set_edited_resource(file);
	SIGNAL_CHECK_FALSE("text_set"); // Without the code font every line would be laid out twice.
	SceneTree::get_singleton()->get_root()->add_child(editor);
	const Array once = { {} };
	SIGNAL_CHECK("text_set", once);
	CHECK(text_edit->get_text() == "a\nb\n");
	CHECK_FALSE(text_edit->has_undo());
	SIGNAL_UNWATCH(text_edit, "text_set");
	memdelete(editor);
}

} // namespace TestDataFileEditor

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
