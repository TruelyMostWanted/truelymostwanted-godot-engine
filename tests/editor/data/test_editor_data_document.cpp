/**************************************************************************/
/*  test_editor_data_document.cpp                                         */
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

#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_editor_data_document)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/inspector/file_data_inspector_plugin.h"

namespace TestEditorDataDocument {

static Ref<JSON> make_json(const String &p_text, const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	json->parse(p_text, true);
	json->set_path_cache(p_path);
	return json;
}

TEST_CASE("[EditorDataDocument] One document per file, none for other text files") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_one.json");
	const Ref<EditorDataDocument> first = EditorDataDocument::get_for(json);
	REQUIRE(first.is_valid());
	CHECK(EditorDataDocument::get_for(json) == first);
	CHECK(first->get_mode() == EditorDataDocument::MODE_VIEW);
	CHECK(first->get_history_id() < 0);

	Ref<TextFile> notes;
	notes.instantiate();
	notes->set_path_cache("res://test_document_notes.txt");
	CHECK(EditorDataDocument::get_for(notes).is_null());
	const Ref<JSON> other = make_json(R"({"a": 1})", "res://test_document_one.json");
	CHECK(EditorDataDocument::get_for(other) != first);
}

TEST_CASE("[EditorDataDocument] Edit Mode is refused while the text has an error") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_mode.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->can_edit().is_empty());
	document->set_edited_in(EditorDataDocument::tree_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->get_mode() == EditorDataDocument::MODE_EDIT);
	document->set_mode(EditorDataDocument::MODE_VIEW);
	CHECK(document->get_edited_in() == StringName());

	json->set_text("{");
	CHECK(document->has_error());
	CHECK_FALSE(document->can_edit().is_empty());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);
	CHECK(json->get_text() == "{"); // The unsaved text stays as it is.
}

TEST_CASE("[EditorDataDocument] One undo step per commit, shared undo and unsaved state") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String original = R"({"a": 1})";
	const Ref<JSON> json = make_json(original, "res://test_document_undo.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->mark_saved();
	CHECK_FALSE(document->is_unsaved());

	const String edited = R"({"a": 2})";
	CHECK(document->commit_text(edited));
	CHECK_FALSE(document->commit_text(edited)); // Unchanged: no step.
	CHECK(json->get_text() == edited);
	CHECK(document->is_unsaved());
	CHECK(document->has_undo());

	CHECK_FALSE(document->undo().is_empty());
	CHECK(json->get_text() == original);
	CHECK_FALSE(document->is_unsaved()); // Back at the saved step.
	CHECK_FALSE(document->redo().is_empty());
	CHECK(json->get_text() == edited);
	CHECK_FALSE(document->undo().is_empty());
	CHECK(document->undo().is_empty()); // Nothing left to undo.

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] An undo that lands on an error leaves Edit Mode") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_error.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->commit_text("{"));
	CHECK(document->has_error());
	CHECK(document->get_error_line() >= 0);
	CHECK(document->commit_text(R"({"a": 3})"));
	CHECK_FALSE(document->has_error());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	REQUIRE(document->get_mode() == EditorDataDocument::MODE_EDIT);
	(void)document->undo();
	CHECK(document->has_error());
	CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A committed text is announced, so the Script tab follows dock edits") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_signal.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	SIGNAL_WATCH(document.ptr(), "text_changed");
	CHECK(document->commit_text(R"({"a": 1, "b": 2})", "Add Attribute"));
	const Array empty_signal_args = { {} };
	SIGNAL_CHECK("text_changed", empty_signal_args);
	CHECK_FALSE(document->commit_text(R"({"a": 1, "b": 2})"));
	SIGNAL_CHECK_FALSE("text_changed");
	SIGNAL_UNWATCH(document.ptr(), "text_changed");

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A step on a text changed outside the history is refused, never spliced") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String original = R"({"hp": 100})";
	const Ref<JSON> json = make_json(original, "res://test_document_refuse.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->commit_text(R"({"hp": 100, "x": ""})", "Add Attribute"));
	CHECK_FALSE(document->undo().is_empty());
	CHECK(json->get_text() == original);

	// Another text arrives without a step (the case of the old silent revert); the redo must not insert into it.
	const String outside = R"({"hp": 100, "mp": 5})";
	json->set_text(outside);
	ERR_PRINT_OFF;
	(void)document->redo();
	ERR_PRINT_ON;
	CHECK(json->get_text() == outside);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Comments a dock edit would drop are counted, quoted # are not") {
	CHECK(EditorDataDocument::count_comments("# head\nhp = 100 # health\nname = \"a # b\"\n", "TOML") == 2);
	CHECK(EditorDataDocument::count_comments("# head\nlist:\n  - a # one\nurl: x#y\n", "YML") == 2);
	CHECK(EditorDataDocument::count_comments("<a><!-- one --><b/><!-- two --></a>", "XML") == 2);
	CHECK(EditorDataDocument::count_comments("{\"a\": \"#\"}", "json") == 0);
	CHECK(EditorDataDocument::count_comments("hp = 100\n", "TOML") == 0);
	CHECK(EditorDataDocument::count_comments("title: it's done # note\nname: '#a'\n", "YAML") == 1); // An apostrophe in a word opens no string.

	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_comments.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->get_comments_lost_by_dock_edit() == 0); // JSON keeps its text: no question.
}

