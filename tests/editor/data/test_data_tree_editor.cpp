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

#include "core/config/project_settings.h"
#include "core/io/csv_format.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_schema_picker.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/data_table_editor.h"
#include "editor/data/data_tree_editor.h"
#include "editor/gui/editor_data_table_grid.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestDataTreeEditor {

// The container at a path as a table of the "document" kind, as the dock opens it.
static Ref<DataFileTable> open_values(const Ref<Resource> &p_resource, const PackedStringArray &p_path, bool p_single_as_row = true) {
	DataFileTable::Location location;
	location.kind = "document";
	location.key = DataTreeAdapter::join_path(p_path);
	location.single_as_row = p_single_as_row;
	return DataFileTable::create_for(p_resource, location);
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

TEST_CASE("[DataTreeEditor] The container of a path, edited with undo") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	const String text = R"({"name": "knight", "stats": {"hp": 100}, "tags": ["a", "b"], "items": [{"id": 1}]})";
	REQUIRE(json->parse(text, true) == OK);

	// The shape rule: a dictionary has one row per entry with its key in the column Key; plain values are the column
	// `value`, a dictionary is a record with its own columns.
	Ref<DataFileTable> table = open_values(json, PackedStringArray());
	REQUIRE(table->get_row_count() == 4);
	REQUIRE(table->get_column_count() == 3);
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->find_column("value") == 1);
	CHECK(table->find_column("hp") == 2);
	CHECK(table->get_cell(0, 0) == Variant("name"));
	CHECK(table->get_cell(1, 0) == Variant("stats"));
	CHECK(double(table->get_cell(1, 2)) == 100.0);
	CHECK(table->get_column_type(1) == Variant::NIL); // Mixed values: the type picker.

	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 7 }));
	CHECK(Dictionary(json->get_data())["name"] == Variant(7));
	CHECK(double(Dictionary(Dictionary(json->get_data())["stats"])["hp"]) == 100.0); // The other entries stay, as they were read.
	CHECK(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "title" }));
	CHECK(Dictionary(json->get_data()).has("title"));
	CHECK(Dictionary(json->get_data()).keys()[0] == Variant("title")); // In its place.
	// A taken name changes nothing and records nothing.
	CHECK_FALSE(DataTableActions::set_cells(0, table, PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), Array{ "tags" }));
	CHECK(table->take_last_error() == ERR_ALREADY_EXISTS);
	CHECK(table->take_last_error() == OK);

	CHECK(DataTableActions::insert_row(0, table, table->get_row_count()) == 4);
	CHECK(table->get_cell(4, 0) == Variant("new_key"));
	CHECK(Dictionary(json->get_data()).has("new_key"));
	DataTableActions::remove_rows(0, table, PackedInt32Array({ 2 }));
	CHECK_FALSE(Dictionary(json->get_data()).has("tags"));
	CHECK(undo_redo->get_history_count() == 4);

	// Undo restores the text of the file.
	while (undo_redo->undo()) {
	}
	CHECK(json->get_parsed_text() == text);
	CHECK(Dictionary(json->get_data())["name"] == Variant("knight"));
	CHECK(table->get_row_count() == 4);

	// A list: one row per element.
	Ref<DataFileTable> items = open_values(json, PackedStringArray({ "items" }));
	CHECK(items->get_row_count() == 1);
	CHECK(items->get_column_name(0) == StringName("id"));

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
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(json);
	REQUIRE_FALSE(locations.is_empty());
	const Ref<DataFileTable> records = DataFileTable::create_for(json, locations[0]);
	const Ref<DataFileTable> values = open_values(json, PackedStringArray({ "0" }), false);
	REQUIRE(values->get_row_count() == 2);
	CHECK(values->get_cell(0, 1) == Variant("knight"));

	// An edit in Data Tables shows in the Data Tree; undone in the shared history, both show the old value.
	CHECK(DataTableActions::set_cells(tables_history, records, PackedInt32Array({ 0 }), PackedInt32Array({ records->find_column("name") }), Array{ "paladin" }));
	CHECK(values->get_cell(0, 1) == Variant("paladin"));
	CHECK(undo_redo->undo());
	CHECK(values->get_cell(0, 1) == Variant("knight"));
	CHECK(records->get_cell(0, records->find_column("name")) == Variant("knight"));
	CHECK(json->get_parsed_text() == text);
	// And an edit in the Data Tree, undone the same way.
	CHECK(DataTableActions::set_cells(tree_history, values, PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ 90 }));
	CHECK(records->get_cell(0, records->find_column("hp")) == Variant(90));
	CHECK(undo_redo->undo());
	CHECK(json->get_parsed_text() == text);

	// Renamed while both docks have it open: still one history, undo still restores the file.
	json->set_path_cache("res://test_data_tree_shared_history_renamed.json");
	CHECK(DataTableActions::acquire_history(json) == tree_history);
	CHECK(DataTableActions::get_history_users(tree_history) == 3);
	CHECK_FALSE(DataTableActions::release_history(tree_history));
	CHECK(DataTableActions::set_cells(tree_history, values, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ "mage" }));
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

	const Ref<DataFileTable> values = open_values(json, PackedStringArray(), false);
	REQUIRE(values->get_row_count() == 1);
	CHECK(DataTableActions::set_cells(history, values, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 50 }));
	const String name = undo_redo->get_current_action_name();
	CHECK_FALSE(name.is_empty());
	CHECK(DataTableActions::step_history(history, true).is_empty()); // Nothing to redo yet.
	CHECK(DataTableActions::step_history(history, false) == name);
	CHECK(DataTableActions::step_history(history, false).is_empty()); // Nothing left to undo.
	CHECK(DataTableActions::step_history(history, true) == name);
	CHECK(double(values->get_cell(0, 1)) == 50.0);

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
	CHECK_FALSE(DataFileTable::can_open_automatically(csv));
	CHECK(DataTreeEditor::can_open_automatically(csv.ptr()));
	Ref<CSV> data_csv;
	data_csv.instantiate();
	REQUIRE(data_csv->parse("name,hp\nknight,100\n") == OK);
	CHECK(DataTableEditor::can_open_automatically(data_csv.ptr()));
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

