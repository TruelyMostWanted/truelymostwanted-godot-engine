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
#include "scene/gui/data_table_row_ranges.h"
#include "scene/resources/text_line.h"

class ConfirmationDialog;
class HScrollBar;
class LineEdit;
class PopupMenu;
class VScrollBar;

// Draws the cells of a DataTable. Only the visible rows are drawn (fixed row height, scrolling by pixels), so a
// table with 100,000 rows costs the same per frame as one with 100. The view can sort the rows (a permutation;
// the table does not change) and keeps the selection in table rows, so it survives sorting.
class DataTableGrid : public Control {
	GDCLASS(DataTableGrid, Control);

public:
	// What the pinned gutter left of the columns shows.
	enum RowHeaderMode {
		ROW_HEADER_AUTO, // The keys if the table has a key column, else the row numbers.
		ROW_HEADER_NUMBERS,
		ROW_HEADER_KEY, // The cells of DataTable.key_column; the column is not drawn again among the columns.
		ROW_HEADER_NONE,
	};

	enum SelectionKind {
		SELECTION_KIND_ROW,
		SELECTION_KIND_ROWS,
		SELECTION_KIND_CELLS,
		SELECTION_KIND_NONE,
	};

	enum ColumnAction {
		COLUMN_ACTION_RENAME,
		COLUMN_ACTION_RETYPE,
		COLUMN_ACTION_INSERT,
		COLUMN_ACTION_REMOVE,
		COLUMN_ACTION_ROW_HEADER,
	};

	enum ColumnPermission {
		COLUMN_PERMISSION_NONE = 0,
		COLUMN_PERMISSION_RENAME = 1,
		COLUMN_PERMISSION_RETYPE = 2,
		COLUMN_PERMISSION_STRUCTURE = 4,
		COLUMN_PERMISSION_RESIZE = 8,
	};

	static constexpr int SORT_COLUMN_NONE = -1;
	static constexpr int FILTER_ALL_COLUMNS = -1;

private:
	struct ColumnView {
		StringName name;
		int width = 0; // 0: automatic.
		int auto_width = -1; // -1: not measured yet.
		mutable int auto_width_rows = -1; // Rows sampled for auto_width; 0: measured without rows, measured again when rows arrive.
		bool expand = false;
		bool editable = true;
		Ref<DataLayoutColumn> field;
		bool has_enum = false;
		PackedStringArray enum_names;
		Array enum_values;
	};

	// The parts of a column title: type (icon or name), sort arrow and name; empty rects are not drawn.
	struct TitleLayout {
		Rect2 title;
		Rect2 type;
		Rect2 arrow;
		Rect2 name;
		Ref<Texture2D> type_icon;
		String type_name;
		Rect2 suffix;
		String suffix_text;
	};

	struct AccessibilityRow {
		RID element;
		LocalVector<RID> cells; // RID() for columns out of view.
	};

	Ref<DataTable> table;
	bool editable = true;
	SelectionKind select_mode = SELECTION_KIND_ROWS;
	bool commit_edits = true;
	bool sortable = true;
	RowHeaderMode row_header = ROW_HEADER_AUTO;
	bool column_titles_visible = true;
	bool column_types_visible = true;
	int sort_column = SORT_COLUMN_NONE;
	DataTable::SortOrder sort_order = DataTable::SORT_ORDER_ASCENDING;
	BitField<ColumnPermission> column_edit = COLUMN_PERMISSION_RESIZE;
	String filter_text;
	int filter_column = FILTER_ALL_COLUMNS;
	bool filter_case_sensitive = false;
	bool applying_filter = false;
	String absent_text; // Drawn in an absent cell; empty: a dimmed dash.

	mutable LocalVector<ColumnView> column_views;
	// Column edges in content coordinates (prefix sums), see _update_layout().
	mutable LocalVector<int> column_edges;
	// The width of the row header, -1: not measured. widest_row: the table row whose key gives it, -1: the title or
	// no key; WIDEST_ROW_GONE: that key was removed or changed, the header is at most as wide as before.
	static constexpr int WIDEST_ROW_GONE = -2;
	mutable int row_number_width = -1;
	mutable int widest_row = -1;
	mutable int measured_rows = 0; // Rows measured one by one since the last layout, see _update_row_header().
	mutable float layout_width = -1;
	mutable bool layout_dirty = true;
	// View row -> table row and back (-1: hidden row); not used while the view is neither sorted nor filtered
	// (identity).
	mutable PackedInt32Array view_to_table;
	mutable LocalVector<int32_t> table_to_view;
	mutable bool view_mapped = false;
	mutable bool sort_dirty = false;
	// Rows hidden by the filter, in table rows; empty: none. Inserted rows are shown until the filter changes.
	LocalVector<uint8_t> row_hidden;
	int hidden_count = 0;

