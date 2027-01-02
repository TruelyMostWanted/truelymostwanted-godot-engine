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
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "tests/editor/data/large_text_dock.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, ron, xml.

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestFileDataTablesEdits {

// An XML file with a text; null when the module is off.
static Ref<TextFile> make_xml(const String &p_text) {
	const Ref<TextFile> xml = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("XML")));
	if (xml.is_valid()) {
		xml->set_text(p_text);
		REQUIRE(xml->get_error_message().is_empty());
	}
	return xml;
}

// A CSV file with a text; null when the module is off.
static Ref<TextFile> make_csv(const String &p_text) {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	if (csv.is_valid()) {
		csv->set_text(p_text);
		REQUIRE(csv->get_error_message().is_empty());
	}
	return csv;
}

static String get_csv_cell(const Ref<TextFile> &p_csv, int p_row, const String &p_column) {
	return Dictionary(Array(p_csv->get("data"))[p_row])[p_column];
}

static Ref<FileDataTable> open_table(const Ref<Resource> &p_resource) {
	const Vector<FileDataTable::Location> locations = FileDataTable::find(p_resource);
	CHECK_FALSE(locations.is_empty());
	return locations.is_empty() ? Ref<FileDataTable>() : FileDataTable::create(p_resource, locations[0]);
}

// An INI file with a text; null when the module is off.
static Ref<TextFile> make_ini(const String &p_text) {
	const Ref<TextFile> ini = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("INI")));
	if (ini.is_valid()) {
		ini->set_text(p_text);
		REQUIRE(ini->get_error_message().is_empty());
	}
	return ini;
}

TEST_CASE("[FileDataTablesDock] CSV edits are undone with inverse operations") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<TextFile> csv = make_csv("name,hp\nknight,100\narcher,80\n");
	Ref<FileDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());

	// One action per edit, applied right away.
	FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ "90" });
	CHECK(table->get_cell(1, 1) == Variant("90"));
	CHECK(FileDataTablesDock::edit_insert_row(0, table, 1) == 1);
	CHECK(table->get_row_count() == 3);
	CHECK_FALSE(table->has_cell(1, 0));
	CHECK(Array(csv->get("data")).size() == 3); // Empty cells, so the row is no blank line.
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
	CHECK(get_csv_cell(csv, 0, "hp") == "100");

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
	Ref<FileDataTable> table = open_table(json);
	REQUIRE(table.is_valid());
	CHECK_FALSE(table->get_kept_text().is_empty());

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

#ifdef MODULE_RON_ENABLED
TEST_CASE("[FileDataTablesDock] RON keeps the spelling and the comments of 1,000 rows when a column is renamed") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	String text = "[\n";
	for (int i = 0; i < 1000; i++) {
		text += vformat("    Enemy(name: \"e%d\", hp: 0xFF), // c%d\n", i, i);
	}
	text += "]\n";
	const Ref<TextFile> ron = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("RON")));
	REQUIRE(ron.is_valid());
	ron->set_text(text);
	const Ref<FileDataTable> table = open_table(ron);
	REQUIRE(table.is_valid());

	FileDataTablesDock::edit_rename_column(0, table, table->get_table()->find_column("hp"), "health");
	CHECK(EditorDataDocument::get_text_of(ron.ptr()) == text.replace("hp:", "health:"));
	undo_redo->undo();
	CHECK(EditorDataDocument::get_text_of(ron.ptr()) == text);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}
#endif // MODULE_RON_ENABLED