static String path_text(const PackedStringArray &p_path) {
	return String("/").join(p_path);
}

// The grid with the text of a cell as the dock shows it.
class TextGrid : public EditorDataTableGrid {
public:
	String get_text(int p_row, int p_column) const { return _get_cell_text(p_row, p_column); }
};

TEST_CASE("[SceneTree][DataTreeEditor] Nested containers are read-only cells that name their container") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"name": "knight", "tags": ["a", "b"], "units": [{"n": "a", "loot": [{"id": 1}], "stats": {"hp": 1, "mp": 2}}, {"n": "b"}], "shop": {"sword": {"price": 5, "perks": [{"id": 2}]}}})", true) == OK);

	// A plain Array element is the container itself: the path has no column.
	Ref<DataFileTable> root = open_values(json, PackedStringArray());
	REQUIRE(root->get_row_count() == 4);
	const int value_column = root->find_column("value");
	REQUIRE(value_column >= 0);
	CHECK(root->get_cell(0, value_column) == Variant("knight"));
	CHECK_FALSE(root->is_cell_read_only(0, value_column));
	CHECK(root->get_cell_path(0, value_column).is_empty());
	// An Array of scalars is one value: editable, no container.
	CHECK_FALSE(root->is_cell_read_only(1, value_column));
	CHECK(root->get_cell_path(1, value_column).is_empty());
	CHECK(root->is_cell_read_only(2, value_column));
	CHECK(path_text(root->get_cell_path(2, value_column)) == "units");
	// A record of a dictionary: the column is the key of the nested container.
	const int sword_column = root->find_column("sword");
	REQUIRE(sword_column >= 0);
	CHECK(root->is_cell_read_only(3, sword_column));
	CHECK(path_text(root->get_cell_path(3, sword_column)) == "shop/sword");

	// The records of an array: row index, then column.
	Ref<DataFileTable> units = open_values(json, PackedStringArray({ "units" }));
	REQUIRE(units->get_row_count() == 2);
	CHECK(path_text(units->get_cell_path(0, units->find_column("loot"))) == "units/0/loot");
	CHECK(path_text(units->get_cell_path(0, units->find_column("stats"))) == "units/0/stats");
	CHECK(units->is_cell_read_only(0, units->find_column("stats")));
	CHECK_FALSE(units->is_cell_read_only(0, units->find_column("n")));
	CHECK_FALSE(units->is_cell_read_only(1, units->find_column("loot"))); // No cell: it can be typed.
	CHECK(units->get_cell_path(1, units->find_column("loot")).is_empty());
	// The container of the path is a table of its own: a single node with plain values is one row (#729).
	Ref<DataFileTable> stats = open_values(json, units->get_cell_path(0, units->find_column("stats")));
	REQUIRE(stats->get_row_count() == 1);
	CHECK(stats->is_single_record());
	CHECK(stats->get_column_name(1) == StringName("mp"));
	Ref<DataFileTable> stats_record = open_values(json, units->get_cell_path(0, units->find_column("stats")), false);
	REQUIRE(stats_record->get_row_count() == 2);
	CHECK(stats_record->get_column_name(0) == StringName("Key"));
	CHECK(stats_record->get_cell(1, 0) == Variant("mp"));

	// Editing a value keeps the nested containers.
	Ref<DataFileTable> shop = open_values(json, PackedStringArray({ "shop" }));
	REQUIRE(shop->get_column_name(0) == StringName("Key"));
	CHECK(path_text(shop->get_cell_path(0, shop->find_column("perks"))) == "shop/sword/perks");
	shop->get_table()->set_cell(0, shop->find_column("price"), 9);
	shop->flush();
	const Dictionary sword = Dictionary(Dictionary(json->get_data())["shop"])["sword"];
	CHECK(double(sword["price"]) == 9.0);
	CHECK(Array(sword["perks"]).size() == 1);

	// The grid shows a summary, does not edit the cell and activates it instead.
	TextGrid *grid = memnew(TextGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(units->get_table());
	SceneTree::get_singleton()->get_root()->add_child(grid);
	grid->set_source(units);
	CHECK(grid->get_text(0, units->find_column("loot")) == "[1 item]");
	CHECK(grid->get_text(0, units->find_column("stats")) == "{2 keys}");
	CHECK_FALSE(grid->edit_cell(0, units->find_column("stats")));
	CHECK(grid->edit_cell(0, units->find_column("n")));
	grid->cancel_cell_edit();
	memdelete(grid);
}

