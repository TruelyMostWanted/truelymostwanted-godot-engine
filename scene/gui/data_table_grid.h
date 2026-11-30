/**************************************************************************/
/*  data_table_grid.h                                                     */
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

#include "core/input/input_event.h"
#include "core/io/data_table.h"
#include "core/templates/hash_map.h"
#include "scene/gui/control.h"
#include "scene/resources/text_line.h"

class HScrollBar;
class VScrollBar;

// Draws the cells of a DataTable. Only the visible rows are drawn (fixed row height, scrolling by pixels), so a
// table with 100,000 rows costs the same per frame as one with 100. The view can sort the rows (a permutation;
// the table does not change) and keeps the selection in table rows, so it survives sorting.
class DataTableGrid : public Control {
	GDCLASS(DataTableGrid, Control);

public:
	enum SelectMode {
		SELECT_MODE_ROW,
		SELECT_MODE_ROWS,
		SELECT_MODE_CELLS,
	};

	static constexpr int SORT_COLUMN_NONE = -1;

private:
	struct ColumnView {
		StringName name;
		int width = 0; // 0: automatic.
		int auto_width = -1; // -1: not measured yet.
		bool expand = false;
		bool editable = true;
		Ref<DataTableColumn> field;
		bool has_enum = false;
		PackedStringArray enum_names;
		Array enum_values;
	};

	struct AccessibilityRow {
		RID element;
		LocalVector<RID> cells; // RID() for columns out of view.
	};

	Ref<DataTable> table;
	bool editable = true;
	SelectMode select_mode = SELECT_MODE_ROWS;
	bool commit_edits = true;
	bool sortable = true;
	bool row_numbers_visible = true;
	bool column_titles_visible = true;
	bool column_types_visible = true;
	int sort_column = SORT_COLUMN_NONE;
	DataTable::SortOrder sort_order = DataTable::SORT_ORDER_ASCENDING;

	mutable LocalVector<ColumnView> column_views;
	// Column edges in content coordinates (prefix sums), see _update_layout().
	mutable LocalVector<int> column_edges;
	mutable int row_number_width = -1;
	mutable float layout_width = -1;
	mutable bool layout_dirty = true;
	// View row -> table row and back (-1: hidden row); not used while the view is neither sorted nor filtered
	// (identity).
	mutable PackedInt32Array view_to_table;
	mutable LocalVector<int32_t> table_to_view;
	mutable bool view_mapped = false;
	mutable bool sort_dirty = false;
	// Rows hidden by a filter (EditorDataTableGrid search), in table rows; empty: none. Inserted rows are shown.
	LocalVector<uint8_t> row_hidden;
	int hidden_count = 0;

	// Selection in table rows. In SELECT_MODE_CELLS the selection is the rectangle of view cells from the
	// anchor to the cursor.
	LocalVector<uint8_t> row_selected;
	int selected_count = 0;
	int cursor_row = -1;
	int cursor_column = -1;
	int anchor_row = -1;
	int anchor_column = -1;
	int hovered_view_row = -1;
	bool selection_touched = false;

	// The open cell editor.
	Control *cell_editor = nullptr;
	int edit_row = -1;
	int edit_column = -1;
	Variant edit_value;
	bool edit_value_set = false;

	// Column resizing by dragging the right edge of a title.
	int resizing_column = -1;
	float resize_from_x = 0;
	int resize_from_width = 0;

	// Shaped text of the drawn cells, key (table row << 32 | column).
	mutable HashMap<uint64_t, Ref<TextLine>> text_cache;

	HScrollBar *h_scroll = nullptr;
	VScrollBar *v_scroll = nullptr;

	// Drag scrolling with a finger (as Tree and ScrollContainer): the press waits until the finger moves past the
	// dead zone (scroll) or lifts (tap on the cell); after a fling the view coasts.
	bool using_native_touch = false;
	Ref<InputEventMouseButton> touch_press;
	Vector2 touch_from_scroll;
	Vector2 touch_speed;
	bool touch_moved = false;
	bool touch_coasting = false;