TEST_CASE("[EditorDataDocument] A reload from disk ends the history and announces the new text (#871)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_reloaded.json");
	CHECK(EditorDataDocument::find(json).is_null()); // find() never creates a document.
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(EditorDataDocument::find(json) == document);
	CHECK(document->commit_text(R"({"a": 2})", "Set Value"));
	CHECK(document->is_unsaved());

	json->parse(R"({"b": 3})", true); // The text read from disk.
	SIGNAL_WATCH(document.ptr(), "reloaded");
	SIGNAL_WATCH(document.ptr(), "text_changed");
	SIGNAL_WATCH(json.ptr(), "changed");
	document->reloaded();
	const Array empty_signal_args = { {} };
	SIGNAL_CHECK("reloaded", empty_signal_args);
	SIGNAL_CHECK("text_changed", empty_signal_args);
	SIGNAL_CHECK("changed", empty_signal_args);
	SIGNAL_UNWATCH(json.ptr(), "changed");
	SIGNAL_UNWATCH(document.ptr(), "text_changed");
	SIGNAL_UNWATCH(document.ptr(), "reloaded");
	CHECK_FALSE(document->is_unsaved());
	CHECK_FALSE(document->has_undo());

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Edit Mode is announced; a refusal names the line of the error (#871)") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_announce.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	SIGNAL_WATCH(document.ptr(), "mode_changed");
	document->set_edited_in(EditorDataDocument::tables_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	const Array edit_args = { { int(EditorDataDocument::MODE_EDIT) } };
	SIGNAL_CHECK("mode_changed", edit_args);
	CHECK(document->get_edited_in() == EditorDataDocument::tables_dock());
	// The Tree dock reads the same document, so it agrees on the mode.
	CHECK(EditorDataDocument::get_for(json)->get_mode() == EditorDataDocument::MODE_EDIT);
	document->set_mode(EditorDataDocument::MODE_VIEW);
	SIGNAL_DISCARD("mode_changed");

	json->set_text("{\n\"a\": 1,\n\"b\": }");
	REQUIRE(document->has_error());
	const int line = document->get_error_line();
	CHECK(line == 3);
	CHECK(document->can_edit().contains(itos(line)));
	document->set_mode(EditorDataDocument::MODE_EDIT);
	SIGNAL_CHECK_FALSE("mode_changed");
	SIGNAL_UNWATCH(document.ptr(), "mode_changed");
}

TEST_CASE("[EditorDataDocument] The last released Ref ends the document; the next one starts in View Mode (#871)") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_released.json");
	{
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
		REQUIRE(document.is_valid());
		document->set_mode(EditorDataDocument::MODE_EDIT);
		CHECK(EditorDataDocument::find(json) == document);
	}
	CHECK(EditorDataDocument::find(json).is_null());
	const Ref<EditorDataDocument> again = EditorDataDocument::get_for(json);
	REQUIRE(again.is_valid());
	CHECK(again->get_mode() == EditorDataDocument::MODE_VIEW);
}

