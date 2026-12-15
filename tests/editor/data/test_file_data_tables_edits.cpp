/**************************************************************************/
/*  test_file_data_tables_edits.cpp                                       */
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

TEST_FORCE_LINK(test_file_data_tables_edits)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/csv_format.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_file.h"
#include "editor/data/editor_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "tests/test_utils.h"

namespace TestFileDataTablesEdits {

static Ref<EditorDataTable> open_table(const Ref<Resource> &p_resource) {
	const Vector<EditorDataTable::Location> locations = EditorDataTable::find_tables(p_resource);
	CHECK_FALSE(locations.is_empty());
	return locations.is_empty() ? Ref<EditorDataTable>() : EditorDataTable::create_for(p_resource, locations[0]);
}

TEST_CASE("[FileDataTablesDock] CSV edits are undone with inverse operations") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::NIL);

	// One action per edit, applied right away.
	FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ "90" });
	CHECK(table->get_cell(1, 1) == Variant("90"));
	CHECK(FileDataTablesDock::edit_insert_row(0, table, 1) == 1);
	CHECK(table->get_row_count() == 3);
	CHECK_FALSE(table->has_cell(1, 0));
	CHECK(csv->get_row(1).size() == 2); // Empty cells, so the row is no blank line.
	FileDataTablesDock::edit_remove_rows(0, table, PackedInt32Array({ 2, 0, 2 }));
	CHECK(table->get_row_count() == 1);
	FileDataTablesDock::edit_rename_column(0, table, 1, "health");
	CHECK(table->get_column_name(1) == StringName("health"));
	FileDataTablesDock::edit_remove_column(0, table, 1);
	CHECK(table->get_column_count() == 1);
	CHECK(undo_redo->get_history_count() == 5);

	// Undo brings back every row, column and value in its place.
	while (undo_redo->undo()) {
	}
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 0) == Variant("knight"));
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(table->get_cell(1, 1) == Variant("80"));
	CHECK(csv->get_cell(0, 1) == "100");

	while (undo_redo->redo()) {
	}
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_column_count() == 1);
	CHECK_FALSE(table->has_cell(0, 0));

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] Text sources are undone with their exact text") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n";
	REQUIRE(json->parse(original, true) == OK);
	Ref<EditorDataTable> table = open_table(json);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::STRING);

	FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	CHECK(table->get_cell(0, 1) == Variant(120));
	FileDataTablesDock::edit_insert_row(0, table, 2);
	CHECK(table->get_row_count() == 3);
	CHECK(EditorDataDocument::get_text_of(json.ptr()) != original);

	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(json->get_parsed_text() == original);
	CHECK(table->get_row_count() == 2);
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(0, 1) == Variant(120));
	CHECK(table->get_row_count() == 2);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] XML column edits keep the attributes of the elements") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<items>\n\t<item name=\"sword\" damage=\"5\"/>\n\t<item name=\"shield\" damage=\"0\"/>\n</items>\n", true) == OK);
	Ref<EditorDataTable> table = open_table(xml);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_column_count() == 2);

	// The steps of the playtest (#873): + Column, rename the first column, Change Type of the second, remove the last.
	FileDataTablesDock::edit_add_column(0, table, "extra", Variant::STRING, -1);
	FileDataTablesDock::edit_rename_column(0, table, 0, "title");
	CHECK(table->get_column_name(0) == StringName("title")); // The renamed column keeps its place.
	// Text that is no number: the type stays and no cell is dropped.
	const int damage = table->get_table()->find_column("damage");
	REQUIRE(damage != -1);
	FileDataTablesDock::edit_retype_column(0, table, damage, Variant::FLOAT);
	const int extra = table->get_table()->find_column("extra");
	REQUIRE(extra != -1);
	FileDataTablesDock::edit_remove_column(0, table, extra);

	const String text = EditorDataDocument::get_text_of(xml.ptr());
	CHECK(text.contains("title=\"sword\""));
	CHECK(text.contains("title=\"shield\""));
	CHECK(text.contains("damage="));
	CHECK_FALSE(text.contains("<item/>"));
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_row_count() == 2);

	// Undo gives back the file as it was.
	while (undo_redo->undo()) {
	}
	CHECK(EditorDataDocument::get_text_of(xml.ptr()).contains("name=\"sword\" damage=\"5\""));

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] INI: a one-section table keeps its row, Delete and Ctrl+Z lose nothing") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const String text = "; audio\n[Audiobus.Master]\nvolume_db=0.0\n\n[Window]\nwidth=1280\nheight=720\n\n[knight]\nhp=100\nspeed=4\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Vector<EditorDataTable::Location> locations = EditorDataTable::find_tables(ini);
	REQUIRE(locations.size() == 3);
	REQUIRE(locations[1].key == Variant("Window"));
	Ref<EditorDataTable> window = EditorDataTable::create_for(ini, locations[1]);
	REQUIRE(window->get_row_count() == 1);
	REQUIRE(window->get_column_count() == 2);

	// Delete (finding 1) and Insert (findings 2, 3) are refused: one section is one row, nothing is recorded.
	FileDataTablesDock::edit_remove_rows(0, window, PackedInt32Array({ 0 }));
	CHECK(window->take_last_error() == ERR_INVALID_PARAMETER);
	FileDataTablesDock::edit_insert_row(0, window, 1);
	CHECK(window->take_last_error() == ERR_INVALID_PARAMETER);
	CHECK(undo_redo->get_history_count() == 0);
	CHECK_FALSE(undo_redo->undo());
	CHECK(window->get_row_count() == 1);
	CHECK(window->get_column_count() == 2);
	CHECK(ini->get_parsed_text() == text);

	// A cell edit still writes `[Window]`, never `[Window.0]`.
	FileDataTablesDock::edit_set_cells(0, window, PackedInt32Array({ 0 }), PackedInt32Array({ window->find_column("width") }), Array{ 1920 });
	CHECK(ini->get_parsed_text() == text.replace("width=1280", "width=1920"));
	CHECK(ini->get_sections() == PackedStringArray({ "Audiobus.Master", "Window", "knight" }));
	CHECK(undo_redo->undo());
	CHECK(ini->get_parsed_text() == text);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A plain value on the file root stays plain when undo puts its row back") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("{ \"title\": \"Sample\", \"stats\": { \"knight\": { \"hp\": 100 } } }", true) == OK);
	EditorDataTable::Location location;
	location.kind = SNAME("document");
	location.key = String(); // The file root, as the Tree dock opens it.
	Ref<EditorDataTable> root = EditorDataTable::create_for(json, location);
	REQUIRE(root.is_valid());
	REQUIRE(root->get_row_count() == 2);
	REQUIRE(root->find_column("value") >= 0);

	// Finding 6: Delete the `title` row, Ctrl+Z, Ctrl+Shift+Z, Ctrl+Z, then edit it: `title` stays a plain value.
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	FileDataTablesDock::edit_remove_rows(0, root, PackedInt32Array({ 0 }));
	CHECK(Dictionary(json->get_data()).size() == 1);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->redo());
	CHECK(undo_redo->undo());
	REQUIRE(root->get_table()->find_row("title") >= 0);
	FileDataTablesDock::edit_set_cells(0, root, PackedInt32Array({ root->get_table()->find_row("title") }), PackedInt32Array({ root->find_column("value") }), Array{ "PT" });
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
	const Dictionary data = json->get_data();
	CHECK(data["title"] == Variant("PT"));
	CHECK(data["stats"].get_type() == Variant::DICTIONARY);
}

