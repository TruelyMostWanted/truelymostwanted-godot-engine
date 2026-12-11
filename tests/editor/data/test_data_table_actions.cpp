/**************************************************************************/
/*  test_data_table_actions.cpp                                           */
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

TEST_FORCE_LINK(test_data_table_actions)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_file_table.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/editor_data_file.h"
#include "tests/test_utils.h"

namespace TestDataTableActions {

static Ref<DataFileTable> open_table(const Ref<Resource> &p_resource) {
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(p_resource);
	CHECK_FALSE(locations.is_empty());
	return locations.is_empty() ? Ref<DataFileTable>() : DataFileTable::create_for(p_resource, locations[0]);
}

TEST_CASE("[DataTableActions] CSV edits are undone with inverse operations") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n", true) == OK);
	Ref<DataFileTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::NIL);

	// One action per edit, applied right away.
	DataTableActions::set_cells(0, table, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ "90" });
	CHECK(table->get_cell(1, 1) == Variant("90"));
	CHECK(DataTableActions::insert_row(0, table, 1) == 1);
	CHECK(table->get_row_count() == 3);
	CHECK_FALSE(table->has_cell(1, 0));
	CHECK(csv->get_row(1).size() == 2); // Empty cells, so the row is no blank line.
	DataTableActions::remove_rows(0, table, PackedInt32Array({ 2, 0, 2 }));
	CHECK(table->get_row_count() == 1);
	DataTableActions::rename_column(0, table, 1, "health");
	CHECK(table->get_column_name(1) == StringName("health"));
	DataTableActions::remove_column(0, table, 1);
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

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] Text sources are undone with their exact text") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String original = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n";
	REQUIRE(json->parse(original, true) == OK);
	Ref<DataFileTable> table = open_table(json);
	REQUIRE(table.is_valid());
	CHECK(table->get_undo_snapshot().get_type() == Variant::STRING);

	DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120.0 });
	CHECK(table->get_cell(0, 1) == Variant(120));
	DataTableActions::insert_row(0, table, 2);
	CHECK(table->get_row_count() == 3);
	CHECK(DataTableActions::get_text(json.ptr()) != original);

	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(json->get_parsed_text() == original);
	CHECK(table->get_row_count() == 2);
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(0, 1) == Variant(120));
	CHECK(table->get_row_count() == 2);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] XML column edits keep the attributes of the elements") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<items>\n\t<item name=\"sword\" damage=\"5\"/>\n\t<item name=\"shield\" damage=\"0\"/>\n</items>\n", true) == OK);
	Ref<DataFileTable> table = open_table(xml);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_column_count() == 2);

	// The steps of the playtest (#873): + Column, rename the first column, Change Type of the second, remove the last.
	DataTableActions::add_column(0, table, "extra", Variant::STRING, -1);
	DataTableActions::rename_column(0, table, 0, "title");
	CHECK(table->get_column_name(0) == StringName("title")); // The renamed column keeps its place.
	// Text that is no number: the type stays and no cell is dropped.
	DataTableActions::retype_column(0, table, 0, Variant::FLOAT);
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_cell(0, 0) == Variant("sword"));
	const int damage = table->get_table()->find_column("damage");
	REQUIRE(damage != -1);
	DataTableActions::retype_column(0, table, damage, Variant::FLOAT);
	const int extra = table->get_table()->find_column("extra");
	REQUIRE(extra != -1);
	DataTableActions::remove_column(0, table, extra);

	const String text = DataTableActions::get_text(xml.ptr());
	CHECK(text.contains("title=\"sword\""));
	CHECK(text.contains("title=\"shield\""));
	CHECK(text.contains("damage="));
	CHECK_FALSE(text.contains("<item/>"));
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_row_count() == 2);

	// Undo gives back the file as it was.
	while (undo_redo->undo()) {
	}
	CHECK(DataTableActions::get_text(xml.ptr()).contains("name=\"sword\" damage=\"5\""));

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] INI: a one-section table keeps its row, Delete and Ctrl+Z lose nothing") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const String text = "; audio\n[Audiobus.Master]\nvolume_db=0.0\n\n[Window]\nwidth=1280\nheight=720\n\n[knight]\nhp=100\nspeed=4\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(ini);
	REQUIRE(locations.size() == 3);
	REQUIRE(locations[1].key == Variant("Window"));
	Ref<DataFileTable> window = DataFileTable::create_for(ini, locations[1]);
	REQUIRE(window->get_row_count() == 1);
	REQUIRE(window->get_column_count() == 2);

	// Delete (finding 1) and Insert (findings 2, 3) are refused: one section is one row, nothing is recorded.
	DataTableActions::remove_rows(0, window, PackedInt32Array({ 0 }));
	CHECK(window->take_last_error() == ERR_INVALID_PARAMETER);
	DataTableActions::insert_row(0, window, 1);
	CHECK(window->take_last_error() == ERR_INVALID_PARAMETER);
	CHECK(undo_redo->get_history_count() == 0);
	CHECK_FALSE(undo_redo->undo());
	CHECK(window->get_row_count() == 1);
	CHECK(window->get_column_count() == 2);
	CHECK(ini->get_parsed_text() == text);

	// A cell edit still writes `[Window]`, never `[Window.0]`.
	DataTableActions::set_cells(0, window, PackedInt32Array({ 0 }), PackedInt32Array({ window->find_column("width") }), Array{ 1920 });
	CHECK(ini->get_parsed_text() == text.replace("width=1280", "width=1920"));
	CHECK(ini->get_sections() == PackedStringArray({ "Audiobus.Master", "Window", "knight" }));
	CHECK(undo_redo->undo());
	CHECK(ini->get_parsed_text() == text);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] INI: Tree dock root rows, Insert and Delete are undone with the exact text") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const String text = "[Audiobus.Master]\nvolume_db=0.0\n\n[Audiobus.Music]\nvolume_db=-6.0\n\n[Window]\nwidth=1280\nheight=720\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	DataFileTable::Location location;
	location.kind = SNAME("document");
	location.key = String(); // The file root, as the Tree dock opens it.
	Ref<DataFileTable> root = DataFileTable::create_for(ini, location);
	REQUIRE(root.is_valid());
	const int rows = root->get_row_count();
	const int columns = root->get_column_count();
	REQUIRE(rows == 2);

	// Finding 4: Insert, Delete of the Audiobus row, Ctrl+Z twice: every section and key comes back.
	DataTableActions::insert_row(0, root, rows);
	DataTableActions::remove_rows(0, root, PackedInt32Array({ 0 }));
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(ini->get_parsed_text() == text);
	CHECK(root->get_row_count() == rows);
	CHECK(root->get_column_count() == columns);
	CHECK(undo_redo->redo());
	CHECK(undo_redo->redo());
	CHECK_FALSE(ini->has_section("Audiobus.Master"));
	CHECK(ini->has_section("Window"));
	while (undo_redo->undo()) {
	}
	CHECK(ini->get_parsed_text() == text);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] A plain value on the file root stays plain when undo puts its row back") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("{ \"title\": \"Sample\", \"stats\": { \"knight\": { \"hp\": 100 } } }", true) == OK);
	DataFileTable::Location location;
	location.kind = SNAME("document");
	location.key = String(); // The file root, as the Tree dock opens it.
	Ref<DataFileTable> root = DataFileTable::create_for(json, location);
	REQUIRE(root.is_valid());
	REQUIRE(root->get_row_count() == 2);
	REQUIRE(root->find_column("value") >= 0);

	// Finding 6: Delete the `title` row, Ctrl+Z, Ctrl+Shift+Z, Ctrl+Z, then edit it: `title` stays a plain value.
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	DataTableActions::remove_rows(0, root, PackedInt32Array({ 0 }));
	CHECK(Dictionary(json->get_data()).size() == 1);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->redo());
	CHECK(undo_redo->undo());
	REQUIRE(root->get_table()->find_row("title") >= 0);
	DataTableActions::set_cells(0, root, PackedInt32Array({ root->get_table()->find_row("title") }), PackedInt32Array({ root->find_column("value") }), Array{ "PT" });
	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
	const Dictionary data = json->get_data();
	CHECK(data["title"] == Variant("PT"));
	CHECK(data["stats"].get_type() == Variant::DICTIONARY);
}

