/**************************************************************************/
/*  test_data_tree_editor.cpp                                             */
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

TEST_FORCE_LINK(test_data_tree_editor)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/data_tables_editor.h"
#include "editor/data/data_tree_editor.h"

namespace TestDataTreeEditor {

static Ref<DataTreeValuesTable> open_values(const Ref<Resource> &p_resource, const PackedStringArray &p_path) {
	Ref<DataTreeValuesTable> table;
	table.instantiate();
	table->set_container(DataTreeAdapter::create_for(p_resource), p_path);
	EditorDataTable::Location location;
	location.kind = "tree_values";
	table->setup(p_resource, location);
	return table;
}

TEST_CASE("[DataTreeEditor][INI] Edits keep the comments of the kept text") {
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("; Game settings\n[player]\n; Health points\nhp=100\nname=\"Knight\"\n\n[player/bag]\nslots=4\n", true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);
	REQUIRE(adapter.is_valid());

	CHECK(adapter->set_value(PackedStringArray({ "player", "hp" }), 90) == OK);
	CHECK(int(ini->get_value("player", "hp")) == 90);
	CHECK(ini->get_parsed_text().contains("; Health points\nhp=90\n"));
	CHECK(adapter->rename(PackedStringArray({ "player", "hp" }), "health") == OK);
	CHECK(ini->get_parsed_text().contains("; Health points\nhealth=90\n"));
	CHECK(adapter->rename(PackedStringArray({ "player", "health" }), "name") == ERR_ALREADY_EXISTS);
	CHECK(adapter->add_value(PackedStringArray({ "player" }), "level", 3) == OK);
	CHECK(ini->get_parsed_text().contains("name=\"Knight\"\nlevel=3\n"));
	CHECK(adapter->remove(PackedStringArray({ "player", "name" })) == OK);
	CHECK_FALSE(ini->has_section_key("player", "name"));
	CHECK(ini->get_parsed_text().begins_with("; Game settings\n[player]\n; Health points\n"));

	// Sections: a new one at the end, a rename also renames the sections under it, a removal takes its comments.
	CHECK(adapter->add_container(PackedStringArray(), "enemy", DataTreeAdapter::NODE_KIND_NAMED) == OK);
	CHECK(ini->get_parsed_text().ends_with("[enemy]\n"));
	CHECK(adapter->rename(PackedStringArray({ "player" }), "hero") == OK);
	CHECK(ini->has_section("hero"));
	CHECK(int(ini->get_value("hero/bag", "slots")) == 4);
	CHECK(ini->get_parsed_text().contains("[hero]\n; Health points\n"));
	CHECK(adapter->remove(PackedStringArray({ "hero" })) == OK);
	CHECK_FALSE(ini->has_section("hero"));
	CHECK_FALSE(ini->has_section("hero/bag"));
	CHECK_FALSE(ini->get_parsed_text().contains("Health points"));
	CHECK(ini->get_parsed_text().begins_with("; Game settings\n"));

	// Without kept text the whole file is written, as before.
	REQUIRE(ini->parse("[a]\nx=1\n") == OK);
	CHECK(adapter->set_value(PackedStringArray({ "a", "x" }), 2) == OK);
	CHECK(int(ini->get_value("a", "x")) == 2);
}

TEST_CASE("[DataTreeEditor][INI] Removing a last key or a list item keeps the comments") {
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("; Top\n[a]\n; Only key\nx=1\n\n; Enemies\n[enemies/0]\nname=\"orc\"\n; Second\n[enemies/1]\nname=\"troll\"\n\n[enemies/2]\nname=\"elf\"\n\n; Tags\n[tags]\n0=\"red\"\n1 = \"blue\"\n2=\"green\"\n", true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);
	REQUIRE(adapter.is_valid());

	// The last key of a section: the header stays.
	CHECK(adapter->remove(PackedStringArray({ "a", "x" })) == OK);
	CHECK(ini->has_section("a"));
	CHECK(ini->get_parsed_text().begins_with("; Top\n[a]\n; Only key\n\n; Enemies\n[enemies/0]\n"));
	// A list of sections: the later items move down, the comment above the next header stays.
	CHECK(adapter->remove(PackedStringArray({ "enemies", "0" })) == OK);
	CHECK(String(ini->get_value("enemies/0", "name")) == "troll");
	CHECK(String(ini->get_value("enemies/1", "name")) == "elf");
	CHECK_FALSE(ini->has_section("enemies/2"));
	CHECK(ini->get_parsed_text().contains("; Enemies\n; Second\n[enemies/0]\nname=\"troll\"\n\n[enemies/1]\n"));
	// A list of keys.
	CHECK(adapter->remove(PackedStringArray({ "tags", "0" })) == OK);
	CHECK(ini->get_parsed_text().ends_with("; Tags\n[tags]\n0 = \"blue\"\n1=\"green\"\n"));
	// A section: the comments above the next header stay with it.
	CHECK(adapter->remove(PackedStringArray({ "a" })) == OK);
	CHECK(ini->get_parsed_text().begins_with("; Top\n; Enemies\n; Second\n[enemies/0]\n"));
}

TEST_CASE("[DataTreeEditor][INI] Names that would not read back are refused") {
	Ref<INI> ini;
	ini.instantiate();
	const String text = "; Settings\n[player]\nhp=100\n";
	REQUIRE(ini->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);
	REQUIRE(adapter.is_valid());

	CHECK(adapter->add_value(PackedStringArray({ "player" }), "a=b", 1) == ERR_INVALID_DATA);
	CHECK(adapter->add_value(PackedStringArray({ "player" }), "a\nb=2", 1) == ERR_INVALID_DATA);
	CHECK(adapter->add_value(PackedStringArray({ "player" }), "#a", 1) == ERR_INVALID_DATA);
	CHECK(adapter->rename(PackedStringArray({ "player", "hp" }), "h=p") == ERR_INVALID_DATA);
	CHECK(adapter->rename(PackedStringArray({ "player" }), "a]\n[b") == ERR_INVALID_DATA);
	CHECK(adapter->add_container(PackedStringArray(), "a\nb", DataTreeAdapter::NODE_KIND_NAMED) == ERR_INVALID_DATA);
	CHECK(ini->get_parsed_text() == text);
	// "=" is fine in a section name.
	CHECK(adapter->add_container(PackedStringArray(), "a=b", DataTreeAdapter::NODE_KIND_NAMED) == OK);
	CHECK(ini->has_section("a=b"));
}

TEST_CASE("[DataTreeEditor] The values of a container, edited with undo") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String text = R"({"name": "knight", "stats": {"hp": 100}, "tags": ["a", "b"], "items": [{"id": 1}]})";
	REQUIRE(json->parse(text, true) == OK);