	// The rows shown: view rows [row_offset, row_offset + row_limit) of the sorted, filtered view; row_limit 0 shows
	// all rows from the offset.
	int row_offset = 0;
	int row_limit = 0;
	int row_number_offset = 0; // Added to the numbers of the rows (a page of a DataTableView, #557).

	// Selection in table rows, as ranges (select all is one range, whatever the table size). In SELECTION_KIND_CELLS
	// the selection is the rectangle of view cells from the anchor to the cursor. row_total: the rows the grid
	// knows (rows inserted and removed shift the selection); row_scratch: reused when a sorted range is selected.
	DataTableRowRanges selected_rows;
	int row_total = 0;
	LocalVector<int32_t> row_scratch;
	// The view rows of the selection a shift step made (anchor to cursor), -1 if the selection was changed another way: the next shift step then
	// only adds and removes the rows between the old and the new cursor instead of selecting the whole range again.
	int extent_first = -1;
	int extent_last = -1;
	static constexpr int EXTEND_STEP_ROWS = 256;
	int cursor_row = -1;
	int cursor_column = -1;
	int anchor_row = -1;
	int anchor_column = -1;
	int hovered_view_row = -1;
	bool selection_touched = false;

	// The open cell editor.
	Control *cell_editor = nullptr;
	int editor_header_width = 0; // The width of the row header when the editor was placed.
	int edit_row = -1;
	int edit_column = -1;
	Variant edit_value;
	bool edit_value_set = false;
	String edit_text; // The typed text while it is no value of the column type (R7: refused with a message).

	// Header editing: the inline name editor, the column menu with its type submenu, and the question before a
	// retype that loses cells.
	LineEdit *title_editor = nullptr;
	int title_edit_column = -1;
	int title_header_width = 0; // The width of the row header when the name editor was placed.
	StringName inserted_column_name;
	PopupMenu *column_menu = nullptr;
	PopupMenu *type_menu = nullptr; // Opened by the type in a title.
	PopupMenu *type_submenu = nullptr; // "Change Type" of the column menu.
	int menu_column = -1;
	ConfirmationDialog *retype_dialog = nullptr;
	ConfirmationDialog *removal_dialog = nullptr;
	int retype_column = -1;
	Variant::Type retype_type = Variant::NIL;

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
		Ref<StyleBox> title_type_chip_style;

		Ref<Font> font;
		int font_size = 0;
		Ref<Font> title_button_font;
		int title_button_font_size = 0;
		Ref<Font> absent_font;
		Color font_color;
		Color font_selected_color;
		Color font_disabled_color;
		Color title_button_color;
		Color title_type_color;
		Color guide_color;
		Color row_stripe_color; // Every second row; transparent: no stripes.
		Color row_header_duplicate_color;
		Color title_invalid_color; // The column title editor while the name is empty or taken.

		Ref<Texture2D> checked;
		Ref<Texture2D> unchecked;
		Ref<Texture2D> sort_ascending;
		Ref<Texture2D> sort_descending;