TEST_CASE("[DataTreeEditor] A schema file is listed once") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_value = settings->has_setting("filesystem/data_tables/schema_files") ? settings->get_setting("filesystem/data_tables/schema_files") : Variant();
	settings->set_setting("filesystem/data_tables/schema_files", PackedStringArray({ "res://a.tres", "res://b.tres" }));
	// Already listed: no change and no write of the project settings.
	CHECK(EditorDataSchemaPicker::add_schema_file("res://b.tres") == OK);
	CHECK(PackedStringArray(settings->get_setting("filesystem/data_tables/schema_files")) == PackedStringArray({ "res://a.tres", "res://b.tres" }));
	settings->set_setting("filesystem/data_tables/schema_files", old_value);
}

TEST_CASE("[DataTreeEditor] The tree label counts the rows") {
	CHECK(DataTreeEditor::get_rows_suffix(1) == " (1 row)");
	CHECK(DataTreeEditor::get_rows_suffix(5) == " (5 rows)");
}

TEST_CASE("[DataTreeEditor] The label of a mixed XML parent counts the rows of its table") {
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(R"(<root><units><unit name="knight"/><unit name="archer"/><note>Two units.</note></units><items><item name="sword"/><item name="shield"/></items></root>)") == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(xml);
	REQUIRE(adapter.is_valid());
	// `units` has three children in the tree, but its table (the text elements) has one row; a list counts its elements.
	CHECK(adapter->get_child_count(PackedStringArray({ "root", "units" })) == 3);
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "root", "units" })) == 1);
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "root", "items" })) == 2);
}

TEST_CASE("[DataTreeEditor] A schema made from a table names its columns and its file") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"name": "knight", "hp": 100, "armor": true}, {"name": "archer", "hp": 40}])", true) == OK);
	Ref<DataFileTable> table = open_values(json, PackedStringArray());
	const Ref<DataTableSchema> schema = table->create_schema("res://data/units.json");
	REQUIRE(schema.is_valid());
	CHECK(path_text(schema->get_file_patterns()) == "res://data/units.json");
	REQUIRE(schema->get_columns().size() == 3);
	CHECK(schema->find_column("name") == 0);
	CHECK(schema->get_column("name")->get_value_type() == Variant::STRING);
	CHECK(schema->get_column("hp")->get_value_type() == Variant::INT); // Whole JSON numbers.
	CHECK(schema->get_column("armor")->get_value_type() == Variant::BOOL);

	// The schema as a hint: a column takes its type when every cell converts, and the file is found by its pattern.
	schema->get_column("hp")->set_value_type(Variant::FLOAT);
	table->set_hint_schema(schema);
	CHECK(table->get_column_type(table->find_column("hp")) == Variant::FLOAT);
	CHECK(Variant(100.0) == table->get_cell(0, table->find_column("hp")));
}

