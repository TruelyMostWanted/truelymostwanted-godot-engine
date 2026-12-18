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

#include "core/config/project_settings.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/localization_catalog.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/file_data_tree_dock.h"
#include "editor/inspector/data_file_inspector_plugin.h"
#include "editor/inspector/file_data_inspector_plugin.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, xml.

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestDataFileInspectorPlugin {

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

// The buttons anywhere below `p_node`.
static void collect_buttons(const Node *p_node, int &r_count) {
	for (int child_index = 0; child_index < p_node->get_child_count(); child_index++) {
		const Node *child = p_node->get_child(child_index);
		r_count += Object::cast_to<Button>(child) ? 1 : 0;
		collect_buttons(child, r_count);
	}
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

TEST_CASE("[SceneTree][FileDataInspectorPlugin] One preview for every format: read-only, no dock buttons, the docks open with the file") {
	const Ref<TextFile> data_csv = make_csv("name,hp\nknight,100\narcher,80\n");
	const Ref<TextFile> translation_csv = make_csv("keys,en,de\nHELLO,Hello,Hallo\n");
	const Ref<TextFile> ini = make_ini("[player]\nhp=100\n\n[enemy]\nhp=50\n");
	const Ref<TextFile> xml = make_xml("<units><unit id=\"knight\"/><unit id=\"archer\"/></units>");
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"name": "knight"}, {"name": "archer"}])") == OK);

	// One preview for every format, also for a resource without a file: no button, no tree, no field.
	Ref<FileDataInspectorPlugin> plugin;
	plugin.instantiate();
	for (const Ref<Resource> &file : { Ref<Resource>(data_csv), Ref<Resource>(translation_csv), Ref<Resource>(ini), Ref<Resource>(xml), Ref<Resource>(json) }) {
		INFO(file->get_class());
		CHECK(plugin->can_handle(file.ptr()));
		const String ending = EditorDataDocument::get_format_of(file)->get_file_endings()[0];
		const FileDataInspectorPlugin::Summary summary = FileDataInspectorPlugin::summarize("data." + ending, EditorDataDocument::get_text_of(file.ptr()), true);
		CHECK(summary.ok);
		CHECK(summary.format == file->get_class());
		if (file == xml || file == json || file == data_csv) {
			// The records also below nested elements: never "0 lists · 0 records" for XML (#879).
			CHECK_MESSAGE(summary.record_count == 2, summary.content);
			CHECK_MESSAGE(summary.content == "2 records", summary.content);
		}
		Control *view = FileDataInspectorPlugin::create_preview(summary);
		int buttons = 0;
		collect_buttons(view, buttons);
		CHECK(buttons == 0);
		CHECK(view->find_children("*", "Tree", true, false).is_empty());
		CHECK(view->find_children("*", "LineEdit", true, false).is_empty());
		memdelete(view);
	}

	// The dock that opens with each file instead (EditorPlugin::handles()): the Tables dock for every table.
	CHECK(FileDataTablesDock::can_show(data_csv.ptr()));
	CHECK(FileDataTablesDock::can_show(translation_csv.ptr()));
	CHECK(EditorDataDocument::can_open_automatically(xml));
	CHECK(EditorDataDocument::can_open_automatically(json));

	// INI: the Tree dock for every INI file with a recognized path, never the Tables dock.
	CHECK_FALSE(EditorDataDocument::can_open_automatically(ini));
	CHECK_FALSE_MESSAGE(FileDataTreeDock::can_open_automatically(ini.ptr()), "No path: nothing to edit and save in the dock.");
	ini->set_path_cache("res://game.ini");
	CHECK(FileDataTreeDock::can_open_automatically(ini.ptr()));
	// CFG: a flat file in the Tree dock, never auto-opened as a table.
	Ref<TextFile> cfg;
	cfg.instantiate();
	cfg->set_path_cache("res://override.cfg");
	CHECK(FileDataTreeDock::can_open_automatically(cfg.ptr()));
	CHECK_FALSE(EditorDataDocument::can_open_automatically(cfg));
	// JSON: a tree too, but table-shaped data opens in the Tables dock.
	CHECK_FALSE(FileDataTreeDock::can_open_automatically(json.ptr()));
}

TEST_CASE("[FileDataInspectorPlugin] A file above the size limit of the docks is not read and says why (#879)") {
	const String path = TestUtils::get_temp_path("inspector_too_large.json");
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant previous = settings->has_setting(EditorDataDocument::SETTING_MAX_FILE_SIZE) ? settings->get_setting(EditorDataDocument::SETTING_MAX_FILE_SIZE) : Variant();
	settings->set_setting(EditorDataDocument::SETTING_MAX_FILE_SIZE, 1);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[");
		for (int i = 0; i < 120000; i++) { // 1.3 MB
			file->store_string("{\"id\": 1},");
		}
		file->store_string("{\"id\": 1}]");
	}
	const FileDataInspectorPlugin::Summary summary = FileDataInspectorPlugin::summarize(path);
	CHECK_FALSE(summary.ok);
	CHECK(summary.record_count == 0);
	CHECK_MESSAGE(summary.content.contains(EditorDataDocument::SETTING_MAX_FILE_SIZE), summary.content);
	settings->set_setting(EditorDataDocument::SETTING_MAX_FILE_SIZE, previous); // Null removes it again.
	DirAccess::remove_absolute(path);
}

TEST_CASE("[FileDataTable] find() cost on large files") {
	// The Tables dock looks for the file's tables when the file opens (FileDataTable::find()).
	String csv_text = "name,class,hp\n";
	for (int i = 0; i < 100000; i++) {
		csv_text += vformat("unit_%d,warrior,%d\n", i, i % 200);
	}
	const Ref<TextFile> csv = make_csv(csv_text);
	uint64_t start = OS::get_singleton()->get_ticks_usec();
	CHECK(FileDataTable::find(csv).size() == 1);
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
	CHECK(FileDataTable::find(json).size() == 1);
	const uint64_t json_usec = OS::get_singleton()->get_ticks_usec() - start;

	String xml_text = "<units>";
	for (int i = 0; i < 20000; i++) {
		xml_text += vformat("<unit id=\"unit_%d\" hp=\"%d\"/>", i, i % 200);
	}
	xml_text += "</units>";
	const Ref<TextFile> xml = make_xml(xml_text);
	start = OS::get_singleton()->get_ticks_usec();
	CHECK(FileDataTable::find(xml).size() == 1);
	const uint64_t xml_usec = OS::get_singleton()->get_ticks_usec() - start;
	MESSAGE(vformat("find(): CSV 100 000 rows %d us, JSON 20 000 records %d us, XML 20 000 elements %d us.", csv_usec, json_usec, xml_usec));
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
	CHECK_FALSE(plugin->parse_property(table.ptr(), Variant::OBJECT, "schema", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout", PROPERTY_USAGE_DEFAULT));
}

} // namespace TestDataFileInspectorPlugin

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
