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

#include "core/core_string_names.h"
#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/io/data_table_schema.h"
#include "core/io/json.h"
#include "core/io/text_data_file.h"
#include "core/object/callable_mp.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_tree_model.h"
#include "editor/inspector/cfg_inspector_plugin.h"
#include "editor/inspector/csv_inspector_plugin.h"
#include "editor/inspector/file_data_inspector_plugin.h"
#include "editor/inspector/ini_inspector_plugin.h"
#include "editor/inspector/xml_inspector_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"

// DataFileInspectorView

int DataFileInspectorView::get_row_count(const Ref<Resource> &p_resource) {
	// A table CSV counts its rows; every other format its top-level entries, read from the text through its EditorDataFormat.
	const Ref<CSV> csv = p_resource;
	if (csv.is_valid()) {
		return csv->get_row_count();
	}
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	const TextDataFile *data = Object::cast_to<TextDataFile>(p_resource.ptr());
	if (!formats || !data) {
		return 0;
	}
	Ref<EditorDataFormat> format = formats->get_format_for_file(p_resource->get_path());
	if (format.is_null()) {
		format = formats->get_format(p_resource->get_class()); // A file without a path: the class is the format (`JSON`).
	}
	FileDataTreeModel model;
	model.setup(format, EditorDataDocument::get_text_of(p_resource.ptr()));
	return model.get_row_count();
}

String DataFileInspectorView::get_summary_text(const Ref<Resource> &p_resource) {
	const Ref<TextDataFile> format = p_resource;
	const String error = format.is_valid() ? format->get_error_message() : String();
	if (!error.is_empty()) {
		const int line = format->get_error_line() + (Object::cast_to<JSON>(p_resource.ptr()) ? 1 : 0); // JSON counts lines from 0.
		return vformat(TTR("Parse error at line %d: %s"), line, error);
	}
	const int rows = get_row_count(p_resource);
	return vformat(TTRN("%d row", "%d rows", rows), rows);
}

void DataFileInspectorView::_queue_update() {
	// Once after a burst of changes (the text editor parses the file again while typing).
	update_timer->start();
}

void DataFileInspectorView::_update() {
	summary_label->set_text(get_summary_text(resource));
}

void DataFileInspectorView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			resource->connect(CoreStringName(changed), callable_mp(this, &DataFileInspectorView::_queue_update));
			_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			resource->disconnect(CoreStringName(changed), callable_mp(this, &DataFileInspectorView::_queue_update));
		} break;
	}
}

DataFileInspectorView::DataFileInspectorView(const Ref<Resource> &p_resource) {
	resource = p_resource;

	summary_label = memnew(Label);
	summary_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(summary_label);

	update_timer = memnew(Timer);
	update_timer->set_one_shot(true);
	update_timer->set_wait_time(UPDATE_DELAY);
	update_timer->connect("timeout", callable_mp(this, &DataFileInspectorView::_update));
	add_child(update_timer);
}

// EditorInspectorPluginDataFile

void EditorInspectorPluginDataFile::_add_view(Object *p_object) {
	view_added = true;
	add_custom_control(memnew(DataFileInspectorView(Ref<Resource>(Object::cast_to<Resource>(p_object)))));
}

void EditorInspectorPluginDataFile::parse_begin(Object *p_object) {
	view_added = false;
}

void EditorInspectorPluginDataFile::parse_category(Object *p_object, const String &p_category) {
	// Below the first category (the format class, or TextDataFile if the format has no own properties).
	if (!view_added) {
		_add_view(p_object);
	}
}

bool EditorInspectorPluginDataFile::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	const bool previewed = _is_previewed_property(p_object, p_path);
	if (previewed && !view_added) {
		// Inspectors without categories (sub-inspectors).
		_add_view(p_object);
	}
	return previewed;
}

// EditorInspectorPluginJSON

bool EditorInspectorPluginJSON::can_handle(Object *p_object) {
	return Object::cast_to<JSON>(p_object) != nullptr;
}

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
	// The read-only preview of every data file (#871) replaces the per-format views of 0.3.2 (CSV, INI, CFG, XML, JSON); their
	// classes go with #879.
	Ref<FileDataInspectorPlugin> preview_plugin;
	preview_plugin.instantiate();
	add_inspector_plugin(preview_plugin);
	Ref<EditorInspectorPluginDataTable> table_plugin;
	table_plugin.instantiate();
	add_inspector_plugin(table_plugin);
}