TEST_CASE("[DataTreeEditor][XML] A single element is one row with typed cells") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(R"(<Root><Node name="HelloWorld" age="32" level="34" experience="4290"/><Odd zip="007" ratio="1.50" note="" on="true" scale="1.5"/></Root>)") == OK);

	Ref<DataFileTable> node = open_values(xml, PackedStringArray({ "Root", "Node" }));
	REQUIRE(node->get_row_count() == 1);
	REQUIRE(node->get_column_count() == 4);
	CHECK(node->is_single_record());
	CHECK(node->get_column_name(0) == StringName("name"));
	CHECK(node->get_column_name(3) == StringName("experience"));
	CHECK(node->get_column_type(0) == Variant::STRING);
	CHECK(node->get_column_type(1) == Variant::INT);
	CHECK(node->get_cell(0, 1) == Variant(32));
	CHECK(node->get_cell(0, 3) == Variant(4290));

	// An edit changes only that value; the others keep their text.
	CHECK(DataTableActions::set_cells(0, node, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 33 }));
	const Ref<XMLElement> element = xml->find_first("Node");
	REQUIRE(element.is_valid());
	CHECK(element->get_attribute("age") == "33");
	CHECK(element->get_attribute("level") == "34");
	CHECK(element->get_attribute("name") == "HelloWorld");
	CHECK(undo_redo->undo());
	CHECK(xml->find_first("Node")->get_attribute("age") == "32");

	// Only a text that writes back unchanged takes a type.
	Ref<DataFileTable> odd = open_values(xml, PackedStringArray({ "Root", "Odd" }));
	REQUIRE(odd->get_row_count() == 1);
	CHECK(odd->get_column_type(odd->find_column("zip")) == Variant::STRING);
	CHECK(odd->get_column_type(odd->find_column("ratio")) == Variant::STRING);
	CHECK(odd->get_column_type(odd->find_column("note")) == Variant::STRING);
	CHECK(odd->get_column_type(odd->find_column("on")) == Variant::BOOL);
	CHECK(odd->get_column_type(odd->find_column("scale")) == Variant::FLOAT);
	CHECK(DataTableActions::set_cells(0, odd, PackedInt32Array({ 0 }), PackedInt32Array({ odd->find_column("on") }), Array{ false }));
	const Ref<XMLElement> odd_element = xml->find_first("Odd");
	CHECK(odd_element->get_attribute("on") == "false");
	CHECK(odd_element->get_attribute("zip") == "007");
	CHECK(odd_element->get_attribute("ratio") == "1.50");
	CHECK(odd_element->has_attribute("note"));

	// "As Record": one row per value.
	Ref<DataFileTable> record = open_values(xml, PackedStringArray({ "Root", "Node" }), false);
	REQUIRE(record->get_row_count() == 4);
	CHECK(record->is_single_record());
	CHECK(record->get_column_name(0) == StringName("Key"));
	CHECK(DataTableActions::set_cells(0, record, PackedInt32Array({ 2 }), PackedInt32Array({ record->find_column("value") }), Array{ 35 }));
	CHECK(xml->find_first("Node")->get_attribute("level") == "35");
	CHECK(xml->find_first("Node")->get_attribute("age") == "32");

	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[DataTreeEditor][XML] The example of #729: the file, its list and its element show the row") {
	// The dock's path: the row count of a tree label (get_row_count()) and the table of the selected item
	// (DataFileTable::create_for() with the "document" location), for the file root, `Nodes` and its one `Node`.
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(R"(<Nodes><Node name="HelloWorld" age="32" level="34" experience="4290"/></Nodes>)") == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(xml);
	REQUIRE(adapter.is_valid());
	CHECK(adapter->get_kind(PackedStringArray({ "Nodes" })) == DataTreeAdapter::NODE_KIND_INDEXED); // `Nodes` is the plural of `Node`.

	const PackedStringArray paths[] = { PackedStringArray(), PackedStringArray({ "Nodes" }), PackedStringArray({ "Nodes", "0" }) };
	for (const PackedStringArray &path : paths) {
		INFO("path: ", String("/").join(path));
		CHECK(DataTreeEditor::get_row_count(adapter.ptr(), path) == 1);
		Ref<DataFileTable> table = open_values(xml, path);
		REQUIRE(table.is_valid());
		REQUIRE(table->get_row_count() == 1);
		REQUIRE(table->get_column_count() == 4);
		CHECK(table->get_column_name(0) == StringName("name"));
		CHECK(table->get_column_name(1) == StringName("age"));
		CHECK(table->get_column_name(2) == StringName("level"));
		CHECK(table->get_column_name(3) == StringName("experience"));
		CHECK(table->get_cell(0, 0) == Variant("HelloWorld"));
		CHECK(table->get_column_type(1) == Variant::INT);
		CHECK(table->get_cell(0, 1) == Variant(32));
		CHECK(table->get_cell(0, 2) == Variant(34));
		CHECK(table->get_cell(0, 3) == Variant(4290));
	}
	// Only the element itself is a single node with the As Row / As Record switch; the file and the list are lists.
	CHECK_FALSE(open_values(xml, PackedStringArray())->is_single_record());
	CHECK_FALSE(open_values(xml, PackedStringArray({ "Nodes" }))->is_single_record());
	CHECK(open_values(xml, PackedStringArray({ "Nodes", "0" }))->is_single_record());
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "Nodes", "0" }), false) == 4);

	// An edit at the file root writes into the root element's list.
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<DataFileTable> root = open_values(xml, PackedStringArray());
	CHECK(DataTableActions::set_cells(0, root, PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), Array{ 33 }));
	const Ref<XMLElement> element = xml->find_first("Node");
	REQUIRE(element.is_valid());
	CHECK(element->get_attribute("age") == "33");
	CHECK(element->get_attribute("experience") == "4290");
	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);

	// Two elements: the file and the list are tables of two rows.
	REQUIRE(xml->parse(R"(<Nodes><Node name="A" age="1"/><Node name="B" age="2"/></Nodes>)") == OK);
	const Ref<DataTreeAdapter> two = DataTreeAdapter::create_for(xml);
	CHECK(DataTreeEditor::get_row_count(two.ptr(), PackedStringArray()) == 2);
	CHECK(open_values(xml, PackedStringArray())->get_row_count() == 2);
}

