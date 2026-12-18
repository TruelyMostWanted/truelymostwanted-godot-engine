/**************************************************************************/
/*  data_file_inspector_plugin.cpp                                        */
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

#include "data_file_inspector_plugin.h"

#include "core/io/data_table.h"
#include "core/object/callable_mp.h"
#include "editor/inspector/file_data_inspector_plugin.h"
#include "scene/gui/label.h"
#include "scene/scene_string_names.h"

// DataTableRowCountLabel

void DataTableRowCountLabel::_update() {
	set_text(EditorInspectorPluginDataTable::get_row_count_text(table));
}

void DataTableRowCountLabel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// The Tables dock edits the table; the count follows.
			table->connect("cells_changed", callable_mp(this, &DataTableRowCountLabel::_update).unbind(4));
			table->connect("rows_inserted", callable_mp(this, &DataTableRowCountLabel::_update).unbind(2));
			table->connect("rows_removed", callable_mp(this, &DataTableRowCountLabel::_update).unbind(2));
			table->connect(CoreStringName(changed), callable_mp(this, &DataTableRowCountLabel::_update));
			_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			table->disconnect("cells_changed", callable_mp(this, &DataTableRowCountLabel::_update).unbind(4));
			table->disconnect("rows_inserted", callable_mp(this, &DataTableRowCountLabel::_update).unbind(2));
			table->disconnect("rows_removed", callable_mp(this, &DataTableRowCountLabel::_update).unbind(2));
			table->disconnect(CoreStringName(changed), callable_mp(this, &DataTableRowCountLabel::_update));
		} break;
	}
}

DataTableRowCountLabel::DataTableRowCountLabel(const Ref<DataTable> &p_table) {
	table = p_table;
}

// EditorInspectorPluginDataTable

bool EditorInspectorPluginDataTable::can_handle(Object *p_object) {
	return Object::cast_to<DataTable>(p_object) != nullptr;
}

String EditorInspectorPluginDataTable::get_row_count_text(const Ref<DataTable> &p_table) {
	const int rows = p_table->get_row_count();
	return vformat(TTRN("%d row", "%d rows", rows), rows);
}

void EditorInspectorPluginDataTable::parse_begin(Object *p_object) {
	Ref<DataTable> table = Object::cast_to<DataTable>(p_object);
	DataTableRowCountLabel *label = memnew(DataTableRowCountLabel(table));
	label->set_tooltip_text(TTR("Browse and edit the rows in the Tables dock."));
	add_custom_control(label);
}

bool EditorInspectorPluginDataTable::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	return p_path == "row_name" || p_path == "columns";
}

// DataFileInspectorEditorPlugin

DataFileInspectorEditorPlugin::DataFileInspectorEditorPlugin() {
	// The read-only preview of every data file (#871).
	Ref<FileDataInspectorPlugin> preview_plugin;
	preview_plugin.instantiate();
	add_inspector_plugin(preview_plugin);
	Ref<EditorInspectorPluginDataTable> table_plugin;
	table_plugin.instantiate();
	add_inspector_plugin(table_plugin);
}
