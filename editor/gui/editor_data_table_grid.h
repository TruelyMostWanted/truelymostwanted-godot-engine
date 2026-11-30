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

#include "core/input/shortcut.h"
#include "scene/gui/data_table_grid.h"

class EditorDataTable;
class EditorProperty;
class HBoxContainer;
class Label;
class LineEdit;
class Timer;

// DataTableGrid for the editor: cells edit with the Inspector's EditorProperty of the column type and hint, the
// titles show Variant type icons, and the look follows the editor theme of Tree. With an EditorDataTable (#481),
// the cells show its EditorDataTable::get_cell_state(): invalid cells in the error color, missing translations in
// the warning color, pending SQLite edits in the accent color, each with its message as tooltip.
// The search (Ctrl+F) shows only the rows with a cell that contains the filter text (case-insensitive); "column: text"
// searches one column; "No rows match" shows when none does. Sources with an own search answer it
// (EditorDataTable::find_rows(), SQLite). Rows inserted or edited later stay shown until the filter text changes, and every edit,
// paste and undo still works on the table rows (DataTableGrid keeps the view row -> table row mapping).
class EditorDataTableGrid : public DataTableGrid {
	GDCLASS(EditorDataTableGrid, DataTableGrid);

	static constexpr const char *CELL_PROPERTY = "cell";

	String filter_text;
	Ref<Shortcut> find_shortcut;
	Timer *search_timer = nullptr;
	Label *no_match_label = nullptr; // Over the grid while the filter hides every row.
	// Owned by the dock's toolbar (create_search_bar()), so held by ID.
	ObjectID search_field_id;
	ObjectID match_label_id;

	void _search_text_changed(const String &p_text);
	void _search_gui_input(const Ref<InputEvent> &p_event);
	void _apply_filter();
	void _update_count();

	void _property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing);
	const EditorDataTable *_get_editor_table() const;
	Color _get_state_color(int p_row, int p_column) const;

protected:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual void _rows_changed() override;
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);

	virtual Control *_create_cell_editor(int p_row, int p_column) override;
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const override;
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual Color _get_cell_font_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;

public:
	// Shadows DataTableGrid::set_table(): another table clears the filter text (a reload of the same table keeps it).
	void set_table(const Ref<DataTable> &p_table);
	// Applies at once (the search field waits a moment while typing); empty shows all rows.
	void set_filter_text(const String &p_text);
	String get_filter_text() const { return filter_text; }
	int get_shown_row_count() const { return _get_view_row_count(); }
	// The search field and the "n / m rows" count for the dock's toolbar; the toolbar owns it. Once per grid.
	HBoxContainer *create_search_bar();

	// The column and table row at a position of the grid (like get_selected_cell()), or (-1, -1): for drops.
	Vector2i get_cell_at_position(const Point2 &p_position) const;

	// Defines the DataTableGrid theme items in the editor theme from its Tree items, so every data dock looks like the
	// other editor trees and themes can still style DataTableGrid.
	static void populate_editor_theme(const Ref<Theme> &p_theme);

	EditorDataTableGrid();
};
