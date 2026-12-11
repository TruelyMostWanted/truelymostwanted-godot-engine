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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_editor_data_document)

#ifdef TOOLS_ENABLED

#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/editor_data_document.h"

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
	DataTableActions::test_undo_redo = undo_redo;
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

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataDocument] An undo that lands on an error leaves Edit Mode") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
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

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

} // namespace TestEditorDataDocument

#endif // TOOLS_ENABLED
