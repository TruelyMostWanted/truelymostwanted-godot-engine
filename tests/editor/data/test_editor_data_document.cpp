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
#include "tests/test_utils.h"

TEST_FORCE_LINK(test_editor_data_document)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/config/project_settings_migration.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/inspector/file_data_inspector_plugin.h"
#include "editor/settings/editor_settings.h"

#include "modules/modules_enabled.gen.h" // For json, toml, yaml.

namespace TestEditorDataDocument {

#ifdef MODULE_JSON_ENABLED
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

	EditorDataDocument::set_text_of(json, "{");
	CHECK(document->has_error());
	CHECK_FALSE(document->can_edit().is_empty());
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == "{"); // The unsaved text stays as it is.
}

TEST_CASE("[EditorDataDocument] A typed step does not keep its document (#879)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_release.json");
	Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->commit_text(R"({"a": 2})"));
	// The document owns its history: a step that held the document would keep both until the editor ends.
	document.unref();
	CHECK(EditorDataDocument::find(json).is_null());
	undo_redo->undo(); // A step without its document changes nothing.
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == R"({"a": 2})");
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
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
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == edited);
	CHECK(document->is_unsaved());
	CHECK(document->has_undo());

	CHECK_FALSE(document->undo().is_empty());
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == original);
	CHECK_FALSE(document->is_unsaved()); // Back at the saved step.
	CHECK_FALSE(document->redo().is_empty());
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == edited);
	CHECK_FALSE(document->undo().is_empty());
	CHECK(document->undo().is_empty()); // Nothing left to undo.

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] The unsaved state is announced after the step is counted: save, undo, redo, save (#879)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	{
		const Ref<JSON> json = make_json(R"({"a": 1})", "res://test_document_saved_step.json");
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
		REQUIRE(document.is_valid());
		SIGNAL_WATCH(document.ptr(), "unsaved_changed");
		SIGNAL_WATCH(document.ptr(), "saved");
		document->mark_saved(); // Without the manager of the editor the saved step is set here, as after a load.
		SIGNAL_DISCARD("saved");
		SIGNAL_DISCARD("unsaved_changed");
		const Array once = { {} };
		CHECK(document->commit_text(R"({"a": 2})"));
		CHECK(document->is_unsaved());
		SIGNAL_CHECK("unsaved_changed", once);

		document->mark_saved(); // Also what a save of the Script tab calls.
		CHECK_FALSE(document->is_unsaved());
		SIGNAL_CHECK("unsaved_changed", once);
		SIGNAL_CHECK("saved", once);

		CHECK_FALSE(document->undo().is_empty());
		CHECK(document->is_unsaved()); // The file on disk has the newer text.
		SIGNAL_CHECK("unsaved_changed", once);
		CHECK_FALSE(document->redo().is_empty());
		CHECK_FALSE(document->is_unsaved());
		SIGNAL_CHECK("unsaved_changed", once);
		SIGNAL_UNWATCH(document.ptr(), "saved");
		SIGNAL_UNWATCH(document.ptr(), "unsaved_changed");
	}
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A file deleted on disk is unsaved, saving writes it again (#879)") {
	const String path = TestUtils::get_temp_path("test_document_deleted.json");
	const String text = R"({"a": 1})";
	FileAccess::open(path, FileAccess::WRITE)->store_string(text);
	const Ref<JSON> json = make_json(text, path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK_FALSE(document->check_missing());
	CHECK_FALSE(document->is_unsaved());

	REQUIRE(DirAccess::remove_absolute(path) == OK);
	CHECK(document->check_missing());
	CHECK(document->is_unsaved());
	CHECK(EditorDataDocument::get_unsaved_paths().has(path));
	CHECK(document->save() == OK);
	CHECK(FileAccess::get_file_as_string(path) == text);
	CHECK_FALSE(document->check_missing());
	CHECK_FALSE(document->is_unsaved());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[EditorDataDocument] A JSON file that is not UTF-8 shows its error and is never overwritten (#879)") {
	const String path = TestUtils::get_temp_path("test_document_latin.json");
	const Vector<uint8_t> latin = { '[', '\n', '"', 'c', 0xE9, '"', ']' };
	FileAccess::open(path, FileAccess::WRITE)->store_buffer(latin.ptr(), latin.size());
	ERR_PRINT_OFF;
	const String lossy = FileAccess::get_file_as_string(path); // How Godot reads a .json file.
	ERR_PRINT_ON;
	const Ref<JSON> json = make_json(lossy, path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	CHECK(document->get_error_message().contains("UTF-8"));
	CHECK(document->get_text().is_empty()); // As the other formats: no broken letters.
	document->set_mode(EditorDataDocument::MODE_EDIT);
	CHECK(document->get_mode() == EditorDataDocument::MODE_VIEW);
	CHECK(document->save() != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == latin);
	CHECK_FALSE(EditorDataDocument::get_save_refusal(json, path).is_empty());
	CHECK(EditorDataDocument::get_save_refusal(json, path + "2").is_empty()); // Another path is free.

	// Converted: the same file can be read and saved.
	FileAccess::open(path, FileAccess::WRITE)->store_string(String::utf8("[\n\"c\u00e9\"]"));
	EditorDataDocument::set_text_of(json, FileAccess::get_file_as_string(path));
	CHECK_FALSE(document->has_error());
	CHECK(document->save() == OK);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[EditorDataDocument] A failed save keeps the edit as unsaved until the file is written (#879)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const bool safe_save = FileAccess::is_backup_save_enabled();
	FileAccess::set_backup_save(true); // As in the editor: a save replaces the file when it is closed.
	for (const char *ending_text : { "json", "txt", "csv" }) {
		const String ending = ending_text;
		const String path = TestUtils::get_temp_path("document_failed_save." + ending);
		const String original = ending == "json" ? String(R"({"a": 1})") : String("a,b\n1,2\n");
		const String edited = ending == "json" ? String(R"({"a": 2})") : String("a,b\n1,3\n");
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(original);
		file.unref();
		Ref<Resource> resource;
		if (ending == "json") {
			resource = make_json(original, path);
		} else {
			Ref<TextFile> text_file;
			text_file.instantiate();
			REQUIRE(text_file->load_text(path) == OK);
			text_file->set_path_cache(path);
			resource = text_file;
		}
		CHECK(EditorDataDocument::is_written(resource, path));
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(resource);
		if (document.is_null()) {
			CHECK(ending == "txt"); // No data file: only the check of the Script tab.
			EditorDataDocument::set_text_of(resource, edited);
			CHECK_FALSE(EditorDataDocument::is_written(resource, path));
			continue;
		}
		document->mark_saved();
		CHECK(document->commit_text(edited));
		CHECK(document->is_unsaved());
#ifdef WINDOWS_ENABLED
		ERR_PRINT_OFF;
		{
			const Ref<FileAccess> locked = FileAccess::open(path, FileAccess::READ_WRITE); // Another program has the file.
			REQUIRE(locked.is_valid());
			CHECK(document->save() != OK);
		}
		CHECK(document->is_unsaved());
		CHECK(FileAccess::get_file_as_string(path) == original);
		REQUIRE(FileAccess::set_read_only_attribute(path, true) == OK);
		CHECK(EditorDataDocument::get_save_refusal(resource, path).contains(path));
		CHECK(document->save() != OK);
		ERR_PRINT_ON;
		CHECK(document->is_unsaved());
		CHECK(FileAccess::get_file_as_string(path) == original);
		FileAccess::set_read_only_attribute(path, false);
#endif
		CHECK(document->save() == OK);
		CHECK_FALSE(document->is_unsaved());
		CHECK(FileAccess::get_file_as_string(path) == edited);
		undo_redo->clear_history();
	}
	FileAccess::set_backup_save(safe_save);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] A file imported again or changed outside keeps the unsaved edit until it is asked (#879)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String path = TestUtils::get_temp_path("document_changed_outside.json");
	const auto write = [&](const String &p_text) {
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	};
	write(R"({"a": 1})");
	const Ref<JSON> json = make_json(R"({"a": 1})", path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	REQUIRE(document.is_valid());
	document->mark_saved();
	CHECK(document->commit_text(R"({"a": 777})"));
	write(R"({"a": 5, "b": 6})");
	EditorDataDocument::file_changed_on_disk(json);
	CHECK(document->get_text() == R"({"a": 777})");
	CHECK(document->is_unsaved());
	EditorDataDocument::reload_from_disk(json); // The answer "Reload".
	CHECK(document->get_text() == R"({"a": 5, "b": 6})");
	CHECK_FALSE(document->is_unsaved());
	write(R"({"a": 8})");
	EditorDataDocument::file_changed_on_disk(json); // Nothing unsaved: read without a question.
	CHECK(document->get_text() == R"({"a": 8})");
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
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == original);

	// Another text arrives without a step (the case of the old silent revert); the redo must not insert into it.
	const String outside = R"({"hp": 100, "mp": 5})";
	EditorDataDocument::set_text_of(json, outside);
	ERR_PRINT_OFF;
	(void)document->redo();
	ERR_PRINT_ON;
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == outside);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] Comments a dock edit would drop are counted, quoted # are not") {
	CHECK(EditorDataDocument::count_comments("# head\nhp = 100 # health\nname = \"a # b\"\n", "TOML") == 2);
	CHECK(EditorDataDocument::count_comments("path = \"C:\\\\\" # folder\nhp = 100# health\n", "TOML") == 2);
	CHECK(EditorDataDocument::count_comments("text = \"\"\"\na # b\n\"\"\"\" # note\n", "TOML") == 1);
	CHECK(EditorDataDocument::count_comments("path: \"C:\\\\\" # folder\n", "YAML") == 1);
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

TEST_CASE("[EditorDataDocument] A JSON file read again from disk keeps the layout of its text (#879)") {
	const String path = TestUtils::get_temp_path("document_reload_layout.json");
	const auto store = [&](const String &p_text) {
		const Ref<FileAccess> disk = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(disk.is_valid());
		disk->store_string(p_text);
	};
	store("{ \"a\":1 }");
	const Ref<JSON> json = make_json("{ \"a\":1 }", path);
	store("{ \"b\" : [1,2],\n\"a\":2 }\n");
	EditorDataDocument::reload_from_disk(json);
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == "{ \"b\" : [1,2],\n\"a\":2 }\n");
	CHECK(int(Dictionary(json->get_data())["a"]) == 2);
	DirAccess::remove_absolute(path);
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

	EditorDataDocument::set_text_of(json, "{\n\"a\": 1,\n\"b\": }");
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
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == R"({"a": 1})");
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
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == tab->typed);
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
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE_FALSE(locations.is_empty());
	const Ref<FileDataTable> table = FileDataTable::create(json, locations[0]);
	REQUIRE(table.is_valid());
	FileDataTablesDock::edit_set_cells(document->get_history_id(), table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	CHECK(EditorDataDocument::get_text_of(json.ptr()).contains("120"));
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
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == original);
	CHECK_FALSE(document->redo().is_empty());
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == edited);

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
	Ref<FileDataTable> table;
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
	const Ref<FileDataTable> table = FileDataTable::create(json, FileDataTable::find(json)[0]);
	REQUIRE(table.is_valid());
	FileDataTablesDock::edit_set_cells(history_id, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	REQUIRE(document->is_unsaved());
	CHECK(EditorDataDocument::get_unsaved_paths().has(path));

	CHECK(EditorDataDocument::save_all() == 1); // Save All; Ctrl+S in the dock saves through the same call.
	CHECK(FileAccess::get_file_as_string(path) == EditorDataDocument::get_text_of(json.ptr()));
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
	pending.table = FileDataTable::create(json, FileDataTable::find(json)[0]);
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

TEST_CASE("[EditorDataDocument] Save keeps a file that could not be read, and the byte order mark of one that was (#879)") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String path = "user://test_document_unread.csv";
	const auto store = [&](const Vector<uint8_t> &p_bytes) {
		const Ref<FileAccess> disk = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(disk.is_valid());
		disk->store_buffer(p_bytes);
	};
	const Vector<uint8_t> not_utf8 = { 'n', '\n', 0xE9, 0x28, 0xFF, '\n' };
	store(not_utf8);
	Ref<TextFile> file;
	file.instantiate();
	file->set_path_cache(path);
	ERR_PRINT_OFF;
	CHECK(file->load(path) == ERR_INVALID_DATA);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(file);
	REQUIRE(document.is_valid());
	CHECK(document->has_error());
	document->mark_saved();
	CHECK(document->save() != OK);
	REQUIRE(document->commit_text("n\ntyped\n"));
	CHECK(document->save() != OK);
	CHECK(EditorDataDocument::save_all() == 0);
	ERR_PRINT_ON;
	CHECK(document->is_unsaved());
	CHECK(FileAccess::get_file_as_bytes(path) == not_utf8);

	store({ 0xEF, 0xBB, 0xBF, 'n', '\n', '1', '\n' });
	EditorDataDocument::reload_from_disk(file);
	CHECK(document->get_text() == "n\n1\n");
	CHECK_FALSE(document->has_error());
	REQUIRE(document->commit_text("n\n2\n"));
	CHECK(document->save() == OK);
	CHECK_FALSE(document->is_unsaved());
	CHECK(FileAccess::get_file_as_bytes(path) == Vector<uint8_t>({ 0xEF, 0xBB, 0xBF, 'n', '\n', '2', '\n' }));

	DirAccess::remove_absolute(path);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

static int changed_count = 0;

static void count_changed() {
	changed_count++;
}

TEST_CASE("[EditorDataDocument] A plain TextFile with a data ending is a data file: format, error, one changed, table edit (#879)") {
	struct Case {
		const char *ending;
		const char *format;
		const char *broken;
		const char *valid;
		bool table;
	};
	const Case cases[] = {
		{ "cfg", "CFG", "[a]\nx=1\n[b\n", "[a]\nx=1\n", false },
		{ "ini", "INI", "[a]\nx=1\n[b\n", "[item_1]\nhp=1\n\n[item_2]\nhp=2\n", true },
		{ "csv", "CSV", "id,hp\na,\"1\n", "id,hp\na,1\nb,2\n", true },
		{ "tsv", "CSV", "id\thp\na\t\"1\n", "id\thp\na\t1\nb\t2\n", true },
		{ "xml", "XML", "<units><unit hp=\"1\"></units>", "<units><unit hp=\"1\"/><unit hp=\"2\"/></units>\n", true },
#ifdef MODULE_TOML_ENABLED
		{ "toml", "TOML", "a = 1\nb = \n", "[[units]]\nhp = 1\n\n[[units]]\nhp = 2\n", true },
#endif
#ifdef MODULE_YAML_ENABLED
		{ "yaml", "YAML", "a: [1, }\n", "- hp: 1\n- hp: 2\n", true },
#endif
	};
	for (const Case &c : cases) {
		INFO(String(c.ending));
		if (!EditorDataFormats::get_singleton()->has_format(c.format)) {
			continue; // The module is not in this build.
		}
		Ref<TextFile> file;
		file.instantiate();
		file->set_path_cache(String("res://test_plain_text_file.") + c.ending);
		CHECK(EditorDataDocument::is_data_file(file));
		CHECK(EditorDataDocument::is_supported(file));
		CHECK(EditorDataDocument::get_format_of(file)->get_format_name() == c.format);

		changed_count = 0;
		file->connect_changed(callable_mp_static(&count_changed));
		CHECK(EditorDataDocument::set_text_of(file, c.broken) == ERR_PARSE_ERROR);
		CHECK(changed_count == 1);
		CHECK(file->get_text() == String(c.broken));
		const Ref<EditorDataDocument> document = EditorDataDocument::get_for(file);
		REQUIRE(document.is_valid());
		CHECK(document->has_error());
		CHECK(document->get_error_line() > 0);
		CHECK_FALSE(document->can_edit().is_empty());

		CHECK(EditorDataDocument::set_text_of(file, c.valid) == OK);
		CHECK(changed_count == 2);
		CHECK_FALSE(document->has_error());
		CHECK(document->can_edit().is_empty());
		CHECK(EditorDataDocument::can_open_automatically(file) == c.table);
		if (!c.table) {
			continue;
		}
		const Vector<FileDataTable::Location> locations = FileDataTable::find(file);
		REQUIRE(locations.size() == 1);
		const Ref<FileDataTable> table = FileDataTable::create(file, locations[0]);
		REQUIRE(table->get_row_count() == 2);
		table->get_table()->set_cell(1, table->find_column("hp"), 7);
		table->flush();
		CHECK(table->take_last_error() == OK);
		CHECK(changed_count == 3);
		CHECK(file->get_text() == String(c.valid).replace("2\"/>", "7\"/>").replace("hp=2", "hp=7").replace("hp = 2", "hp = 7").replace("hp: 2", "hp: 7").replace("b,2", "b,7").replace("b\t2", "b\t7"));
	}
}

TEST_CASE("[EditorDataDocument] JSON: one changed for a new text, the line of an error counts from 1 (#879)") {
	Ref<JSON> json;
	json.instantiate();
	changed_count = 0;
	json->connect_changed(callable_mp_static(&count_changed));
	CHECK(EditorDataDocument::set_text_of(json, "[1, 2]") == OK);
	CHECK(changed_count == 1);
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == "[1, 2]");
	CHECK(EditorDataDocument::set_text_of(json, "{\n\t\"a\": ,\n}") == ERR_PARSE_ERROR);
	int line = 0;
	CHECK_FALSE(EditorDataDocument::get_error_of(json, line).is_empty());
	CHECK(line == 2);
	// Godot's JSON keeps the message of the old text; the document does not.
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json);
	CHECK(document->has_error());
	CHECK(EditorDataDocument::set_text_of(json, "{}") == OK);
	CHECK_FALSE(document->has_error());
	CHECK(document->get_error_line() == 0);
}

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[EditorDataDocument] YAML with several documents is no table, also as a plain TextFile (#879)") {
	Ref<TextFile> file;
	file.instantiate();
	file->set_path_cache("res://test_documents.yaml");
	file->set_text("- hp: 1\n- hp: 2\n---\n- hp: 3\n");
	CHECK(EditorDataDocument::get_format_of(file)->get_document_count(file->get_text()) == 2);
	CHECK(FileDataTable::find(file).is_empty());
}
#endif // MODULE_YAML_ENABLED

