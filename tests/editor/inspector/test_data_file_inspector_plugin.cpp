/**************************************************************************/
/*  test_data_file_inspector_plugin.cpp                                   */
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

TEST_FORCE_LINK(test_data_file_inspector_plugin)

#ifdef TOOLS_ENABLED

#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_file_table.h"
#include "editor/data/data_table_editor.h"
#include "editor/data/data_tree_adapter.h"
#include "editor/data/data_tree_editor.h"
#include "editor/inspector/csv_inspector_plugin.h"
#include "editor/inspector/data_file_inspector_plugin.h"
#include "editor/inspector/ini_inspector_plugin.h"
#include "editor/inspector/xml_inspector_plugin.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_tools.h"

namespace TestDataFileInspectorPlugin {

TEST_CASE("[SceneTree][DataFileInspectorView] One plugin per format") {
	Ref<EditorInspectorPluginDataFile> plugins[] = { memnew(EditorInspectorPluginCSV), memnew(EditorInspectorPluginINI), memnew(EditorInspectorPluginXML), memnew(EditorInspectorPluginJSON) };
	Ref<Resource> resources[] = { memnew(CSV), memnew(INI), memnew(XML), memnew(JSON) };
	// Each plugin takes its own format only; the YAML and TOML modules have their own plugins.
	for (int plugin = 0; plugin < 4; plugin++) {
		for (int format = 0; format < 4; format++) {
			CHECK_MESSAGE(plugins[plugin]->can_handle(resources[format].ptr()) == (plugin == format), vformat("plugin %d, format %d", plugin, format));
		}
		for (const char *module_class : { "YAML", "TOML" }) {
			if (ClassDB::class_exists(module_class)) {
				const Ref<RefCounted> module_format = Object::cast_to<RefCounted>(ClassDB::instantiate(module_class));
				CHECK_FALSE(plugins[plugin]->can_handle(module_format.ptr()));
			}
		}
	}
}

TEST_CASE("[SceneTree][DataFileInspectorView] Format and row count") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\narcher,80\n") == OK);
	CHECK(DataFileInspectorView::get_row_count(csv) == 2);
	CHECK(DataFileInspectorView::get_summary_text(csv) == "CSV: 2 rows");

	// A path CSV (Path,Key,Value) counts its top-level paths, as the Data Tree does.
	Ref<CSV> path_csv;
	path_csv.instantiate();
	REQUIRE(path_csv->parse("Path,Key,Value\nunits/knight,hp,100\nunits/knight,mp,5\nunits/archer,hp,60\n") == OK);
	CHECK(DataFileInspectorView::get_row_count(path_csv) == DataTreeAdapter::create_for(path_csv)->get_child_count(PackedStringArray()));

	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("version=2\n\n[player]\nname=\"knight\"\nhp=100\n") == OK);
	CHECK(DataFileInspectorView::get_row_count(ini) == 2); // The key without a section and the section.
	CHECK(DataFileInspectorView::get_summary_text(ini) == "INI: 2 rows");

	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<units version=\"1\"><unit id=\"knight\"/><unit id=\"archer\"/></units>") == OK);
	CHECK(DataFileInspectorView::get_row_count(xml) == 2); // The child nodes of the root element.

	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"a": 1})") == OK);
	CHECK(DataFileInspectorView::get_summary_text(json) == "JSON: 1 row");
	REQUIRE(json->parse(R"([1, 2, 3])") == OK);
	CHECK(DataFileInspectorView::get_summary_text(json) == "JSON: 3 rows");
	CHECK(json->parse("[1, 2") != OK);
	CHECK(DataFileInspectorView::get_summary_text(json).begins_with("JSON: parse error at line"));
}

// The buttons anywhere below `p_node`.
static void collect_buttons(const Node *p_node, int &r_count) {
	for (int child_index = 0; child_index < p_node->get_child_count(); child_index++) {
		const Node *child = p_node->get_child(child_index);
		r_count += Object::cast_to<Button>(child) ? 1 : 0;
		collect_buttons(child, r_count);
	}
}