TEST_CASE("[DataTableActions] Undo puts removed catalog keys back at their place") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	for (const char *key : { "a", "b", "c", "d" }) {
		catalog->add_key(key);
		catalog->set_text(key, "en", String(key).to_upper());
	}
	catalog->set_note("b", "note of b");
	Ref<DataFileTable> table = open_table(catalog);
	const int en = table->find_column("en");
	REQUIRE(en >= 0);

	DataTableActions::remove_rows(0, table, PackedInt32Array({ 1, 2 }));
	CHECK(catalog->get_key_count() == 2);
	CHECK(catalog->get_key(1) == StringName("d"));

	CHECK(undo_redo->undo());
	CHECK(table->get_row_count() == 4);
	for (int row = 0; row < 4; row++) {
		CHECK(catalog->get_key(row) == StringName(String::chr('a' + row)));
		CHECK(table->get_cell(row, en) == Variant(String::chr('A' + row)));
	}
	CHECK(catalog->get_note("b") == "note of b");

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] Unchanged cells record nothing, the key of a new catalog row is undone") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<DataFileTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK_FALSE(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "100" }));
	CHECK(undo_redo->get_history_count() == 0);
	// A paste with one changed cell records only that cell.
	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0, 0 }), PackedInt32Array({ 0, 1 }), Array{ "knight", "90" }));
	CHECK(undo_redo->get_history_count() == 1);

	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[{\"id\": 1}, {\"id\": 2}]", true) == OK);
	Ref<DataFileTable> records = open_table(json);
	REQUIRE(records.is_valid());
	// Snapshot sources: an action whose snapshot does not change is not recorded.
	CHECK_FALSE(DataTableActions::run(0, "Nothing", records, callable_mp_static(&DataTableActions::create_history_id), Callable()));
	CHECK(undo_redo->get_history_count() == 1);

	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	catalog->add_key("a");
	Ref<DataFileTable> keys = open_table(catalog);
	REQUIRE(keys.is_valid());
	const int row = DataTableActions::insert_row(0, keys, 1);
	CHECK(row == 1);
	CHECK(DataTableActions::set_cells(0, keys, PackedInt32Array({ row }), PackedInt32Array({ 0 }), Array{ "b" }));
	CHECK(catalog->has_key("b"));
	CHECK(undo_redo->undo());
	CHECK_FALSE(catalog->has_key("b"));
	CHECK(keys->get_row_count() == 2); // The row without a key is back.
	CHECK(undo_redo->redo());
	CHECK(catalog->find_key("b") == 1);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(keys->get_row_count() == 1);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] A row inserted into a CSV survives parsing its text again") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<DataFileTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	CHECK(DataTableActions::insert_row(0, table, 1) == 1);
	const String text = DataTableActions::get_text(csv.ptr());
	// The Script tab parses the pushed text again (take_over_text()): the new row is a line of empty cells.
	REQUIRE(csv->parse(text, true) == OK);
	CHECK(csv->get_row_count() == 2);
	CHECK(table->get_row_count() == 2);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] History ids come from one counter") {
	const int first = DataTableActions::create_history_id();
	const int second = DataTableActions::create_history_id();
	CHECK(first <= -1000);
	CHECK(second == first - 1);
}