// The settings of the class reference; the format name is the middle part.
static const char *const SIZE_LIMIT_SETTINGS[] = {
	"data_files/json/max_file_size_mb",
	"data_files/csv/max_file_size_mb",
	"data_files/ini/max_file_size_mb",
	"data_files/xml/max_file_size_mb",
	"data_files/yaml/max_file_size_mb",
	"data_files/toml/max_file_size_mb",
	"data_files/binary/max_file_size_mb",
};

// The size limits of the Editor Settings at their defaults; puts the values back at the end of the case.
struct SizeLimitScope {
	EditorSettings *settings = EditorSettings::get_singleton();
	Vector<Variant> old;
	SizeLimitScope() {
		for (const char *setting : SIZE_LIMIT_SETTINGS) {
			old.push_back(settings->get_setting(setting));
			settings->set_setting(setting, settings->property_get_revert(setting));
		}
	}
	~SizeLimitScope() {
		int idx = 0;
		for (const char *setting : SIZE_LIMIT_SETTINGS) {
			settings->set_setting(setting, old[idx++]);
		}
	}
};

constexpr int64_t MIB = 1024 * 1024;

TEST_CASE("[EditorDataDocument][Editor] REQ-9: the size limit is one Editor Setting per data format") {
	const SizeLimitScope scope;
	for (const char *setting : SIZE_LIMIT_SETTINGS) {
		CHECK_MESSAGE(scope.settings->has_setting(setting), setting);
		scope.settings->set_setting(setting, 9);
		for (const char *other : SIZE_LIMIT_SETTINGS) {
			const String format = String(other).get_slicec('/', 1);
			CHECK_MESSAGE(EditorDataDocument::get_max_file_size(format) == (String(other) == setting ? 9 : 4) * MIB, vformat("%s -> %s", setting, format));
		}
		scope.settings->set_setting(setting, 4);
	}
}

