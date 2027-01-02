/**************************************************************************/
/*  data_table_grid.cpp                                                   */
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

#include "data_table_grid.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/csv_text.h"
#include "core/io/number_text.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/text_insertion_server.h"
#include "core/string/translation_server.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"

static uint64_t _data_table_grid_text_key(int p_row, int p_column) {
	return (uint64_t(uint32_t(p_row)) << 32) | uint32_t(p_column);
}

// The items of an enum hint ("A,B,C" or "A:1,B:4"): names and values. A String column stores the names.
static bool _data_table_grid_enum_items(const Ref<DataLayoutColumn> &p_field, PackedStringArray &r_names, Array &r_values) {
	if (p_field.is_null() || p_field->to_property_info().hint != PROPERTY_HINT_ENUM) {
		return false;
	}
	const bool text = p_field->get_value_type() == Variant::STRING || p_field->get_value_type() == Variant::STRING_NAME;
	int64_t next = 0;
	for (const String &item : p_field->to_property_info().hint_string.split(",", false)) {
		const int colon = item.rfind_char(':');
		String item_name = item.strip_edges();
		if (colon >= 0 && !text) {
			item_name = item.substr(0, colon).strip_edges();
			next = NumberText::to_int(item.substr(colon + 1).strip_edges());
		}
		r_names.push_back(item_name);
		r_values.push_back(text ? Variant(item_name) : Variant(next));
		next = int64_t(uint64_t(next) + 1); // Wraps instead of overflowing (#721).
	}
	return !r_names.is_empty();
}

// Focuses the editor or its first focusable child.
static bool _data_table_grid_focus_editor(Control *p_control) {
	if (!p_control->is_inside_tree()) {
		return false;
	}
	const Control::FocusMode mode = p_control->get_focus_mode_with_override();
	if (mode == Control::FOCUS_ALL || mode == Control::FOCUS_CLICK) {
		p_control->grab_focus();
		return true;
	}
	for (int i = 0; i < p_control->get_child_count(); i++) {
		Control *child = Object::cast_to<Control>(p_control->get_child(i));
		if (child && child->is_visible() && _data_table_grid_focus_editor(child)) {
			return true;
		}
	}
	return false;
}

// The items of the column menu; menu items of docks use ids from MENU_CUSTOM_FIRST.
enum ColumnMenuItem {
	MENU_SORT_ASCENDING,
	MENU_SORT_DESCENDING,
	MENU_RENAME,
	MENU_CHANGE_TYPE,
	MENU_INSERT_LEFT,
	MENU_INSERT_RIGHT,
	MENU_REMOVE,
	MENU_COPY_NAME,
	MENU_ROW_HEADER,
};

static bool _data_table_grid_is_number(Variant::Type p_type) {
	return p_type == Variant::INT || p_type == Variant::FLOAT;
}

// Table signals.

void DataTableGrid::_table_cells_changed(int p_row, int p_column, int p_row_count, int p_column_count) {
	_invalidate_text(p_row, p_row_count);
	const int header_column = _get_row_header_column();
	if (header_column >= p_column && header_column < p_column + p_column_count) {
		if (widest_row >= p_row && widest_row < p_row + p_row_count) {
			widest_row = WIDEST_ROW_GONE;
		}
		_update_row_header(p_row, p_row_count);
	}
	queue_redraw();
	queue_accessibility_update();
}

void DataTableGrid::_table_rows_inserted(int p_row, int p_count) {
	cancel_cell_edit();
	const int old_count = row_total;
	row_total += p_count;
	selected_rows.insert_rows(p_row, p_count);
	if (!row_hidden.is_empty()) {
		row_hidden.resize(old_count + p_count);
		for (int i = old_count - 1; i >= p_row; i--) {
			row_hidden[i + p_count] = row_hidden[i];
		}
		for (int i = p_row; i < p_row + p_count; i++) {
			row_hidden[i] = 0; // New rows are shown, whatever the filter.
		}
	}
	cursor_row = cursor_row >= p_row ? cursor_row + p_count : cursor_row;
	anchor_row = anchor_row >= p_row ? anchor_row + p_count : anchor_row;
	widest_row = widest_row >= p_row ? widest_row + p_count : widest_row;
	_update_row_header(p_row, p_count);
	_rows_changed();
}

void DataTableGrid::_table_rows_removed(int p_row, int p_count) {
	cancel_cell_edit();
	const int old_count = row_total;
	const int end = MIN(p_row + p_count, old_count);
	const bool selection_changed = selected_rows.remove_rows(p_row, end - p_row) > 0;
	row_total = MAX(0, old_count - (end - p_row));
	if (int(row_hidden.size()) == old_count) {
		for (int i = p_row; i < end; i++) {
			hidden_count -= row_hidden[i];
		}
		for (int i = end; i < old_count; i++) {
			row_hidden[i - (end - p_row)] = row_hidden[i];
		}
		row_hidden.resize(row_total);
	}
	const int rows = row_total;
	auto shift = [&](int &r_row) {
		if (r_row >= end) {
			r_row -= end - p_row;
		} else if (r_row >= p_row) {
			r_row = rows > 0 ? MIN(p_row, rows - 1) : -1;
		}
	};
	shift(cursor_row);
	shift(anchor_row);
	if (widest_row >= end) {
		widest_row -= end - p_row;
	} else if (widest_row >= p_row) {
		widest_row = WIDEST_ROW_GONE;
	}
	_update_row_header(0, 0);
	_rows_changed();
	if (selection_changed) {
		_emit_selection_changed();
	}
}

// Row indices moved: mapping, text, hover, column edges and accessibility rows are stale.
void DataTableGrid::_rows_changed() {
	sort_dirty = true;
	extent_first = -1;
	_clamp_row_range();
	text_cache.clear();
	for (ColumnView &view : column_views) {
		if (view.auto_width_rows == 0) {
			view.auto_width = -1; // Measured without rows: fit the content now.
		}
	}
	hovered_view_row = -1;
	_free_accessibility_rows();
	layout_dirty = true;
	_update_scrollbars();
	queue_redraw();
	queue_accessibility_update();
	if (!applying_filter && !filter_text.is_empty()) {
		emit_signal(SNAME("filter_changed"));
	}
}

void DataTableGrid::_begin_filter() {
}

void DataTableGrid::_table_columns_changed() {
	cancel_cell_edit();
	_close_title_editor();
	LocalVector<ColumnView> old_views(column_views);
	const StringName old_filter_name = filter_column >= 0 && filter_column < int(old_views.size()) ? old_views[filter_column].name : StringName();
	column_views.clear();
	const int columns = table.is_valid() ? table->get_column_count() : 0;
	for (int column = 0; column < columns; column++) {
		ColumnView view;
		view.name = table->get_column_name(column);
		for (const ColumnView &old_view : old_views) {
			if (old_view.name == view.name) {
				view.width = old_view.width;
				view.expand = old_view.expand;
				view.editable = old_view.editable;
				break;
			}
		}
		// Field, enum items and type, read once per column change instead of per cell.
		const Ref<DataLayout> layout = table->get_layout();
		view.field = layout.is_valid() ? layout->get_column(view.name) : Ref<DataLayoutColumn>();
		view.has_enum = _data_table_grid_enum_items(view.field, view.enum_names, view.enum_values);
		column_views.push_back(view);
	}
	if (cursor_column >= columns) {
		cursor_column = columns - 1;
	}
	if (anchor_column >= columns) {
		anchor_column = columns - 1;
	}
	if (cursor_column >= 0) {
		cursor_column = _skip_header_column(cursor_column, 1);
	}
	// A reload can drop rows without rows_removed: the cursor and the anchor stay on rows of the table. Not
	// while a source loads (no rows yet; FileDataTable emits columns_changed again with its rows).
	const int rows = table.is_valid() ? table->get_row_count() : 0;
	if (rows > 0 && cursor_row >= rows) {
		cursor_row = rows - 1;
	}
	if (rows > 0 && anchor_row >= rows) {
		anchor_row = rows - 1;
	}
	if (sort_column >= columns) {
		sort_column = SORT_COLUMN_NONE;
	}
	if (filter_column >= 0) {
		int found = FILTER_ALL_COLUMNS;
		for (int column = 0; column < columns && !old_filter_name.is_empty(); column++) {
			if (column_views[column].name == old_filter_name) {
				found = column;
				break;
			}
		}
		filter_column = found;
	}
	if (table.is_valid() && !row_hidden.is_empty() && int(row_hidden.size()) != table->get_row_count()) {
		row_hidden.clear(); // The table reloaded: the filter applies again below.
		hidden_count = 0;
	}
	sort_dirty = true;
	text_cache.clear();
	_free_accessibility_elements();
	_queue_layout();
	_update_scrollbars();
	queue_redraw();
	queue_accessibility_update();
	if (table.is_valid() && !filter_text.is_empty()) {
		_apply_filter();
		emit_signal(SNAME("filter_changed"));
	}
}

void DataTableGrid::_invalidate_text(int p_row, int p_count) {
	if (text_cache.is_empty()) {
		return;
	}
	LocalVector<uint64_t> stale;
	for (const KeyValue<uint64_t, Ref<TextLine>> &entry : text_cache) {
		const int row = int(entry.key >> 32);
		if (row >= p_row && row < p_row + p_count) {
			stale.push_back(entry.key);
		}
	}
	for (uint64_t key : stale) {
		text_cache.erase(key);
	}
}

// View.

void DataTableGrid::_ensure_sorted() const {
	if (!sort_dirty) {
		return;
	}
	sort_dirty = false;
	view_to_table.clear();
	table_to_view.clear();
	const bool sorted = table.is_valid() && sort_column >= 0 && sort_column < table->get_column_count();
	view_mapped = table.is_valid() && (sorted || hidden_count > 0);
	if (!view_mapped) {
		return;
	}
	const int rows = table->get_row_count();
	if (sorted) {
		view_to_table = table->get_sorted_rows(sort_column, sort_order);
	} else {
		view_to_table.resize(rows);
		int32_t *identity = view_to_table.ptrw();
		for (int row = 0; row < rows; row++) {
			identity[row] = row;
		}
	}
	// Drop the hidden rows, keeping the order of the others.
	int32_t *order = view_to_table.ptrw();
	int shown = 0;
	for (int view_row = 0; view_row < view_to_table.size(); view_row++) {
		const int32_t row = order[view_row];
		if (row >= int(row_hidden.size()) || !row_hidden[row]) {
			order[shown++] = row;
		}
	}
	view_to_table.resize(shown);
	table_to_view.resize(rows);
	for (int32_t &view_row : table_to_view) {
		view_row = -1;
	}
	const int32_t *kept = view_to_table.ptr();
	for (int view_row = 0; view_row < shown; view_row++) {
		table_to_view[kept[view_row]] = view_row;
	}
}

int DataTableGrid::_get_view_row_count() const {
	if (table.is_null()) {
		return 0;
	}
	_ensure_sorted();
	return view_mapped ? int(view_to_table.size()) : table->get_row_count();
}

int DataTableGrid::_get_page_first() const {
	return CLAMP(row_offset, 0, _get_view_row_count());
}

int DataTableGrid::_get_page_end() const {
	const int rows = _get_view_row_count();
	const int first = CLAMP(row_offset, 0, rows);
	return row_limit > 0 ? int(MIN(int64_t(first) + row_limit, int64_t(rows))) : rows;
}

void DataTableGrid::_row_range_changed() {
	cancel_cell_edit();
	hovered_view_row = -1;
	_free_accessibility_rows();
	_queue_layout(); // Other keys in the row header.
	v_scroll->set_value(0);
	_update_scrollbars();
	queue_redraw();
	queue_accessibility_update();
	emit_signal(SNAME("row_range_changed"));
}

// The page stays inside the shown rows when rows are removed or the filter shrinks them (the last page, or the first without rows).
void DataTableGrid::_clamp_row_range() {
	const int rows = row_total - hidden_count; // The shown rows, known without sorting.
	if (row_offset < rows || row_offset == 0) {
		return;
	}
	int offset = MAX(0, rows - 1);
	if (row_limit > 0) {
		offset = offset / row_limit * row_limit;
	}
	row_offset = offset;
	_row_range_changed();
}

void DataTableGrid::set_row_offset(int p_offset) {
	ERR_FAIL_COND(p_offset < 0);
	if (row_offset == p_offset) {
		return;
	}
	row_offset = p_offset;
	_row_range_changed();
}

void DataTableGrid::set_row_limit(int p_limit) {
	ERR_FAIL_COND(p_limit < 0);
	if (row_limit == p_limit) {
		return;
	}
	row_limit = p_limit;
	_row_range_changed();
}

void DataTableGrid::set_row_number_offset(int p_offset) {
	ERR_FAIL_COND(p_offset < 0);
	if (row_number_offset == p_offset) {
		return;
	}
	row_number_offset = p_offset;
	_queue_layout();
	queue_redraw();
}

void DataTableGrid::set_row_range(int p_offset, int p_limit) {
	ERR_FAIL_COND(p_offset < 0 || p_limit < 0);
	if (row_offset == p_offset && row_limit == p_limit) {
		return;
	}
	row_offset = p_offset;
	row_limit = p_limit;
	_row_range_changed();
}

void DataTableGrid::_set_rows_hidden(const LocalVector<uint8_t> &p_hidden) {
	ERR_FAIL_COND(table.is_null());
	ERR_FAIL_COND(!p_hidden.is_empty() && int(p_hidden.size()) != table->get_row_count());
	cancel_cell_edit();
	row_hidden = p_hidden;
	hidden_count = 0;
	for (const uint8_t hidden : row_hidden) {
		hidden_count += hidden;
	}
	// The cursor and the anchor stay on shown rows.
	bool selection_changed = selected_rows.remove_where(row_hidden) > 0;
	auto is_hidden = [&](int p_row) { return p_row >= 0 && p_row < int(row_hidden.size()) && row_hidden[p_row]; };
	if (is_hidden(cursor_row)) {
		cursor_row = -1;
		anchor_row = -1;
		selection_changed = true;
	} else if (is_hidden(anchor_row) || (select_mode == SELECTION_KIND_CELLS && anchor_row != cursor_row)) {
		// A cell rectangle spans view rows, which now are other rows: it shrinks to the cursor cell.
		anchor_row = cursor_row;
		anchor_column = cursor_column;
		selection_changed = true;
	}
	_queue_layout(); // Other keys in the row header.
	_rows_changed();
	if (selection_changed) {
		_emit_selection_changed();
	}
}

// Filter.

bool DataTableGrid::_filter_row(int p_row, const String &p_text, int p_column) const {
	bool matches = false;
	if (GDVIRTUAL_CALL(_filter_row, p_row, p_text, p_column, matches)) {
		return matches;
	}
	const int first = p_column >= 0 ? p_column : 0;
	const int last = p_column >= 0 ? p_column + 1 : int(column_views.size());
	for (int column = first; column < last && column < int(column_views.size()); column++) {
		const String text = _get_cell_text(p_row, column);
		if (filter_case_sensitive ? text.contains(p_text) : text.containsn(p_text)) {
			return true;
		}
	}
	return false;
}

void DataTableGrid::_apply_filter() {
	if (table.is_null()) {
		return;
	}
	applying_filter = true;
	LocalVector<uint8_t> hidden;
	if (!filter_text.is_empty() || _has_row_filter()) {
		_begin_filter();
		const int rows = table->get_row_count();
		hidden.resize_initialized(rows);
		for (int row = 0; row < rows; row++) {
			hidden[row] = _filter_row(row, filter_text, filter_column) ? 0 : 1;
		}
	}
	_set_rows_hidden(hidden);
	applying_filter = false;
}

void DataTableGrid::set_filter(const String &p_text, int p_column) {
	ERR_FAIL_COND(p_column < FILTER_ALL_COLUMNS);
	if (filter_text == p_text && filter_column == p_column) {
		return;
	}
	filter_text = p_text;
	filter_column = p_column;
	_apply_filter();
	emit_signal(SNAME("filter_changed"));
}

void DataTableGrid::refilter() {
	_apply_filter();
	emit_signal(SNAME("filter_changed"));
}

void DataTableGrid::set_filter_text(const String &p_text) {
	set_filter(p_text, filter_column);
}

void DataTableGrid::set_filter_column(int p_column) {
	set_filter(filter_text, p_column);
}

void DataTableGrid::set_filter_case_sensitive(bool p_sensitive) {
	if (filter_case_sensitive == p_sensitive) {
		return;
	}
	filter_case_sensitive = p_sensitive;
	if (!filter_text.is_empty()) {
		_apply_filter();
		emit_signal(SNAME("filter_changed"));
	}
}

int DataTableGrid::get_view_row(int p_row) const {
	ERR_FAIL_COND_V(table.is_null(), -1);
	ERR_FAIL_INDEX_V(p_row, table->get_row_count(), -1);
	_ensure_sorted();
	return view_mapped ? int(table_to_view[p_row]) : p_row;
}

int DataTableGrid::get_table_row(int p_view_row) const {
	ERR_FAIL_COND_V(table.is_null(), -1);
	ERR_FAIL_INDEX_V(p_view_row, _get_view_row_count(), -1);
	return view_mapped ? view_to_table[p_view_row] : p_view_row;
}

Ref<DataLayoutColumn> DataTableGrid::_get_field(int p_column) const {
	return p_column >= 0 && p_column < int(column_views.size()) ? column_views[p_column].field : Ref<DataLayoutColumn>();
}

String DataTableGrid::_get_cell_text(int p_row, int p_column) const {
	String custom;
	if (GDVIRTUAL_CALL(_get_cell_text, p_row, p_column, custom)) {
		return custom;
	}
	if (!table->has_cell(p_row, p_column)) {
		return String();
	}
	const Variant value = table->get_cell(p_row, p_column);
	const ColumnView &view = column_views[p_column];
	if (view.has_enum) {
		const int index = view.enum_values.find(value);
		if (index >= 0) {
			return view.enum_names[index];
		}
	}
	if (value.get_type() == Variant::PACKED_STRING_ARRAY) {
		return String(U" \u00B7 ").join(value.operator PackedStringArray()); // One line in the cell (middle dot between the forms), one per item in tooltip and copy.
	}
	return DataTable::value_to_text(value);
}

static String _data_table_grid_value_lines(const Variant &p_value) {
	return p_value.get_type() == Variant::PACKED_STRING_ARRAY ? String("\n").join(p_value.operator PackedStringArray()) : DataTable::value_to_text(p_value);
}

// Layout.

int DataTableGrid::_get_row_height() const {
	int height = theme_cache.font.is_valid() ? int(Math::ceil(theme_cache.font->get_height(theme_cache.font_size))) : 16;
	if (theme_cache.checked.is_valid()) {
		height = MAX(height, theme_cache.checked->get_height());
	}
	return height + theme_cache.v_separation;
}

int DataTableGrid::_get_title_height() const {
	if (!column_titles_visible || theme_cache.title_button_font.is_null()) {
		return 0;
	}
	const int style_height = theme_cache.title_button_style.is_valid() ? int(theme_cache.title_button_style->get_minimum_size().y) : 0;
	return int(Math::ceil(theme_cache.title_button_font->get_height(theme_cache.title_button_font_size))) + style_height + theme_cache.v_separation;
}

