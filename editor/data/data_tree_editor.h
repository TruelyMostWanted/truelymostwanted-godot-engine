/**************************************************************************/
/*  data_tree_editor.h                                                    */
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

#include "editor/data/data_file_table.h"
#include "editor/data/data_tree_adapter.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class FileDataModeSwitch;
class Button;
class ConfirmationDialog;
class DataTableContainer;
class EditorDataSchemaPicker;
class EditorDataTableGrid;
class HSplitContainer;
class MenuButton;
class OptionButton;
class PopupMenu;
class Tree;
class TreeItem;

// The "Data Tree" bottom dock (#456, #481): the structure of JSON, YAML, TOML, INI, XML and path CSV files. Left the
// open files, in the middle the tree of containers (built on expand, labeled "Name (n rows)"), right the selected
// container as a table in a DataTableContainer (typed cells, search, schema). The table follows the shape rule of
// DataTableRecords::as_records(): an Array is one row per element, a Dictionary one row per entry with the column
// `Key`; a single node with plain values (an XML element with attributes, an INI section, an object of values) is one
// row, its keys the columns, or one row per value with "As Record" (#729, saved per file in the project metadata). A nested container is a read-only cell (`{3 keys}`, `[4 items]`) that a double-click selects in the tree;
// "Open as Table" shows the container in the Data Tables dock. Replaces the INI dock (#424). Each file has its own undo
// history (DataTableActions); every edit lands in the format resource and in an open Script tab right away; Save
// writes the file. Opens with a file that has a data tree and that Data Table does not take.
class DataTreeEditor : public EditorDock {
	GDCLASS(DataTreeEditor, EditorDock);

	enum FileMenu {
		FILE_SAVE,
		FILE_OPEN_TEXT,
		FILE_SHOW_IN_FILESYSTEM,
		FILE_CLOSE,
		FILE_CLOSE_OTHERS,
		FILE_CLOSE_ALL,
	};

	enum TreeMenu {
		TREE_ADD_CONTAINER,
		TREE_ADD_LIST,
		TREE_RENAME,
		TREE_REMOVE,
		TREE_OPEN_AS_TABLE,
	};

	struct OpenFile {
		Ref<Resource> resource;
		Ref<DataTreeAdapter> adapter;
		int history_id = 0;
		Ref<DataFileTable> table; // The selected container as a document table (kind "document").
		PackedStringArray expanded; // join_path() of the expanded containers.
		Ref<DataTableSchema> schema; // Type hints and checks of the cells (DataTableSchema lookup or picked).
		bool as_record = false; // A single node shows one row per value ("As Record"), not one row.
	};

	static inline DataTreeEditor *singleton = nullptr;

	LocalVector<OpenFile> open_files;
	int current = -1;
	Vector<Ref<Resource>> pending_close;
	bool update_queued = false;
	bool building = false; // The tree is being built: its signals are no edits.
	bool tree_dirty = true; // The data or the file changed: the tree is built again on the next update.
	String message;
	Error tree_error = OK;

	HSplitContainer *split = nullptr; // Files | the rest.
	HSplitContainer *content = nullptr; // Tree | table.
	Tree *side_bar = nullptr;
	PopupMenu *side_bar_menu = nullptr;
	MenuButton *file_menu = nullptr;
	OptionButton *view_button = nullptr; // "As Row" / "As Record" of a single node.
	Button *save_button = nullptr;
	Tree *tree = nullptr;
	PopupMenu *tree_menu = nullptr;
	DataTableContainer *container = nullptr;
	EditorDataTableGrid *grid = nullptr;
	EditorDataSchemaPicker *schema_picker = nullptr;
	ConfirmationDialog *close_dialog = nullptr;

	static String _get_error(const Resource *p_resource);
	// The adapter of a resource the dock can show (an INI file only with a recognized path), or null.
	static Ref<DataTreeAdapter> _create_adapter(const Object *p_object);