TEST_CASE("[EditorDataDocument][Editor] REQ-44: every format starts with 4 MiB and can be changed by itself") {
	const SizeLimitScope scope;
	for (const char *setting : SIZE_LIMIT_SETTINGS) {
		CHECK_MESSAGE(int(scope.settings->property_get_revert(setting)) == 4, setting);
		CHECK_MESSAGE(EditorDataDocument::get_max_file_size(String(setting).get_slicec('/', 1)) == 4 * MIB, setting);
	}
	scope.settings->set_setting("data_files/csv/max_file_size_mb", 32);
	CHECK(EditorDataDocument::get_max_file_size("CSV") == 32 * MIB);
	CHECK(EditorDataDocument::get_max_file_size("JSON") == 4 * MIB);
	// A value below 1 counts as 1.
	for (int value : { 0, -5 }) {
		scope.settings->set_setting("data_files/csv/max_file_size_mb", value);
		CHECK(EditorDataDocument::get_max_file_size("CSV") == MIB);
	}
}

TEST_CASE("[EditorDataDocument][Editor] REQ-9: a file has the limit of its format, the hint names the setting and the size") {
	const SizeLimitScope scope;
	// 1.5 MiB of text.
	const Ref<JSON> json = make_json("\"" + String("x").repeat(1536 * 1024) + "\"", "res://test_document_limit.json");
	scope.settings->set_setting("data_files/csv/max_file_size_mb", 1);
	CHECK_FALSE(EditorDataDocument::is_too_large(json));
	scope.settings->set_setting("data_files/json/max_file_size_mb", 1);
	CHECK(EditorDataDocument::is_too_large(json));

	const String hint = EditorDataDocument::get_too_large_hint("JSON", 3 * MIB);
	CHECK_MESSAGE(hint.contains("data_files/json/max_file_size_mb"), hint);
	CHECK_MESSAGE(hint.contains(String::humanize_size(3 * MIB)), hint);
	CHECK_MESSAGE(hint.contains(String::humanize_size(MIB)), hint);

	// The ending decides; CFG has the limit of INI.
	CHECK(EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path("res://a.json")) == "data_files/json/max_file_size_mb");
	CHECK(EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path("res://a.cfg")) == "data_files/ini/max_file_size_mb");