// Widens the row header to the keys of these table rows (row -1: the corner title as drawn, e.g. "Order" for "order").
// False once it has the largest width of the theme.
bool DataTableGrid::_measure_row_header(int p_row, int p_count) const {
	const int max_width = theme_cache.row_header_max_width > 0 ? theme_cache.row_header_max_width : INT32_MAX;
	const int header_column = _get_row_header_column();
	const int end = MIN(p_row + p_count, table->get_row_count());
	for (int row = p_row; row < end && (row_number_width < max_width || widest_row == WIDEST_ROW_GONE); row++) {
		if (row >= 0 && row < int(row_hidden.size()) && row_hidden[row]) {
			continue;
		}
		const String text = row < 0 ? _get_column_title(header_column) : _get_row_header_text(row, header_column);
		const float text_width = theme_cache.title_button_font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.title_button_font_size).x;
		const int width = MIN(int(Math::ceil(text_width)) + theme_cache.h_separation * 2, max_width);
		if (width >= row_number_width) {
			row_number_width = width;
			widest_row = row;
		}
	}
	return row_number_width < max_width;
}

// After rows were added or removed or keys changed: while all rows are shown, only the given ones are measured. A page,
// row numbers and a change of many rows (in one or in several steps) wait for the next layout, which measures once.
void DataTableGrid::_update_row_header(int p_row, int p_count) {
	layout_dirty = true;
	if (row_number_width <= 0 || measured_rows + p_count > table->get_row_count() / 8 || _is_page() || _get_row_header_column() == -1) {
		row_number_width = -1;
		return;
	}
	measured_rows += p_count;
	_measure_row_header(p_row, p_count);
}

int DataTableGrid::_get_row_number_width() const {
	if (row_number_width >= 0 && widest_row != WIDEST_ROW_GONE) {
		return row_number_width;
	}
	// Without its widest key the header only gets narrower: the first key as wide as before ends the search.
	const int old_width = row_number_width >= 0 ? row_number_width : INT32_MAX;
	row_number_width = 0;
	widest_row = -1;
	if (row_header == ROW_HEADER_NONE || table.is_null() || theme_cache.font.is_null()) {
		return row_number_width;
	}
	if (_get_row_header_column() == -1) {
		const String widest = String("0").repeat(itos(MAX(1, table->get_row_count() + row_number_offset)).length());
		row_number_width = int(Math::ceil(theme_cache.font->get_string_size(widest, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size).x)) + theme_cache.h_separation * 2;
		return row_number_width;
	}
	bool can_widen = _measure_row_header(-1, 1);
	const int page_end = _get_page_end();
	for (int view_row = _get_page_first(); view_row < page_end && can_widen && row_number_width < old_width; view_row++) {
		can_widen = _measure_row_header(get_table_row(view_row), 1);
	}
	return row_number_width;
}

int DataTableGrid::_get_row_header_column() const {
	if (table.is_null() || (row_header != ROW_HEADER_AUTO && row_header != ROW_HEADER_KEY)) {
		return -1;
	}
	const StringName key = table->get_key_column();
	return key == StringName() ? -1 : table->find_column(key);
}

String DataTableGrid::_get_row_header_text(int p_row, int p_header_column) const {
	return p_row >= 0 && table->has_cell(p_row, p_header_column) ? DataTable::value_to_text(table->get_cell(p_row, p_header_column)) : String();
}

// A column step that never lands on the hidden key column (its width is 0): in `p_direction`, else the other way.
int DataTableGrid::_skip_header_column(int p_column, int p_direction) const {
	const int header_column = _get_row_header_column();
	const int columns = column_views.size();
	if (header_column == -1 || p_column != header_column || columns < 2) {
		return p_column;
	}
	const int step = p_direction < 0 ? -1 : 1;
	if (p_column + step >= 0 && p_column + step < columns) {
		return p_column + step;
	}
	return p_column - step;
}

// The key of a row in the pinned gutter.
Rect2 DataTableGrid::_get_key_cell_rect(int p_view_row) const {
	const Rect2 content = _get_content_rect();
	const int row_height = _get_row_height();
	return Rect2(content.position.x, content.position.y + _get_title_height() + (p_view_row - _get_page_first()) * row_height - v_scroll->get_value(), _get_row_number_width(), row_height);
}

Rect2 DataTableGrid::_get_corner_rect() const {
	const Rect2 content = _get_content_rect();
	return Rect2(content.position, Size2(_get_row_number_width(), _get_title_height()));
}

// A key that an earlier row has too; the table keeps both rows.
bool DataTableGrid::_is_duplicate_key(int p_row, int p_header_column) const {
	if (p_header_column < 0 || p_row < 0 || !table->has_cell(p_row, p_header_column)) {
		return false;
	}
	const int first = table->find_row(table->get_cell(p_row, p_header_column));
	return first != -1 && first != p_row;
}

bool DataTableGrid::_is_key_cut(int p_row, int p_header_column) const {
	const Ref<Font> &font = theme_cache.title_button_font;
	if (font.is_null()) {
		return false;
	}
	return font->get_string_size(_get_row_header_text(p_row, p_header_column), HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.title_button_font_size).x > _get_row_number_width() - theme_cache.h_separation * 2;
}

Rect2 DataTableGrid::_get_content_rect() const {
	Rect2 rect(Point2(), get_size());
	if (theme_cache.panel_style.is_valid()) {
		rect.position = theme_cache.panel_style->get_offset();
		rect.size -= theme_cache.panel_style->get_minimum_size();
	}
	if (v_scroll->is_visible()) {
		rect.size.x -= v_scroll->get_combined_minimum_size().x;
	}
	if (h_scroll->is_visible()) {
		rect.size.y -= h_scroll->get_combined_minimum_size().y;
	}
	return rect;
}

int DataTableGrid::get_column_width(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), 0);
	if (p_column == _get_row_header_column()) {
		return 0; // The key column is the row header, not a column of the grid.
	}
	ColumnView &view = column_views[p_column];
	if (view.width > 0) {
		return view.width;
	}
	if (view.auto_width < 0) {
		// Title and the first rows, within limits, so a long text does not take the whole width.
		const float scale = get_theme_default_base_scale();
		float width = 48 * scale;
		if (theme_cache.title_button_font.is_valid()) {
			String title = _get_column_title(p_column) + " " + _get_column_title_suffix(p_column);
			if (column_types_visible) {
				title += "  " + Variant::get_type_name(table->get_column_type(p_column));
			}
			width = MAX(width, theme_cache.title_button_font->get_string_size(title, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.title_button_font_size).x + 24 * scale);
		}
		if (theme_cache.font.is_valid()) {
			const int sample = MIN(_get_view_row_count(), 50);
			for (int view_row = 0; view_row < sample; view_row++) {
				const String text = _get_cell_text(get_table_row(view_row), p_column);
				width = MAX(width, theme_cache.font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size).x);
			}
		}
		view.auto_width = int(Math::ceil(MIN(width, 320 * scale))) + theme_cache.h_separation * 2;
	}
	return view.auto_width;
}

int DataTableGrid::_get_columns_width() const {
	int width = 0;
	for (uint32_t column = 0; column < column_views.size(); column++) {
		width += get_column_width(column);
	}
	return width;
}

// The column edges and the row header are stale; a column width alone sets only layout_dirty.
void DataTableGrid::_queue_layout() {
	layout_dirty = true;
	row_number_width = -1;
}

// Prefix sums of the column widths in content coordinates before scrolling, after the row numbers; expanding
// columns share the free width. Rebuilt only when the widths or the content width changed.
void DataTableGrid::_update_layout() const {
	const float width = _get_content_rect().size.x;
	if (!layout_dirty && width == layout_width && column_edges.size() == column_views.size() + 1) {
		return;
	}
	layout_dirty = false;
	measured_rows = 0;
	layout_width = width;
	const int numbers = _get_row_number_width();
	const int columns = column_views.size();
	const int header_column = _get_row_header_column();
	int fixed = 0;
	int expanding = 0;
	for (int column = 0; column < columns; column++) {
		if (column == header_column) {
			continue;
		}
		fixed += get_column_width(column);
		expanding += column_views[column].expand ? 1 : 0;
	}
	const int free_width = int(width) - numbers - fixed;
	column_edges.resize(columns + 1);
	int x = numbers;
	column_edges[0] = x;
	for (int column = 0; column < columns; column++) {
		if (column == header_column) {
			column_edges[column + 1] = x;
			continue;
		}
		x += get_column_width(column);
		if (free_width > 0 && column_views[column].expand) {
			x += free_width / expanding;
		}
		column_edges[column + 1] = x;
	}
}

int DataTableGrid::_get_column_x(int p_column) const {
	_update_layout();
	return column_edges[p_column];
}

// The column under content x `p_x` (scrolling included), by binary search; -1 past the last column.
int DataTableGrid::_get_column_at_x(float p_x) const {
	_update_layout();
	int low = 0;
	int high = column_views.size();
	while (low < high) {
		const int middle = (low + high) / 2;
		if (float(column_edges[middle + 1]) > p_x) {
			high = middle;
		} else {
			low = middle + 1;
		}
	}
	return low < int(column_views.size()) ? low : -1;
}

Rect2 DataTableGrid::_get_view_cell_rect(int p_view_row, int p_column) const {
	const Rect2 content = _get_content_rect();
	const int x = _get_column_x(p_column);
	const int width = _get_column_x(p_column + 1) - x;
	const int row_height = _get_row_height();
	return Rect2(content.position.x + x - h_scroll->get_value(), content.position.y + _get_title_height() + (p_view_row - _get_page_first()) * row_height - v_scroll->get_value(), width, row_height);
}

Rect2 DataTableGrid::get_cell_rect(int p_row, int p_column) const {
	ERR_FAIL_COND_V(table.is_null(), Rect2());
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), Rect2());
	return _get_view_cell_rect(get_view_row(p_row), p_column);
}

bool DataTableGrid::_get_cell_at(const Point2 &p_pos, int &r_view_row, int &r_column) const {
	if (table.is_null()) {
		return false;
	}
	const Rect2 content = _get_content_rect();
	const float y = p_pos.y - content.position.y - _get_title_height();
	if (y < 0 || !content.has_point(p_pos)) {
		return false;
	}
	const int first = _get_page_first();
	r_view_row = first + int((y + v_scroll->get_value()) / _get_row_height());
	if (r_view_row >= _get_page_end()) {
		return false;
	}
	r_column = -1; // The row number.
	const float x = p_pos.x - content.position.x;
	if (x < _get_row_number_width()) {
		return true;
	}
	r_column = _get_column_at_x(x + h_scroll->get_value());
	return r_column >= 0;
}

int DataTableGrid::_get_title_column_at(const Point2 &p_pos, bool &r_on_edge) const {
	r_on_edge = false;
	const Rect2 content = _get_content_rect();
	if (table.is_null() || p_pos.y < content.position.y || p_pos.y >= content.position.y + _get_title_height()) {
		return -1;
	}
	const float x = p_pos.x - content.position.x;
	if (x < _get_row_number_width()) {
		return -1;
	}
	const float edge = 4 * get_theme_default_base_scale();
	const int column = _get_column_at_x(x + h_scroll->get_value() - edge);
	if (column >= 0) {
		r_on_edge = x > _get_column_x(column + 1) - h_scroll->get_value() - edge;
	}
	return column;
}

Rect2 DataTableGrid::_get_title_rect(int p_column) const {
	const Rect2 content = _get_content_rect();
	const int left = _get_column_x(p_column);
	return Rect2(content.position.x + left - h_scroll->get_value(), content.position.y, _get_column_x(p_column + 1) - left, _get_title_height());
}

DataTableGrid::TitleLayout DataTableGrid::_get_title_layout(int p_column) const {
	TitleLayout layout;
	layout.title = _get_title_rect(p_column);
	const Rect2 &title = layout.title;
	const Ref<Font> &font = theme_cache.title_button_font;
	float x = title.position.x + theme_cache.h_separation;
	float right = title.get_end().x - theme_cache.h_separation;
	if (p_column == sort_column) {
		const Ref<Texture2D> &arrow = sort_order == DataTable::SORT_ORDER_ASCENDING ? theme_cache.sort_ascending : theme_cache.sort_descending;
		if (arrow.is_valid()) {
			right -= arrow->get_width();
			layout.arrow = Rect2(Point2(right, title.position.y + (title.size.y - arrow->get_height()) / 2), arrow->get_size());
			right -= theme_cache.h_separation;
		}
	}
	if (column_types_visible) {
		layout.type_icon = _get_column_type_icon(p_column);
		if (layout.type_icon.is_valid()) {
			layout.type = Rect2(Point2(x, title.position.y + (title.size.y - layout.type_icon->get_height()) / 2), layout.type_icon->get_size());
			x += layout.type_icon->get_width() + theme_cache.h_separation;
		} else {
			layout.type_name = Variant::get_type_name(table->get_column_type(p_column));
			const float type_width = font->get_string_size(layout.type_name, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.title_button_font_size).x;
			if (right - type_width > x) {
				layout.type = Rect2(right - type_width, title.position.y, type_width, title.size.y);
				right -= type_width + theme_cache.h_separation;
			}
		}
	}
	layout.suffix_text = _get_column_title_suffix(p_column);
	float name_width = MAX(0, right - x);
	if (!layout.suffix_text.is_empty()) {
		// The name keeps its width; the suffix follows it and is cut by the column's edge.
		const float full = font->get_string_size(_get_column_title(p_column), HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.title_button_font_size).x;
		name_width = MIN(name_width, full);
		const float suffix_x = x + name_width + theme_cache.h_separation;
		layout.suffix = Rect2(suffix_x, title.position.y, MAX(0, right - suffix_x), title.size.y);
	}
	layout.name = Rect2(x, title.position.y, name_width, title.size.y);
	return layout;
}

void DataTableGrid::_update_scrollbars() {
	if (table.is_null()) {
		v_scroll->hide();
		h_scroll->hide();
		return;
	}
	Rect2 area(Point2(), get_size());
	if (theme_cache.panel_style.is_valid()) {
		area.position = theme_cache.panel_style->get_offset();
		area.size -= theme_cache.panel_style->get_minimum_size();
	}
	const Size2 v_size = v_scroll->get_combined_minimum_size();
	const Size2 h_size = h_scroll->get_combined_minimum_size();
	const float rows_height = float(_get_page_end() - _get_page_first()) * _get_row_height();
	const float title_height = _get_title_height();
	const float width = _get_row_number_width() + _get_columns_width();
	bool need_v = rows_height > area.size.y - title_height;
	const bool need_h = width > area.size.x - (need_v ? v_size.x : 0);
	if (need_h && !need_v) {
		need_v = rows_height > area.size.y - title_height - h_size.y;
	}
	v_scroll->set_visible(need_v);
	const bool h_changed = h_scroll->is_visible() != need_h;
	h_scroll->set_visible(need_h);
	if (h_changed) {
		update_minimum_size();
	}
	const Size2 view(area.size.x - (need_v ? v_size.x : 0), area.size.y - (need_h ? h_size.y : 0));
	v_scroll->set_position(Point2(area.position.x + view.x, area.position.y));
	v_scroll->set_size(Size2(v_size.x, view.y));
	v_scroll->set_max(rows_height);
	v_scroll->set_page(MAX(0.0f, view.y - title_height));
	v_scroll->set_step(0);
	h_scroll->set_position(Point2(area.position.x, area.position.y + view.y));
	h_scroll->set_size(Size2(view.x, h_size.y));
	h_scroll->set_max(width);
	h_scroll->set_page(view.x);
	h_scroll->set_step(0);
	if (!need_v) {
		v_scroll->set_value(0);
	}
	if (!need_h) {
		h_scroll->set_value(0);
	}
}

void DataTableGrid::_scroll_changed(double p_value) {
	if (title_editor) {
		title_editor->set_position(_get_title_rect(title_edit_column).position);
	}
	hovered_view_row = -1;
	_place_cell_editor();
	queue_redraw();
	queue_accessibility_update();
}

void DataTableGrid::ensure_cell_visible(int p_row, int p_column) {
	ERR_FAIL_COND(table.is_null());
	_update_scrollbars();
	const int view_row = get_view_row(p_row);
	if (view_row < 0) {
		return; // Invalid (error above) or hidden by the filter.
	}
	const Rect2 content = _get_content_rect();
	const float row_height = _get_row_height();
	if ((view_row < _get_page_first() || view_row >= _get_page_end()) && row_limit > 0) {
		set_row_offset(view_row / row_limit * row_limit); // The page of the row.
	}
	if (view_row < _get_page_first() || view_row >= _get_page_end()) {
		return;
	}
	const float top = (view_row - _get_page_first()) * row_height;
	const float page = content.size.y - _get_title_height();
	if (top < v_scroll->get_value()) {
		v_scroll->set_value(top);
	} else if (top + row_height > v_scroll->get_value() + page) {
		v_scroll->set_value(top + row_height - page);
	}
	if (p_column < 0 || p_column >= int(column_views.size())) {
		return;
	}
	if (p_column == _get_row_header_column()) {
		return; // In the pinned gutter.
	}
	const float left = _get_column_x(p_column) - _get_row_number_width();
	const float right = _get_column_x(p_column + 1);
	if (left < h_scroll->get_value()) {
		h_scroll->set_value(left);
	} else if (right > h_scroll->get_value() + content.size.x) {
		h_scroll->set_value(right - content.size.x);
	}
}

// Drawing.