	// Accessibility elements of the column headers and of the visible rows (by table row) and cells.
	LocalVector<RID> accessibility_headers;
	HashMap<int32_t, AccessibilityRow> accessibility_rows;
	RID accessibility_cursor_element;

	struct ThemeCache {
		Ref<StyleBox> panel_style;
		Ref<StyleBox> focus_style;
		Ref<StyleBox> title_button_style;
		Ref<StyleBox> hovered_style;
		Ref<StyleBox> selected_style;
		Ref<StyleBox> selected_focus_style;
		Ref<StyleBox> cursor_style;
		Ref<StyleBox> cursor_unfocused_style;

		Ref<Font> font;
		int font_size = 0;
		Ref<Font> title_button_font;
		int title_button_font_size = 0;
		Color font_color;
		Color font_selected_color;
		Color font_disabled_color;
		Color title_button_color;
		Color guide_color;

		Ref<Texture2D> checked;
		Ref<Texture2D> unchecked;
		Ref<Texture2D> sort_ascending;
		Ref<Texture2D> sort_descending;

		int h_separation = 0;
		int v_separation = 0;
	} theme_cache;

	void _table_cells_changed(int p_row, int p_column, int p_row_count, int p_column_count);
	void _table_rows_inserted(int p_row, int p_count);
	void _table_rows_removed(int p_row, int p_count);
	void _table_columns_changed();
	void _invalidate_text(int p_row, int p_count);

	void _ensure_sorted() const;
	void _update_scrollbars();
	void _scroll_changed(double p_value);

	Ref<DataTableColumn> _get_field(int p_column) const;
	int _get_row_height() const;
	int _get_title_height() const;
	int _get_row_number_width() const;
	void _queue_layout();
	void _update_layout() const;
	int _get_column_x(int p_column) const;
	int _get_column_at_x(float p_x) const;
	int _get_columns_width() const;
	Rect2 _get_content_rect() const;
	Rect2 _get_view_cell_rect(int p_view_row, int p_column) const;
	int _get_title_column_at(const Point2 &p_pos, bool &r_on_edge) const;
	void _draw_cell(int p_row, int p_column, const Rect2 &p_rect, const Color &p_color);

	bool _is_view_cell_selected(int p_view_row, int p_column) const;
	void _set_row_selected(int p_row, bool p_selected);
	void _set_all_rows_selected(bool p_selected);
	void _emit_selection_changed();
	void _move_cursor_column(int p_column, bool p_extend);
	void _move_cursor(int p_view_row, int p_column, bool p_extend, bool p_toggle);
	void _cycle_sort(int p_column);
	void _write_cell(int p_row, int p_column, const Variant &p_value);
	void _copy_selection() const;
	bool _press_at(const Ref<InputEventMouseButton> &p_button);

	void _free_accessibility_rows();
	void _free_accessibility_elements();
	void _update_accessibility();
	void _accessibility_action_scroll(const Variant &p_data, const Vector2i &p_direction);
	void _accessibility_action_scroll_set(const Variant &p_data);
	void _accessibility_action_focus(const Variant &p_data, int p_row, int p_column);
	void _accessibility_action_scroll_into_view(const Variant &p_data, int p_row, int p_column);
	void _accessibility_action_click(const Variant &p_data, int p_row, int p_column);
	void _accessibility_action_set_value(const Variant &p_data, int p_row, int p_column);
	void _paste();

