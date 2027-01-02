/**************************************************************************/
/*  export_file_tree.h                                                    */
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

#include "editor/export/editor_export_preset.h"
#include "scene/gui/box_container.h"

class EditorFileSystemDirectory;
class Label;
class LineEdit;
class PopupMenu;
class Tree;
class TreeItem;

// The files of the project with a check box for each, a filter above them and a handle below them that changes the height.
class ExportFileTree : public VBoxContainer {
	GDCLASS(ExportFileTree, VBoxContainer);

	Ref<EditorExportPreset> preset;
	EditorExportPreset::ExportFilter shown_mode = EditorExportPreset::EXPORT_ALL_RESOURCES;

	Label *heading = nullptr;
	LineEdit *files_filter = nullptr;
	Tree *files = nullptr;
	Control *height_handle = nullptr;
	PopupMenu *file_mode_popup = nullptr;

	bool outdated = false; // The files changed while the tree was hidden.
	int files_height = 0; // Without the editor scale. 0: twelve rows.
	bool dragging = false;
	float drag_offset = 0;

	void _fill();
	bool _fill_folder(EditorFileSystemDirectory *p_dir, TreeItem *p_item);
	void _setup_file_mode(TreeItem *p_item, EditorExportPreset::FileExportMode p_mode);
	void _propagate_file_mode(TreeItem *p_item, EditorExportPreset::FileExportMode p_inherited_mode);
	void _check_shown_files(TreeItem *p_folder, bool p_checked);
	static TreeItem *_get_first_file(TreeItem *p_folder);

	void _item_edited();
	void _item_checked(Object *p_item, int p_column);
	void _mode_popup_requested(bool p_arrow_clicked);
	void _mode_selected(int p_id);
	void _filesystem_changed();

	void _filter_changed();
	bool _filter_item(TreeItem *p_item, const String &p_words);

	int _get_row_height() const;
	void _update_height();
	void _set_height(int p_height);
	void _handle_gui_input(const Ref<InputEvent> &p_event);
	void _handle_draw();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Fills the tree only when the preset or its export mode is another one, or with `p_force`.
	void edit(const Ref<EditorExportPreset> &p_preset, bool p_force = false);

	ExportFileTree();
};