TEST_CASE("[DataTreeEditor] A single JSON object or INI section is one row; edits keep the text") {
	Ref<JSON> json;
	json.instantiate();
	const String text = "{\n  \"name\": \"knight\",\n  \"hp\": 1.50,\n  \"on\": true\n}\n";
	REQUIRE(json->parse(text, true) == OK);
	Ref<DataFileTable> root = open_values(json, PackedStringArray());
	REQUIRE(root->get_row_count() == 1);
	REQUIRE(root->get_column_count() == 3);
	root->get_table()->set_cell(0, root->find_column("name"), "archer");
	root->flush();
	CHECK(json->get_parsed_text() == text.replace("knight", "archer"));
	// A row cannot be added to a single node.
	root->get_table()->add_row();
	root->flush();
	CHECK(root->take_last_error() == ERR_INVALID_PARAMETER);
	CHECK(root->get_row_count() == 1);

	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("; Window\n[Window]\n; Size\nwidth=1280\nheight=720\ntitle=\"Game\"\n", true) == OK);
	Ref<DataFileTable> window = open_values(ini, PackedStringArray({ "Window" }));
	REQUIRE(window->get_row_count() == 1);
	CHECK(window->get_column_type(window->find_column("width")) == Variant::INT);
	window->get_table()->set_cell(0, window->find_column("height"), 800);
	window->flush();
	CHECK(ini->get_parsed_text() == "; Window\n[Window]\n; Size\nwidth=1280\nheight=800\ntitle=\"Game\"\n");

	// The tree label counts one row, or one per value with "As Record".
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "Window" })) == 1);
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "Window" }), false) == 3);
}