	Control *_create_default_cell_editor(int p_row, int p_column);
	void _place_cell_editor();
	void _close_cell_editor();
	void _viewport_focus_changed(Control *p_control);
	void _option_selected(int p_index);
	void _editor_popup_closed();
	void _editor_text_changed(const String &p_text);
	void _editor_lines_changed();

protected:
	// The view row and column at a position of the grid (for drops in editor docks).
	bool _get_cell_at(const Point2 &p_pos, int &r_view_row, int &r_column) const;
	// Filter hook (EditorDataTableGrid search): hides the table rows marked in p_hidden (one entry per table row; empty
	// shows all). Hidden rows leave the selection; the view, copy, paste and keys use only the shown rows.
	void _set_rows_hidden(const LocalVector<uint8_t> &p_hidden);
	// Shown rows: the table's rows without the hidden ones.
	int _get_view_row_count() const;
	String _get_cell_text(int p_row, int p_column) const;
	// After rows were inserted, removed or hidden.
	virtual void _rows_changed();
	void _notification(int p_what);
	static void _bind_methods();
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual void input(const Ref<InputEvent> &p_event) override;

	// The editor shown over a cell; null uses the default editor of the column type. The editor reports its
	// value with set_cell_edit_value() (applied on Enter, Tab or when the focus leaves the editor) or with
	// submit_cell_edit() (applied at once).
	virtual Control *_create_cell_editor(int p_row, int p_column);
	// An icon for the type in a column title; null draws the type name.
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const;
	// Per-cell look and tooltip (invalid cells, missing translations, unsaved edits); alpha 0 / empty: default.
	virtual Color _get_cell_background_color(int p_row, int p_column) const;
	virtual Color _get_cell_font_color(int p_row, int p_column) const;
	virtual String _get_cell_tooltip(int p_row, int p_column) const;

	GDVIRTUAL2R(Control *, _create_cell_editor, int, int)
	GDVIRTUAL2RC(Color, _get_cell_background_color, int, int)
	GDVIRTUAL2RC(Color, _get_cell_font_color, int, int)
	GDVIRTUAL2RC(String, _get_cell_tooltip, int, int)

public:
	void set_table(const Ref<DataTable> &p_table);
	Ref<DataTable> get_table() const { return table; }
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }
	void set_select_mode(SelectMode p_mode);
	SelectMode get_select_mode() const { return select_mode; }
	void set_commit_edits(bool p_commit);
	bool is_commit_edits() const { return commit_edits; }
	void set_sortable(bool p_sortable);
	bool is_sortable() const { return sortable; }
	void set_row_numbers_visible(bool p_visible);
	bool is_row_numbers_visible() const { return row_numbers_visible; }
	void set_column_titles_visible(bool p_visible);
	bool is_column_titles_visible() const { return column_titles_visible; }
	void set_column_types_visible(bool p_visible);
	bool is_column_types_visible() const { return column_types_visible; }
	void set_sort_column(int p_column);
	int get_sort_column() const { return sort_column; }
	void set_sort_order(DataTable::SortOrder p_order);
	DataTable::SortOrder get_sort_order() const { return sort_order; }

	void set_column_width(int p_column, int p_width);
	int get_column_width(int p_column) const;
	void set_column_expand(int p_column, bool p_expand);
	bool is_column_expand(int p_column) const;
	void set_column_editable(int p_column, bool p_editable);
	bool is_column_editable(int p_column) const;

	int get_view_row(int p_row) const;
	int get_table_row(int p_view_row) const;

	PackedInt32Array get_selected_rows() const;
	Vector2i get_selected_cell() const { return Vector2i(cursor_column, cursor_row); }
	bool is_row_selected(int p_row) const;
	void select_cell(int p_row, int p_column);
	void select_row(int p_row, bool p_single = true);
	void deselect_all();
	void ensure_cell_visible(int p_row, int p_column);
	Rect2 get_cell_rect(int p_row, int p_column) const;

	bool edit_cell(int p_row, int p_column);
	void submit_cell_edit(const Variant &p_value);
	void cancel_cell_edit();
	bool is_editing() const { return cell_editor != nullptr; }
	void set_cell_edit_value(const Variant &p_value);
	Variant get_cell_edit_value() const { return edit_value; }

	virtual String get_tooltip(const Point2 &p_pos) const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;
	virtual Size2 get_minimum_size() const override;
	virtual RID get_focused_accessibility_element() const override;

	DataTableGrid();
};

VARIANT_ENUM_CAST(DataTableGrid::SelectMode);