void DataTableGrid::_draw_cell(int p_row, int p_column, const Rect2 &p_rect, const Color &p_color) {
	const float margin = theme_cache.h_separation;
	const Color background = _get_cell_background_color(p_row, p_column);
	if (background.a > 0) {
		draw_rect(p_rect, background);
	}
	const Color custom_color = _get_cell_font_color(p_row, p_column);
	const Color color = custom_color.a > 0 ? custom_color : p_color;
	if (!table->has_cell(p_row, p_column)) {
		// Absent: a dimmed dash, so an absent cell differs from an empty text.
		const String dash = absent_text.is_empty() ? String::chr(0x2013) : absent_text;
		const Ref<Font> &absent_font = theme_cache.absent_font.is_valid() ? theme_cache.absent_font : theme_cache.font;
		const float baseline = p_rect.position.y + (p_rect.size.y - absent_font->get_height(theme_cache.font_size)) / 2 + absent_font->get_ascent(theme_cache.font_size);
		draw_string(absent_font, Point2(p_rect.position.x + margin, baseline), dash, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size, theme_cache.font_disabled_color);
		return;
	}
	const Variant::Type type = table->get_column_type(p_column);
	const Variant value = table->get_cell(p_row, p_column);
	Rect2 text_rect = p_rect.grow_individual(-margin, 0, -margin, 0);
	if (value.get_type() == Variant::BOOL) {
		const Ref<Texture2D> &icon = value.operator bool() ? theme_cache.checked : theme_cache.unchecked;
		if (icon.is_valid()) {
			draw_texture(icon, Point2(text_rect.position.x, p_rect.position.y + (p_rect.size.y - icon->get_height()) / 2));
		}
		return;
	}
	if (value.get_type() == Variant::COLOR) {
		const float swatch = p_rect.size.y - theme_cache.v_separation;
		draw_rect(Rect2(text_rect.position.x, p_rect.position.y + theme_cache.v_separation / 2.0, swatch * 1.5, swatch), value.operator Color());
		text_rect = text_rect.grow_individual(-(swatch * 1.5 + margin), 0, 0, 0);
	}
	if (text_rect.size.x <= 0) {
		return;
	}
	const uint64_t key = _data_table_grid_text_key(p_row, p_column);
	Ref<TextLine> *cached = text_cache.getptr(key);
	Ref<TextLine> line;
	if (cached) {
		line = *cached;
	} else {
		line.instantiate();
		line->add_string(_get_cell_text(p_row, p_column), _is_cell_italic(p_row, p_column) && theme_cache.absent_font.is_valid() ? theme_cache.absent_font : theme_cache.font, theme_cache.font_size);
		line->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		line->set_horizontal_alignment(_data_table_grid_is_number(type) || _data_table_grid_is_number(value.get_type()) ? HORIZONTAL_ALIGNMENT_RIGHT : HORIZONTAL_ALIGNMENT_LEFT);
		text_cache.insert(key, line);
	}
	line->set_width(text_rect.size.x);
	line->draw(get_canvas_item(), Point2(text_rect.position.x, p_rect.position.y + (p_rect.size.y - line->get_size().y) / 2), color);
}

void DataTableGrid::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_queue_layout();
			text_cache.clear();
			for (ColumnView &view : column_views) {
				view.auto_width = -1;
			}
			_update_scrollbars();
			update_minimum_size();
			queue_redraw();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_queue_layout(); // Another title in the corner.
		} break;

		case NOTIFICATION_RESIZED: {
			_update_scrollbars();
			_place_cell_editor();
			queue_redraw();
		} break;

		case NOTIFICATION_ACCESSIBILITY_INVALIDATE: {
			// The elements are gone with the grid's element.
			accessibility_headers.clear();
			accessibility_rows.clear();
			accessibility_cursor_element = RID();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			// The focus connection belongs to this viewport.
			cancel_cell_edit();
			_close_title_editor();
			touch_press.unref();
			touch_coasting = false;
			resizing_column = -1;
		} break;

		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			_update_accessibility();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!touch_coasting) {
				set_process_internal(false);
				break;
			}
			const float delta = get_process_delta_time();
			const Vector2 before(h_scroll->get_value(), v_scroll->get_value());
			h_scroll->set_value(before.x + touch_speed.x * delta);
			v_scroll->set_value(before.y + touch_speed.y * delta);
			const float speed = touch_speed.length() - 1000 * delta;
			const bool stopped = Vector2(h_scroll->get_value(), v_scroll->get_value()) == before;
			if (speed <= 0 || stopped) {
				touch_coasting = false;
				touch_speed = Vector2();
				set_process_internal(false);
			} else {
				touch_speed = touch_speed.normalized() * speed;
			}
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible()) {
				touch_press.unref();
				touch_coasting = false;
				set_process_internal(false);
			}
		} break;

		case NOTIFICATION_MOUSE_EXIT: {
			if (hovered_view_row != -1) {
				hovered_view_row = -1;
				queue_redraw();
			}
		} break;

		case NOTIFICATION_FOCUS_ENTER:
		case NOTIFICATION_FOCUS_EXIT: {
			queue_redraw();
		} break;

		case NOTIFICATION_DRAW: {
			if (theme_cache.panel_style.is_valid()) {
				draw_style_box(theme_cache.panel_style, Rect2(Point2(), get_size()));
			}
			if (table.is_null() || theme_cache.font.is_null()) {
				break;
			}
			_update_scrollbars();
			const Rect2 content = _get_content_rect();
			const int page_first = _get_page_first();
			const int page_rows = _get_page_end() - page_first;
			const int columns = column_views.size();
			const int row_height = _get_row_height();
			const int title_height = _get_title_height();
			const int number_width = _get_row_number_width();
			if (cell_editor && number_width != editor_header_width) {
				_place_cell_editor(); // The row header got wider or narrower, the cell moved.
			}
			if (title_editor && number_width != title_header_width) {
				_place_title_editor();
			}
			const float scroll_x = h_scroll->get_value();
			const float scroll_y = v_scroll->get_value();
			const bool focused = has_focus(true);
			const int first_row = page_first + CLAMP(int(scroll_y / row_height), 0, page_rows);
			const int last_row = page_first + CLAMP(int((scroll_y + content.size.y - title_height) / row_height) + 1, first_row - page_first, page_rows);

			// Column edges on screen and the visible column range.
			LocalVector<float> edges;
			edges.resize(columns + 1);
			for (int column = 0; column <= columns; column++) {
				edges[column] = content.position.x + _get_column_x(column) - scroll_x;
			}
			int first_column = 0;
			while (first_column < columns && edges[first_column + 1] <= content.position.x + number_width) {
				first_column++;
			}
			int last_column = first_column;
			while (last_column < columns && edges[last_column] < content.get_end().x) {
				last_column++;
			}

			for (int view_row = first_row; view_row < last_row; view_row++) {
				const int row = get_table_row(view_row);
				const float y = content.position.y + title_height + (view_row - page_first) * row_height - scroll_y;
				const Rect2 row_rect(content.position.x, y, content.size.x, row_height);
				const bool row_selected_now = select_mode != SELECTION_KIND_CELLS && is_row_selected(row);
				if (row_selected_now) {
					draw_style_box(focused ? theme_cache.selected_focus_style : theme_cache.selected_style, row_rect);
				} else if (view_row == hovered_view_row && theme_cache.hovered_style.is_valid()) {
					draw_style_box(theme_cache.hovered_style, row_rect);
				} else if (view_row % 2 == 1 && theme_cache.row_stripe_color.a > 0) {
					draw_rect(row_rect, theme_cache.row_stripe_color); // Every second row (`tables-dock-view.png`).
				}
				for (int column = first_column; column < last_column; column++) {
					const Rect2 cell(edges[column], y, edges[column + 1] - edges[column], row_height);
					if (cell.size.x <= 0) {
						continue; // The key column shown in the row header.
					}
					const bool cell_selected = row_selected_now || (select_mode == SELECTION_KIND_CELLS && _is_view_cell_selected(view_row, column));
					if (cell_selected && !row_selected_now) {
						draw_style_box(focused ? theme_cache.selected_focus_style : theme_cache.selected_style, cell);
					}
					if (row == edit_row && column == edit_column) {
						continue;
					}
					_draw_cell(row, column, cell, cell_selected ? theme_cache.font_selected_color : theme_cache.font_color);
					if (row == cursor_row && column == cursor_column) {
						draw_style_box(focused ? theme_cache.cursor_style : theme_cache.cursor_unfocused_style, cell);
					}
				}
				draw_line(Point2(content.position.x, y + row_height), Point2(content.get_end().x, y + row_height), theme_cache.guide_color);
			}
			const float rows_bottom = MIN(content.get_end().y, content.position.y + title_height + page_rows * row_height - scroll_y);
			for (int column = first_column; column < last_column; column++) {
				draw_line(Point2(edges[column + 1], content.position.y), Point2(edges[column + 1], rows_bottom), theme_cache.guide_color);
			}

			// Row numbers stay at the left edge.
			if (number_width > 0) {
				const Rect2 gutter(content.position.x, content.position.y, number_width, content.size.y);
				if (theme_cache.title_button_style.is_valid()) {
					draw_style_box(theme_cache.title_button_style, gutter);
				}
				const int header_column = _get_row_header_column();
				for (int view_row = first_row; view_row < last_row; view_row++) {
					const float y = content.position.y + title_height + (view_row - page_first) * row_height - scroll_y;
					if (header_column == -1) {
						const Color number_background = _get_row_number_background_color(get_table_row(view_row));
						if (number_background.a > 0) {
							draw_rect(Rect2(gutter.position.x, y, gutter.size.x, row_height), number_background);
						}
						const float baseline = y + (row_height - theme_cache.font->get_height(theme_cache.font_size)) / 2 + theme_cache.font->get_ascent(theme_cache.font_size);
						draw_string(theme_cache.font, Point2(gutter.position.x, baseline), itos(get_table_row(view_row) + 1 + row_number_offset), HORIZONTAL_ALIGNMENT_RIGHT, number_width - theme_cache.h_separation, theme_cache.font_size, theme_cache.font_disabled_color);
						continue;
					}
					// Keys in title style; a long key is cut (the tooltip shows it whole).
					const Ref<Font> &key_font = theme_cache.title_button_font;
					const int key_size = theme_cache.title_button_font_size;
					const float baseline = y + (row_height - key_font->get_height(key_size)) / 2 + key_font->get_ascent(key_size);
					key_font->draw_string(get_canvas_item(), Point2(gutter.position.x + theme_cache.h_separation, baseline), _get_row_header_text(get_table_row(view_row), header_column), HORIZONTAL_ALIGNMENT_LEFT, number_width - theme_cache.h_separation * 2, key_size, _is_duplicate_key(get_table_row(view_row), header_column) ? theme_cache.row_header_duplicate_color : theme_cache.title_button_color, TextServer::JUSTIFICATION_NONE, TextServer::DIRECTION_AUTO, TextServer::ORIENTATION_HORIZONTAL);
					draw_line(Point2(gutter.position.x, y + row_height), Point2(gutter.get_end().x, y + row_height), theme_cache.guide_color);
				}
			}

			// Column titles: name, type (icon or name) and sort arrow.
			if (title_height > 0) {
				const Ref<Font> &title_font = theme_cache.title_button_font;
				const int title_size = theme_cache.title_button_font_size;
				const float baseline = content.position.y + (title_height - title_font->get_height(title_size)) / 2 + title_font->get_ascent(title_size);
				for (int column = first_column; column < last_column; column++) {
					const TitleLayout layout = _get_title_layout(column);
					if (theme_cache.title_button_style.is_valid()) {
						draw_style_box(theme_cache.title_button_style, layout.title);
					}
					const Color title_background = _get_title_background_color(column);
					if (title_background.a > 0) {
						draw_rect(layout.title, title_background);
					}
					if (layout.arrow.has_area()) {
						draw_texture((sort_order == DataTable::SORT_ORDER_ASCENDING ? theme_cache.sort_ascending : theme_cache.sort_descending), layout.arrow.position, theme_cache.title_button_color);
					}
					if (layout.type.has_area()) {
						if (theme_cache.title_type_chip_style.is_valid() && _can_edit_header(COLUMN_PERMISSION_RETYPE, column)) {
							draw_style_box(theme_cache.title_type_chip_style, layout.type.grow(2));
						}
						if (layout.type_icon.is_valid()) {
							draw_texture(layout.type_icon, layout.type.position);
						} else {
							draw_string(title_font, Point2(layout.type.position.x, baseline), layout.type_name, HORIZONTAL_ALIGNMENT_LEFT, -1, title_size, theme_cache.title_type_color);
						}
					}
					if (layout.name.has_area()) {
						draw_string(title_font, Point2(layout.name.position.x, baseline), _get_column_title(column), HORIZONTAL_ALIGNMENT_LEFT, layout.name.size.x, title_size, theme_cache.title_button_color);
					}
					if (layout.suffix.has_area()) {
						const int suffix_size = MAX(1, title_size - 2);
						const float suffix_baseline = baseline + (title_font->get_ascent(suffix_size) - title_font->get_ascent(title_size)) / 2.0;
						draw_string(title_font, Point2(layout.suffix.position.x, suffix_baseline), layout.suffix_text, HORIZONTAL_ALIGNMENT_LEFT, layout.suffix.size.x, suffix_size, theme_cache.title_type_color);
					}
				}
				if (number_width > 0 && theme_cache.title_button_style.is_valid()) {
					draw_style_box(theme_cache.title_button_style, Rect2(content.position, Size2(number_width, title_height)));
				}
				// Corner: the name of the key column.
				const int header_column = _get_row_header_column();
				if (number_width > 0 && header_column != -1) {
					draw_string(title_font, Point2(content.position.x + theme_cache.h_separation, baseline), _get_column_title(header_column), HORIZONTAL_ALIGNMENT_LEFT, number_width - theme_cache.h_separation * 2, title_size, theme_cache.title_button_color);
				}
			}

			if (page_rows == 0 && hidden_count > 0) {
				const String message = RTR("No rows match");
				const Size2 message_size = theme_cache.font->get_string_size(message, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size);
				draw_string(theme_cache.font, Point2((content.size.x - message_size.x) / 2, content.position.y + title_height + (content.size.y - title_height + theme_cache.font->get_ascent(theme_cache.font_size)) / 2), message, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size, theme_cache.font_disabled_color);
			}

			if (focused && theme_cache.focus_style.is_valid()) {
				draw_style_box(theme_cache.focus_style, Rect2(Point2(), get_size()));
			}

			// Keep only the shaped text of the drawn cells (and some around them for scrolling).
			const int drawn = (last_row - first_row) * MAX(1, last_column - first_column);
			if (int(text_cache.size()) > drawn * 3 + 64) {
				LocalVector<uint64_t> stale;
				for (const KeyValue<uint64_t, Ref<TextLine>> &entry : text_cache) {
					const int row = int(entry.key >> 32);
					const int view_row = get_view_row(row);
					if (view_row < first_row || view_row >= last_row) {
						stale.push_back(entry.key);
					}
				}
				for (uint64_t key : stale) {
					text_cache.erase(key);
				}
			}
		} break;
	}
}

// Accessibility: the grid is a table; only the visible rows have elements (rebuilt on each update).

void DataTableGrid::_free_accessibility_rows() {
	AccessibilityServer *server = AccessibilityServer::get_singleton();
	if (server) {
		for (KeyValue<int32_t, AccessibilityRow> &entry : accessibility_rows) {
			for (const RID &cell : entry.value.cells) {
				if (cell.is_valid()) {
					server->free_element(cell);
				}
			}
			server->free_element(entry.value.element);
		}
	}
	accessibility_rows.clear();
	accessibility_cursor_element = RID();
}

void DataTableGrid::_free_accessibility_elements() {
	_free_accessibility_rows();
	AccessibilityServer *server = AccessibilityServer::get_singleton();
	if (server) {
		for (const RID &header : accessibility_headers) {
			server->free_element(header);
		}
	}
	accessibility_headers.clear();
}

void DataTableGrid::_update_accessibility() {
	const RID element = get_accessibility_element();
	ERR_FAIL_COND(element.is_null());
	AccessibilityServer *server = AccessibilityServer::get_singleton();
	server->update_set_role(element, AccessibilityServerEnums::AccessibilityRole::ROLE_TABLE);
	server->update_add_action(element, AccessibilityServerEnums::AccessibilityAction::ACTION_SCROLL_DOWN, callable_mp(this, &DataTableGrid::_accessibility_action_scroll).bind(Vector2i(0, 1)));
	server->update_add_action(element, AccessibilityServerEnums::AccessibilityAction::ACTION_SCROLL_UP, callable_mp(this, &DataTableGrid::_accessibility_action_scroll).bind(Vector2i(0, -1)));
	server->update_add_action(element, AccessibilityServerEnums::AccessibilityAction::ACTION_SCROLL_RIGHT, callable_mp(this, &DataTableGrid::_accessibility_action_scroll).bind(Vector2i(1, 0)));
	server->update_add_action(element, AccessibilityServerEnums::AccessibilityAction::ACTION_SCROLL_LEFT, callable_mp(this, &DataTableGrid::_accessibility_action_scroll).bind(Vector2i(-1, 0)));
	server->update_add_action(element, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_SCROLL_OFFSET, callable_mp(this, &DataTableGrid::_accessibility_action_scroll_set));
	const int page_first = _get_page_first();
	const int page_rows = _get_page_end() - page_first;
	const int columns = column_views.size();
	server->update_set_table_row_count(element, page_rows);
	server->update_set_table_column_count(element, columns);
	if (table.is_null()) {
		return;
	}

	// Column headers: one element per column, kept until the columns change.
	const Rect2 content = _get_content_rect();
	const int title_height = _get_title_height();
	_update_layout();
	const float scroll_x = h_scroll->get_value();
	while (int(accessibility_headers.size()) < columns) {
		accessibility_headers.push_back(server->create_sub_element(element, AccessibilityServerEnums::AccessibilityRole::ROLE_COLUMN_HEADER));
	}
	for (int column = 0; column < columns; column++) {
		const RID header = accessibility_headers[column];
		server->update_set_table_column_index(header, column);
		server->update_set_name(header, String(table->get_column_name(column)));
		server->update_set_description(header, Variant::get_type_name(table->get_column_type(column)));
		server->update_set_bounds(header, Rect2(content.position.x + column_edges[column] - scroll_x, content.position.y, column_edges[column + 1] - column_edges[column], title_height));
	}

	// Visible rows and columns only (virtualized); a row keeps its elements while it stays in view, so the
	// screen reader keeps its focus.
	const int row_height = _get_row_height();
	const float scroll_y = v_scroll->get_value();
	const int first_row = page_first + CLAMP(int(scroll_y / row_height), 0, page_rows);
	const int last_row = page_first + CLAMP(int((scroll_y + content.size.y - title_height) / row_height) + 1, first_row - page_first, page_rows);
	const int first_column = MAX(0, _get_column_at_x(scroll_x + _get_row_number_width()));
	int last_column = _get_column_at_x(scroll_x + content.size.x);
	last_column = last_column < 0 ? columns : last_column + 1;

	LocalVector<int32_t> stale;
	for (const KeyValue<int32_t, AccessibilityRow> &entry : accessibility_rows) {
		const int view_row = entry.key < table->get_row_count() ? get_view_row(entry.key) : -1;
		if (view_row < first_row || view_row >= last_row) {
			stale.push_back(entry.key);
		}
	}
	for (int32_t row : stale) {
		AccessibilityRow &old = accessibility_rows[row];
		for (const RID &cell : old.cells) {
			if (cell.is_valid()) {
				server->free_element(cell);
			}
		}
		server->free_element(old.element);
		accessibility_rows.erase(row);
	}

	accessibility_cursor_element = RID();
	for (int view_row = first_row; view_row < last_row; view_row++) {
		const int row = get_table_row(view_row);
		AccessibilityRow *row_access = accessibility_rows.getptr(row);
		if (!row_access) {
			AccessibilityRow created;
			created.element = server->create_sub_element(element, AccessibilityServerEnums::AccessibilityRole::ROLE_ROW);
			row_access = &accessibility_rows.insert(row, created)->value;
		}
		row_access->cells.resize(columns);
		const float y = content.position.y + title_height + (view_row - page_first) * row_height - scroll_y;
		server->update_set_table_row_index(row_access->element, view_row - page_first);
		server->update_set_name(row_access->element, itos(row + 1));
		server->update_set_list_item_selected(row_access->element, is_row_selected(row));
		server->update_set_bounds(row_access->element, Rect2(content.position.x, y, content.size.x, row_height));
		for (int column = 0; column < columns; column++) {
			RID &cell_element = row_access->cells[column];
			if (column < first_column || column >= last_column) {
				if (cell_element.is_valid()) {
					server->free_element(cell_element);
					cell_element = RID();
				}
				continue;
			}
			if (cell_element.is_null()) {
				cell_element = server->create_sub_element(row_access->element, AccessibilityServerEnums::AccessibilityRole::ROLE_CELL);
			}
			const bool cell_editable = editable && column_views[column].editable;
			server->update_set_table_cell_position(cell_element, view_row - page_first, column);
			server->update_set_bounds(cell_element, Rect2(content.position.x + column_edges[column] - scroll_x, y, column_edges[column + 1] - column_edges[column], row_height));
			server->update_set_list_item_selected(cell_element, select_mode == SELECTION_KIND_CELLS ? _is_view_cell_selected(view_row, column) : is_row_selected(row));
			server->update_set_flag(cell_element, AccessibilityServerEnums::AccessibilityFlags::FLAG_READONLY, !cell_editable);
			server->update_set_tooltip(cell_element, _get_cell_tooltip(row, column));
			server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_FOCUS, callable_mp(this, &DataTableGrid::_accessibility_action_focus).bind(row, column));
			server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_SCROLL_INTO_VIEW, callable_mp(this, &DataTableGrid::_accessibility_action_scroll_into_view).bind(row, column));
			if (table->get_column_type(column) == Variant::BOOL) {
				server->update_set_checked(cell_element, table->has_cell(row, column) && table->get_cell(row, column).operator bool());
				if (cell_editable) {
					server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_CLICK, callable_mp(this, &DataTableGrid::_accessibility_action_click).bind(row, column));
				}
			} else {
				const String text = _get_cell_text(row, column);
				server->update_set_name(cell_element, text);
				server->update_set_value(cell_element, text);
				if (cell_editable) {
					server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, callable_mp(this, &DataTableGrid::_accessibility_action_set_value).bind(row, column));
				}
			}
			if (row == cursor_row && column == cursor_column) {
				accessibility_cursor_element = cell_element;
			}
		}
	}
}