TEST_CASE("[FileDataTablesDock] XML column edits keep the attributes of the elements") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<TextFile> xml = make_xml("<items>\n\t<item name=\"sword\" damage=\"5\"/>\n\t<item name=\"shield\" damage=\"0\"/>\n</items>\n");
	Ref<FileDataTable> table = open_table(xml);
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
	const Ref<TextFile> ini = make_ini(text);
	const Vector<FileDataTable::Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 3);
	REQUIRE(locations[1].key == Variant("Window"));
	Ref<FileDataTable> window = FileDataTable::create(ini, locations[1]);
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
	CHECK(ini->get_text() == text);

	// A cell edit still writes `[Window]`, never `[Window.0]`.
	FileDataTablesDock::edit_set_cells(0, window, PackedInt32Array({ 0 }), PackedInt32Array({ window->find_column("width") }), Array{ 1920 });
	CHECK(ini->get_text() == text.replace("width=1280", "width=1920"));
	CHECK(Dictionary(ini->get("data")).keys() == Array({ "Audiobus.Master", "Window", "knight" }));
	CHECK(undo_redo->undo());
	CHECK(ini->get_text() == text);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A plain value on the file root stays plain when undo puts its row back") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("{ \"title\": \"Sample\", \"stats\": { \"knight\": { \"hp\": 100 } } }", true) == OK);
	FileDataTable::Location location;
	location.key = String(); // The file root, as the Tree dock opens it.
	Ref<FileDataTable> root = FileDataTable::create(json, location);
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
	const Ref<TextFile> csv = make_csv("name,hp\nknight,100\n");
	Ref<FileDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK_FALSE(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "100" }));
	CHECK(undo_redo->get_history_count() == 0);
	// A paste with one changed cell records only that cell.
	CHECK(FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 0, 0 }), PackedInt32Array({ 0, 1 }), Array{ "knight", "90" }));
	CHECK(undo_redo->get_history_count() == 1);

	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[{\"id\": 1}, {\"id\": 2}]", true) == OK);
	Ref<FileDataTable> records = open_table(json);
	REQUIRE(records.is_valid());
	CHECK(undo_redo->get_history_count() == 1);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] A row inserted into a CSV survives parsing its text again") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const Ref<TextFile> csv = make_csv("name,hp\nknight,100\n");
	Ref<FileDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(FileDataTablesDock::edit_insert_row(0, table, 1) == 1);
	const String text = EditorDataDocument::get_text_of(csv.ptr());
	// The Script tab parses the pushed text again (take_over_text()): the new row is a line of empty cells.
	csv->set_text(text);
	REQUIRE(csv->get_error_message().is_empty());
	CHECK(Array(csv->get("data")).size() == 2);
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
	const Ref<TextFile> csv = make_csv("name,hp\nknight,100\narcher,80\n");
	Ref<FileDataTable> table = open_table(csv);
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
	const Ref<TextFile> source = make_csv("name,hp\nknight,100\narcher,many\n");
	Ref<FileDataTable> table = open_table(source);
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
	const Ref<TextFile> csv = make_csv("name,hp\nknight,100\n");
	Ref<FileDataTable> table = open_table(csv);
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
	Ref<FileDataTable> table = open_table(json);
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
	String text = "id,name\n";
	for (int row = 0; row < 20000; row++) {
		text += vformat("%d,Unit %d\n", row, row);
	}
	const Ref<TextFile> csv = make_csv(text);
	Ref<FileDataTable> table = open_table(csv);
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