	OpenFile *_get_current_file();
	bool _is_unsaved(const OpenFile &p_file) const;
	bool _can_edit();
	void _select_container(OpenFile &p_file, const PackedStringArray &p_path);
	void _set_message(const String &p_message);
	void _show_error(Error p_error);

	void _fill_item(TreeItem *p_item);
	void _build_tree();
	void _item_collapsed(TreeItem *p_item);
	// Fills an expanded item after the Tree's mouse event: the Tree creates no items during one.
	void _fill_expanded(const PackedStringArray &p_path);
	void _tree_item_selected();
	void _tree_item_activated();
	void _tree_item_edited();
	void _tree_item_mouse_selected(const Vector2 &p_position, int p_mouse_button);
	void _tree_menu_id_pressed(int p_id);
	void _apply_tree_edit(int p_edit, const PackedStringArray &p_path, const String &p_key);
	bool _run_tree_edit(const String &p_action, int p_edit, const PackedStringArray &p_path, const String &p_key);

	void _open_as_table();
	void _view_selected(int p_index);
	void _schema_changed(const Ref<Resource> &p_schema);
	void _cell_activated(int p_row, int p_column);
	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _add_row();
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _undo_redo(bool p_redo);
	void _undo_requested() { _undo_redo(false); }
	void _redo_requested() { _undo_redo(true); }
	void _save();
	void _close_file(int p_index);
	void _request_close(const Vector<int> &p_indices);
	void _close_pending(bool p_save);
	void _close_dialog_action(const StringName &p_action);

	void _update_side_bar();
	void _update_status();
	FileDataModeSwitch *mode_switch = nullptr; // At the left of the toolbar (#871).
	void _resource_changed();
	void _queue_update();
	void _update();
	void _file_menu_id_pressed(int p_id);
	void _file_selected();
	void _file_menu_requested(const Vector2 &p_position, int p_mouse_button);
	void _file_button_clicked(TreeItem *p_item, int p_column, int p_id, int p_mouse_button);
	void _resource_saved(Object *p_resource);
	void _dock_gui_input(const Ref<InputEvent> &p_event);
	void _filesystem_changed();
	void _restore_focus(ObjectID p_focus_owner);

protected:
	void _notification(int p_what);

public:
	virtual void save_layout_to_config(Ref<ConfigFile> &p_layout, const String &p_section) const override;
	virtual void load_layout_from_config(const Ref<ConfigFile> &p_layout, const String &p_section) override;

	static DataTreeEditor *get_singleton() { return singleton; }
	// The label after the name of a container in the tree: " (5 rows)".
	static String get_rows_suffix(int p_count);
	// The rows the table of the container at `p_path` has: the entries of its Array or Dictionary (the tree's own
	// child count also counts child elements that are not rows of the table, as in a mixed XML parent); one for a single
	// node with plain values with `p_single_as_row`.
	static int get_row_count(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, bool p_single_as_row = true);
	// The project metadata of the "As Record" choice: the paths of the files whose single nodes show one row per value.
	static bool is_shown_as_record(const String &p_file);
	static void set_shown_as_record(const String &p_file, bool p_as_record);
	// "Open as Tree": a resource with a data tree adapter (an INI file only with a recognized path).
	static bool can_edit(const Object *p_object);
	// Opened with the file on selection: can_edit(), not taken by Data Tables, not above AUTO_OPEN_SIZE.
	static bool can_open_automatically(const Object *p_object);

	// Opens the resource in the side bar (or selects it there) and shows it. With `p_document_key` (a path of the data
	// tree, see DataTreeAdapter::join_path()) the container of that path is selected.
	void edit(const Ref<Resource> &p_resource, const Variant &p_document_key = Variant());

	DataTreeEditor();
	~DataTreeEditor();
};

class DataTreeEditorPlugin : public EditorPlugin {
	GDCLASS(DataTreeEditorPlugin, EditorPlugin);

	DataTreeEditor *data_tree_editor = nullptr;

public:
	virtual String get_plugin_name() const override { return "DataTree"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	DataTreeEditorPlugin();
};