RID DataTableGrid::get_focused_accessibility_element() const {
	return accessibility_cursor_element.is_valid() ? accessibility_cursor_element : get_accessibility_element();
}

void DataTableGrid::_accessibility_action_scroll(const Variant &p_data, const Vector2i &p_direction) {
	const bool by_item = (AccessibilityServerEnums::AccessibilityScrollUnit)p_data.operator int() == AccessibilityServerEnums::SCROLL_UNIT_ITEM;
	ScrollBar *scroll = p_direction.x != 0 ? static_cast<ScrollBar *>(h_scroll) : static_cast<ScrollBar *>(v_scroll);
	const double amount = by_item ? (p_direction.x != 0 ? scroll->get_page() / 4 : double(_get_row_height())) : scroll->get_page();
	scroll->set_value(scroll->get_value() + amount * (p_direction.x + p_direction.y));
}

void DataTableGrid::_accessibility_action_scroll_set(const Variant &p_data) {
	const Point2 position = p_data;
	h_scroll->set_value(position.x);
	v_scroll->set_value(position.y);
}

void DataTableGrid::_accessibility_action_focus(const Variant &p_data, int p_row, int p_column) {
	if (table.is_valid() && p_row < table->get_row_count() && p_column < int(column_views.size())) {
		select_cell(p_row, p_column);
	}
}

void DataTableGrid::_accessibility_action_scroll_into_view(const Variant &p_data, int p_row, int p_column) {
	if (table.is_valid() && p_row < table->get_row_count()) {
		ensure_cell_visible(p_row, p_column);
	}
}

void DataTableGrid::_accessibility_action_click(const Variant &p_data, int p_row, int p_column) {
	if (table.is_valid() && p_row < table->get_row_count() && p_column < int(column_views.size())) {
		edit_cell(p_row, p_column);
	}
}

void DataTableGrid::_accessibility_action_set_value(const Variant &p_data, int p_row, int p_column) {
	if (table.is_null() || p_row >= table->get_row_count() || p_column >= int(column_views.size()) || !editable || !column_views[p_column].editable) {
		return;
	}
	const Ref<DataLayoutColumn> field = _get_field(p_column);
	Variant value;
	if (DataTable::text_to_type(table->get_column_type(p_column), p_data, value)) {
		_write_cell(p_row, p_column, value);
	}
}

// Selection.

bool DataTableGrid::_is_view_cell_selected(int p_view_row, int p_column) const {
	if (cursor_row < 0 || anchor_row < 0 || cursor_column < 0 || anchor_column < 0) {
		return false;
	}
	const int view_a = get_view_row(anchor_row);
	const int view_b = get_view_row(cursor_row);
	return p_view_row >= MIN(view_a, view_b) && p_view_row <= MAX(view_a, view_b) && p_column >= MIN(anchor_column, cursor_column) && p_column <= MAX(anchor_column, cursor_column);
}

bool DataTableGrid::is_row_selected(int p_row) const {
	ERR_FAIL_COND_V(table.is_null(), false);
	ERR_FAIL_INDEX_V(p_row, table->get_row_count(), false);
	if (select_mode == SELECTION_KIND_CELLS) {
		if (cursor_row < 0 || anchor_row < 0) {
			return false;
		}
		const int view_row = get_view_row(p_row);
		const int view_a = get_view_row(anchor_row);
		const int view_b = get_view_row(cursor_row);
		return view_row >= MIN(view_a, view_b) && view_row <= MAX(view_a, view_b);
	}
	return selected_rows.has(p_row);
}

int DataTableGrid::get_selected_row_count() const {
	if (table.is_null()) {
		return 0;
	}
	if (select_mode == SELECTION_KIND_CELLS) {
		if (cursor_row < 0 || anchor_row < 0) {
			return 0;
		}
		return Math::abs(get_view_row(anchor_row) - get_view_row(cursor_row)) + 1;
	}
	return selected_rows.get_count();
}

int DataTableGrid::get_selected_row_count_on_page() const {
	const int total = get_selected_row_count();
	const int first = _get_page_first();
	const int end = _get_page_end();
	if (total == 0 || (first == 0 && end >= _get_view_row_count())) {
		return total; // The page covers every row.
	}
	if (end <= first) {
		return 0;
	}
	if (select_mode == SELECTION_KIND_CELLS) {
		const int view_a = get_view_row(anchor_row);
		const int view_b = get_view_row(cursor_row);
		return MAX(0, MIN(MAX(view_a, view_b), end - 1) - MAX(MIN(view_a, view_b), first) + 1);
	}
	if (!view_mapped) {
		return selected_rows.count_range(first, end - 1); // View rows are table rows.
	}
	int count = 0;
	for (int view_row = first; view_row < end && count < total; view_row++) {
		if (selected_rows.has(view_to_table[view_row])) {
			count++;
		}
	}
	return count;
}

PackedInt32Array DataTableGrid::get_selected_rows() const {
	PackedInt32Array result;
	if (table.is_null()) {
		return result;
	}
	if (select_mode == SELECTION_KIND_CELLS) {
		if (cursor_row < 0 || anchor_row < 0) {
			return result;
		}
		const int view_a = get_view_row(anchor_row);
		const int view_b = get_view_row(cursor_row);
		for (int view_row = MIN(view_a, view_b); view_row <= MAX(view_a, view_b); view_row++) {
			result.push_back(get_table_row(view_row));
		}
		result.sort();
		return result;
	}
	result.resize(selected_rows.get_count());
	selected_rows.get_rows(result.ptrw());
	return result;
}

void DataTableGrid::_set_row_selected(int p_row, bool p_selected) {
	extent_first = -1;
	if (p_row < 0 || p_row >= row_total || selected_rows.has(p_row) == p_selected) {
		return;
	}
	if (p_selected) {
		selected_rows.add(p_row);
	} else {
		selected_rows.remove(p_row);
	}
	selection_touched = true;
}

// Selects the view rows p_first..p_last (the table rows they show).
void DataTableGrid::_select_view_range(int p_first, int p_last) {
	_ensure_sorted();
	if (!view_mapped) {
		const int before = selected_rows.get_count();
		selected_rows.add_range(p_first, p_last);
		selection_touched = selection_touched || selected_rows.get_count() != before;
		return;
	}
	row_scratch.clear();
	for (int view_row = p_first; view_row <= p_last; view_row++) {
		row_scratch.push_back(view_to_table[view_row]);
	}
	const int before = selected_rows.get_count();
	selected_rows.add_rows(row_scratch);
	selection_touched = selection_touched || selected_rows.get_count() != before;
}

// The selection becomes the view rows between p_from (the anchor) and p_view_row (the cursor). A shift step in a sorted or filtered view
// only adds and removes the rows between the old and the new cursor (a few rows), not the whole range again.
void DataTableGrid::_extend_selection(int p_from, int p_view_row) {
	_ensure_sorted();
	const int first = MIN(p_from, p_view_row);
	const int last = MAX(p_from, p_view_row);
	if (view_mapped && extent_first >= 0 && (p_from == extent_first || p_from == extent_last)) {
		// Old extent [extent_first, extent_last] -> new [first, last]: the rows that left and the rows that joined.
		const int old_first = extent_first;
		const int old_last = extent_last;
		const int left = MAX(0, MIN(old_last, first - 1) - old_first + 1) + MAX(0, old_last - MAX(old_first, last + 1) + 1);
		const int joined = MAX(0, MIN(last, old_first - 1) - first + 1) + MAX(0, last - MAX(first, old_last + 1) + 1);
		if (left + joined <= EXTEND_STEP_ROWS) {
			const auto set_rows = [&](int p_a, int p_b, bool p_selected) {
				for (int view_row = p_a; view_row <= p_b; view_row++) {
					const int row = view_to_table[view_row];
					if (p_selected) {
						selected_rows.add(row);
					} else {
						selected_rows.remove(row);
					}
				}
			};
			set_rows(old_first, MIN(old_last, first - 1), false);
			set_rows(MAX(old_first, last + 1), old_last, false);
			set_rows(first, MIN(last, old_first - 1), true);
			set_rows(MAX(first, old_last + 1), last, true);
			selection_touched = selection_touched || left + joined > 0;
			extent_first = first;
			extent_last = last;
			return;
		}
	}
	_set_all_rows_selected(false);
	_select_view_range(first, last);
	extent_first = first;
	extent_last = last;
}

void DataTableGrid::_emit_selection_changed() {
	queue_redraw();
	queue_accessibility_update();
	emit_signal(SNAME("selection_changed"));
}

void DataTableGrid::_set_all_rows_selected(bool p_selected) {
	extent_first = -1;
	const int count = p_selected ? row_total - hidden_count : 0;
	if (selected_rows.get_count() == count) {
		return;
	}
	if (p_selected) {
		selected_rows.set_visible(row_total, row_hidden);
	} else {
		selected_rows.clear();
	}
	selection_touched = true;
}

void DataTableGrid::_move_cursor(int p_view_row, int p_column, bool p_extend, bool p_toggle) {
	const int view_rows = _get_view_row_count();
	if (view_rows == 0 || select_mode == SELECTION_KIND_NONE) {
		return;
	}
	const int view_row = CLAMP(p_view_row, 0, view_rows - 1);
	const int column = _skip_header_column(CLAMP(p_column, 0, MAX(0, int(column_views.size()) - 1)), p_column >= cursor_column ? 1 : -1);
	const int row = get_table_row(view_row);
	const int old_cursor_row = cursor_row;
	const int old_cursor_column = cursor_column;
	const int old_anchor_row = anchor_row;
	const int old_anchor_column = anchor_column;
	selection_touched = false;
	if (select_mode == SELECTION_KIND_CELLS) {
		if (!p_extend || anchor_row < 0) {
			anchor_row = row;
			anchor_column = column;
		}
	} else if (select_mode == SELECTION_KIND_ROW || (!p_extend && !p_toggle)) {
		if (selected_rows.get_count() != 1 || !selected_rows.has(row)) {
			_set_all_rows_selected(false);
			_set_row_selected(row, true);
		}
		anchor_row = row;
	} else if (p_toggle) {
		_set_row_selected(row, !is_row_selected(row));
		anchor_row = row;
	} else {
		_extend_selection(anchor_row >= 0 ? get_view_row(anchor_row) : view_row, view_row);
	}
	cursor_row = row;
	cursor_column = column_views.is_empty() ? -1 : column;
	ensure_cell_visible(row, cursor_column);
	if (selection_touched || cursor_row != old_cursor_row || cursor_column != old_cursor_column || anchor_row != old_anchor_row || anchor_column != old_anchor_column) {
		_emit_selection_changed();
	}
}

// Left and Right: in the row modes only the selected cell moves, the selected rows stay.
void DataTableGrid::_move_cursor_column(int p_column, bool p_extend) {
	if (_get_view_row_count() == 0 || column_views.is_empty()) {
		return;
	}
	if (select_mode == SELECTION_KIND_CELLS || cursor_row < 0) {
		_move_cursor(cursor_row >= 0 ? get_view_row(cursor_row) : 0, p_column, p_extend, false);
		return;
	}
	const int column = _skip_header_column(CLAMP(p_column, 0, int(column_views.size()) - 1), p_column >= cursor_column ? 1 : -1);
	if (column == cursor_column) {
		return;
	}
	cursor_column = column;
	ensure_cell_visible(cursor_row, cursor_column);
	_emit_selection_changed();
}

void DataTableGrid::select_cell(int p_row, int p_column) {
	ERR_FAIL_COND(table.is_null());
	if (column_views.is_empty()) {
		return; // A table without columns (a new or empty file): no cell to select.
	}
	ERR_FAIL_INDEX(p_row, table->get_row_count());
	ERR_FAIL_INDEX(p_column, int(column_views.size()));
	const int view_row = get_view_row(p_row);
	if (view_row >= 0) { // Not hidden by the filter.
		_move_cursor(view_row, p_column, false, false);
	}
}

void DataTableGrid::select_row(int p_row, bool p_single) {
	ERR_FAIL_COND(table.is_null());
	ERR_FAIL_INDEX(p_row, table->get_row_count());
	if (get_view_row(p_row) < 0 || select_mode == SELECTION_KIND_NONE) {
		return; // Hidden by the filter, or nothing can be selected.
	}
	if (select_mode == SELECTION_KIND_CELLS) {
		anchor_row = p_row;
		anchor_column = 0;
		cursor_row = p_row;
		cursor_column = int(column_views.size()) - 1;
	} else {
		if (p_single || select_mode == SELECTION_KIND_ROW) {
			_set_all_rows_selected(false);
		}
		_set_row_selected(p_row, true);
		anchor_row = p_row;
		cursor_row = p_row;
		cursor_column = column_views.is_empty() ? -1 : MAX(cursor_column, 0);
	}
	queue_redraw();
	_emit_selection_changed();
}

void DataTableGrid::deselect_all() {
	_set_all_rows_selected(false);
	cursor_row = -1;
	cursor_column = -1;
	anchor_row = -1;
	anchor_column = -1;
	queue_redraw();
	_emit_selection_changed();
}

// Editing.

void DataTableGrid::_write_cell(int p_row, int p_column, const Variant &p_value) {
	Variant value = p_value;
	const Variant::Type type = table->get_column_type(p_column);
	if (type != Variant::NIL && !DataTable::coerce(type, p_value, value)) {
		ERR_FAIL_MSG(vformat("DataTableGrid: the value \"%s\" does not convert to the type %s of column \"%s\".", p_value, Variant::get_type_name(type), table->get_column_name(p_column)));
	}
	if (table->has_cell(p_row, p_column) && table->get_cell(p_row, p_column) == value) {
		return;
	}
	if (commit_edits) {
		table->set_cell(p_row, p_column, value);
	}
	emit_signal(SNAME("cell_edited"), p_row, p_column, value);
}

void DataTableGrid::set_cell_edit_value(const Variant &p_value) {
	edit_value = p_value;
	edit_value_set = true;
}

Control *DataTableGrid::_create_cell_editor(int p_row, int p_column) {
	Control *editor = nullptr;
	GDVIRTUAL_CALL(_create_cell_editor, p_row, p_column, editor);
	return editor;
}

String DataTableGrid::_get_column_title(int p_column) const {
	return String(table->get_column_name(p_column));
}

Ref<Texture2D> DataTableGrid::_get_column_type_icon(int p_column) const {
	return Ref<Texture2D>();
}

PackedInt32Array DataTableGrid::_get_column_types(int p_column) const {
	PackedInt32Array types;
	GDVIRTUAL_CALL(_get_column_types, p_column, types);
	return types;
}

Color DataTableGrid::_get_cell_background_color(int p_row, int p_column) const {
	Color color(0, 0, 0, 0);
	GDVIRTUAL_CALL(_get_cell_background_color, p_row, p_column, color);
	return color;
}

Color DataTableGrid::_get_cell_font_color(int p_row, int p_column) const {
	Color color(0, 0, 0, 0);
	GDVIRTUAL_CALL(_get_cell_font_color, p_row, p_column, color);
	return color;
}

bool DataTableGrid::_has_own_float_text(int p_column) const {
	return GDVIRTUAL_IS_OVERRIDDEN(_get_cell_text);
}

Variant DataTableGrid::_parse_cell_text(int p_row, int p_column, const String &p_text) const {
	Variant value;
	GDVIRTUAL_CALL(_parse_cell_text, p_row, p_column, p_text, value);
	return value;
}

String DataTableGrid::_get_cell_tooltip(int p_row, int p_column) const {
	String tooltip;
	GDVIRTUAL_CALL(_get_cell_tooltip, p_row, p_column, tooltip);
	return tooltip;
}

