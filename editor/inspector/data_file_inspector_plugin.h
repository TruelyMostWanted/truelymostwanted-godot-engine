/**************************************************************************/
/*  data_file_inspector_plugin.h                                          */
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

#pragma once

#include "core/io/data_table.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"

class Timer;

// The inspector view of a data file (JSON, YAML, TOML, CSV, INI, XML): the format and the row count, read-only.
// No tree and no table: browsing and editing go through the Data Tree, Data Tables and Database docks, which open
// with the file (#464). A file that can't be parsed shows its parse error instead of the row count.
class DataFileInspectorView : public VBoxContainer {
	GDCLASS(DataFileInspectorView, VBoxContainer);

	static constexpr double UPDATE_DELAY = 0.3;

	Ref<Resource> resource;
	Label *summary_label = nullptr;
	Timer *update_timer = nullptr;

	void _queue_update();
	void _update();

protected:
	void _notification(int p_what);

public:
	// The rows of the file: the rows of a CSV (a path CSV Path,Key,Value: its top-level paths, as in the Data Tree), the children of the root element of XML, else the top-level rows of
	// the data tree (sections and keys of INI, keys or items of JSON, documents of YAML).
	static int get_row_count(const Ref<Resource> &p_resource);
	// "<Class>: N rows", or the parse error.
	static String get_summary_text(const Ref<Resource> &p_resource);

	DataFileInspectorView(const Ref<Resource> &p_resource);
};

// The shared part of the inspector plugins of the data formats: adds the read-only view in place of the default
// editor of `data`. Each format overrides can_handle().
class EditorInspectorPluginDataFile : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDataFile, EditorInspectorPlugin);

	bool view_added = false;

	void _add_view(Object *p_object);

protected:
	// The stored properties that the view replaces (`data`; CSV also `header`).
	virtual bool _is_previewed_property(Object *p_object, const String &p_path) const { return p_path == "data"; }

public:
	virtual void parse_begin(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

// JSON: the shared value tree.
class EditorInspectorPluginJSON : public EditorInspectorPluginDataFile {
	GDCLASS(EditorInspectorPluginJSON, EditorInspectorPluginDataFile);

public:
	virtual bool can_handle(Object *p_object) override;
};

// The row count of a DataTable in the Inspector; follows the edits of the Data Tables dock.
class DataTableRowCountLabel : public Label {
	GDCLASS(DataTableRowCountLabel, Label);

	Ref<DataTable> table;

	void _update();

protected:
	void _notification(int p_what);

public:
	DataTableRowCountLabel(const Ref<DataTable> &p_table);
};

// DataTable: the Inspector shows table_name, schema and the row count (read-only). row_name and columns are hidden
// (API and file are unchanged); the Data Tables dock edits them (#464).
class EditorInspectorPluginDataTable : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDataTable, EditorInspectorPlugin);

public:
	// "N rows".
	static String get_row_count_text(const Ref<DataTable> &p_table);

	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

// Adds the button "Generate from Resource…" to the inspector of a DataTableSchema: fills the fields from the
// stored properties of a Resource class (DataTableSchema.create_from_resource()).
class EditorInspectorPluginDataTableSchema : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDataTableSchema, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};

// Registers the inspector plugins of the core data formats (CSV, INI, XML, JSON), of DataTable and of DataTableSchema. The YAML and
// TOML modules register theirs.
class DataFileInspectorEditorPlugin : public EditorPlugin {
	GDCLASS(DataFileInspectorEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "DataFileInspector"; }

	DataFileInspectorEditorPlugin();
};
