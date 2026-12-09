/**************************************************************************/
/*  pck_package_dock.h                                                    */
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

#include "core/io/pck_package.h"
#include "core/templates/hash_set.h"
#include "editor/docks/editor_dock.h"
#include "scene/gui/data_table_grid.h"

class Button;
class CheckBox;
class ConfirmationDialog;
class DataTableContainer;
class EditorFileDialog;
class Label;
class LineEdit;
class PCKPackageBuildDialog;
class Tree;
class TreeItem;

// The file table of the PCKPackageDock: it only shows the rows below the selected folder (and, with subfolders, below
// its folders). The cells are the table of the dock, so the filter text and sorting of the grid work on top of it.
class PCKPackageTableGrid : public DataTableGrid {
	GDCLASS(PCKPackageTableGrid, DataTableGrid);

	String folder; // `res://maps/`; empty shows every row.
	bool subfolders = true;
	StringName column_name = SNAME("destination_path");
	HashSet<int> missing_rows; // Rows (of the table) whose source file does not exist.

protected:
	virtual bool _has_row_filter() const override { return !folder.is_empty(); }
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;
	virtual bool _filter_row(int p_row, const String &p_text, int p_column) const override;
	virtual String _get_cell_text(int p_row, int p_column) const override;
	// The column names as the Inspector shows them ("Source Path"); the table keeps its keys.
	virtual String _get_column_title(int p_column) const override;

public:
	// FileSystem drops go to the drag forwarding of the dock; DataTableGrid keeps its own drags.
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;

	// A folder with `res://` and a trailing slash, or empty for all files.
	void set_folder(const String &p_folder, bool p_subfolders);
	String get_folder() const { return folder; }
	// Marks the source cell of these rows: the file is missing.
	void set_missing_rows(const HashSet<int> &p_rows);
};

// Edits the files of a `PCKPackage` in a bottom dock: the folders of the pack on the left, the files of the selected
// folder (with its subfolders) in a DataTableContainer on the right (`source_path`, `size`, `destination_path`,
// `encrypted`; the number on the left is the order in the pack). Files and folders dragged from the FileSystem dock
// are added to the pack (onto the table: with their path, onto a folder: below it). Every edit is one undo step of
// the package. A pack opened from a `.pck` is shown read-only. The dock opens when a PCKPackage is edited.
class PCKPackageDock : public EditorDock {
	GDCLASS(PCKPackageDock, EditorDock);

	enum FileAction {
		FILE_ACTION_ADD_FILES,
		FILE_ACTION_ADD_FOLDER,
		FILE_ACTION_ADD_REMOVALS,
		FILE_ACTION_CREATE_DESCRIPTION,
	};

	Ref<PCKPackage> package;
	HashSet<double> own_actions; // Timestamps of the undo actions committed by this dock for the package.
	bool update_queued = false;
	bool updating = false;
	bool removals_shown = false; // The table shows the removal entries instead of the files.
	String selected_folder = "res://";
	HashSet<String> collapsed_folders;
	Dictionary moved_sources; // Files moved in the FileSystem dock, old to new path, applied deferred as one undo step.
	Ref<DataTable> table; // `to_data_table()` of the package with the pack order as the first column.
	Ref<DataTable> removal_table;
	PackedStringArray pending_drop; // Dropped paths that wait for the destination path asked with Ctrl.
	String pending_drop_folder;

	Label *title_label = nullptr;
	Tree *folder_tree = nullptr;
	DataTableContainer *container = nullptr;
	PCKPackageTableGrid *grid = nullptr;
	Button *add_folder_button = nullptr;
	Button *build_button = nullptr;
	Button *create_description_button = nullptr;
	Button *extract_button = nullptr;
	PCKPackageBuildDialog *build_dialog = nullptr;
	CheckBox *subfolders_check = nullptr;
	EditorFileDialog *file_dialog = nullptr;
	FileAction file_action = FILE_ACTION_ADD_FILES;
	ConfirmationDialog *destination_dialog = nullptr;
	LineEdit *destination_edit = nullptr;

	static Ref<DataTable> _make_file_table(const Ref<PCKPackage> &p_package);
	static Ref<DataTable> _make_removal_table(const Ref<PCKPackage> &p_package);
	bool _is_editable() const;
	void _set_column_widths();
	bool _apply_cell(Array &r_files, PackedStringArray &r_removals, int p_row, int p_column, const Variant &p_value);
	void _queue_update();
	void _update();
	void _update_folders();
	void _update_table();
	void _update_title();
	void _update_history_buttons();
	void _select_folder(const String &p_folder);
	void _folder_selected();
	void _folder_collapsed(Object *p_item);
	void _subfolders_toggled(bool p_pressed);

	void _commit(const String &p_action, const Array &p_files, const PackedStringArray &p_removals);
	void _add_sources(const PackedStringArray &p_sources, const String &p_folder = String());
	void _move_folder(const String &p_from, const String &p_to);
	void _file_moved(const String &p_old_path, const String &p_new_path);
	void _follow_moved_sources();
	void _filesystem_changed();

	void _popup_file_dialog(int p_action);
	void _popup_build_dialog();
	void _popup_extract_dialog();
	void _file_selected(const String &p_path);
	void _create_description(const String &p_path);
	void _files_selected(const PackedStringArray &p_paths);
	void _dir_selected(const String &p_dir);
	void _destination_confirmed();

	void _table_cell_edited(int p_row, int p_column, const Variant &p_value);
	void _table_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _table_row_add_requested(int p_row);
	void _table_rows_removal_requested(const PackedInt32Array &p_rows);
	bool _top_is_own(bool p_redo) const;
	void _undo_requested();
	void _redo_requested();

	Variant _get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool _can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void _drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);
	TreeItem *_get_drop_folder_item(const Point2 &p_point) const;
	static PackedStringArray _get_dropped_paths(const Variant &p_data);

protected:
	void _notification(int p_what);

public:
	static bool can_edit(Object *p_object);
	void edit(const Ref<PCKPackage> &p_package);
	Ref<PCKPackage> get_package() const { return package; }

	PCKPackageDock();
};
