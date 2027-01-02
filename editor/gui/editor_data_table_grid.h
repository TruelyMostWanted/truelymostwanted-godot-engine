/**************************************************************************/
/*  editor_data_table_grid.h                                              */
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

#include "editor/data/file_data_table.h"
#include "scene/gui/data_table_grid.h"

class Control;
class DataTableContainer;
class EditorProperty;

// DataTableGrid for the editor: cells edit with the Inspector's EditorProperty of the column type and hint, the
// titles show Variant type icons, and the look follows the editor theme of Tree. With a FileDataTable (#481),
// the cells show its FileDataTable::get_cell_state(): invalid cells in the error color, missing translations in
// the warning color, pending SQLite edits in the accent color, each with its message as tooltip. A cell the source
// locks (a nested Array or Dictionary of a document) is not edited but activated (`cell_activated`) and shows a
// summary: `{3 keys}` or `[4 items]`.
// The filter text of the grid is cleared when it gets another table.
class EditorDataTableGrid : public DataTableGrid {
	GDCLASS(EditorDataTableGrid, DataTableGrid);

	static constexpr const char *CELL_PROPERTY = "cell";

	Ref<FileDataTable> file; // The source of the table: cell states and read-only cells.

	void _property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing);
	Color _get_state_color(int p_row, int p_column) const;
	bool _has_source() const;

protected:
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);

	// The text that the format of the file gives a value of its own (FileDataTable::get_cell_text()); empty: none.
	String _get_own_text(int p_row, int p_column) const;
	virtual Error _read_cell_text(int p_row, int p_column, const String &p_text, Variant &r_value, String &r_message) const override;
	virtual Control *_create_cell_editor(int p_row, int p_column) override;
	virtual bool _is_cell_editable(int p_row, int p_column) const override;
	virtual String _get_cell_text(int p_row, int p_column) const override;
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const override;
	// A resource table (Achievements, Statistics, a Subtitle, a script resource) titles its property columns as the
	// Inspector does ("Display Name"); files, databases and localization catalogs (locale codes) keep the column names.
	virtual String _get_column_title(int p_column) const override;
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual Color _get_cell_font_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;
	// The root of the scene in the editor; nodes dropped from the Scene dock are relative to it.
	virtual Node *_get_scene_root() const;
	virtual Variant _get_drop_value(int p_row, int p_column, const Variant &p_data) const override;

public:
	// Shadows DataTableGrid::set_table(): another table clears the filter (a reload of the same table keeps it).
	void set_table(const Ref<DataTable> &p_table);
	// Shows the table of a data file, with its cell states.
	void set_source(const Ref<FileDataTable> &p_file);

	// The add, remove, undo and redo buttons of a container's toolbar as flat icon buttons whose tooltip names the key (the
	// look of the toolbars of the data docks). Call it again when the theme changes.
	static void style_toolbar(DataTableContainer *p_container, const Control *p_theme_owner);

	// Defines the DataTableGrid theme items in the editor theme from its Tree items, so every data dock looks like the
	// other editor trees and themes can still style DataTableGrid.
	static void populate_editor_theme(const Ref<Theme> &p_theme);

	EditorDataTableGrid();
};