TEST_CASE("[SceneTree][DataFileInspectorView] Read-only, no dock buttons, the docks open with the file") {
	Ref<CSV> data_csv;
	data_csv.instantiate();
	REQUIRE(data_csv->parse("name,hp\nknight,100\narcher,80\n") == OK);
	Ref<CSV> translation_csv;
	translation_csv.instantiate();
	REQUIRE(translation_csv->parse("keys,en,de\nHELLO,Hello,Hallo\n") == OK);
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("[player]\nhp=100\n\n[enemy]\nhp=50\n") == OK);
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<units><unit id=\"knight\"/><unit id=\"archer\"/></units>") == OK);
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"name": "knight"}, {"name": "archer"}])") == OK);

	// Every view is the format and the row count: a label, no button, no tree, no table.
	for (const Ref<Resource> &file : { Ref<Resource>(data_csv), Ref<Resource>(translation_csv), Ref<Resource>(ini), Ref<Resource>(xml), Ref<Resource>(json) }) {
		DataFileInspectorView *view = memnew(DataFileInspectorView(file));
		int buttons = 0;
		collect_buttons(view, buttons);
		CHECK_MESSAGE(buttons == 0, file->get_class());
		CHECK_MESSAGE(view->find_children("*", "Tree", true, false).is_empty(), file->get_class());
		CHECK_MESSAGE(view->find_children("*", "LineEdit", true, false).is_empty(), file->get_class());
		memdelete(view);
	}

	// The dock that opens with each file instead (EditorPlugin::handles()): the Data Table dock for every table.
	CHECK(DataFileTable::can_open_automatically(data_csv));
	CHECK(DataTableEditor::can_edit(data_csv.ptr()));
	CHECK(DataTableEditor::can_edit(translation_csv.ptr()));
	CHECK(DataFileTable::can_open_automatically(translation_csv));
	CHECK(DataFileTable::can_open_automatically(xml));
	CHECK(DataFileTable::can_open_automatically(json));
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	CHECK(DataTableEditor::can_edit(catalog.ptr()));

	// INI: the Data Tree dock for every INI file with a recognized path, never the Data Table dock.
	CHECK_FALSE(DataFileTable::can_open_automatically(ini));
	CHECK_FALSE_MESSAGE(DataTreeEditor::can_edit(ini.ptr()), "No path: nothing to edit and save in the dock.");
	ini->set_path_cache("res://game.ini");
	CHECK(DataTreeEditor::can_edit(ini.ptr()));
	CHECK(DataTreeEditor::can_open_automatically(ini.ptr()));
	// CFG: a flat file in the Data Tree dock, never auto-opened as a table.
	Ref<CFG> cfg;
	cfg.instantiate();
	cfg->set_path_cache("res://override.cfg");
	CHECK(DataTreeEditor::can_edit(cfg.ptr()));
	CHECK_FALSE(DataFileTable::can_open_automatically(cfg));
	// JSON: a tree too, but table-shaped data opens in Data Tables.
	CHECK(DataTreeEditor::can_edit(json.ptr()));
	CHECK_FALSE(DataTreeEditor::can_open_automatically(json.ptr()));
}

TEST_CASE("[DataFileTable] find_tables() cost on large files") {
	// The Data Table dock looks for the file's tables when the file opens (DataFileTable::find_tables()).
	String csv_text = "name,class,hp\n";
	for (int i = 0; i < 100000; i++) {
		csv_text += vformat("unit_%d,warrior,%d\n", i, i % 200);
	}
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse(csv_text) == OK);
	uint64_t start = OS::get_singleton()->get_ticks_usec();
	CHECK(DataFileTable::find_tables(csv).size() == 1);
	const uint64_t csv_usec = OS::get_singleton()->get_ticks_usec() - start;

	Array records;
	for (int i = 0; i < 20000; i++) {
		Dictionary record;
		record["name"] = vformat("unit_%d", i);
		record["hp"] = i % 200;
		records.push_back(record);
	}
	Ref<JSON> json;
	json.instantiate();
	json->set_data(records);
	start = OS::get_singleton()->get_ticks_usec();
	CHECK(DataFileTable::find_tables(json).size() == 1);
	const uint64_t json_usec = OS::get_singleton()->get_ticks_usec() - start;

	String xml_text = "<units>";
	for (int i = 0; i < 20000; i++) {
		xml_text += vformat("<unit id=\"unit_%d\" hp=\"%d\"/>", i, i % 200);
	}
	xml_text += "</units>";
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(xml_text) == OK);
	start = OS::get_singleton()->get_ticks_usec();
	CHECK(DataFileTable::find_tables(xml).size() == 1);
	const uint64_t xml_usec = OS::get_singleton()->get_ticks_usec() - start;
	MESSAGE(vformat("find_tables(): CSV 100 000 rows %d us, JSON 20 000 records %d us, XML 20 000 elements %d us.", csv_usec, json_usec, xml_usec));
}

TEST_CASE("[SceneTree][EditorInspectorPluginDataTable] The row count follows the table") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	DataTableRowCountLabel *label = memnew(DataTableRowCountLabel(table));
	SceneTree::get_singleton()->get_root()->add_child(label);
	CHECK(label->get_text() == "0 rows");
	TypedArray<Dictionary> new_rows;
	new_rows.push_back(Dictionary());
	new_rows.push_back(Dictionary());
	table->add_rows(new_rows);
	CHECK(label->get_text() == "2 rows");
	memdelete(label);
}

TEST_CASE("[SceneTree][EditorInspectorPluginDataTable] row_name and columns are hidden") {
	Ref<EditorInspectorPluginDataTable> plugin;
	plugin.instantiate();
	Ref<DataTable> table;
	table.instantiate();
	CHECK(plugin->can_handle(table.ptr()));
	Ref<JSON> json;
	json.instantiate();
	CHECK_FALSE(plugin->can_handle(json.ptr()));
	const Variant::Type type = Variant::STRING_NAME;
	CHECK(plugin->parse_property(table.ptr(), type, "row_name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT));
	CHECK(plugin->parse_property(table.ptr(), Variant::ARRAY, "columns", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT));
	CHECK_FALSE(plugin->parse_property(table.ptr(), type, "table_name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT));
	CHECK_FALSE(plugin->parse_property(table.ptr(), Variant::OBJECT, "schema", PROPERTY_HINT_RESOURCE_TYPE, "DataTableSchema", PROPERTY_USAGE_DEFAULT));
}

} // namespace TestDataFileInspectorPlugin

#endif // TOOLS_ENABLED
