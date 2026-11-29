/**************************************************************************/
/*  editor_data_grid.h                                                    */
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

#include "scene/gui/data_grid.h"

class EditorDataTable;
class EditorProperty;

// DataGrid for the editor: cells edit with the Inspector's EditorProperty of the column type and hint, the
// titles show Variant type icons, and the look follows the editor theme of Tree. With an EditorDataTable (#481),
// the cells show its EditorDataTable::get_cell_state(): invalid cells in the error color, missing translations in
// the warning color, pending SQLite edits in the accent color, each with its message as tooltip.
class EditorDataGrid : public DataGrid {
	GDCLASS(EditorDataGrid, DataGrid);

	static constexpr const char *CELL_PROPERTY = "cell";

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

public:
	// The column and table row at a position of the grid (like get_selected_cell()), or (-1, -1): for drops.
	Vector2i get_cell_at_position(const Point2 &p_position) const;

	// Defines the DataGrid theme items in the editor theme from its Tree items, so every data dock looks like the
	// other editor trees and themes can still style DataGrid.
	static void populate_editor_theme(const Ref<Theme> &p_theme);
};