Control *DataTableGrid::_create_default_cell_editor(int p_row, int p_column) {
	const Ref<DataLayoutColumn> field = _get_field(p_column);
	const Variant::Type type = table->get_column_type(p_column);
	PackedStringArray names;
	Array values;
	if (_data_table_grid_enum_items(field, names, values)) {
		OptionButton *option = memnew(OptionButton);
		for (int i = 0; i < names.size(); i++) {
			option->add_item(names[i]);
			option->set_item_metadata(i, values[i]);
		}
		option->select(values.find(edit_value));
		option->connect(SceneStringName(item_selected), callable_mp(this, &DataTableGrid::_option_selected));
		return option;
	}
	const bool own_float_text = type == Variant::FLOAT && _has_own_float_text(p_column);
	if (type == Variant::INT || (type == Variant::FLOAT && !own_float_text)) {
		SpinBox *spin = memnew(SpinBox);
		spin->set_allow_greater(true);
		spin->set_allow_lesser(true);
		spin->set_step(type == Variant::INT ? 1 : 0.001);
		if (type == Variant::FLOAT) {
			// No limits; the arrows step by 0.001 (a range relative to a far minimum would round away the decimals). The
			// step is the finest that still shows the value as typed: a step of 0 shows 16 decimals (1.2345600000000001),
			// so it keeps the 15 significant digits of a double, at most 9 decimals (the most a SpinBox shows).
			int digits = 0; // Before the point, less one.
			for (double magnitude = Math::abs(double(edit_value)); magnitude >= 10.0 && digits < 15; magnitude /= 10.0) {
				digits++;
			}
			const int decimals = CLAMP(14 - digits, 3, 9);
			spin->set_min(0.0);
			spin->set_max(1.0);
			spin->set_step(Math::pow(10.0, -decimals));
			spin->set_custom_arrow_step(0.001);
		} else {
			spin->set_min(-1e15);
			spin->set_max(1e15);
		}
		spin->set_value(edit_value);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &DataTableGrid::set_cell_edit_value));
		spin->get_line_edit()->connect(SceneStringName(text_changed), callable_mp(this, &DataTableGrid::_editor_typed)); // R7.
		spin->get_line_edit()->select_all();
		return spin;
	}
	if (type == Variant::COLOR) {
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_pick_color(edit_value);
		picker->connect(SNAME("color_changed"), callable_mp(this, &DataTableGrid::set_cell_edit_value));
		picker->connect(SNAME("popup_closed"), callable_mp(this, &DataTableGrid::_editor_popup_closed));
		return picker;
	}
	if (type == Variant::PACKED_STRING_ARRAY || (type == Variant::NIL && edit_value.get_type() == Variant::PACKED_STRING_ARRAY)) {
		// One line per item (plural forms, tags); Enter adds a line, Ctrl+Enter applies.
		TextEdit *text = memnew(TextEdit);
		text->set_text(String("\n").join(edit_value.operator PackedStringArray()));
		text->connect(SceneStringName(text_changed), callable_mp(this, &DataTableGrid::_editor_lines_changed));
		return text;
	}
	LineEdit *line = memnew(LineEdit);
	line->set_text(table->has_cell(p_row, p_column) ? _get_cell_text(p_row, p_column) : String());
	line->select_all();
	line->connect(SceneStringName(text_changed), callable_mp(this, &DataTableGrid::_editor_text_changed));
	return line;
}

void DataTableGrid::_option_selected(int p_index) {
	OptionButton *option = Object::cast_to<OptionButton>(cell_editor);
	ERR_FAIL_NULL(option);
	submit_cell_edit(option->get_item_metadata(p_index));
}

void DataTableGrid::_editor_popup_closed() {
	if (cell_editor && edit_value_set) {
		submit_cell_edit(edit_value);
	}
}

void DataTableGrid::_editor_text_changed(const String &p_text) {
	const Ref<DataLayoutColumn> field = _get_field(edit_column);
	const Variant::Type type = table->get_column_type(edit_column);
	Variant value;
	String message;
	const Error read = _read_cell_text(edit_row, edit_column, p_text, value, message);
	if (read == OK) {
		set_cell_edit_value(value);
		return;
	}
	if (read != ERR_SKIP) {
		edit_value_set = false;
		edit_text = p_text;
		return;
	}
	value = _parse_cell_text(edit_row, edit_column, p_text);
	if (value.get_type() != Variant::NIL) {
		set_cell_edit_value(value);
	} else if (type == Variant::STRING || type == Variant::STRING_NAME) {
		set_cell_edit_value(p_text);
	} else if (DataTable::text_to_type(type, p_text, value)) {
		set_cell_edit_value(value);
	} else {
		edit_value_set = false; // Not a value of the column type (yet).
		edit_text = p_text;
	}
}

void DataTableGrid::_editor_typed(const String &p_text) {
	edit_text = p_text; // A SpinBox reads it on Enter; a text it cannot read is refused with a message.
}

void DataTableGrid::_editor_lines_changed() {
	TextEdit *text = Object::cast_to<TextEdit>(cell_editor);
	ERR_FAIL_NULL(text);
	set_cell_edit_value(text->get_text().split("\n"));
}

bool DataTableGrid::edit_cell(int p_row, int p_column) {
	ERR_FAIL_COND_V(table.is_null(), false);
	ERR_FAIL_INDEX_V(p_row, table->get_row_count(), false);
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
	if (!editable || !column_views[p_column].editable || get_view_row(p_row) < 0 || !_is_cell_editable(p_row, p_column)) {
		return false;
	}
	if (cell_editor) {
		finish_cell_edit();
	}
	if (select_mode == SELECTION_KIND_ROWS && is_row_selected(p_row)) {
		// A row of the selection: only the cursor moves, so an edit keeps the other selected rows.
		if (cursor_row != p_row || cursor_column != p_column) {
			cursor_row = p_row;
			cursor_column = p_column;
			_emit_selection_changed();
		}
	} else if (cursor_row != p_row || cursor_column != p_column) {
		select_cell(p_row, p_column);
	}
	ensure_cell_visible(p_row, p_column);
	if (table->get_column_type(p_column) == Variant::BOOL) {
		_write_cell(p_row, p_column, !(table->has_cell(p_row, p_column) && table->get_cell(p_row, p_column).operator bool()));
		return true;
	}
	edit_row = p_row;
	edit_column = p_column;
	edit_value = table->has_cell(p_row, p_column) ? table->get_cell(p_row, p_column) : Variant();
	edit_value_set = false;
	Control *editor = _create_cell_editor(p_row, p_column);
	if (!editor) {
		editor = _create_default_cell_editor(p_row, p_column);
	}
	if (!editor) {
		edit_row = -1;
		edit_column = -1;
		return false;
	}
	cell_editor = editor;
	add_child(cell_editor, false, INTERNAL_MODE_FRONT);
	_place_cell_editor();
	_data_table_grid_focus_editor(cell_editor);
	if (is_inside_tree()) {
		get_viewport()->connect(SNAME("gui_focus_changed"), callable_mp(this, &DataTableGrid::_viewport_focus_changed));
	}
	set_process_input(true);
	queue_redraw();
	return true;
}

void DataTableGrid::_close_cell_editor() {
	if (!cell_editor) {
		return;
	}
	Control *editor = cell_editor;
	cell_editor = nullptr;
	edit_row = -1;
	edit_column = -1;
	edit_value = Variant();
	edit_value_set = false;
	edit_text = String();
	if (cursor_column >= 0) {
		cursor_column = _skip_header_column(cursor_column, 1); // The key was edited in the gutter.
	}
	set_process_input(false);
	if (is_inside_tree() && get_viewport()->is_connected(SNAME("gui_focus_changed"), callable_mp(this, &DataTableGrid::_viewport_focus_changed))) {
		get_viewport()->disconnect(SNAME("gui_focus_changed"), callable_mp(this, &DataTableGrid::_viewport_focus_changed));
	}
	Control *focus = is_inside_tree() ? get_viewport()->gui_get_focus_owner() : nullptr;
	const bool had_focus = focus && (focus == editor || editor->is_ancestor_of(focus));
	editor->hide();
	if (editor->is_inside_tree()) {
		editor->queue_free(); // May be inside a signal of the editor.
	} else {
		memdelete(editor);
	}
	if (had_focus) {
		grab_focus();
	}
	queue_redraw();
}

void DataTableGrid::submit_cell_edit(const Variant &p_value) {
	ERR_FAIL_NULL_MSG(cell_editor, "DataTableGrid: no cell is being edited.");
	// Copied first: p_value may be edit_value, which closing the editor clears.
	const Variant value = p_value;
	const int row = edit_row;
	const int column = edit_column;
	_close_cell_editor();
	_write_cell(row, column, value);
}

void DataTableGrid::cancel_cell_edit() {
	_close_cell_editor();
}

void DataTableGrid::_place_cell_editor() {
	if (!cell_editor || table.is_null()) {
		return;
	}
	const bool in_gutter = edit_column == _get_row_header_column();
	const Rect2 rect = in_gutter ? _get_key_cell_rect(get_view_row(edit_row)) : _get_view_cell_rect(get_view_row(edit_row), edit_column);
	const Size2 minimum = cell_editor->get_combined_minimum_size();
	Size2 size(MAX(rect.size.x, minimum.x), MAX(rect.size.y, minimum.y));
	if (Object::cast_to<TextEdit>(cell_editor)) {
		size.y = MAX(size.y, rect.size.y * 4);
	}
	// Out of view the editor stays open with its focus (clipped by the grid), so the keys still reach it.
	editor_header_width = _get_row_number_width();
	cell_editor->set_position(rect.position);
	cell_editor->set_size(size);
}

void DataTableGrid::_viewport_focus_changed(Control *p_control) {
	if (!cell_editor || (p_control && (p_control == cell_editor || cell_editor->is_ancestor_of(p_control)))) {
		return;
	}
	finish_cell_edit();
}

void DataTableGrid::finish_cell_edit() {
	if (!cell_editor) {
		return;
	}
	if (edit_value_set) {
		submit_cell_edit(edit_value);
	} else {
		_refuse_cell_edit();
	}
}

void DataTableGrid::_refuse_cell_edit() {
	// A typed text that is no value of the column type: the cell keeps its value and the owner is told why (R7).
	const int row = edit_row;
	const int column = edit_column;
	const String text = edit_text;
	cancel_cell_edit();
	Variant value;
	String message;
	if (!text.is_empty() && row >= 0 && column >= 0 && !_text_to_cell_value(row, column, text, value, &message)) {
		const PackedInt32Array columns = { column };
		const PackedStringArray texts = { text };
		emit_signal(SNAME("cells_refused"), PackedInt32Array({ row }), columns, texts, message.is_empty() ? _describe_refused(columns, texts) : message);
	}
}

String DataTableGrid::_describe_refused(const PackedInt32Array &p_columns, const PackedStringArray &p_texts) const {
	ERR_FAIL_COND_V(p_columns.is_empty() || p_columns.size() != p_texts.size(), String());
	const int column = p_columns[0];
	const String name = table->get_column_name(column);
	const String type = Variant::get_type_name(table->get_column_type(column));
	if (p_columns.size() == 1) {
		return vformat(RTR("\"%s\" is not a value of the column \"%s\" (%s). Nothing was changed."), p_texts[0], name, type);
	}
	return vformat(RTR("%d values do not fit their column and were left out; the first: \"%s\" in \"%s\" (%s)."), p_columns.size(), p_texts[0], name, type);
}

// Drops: a path dropped on a cell is written to it.

bool DataTableGrid::_drop_matches_column(int p_column, const String &p_path) const {
	const Ref<DataLayoutColumn> field = _get_field(p_column);
	Variant converted;
	if (!DataTable::coerce(table->get_column_type(p_column), p_path, converted)) {
		return false;
	}
	if (field.is_null()) {
		return true;
	}
	const PropertyInfo hint_info = field->to_property_info();
	if (hint_info.hint == PROPERTY_HINT_FILE || hint_info.hint == PROPERTY_HINT_GLOBAL_FILE) {
		const PackedStringArray filters = hint_info.hint_string.split(",", false);
		for (const String &filter : filters) {
			if (p_path.get_file().matchn(filter.strip_edges())) {
				return true;
			}
		}
		return filters.is_empty();
	}
	if (hint_info.hint == PROPERTY_HINT_RESOURCE_TYPE) {
		const String type = ResourceLoader::get_resource_type(p_path);
		for (const String &accepted : hint_info.hint_string.split(",", false)) {
			if (ClassDB::is_parent_class(type, accepted.strip_edges())) {
				return true;
			}
		}
		return hint_info.hint_string.is_empty();
	}
	return true;
}

Variant DataTableGrid::_get_drop_value(int p_row, int p_column, const Variant &p_data) const {
	Variant value;
	if (GDVIRTUAL_CALL(_get_drop_value, p_row, p_column, p_data, value)) {
		return value;
	}
	String path;
	if (p_data.get_type() == Variant::STRING) {
		path = p_data;
	} else if (p_data.get_type() == Variant::PACKED_STRING_ARRAY && !PackedStringArray(p_data).is_empty()) {
		path = PackedStringArray(p_data)[0];
	}
	return path.is_resource_file() && _drop_matches_column(p_column, path) ? Variant(path) : Variant();
}

bool DataTableGrid::_get_new_row_drop(const Variant &p_data, int &r_column, Variant &r_value) const {
	if (table.is_null() || !editable || !has_connections(SNAME("row_drop_requested"))) {
		return false;
	}
	for (int column = 0; column < int(column_views.size()); column++) {
		if (!column_views[column].editable) {
			continue;
		}
		const Variant value = _get_drop_value(table->get_row_count(), column, p_data);
		if (value.get_type() != Variant::NIL) {
			r_column = column;
			r_value = value;
			return true;
		}
	}
	return false;
}

bool DataTableGrid::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	int view_row = -1;
	int column = -1;
	if (table.is_null() || !editable) {
		return false;
	}
	if (_get_cell_at(p_point, view_row, column) && view_row >= 0 && column >= 0) {
		// On a cell: it takes the drop or refuses it, a refused drop never adds a row.
		return column_views[column].editable && _get_drop_value(get_table_row(view_row), column, p_data).get_type() != Variant::NIL;
	}
	// Below the rows, on a row number or on an empty table: the drop can add a row.
	int new_column = -1;
	Variant new_value;
	return _get_new_row_drop(p_data, new_column, new_value);
}

void DataTableGrid::drop_data(const Point2 &p_point, const Variant &p_data) {
	int view_row = -1;
	int column = -1;
	if (!can_drop_data(p_point, p_data)) {
		return;
	}
	cancel_cell_edit();
	if (_get_cell_at(p_point, view_row, column) && view_row >= 0 && column >= 0) {
		const int row = get_table_row(view_row);
		_write_cell(row, column, _get_drop_value(row, column, p_data));
		return;
	}
	Variant new_value;
	if (_get_new_row_drop(p_data, column, new_value)) {
		emit_signal(SNAME("row_drop_requested"), table->get_row_count(), column, new_value);
	}
}

// Header editing: rename, retype, insert and remove columns (column_edit), by the title, the type menu and the
// column menu. With commit_edits the table changes, always column_edit_requested is emitted.

bool DataTableGrid::_can_edit_header(ColumnPermission p_edit, int p_column) const {
	return editable && table.is_valid() && column_edit.has_flag(p_edit) && p_column >= 0 && p_column < int(column_views.size()) && column_views[p_column].editable;
}

PackedInt32Array DataTableGrid::_get_type_choices(int p_column) const {
	PackedInt32Array types = _get_column_types(p_column);
	if (types.is_empty()) {
		for (int type = Variant::NIL; type < Variant::VARIANT_MAX; type++) {
			if (DataTable::is_data_type(Variant::Type(type))) {
				types.push_back(type);
			}
		}
	}
	return types;
}

bool DataTableGrid::apply_column_edit(int p_column, ColumnAction p_action, const Variant &p_value) {
	ERR_FAIL_COND_V(table.is_null(), false);
	ERR_FAIL_INDEX_V(int(p_action), COLUMN_ACTION_ROW_HEADER + 1, false);
	Variant value = p_value;
	switch (p_action) {
		case COLUMN_ACTION_RENAME: {
			ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
			value = StringName(String(p_value).strip_edges());
			const StringName name = value;
			if (!_can_edit_header(COLUMN_PERMISSION_RENAME, p_column) || name == StringName() || name == table->get_column_name(p_column) || (commit_edits && table->find_column(name) >= 0)) {
				return false; // A taken name goes on to the owner of the edits (commit_edits off), which tells why it is refused.
			}
			if (commit_edits) {
				table->rename_column(p_column, name);
			}
		} break;
		case COLUMN_ACTION_RETYPE: {
			ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
			const Variant::Type type = Variant::Type(int(p_value));
			ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(type), false, vformat("DataTableGrid: %s is not a data type.", Variant::get_type_name(type)));
			if (!_can_edit_header(COLUMN_PERMISSION_RETYPE, p_column) || type == table->get_column_type(p_column)) {
				return false;
			}
			if (commit_edits) {
				table->set_column_type(p_column, type);
			}
		} break;
		case COLUMN_ACTION_INSERT: {
			ERR_FAIL_INDEX_V(p_column, table->get_column_count() + 1, false);
			if (!editable || !column_edit.has_flag(COLUMN_PERMISSION_STRUCTURE)) {
				return false;
			}
			const Dictionary options = p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
			StringName name = options.get("name", StringName());
			for (int number = 1; name == StringName() || table->find_column(name) >= 0; number++) {
				name = vformat("column_%d", number);
			}
			const Variant::Type type = Variant::Type(int(options.get("type", Variant::NIL)));
			ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(type), false, vformat("DataTableGrid: %s is not a data type.", Variant::get_type_name(type)));
			Dictionary column_value;
			column_value["name"] = name;
			column_value["type"] = int(type);
			value = column_value;
			inserted_column_name = name;
			if (commit_edits) {
				table->add_column(name, type, p_column);
			}
		} break;
		case COLUMN_ACTION_REMOVE: {
			ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
			if (!_can_edit_header(COLUMN_PERMISSION_STRUCTURE, p_column)) {
				return false;
			}
			if (commit_edits) {
				table->remove_column(p_column);
			}
		} break;
		case COLUMN_ACTION_ROW_HEADER: {
			// True: the column becomes the row header (the key column); false: no key column (`p_column` is not used).
			const bool use = p_value.booleanize();
			if (!editable) {
				return false;
			}
			if (use) {
				ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
				if (!DataTable::is_key_type(table->get_column_type(p_column)) || table->get_key_column() == table->get_column_name(p_column)) {
					return false;
				}
			} else if (table->get_key_column() == StringName()) {
				return false;
			}
			value = use;
			if (commit_edits) {
				table->set_key_column(use ? table->get_column_name(p_column) : StringName());
			}
		} break;
	}
	emit_signal(SNAME("column_edit_requested"), p_column, int(p_action), value);
	return true;
}

// A retype that loses cells asks first: the cells that do not convert become absent (set_column_type()).
void DataTableGrid::_request_retype(int p_column, Variant::Type p_type) {
	if (!_can_edit_header(COLUMN_PERMISSION_RETYPE, p_column) || p_type == table->get_column_type(p_column)) {
		return;
	}
	int lost = 0;
	for (int row = 0; row < table->get_row_count() && !_is_retype_checked_by_owner(); row++) {
		Variant converted;
		if (table->has_cell(row, p_column) && !DataTable::coerce(p_type, table->get_cell(row, p_column), converted)) {
			lost++;
		}
	}
	if (lost == 0) {
		apply_column_edit(p_column, COLUMN_ACTION_RETYPE, int(p_type));
		return;
	}
	if (!retype_dialog) {
		retype_dialog = memnew(ConfirmationDialog);
		retype_dialog->set_title(RTR("Change Column Type"));
		retype_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTableGrid::_retype_confirmed));
		add_child(retype_dialog, false, INTERNAL_MODE_BACK);
	}
	retype_column = p_column;
	retype_type = p_type;
	retype_dialog->set_text(vformat(RTR("%d cells of the column \"%s\" do not convert to %s and become empty. Change the type anyway?"), lost, table->get_column_name(p_column), Variant::get_type_name(p_type)));
	retype_dialog->popup_centered();
}