TEST_CASE("[DataTableActions] Typing in one cell is one undo step") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n", true) == OK);
	Ref<DataFileTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	const int history = DataTableActions::create_history_id();
	CHECK(DataTableActions::set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "k" }));
	CHECK(DataTableActions::set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "kn" }));
	CHECK(DataTableActions::set_cells(history, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "kni" }));
	CHECK(undo_redo->get_history_count() == 1);
	// Another cell is a step of its own.
	CHECK(DataTableActions::set_cells(history, table, PackedInt32Array({ 1 }), PackedInt32Array({ 0 }), Array{ "a" }));
	CHECK(undo_redo->get_history_count() == 2);
	CHECK(undo_redo->undo());
	CHECK(undo_redo->undo());
	CHECK(table->get_cell(0, 0) == Variant("knight")); // The first old value.
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(0, 0) == Variant("kni")); // The last new value.
	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] Column actions are undone, refused edits record nothing") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<DataTable> source;
	source.instantiate();
	source->add_column("name", Variant::STRING);
	source->add_column("hp", Variant::STRING);
	Dictionary knight;
	knight["name"] = "knight";
	knight["hp"] = "100";
	Dictionary archer;
	archer["name"] = "archer";
	archer["hp"] = "many";
	source->add_rows(TypedArray<Dictionary>({ knight, archer }));
	Ref<DataFileTable> table = open_table(source);
	REQUIRE(table.is_valid());

	DataTableActions::add_column(0, table, "mp", Variant::INT, -1);
	CHECK(table->get_column_count() == 3);
	DataTableActions::remove_column(0, table, 2);
	CHECK(table->get_column_count() == 2);
	// "many" does not convert to int; undo brings the text back.
	DataTableActions::retype_column(0, table, 1, Variant::INT);
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(int(table->get_cell(0, 1)) == 100);
	CHECK(undo_redo->get_history_count() == 3);

	// Refused: nothing changes, nothing is recorded, nothing is printed (the editor shows a toast).
	CHECK_FALSE(DataTableActions::apply(0, "Rename Column", table, DataOperation::rename_column(1, "name")));
	CHECK_FALSE(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "lots" }));
	// A one-cell edit that would merge but does not convert leaves the step as it was.
	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 120 }));
	CHECK_FALSE(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "lots" }));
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

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

static void wait_view(const Ref<DataTableView> &p_view) {
	for (int i = 0; i < 200000 && p_view->is_loading(); i++) {
		p_view->step();
	}
	REQUIRE(p_view->get_state() == DataTableView::STATE_READY);
}