		int h_separation = 0;
		int v_separation = 0;
		int row_header_max_width = 0;
	} theme_cache;

	void _table_cells_changed(int p_row, int p_column, int p_row_count, int p_column_count);
	void _table_rows_inserted(int p_row, int p_count);
	void _table_rows_removed(int p_row, int p_count);
	void _table_columns_changed();
	void _invalidate_text(int p_row, int p_count);

	void _ensure_sorted() const;
	// The first view row of the page and one past its last row (see row_offset and row_limit).
	int _get_page_first() const;
	int _get_page_end() const;
	bool _is_page() const { return row_offset != 0 || row_limit != 0; }
	void _row_range_changed();
	void _update_scrollbars();
	void _scroll_changed(double p_value);

	Ref<DataLayoutColumn> _get_field(int p_column) const;
	int _get_row_height() const;
	int _get_title_height() const;
	int _get_row_number_width() const;
	bool _measure_row_header(int p_row, int p_count) const;
	void _update_row_header(int p_row, int p_count);
	// The table column the gutter shows (ROW_HEADER_KEY, or AUTO with a key column), or -1 for numbers or nothing.
	int _get_row_header_column() const;
	String _get_row_header_text(int p_row, int p_header_column) const;
	int _skip_header_column(int p_column, int p_direction) const;
	Rect2 _get_key_cell_rect(int p_view_row) const;
	Rect2 _get_corner_rect() const;
	bool _is_duplicate_key(int p_row, int p_header_column) const;
	bool _is_key_cut(int p_row, int p_header_column) const;
	void _queue_layout();
	void _update_layout() const;
	int _get_column_x(int p_column) const;
	int _get_column_at_x(float p_x) const;
	int _get_columns_width() const;
	Rect2 _get_content_rect() const;
	Rect2 _get_view_cell_rect(int p_view_row, int p_column) const;
	int _get_title_column_at(const Point2 &p_pos, bool &r_on_edge) const;
	Rect2 _get_title_rect(int p_column) const;
	TitleLayout _get_title_layout(int p_column) const;
	bool _can_edit_header(ColumnPermission p_edit, int p_column) const;
	PackedInt32Array _get_type_choices(int p_column) const;
	void _fill_type_menu(PopupMenu *p_menu, int p_column) const;
	void _open_type_menu(int p_column, const Point2 &p_position);
	void _open_column_menu(int p_column, const Point2 &p_position);
	void _build_column_menu();
	void _column_menu_id_pressed(int p_id);
	void _type_menu_id_pressed(int p_id);
	void _request_retype(int p_column, Variant::Type p_type);
	void _retype_confirmed();
	void _title_editor_submitted(const String &p_text);
	void _begin_rename_inserted(int p_column, const StringName &p_name);
	void _title_editor_focus_exited();
	void _place_title_editor();
	void _close_title_editor();
	void _apply_filter();
	void _draw_cell(int p_row, int p_column, const Rect2 &p_rect, const Color &p_color);

	bool _is_view_cell_selected(int p_view_row, int p_column) const;
	void _set_row_selected(int p_row, bool p_selected);
	void _select_view_range(int p_first, int p_last);
	void _extend_selection(int p_from, int p_view_row);
	void _clamp_row_range();
	void _removal_confirmed();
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
	void _editor_typed(const String &p_text);
	void _refuse_cell_edit();
	String _describe_refused(const PackedInt32Array &p_columns, const PackedStringArray &p_texts) const;
	void _editor_lines_changed();
	bool _text_to_cell_value(int p_row, int p_column, const String &p_text, Variant &r_value, String *r_message = nullptr) const;

