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

#include "core/templates/hash_set.h"
#include "editor/data/data_tree_adapter.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class CheckBox;
class ItemList;
class Label;
class LineEdit;
class Timer;
class Tree;
class TreeItem;

// The shared inspector view of a data file (TextDataFormat or JSON): a summary with parse status and schema
// issues, a read-only preview and Validate, without dock buttons: the docks of a file open by themselves (#464). The
// default preview is the tree of the format's DataTreeAdapter as Key | Type | Value rows, filled on expand, with
// search; rows are named in the terms of the format (sections, tables, documents, elements). Each format has its
// own inspector plugin, which may create its own view (summary, preview): CSVInspectorView,
// INIInspectorView, XMLInspectorView, and in their modules YAMLInspectorView and TOMLInspectorView. JSON uses this
// view as it is. The view handles TextDataFormat and JSON documents (parse error, kept text, validation), because
// JSON is Godot's class and not a TextDataFormat.
class DataFileInspectorView : public VBoxContainer {
	GDCLASS(DataFileInspectorView, VBoxContainer);

	static constexpr int MAX_MATCHES = 100;
	static constexpr int MAX_ISSUES = 100;
	static constexpr int AUTO_VALIDATE_SIZE = 256 * 1024;
	static constexpr double UPDATE_DELAY = 0.3;

	Label *summary_label = nullptr;
	Label *status_label = nullptr;
	Timer *search_timer = nullptr;
	Timer *update_timer = nullptr;
	ItemList *issue_list = nullptr;
	CheckBox *raw_check = nullptr;

	String _get_parsed_text() const;
	TreeItem *_create_item(TreeItem *p_parent, const DataTreeAdapter::Entry &p_entry, int p_index, bool p_lazy);
	void _fill(TreeItem *p_parent, int p_from);
	String _get_item_path(TreeItem *p_item) const;
	void _collect_expanded(TreeItem *p_item, HashSet<String> &r_paths) const;
	void _restore(TreeItem *p_item, const HashSet<String> &p_expanded, const String &p_selected);
	void _update_tree();
	void _queue_update();
	void _update();
	void _validate(bool p_force);
	void _expand(TreeItem *p_item);
	void _item_collapsed(TreeItem *p_item);
	void _expand_deferred(ObjectID p_item_id);
	void _item_selected();
	void _open_text(int p_line);
	void _issue_activated(int p_index);
	void _raw_toggled(bool p_pressed);

protected:
	static constexpr int CHILD_PAGE = 200;

	Ref<Resource> resource;
	Ref<DataTreeAdapter> adapter; // The tree of the data, created on each update; null without one (CSV table).
	LineEdit *search = nullptr;
	Tree *tree = nullptr;
	Label *more_label = nullptr;

	int _get_row_height() const;
	// Per format: the preview of `data`, the tree by default.
	virtual void _update_preview(const Variant &p_data);

	void _notification(int p_what);

public:
	// Per format: the text after "<class>: " in the summary. By default the type of `data` and the size of a
	// container ("Dictionary, 3 keys").
	virtual String get_summary_text(const Variant &p_data) const;
	Ref<DataTreeAdapter> get_adapter() const { return adapter; }

	DataFileInspectorView(const Ref<Resource> &p_resource);
};

// The shared part of the inspector plugins of the data formats: adds the format's view in place of the default
// editor of `data`. Each format overrides can_handle() and, for a view of its own, create_view().
class EditorInspectorPluginDataFile : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDataFile, EditorInspectorPlugin);

	bool view_added = false;

	void _add_view(Object *p_object);

protected:
	// The stored properties that the view shows (`data`; CSV also `header`).
	virtual bool _is_previewed_property(Object *p_object, const String &p_path) const { return p_path == "data"; }

public:
	// The view of the format (the caller owns it).
	virtual DataFileInspectorView *create_view(const Ref<Resource> &p_resource) const;

	// Shows the default editors of the previewed properties as well (editor session, all data files).
	static inline bool show_raw_properties = false;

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

// Adds the button "Generate from Resource…" to the inspector of a DataTableSchema: fills the fields from the
// stored properties of a Resource class (DataTableSchema.create_from_resource()).
class EditorInspectorPluginDataTableSchema : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDataTableSchema, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};

// Registers the inspector plugins of the core data formats (CSV, INI, XML, JSON) and of DataTableSchema. The YAML and
// TOML modules register theirs.
class DataFileInspectorEditorPlugin : public EditorPlugin {
	GDCLASS(DataFileInspectorEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "DataFileInspector"; }

	DataFileInspectorEditorPlugin();
};
