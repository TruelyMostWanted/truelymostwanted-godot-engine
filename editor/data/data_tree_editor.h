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

#include "editor/data/data_tree_adapter.h"
#include "editor/data/editor_data_table.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class ConfirmationDialog;
class EditorDataTableGrid;
class ItemList;
class Label;
class MenuButton;
class PopupMenu;
class Tree;
class TreeItem;

// The values of one container of a data tree (#456) as a table source: one row per child that is a value (the
// containers are in the dock's tree), columns Key, Type (as the format names it, read-only) and Value. Every edit goes through the adapter
// (DataTreeAdapter::set_value(), rename(), add_value(), remove()), so it lands in the format resource at once.
// Undone with the text of the file (get_undo_snapshot()), like the other text sources. New rows are appended.
class DataTreeValuesTable : public EditorDataTable {
	GDCLASS(DataTreeValuesTable, EditorDataTable);

	Ref<DataTreeAdapter> adapter;
	PackedStringArray path; // The container.
	PackedStringArray segments; // Path segment of each row.
	PackedStringArray keys; // Shown key of each row.
	PackedStringArray types; // Type of each row in the terms of the format ("int", "Attribute").
	Array values;
	bool list = false; // An INDEXED container: the keys are indices, not editable.
	Error last_error = OK;

	void _read();
	PackedStringArray _row_path(int p_row) const;
	String _new_key() const;
	void _apply(Error p_error);

protected:
	virtual void _load() override;
	virtual int _get_source_row_count() const override { return segments.size(); }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override { return true; }
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;

public:
	enum Column {
		COLUMN_KEY,
		COLUMN_TYPE,
		COLUMN_VALUE,
	};

	// Before setup(): the adapter of the resource and the container whose values the table shows.
	void set_container(const Ref<DataTreeAdapter> &p_adapter, const PackedStringArray &p_path);
	PackedStringArray get_container_path() const { return path; }
	// The error of the last edit (ERR_ALREADY_EXISTS for a key that is taken), then OK again.
	Error take_last_error();

	virtual bool is_column_read_only(int p_column) const override { return p_column == COLUMN_TYPE || (p_column == COLUMN_KEY && list); }
	virtual Variant get_undo_snapshot() const override { return _get_text(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// The "Data Tree" bottom dock (#456): the structure of JSON, YAML, TOML, INI, XML and path CSV files. Left the
// open files, in the middle the tree of containers (built on expand), right the values of the selected container
// in an EditorDataTableGrid (typed cells, type picker, search). Replaces the INI dock (#424). Each file has its own undo
// history (DataTableActions); every edit lands in the format resource and in an open Script tab right away; Save
// writes the file. Opens with a file that has a data tree and that Data Tables does not take.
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
	};

	struct OpenFile {
		Ref<Resource> resource;
		Ref<DataTreeAdapter> adapter;
		int history_id = 0;
		Ref<DataTreeValuesTable> table; // The values of the selected container.
		PackedStringArray expanded; // join_path() of the expanded containers.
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

	ItemList *side_bar = nullptr;
	PopupMenu *side_bar_menu = nullptr;
	MenuButton *file_menu = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Button *save_button = nullptr;
	Tree *tree = nullptr;
	PopupMenu *tree_menu = nullptr;
	Label *path_label = nullptr;
	EditorDataTableGrid *grid = nullptr;
	Label *empty_label = nullptr;
	Label *status_label = nullptr;
	ConfirmationDialog *close_dialog = nullptr;

	static String _get_error(const Resource *p_resource);

	OpenFile *_get_current_file();
	bool _is_unsaved(const OpenFile &p_file) const;
	bool _can_edit();
	void _select_container(OpenFile &p_file, const PackedStringArray &p_path);
	void _set_message(const String &p_message);
	void _show_error(Error p_error);

	void _fill_item(TreeItem *p_item);
	void _build_tree();
	void _item_collapsed(TreeItem *p_item);
	void _tree_item_selected();
	void _tree_item_activated();
	void _tree_item_edited();
	void _tree_item_mouse_selected(const Vector2 &p_position, int p_mouse_button);
	void _tree_menu_id_pressed(int p_id);
	void _apply_tree_edit(int p_edit, const PackedStringArray &p_path, const String &p_key);
	bool _run_tree_edit(const String &p_action, int p_edit, const PackedStringArray &p_path, const String &p_key);

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _add_row();
	void _remove_rows();
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _undo_redo(bool p_redo);
	void _save();
	void _close_file(int p_index);
	void _request_close(const Vector<int> &p_indices);
	void _close_pending(bool p_save);
	void _close_dialog_action(const StringName &p_action);

	void _update_side_bar();
	void _update_status();
	void _resource_changed();
	void _queue_update();
	void _update();
	void _file_menu_id_pressed(int p_id);
	void _file_selected(int p_index);
	void _file_clicked(int p_index, const Vector2 &p_position, int p_mouse_button);
	void _resource_saved(Object *p_resource);
	void _dock_gui_input(const Ref<InputEvent> &p_event);
	void _filesystem_changed();
	void _restore_focus(ObjectID p_focus_owner);

protected:
	void _notification(int p_what);

public:
	static DataTreeEditor *get_singleton() { return singleton; }
	// "Open in Data Tree Dock": a resource with a data tree adapter (an INI file only with a recognized path).
	static bool can_edit(const Object *p_object);
	// Opened with the file on selection: can_edit(), not taken by Data Tables, not above AUTO_OPEN_SIZE.
	static bool can_open_automatically(const Object *p_object);

	// Opens the resource in the side bar (or selects it there) and shows it.
	void edit(const Ref<Resource> &p_resource);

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