protected:
	// The view row and column at a position of the grid (for drops in editor docks).
	bool _get_cell_at(const Point2 &p_pos, int &r_view_row, int &r_column) const;
	// Hides the table rows marked in p_hidden (one entry per table row; empty shows all). Hidden rows leave the
	// selection; the view, copy, paste and keys use only the shown rows.
	void _set_rows_hidden(const LocalVector<uint8_t> &p_hidden);
	// Shown rows: the table's rows without the hidden ones.
	int _get_view_row_count() const;
	// After rows were inserted, removed or hidden.
	virtual void _rows_changed();
	// True when a subclass hides rows of its own (a folder): _filter_row() is then asked also without filter text.
	// Call refilter() when what it hides changes. C++ only, not exposed to scripts.
	virtual bool _has_row_filter() const { return false; }
	// Called once before _filter_row() is asked for every row of a new filter (sources that search as a whole).
	// C++ only, not exposed to scripts.
	virtual void _begin_filter();
	void _notification(int p_what);
	static void _bind_methods();
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual void input(const Ref<InputEvent> &p_event) override;

	// The editor shown over a cell; null uses the default editor of the column type. The editor reports its
	// value with set_cell_edit_value() (applied on Enter, Tab or when the focus leaves the editor) or with
	// submit_cell_edit() (applied at once).
	virtual Control *_create_cell_editor(int p_row, int p_column);
	// Whether the cell can be edited; false activates it instead (cell_activated), as for a not editable column.
	// C++ only, not exposed to scripts.
	virtual bool _is_cell_editable(int p_row, int p_column) const { return true; }
	// The name drawn in a column title; the default is the column name. A subclass shows readable titles here.
	virtual String _get_column_title(int p_column) const;
	// A second text after the name in a column title, drawn small in title_type_color (a type, a key mark); C++ only.
	virtual String _get_column_title_suffix(int p_column) const { return String(); }
	// Whether the cell is drawn in the absent_font (italic, as the absent text); C++ only.
	virtual bool _is_cell_italic(int p_row, int p_column) const { return false; }
	// An icon for the type in a column title; null draws the type name.
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const;
	// Whether the row matches the filter: the text in a cell of the column (FILTER_ALL_COLUMNS: any cell).
	virtual bool _filter_row(int p_row, const String &p_text, int p_column) const;
	// The Variant types the type menu of a column offers; empty offers every type a column can have.
	virtual PackedInt32Array _get_column_types(int p_column) const;
	// Per-cell look and tooltip (invalid cells, missing translations, unsaved edits); alpha 0 / empty: default.
	virtual Color _get_cell_background_color(int p_row, int p_column) const;
	virtual Color _get_cell_font_color(int p_row, int p_column) const;
	// The same for a column title and a row number; C++ only.
	virtual Color _get_title_background_color(int p_column) const { return Color(0, 0, 0, 0); }
	virtual Color _get_row_number_background_color(int p_row) const { return Color(0, 0, 0, 0); }
	// True when the owner counts the cells that a new column type empties, and asks: the grid sees only a page; C++ only.
	virtual bool _is_retype_checked_by_owner() const { return false; }
	virtual String _get_cell_tooltip(int p_row, int p_column) const;
	// The text drawn in a cell, also the text of a text editor, of the filter, the column width, copy and paste; the default is the value as text (the
	// name of an enum item for an enum column). A subclass shows times or ids in its own format here.
	virtual String _get_cell_text(int p_row, int p_column) const;
	// The value for the text typed in a cell, read in the format of _get_cell_text(); null parses the text by the
	// type of the column.
	virtual Variant _parse_cell_text(int p_row, int p_column, const String &p_text) const;
	// The same with an error: OK: `r_value` is the value, also null. ERR_SKIP (the default): the text is read by _parse_cell_text() and
	// the type of the column. Every other error refuses the text, `r_message` says why. C++ only, not exposed to scripts.
	virtual Error _read_cell_text(int p_row, int p_column, const String &p_text, Variant &r_value, String &r_message) const { return ERR_SKIP; }
	// True when the float cells of the column show in the own format of _get_cell_text() (subtitle times): they are
	// edited as text, not in a SpinBox. The default: a script that overrides _get_cell_text().
	virtual bool _has_own_float_text(int p_column) const;

	GDVIRTUAL2RC(String, _get_cell_text, int, int)
	GDVIRTUAL3RC(Variant, _parse_cell_text, int, int, String)
	GDVIRTUAL2R(Control *, _create_cell_editor, int, int)
	GDVIRTUAL2RC(Color, _get_cell_background_color, int, int)
	GDVIRTUAL2RC(Color, _get_cell_font_color, int, int)
	GDVIRTUAL2RC(String, _get_cell_tooltip, int, int)
	// The value that dropping `p_data` on a cell writes, or null to refuse the drop. The default takes a resource
	// path (a String, or the first String of a PackedStringArray) and checks it against the column's file or
	// resource type hint (see the kinds of DataLayoutColumn).
	virtual Variant _get_drop_value(int p_row, int p_column, const Variant &p_data) const;
	bool _drop_matches_column(int p_column, const String &p_path) const;
	// The first editable column that takes the drop for a new row; only when row_drop_requested is connected.
	bool _get_new_row_drop(const Variant &p_data, int &r_column, Variant &r_value) const;

	GDVIRTUAL3RC(Variant, _get_drop_value, int, int, Variant)
	GDVIRTUAL3RC(bool, _filter_row, int, String, int)
	GDVIRTUAL1RC(PackedInt32Array, _get_column_types, int)