void DataTableGrid::request_rows_removal() {
	const int selected = get_selected_row_count();
	if (!editable || selected == 0) {
		return;
	}
	const int elsewhere = selected - get_selected_row_count_on_page();
	if (elsewhere <= 0) {
		emit_signal(SNAME("rows_removal_requested"), get_selected_rows());
		return;
	}
	// The user sees only the page: ask before rows go that are not on it.
	if (!removal_dialog) {
		removal_dialog = memnew(ConfirmationDialog);
		removal_dialog->set_title(RTR("Remove Rows"));
		removal_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTableGrid::_removal_confirmed));
		add_child(removal_dialog, false, INTERNAL_MODE_BACK);
	}
	removal_dialog->set_text(vformat(RTR("Remove %s rows? %s of them are on other pages."), format_count(selected), format_count(elsewhere)));
	removal_dialog->popup_centered();
}

void DataTableGrid::_removal_confirmed() {
	if (editable && get_selected_row_count() > 0) {
		emit_signal(SNAME("rows_removal_requested"), get_selected_rows());
	}
}

String DataTableGrid::format_count(int p_count) {
	// The separator of the locale is read once per locale from the {n:number} modifier of the TextInsertionServer; digits are grouped here.
	static String locale;
	static bool initialized = false;
	static bool plain = true; // False: the locale uses other digits or another layout, ask the server every time.
	static char32_t separator = U',';
	TranslationServer *translation_server = TranslationServer::get_singleton();
	TextInsertionServer *server = TextInsertionServer::get_singleton();
	const String current = translation_server ? translation_server->get_locale() : String();
	if (!initialized || locale != current) {
		initialized = true;
		locale = current;
		plain = true;
		separator = U',';
		if (server) {
			Dictionary args;
			args["n"] = 1234567;
			const String sample = server->insert("{n:number}", args);
			plain = sample.length() == 9 && sample[0] == U'1' && sample[1] != U'1' && sample[1] == sample[5] && sample.substr(2, 3) == "234" && sample.substr(6, 3) == "567";
			separator = plain ? sample[1] : U',';
		}
	}
	if (!plain) {
		Dictionary args;
		args["n"] = p_count;
		return server->insert("{n:number}", args);
	}
	String digits = itos(p_count < 0 ? -int64_t(p_count) : int64_t(p_count));
	for (int i = int(digits.length()) - 3; i > 0; i -= 3) {
		digits = digits.insert(i, String::chr(separator));
	}
	return p_count < 0 ? "-" + digits : digits;
}

void DataTableGrid::_retype_confirmed() {
	if (table.is_valid() && retype_column >= 0 && retype_column < table->get_column_count()) {
		apply_column_edit(retype_column, COLUMN_ACTION_RETYPE, int(retype_type));
	}
	retype_column = -1;
}

void DataTableGrid::_fill_type_menu(PopupMenu *p_menu, int p_column) const {
	p_menu->clear();
	const Variant::Type current = table->get_column_type(p_column);
	for (const int type : _get_type_choices(p_column)) {
		p_menu->add_radio_check_item(type == Variant::NIL ? RTR("Any (Variant)") : Variant::get_type_name(Variant::Type(type)), type);
		p_menu->set_item_checked(p_menu->get_item_count() - 1, type == current);
	}
}

void DataTableGrid::_open_type_menu(int p_column, const Point2 &p_position) {
	if (!type_menu) {
		type_menu = memnew(PopupMenu);
		type_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableGrid::_type_menu_id_pressed));
		add_child(type_menu, false, INTERNAL_MODE_BACK);
	}
	menu_column = p_column;
	_fill_type_menu(type_menu, p_column);
	type_menu->set_position(get_screen_position() + p_position);
	type_menu->reset_size();
	type_menu->popup();
}

void DataTableGrid::_type_menu_id_pressed(int p_id) {
	if (table.is_valid() && menu_column >= 0 && menu_column < table->get_column_count()) {
		_request_retype(menu_column, Variant::Type(p_id));
	}
}

void DataTableGrid::_build_column_menu() {
	column_menu = memnew(PopupMenu);
	column_menu->add_item(RTR("Sort Ascending"), MENU_SORT_ASCENDING);
	column_menu->add_item(RTR("Sort Descending"), MENU_SORT_DESCENDING);
	column_menu->add_separator();
	column_menu->add_item(RTR("Rename Column"), MENU_RENAME);
	type_submenu = memnew(PopupMenu);
	type_submenu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableGrid::_type_menu_id_pressed));
	column_menu->add_submenu_node_item(RTR("Change Type"), type_submenu, MENU_CHANGE_TYPE);
	column_menu->add_separator();
	column_menu->add_item(RTR("Insert Column Left"), MENU_INSERT_LEFT);
	column_menu->add_item(RTR("Insert Column Right"), MENU_INSERT_RIGHT);
	column_menu->add_item(RTR("Remove Column"), MENU_REMOVE);
	column_menu->add_separator();
	column_menu->add_item(RTR("Copy Column Name"), MENU_COPY_NAME);
	column_menu->add_separator();
	column_menu->add_item(RTR("Use as Row Header"), MENU_ROW_HEADER);
	column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTableGrid::_column_menu_id_pressed));
	add_child(column_menu, false, INTERNAL_MODE_BACK);
}

PopupMenu *DataTableGrid::get_column_menu() {
	if (!column_menu) {
		_build_column_menu();
	}
	return column_menu;
}

void DataTableGrid::_open_column_menu(int p_column, const Point2 &p_position) {
	get_column_menu();
	menu_column = p_column;
	const bool structure = editable && column_edit.has_flag(COLUMN_PERMISSION_STRUCTURE);
	auto enable = [&](int p_id, bool p_enabled) {
		column_menu->set_item_disabled(column_menu->get_item_index(p_id), !p_enabled);
	};
	enable(MENU_SORT_ASCENDING, sortable);
	enable(MENU_SORT_DESCENDING, sortable);
	enable(MENU_RENAME, _can_edit_header(COLUMN_PERMISSION_RENAME, p_column));
	enable(MENU_CHANGE_TYPE, _can_edit_header(COLUMN_PERMISSION_RETYPE, p_column));
	enable(MENU_INSERT_LEFT, structure);
	enable(MENU_INSERT_RIGHT, structure);
	enable(MENU_REMOVE, _can_edit_header(COLUMN_PERMISSION_STRUCTURE, p_column));
	enable(MENU_ROW_HEADER, editable && DataTable::is_key_type(table->get_column_type(p_column)) && table->get_key_column() != table->get_column_name(p_column));
	_fill_type_menu(type_submenu, p_column);
	column_menu->set_position(get_screen_position() + p_position);
	column_menu->reset_size();
	column_menu->popup();
}

void DataTableGrid::_column_menu_id_pressed(int p_id) {
	if (table.is_null() || menu_column < 0 || menu_column >= table->get_column_count()) {
		return;
	}
	switch (p_id) {
		case MENU_SORT_ASCENDING:
		case MENU_SORT_DESCENDING: {
			set_sort_column(menu_column);
			set_sort_order(p_id == MENU_SORT_ASCENDING ? DataTable::SORT_ORDER_ASCENDING : DataTable::SORT_ORDER_DESCENDING); // Emits sort_changed when only the order changes.
		} break;
		case MENU_RENAME: {
			begin_rename_column(menu_column);
		} break;
		case MENU_INSERT_LEFT:
		case MENU_INSERT_RIGHT: {
			const int at = p_id == MENU_INSERT_LEFT ? menu_column : menu_column + 1;
			if (apply_column_edit(at, COLUMN_ACTION_INSERT)) {
				callable_mp(this, &DataTableGrid::_begin_rename_inserted).call_deferred(at, inserted_column_name);
			}
		} break;
		case MENU_REMOVE: {
			apply_column_edit(menu_column, COLUMN_ACTION_REMOVE);
		} break;
		case MENU_COPY_NAME: {
			DisplayServer::get_singleton()->clipboard_set(table->get_column_name(menu_column));
		} break;
		case MENU_ROW_HEADER: {
			apply_column_edit(menu_column, COLUMN_ACTION_ROW_HEADER, true);
		} break;
		default:
			break; // Items of docks (ids from 100) are handled by the dock.
	}
}

bool DataTableGrid::begin_rename_column(int p_column) {
	ERR_FAIL_COND_V(table.is_null(), false);
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
	if (!_can_edit_header(COLUMN_PERMISSION_RENAME, p_column) || _get_title_height() == 0 || !is_inside_tree()) {
		return false;
	}
	cancel_cell_edit();
	_close_title_editor();
	const Rect2 content = _get_content_rect();
	const bool corner = p_column == _get_row_header_column();
	if (!corner && (_get_title_rect(p_column).position.x < content.position.x + _get_row_number_width() || _get_title_rect(p_column).get_end().x > content.get_end().x)) {
		h_scroll->set_value(_get_column_x(p_column) - _get_row_number_width());
	}
	title_edit_column = p_column;
	title_editor = memnew(LineEdit);
	title_editor->set_text(table->get_column_name(p_column));
	add_child(title_editor, false, INTERNAL_MODE_FRONT);
	_place_title_editor();
	title_editor->connect("text_submitted", callable_mp(this, &DataTableGrid::_title_editor_submitted));
	title_editor->connect(SceneStringName(focus_exited), callable_mp(this, &DataTableGrid::_title_editor_focus_exited));
	title_editor->grab_focus();
	title_editor->select_all();
	set_process_input(true);
	return true;
}

void DataTableGrid::_place_title_editor() {
	const Rect2 rect = title_edit_column == _get_row_header_column() ? _get_corner_rect() : _get_title_rect(title_edit_column);
	title_header_width = _get_row_number_width();
	title_editor->set_position(rect.position);
	title_editor->set_size(Size2(rect.size.x, MAX(rect.size.y, title_editor->get_combined_minimum_size().y)));
}

// Enter on a name that is empty or taken keeps the editor open and explains it; leaving the editor cancels then.
// A dock applies the insert when it gets the request, so the column may exist only now.
void DataTableGrid::_begin_rename_inserted(int p_column, const StringName &p_name) {
	if (table.is_valid() && p_column < table->get_column_count() && table->get_column_name(p_column) == p_name) {
		begin_rename_column(p_column);
	}
}

void DataTableGrid::_title_editor_submitted(const String &p_text) {
	const int column = title_edit_column;
	if (title_editor && table.is_valid() && column >= 0 && column < table->get_column_count()) {
		const String name = p_text.strip_edges();
		String problem;
		if (name.is_empty()) {
			problem = RTR("The name is empty.");
		} else if (name != String(table->get_column_name(column)) && table->find_column(name) >= 0) {
			problem = vformat(RTR("The table has a column \"%s\" already."), name);
		}
		if (!problem.is_empty()) {
			title_editor->set_tooltip_text(problem);
			title_editor->add_theme_color_override(SNAME("font_color"), theme_cache.title_invalid_color);
			return;
		}
	}
	_close_title_editor();
	if (column >= 0) {
		apply_column_edit(column, COLUMN_ACTION_RENAME, p_text);
	}
}

void DataTableGrid::_title_editor_focus_exited() {
	if (!title_editor) {
		return;
	}
	const String text = title_editor->get_text().strip_edges();
	if (table.is_valid() && title_edit_column >= 0 && title_edit_column < table->get_column_count() && text != String(table->get_column_name(title_edit_column)) && (text.is_empty() || table->find_column(text) >= 0)) {
		_close_title_editor();
		return;
	}
	_title_editor_submitted(title_editor->get_text());
}

void DataTableGrid::_close_title_editor() {
	if (!title_editor) {
		return;
	}
	LineEdit *editor = title_editor;
	title_editor = nullptr;
	title_edit_column = -1;
	set_process_input(cell_editor != nullptr);
	const bool had_focus = editor->has_focus();
	editor->hide();
	if (editor->is_inside_tree()) {
		editor->queue_free(); // May be inside a signal of the editor.
	} else {
		memdelete(editor);
	}
	if (had_focus && is_inside_tree()) {
		grab_focus();
	}
}

// Clipboard: tab-separated text, the format of spreadsheets.

void DataTableGrid::_copy_selection() const {
	if (table.is_null() || cursor_row < 0) {
		return;
	}
	int first_column = 0;
	int last_column = int(column_views.size()) - 1;
	PackedInt32Array view_rows;
	if (select_mode == SELECTION_KIND_CELLS) {
		const int view_a = get_view_row(anchor_row);
		const int view_b = get_view_row(cursor_row);
		for (int view_row = MIN(view_a, view_b); view_row <= MAX(view_a, view_b); view_row++) {
			view_rows.push_back(view_row);
		}
		first_column = MIN(anchor_column, cursor_column);
		last_column = MAX(anchor_column, cursor_column);
	} else {
		for (int row : get_selected_rows()) {
			view_rows.push_back(get_view_row(row));
		}
		view_rows.sort();
	}
	Array csv_rows;
	for (int view_row : view_rows) {
		const int row = get_table_row(view_row);
		PackedStringArray cells;
		for (int column = first_column; column <= last_column; column++) {
			// Plural forms copy as one line per form, unless `_get_cell_text()` is overridden.
			const Variant cell = table->has_cell(row, column) ? table->get_cell(row, column) : Variant();
			cells.push_back(cell.get_type() == Variant::PACKED_STRING_ARRAY && !GDVIRTUAL_IS_OVERRIDDEN(_get_cell_text) ? _data_table_grid_value_lines(cell) : _get_cell_text(row, column));
		}
		csv_rows.push_back(cells);
	}
	String text;
	for (int i = 0; i < csv_rows.size(); i++) {
		const PackedStringArray cells = csv_rows[i];
		Vector<String> row;
		for (const String &cell : cells) {
			row.push_back(cell);
		}
		text += CSVText::write_row(row, '\t');
	}
	DisplayServer::get_singleton()->clipboard_set(text);
}

// The text of a copied cell as a value: in the format of _get_cell_text() (also the name of an enum item).
bool DataTableGrid::_text_to_cell_value(int p_row, int p_column, const String &p_text, Variant &r_value, String *r_message) const {
	String message;
	const Error read = _read_cell_text(p_row, p_column, p_text, r_value, message);
	if (r_message) {
		*r_message = message;
	}
	if (read != ERR_SKIP) {
		return read == OK;
	}
	r_value = _parse_cell_text(p_row, p_column, p_text);
	if (r_value.get_type() != Variant::NIL) {
		return true;
	}
	if (table->get_column_type(p_column) == Variant::NIL && table->has_cell(p_row, p_column) && table->get_cell(p_row, p_column).get_type() == Variant::PACKED_STRING_ARRAY) {
		r_value = p_text.split("\n"); // Plural forms: one line per form.
		return true;
	}
	const ColumnView &view = column_views[p_column];
	if (view.has_enum) {
		const int index = view.enum_names.find(p_text);
		if (index >= 0) {
			r_value = view.enum_values[index];
			return true;
		}
	}
	return DataTable::text_to_type(table->get_column_type(p_column), p_text, r_value);
}

void DataTableGrid::_paste() {
	if (table.is_null() || cursor_row < 0 || cursor_column < 0) {
		return;
	}
	Vector<Vector<String>> parsed_rows;
	String error;
	int line = 0;
	if (CSVText::parse_rows(DisplayServer::get_singleton()->clipboard_get(), '\t', parsed_rows, error, line) != OK) {
		return;
	}
	Array csv_rows;
	for (const Vector<String> &parsed_row : parsed_rows) {
		PackedStringArray cells;
		for (const String &cell : parsed_row) {
			cells.push_back(cell);
		}
		csv_rows.push_back(cells);
	}
	int first_view_row = get_view_row(cursor_row);
	int first_column = cursor_column;
	if (select_mode == SELECTION_KIND_CELLS && anchor_row >= 0) {
		first_view_row = MIN(first_view_row, get_view_row(anchor_row));
		first_column = MIN(first_column, anchor_column);
	}
	// Convert everything first, then write and report once: one undo step for the whole paste.
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	PackedInt32Array refused_rows;
	PackedInt32Array refused_columns;
	PackedStringArray refused_texts;
	String refused_message; // Of the first one.
	const int row_count = _get_view_row_count();
	for (int i = 0; i < csv_rows.size() && first_view_row + i < row_count; i++) {
		const PackedStringArray cells = csv_rows[i];
		const int row = get_table_row(first_view_row + i);
		for (int j = 0; j < cells.size() && first_column + j < int(column_views.size()); j++) {
			const int column = first_column + j;
			if (!column_views[column].editable) {
				continue;
			}
			Variant value;
			String message;
			if (!_text_to_cell_value(row, column, cells[j], value, &message)) {
				if (!cells[j].is_empty()) { // Pasted values that fit are kept; the others are named once (R7).
					refused_message = refused_rows.is_empty() ? message : refused_message;
					refused_rows.push_back(row);
					refused_columns.push_back(column);
					refused_texts.push_back(cells[j]);
				}
				continue;
			}
			if (table->has_cell(row, column) && table->get_cell(row, column) == value) {
				continue;
			}
			rows.push_back(row);
			columns.push_back(column);
			values.push_back(value);
		}
	}
	if (!rows.is_empty()) {
		if (commit_edits) {
			for (int i = 0; i < rows.size(); i++) {
				table->set_cell(rows[i], columns[i], values[i]);
			}
		}
		emit_signal(SNAME("cells_pasted"), rows, columns, values);
	}
	if (!refused_rows.is_empty()) {
		emit_signal(SNAME("cells_refused"), refused_rows, refused_columns, refused_texts, refused_rows.size() == 1 && !refused_message.is_empty() ? refused_message : _describe_refused(refused_columns, refused_texts));
	}
}

// Input.

void DataTableGrid::_cycle_sort(int p_column) {
	if (sort_column != p_column) {
		sort_order = DataTable::SORT_ORDER_ASCENDING;
		set_sort_column(p_column);
	} else if (sort_order == DataTable::SORT_ORDER_ASCENDING) {
		set_sort_order(DataTable::SORT_ORDER_DESCENDING);
	} else {
		set_sort_column(SORT_COLUMN_NONE);
	}
}