TEST_CASE("[EditorDataDocument] Undo and redo on an empty history do nothing and print nothing (#871)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_empty_history.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->mark_saved(); // Without the EditorUndoRedoManager the saved step is set here, as after a load.
	CHECK_FALSE(document->has_undo());
	CHECK(document->undo().is_empty());
	CHECK(document->redo().is_empty());
	CHECK(json->get_text() == R"({"a": 1})");
	CHECK_FALSE(document->is_unsaved());

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Empty, empty-container and scalar texts get a document without errors (#871)") {
	for (const String &text : { String(), String("{}"), String("[]"), String("42") }) {
		const Ref<JSON> json = make_json(text, "res://test_document_shapes.json");
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
		REQUIRE(document.is_valid());
		document->set_mode(EditorDataDocument::MODE_EDIT);
		document->set_mode(EditorDataDocument::MODE_VIEW);
		CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);
	}
}

TEST_CASE("[EditorDataDocument] A dock that holds the file keeps it: closing the Script tab asks nothing (#871)") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_held.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK_FALSE(document->is_held_by_dock());
	const int history_id = EditorDataDocument::acquire_history(json);
	CHECK(history_id == document->get_history_id()); // The dock shares the history of the document.
	CHECK(document->is_held_by_dock());
	// The Script tab still has the document, so the history stays when the dock lets go.
	CHECK_FALSE(EditorDataDocument::release_history(history_id));
	CHECK_FALSE(document->is_held_by_dock());
}

TEST_CASE("[EditorDataDocument] The Inspector preview reads the unsaved text of the document (#871)") {
	const String path = "res://test_document_preview_missing.json"; // Not on disk: only the text can give records.
	const FileDataInspectorPlugin::Summary disk = FileDataInspectorPlugin::summarize(path);
	CHECK_FALSE(disk.ok);
	const FileDataInspectorPlugin::Summary unsaved = FileDataInspectorPlugin::summarize(path, R"({"items": [{"id": 1, "name": "Sword"}, {"id": 2, "name": "Shield"}]})", true);
	REQUIRE(unsaved.ok);
	CHECK(unsaved.record_count == 2);
	REQUIRE(unsaved.rows.size() == 2);
	CHECK(unsaved.rows[1][1] == "Shield");
}

TEST_CASE("[EditorDataDocument] SQLite, binary files and resources that are no text have no document (#871 V2)") {
	Ref<Resource> resource;
	resource.instantiate();
	CHECK(EditorDataDocument::get_for(resource).is_null());
	for (const String &path : { String("res://test_document_v2.db"), String("res://test_document_v2.sqlite"), String("res://test_document_v2.bin") }) {
		Ref<TextFile> file;
		file.instantiate();
		file->set_path_cache(path);
		CHECK_MESSAGE(EditorDataDocument::get_for(file).is_null(), path);
	}
	if (ClassDB::class_exists("BinaryLayout")) {
		const Ref<Resource> layout = Object::cast_to<Resource>(ClassDB::instantiate("BinaryLayout"));
		CHECK(EditorDataDocument::get_for(layout).is_null());
	}
}

// Stands in for the Script tab: commits what is typed when the document asks for it.
class TestTypingScriptTab : public Object {
public:
	Ref<EditorDataDocument> document;
	String typed;
	void flush() { document->commit_text(typed); }
};