public:
	void set_table(const Ref<DataTable> &p_table);
	Ref<DataTable> get_table() const { return table; }
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }
	void set_select_mode(SelectionKind p_mode);
	SelectionKind get_select_mode() const { return select_mode; }
	void set_commit_edits(bool p_commit);
	bool is_commit_edits() const { return commit_edits; }
	void set_sortable(bool p_sortable);
	bool is_sortable() const { return sortable; }
	void set_row_header(RowHeaderMode p_row_header);
	RowHeaderMode get_row_header() const { return row_header; }
	void set_column_titles_visible(bool p_visible);
	bool is_column_titles_visible() const { return column_titles_visible; }
	void set_column_types_visible(bool p_visible);
	bool is_column_types_visible() const { return column_types_visible; }
	void set_sort_column(int p_column);
	int get_sort_column() const { return sort_column; }
	void set_sort_order(DataTable::SortOrder p_order);
	DataTable::SortOrder get_sort_order() const { return sort_order; }
	void set_column_edit(BitField<ColumnPermission> p_edit);
	BitField<ColumnPermission> get_column_edit() const { return column_edit; }

	// Measures the automatic column widths again, after a subclass changed its titles. C++ only.
	void reset_auto_column_widths();
	// The text drawn in an absent cell (SQLite: NULL); the default is a dimmed dash. C++ only.
	void set_absent_text(const String &p_text);
	String get_absent_text() const { return absent_text; }

	void set_filter_text(const String &p_text);
	String get_filter_text() const { return filter_text; }
	void set_filter_column(int p_column);
	int get_filter_column() const { return filter_column; }
	void set_filter_case_sensitive(bool p_sensitive);
	void refilter(); // Asks _filter_row() for every row again. C++ only.
	bool is_filter_case_sensitive() const { return filter_case_sensitive; }
	void set_filter(const String &p_text, int p_column = FILTER_ALL_COLUMNS);
	int get_shown_row_count() const { return _get_view_row_count(); }
	void set_row_offset(int p_offset);
	int get_row_offset() const { return row_offset; }
	void set_row_limit(int p_limit);
	void set_row_number_offset(int p_offset);
	int get_row_number_offset() const { return row_number_offset; }
	int get_row_limit() const { return row_limit; }
	void set_row_range(int p_offset, int p_limit);

	// Applies a header edit if column_edit allows it and the column is editable (see COLUMN_PERMISSION_*).
	bool apply_column_edit(int p_column, ColumnAction p_action, const Variant &p_value = Variant());
	bool begin_rename_column(int p_column);
	PopupMenu *get_column_menu();
	int get_column_menu_column() const { return menu_column; }

	void set_column_width(int p_column, int p_width);
	int get_column_width(int p_column) const;
	void set_column_expand(int p_column, bool p_expand);
	bool is_column_expand(int p_column) const;
	void set_column_editable(int p_column, bool p_editable);
	bool is_column_editable(int p_column) const;

	int get_view_row(int p_row) const;
	int get_table_row(int p_view_row) const;

	PackedInt32Array get_selected_rows() const;
	int get_selected_row_count() const;
	int get_selected_row_count_on_page() const; // Of the selected rows, those on the shown page. C++ only.
	// Emits rows_removal_requested for the selected rows; with rows on other pages it asks the user first. C++ only.
	void request_rows_removal();
	// A count with the thousands separated for the locale (100,000), cheap enough for every status update. C++ only.
	static String format_count(int p_count);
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
	// Ends an open cell edit as a focus change does: writes the value when the text is one of the column, else cancels.
	void finish_cell_edit();
	bool is_editing() const { return cell_editor != nullptr; }
	int get_edit_column() const { return edit_column; }
	void set_cell_edit_value(const Variant &p_value);
	Variant get_cell_edit_value() const { return edit_value; }

	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;
	virtual String get_tooltip(const Point2 &p_pos) const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;
	virtual Size2 get_minimum_size() const override;
	virtual RID get_focused_accessibility_element() const override;

	DataTableGrid();
};

VARIANT_ENUM_CAST(DataTableGrid::RowHeaderMode);
VARIANT_ENUM_CAST(DataTableGrid::SelectionKind);
VARIANT_ENUM_CAST(DataTableGrid::ColumnAction);
VARIANT_BITFIELD_CAST(DataTableGrid::ColumnPermission);