TEST_CASE("[FileDataTablesDock] Undo puts removed catalog keys back at their place") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	for (const char *key : { "a", "b", "c", "d" }) {
		catalog->add_key(key);
		catalog->set_text(key, "en", String(key).to_upper());
	}
	catalog->set_note("b", "note of b");
	Ref<FileDataTable> table = open_table(catalog);
	REQUIRE(table.is_valid());
	const int en = table->find_column("en");
	REQUIRE(en >= 0);

	FileDataTablesDock::edit_remove_rows(0, table, PackedInt32Array({ 1, 2 }));
	CHECK(catalog->get_key_count() == 2);
	CHECK(catalog->get_key(1) == StringName("d"));

	CHECK(undo_redo->undo());
	CHECK(table->get_row_count() == 4);
	for (int row = 0; row < 4; row++) {
		CHECK(catalog->get_key(row) == StringName(String::chr('a' + row)));
		CHECK(table->get_cell(row, en) == Variant(String::chr('A' + row)));
	}
	CHECK(catalog->get_note("b") == "note of b");

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock] The key of a new catalog row is undone") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	catalog->add_key("a");
	Ref<FileDataTable> keys = open_table(catalog);
	REQUIRE(keys.is_valid());
	const int row = FileDataTablesDock::edit_insert_row(0, keys, 1);
	CHECK(row == 1);
	CHECK(FileDataTablesDock::edit_set_cells(0, keys, PackedInt32Array({ row }), PackedInt32Array({ 0 }), Array{ "b" }));
	CHECK(catalog->has_key("b"));
	CHECK(undo_redo->undo());
	CHECK_FALSE(catalog->has_key("b"));
	CHECK(keys->get_row_count() == 2); // The row without a key is back.
	CHECK(undo_redo->redo());
	CHECK(catalog->find_key("b") == 1);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(keys->get_row_count() == 1);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-5, REQ-6: Changes of a large file are on every page and saved, all other rows keep their text") {
	for (const bool json : { false, true }) {
		CAPTURE(json);
		const Vector<String> lines = LargeTextDock::make_lines(json);
		const LargeTextDock large(json ? "tables_dock_edits.json" : "tables_dock_edits.csv", String("\n").join(lines) + "\n");
		FileDataTablesDock *dock = large.dock;
		large.finish();
		large.press("Edit Mode");
		CHECK(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_COLUMN)->is_disabled());
		CHECK(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_COLUMN)->get_tooltip_text() == "Columns of a file above 1 MiB cannot be changed.");

		large.edit_cell(1, 2, 99);
		dock->get_grid()->select_row(3);
		large.press(FileDataTablesDock::TOOL_DELETE_ROWS);
		large.press("Last page");
		dock->get_grid()->select_row(998); // The last one: a row was removed.
		large.press(FileDataTablesDock::TOOL_ADD_ROW);
		const int added = large.view()->find_view_row(LargeTextDock::ROWS);
		REQUIRE(added >= 0);
		large.view()->set_page(added / 1000);
		LargeTextDock::flush();
		large.edit_cell(added % 1000, 0, 77777);
		large.press("First page");
		CHECK(String(large.table()->get_cell(1, 2)) == "99"); // Text in the CSV: the column has cells such as `0024999`.
		CHECK(large.table()->get_cell(3, 0) == Variant(4));
		CHECK(dock->get_unsaved_binary_paths().has(large.path));

		large.save();
		CHECK(dock->get_alert_text() == "");
		large.finish();
		CHECK_FALSE(dock->get_unsaved_binary_paths().has(large.path));
		CHECK(dock->get_page_text().begins_with("Page 1 of 25 | 25,000 rows"));
		CHECK(String(large.table()->get_cell(1, 2)) == "99"); // Text in the CSV: the column has cells such as `0024999`.

		Vector<String> expected = lines;
		expected.write[2] = json ? "  {\"id\": 1, \"name\":\"Item 1 of the large table in the shop\",  \"price\": 99}," : "1,\"Item 1 of the large table in the shop\",99";
		expected.remove_at(4);
		const Vector<String> saved = FileAccess::get_file_as_string(large.path).split("\n");
		REQUIRE(saved.size() == expected.size() + 2); // The new row, and the end of the last line.
		int row = 0;
		int others = 0;
		for (const String &line : saved) {
			// The last record of the JSON list may have got a comma.
			if (row < expected.size() && line.trim_suffix(",") == expected[row].trim_suffix(",")) {
				row++;
			} else if (!line.is_empty()) {
				CHECK(line.contains("77777"));
				others++;
			}
		}
		CHECK(row == expected.size());
		CHECK(others == 1);
	}
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-20: A cancelled save of a large file leaves the file as it was and keeps the changes") {
	const LargeTextDock large("tables_dock_cancel.csv", String("\n").join(LargeTextDock::make_lines(false)) + "\n");
	FileDataTablesDock *dock = large.dock;
	const String before = FileAccess::get_sha256(large.path);
	large.finish();
	large.press("Edit Mode");
	large.edit_cell(1, 2, 99);
	dock->set_first_job_usec(0);
	dock->save_binary_files();
	CHECK_FALSE(dock->work_jobs(0));
	LargeTextDock::flush();
	CHECK(dock->get_progress_text() == "Saving tables_dock_cancel.csv");
	CHECK(FileAccess::exists(large.path + ".tmp"));
	large.press("Next page"); // Paging goes on.
	large.press("Stop.");
	CHECK(FileAccess::get_sha256(large.path) == before);
	CHECK_FALSE(FileAccess::exists(large.path + ".tmp"));
	CHECK(dock->get_unsaved_binary_paths().has(large.path));
	large.press("Previous page");
	CHECK(String(large.table()->get_cell(1, 2)) == "99"); // Text in the CSV: the column has cells such as `0024999`.
}

