/**************************************************************************/
/*  resource_data_transfer.h                                              */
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
#include "core/io/resource.h"
#include "core/io/resource_text_serializer.h"
#include "editor/inspector/editor_context_menu_plugin.h"
#include "scene/main/node.h"

class ConfirmationDialog;
class EditorFileDialog;
class PopupMenu;
class Tree;

// Data in and out of resources (#497), a thin layer on DataTable and the text serializer: the Inspector's resource
// menu has "Export Data As" and "Import Data From", the context menu of an Array property has "Create Table" and
// "Create Data File". A table (DataTable, CSV) is written as records in every format by DataTable; any other
// resource is written by ResourceTextSerializer. The node owns the dialogs and is a child of the Inspector dock.
// Editor only, not bound.
class ResourceDataTransfer : public Node {
	GDCLASS(ResourceDataTransfer, Node);

public:
	typedef ResourceTextSerializer::Format Format;

	// One property the import changes.
	struct Change {
		StringName property;
		Variant old_value;
		Variant new_value;
	};

private:
	enum Action {
		ACTION_EXPORT,
		ACTION_CREATE_TABLE,
		ACTION_CREATE_FILE,
	};

	static inline ResourceDataTransfer *singleton = nullptr;

	PopupMenu *export_menu = nullptr;
	EditorFileDialog *save_dialog = nullptr;
	EditorFileDialog *open_dialog = nullptr;
	ConfirmationDialog *preview_dialog = nullptr;
	Tree *preview_tree = nullptr;

	Ref<Resource> resource; // The resource of the export or import.
	ObjectID object_id; // The object of the property of Create Table / Create Data File.
	StringName property;
	Action action = ACTION_EXPORT;
	Format format = ResourceTextSerializer::FORMAT_JSON;
	Vector<Change> changes;

	static String _get_base_path(const Object *p_object);
	void _prepare_export_menu();
	void _export_id_pressed(int p_id);
	void _ask_path(Action p_action, Format p_format, const String &p_path);
	void _save_path_selected(const String &p_path);
	void _open_path_selected(const String &p_path);
	void _apply_import();
	void _open_file(const String &p_path);

	static void _fail(const String &p_message);

public:
	// Format order of the menus: Export Data As (JSON first) and Create Data File (CSV first).
	static Vector<Format> get_export_formats();
	static Vector<Format> get_create_formats();
	// The DataTable format of a text format, FORMAT_MAX if DataTable has no codec for it in this build.
	static DataTable::Format get_table_format(Format p_format);

	// True if `p_value` is an Array that DataTable.create_from_array() takes as a table: a typed array of resources,
	// or an array whose elements are all Dictionaries.
	static bool is_table_array(const Variant &p_value);
	// The table of a resource that is one: a DataTable itself, a CSV as its rows; null for any other resource.
	static Ref<DataTable> get_resource_table(const Ref<Resource> &p_resource);
	// The properties a data file of `p_format` changes in `p_resource`. Properties the file does not have keep
	// their values (CSV: every property that differs from a new instance counts as in the file).
	static Error get_import_changes(const Ref<Resource> &p_resource, Format p_format, const String &p_text, Vector<Change> &r_changes, String &r_error);

	static ResourceDataTransfer *get_singleton() { return singleton; }

	// The "Export Data As" submenu of the Inspector's resource menu.
	PopupMenu *get_export_menu() const { return export_menu; }
	void import_data(const Ref<Resource> &p_resource);
	void create_from_property(Object *p_object, const StringName &p_property, bool p_table, Format p_format);

	ResourceDataTransfer();
	~ResourceDataTransfer();
};

// "Create Table" and "Create Data File" in the context menu of an Array property.
class EditorContextMenuPluginResourceData : public EditorContextMenuPlugin {
	GDCLASS(EditorContextMenuPluginResourceData, EditorContextMenuPlugin);

	void _create_table(const Dictionary &p_data);
	void _create_file_id_pressed(int p_id, ObjectID p_object, const StringName &p_property);

public:
	using EditorContextMenuPlugin::get_options;
	virtual void get_options(const OptionsData &p_data) override;
};
