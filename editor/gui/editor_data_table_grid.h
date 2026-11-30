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

#include "scene/gui/data_table_grid.h"

class EditorDataTable;
class EditorProperty;

// DataTableGrid for the editor: cells edit with the Inspector's EditorProperty of the column type and hint, the
// titles show Variant type icons, and the look follows the editor theme of Tree. With an EditorDataTable (#481),
// the cells show its EditorDataTable::get_cell_state(): invalid cells in the error color, missing translations in
// the warning color, pending SQLite edits in the accent color, each with its message as tooltip.
// Searches in the rows come from the grid's filter; sources with an own search answer it as a whole
// (EditorDataTable::find_rows(), SQLite). The filter text of the grid is cleared when it gets another table.
class EditorDataTableGrid : public DataTableGrid {
	GDCLASS(EditorDataTableGrid, DataTableGrid);

	static constexpr const char *CELL_PROPERTY = "cell";

	// The rows found by EditorDataTable::find_rows() for the running filter, asked once per filter.
	mutable bool found_valid = false;
	mutable bool found_by_source = false;
	mutable LocalVector<uint8_t> found_rows;

	void _property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing);
	const EditorDataTable *_get_editor_table() const;
	Color _get_state_color(int p_row, int p_column) const;

protected:
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);

	virtual Control *_create_cell_editor(int p_row, int p_column) override;
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const override;
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual Color _get_cell_font_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;
	// The root of the scene in the editor; nodes dropped from the Scene dock are relative to it.
	virtual Node *_get_scene_root() const;
	virtual Variant _get_drop_value(int p_row, int p_column, const Variant &p_data) const override;
	virtual void _begin_filter() override;
	virtual bool _filter_row(int p_row, const String &p_text, int p_column) const override;
	virtual PackedInt32Array _get_column_types(int p_column) const override;

public:
	// Shadows DataTableGrid::set_table(): another table clears the filter (a reload of the same table keeps it).
	void set_table(const Ref<DataTable> &p_table);

	// Defines the DataTableGrid theme items in the editor theme from its Tree items, so every data dock looks like the
	// other editor trees and themes can still style DataTableGrid.
	static void populate_editor_theme(const Ref<Theme> &p_theme);

	EditorDataTableGrid();
};