// The errors printed while it is alive.
struct ErrorCollector {
	Vector<String> errors;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ErrorCollector *>(p_self)->errors.push_back(String::utf8(p_message && *p_message ? p_message : p_error)); // The text a person reads, not the condition of ERR_FAIL_COND_MSG().
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorCollector() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-24: A short row whose only cell is cleared stays a row") {
	String text = "a,b\nx\n";
	for (int i = 1; i < LargeTextDock::ROWS; i++) {
		text += vformat("Item %d of the large table in the shop,%d\n", i, i);
	}
	const LargeTextDock large("tables_dock_short_row.csv", text);
	large.finish();
	const int rows = large.view()->get_source_row_count();
	CHECK(rows == LargeTextDock::ROWS);
	large.press("Edit Mode");
	large.edit_cell(0, 0, Variant());
	large.save();
	large.finish();
	CHECK(FileAccess::get_file_as_string(large.path).begins_with("a,b\n\"\"\nItem 1 "));
	CHECK(large.view()->get_source_row_count() == rows);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-21: A save that fails before a run or behind a hidden dock is an error with the file and the reason") {
	const LargeTextDock large("tables_dock_failed.csv", String("\n").join(LargeTextDock::make_lines(false)) + "\n");
	large.finish();
	large.press("Edit Mode");
	large.edit_cell(1, 2, 99);
	const String wanted = vformat("\"%s\" was not saved: ", large.path);
	const String blocked = large.path + ".tmp";

	// Nobody sees the red bar.
	REQUIRE(DirAccess::make_dir_absolute(blocked) == OK);
	large.dock->hide();
	{
		const ErrorCollector console;
		large.dock->save_binary_files();
		CHECK_MESSAGE(String("\n").join(console.errors).contains(wanted), String("\n").join(console.errors));
	}
	large.dock->show();
	DirAccess::remove_absolute(blocked);

	// The game starts while the save runs, and another program has changed the file.
	large.dock->set_first_job_usec(0);
	large.dock->save_binary_files();
	REQUIRE(FileAccess::exists(blocked));
	large.write("id,name,price\n");
	{
		const ErrorCollector console;
		large.dock->finish_saves();
		CHECK_MESSAGE(String("\n").join(console.errors).contains(wanted), String("\n").join(console.errors));
	}
	CHECK(FileAccess::get_file_as_string(large.path) == "id,name,price\n");
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-24: Save All also saves a file shown in pages") {
	const LargeTextDock large("tables_dock_save_all.csv", String("\n").join(LargeTextDock::make_lines(false)) + "\n");
	REQUIRE(FileDataTablesDock::get_singleton() == large.dock);
	large.finish();
	large.press("Edit Mode");
	large.edit_cell(1, 1, "Saved by Save All");
	FileDataTablesDock::save_all();
	while (!large.dock->work_jobs(100000)) {
	}
	LargeTextDock::flush();
	CHECK(FileAccess::get_file_as_string(large.path).contains("Saved by Save All"));
	CHECK(large.dock->get_unsaved_binary_paths().is_empty());
}

} // namespace TestFileDataTablesEdits

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