static void check_first_page(const Ref<DataTableView> &p_view, int p_rows) {
	p_view->set_page(0);
	CHECK(p_view->get_row_count() == p_rows);
	const Ref<DataTable> table = p_view->get_table();
	for (int row = 0; row < table->get_row_count(); row++) {
		CHECK(table->get_cell(row, 1) == Variant(vformat("row%d", row)));
	}
}

TEST_CASE("[DataTableActions] Edits of a paged file are undone by row id, also after a save") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const String path = TestUtils::get_temp_path("view_actions.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("id,name\n");
		for (int row = 0; row < 30; row++) {
			file->store_string(vformat("%d,row%d\n", row, row));
		}
	}
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	view->set_page_size(10);
	REQUIRE(view->open(path) == OK);
	wait_view(view);
	const Ref<DataTable> table = view->get_table();

	// A cell, an inserted row before page row 1 with a cell of its own, and two removed rows: one step each.
	CHECK(DataTableActions::view_set_cells(0, view, PackedInt32Array({ 2 }), PackedInt32Array({ 1 }), Array{ "changed" }));
	CHECK(table->get_cell(2, 1) == Variant("changed"));
	CHECK_FALSE(DataTableActions::view_set_cells(0, view, PackedInt32Array({ 2 }), PackedInt32Array({ 1 }), Array{ "changed" }));
	CHECK(DataTableActions::view_insert_row(0, view, 1) == 1);
	CHECK(view->get_row_count() == 31);
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(DataTableActions::view_set_cells(0, view, PackedInt32Array({ 1 }), PackedInt32Array({ 0 }), Array{ 99 }));
	DataTableActions::view_remove_rows(0, view, PackedInt32Array({ 0, 2, 0 }));
	CHECK(view->get_row_count() == 29);
	CHECK(undo_redo->get_history_count() == 4);

	// Undo gives the file back, redo applies the four edits again.
	while (undo_redo->undo()) {
	}
	check_first_page(view, 30);
	while (undo_redo->redo()) {
	}
	CHECK(view->get_row_count() == 29);
	CHECK(table->get_cell(1, 1) == Variant("changed"));

	// After a save the ids are renumbered: undo still finds the rows, the removed ones come back as new rows.
	CHECK(view->save() == OK);
	wait_view(view);
	CHECK(view->get_generation() == 1);
	CHECK_FALSE(view->is_modified());
	CHECK(view->get_row_count() == 29);
	CHECK(undo_redo->undo());
	CHECK(view->get_row_count() == 31);
	CHECK(undo_redo->redo());
	CHECK(view->get_row_count() == 29);
	CHECK(undo_redo->undo());
	while (undo_redo->undo()) {
	}
	check_first_page(view, 30);
	while (undo_redo->redo()) {
	}
	CHECK(view->get_row_count() == 29);
	CHECK(table->get_cell(1, 1) == Variant("changed"));

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] A row inserted with values is one undo step") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n", true) == OK);
	Ref<DataFileTable> table = open_table(csv);
	REQUIRE(table.is_valid());

	Dictionary values;
	values["name"] = "dropped";
	CHECK(DataTableActions::insert_row(0, table, 1, values) == 1);
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_cell(1, 0) == Variant("dropped"));
	CHECK(undo_redo->get_history_count() == 1);
	CHECK(undo_redo->undo());
	CHECK(table->get_row_count() == 1);
	CHECK_FALSE(undo_redo->undo());
	CHECK(undo_redo->redo());
	CHECK(table->get_cell(1, 0) == Variant("dropped"));

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTableActions] A row inserted into a paged file with values is one undo step") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const String path = TestUtils::get_temp_path("view_insert_values.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("id,name\n");
		for (int row = 0; row < 12; row++) {
			file->store_string(vformat("%d,row%d\n", row, row));
		}
	}
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	view->set_page_size(10);
	REQUIRE(view->open(path) == OK);
	wait_view(view);
	const Ref<DataTable> table = view->get_table();

	Dictionary values;
	values["name"] = "dropped";
	CHECK(DataTableActions::view_insert_row(0, view, 2, values) == 2);
	CHECK(view->get_row_count() == 13);
	CHECK(table->get_cell(2, 1) == Variant("dropped"));
	CHECK(undo_redo->get_history_count() == 1);
	CHECK(undo_redo->undo());
	CHECK(view->get_row_count() == 12);
	CHECK_FALSE(undo_redo->undo());
	CHECK(undo_redo->redo());
	CHECK(view->get_row_count() == 13);
	CHECK(table->get_cell(2, 1) == Variant("dropped"));

	DataTableActions::test_undo_redo = nullptr;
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

} // namespace TestDataTableActions

#endif // TOOLS_ENABLED