void DataTableGrid::input(const Ref<InputEvent> &p_event) {
	// While a cell editor is open: Enter applies, Escape cancels, Tab applies and edits the next cell. Read
	// before the editor gets the key, because a LineEdit accepts Enter itself.
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || !is_inside_tree()) {
		return;
	}
	if (title_editor) {
		if (key->get_keycode() == Key::ESCAPE && get_viewport()->gui_get_focus_owner() == title_editor) {
			_close_title_editor();
			get_viewport()->set_input_as_handled();
		}
		return;
	}
	if (!cell_editor) {
		return;
	}
	Control *focus = get_viewport()->gui_get_focus_owner();
	if (!focus || (focus != cell_editor && !cell_editor->is_ancestor_of(focus))) {
		return;
	}
	const Key code = key->get_keycode();
	if (code == Key::ESCAPE) {
		cancel_cell_edit();
		get_viewport()->set_input_as_handled();
		return;
	}
	const bool enter = code == Key::ENTER || code == Key::KP_ENTER;
	if (enter && Object::cast_to<TextEdit>(cell_editor) && !key->is_command_or_control_pressed()) {
		return; // A new line.
	}
	if (!enter && code != Key::TAB) {
		return;
	}
	// Editors that apply typed text on submit or focus loss (SpinBox, EditorSpinSlider, script editors) report
	// it now, before the grid reads the value.
	if (SpinBox *spin = Object::cast_to<SpinBox>(cell_editor)) {
		spin->apply();
	}
	focus->release_focus();
	const int row = edit_row;
	const int column = edit_column;
	if (cell_editor) { // Unless the editor submitted itself on focus loss.
		finish_cell_edit();
	}
	grab_focus();
	get_viewport()->set_input_as_handled();
	if (code == Key::TAB) {
		const int step = key->is_shift_pressed() ? -1 : 1;
		for (int next = column + step; next >= 0 && next < int(column_views.size()); next += step) {
			if (column_views[next].editable) {
				edit_cell(row, next);
				break;
			}
		}
	}
}

// A press on a title, a cell, a row number or the empty area: sorting, selection, double click edits, bool
// boxes toggle. On touch, called on release of a tap.
bool DataTableGrid::_press_at(const Ref<InputEventMouseButton> &p_button) {
	const MouseButton index = p_button->get_button_index();
	const Point2 position = p_button->get_position();
	bool on_edge = false;
	const int title_column = _get_title_column_at(position, on_edge);
	if (title_column >= 0) {
		if (index == MouseButton::LEFT && column_types_visible && !on_edge && _can_edit_header(COLUMN_PERMISSION_RETYPE, title_column) && _get_title_layout(title_column).type.grow(2).has_point(position)) {
			_open_type_menu(title_column, position);
			return true;
		}
		if (index == MouseButton::LEFT && p_button->is_double_click() && begin_rename_column(title_column)) {
			return true;
		}
		if (index == MouseButton::LEFT && sortable) {
			_cycle_sort(title_column);
		}
		if (index == MouseButton::RIGHT && editable && (int(column_edit) & (COLUMN_PERMISSION_RENAME | COLUMN_PERMISSION_RETYPE | COLUMN_PERMISSION_STRUCTURE)) != 0) {
			_open_column_menu(title_column, position);
		}
		emit_signal(SNAME("column_title_clicked"), title_column, position, int(index));
		return true;
	}
	const int header_column = _get_row_header_column();
	if (header_column != -1 && index == MouseButton::LEFT && _get_corner_rect().has_point(position)) {
		// Corner: a click sorts by the keys, a double click renames the key column.
		if (p_button->is_double_click() && begin_rename_column(header_column)) {
			return true;
		}
		if (sortable) {
			_cycle_sort(header_column);
		}
		emit_signal(SNAME("column_title_clicked"), header_column, position, int(index));
		return true;
	}
	int view_row = -1;
	int column = -1;
	if (!_get_cell_at(position, view_row, column)) {
		const Rect2 content = _get_content_rect();
		if (content.has_point(position) && position.y >= content.position.y + _get_title_height()) {
			emit_signal(SNAME("empty_clicked"), position, int(index));
			return true;
		}
		return false;
	}
	const int row = get_table_row(view_row);
	if (column < 0) {
		// Row number or key: the whole row; a double click on a key edits it.
		if (header_column != -1 && index == MouseButton::LEFT && p_button->is_double_click() && edit_cell(row, header_column)) {
			return true;
		}
		if (select_mode == SELECTION_KIND_CELLS) {
			select_row(row);
		} else {
			_move_cursor(view_row, MAX(cursor_column, 0), p_button->is_shift_pressed(), p_button->is_command_or_control_pressed());
		}
		return true;
	}
	if (index == MouseButton::LEFT && p_button->is_double_click()) {
		if (!edit_cell(row, column)) {
			emit_signal(SNAME("cell_activated"), row, column);
		}
		return true;
	}
	if (index != MouseButton::LEFT && is_row_selected(row)) {
		if (cursor_row != row || cursor_column != column) {
			cursor_row = row;
			cursor_column = column;
			_emit_selection_changed();
		}
	} else {
		_move_cursor(view_row, column, p_button->is_shift_pressed(), p_button->is_command_or_control_pressed());
	}
	// A click on the box of a bool cell toggles it.
	if (index == MouseButton::LEFT && editable && column_views[column].editable && table->get_column_type(column) == Variant::BOOL && theme_cache.checked.is_valid()) {
		const Rect2 cell = _get_view_cell_rect(view_row, column);
		if (position.x < cell.position.x + theme_cache.h_separation + theme_cache.checked->get_width()) {
			edit_cell(row, column);
		}
	}
	emit_signal(SNAME("cell_clicked"), row, column, position, int(index));
	return true;
}

void DataTableGrid::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	if (table.is_null()) {
		return;
	}
	if (p_event->get_device() != InputEvent::DEVICE_ID_EMULATION) {
		// As Tree: drag scrolling only for real touch input (mouse events emulated from it).
		const Ref<InputEventScreenTouch> screen_touch = p_event;
		const Ref<InputEventScreenDrag> screen_drag = p_event;
		using_native_touch = screen_touch.is_valid() || screen_drag.is_valid();
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (touch_press.is_valid()) {
			const Vector2 delta = motion->get_position() - touch_press->get_position();
			const float dead_zone = MAX(float(GLOBAL_GET_CACHED(int, "gui/common/default_scroll_deadzone")), 8 * get_theme_default_base_scale());
			if (!touch_moved && delta.length() > dead_zone) {
				touch_moved = true;
			}
			if (touch_moved) {
				h_scroll->set_value(touch_from_scroll.x - delta.x);
				v_scroll->set_value(touch_from_scroll.y - delta.y);
				touch_speed = -motion->get_velocity();
			}
			accept_event();
			return;
		}
		if (resizing_column >= 0) {
			set_column_width(resizing_column, MAX(int(16 * get_theme_default_base_scale()), resize_from_width + int(motion->get_position().x - resize_from_x)));
			accept_event();
			return;
		}
		int view_row = -1;
		int column = -1;
		const int hovered = _get_cell_at(motion->get_position(), view_row, column) ? view_row : -1;
		if (hovered != hovered_view_row) {
			hovered_view_row = hovered;
			queue_redraw();
		}
		return;
	}

	const Ref<InputEventPanGesture> pan = p_event;
	if (pan.is_valid()) {
		v_scroll->set_value(v_scroll->get_value() + v_scroll->get_page() * pan->get_delta().y / 8);
		h_scroll->set_value(h_scroll->get_value() + h_scroll->get_page() * pan->get_delta().x / 8);
		accept_event();
		return;
	}

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (button->is_pressed() && (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_DOWN || index == MouseButton::WHEEL_LEFT || index == MouseButton::WHEEL_RIGHT)) {
			const float amount = _get_row_height() * 3 * (button->get_factor() > 0 ? button->get_factor() : 1.0f);
			const bool horizontal = index == MouseButton::WHEEL_LEFT || index == MouseButton::WHEEL_RIGHT || button->is_shift_pressed();
			const float direction = (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_LEFT) ? -1.0f : 1.0f;
			ScrollBar *scroll = horizontal ? static_cast<ScrollBar *>(h_scroll) : static_cast<ScrollBar *>(v_scroll);
			const double before = scroll->get_value();
			scroll->set_value(before + amount * direction);
			if (scroll->get_value() != before) {
				accept_event();
			}
			return;
		}
		if (!button->is_pressed()) {
			if (index == MouseButton::LEFT && touch_press.is_valid()) {
				const Ref<InputEventMouseButton> press = touch_press;
				touch_press.unref();
				if (!touch_moved) {
					_press_at(press);
				} else if (!touch_speed.is_zero_approx()) {
					touch_coasting = true;
					set_process_internal(true);
				}
				accept_event();
				return;
			}
			if (index == MouseButton::LEFT && resizing_column >= 0) {
				resizing_column = -1;
				accept_event();
			}
			return;
		}
		if (index != MouseButton::LEFT && index != MouseButton::RIGHT && index != MouseButton::MIDDLE) {
			return;
		}
		grab_focus();
		bool on_edge = false;
		const int title_column = _get_title_column_at(button->get_position(), on_edge);
		if (title_column >= 0 && on_edge && index == MouseButton::LEFT && column_edit.has_flag(COLUMN_PERMISSION_RESIZE)) {
			resizing_column = title_column;
			resize_from_x = button->get_position().x;
			resize_from_width = _get_column_x(title_column + 1) - _get_column_x(title_column);
			accept_event();
			return;
		}
		if (index == MouseButton::LEFT && using_native_touch && DisplayServer::get_singleton()->is_touchscreen_available()) {
			// A finger: scroll if it moves past the dead zone, else it is a tap (on release), also on the titles,
			// so a swipe does not sort.
			touch_press = button->duplicate();
			touch_from_scroll = Vector2(h_scroll->get_value(), v_scroll->get_value());
			touch_speed = Vector2();
			touch_moved = false;
			touch_coasting = false;
			set_process_internal(false);
			accept_event();
			return;
		}
		if (_press_at(button)) {
			accept_event();
		}
		return;
	}

	if (!p_event->is_pressed() || cell_editor) {
		return;
	}
	const int rows = _get_view_row_count();
	const int page_first = _get_page_first();
	const int page_last = _get_page_end() - 1;
	const int view_row = cursor_row >= 0 ? get_view_row(cursor_row) : -1;
	const int page = MAX(1, int((_get_content_rect().size.y - _get_title_height()) / _get_row_height()) - 1);
	const Ref<InputEventKey> key = p_event;
	const bool extend = key.is_valid() && key->is_shift_pressed();
	if (row_limit > 0 && key.is_valid() && key->is_command_or_control_pressed() && (key->get_keycode() == Key::PAGEUP || key->get_keycode() == Key::PAGEDOWN)) {
		// Ctrl+PageUp and Ctrl+PageDown step one page of rows (row_limit), PageUp and PageDown scroll or move inside the page.
		// Steps stay on the grid of whole pages (also when a script set an offset between): nothing after the last page.
		int offset = row_offset;
		if (key->get_keycode() == Key::PAGEUP) {
			offset = row_offset % row_limit != 0 ? row_offset / row_limit * row_limit : MAX(row_offset - row_limit, 0);
		} else if (int64_t(row_offset) / row_limit * row_limit + row_limit < rows) {
			offset = row_offset / row_limit * row_limit + row_limit;
		}
		if (offset != row_offset) {
			set_row_offset(offset);
		}
		accept_event();
		return;
	}
	if (select_mode == SELECTION_KIND_NONE) {
		// Nothing to select: the keys scroll.
		const double step = _get_row_height();
		if (p_event->is_action("ui_up")) {
			v_scroll->set_value(v_scroll->get_value() - step);
		} else if (p_event->is_action("ui_down")) {
			v_scroll->set_value(v_scroll->get_value() + step);
		} else if (p_event->is_action("ui_page_up")) {
			v_scroll->set_value(v_scroll->get_value() - v_scroll->get_page());
		} else if (p_event->is_action("ui_page_down")) {
			v_scroll->set_value(v_scroll->get_value() + v_scroll->get_page());
		} else if (p_event->is_action("ui_home")) {
			v_scroll->set_value(0);
		} else if (p_event->is_action("ui_end")) {
			v_scroll->set_value(v_scroll->get_max());
		} else {
			return;
		}
		accept_event();
		return;
	}
	if (page_first > page_last && (p_event->is_action("ui_up") || p_event->is_action("ui_down") || p_event->is_action("ui_page_up") || p_event->is_action("ui_page_down") || p_event->is_action("ui_home") || p_event->is_action("ui_end"))) {
		return; // No row on the page to move to.
	}
	if (p_event->is_action("ui_up")) {
		_move_cursor(CLAMP(view_row - 1, page_first, page_last), cursor_column, extend, false);
	} else if (p_event->is_action("ui_down")) {
		_move_cursor(CLAMP(view_row + 1, page_first, page_last), cursor_column, extend, false);
	} else if (p_event->is_action("ui_left")) {
		_move_cursor_column(cursor_column - 1, extend);
	} else if (p_event->is_action("ui_right")) {
		_move_cursor_column(cursor_column + 1, extend);
	} else if (p_event->is_action("ui_page_up")) {
		_move_cursor(CLAMP(view_row - page, page_first, page_last), cursor_column, extend, false);
	} else if (p_event->is_action("ui_page_down")) {
		_move_cursor(CLAMP(view_row + page, page_first, page_last), cursor_column, extend, false);
	} else if (p_event->is_action("ui_home")) {
		_move_cursor(page_first, cursor_column, extend, false);
	} else if (p_event->is_action("ui_end")) {
		_move_cursor(page_last, cursor_column, extend, false);
	} else if (p_event->is_action("ui_text_select_all")) {
		if (rows == 0 || select_mode == SELECTION_KIND_ROW || select_mode == SELECTION_KIND_NONE) {
			return;
		}
		if (select_mode == SELECTION_KIND_CELLS) {
			anchor_row = get_table_row(0);
			anchor_column = 0;
			cursor_row = get_table_row(rows - 1);
			cursor_column = int(column_views.size()) - 1;
		} else {
			_set_all_rows_selected(true);
		}
		queue_redraw();
		_emit_selection_changed();
	} else if (p_event->is_action("ui_copy")) {
		_copy_selection();
	} else if (p_event->is_action("ui_paste")) {
		if (!editable) {
			return;
		}
		_paste();
	} else if (p_event->is_action("ui_text_delete")) {
		request_rows_removal();
	} else if (key.is_valid() && key->get_keycode() == Key::INSERT) {
		if (!editable) {
			return;
		}
		emit_signal(SNAME("row_add_requested"), cursor_row >= 0 ? cursor_row + 1 : rows);
	} else if (cursor_column >= 0 && key.is_valid() && key->is_shift_pressed() && key->get_keycode() == Key::F2) {
		if (!begin_rename_column(cursor_column)) {
			return;
		}
	} else if (cursor_column >= 0 && key.is_valid() && ((key->get_keycode() == Key::MENU) || (key->is_shift_pressed() && key->get_keycode() == Key::F10))) {
		if (!editable || !(int(column_edit) & (COLUMN_PERMISSION_RENAME | COLUMN_PERMISSION_RETYPE | COLUMN_PERMISSION_STRUCTURE))) {
			return;
		}
		const Rect2 title = _get_title_rect(cursor_column);
		_open_column_menu(cursor_column, Point2(title.position.x, title.get_end().y));
	} else if (cursor_row >= 0 && cursor_column >= 0 && ((key.is_valid() && key->get_keycode() == Key::F2) || p_event->is_action("ui_accept"))) {
		if (!edit_cell(cursor_row, cursor_column)) {
			emit_signal(SNAME("cell_activated"), cursor_row, cursor_column);
		}
	} else {
		return;
	}
	accept_event();
}

String DataTableGrid::get_tooltip(const Point2 &p_pos) const {
	if (table.is_null()) {
		return Control::get_tooltip(p_pos);
	}
	bool on_edge = false;
	const int title_column = _get_title_column_at(p_pos, on_edge);
	if (title_column >= 0) {
		String tooltip = String(table->get_column_name(title_column)) + ": " + Variant::get_type_name(table->get_column_type(title_column));
		return tooltip;
	}
	const int header_column = _get_row_header_column();
	if (header_column != -1 && _get_corner_rect().has_point(p_pos)) {
		return vformat(RTR("Row keys: %s (click to sort, double click to rename)"), table->get_column_name(header_column));
	}
	int view_row = -1;
	int column = -1;
	if (header_column != -1 && _get_cell_at(p_pos, view_row, column) && column < 0) {
		const int row = get_table_row(view_row);
		if (_is_duplicate_key(row, header_column)) {
			return vformat(RTR("The key \"%s\" is used by an earlier row too."), _get_row_header_text(row, header_column));
		}
		if (_is_key_cut(row, header_column)) {
			return _get_row_header_text(row, header_column);
		}
	}
	if (_get_cell_at(p_pos, view_row, column) && column >= 0) {
		const int row = get_table_row(view_row);
		const String custom = _get_cell_tooltip(row, column);
		if (!custom.is_empty()) {
			return custom;
		}
		const Variant value = table->has_cell(row, column) ? table->get_cell(row, column) : Variant();
		const String text = value.get_type() == Variant::PACKED_STRING_ARRAY ? _data_table_grid_value_lines(value) : _get_cell_text(row, column);
		if (!text.is_empty()) {
			return text;
		}
	}
	return Control::get_tooltip(p_pos);
}

Control::CursorShape DataTableGrid::get_cursor_shape(const Point2 &p_pos) const {
	bool on_edge = false;
	if (resizing_column >= 0 || (_get_title_column_at(p_pos, on_edge) >= 0 && on_edge && column_edit.has_flag(COLUMN_PERMISSION_RESIZE))) {
		return CURSOR_HSIZE;
	}
	return Control::get_cursor_shape(p_pos);
}

Size2 DataTableGrid::get_minimum_size() const {
	Size2 size = theme_cache.panel_style.is_valid() ? theme_cache.panel_style->get_minimum_size() : Size2();
	size.y += _get_title_height() + _get_row_height();
	if (h_scroll->is_visible()) {
		// The scrollbar sits below the last row; without its height the first row would be drawn under it.
		size.y += h_scroll->get_combined_minimum_size().y;
	}
	return size;
}

// Properties.

void DataTableGrid::set_table(const Ref<DataTable> &p_table) {
	if (table == p_table) {
		return;
	}
	cancel_cell_edit();
	if (table.is_valid()) {
		table->disconnect(SNAME("cells_changed"), callable_mp(this, &DataTableGrid::_table_cells_changed));
		table->disconnect(SNAME("rows_inserted"), callable_mp(this, &DataTableGrid::_table_rows_inserted));
		table->disconnect(SNAME("rows_removed"), callable_mp(this, &DataTableGrid::_table_rows_removed));
		table->disconnect(SNAME("columns_changed"), callable_mp(this, &DataTableGrid::_table_columns_changed));
	}
	table = p_table;
	column_views.clear();
	selected_rows.clear();
	extent_first = -1;
	row_total = 0;
	row_hidden.clear();
	hidden_count = 0;
	cursor_row = -1;
	cursor_column = -1;
	anchor_row = -1;
	anchor_column = -1;
	hovered_view_row = -1;
	if (table.is_valid()) {
		table->connect(SNAME("cells_changed"), callable_mp(this, &DataTableGrid::_table_cells_changed));
		table->connect(SNAME("rows_inserted"), callable_mp(this, &DataTableGrid::_table_rows_inserted));
		table->connect(SNAME("rows_removed"), callable_mp(this, &DataTableGrid::_table_rows_removed));
		table->connect(SNAME("columns_changed"), callable_mp(this, &DataTableGrid::_table_columns_changed));
		row_total = table->get_row_count();
	}
	extent_first = -1;
	sort_dirty = true; // The order of the old table ends before a page is measured.
	_clamp_row_range();
	v_scroll->set_value(0);
	h_scroll->set_value(0);
	_table_columns_changed();
	update_minimum_size();
}