TEST_CASE("[FileDataTablesDock] Unchanged cells record nothing") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK_FALSE(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "100" }));
	CHECK(undo_redo->get_history_count() == 0);
	// A paste with one changed cell records only that cell.
	CHECK(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0, 0 }), PackedInt32Array({ 0, 1 }), Array{ "knight", "90" }));
	CHECK(undo_redo->get_history_count() == 1);

	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[{\"id\": 1}, {\"id\": 2}]", true) == OK);
	Ref<EditorDataTable> records = open_table(json);
	REQUIRE(records.is_valid());
	CHECK(undo_redo->get_history_count() == 1);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A row inserted into a CSV survives parsing its text again") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(FileDataTablesDock::edit_insert_row(0, table, 1) == 1);
	const String text = EditorDataDocument::get_text_of(csv.ptr());
	// The Script tab parses the pushed text again (take_over_text()): the new row is a line of empty cells.
	REQUIRE(csv->parse(text, true) == OK);
	CHECK(csv->get_row_count() == 2);
	CHECK(table->get_row_count() == 2);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] History ids come from one counter") {
	const int first = EditorDataDocument::create_history_id();
	const int second = EditorDataDocument::create_history_id();
	CHECK(first <= -1000);
	CHECK(second == first - 1);
}

TEST_CASE("[FileDataTablesDock] Typing in one cell is one undo step") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	const int history = EditorDataDocument::create_history_id();
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "k" }));
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "kn" }));
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "kni" }));
	CHECK(undo_redo->get_history_count() == 1);
	// Another cell is a step of its own.
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 1 }), PackedInt32Array({ 0 }), Array{ "a" }));
	CHECK(undo_redo->get_history_count() == 2);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(table->get_cell(0, 0) == Variant("knight")); // The first old value.
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(0, 0) == Variant("kni")); // The last new value.
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] Column actions are undone, refused edits record nothing") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> source;
	source.instantiate();
	REQUIRE(source->parse("name,hp\nknight,100\narcher,many\n", true) == OK);
	Ref<EditorDataTable> table = open_table(source);
	REQUIRE(table.is_valid());

	FileDataTablesDock::edit_add_column(0, table, "mp", Variant::INT, -1);
	CHECK(table->get_column_count() == 3);
	FileDataTablesDock::edit_remove_column(0, table, 2);
	CHECK(table->get_column_count() == 2);
	// "many" does not convert to int; undo brings the text back.
	FileDataTablesDock::edit_retype_column(0, table, 1, Variant::INT);
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(int(table->get_cell(0, 1)) == 100);
	CHECK(undo_redo->get_history_count() == 3);

	// Refused: nothing changes, nothing is recorded, nothing is printed (the editor shows a toast).
	CHECK_FALSE(FileDataTablesDock::edit_apply(0, "Rename Column", table, DataOperation::rename_column(1, "name")));
	CHECK_FALSE(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "lots" }));
	// A one-cell edit that would merge but does not convert leaves the step as it was.
	CHECK(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120 }));
	CHECK_FALSE(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "lots" }));
	CHECK(int(table->get_cell(0, 1)) == 120);
	CHECK(undo_redo->get_history_count() == 4);

	CHECK(undo_redo->undo());
	CHECK(int(table->get_cell(0, 1)) == 100);
	CHECK(undo_redo->undo());
	CHECK(table->get_column_type(1) == Variant::STRING);
	CHECK(table->get_cell(1, 1) == Variant("many"));
	CHECK(undo_redo->undo());
	CHECK(table->get_column_count() == 3);
	CHECK(table->get_column_name(2) == StringName("mp"));
	CHECK(undo_redo->undo());
	CHECK(table->get_column_count() == 2);
	while (undo_redo->redo()) {
	}
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(int(table->get_cell(0, 1)) == 120);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A row inserted with values is one undo step") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());

	Dictionary values;
	values["name"] = "dropped";
	CHECK(FileDataTablesDock::edit_insert_row(0, table, 1, values) == 1);
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_cell(1, 0) == Variant("dropped"));
	CHECK(undo_redo->get_history_count() == 1);
	CHECK(undo_redo->undo());
	CHECK(table->get_row_count() == 1);
	CHECK_FALSE(undo_redo->undo());
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(1, 0) == Variant("dropped"));

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A merged one-cell step gives back the exact text of the first edit") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n";
	REQUIRE(json->parse(original, true) == OK);
	Ref<EditorDataTable> table = open_table(json);
	REQUIRE(table.is_valid());
	const int history = EditorDataDocument::create_history_id();
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 110.0 }));
	const String after_first = EditorDataDocument::get_text_of(json.ptr());
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 }));
	CHECK(undo_redo->get_history_count() == 1);
	const String after_last = EditorDataDocument::get_text_of(json.ptr());
	CHECK(after_last != after_first);
	// Another cell does not merge, even right after the first.
	CHECK(FileDataTablesDock::edit_set_cells(history, table, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ 70.0 }));
	CHECK(undo_redo->get_history_count() == 2);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == original);
	CHECK(undo_redo->redo());
	CHECK(EditorDataDocument::get_text_of(json.ptr()) == after_last);
	CHECK(table->get_cell(0, 1) == Variant(120));
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A large edit is applied without asking when no editor runs") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/undo_confirm_mb", 1);
	Ref<CSV> csv;
	csv.instantiate();
	String text = "id,name\n";
	for (int row = 0; row < 20000; row++) {
		text += vformat("%d,Unit %d\n", row, row);
	}
	REQUIRE(csv->parse(text, true) == OK);
	Ref<EditorDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	const int history = EditorDataDocument::create_history_id();
	FileDataTablesDock::edit_remove_rows(history, table, PackedInt32Array({ 0, 1, 2 }));
	CHECK(table->get_row_count() == 19997);
	CHECK(undo_redo->get_history_count() == 1);
	CHECK(undo_redo->undo());
	CHECK(table->get_row_count() == 20000);
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/undo_confirm_mb", 32);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[EditorDataFile] Closing a paged file twice is fine") {
	const String path = TestUtils::get_temp_path("view_close_twice.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("id,name\n");
		for (int row = 0; row < 30000; row++) {
			file->store_string(vformat("%d,Unit %d\n", row, row));
		}
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 1);
	{
		Ref<EditorDataFile> data_file = EditorDataFile::open(path);
		REQUIRE(data_file.is_valid());
		CHECK(data_file->get_view().is_valid());
		data_file->close();
		data_file->close(); // The destructor closes once more: no error about a missing connection.
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
}

} // namespace TestFileDataTablesEdits

#endif // TOOLS_ENABLED