#ifdef MODULE_CSV_ENABLED
	CHECK(EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path("res://a.tsv")) == "data_files/csv/max_file_size_mb");
#endif
#ifdef MODULE_YAML_ENABLED
	CHECK(EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path("res://a.yml")) == "data_files/yaml/max_file_size_mb");
#endif
#ifdef MODULE_BINARY_LAYOUT_ENABLED
	CHECK(EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path("res://a.bin")) == "data_files/binary/max_file_size_mb");
#endif
}

TEST_CASE("[EditorDataDocument] REQ-10: the two project settings are gone, a project that still has them opens without an error") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String docks = "data_files/docks/max_file_size_mb";
	const String document = "filesystem/data_tables/document_limit_mb";
	CHECK_FALSE(settings->has_setting(docks));
	CHECK_FALSE(settings->has_setting(document));
	CHECK(ProjectSettingsMigration::get_new_name("application/data_tables/document_limit_mb").is_empty());

	// An old project.godot: the values are kept and ignored.
	settings->set_setting(docks, 1);
	settings->set_setting(document, 1);
	ProjectSettingsMigration::migrate(settings);
	const Ref<JSON> json = make_json("\"" + String("x").repeat(1536 * 1024) + "\"", "res://test_document_old_settings.json");
	CHECK_FALSE(EditorDataDocument::is_too_large(json));
	CHECK(EditorDataDocument::get_for(json).is_valid());
	settings->set_setting(docks, Variant());
	settings->set_setting(document, Variant());
}
#endif // MODULE_JSON_ENABLED
} // namespace TestEditorDataDocument

#endif // TOOLS_ENABLED