void DataTableGrid::set_editable(bool p_editable) {
	editable = p_editable;
	if (!editable) {
		cancel_cell_edit();
	}
}

void DataTableGrid::set_select_mode(SelectionKind p_mode) {
	ERR_FAIL_INDEX(int(p_mode), SELECTION_KIND_NONE + 1);
	if (select_mode == p_mode) {
		return;
	}
	select_mode = p_mode;
	_set_all_rows_selected(false);
	anchor_row = cursor_row;
	anchor_column = cursor_column;
	if (select_mode == SELECTION_KIND_NONE) {
		cursor_row = -1;
		cursor_column = -1;
		anchor_row = -1;
		anchor_column = -1;
	} else if (select_mode != SELECTION_KIND_CELLS && cursor_row >= 0) {
		_set_row_selected(cursor_row, true);
	}
	queue_redraw();
}

void DataTableGrid::set_commit_edits(bool p_commit) {
	commit_edits = p_commit;
}

void DataTableGrid::set_sortable(bool p_sortable) {
	sortable = p_sortable;
}

void DataTableGrid::set_row_header(RowHeaderMode p_row_header) {
	ERR_FAIL_INDEX(int(p_row_header), ROW_HEADER_NONE + 1);
	row_header = p_row_header;
	if (cursor_column >= 0) {
		cursor_column = _skip_header_column(cursor_column, 1);
	}
	_queue_layout();
	_update_scrollbars();
	queue_redraw();
}

void DataTableGrid::set_column_titles_visible(bool p_visible) {
	column_titles_visible = p_visible;
	_update_scrollbars();
	update_minimum_size();
	queue_redraw();
}

void DataTableGrid::set_absent_text(const String &p_text) {
	absent_text = p_text;
	queue_redraw();
}

void DataTableGrid::reset_auto_column_widths() {
	for (ColumnView &view : column_views) {
		view.auto_width = -1;
	}
	_queue_layout();
	queue_redraw();
}

void DataTableGrid::set_column_types_visible(bool p_visible) {
	column_types_visible = p_visible;
	reset_auto_column_widths();
	_update_scrollbars();
	queue_redraw();
}

void DataTableGrid::set_sort_column(int p_column) {
	ERR_FAIL_COND(p_column < SORT_COLUMN_NONE);
	cancel_cell_edit();
	const bool changed = sort_column != p_column;
	sort_column = p_column;
	sort_dirty = true;
	if (_is_page()) {
		_queue_layout(); // Other keys in the row header.
	}
	extent_first = -1;
	queue_accessibility_update();
	text_cache.clear();
	queue_redraw();
	if (changed) {
		emit_signal(SNAME("sort_changed"));
	}
}

void DataTableGrid::set_sort_order(DataTable::SortOrder p_order) {
	ERR_FAIL_INDEX(int(p_order), DataTable::SORT_ORDER_DESCENDING + 1);
	cancel_cell_edit();
	const bool changed = sort_order != p_order;
	sort_order = p_order;
	sort_dirty = true;
	if (_is_page()) {
		_queue_layout(); // Other keys in the row header.
	}
	extent_first = -1;
	queue_accessibility_update();
	queue_redraw();
	if (changed) {
		emit_signal(SNAME("sort_changed"));
	}
}

void DataTableGrid::set_column_edit(BitField<ColumnPermission> p_edit) {
	column_edit = p_edit;
	if (title_editor && !_can_edit_header(COLUMN_PERMISSION_RENAME, title_edit_column)) {
		_close_title_editor();
	}
	queue_redraw();
}

void DataTableGrid::set_column_width(int p_column, int p_width) {
	ERR_FAIL_INDEX(p_column, int(column_views.size()));
	column_views[p_column].width = MAX(0, p_width);
	layout_dirty = true;
	_update_scrollbars();
	_place_cell_editor();
	queue_redraw();
}

void DataTableGrid::set_column_expand(int p_column, bool p_expand) {
	ERR_FAIL_INDEX(p_column, int(column_views.size()));
	column_views[p_column].expand = p_expand;
	layout_dirty = true;
	_place_cell_editor();
	queue_redraw();
}

bool DataTableGrid::is_column_expand(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
	return column_views[p_column].expand;
}

void DataTableGrid::set_column_editable(int p_column, bool p_editable) {
	ERR_FAIL_INDEX(p_column, int(column_views.size()));
	column_views[p_column].editable = p_editable;
	if (!p_editable && edit_column == p_column) {
		cancel_cell_edit();
	}
}

bool DataTableGrid::is_column_editable(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, int(column_views.size()), false);
	return column_views[p_column].editable;
}

void DataTableGrid::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_table", "table"), &DataTableGrid::set_table);
	ClassDB::bind_method(D_METHOD("get_table"), &DataTableGrid::get_table);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &DataTableGrid::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &DataTableGrid::is_editable);
	ClassDB::bind_method(D_METHOD("set_select_mode", "mode"), &DataTableGrid::set_select_mode);
	ClassDB::bind_method(D_METHOD("get_select_mode"), &DataTableGrid::get_select_mode);
	ClassDB::bind_method(D_METHOD("set_commit_edits", "commit"), &DataTableGrid::set_commit_edits);
	ClassDB::bind_method(D_METHOD("is_commit_edits"), &DataTableGrid::is_commit_edits);
	ClassDB::bind_method(D_METHOD("set_row_offset", "offset"), &DataTableGrid::set_row_offset);
	ClassDB::bind_method(D_METHOD("get_row_offset"), &DataTableGrid::get_row_offset);
	ClassDB::bind_method(D_METHOD("set_row_limit", "limit"), &DataTableGrid::set_row_limit);
	ClassDB::bind_method(D_METHOD("get_row_limit"), &DataTableGrid::get_row_limit);
	ClassDB::bind_method(D_METHOD("set_row_number_offset", "offset"), &DataTableGrid::set_row_number_offset);
	ClassDB::bind_method(D_METHOD("get_row_number_offset"), &DataTableGrid::get_row_number_offset);
	ClassDB::bind_method(D_METHOD("set_sortable", "sortable"), &DataTableGrid::set_sortable);
	ClassDB::bind_method(D_METHOD("is_sortable"), &DataTableGrid::is_sortable);
	ClassDB::bind_method(D_METHOD("set_row_header", "row_header"), &DataTableGrid::set_row_header);
	ClassDB::bind_method(D_METHOD("get_row_header"), &DataTableGrid::get_row_header);
	ClassDB::bind_method(D_METHOD("set_column_titles_visible", "visible"), &DataTableGrid::set_column_titles_visible);
	ClassDB::bind_method(D_METHOD("is_column_titles_visible"), &DataTableGrid::is_column_titles_visible);
	ClassDB::bind_method(D_METHOD("set_column_types_visible", "visible"), &DataTableGrid::set_column_types_visible);
	ClassDB::bind_method(D_METHOD("is_column_types_visible"), &DataTableGrid::is_column_types_visible);
	ClassDB::bind_method(D_METHOD("set_sort_column", "column"), &DataTableGrid::set_sort_column);
	ClassDB::bind_method(D_METHOD("get_sort_column"), &DataTableGrid::get_sort_column);
	ClassDB::bind_method(D_METHOD("set_sort_order", "order"), &DataTableGrid::set_sort_order);
	ClassDB::bind_method(D_METHOD("get_sort_order"), &DataTableGrid::get_sort_order);
	ClassDB::bind_method(D_METHOD("set_column_edit", "edit"), &DataTableGrid::set_column_edit);
	ClassDB::bind_method(D_METHOD("get_column_edit"), &DataTableGrid::get_column_edit);

	ClassDB::bind_method(D_METHOD("set_filter_text", "text"), &DataTableGrid::set_filter_text);
	ClassDB::bind_method(D_METHOD("get_filter_text"), &DataTableGrid::get_filter_text);
	ClassDB::bind_method(D_METHOD("set_filter_column", "column"), &DataTableGrid::set_filter_column);
	ClassDB::bind_method(D_METHOD("get_filter_column"), &DataTableGrid::get_filter_column);
	ClassDB::bind_method(D_METHOD("set_filter_case_sensitive", "sensitive"), &DataTableGrid::set_filter_case_sensitive);
	ClassDB::bind_method(D_METHOD("is_filter_case_sensitive"), &DataTableGrid::is_filter_case_sensitive);
	ClassDB::bind_method(D_METHOD("set_filter", "text", "column"), &DataTableGrid::set_filter, DEFVAL(FILTER_ALL_COLUMNS));
	ClassDB::bind_method(D_METHOD("get_shown_row_count"), &DataTableGrid::get_shown_row_count);

	ClassDB::bind_method(D_METHOD("apply_column_edit", "column", "action", "value"), &DataTableGrid::apply_column_edit, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("begin_rename_column", "column"), &DataTableGrid::begin_rename_column);
	ClassDB::bind_method(D_METHOD("get_column_menu"), &DataTableGrid::get_column_menu);
	ClassDB::bind_method(D_METHOD("get_column_menu_column"), &DataTableGrid::get_column_menu_column);

	ClassDB::bind_method(D_METHOD("set_column_width", "column", "width"), &DataTableGrid::set_column_width);
	ClassDB::bind_method(D_METHOD("get_column_width", "column"), &DataTableGrid::get_column_width);
	ClassDB::bind_method(D_METHOD("set_column_expand", "column", "expand"), &DataTableGrid::set_column_expand);
	ClassDB::bind_method(D_METHOD("is_column_expand", "column"), &DataTableGrid::is_column_expand);
	ClassDB::bind_method(D_METHOD("set_column_editable", "column", "editable"), &DataTableGrid::set_column_editable);
	ClassDB::bind_method(D_METHOD("is_column_editable", "column"), &DataTableGrid::is_column_editable);

	ClassDB::bind_method(D_METHOD("get_view_row", "row"), &DataTableGrid::get_view_row);
	ClassDB::bind_method(D_METHOD("get_table_row", "view_row"), &DataTableGrid::get_table_row);
	ClassDB::bind_method(D_METHOD("get_selected_rows"), &DataTableGrid::get_selected_rows);
	ClassDB::bind_method(D_METHOD("get_selected_row_count"), &DataTableGrid::get_selected_row_count);
	ClassDB::bind_method(D_METHOD("get_selected_cell"), &DataTableGrid::get_selected_cell);
	ClassDB::bind_method(D_METHOD("is_row_selected", "row"), &DataTableGrid::is_row_selected);
	ClassDB::bind_method(D_METHOD("select_cell", "row", "column"), &DataTableGrid::select_cell);
	ClassDB::bind_method(D_METHOD("select_row", "row", "single"), &DataTableGrid::select_row, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("deselect_all"), &DataTableGrid::deselect_all);
	ClassDB::bind_method(D_METHOD("ensure_cell_visible", "row", "column"), &DataTableGrid::ensure_cell_visible);
	ClassDB::bind_method(D_METHOD("get_cell_rect", "row", "column"), &DataTableGrid::get_cell_rect);

	ClassDB::bind_method(D_METHOD("edit_cell", "row", "column"), &DataTableGrid::edit_cell);
	ClassDB::bind_method(D_METHOD("submit_cell_edit", "value"), &DataTableGrid::submit_cell_edit);
	ClassDB::bind_method(D_METHOD("cancel_cell_edit"), &DataTableGrid::cancel_cell_edit);
	ClassDB::bind_method(D_METHOD("is_editing"), &DataTableGrid::is_editing);
	ClassDB::bind_method(D_METHOD("set_cell_edit_value", "value"), &DataTableGrid::set_cell_edit_value);
	ClassDB::bind_method(D_METHOD("get_cell_edit_value"), &DataTableGrid::get_cell_edit_value);

	GDVIRTUAL_BIND(_create_cell_editor, "row", "column");
	GDVIRTUAL_BIND(_get_cell_background_color, "row", "column");
	GDVIRTUAL_BIND(_get_cell_font_color, "row", "column");
	GDVIRTUAL_BIND(_get_cell_tooltip, "row", "column");
	GDVIRTUAL_BIND(_get_cell_text, "row", "column");
	GDVIRTUAL_BIND(_parse_cell_text, "row", "column", "text");
	GDVIRTUAL_BIND(_filter_row, "row", "text", "column");
	GDVIRTUAL_BIND(_get_drop_value, "row", "column", "data");
	GDVIRTUAL_BIND(_get_column_types, "column");

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "table", PROPERTY_HINT_RESOURCE_TYPE, DataTable::get_class_static()), "set_table", "get_table");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "select_mode", PROPERTY_HINT_ENUM, "Row,Rows,Cells,None"), "set_select_mode", "get_select_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "commit_edits"), "set_commit_edits", "is_commit_edits");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sortable"), "set_sortable", "is_sortable");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sort_column", PROPERTY_HINT_RANGE, "-1,1024,1,or_greater"), "set_sort_column", "get_sort_column");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sort_order", PROPERTY_HINT_ENUM, "Ascending,Descending"), "set_sort_order", "get_sort_order");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "row_offset", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater"), "set_row_offset", "get_row_offset");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "row_limit", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater"), "set_row_limit", "get_row_limit");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "row_number_offset", PROPERTY_HINT_RANGE, "0,2147483647,1"), "set_row_number_offset", "get_row_number_offset");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "row_header", PROPERTY_HINT_ENUM, "Auto,Numbers,Key,None"), "set_row_header", "get_row_header");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "column_titles_visible"), "set_column_titles_visible", "is_column_titles_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "column_types_visible"), "set_column_types_visible", "is_column_types_visible");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "column_edit", PROPERTY_HINT_FLAGS, "Rename:1,Retype:2,Structure:4,Resize:8"), "set_column_edit", "get_column_edit");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "filter_text"), "set_filter_text", "get_filter_text");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "filter_column", PROPERTY_HINT_RANGE, "-1,1024,1,or_greater"), "set_filter_column", "get_filter_column");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "filter_case_sensitive"), "set_filter_case_sensitive", "is_filter_case_sensitive");

	ADD_SIGNAL(MethodInfo("cell_edited", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("cell_activated", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column")));
	ADD_SIGNAL(MethodInfo("cell_clicked", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::VECTOR2, "at_position"), PropertyInfo(Variant::INT, "mouse_button_index")));
	ADD_SIGNAL(MethodInfo("cells_refused", PropertyInfo(Variant::PACKED_INT32_ARRAY, "rows"), PropertyInfo(Variant::PACKED_INT32_ARRAY, "columns"), PropertyInfo(Variant::PACKED_STRING_ARRAY, "texts"), PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("cells_pasted", PropertyInfo(Variant::PACKED_INT32_ARRAY, "rows"), PropertyInfo(Variant::PACKED_INT32_ARRAY, "columns"), PropertyInfo(Variant::ARRAY, "values")));
	ADD_SIGNAL(MethodInfo("empty_clicked", PropertyInfo(Variant::VECTOR2, "at_position"), PropertyInfo(Variant::INT, "mouse_button_index")));
	ADD_SIGNAL(MethodInfo("selection_changed"));
	ADD_SIGNAL(MethodInfo("sort_changed"));
	ADD_SIGNAL(MethodInfo("column_title_clicked", PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::VECTOR2, "at_position"), PropertyInfo(Variant::INT, "mouse_button_index")));
	ADD_SIGNAL(MethodInfo("rows_removal_requested", PropertyInfo(Variant::PACKED_INT32_ARRAY, "rows")));
	ADD_SIGNAL(MethodInfo("row_add_requested", PropertyInfo(Variant::INT, "row")));
	ADD_SIGNAL(MethodInfo("row_drop_requested", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("column_edit_requested", PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::INT, "action", PROPERTY_HINT_ENUM, "Rename,Retype,Insert,Remove,Row Header"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("filter_changed"));
	ADD_SIGNAL(MethodInfo("row_range_changed"));

	BIND_ENUM_CONSTANT(ROW_HEADER_AUTO);
	BIND_ENUM_CONSTANT(ROW_HEADER_NUMBERS);
	BIND_ENUM_CONSTANT(ROW_HEADER_KEY);
	BIND_ENUM_CONSTANT(ROW_HEADER_NONE);

	BIND_ENUM_CONSTANT(SELECTION_KIND_ROW);
	BIND_ENUM_CONSTANT(SELECTION_KIND_ROWS);
	BIND_ENUM_CONSTANT(SELECTION_KIND_CELLS);
	BIND_ENUM_CONSTANT(SELECTION_KIND_NONE);
	BIND_ENUM_CONSTANT(COLUMN_ACTION_RENAME);
	BIND_ENUM_CONSTANT(COLUMN_ACTION_RETYPE);
	BIND_ENUM_CONSTANT(COLUMN_ACTION_INSERT);
	BIND_ENUM_CONSTANT(COLUMN_ACTION_REMOVE);
	BIND_ENUM_CONSTANT(COLUMN_ACTION_ROW_HEADER);
	BIND_BITFIELD_FLAG(COLUMN_PERMISSION_NONE);
	BIND_BITFIELD_FLAG(COLUMN_PERMISSION_RENAME);
	BIND_BITFIELD_FLAG(COLUMN_PERMISSION_RETYPE);
	BIND_BITFIELD_FLAG(COLUMN_PERMISSION_STRUCTURE);
	BIND_BITFIELD_FLAG(COLUMN_PERMISSION_RESIZE);
	BIND_CONSTANT(SORT_COLUMN_NONE);
	BIND_CONSTANT(FILTER_ALL_COLUMNS);

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, panel_style, "panel");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, focus_style, "focus");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, title_button_style, "title_button_normal");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, hovered_style, "hovered");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, selected_style, "selected");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, selected_focus_style, "selected_focus");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, cursor_style, "cursor");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, cursor_unfocused_style, "cursor_unfocused");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableGrid, title_type_chip_style, "title_type_chip");

	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, DataTableGrid, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, DataTableGrid, font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, DataTableGrid, title_button_font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, DataTableGrid, title_button_font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, DataTableGrid, absent_font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, font_selected_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, font_disabled_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, title_button_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, title_type_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, guide_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, row_stripe_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, row_header_duplicate_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DataTableGrid, title_invalid_color);

	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, DataTableGrid, checked);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, DataTableGrid, unchecked);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, DataTableGrid, sort_ascending);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, DataTableGrid, sort_descending);

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, DataTableGrid, h_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, DataTableGrid, row_header_max_width);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, DataTableGrid, v_separation);
}

DataTableGrid::DataTableGrid() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_default_cursor_shape(CURSOR_ARROW);
	h_scroll = memnew(HScrollBar);
	v_scroll = memnew(VScrollBar);
	h_scroll->hide();
	v_scroll->hide();
	add_child(h_scroll, false, INTERNAL_MODE_FRONT);
	add_child(v_scroll, false, INTERNAL_MODE_FRONT);
	h_scroll->connect(SceneStringName(value_changed), callable_mp(this, &DataTableGrid::_scroll_changed));
	v_scroll->connect(SceneStringName(value_changed), callable_mp(this, &DataTableGrid::_scroll_changed));
}