TEST_CASE("[DataTreeEditor][INI] Section groups are tables, a bare section is one row") {
	Ref<INI> ini;
	ini.instantiate();
	const String text = "; Buses\n[Audiobus.Master]\nvolume_db=0\n\n[Audiobus.Music]\n; Quieter\nvolume_db=-6\n\n[Window]\nwidth=1280\n";
	REQUIRE(ini->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);
	LocalVector<DataTreeAdapter::Entry> groups;
	adapter->get_children(PackedStringArray(), 0, -1, groups);
	REQUIRE(groups.size() == 2);
	CHECK(groups[0].key == "Audiobus");
	CHECK(groups[1].key == "Window");
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "Audiobus" })) == 2);
	CHECK(DataTreeEditor::get_row_count(adapter.ptr(), PackedStringArray({ "Window" })) == 1);
	CHECK(adapter->format_path(PackedStringArray({ "Audiobus", "Music" })) == "[Audiobus.Music]");

	// `Audiobus (2 rows)` with the key column; an edit keeps the section name and the comments.
	Ref<DataFileTable> buses = open_values(ini, PackedStringArray({ "Audiobus" }));
	REQUIRE(buses->get_row_count() == 2);
	CHECK(buses->get_column_name(0) == StringName("Key"));
	CHECK(buses->get_cell(1, 0) == Variant("Music"));
	buses->get_table()->set_cell(1, buses->find_column("volume_db"), -3);
	buses->flush();
	CHECK(ini->get_parsed_text() == text.replace("volume_db=-6", "volume_db=-3"));
	// A new row is a section of the group.
	buses->get_table()->add_row(Dictionary{ { "Key", "Voice" }, { "volume_db", 2 } });
	buses->flush();
	CHECK(ini->has_section("Audiobus.Voice"));
	CHECK_FALSE(ini->has_section("Audiobus/Voice"));

	// `[Window]` is one row; "As Record" is one row per key.
	Ref<DataFileTable> window = open_values(ini, PackedStringArray({ "Window" }));
	REQUIRE(window->get_row_count() == 1);
	CHECK(window->get_cell(0, window->find_column("width")) == Variant(1280));
	Ref<DataFileTable> window_record = open_values(ini, PackedStringArray({ "Window" }), false);
	REQUIRE(window_record->get_row_count() == 1);
	CHECK(window_record->get_column_name(0) == StringName("Key"));
	CHECK(window_record->get_cell(0, 0) == Variant("width"));
}

TEST_CASE("[DataTreeEditor][INI] Moving and removing rows of a section group keeps the comments") {
	const String window = "[Window]\n; Size\nwidth=1280\n";
	const String text = "; Buses\n[Audiobus.Master]\n; Loud\nvolume_db=0\n\n; The music bus\n[Audiobus.Music]\nvolume_db=-6\n\n" + window;
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(ini);

	// A move changes only the order of the lines: each section goes with its comment.
	CHECK(adapter->move(PackedStringArray({ "Audiobus", "Music" }), 0) == OK);
	const String moved = ini->get_parsed_text();
	CHECK(adapter->get_text_notice().is_empty());
	CHECK(moved.find("; The music bus\n[Audiobus.Music]\nvolume_db=-6\n") < moved.find("; Buses\n[Audiobus.Master]\n; Loud\nvolume_db=0\n"));
	CHECK(moved.ends_with(window));
	Vector<String> before = text.split("\n");
	Vector<String> after = moved.split("\n");
	before.sort();
	after.sort();
	CHECK(before == after);

	// A row removed in the table of the group: only the lines of its section go.
	UndoRedo *undo_redo = memnew(UndoRedo);
	DataTableActions::test_undo_redo = undo_redo;
	Ref<DataFileTable> buses = open_values(ini, PackedStringArray({ "Audiobus" }));
	REQUIRE(buses->get_row_count() == 2);
	REQUIRE(buses->get_cell(1, 0) == Variant("Master"));
	DataTableActions::remove_rows(0, buses, PackedInt32Array({ 1 }));
	const String removed = ini->get_parsed_text();
	CHECK(buses->get_text_notice().is_empty());
	CHECK(removed == moved.replace("[Audiobus.Master]\n; Loud\nvolume_db=0\n\n", "")); // As for a "/" section: the comment above the header stays.
	CHECK(removed.ends_with(window));
	buses.unref();
	DataTableActions::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

} // namespace TestDataTreeEditor

#endif // TOOLS_ENABLED