TEST_CASE("[EditorDataDocument] Switching to Edit Mode carries the typed text over and asks nothing (#871 V7)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_v7.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	TestTypingScriptTab *tab = memnew(TestTypingScriptTab);
	tab->document = document;
	tab->typed = R"({"a": 7})";
	document->connect(SNAME("flush_requested"), callable_mp(tab, &TestTypingScriptTab::flush));
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->get_mode() == EditorDataDocument::MODE_EDIT);
	CHECK(json->get_text() == tab->typed);
	CHECK(document->is_unsaved());
	document->disconnect(SNAME("flush_requested"), callable_mp(tab, &TestTypingScriptTab::flush));
	memdelete(tab);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A dock edit in Edit Mode changes the text at once, not the disk (#871 U1)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String path = "user://test_document_u1.json";
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 }\n]\n";
	{
		const Ref<FileAccess> disk = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(disk.is_valid());
		disk->store_string(original);
	}
	const Ref<JSON> json = make_json(original, path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->mark_saved();
	document->set_edited_in(EditorDataDocument::tables_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	const Vector<EditorDataTable::Location> locations = EditorDataTable::find_tables(json);
	REQUIRE_FALSE(locations.is_empty());
	const Ref<EditorDataTable> table = EditorDataTable::create_for(json, locations[0]);
	REQUIRE(table.is_valid());
	FileDataTablesDock::edit_set_cells(document->get_history_id(), table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	CHECK(json->get_text().contains("120"));
	CHECK(document->is_unsaved());
	CHECK(FileAccess::get_file_as_string(path) == original);
	DirAccess::remove_absolute(path);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Undo and redo of a step in a large text give the exact text back (#871 U8)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	String original = "[\n";
	for (int i = 0; i < 20000; i++) {
		original += vformat("\t{ \"id\": %d, \"name\": \"item\" },\n", i);
	}
	original += "\t{ \"id\": -1, \"name\": \"item\" }\n]\n";
	const Ref<JSON> json = make_json(original, "res://test_document_u8.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	// The same line again in the middle: a change that a diff could place at many spots.
	const int middle = original.find("\t{ \"id\": 10000,");
	const String edited = original.insert(middle, "\t{ \"id\": 9999, \"name\": \"item\" },\n");
	REQUIRE(document->commit_text(edited));
	CHECK_FALSE(document->undo().is_empty());
	CHECK(json->get_text() == original);
	CHECK_FALSE(document->redo().is_empty());
	CHECK(json->get_text() == edited);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A moved file keeps its document (#871 C3)") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_c3.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	json->set_path_cache("res://moved/test_document_c3.json");
	CHECK(EditorDataDocument::find(json) == document);
	CHECK(EditorDataDocument::get_for(json) == document);
	CHECK(document->get_mode() == EditorDataDocument::MODE_EDIT);
}

TEST_CASE("[EditorDataDocument] A disk change in Edit Mode ends the history; an error leaves Edit Mode (#871 C6)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_c6.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->set_edited_in(EditorDataDocument::tree_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->commit_text(R"({"a": 2})", "Set Value"));

	json->parse(R"({"b": 3})", true); // A valid text from disk: Edit Mode stays.
	document->reloaded();
	CHECK(document->get_mode() == EditorDataDocument::MODE_EDIT);
	CHECK_FALSE(document->has_undo());
	CHECK_FALSE(document->is_unsaved());

	ERR_PRINT_OFF;
	json->parse("{", true); // A text with an error from disk: back to View Mode.
	ERR_PRINT_ON;
	document->reloaded();
	CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);
	CHECK(document->get_edited_in() == StringName());

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A disk change asks first only while a dock holds unsaved edits (#871 C7)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_c7.json");
	CHECK_FALSE(EditorDataDocument::must_ask_before_reload(json)); // No document: read it again silently.
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->mark_saved();
	CHECK_FALSE(EditorDataDocument::must_ask_before_reload(json));
	CHECK(document->commit_text(R"({"a": 2})", "Set Value"));
	CHECK(EditorDataDocument::must_ask_before_reload(json));
	document->mark_saved();
	CHECK_FALSE(EditorDataDocument::must_ask_before_reload(json));

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

// A cell editor of a dock that is still open when Save is pressed: it commits on `flush_requested`.
class PendingCellEdit : public Object {
public:
	int history_id = 0;
	Ref<EditorDataTable> table;
	void commit() {
		if (table.is_valid()) {
			FileDataTablesDock::edit_set_cells(history_id, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 250.0 });
			table.unref(); // Once, like a closed cell editor.
		}
	}
};

static Ref<JSON> make_json_on_disk(const String &p_text, const String &p_path) {
	const Ref<FileAccess> disk = FileAccess::open(p_path, FileAccess::WRITE);
	if (disk.is_valid()) {
		disk->store_string(p_text);
	}
	return make_json(p_text, p_path);
}

TEST_CASE("[EditorDataDocument] Save writes a file open only in a dock and marks it saved (#871 U9, U10)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String path = "user://test_document_u9.json";
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 }\n]\n";
	const Ref<JSON> json = make_json_on_disk(original, path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	const int history_id = EditorDataDocument::acquire_history(json); // Only the dock holds the file: no Script tab.
	REQUIRE(history_id == document->get_history_id());
	document->mark_saved();
	document->set_edited_in(EditorDataDocument::tables_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	const Ref<EditorDataTable> table = EditorDataTable::create_for(json, EditorDataTable::find_tables(json)[0]);
	REQUIRE(table.is_valid());
	FileDataTablesDock::edit_set_cells(history_id, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	REQUIRE(document->is_unsaved());
	CHECK(EditorDataDocument::get_unsaved_paths().has(path));

	CHECK(EditorDataDocument::save_all() == 1); // Save All; Ctrl+S in the dock saves through the same call.
	CHECK(FileAccess::get_file_as_string(path) == json->get_text());
	CHECK(FileAccess::get_file_as_string(path).contains("120"));
	CHECK_FALSE(document->is_unsaved());
	CHECK_FALSE(EditorDataDocument::get_unsaved_paths().has(path));
	CHECK(EditorDataDocument::save_all() == 0); // Nothing unsaved is left.

	EditorDataDocument::release_history(history_id);
	DirAccess::remove_absolute(path);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Save commits a pending cell edit first (#871 U7)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String path = "user://test_document_u7.json";
	const Ref<JSON> json = make_json_on_disk("[\n\t{ \"name\": \"knight\", \"hp\": 100 }\n]\n", path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->set_edited_in(EditorDataDocument::tables_dock());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	document->mark_saved();
	PendingCellEdit pending;
	pending.history_id = document->get_history_id();
	pending.table = EditorDataTable::create_for(json, EditorDataTable::find_tables(json)[0]);
	REQUIRE(pending.table.is_valid());
	document->connect(SNAME("flush_requested"), callable_mp(&pending, &PendingCellEdit::commit));
	SIGNAL_WATCH(document.ptr(), "saved");

	REQUIRE_FALSE(document->is_unsaved()); // The open cell is the only change.
	CHECK(EditorDataDocument::save_all() == 1); // Save All takes it too.
	CHECK(FileAccess::get_file_as_string(path).contains("250")); // The open cell is in the written bytes.
	CHECK_FALSE(document->is_unsaved());
	const Array empty_signal_args = { {} };
	SIGNAL_CHECK("saved", empty_signal_args);

	SIGNAL_UNWATCH(document.ptr(), "saved");
	document->disconnect(SNAME("flush_requested"), callable_mp(&pending, &PendingCellEdit::commit));
	DirAccess::remove_absolute(path);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Save is refused for a file without a path (#871 U9)") {
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_no_path.json");
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	json->set_path_cache(String());
	ERR_PRINT_OFF;
	CHECK(document->save() == ERR_FILE_BAD_PATH);
	ERR_PRINT_ON;
}

} // namespace TestEditorDataDocument

#endif // TOOLS_ENABLED