	// Containers are in the tree, not in the table: "stats" and "items" have no row.
	Ref<DataTreeValuesTable> table = open_values(json, PackedStringArray());
	REQUIRE(table->get_row_count() == 2);
	CHECK(table->get_column_count() == 3);
	CHECK(table->get_cell(0, DataTreeValuesTable::COLUMN_KEY) == Variant("name"));
	CHECK(table->get_cell(0, DataTreeValuesTable::COLUMN_TYPE) == Variant("String"));
	CHECK(table->get_cell(1, DataTreeValuesTable::COLUMN_KEY) == Variant("tags"));
	CHECK(table->get_column_type(DataTreeValuesTable::COLUMN_VALUE) == Variant::NIL); // The type picker.
	CHECK(table->is_column_read_only(DataTreeValuesTable::COLUMN_TYPE));
	CHECK_FALSE(table->is_column_read_only(DataTreeValuesTable::COLUMN_KEY));

	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_VALUE }), Array{ 7 }));
	CHECK(Dictionary(json->get_data())["name"] == Variant(7));
	CHECK(table->get_cell(0, DataTreeValuesTable::COLUMN_TYPE) == Variant("int"));
	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_KEY }), Array{ "title" }));
	CHECK(Dictionary(json->get_data()).has("title"));
	// A taken name changes nothing and records nothing.
	CHECK_FALSE(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_KEY }), Array{ "tags" }));
	CHECK(table->take_last_error() == ERR_ALREADY_EXISTS);
	CHECK(table->take_last_error() == OK);

	CHECK(DataTableActions::insert_row(0, table, table->get_row_count()) == 2);
	CHECK(table->get_cell(2, DataTreeValuesTable::COLUMN_KEY) == Variant("new_key"));
	CHECK(Dictionary(json->get_data()).has("new_key"));
	DataTableActions::remove_rows(0, table, PackedInt32Array({ 1 }));
	CHECK_FALSE(Dictionary(json->get_data()).has("tags"));
	CHECK(undo_redo->get_history_count() == 4);

	// Undo restores the text of the file.
	while (undo_redo->undo()) {
	}
	CHECK(json->get_parsed_text() == text);
	CHECK(Dictionary(json->get_data())["name"] == Variant("knight"));
	CHECK(table->get_row_count() == 2);

	// A list: its keys are indices.
	Ref<DataTreeValuesTable> items = open_values(json, PackedStringArray({ "items" }));
	CHECK(items->get_row_count() == 0); // Its only item is a container.
	CHECK(items->is_column_read_only(DataTreeValuesTable::COLUMN_KEY));

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTreeEditor] One history per file, shared with Data Tables") {
	Ref<JSON> json;
	json.instantiate();
	const String text = R"([{"name": "knight", "hp": 100}, {"name": "archer", "hp": 60}])";
	REQUIRE(json->parse(text, true) == OK);
	json->set_path_cache("res://test_data_tree_shared_history.json");

	// Both docks open the file: one history.
	const int tables_history = DataTableActions::acquire_history(json);
	const int tree_history = DataTableActions::acquire_history(json);
	CHECK(tables_history == tree_history);

	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const Vector<EditorDataTable::Location> locations = EditorDataTable::find_tables(json);
	REQUIRE_FALSE(locations.is_empty());
	const Ref<EditorDataTable> records = EditorDataTable::create_for(json, locations[0]);
	const Ref<DataTreeValuesTable> values = open_values(json, PackedStringArray({ "0" }));
	REQUIRE(values->get_row_count() == 2);
	CHECK(values->get_cell(0, DataTreeValuesTable::COLUMN_VALUE) == Variant("knight"));

	// An edit in Data Tables shows in the Data Tree; undone in the shared history, both show the old value.
	CHECK(DataTableActions::set_cells(tables_history, records, PackedInt32Array({ 0 }), PackedInt32Array({ records->find_column("name") }), Array{ "paladin" }));
	CHECK(values->get_cell(0, DataTreeValuesTable::COLUMN_VALUE) == Variant("paladin"));
	CHECK(undo_redo->undo());
	CHECK(values->get_cell(0, DataTreeValuesTable::COLUMN_VALUE) == Variant("knight"));
	CHECK(records->get_cell(0, records->find_column("name")) == Variant("knight"));
	CHECK(json->get_parsed_text() == text);
	// And an edit in the Data Tree, undone the same way.
	CHECK(DataTableActions::set_cells(tree_history, values, PackedInt32Array({ 1 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_VALUE }), Array{ 90 }));
	CHECK(records->get_cell(0, records->find_column("hp")) == Variant(90));
	CHECK(undo_redo->undo());
	CHECK(json->get_parsed_text() == text);

	// Renamed while both docks have it open: still one history, undo still restores the file.
	json->set_path_cache("res://test_data_tree_shared_history_renamed.json");
	CHECK(DataTableActions::acquire_history(json) == tree_history);
	CHECK(DataTableActions::get_history_users(tree_history) == 3);
	CHECK_FALSE(DataTableActions::release_history(tree_history));
	CHECK(DataTableActions::set_cells(tree_history, values, PackedInt32Array({ 0 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_VALUE }), Array{ "mage" }));
	CHECK(records->get_cell(0, records->find_column("name")) == Variant("mage"));
	CHECK(DataTableActions::step_history(tables_history, false) == undo_redo->get_action_name(0));
	CHECK(records->get_cell(0, records->find_column("name")) == Variant("knight"));
	CHECK(json->get_parsed_text() == text);
	// A new file at the old path gets its own history.
	Ref<JSON> other;
	other.instantiate();
	other->set_path_cache("res://test_data_tree_shared_history.json");
	const int other_history = DataTableActions::acquire_history(other);
	CHECK(other_history != tree_history);
	CHECK(DataTableActions::release_history(other_history));

	// The history lives while one dock has the file open.
	CHECK(DataTableActions::get_history_users(tree_history) == 2);
	CHECK_FALSE(DataTableActions::release_history(tables_history));
	CHECK(DataTableActions::get_history_users(tree_history) == 1);
	CHECK(DataTableActions::release_history(tree_history));
	CHECK(DataTableActions::get_history_users(tree_history) == 0);
	const int reopened = DataTableActions::acquire_history(json);
	CHECK(reopened != tree_history);
	CHECK(DataTableActions::release_history(reopened));

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTreeEditor] Undo and redo with nothing to undo or redo") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"hp": 100})", true) == OK);
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	const int history = DataTableActions::create_history_id();

	// An empty history: no crash, no action name.
	CHECK(DataTableActions::step_history(history, false).is_empty());
	CHECK(DataTableActions::step_history(history, true).is_empty());

	const Ref<DataTreeValuesTable> values = open_values(json, PackedStringArray());
	REQUIRE(values->get_row_count() == 1);
	CHECK(DataTableActions::set_cells(history, values, PackedInt32Array({ 0 }), PackedInt32Array({ DataTreeValuesTable::COLUMN_VALUE }), Array{ 50 }));
	const String name = undo_redo->get_current_action_name();
	CHECK_FALSE(name.is_empty());
	CHECK(DataTableActions::step_history(history, true).is_empty()); // Nothing to redo yet.
	CHECK(DataTableActions::step_history(history, false) == name);
	CHECK(DataTableActions::step_history(history, false).is_empty()); // Nothing left to undo.
	CHECK(DataTableActions::step_history(history, true) == name);
	CHECK(double(values->get_cell(0, DataTreeValuesTable::COLUMN_VALUE)) == 50.0);

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTreeEditor] The dock that opens with a file") {
	// Path CSVs open in the Data Tree, other CSVs in Data Tables.
	Ref<CSV> csv;
	csv.instantiate();
	csv->set_header(PackedStringArray({ "Path", "Key", "Value" }));
	Array rows;
	rows.push_back(PackedStringArray({ "player", "hp", "100" }));
	csv->set_data(rows);
	REQUIRE(CSVTreeAdapter::is_path_form(csv));
	CHECK_FALSE(EditorDataTable::can_open_automatically(csv));
	CHECK(DataTreeEditor::can_open_automatically(csv.ptr()));
	Ref<CSV> data_csv;
	data_csv.instantiate();
	REQUIRE(data_csv->parse("name,hp\nknight,100\n") == OK);
	CHECK(DataTablesEditor::can_open_automatically(data_csv.ptr()));
	CHECK_FALSE(DataTreeEditor::can_open_automatically(data_csv.ptr()));

	// Nested JSON is a tree; records with a shared key are a table.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"a": {"b": 1}})") == OK);
	CHECK(DataTreeEditor::can_open_automatically(json.ptr()));
	REQUIRE(json->parse(R"([{"name": "knight"}, {"name": "archer"}])") == OK);
	CHECK(DataTreeEditor::can_edit(json.ptr()));
	CHECK_FALSE(DataTreeEditor::can_open_automatically(json.ptr()));
}

} // namespace TestDataTreeEditor

#endif // TOOLS_ENABLED
