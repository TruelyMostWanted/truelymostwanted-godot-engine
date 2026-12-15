/**************************************************************************/
/*  data_table_container.cpp                                              */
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

#include "data_table_container.h"

#include "core/input/input_event.h"
#include "core/io/data_table.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_load_task.h"
#include "core/io/data_table_reader.h"
#include "core/io/data_table_view.h"
#include "core/io/number_text.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/text_edit.h"
#include "scene/main/timer.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "scene/theme/theme_db.h"

UndoRedo *DataTableContainer::_get_undo_redo() const {
	return Object::cast_to<UndoRedo>(ObjectDB::get_instance(undo_redo_id));
}

// The container changes the table itself when there is a history, or when the grid commits (without a history
// the grid still writes cells; the container adds and removes rows). A dock turns commit_edits off and answers the
// grid's signals itself.
bool DataTableContainer::_applies_edits() const {
	return _get_undo_redo() || grid->is_commit_edits();
}

// The history was freed before it was removed: give commit_edits back. True if that happened now, so the caller
// applies the edit the grid only reported.
bool DataTableContainer::_sync_commit() {
	if (took_commit && !_get_undo_redo()) {
		grid->set_commit_edits(true);
		took_commit = false;
		return true;
	}
	return false;
}

// Parts.

void DataTableContainer::_update_parts() {
	toolbar->set_visible(toolbar_visible);
	search->set_visible(search_visible);
	status_bar->set_visible(status_bar_visible);
	add_button->set_visible(toolbar_buttons.has_flag(TOOLBAR_ADD_ROW));
	remove_button->set_visible(toolbar_buttons.has_flag(TOOLBAR_REMOVE_ROWS));
	undo_button->set_visible(toolbar_buttons.has_flag(TOOLBAR_UNDO));
	redo_button->set_visible(toolbar_buttons.has_flag(TOOLBAR_REDO));
	update_minimum_size();
	queue_sort();
}

static String _format_count(int p_count) {
	return DataTableGrid::format_count(p_count);
}

String DataTableContainer::_get_status_text() const {
	String text;
	if (GDVIRTUAL_CALL(_get_status_text, text)) {
		return text;
	}
	const Ref<DataTable> table = grid->get_table();
	if (view.is_valid()) {
		const String file = view->get_path().get_file();
		const int percent = int(view->get_progress() * 100);
		switch (view->get_state()) {
			case DataTableView::STATE_INDEXING:
				return vformat(RTR("Indexing %s  %d%%"), file, percent);
			case DataTableView::STATE_SCANNING:
				return vformat(RTR("Scanning %s  %d%%"), file, percent);
			case DataTableView::STATE_ERROR:
				return vformat(RTR("Cannot read %s"), file);
			default:
				break;
		}
		return vformat(RTR("%s rows, %s selected, paged: %s over the %s budget"), _format_count(view->get_row_count()), _format_count(grid->get_selected_row_count()), String::humanize_size(view_estimate), String::humanize_size(DataTableView::get_memory_budget()));
	}
	if (is_loading() && load_task->is_reading_file()) {
		return vformat(RTR("Reading %s"), load_file);
	}
	if (is_loading()) {
		return vformat(RTR("Loading %s  %s rows  %d%%"), load_file, _format_count(table.is_valid() ? table->get_row_count() : 0), int(load_task->get_progress() * 100));
	}
	const int selected = grid->get_selected_row_count();
	const int on_page = grid->get_selected_row_count_on_page();
	const String shown = _format_count(grid->get_shown_row_count());
	const String total = _format_count(table.is_valid() ? table->get_row_count() : 0);
	if (on_page < selected) {
		return vformat(RTR("%s / %s rows, %s selected (%s on this page)"), shown, total, _format_count(selected), _format_count(on_page));
	}
	return vformat(RTR("%s / %s rows, %s selected"), shown, total, _format_count(selected));
}

void DataTableContainer::_update_status() {
	const String text = _get_status_text();
	if (status_label->get_text() != text) {
		status_label->set_text(text);
		status_label->set_tooltip_text(text);
		_update_status_text_width();
	}
	const Ref<DataTable> table = grid->get_table();
	empty_label->set_text(!empty_text.is_empty() ? empty_text : (table.is_valid() ? RTR("No rows") : RTR("No table")));
	empty_label->set_visible(table.is_null() || table->get_row_count() == 0);
}

// The paging bar collapses by the width of the text, so it is measured here and not on every layout.
void DataTableContainer::_update_status_text_width() {
	const Ref<Font> font = status_label->get_theme_font(SceneStringName(font));
	const float width = font->get_string_size(status_label->get_text(), HORIZONTAL_ALIGNMENT_LEFT, -1, status_label->get_theme_font_size(SceneStringName(font_size))).width + 1;
	if (width != status_text_width) {
		status_text_width = width;
		queue_sort();
	}
}

void DataTableContainer::_filter_changed() {
	_update_paging(); // Before the status: it counts the selection on the page.
	_update_status();
}

void DataTableContainer::_table_rows_changed(int p_row, int p_count) {
	_update_status();
	_update_paging();
}

// Paging.

int DataTableContainer::calculate_page_count(int p_rows, int p_page_size) {
	return p_page_size > 0 ? MAX(1, int((int64_t(p_rows) + p_page_size - 1) / p_page_size)) : 1;
}

int DataTableContainer::get_page_count() const {
	if (view.is_valid()) {
		return view->get_page_count();
	}
	return calculate_page_count(grid->get_shown_row_count(), page_size);
}

int DataTableContainer::get_page() const {
	if (view.is_valid()) {
		return view->get_page();
	}
	return page_size > 0 ? grid->get_row_offset() / page_size : 0;
}

// Applies page_size to the grid and keeps the page inside the shown rows; after rows or the filter changed.
void DataTableContainer::_update_paging() {
	if (view.is_valid()) {
		// The grid shows the whole page table; the view reads the page.
		grid->set_row_range(0, 0);
		grid->set_row_number_offset(view->get_page() * view->get_page_size());
		_update_page_bar();
		return;
	}
	const int rows = grid->get_shown_row_count();
	const int offset = page_size > 0 ? MIN(grid->get_row_offset() / page_size, calculate_page_count(rows, page_size) - 1) * page_size : 0;
	grid->set_row_range(offset, page_size);
	_update_page_bar();
}

// Width of the paging bar with the parts of p_level: 0 all, 1 without the page size list, 2 also without first and last.
float DataTableContainer::_get_page_bar_width(int p_level) const {
	const float separation = page_bar->get_theme_constant(SNAME("separation"));
	float width = 0;
	int count = 0;
	const auto add = [&](const Control *p_control) {
		width += p_control->get_combined_minimum_size().width;
		count++;
	};
	if (p_level < 2) {
		add(page_first_button);
	}
	add(page_prev_button);
	add(page_label);
	add(page_next_button);
	if (p_level < 2) {
		add(page_last_button);
	}
	if (p_level < 1) {
		add(page_size_button);
	}
	return width + separation * (count - 1);
}

// The status text keeps the room it needs; the paging bar gives way when the width is short (the page size list first, then
// first and last), then the message clips.
void DataTableContainer::_update_status_widths(float p_width) {
	const float separation = status_bar->get_theme_constant(SNAME("separation"));
	const float text_width = status_text_width;
	float rest = message_label->get_minimum_size().width + separation;
	if (goto_edit->is_visible()) {
		rest += goto_edit->get_combined_minimum_size().width + separation;
	}
	if (page_bar->is_visible()) {
		int level = 2;
		for (int i = 0; i < 2; i++) {
			if (text_width + rest + separation + _get_page_bar_width(i) <= p_width) {
				level = i;
				break;
			}
		}
		page_first_button->set_visible(level < 2);
		page_last_button->set_visible(level < 2);
		page_size_button->set_visible(level < 1);
		rest += separation + _get_page_bar_width(level);
	}
	status_label->set_custom_minimum_size(Size2(CLAMP(p_width - rest, 0.0f, text_width), 0));
}

// 100, 500, 1,000 and All, with the number format of the status line.
void DataTableContainer::_update_page_size_items() {
	for (int i = 0; i < page_size_button->get_item_count(); i++) {
		const int id = page_size_button->get_item_id(i);
		page_size_button->set_item_text(i, id > 0 ? _format_count(id) : RTR("All"));
	}
}

void DataTableContainer::_update_page_bar() {
	const bool paged = view.is_valid();
	const int rows = paged ? view->get_row_count() : grid->get_shown_row_count();
	const int shown_size = paged ? view->get_page_size() : page_size;
	const int first = paged ? view->get_page() * shown_size : (page_size > 0 ? grid->get_row_offset() : 0);
	const int last = shown_size > 0 ? MIN(first + shown_size, rows) : rows;
	const int pages = paged ? view->get_page_count() : calculate_page_count(rows, page_size);
	const int page = get_page();
	const String range = rows == 0 ? String("0 / 0") : vformat(String(U"%s\u2013%s / %s"), _format_count(first + 1), _format_count(last), _format_count(rows));
	if (page_label->get_text() != range) {
		page_label->set_text(range);
	}
	page_first_button->set_disabled(page == 0);
	page_prev_button->set_disabled(page == 0);
	page_next_button->set_disabled(page >= pages - 1);
	page_last_button->set_disabled(page >= pages - 1);
	int index = page_size_button->get_item_index(paged ? shown_size : page_size);
	if (index < 0) {
		page_size_button->add_item(_format_count(paged ? shown_size : page_size), paged ? shown_size : page_size); // A size set by a script.
		index = page_size_button->get_item_count() - 1;
	}
	page_size_button->select(index);
	const int all_index = page_size_button->get_item_index(0);
	if (all_index >= 0) {
		// A paged file is over the memory budget: all rows in one page would read the whole file.
		page_size_button->set_item_disabled(all_index, paged);
	}
	// Worth showing when a page can be shorter than the table, or already is.
	page_bar->set_visible(rows > 100 || paged);
}

void DataTableContainer::set_page_size(int p_size) {
	ERR_FAIL_COND(p_size < 0);
	page_size = p_size;
	if (view.is_valid()) {
		view->set_page_size(p_size > 0 ? p_size : DataTableView::DEFAULT_PAGE_SIZE);
	}
	_update_paging();
}

void DataTableContainer::reset_page_size() {
	set_page_size(DEFAULT_PAGE_SIZE);
}

void DataTableContainer::set_page(int p_page) {
	ERR_FAIL_COND(p_page < 0);
	if (view.is_valid()) {
		view->set_page(p_page);
		_update_paging();
		_update_status();
		return;
	}
	if (page_size <= 0) {
		return;
	}
	const int page = MIN(p_page, get_page_count() - 1);
	grid->set_row_range(page * page_size, page_size);
}

void DataTableContainer::_page_pressed(int p_which) {
	const int page = get_page();
	switch (p_which) {
		case 0: {
			set_page(0);
		} break;
		case 1: {
			set_page(MAX(page - 1, 0));
		} break;
		case 2: {
			set_page(page + 1);
		} break;
		default: {
			set_page(get_page_count() - 1);
		} break;
	}
	grid->grab_focus();
}

void DataTableContainer::_page_size_selected(int p_index) {
	set_page_size(page_size_button->get_item_id(p_index));
}

void DataTableContainer::_update_history_buttons() {
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_button->set_disabled(!undo_redo->has_undo());
		redo_button->set_disabled(!undo_redo->has_redo());
	}
}

void DataTableContainer::update_status() {
	_update_status();
}

void DataTableContainer::_keep_search_last() {
	if (search->get_parent() != toolbar) {
		return; // Torn down: the search field is no longer a toolbar child.
	}
	if (toolbar->get_child_count() > 0 && toolbar->get_child(-1) != search) {
		toolbar->move_child(search, -1);
	}
}

void DataTableContainer::_search_changed(const String &p_text) {
	if (view.is_valid()) {
		filter_timer->start(); // The filter scans the file: wait until the typing stops.
		return;
	}
	grid->set_filter_text(p_text);
}

void DataTableContainer::_show_goto() {
	goto_edit->clear();
	goto_edit->show();
	goto_edit->grab_focus();
}

void DataTableContainer::_goto_submitted(const String &p_text) {
	const int count = grid->get_shown_row_count();
	if (count > 0) {
		// I clamp before subtracting one: the text can be INT64_MIN.
		const int row = grid->get_table_row(int(CLAMP(NumberText::to_int(p_text), int64_t(1), int64_t(count)) - 1));
		grid->select_row(row);
		grid->ensure_cell_visible(row, MAX(grid->get_selected_cell().x, 0));
	}
	grid->grab_focus();
	goto_edit->hide();
}

void DataTableContainer::_goto_closed() {
	goto_edit->hide();
}

// History.

void DataTableContainer::_undo() {
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_redo->undo();
	} else {
		emit_signal(SNAME("undo_requested"));
	}
}

void DataTableContainer::_redo() {
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_redo->redo();
	} else {
		emit_signal(SNAME("redo_requested"));
	}
}

void DataTableContainer::_add_pressed() {
	if (!grid->is_editable() || grid->get_table().is_null()) {
		return;
	}
	const int cursor = grid->get_selected_cell().y;
	grid->emit_signal(SNAME("row_add_requested"), cursor >= 0 ? cursor + 1 : grid->get_table()->get_row_count());
}

void DataTableContainer::_remove_pressed() {
	grid->request_rows_removal();
}

void DataTableContainer::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	_clear_refusal();
	if (view.is_valid()) {
		if (_applies_edits()) {
			view->set_cell(p_row, p_column, p_value); // Else the owner of the view answers the signal (the dock: undo steps).
		}
		return;
	}
	const bool synced = _sync_commit();
	UndoRedo *undo_redo = _get_undo_redo();
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || (!undo_redo && !synced)) {
		return;
	}
	if (!undo_redo) {
		table->set_cell(p_row, p_column, p_value);
		return;
	}
	undo_redo->create_action(RTR("Edit Cell"));
	undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::set_cell).bind(p_row, p_column, p_value));
	if (table->has_cell(p_row, p_column)) {
		undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::set_cell).bind(p_row, p_column, table->get_cell(p_row, p_column)));
	} else {
		undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::erase_cell).bind(p_row, p_column));
	}
	undo_redo->commit_action();
}

void DataTableContainer::_cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message) {
	set_status_message(p_message); // The refused cells keep their values; the status bar says why.
	refusal_message = p_message;
}

void DataTableContainer::_clear_refusal() {
	// Only the refusal goes: a message of the owner (such as "saved") stays.
	if (!refusal_message.is_empty() && message_label->get_text() == refusal_message) {
		set_status_message(String());
	}
	refusal_message = String();
}

void DataTableContainer::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	_clear_refusal(); // A paste with refused cells says so again right after (cells_refused follows cells_pasted).
	if (view.is_valid()) {
		for (int i = 0; _applies_edits() && i < p_rows.size() && i < p_columns.size() && i < p_values.size(); i++) {
			view->set_cell(p_rows[i], p_columns[i], p_values[i]);
		}
		return;
	}
	const bool synced = _sync_commit();
	UndoRedo *undo_redo = _get_undo_redo();
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || (!undo_redo && !synced)) {
		return;
	}
	if (!undo_redo) {
		for (int idx = 0; idx < p_rows.size(); idx++) {
			table->set_cell(p_rows[idx], p_columns[idx], p_values[idx]);
		}
		return;
	}
	undo_redo->create_action(RTR("Paste Cells"));
	for (int idx = 0; idx < p_rows.size(); idx++) {
		const int row = p_rows[idx];
		const int column = p_columns[idx];
		undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::set_cell).bind(row, column, p_values[idx]));
		if (table->has_cell(row, column)) {
			undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::set_cell).bind(row, column, table->get_cell(row, column)));
		} else {
			undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::erase_cell).bind(row, column));
		}
	}
	undo_redo->commit_action();
}

void DataTableContainer::_row_add_requested(int p_row) {
	if (view.is_valid()) {
		if (_applies_edits()) {
			view->insert_row(p_row);
		}
		return;
	}
	_sync_commit();
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || !_applies_edits()) {
		return;
	}
	const int row = CLAMP(p_row, 0, table->get_row_count());
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_redo->create_action(RTR("Add Row"));
		undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::insert_row).bind(row, Dictionary()));
		undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::remove_rows).bind(row, 1));
		undo_redo->commit_action();
	} else {
		table->insert_row(row);
	}
}

void DataTableContainer::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (view.is_valid()) {
		if (_applies_edits()) {
			view->remove_rows(p_rows);
		}
		return;
	}
	_sync_commit();
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || !_applies_edits()) {
		return;
	}
	PackedInt32Array rows = p_rows;
	rows.sort();
	for (int idx = rows.size() - 1; idx > 0; idx--) {
		if (rows[idx] == rows[idx - 1]) {
			rows.remove_at(idx);
		}
	}
	UndoRedo *undo_redo = _get_undo_redo();
	if (undo_redo) {
		undo_redo->create_action(RTR("Remove Rows"));
	}
	// Removing from the last row keeps the other indices valid; the undo steps insert from the first row up.
	for (int idx = rows.size() - 1; idx >= 0; idx--) {
		if (rows[idx] < 0 || rows[idx] >= table->get_row_count()) {
			continue;
		}
		if (undo_redo) {
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::remove_rows).bind(rows[idx], 1));
		} else {
			table->remove_rows(rows[idx], 1);
		}
	}
	if (undo_redo) {
		for (const int row : rows) {
			if (row >= 0 && row < table->get_row_count()) {
				undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::insert_row).bind(row, table->get_row(row)));
			}
		}
		undo_redo->commit_action();
	}
}

// Puts a column back as it was: its type and cells (and, when it was removed, its place, name and settings).
static void restore_column(const Ref<DataTable> &p_table, int p_column, const StringName &p_name, int p_type, const Dictionary &p_cells, const Ref<DataTableColumn> &p_settings) {
	ERR_FAIL_COND(p_table.is_null());
	if (p_settings.is_valid()) {
		p_table->add_column(p_name, Variant::Type(p_type), p_column);
		const Ref<DataTableColumn> live = Array(p_table->get_columns())[p_column];
		for (const char *property : { "hint", "hint_string", "required", "unique", "allow_empty", "default_value", "pattern", "description", "schema", "element_schema", "element_type" }) {
			live->set(property, p_settings->get(property));
		}
	} else {
		p_table->set_column_type(p_column, Variant::Type(p_type));
	}
	for (int row = 0; row < p_table->get_row_count(); row++) {
		if (p_cells.has(row)) {
			p_table->set_cell(row, p_column, p_cells[row]);
		} else if (p_table->has_cell(row, p_column)) {
			p_table->erase_cell(row, p_column);
		}
	}
}

void DataTableContainer::_column_edit_requested(int p_column, int p_action, const Variant &p_value) {
	if (view.is_valid()) {
		return; // The columns of a paged table are the columns of the file.
	}
	const bool synced = _sync_commit();
	UndoRedo *undo_redo = _get_undo_redo();
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || (!undo_redo && !synced)) {
		return;
	}
	if (!undo_redo) {
		switch (p_action) {
			case DataTableGrid::COLUMN_ACTION_RENAME: {
				table->rename_column(p_column, StringName(p_value));
			} break;
			case DataTableGrid::COLUMN_ACTION_RETYPE: {
				table->set_column_type(p_column, Variant::Type(int(p_value)));
			} break;
			case DataTableGrid::COLUMN_ACTION_INSERT: {
				const Dictionary column = p_value;
				table->add_column(column["name"], Variant::Type(int(column["type"])), p_column);
			} break;
			case DataTableGrid::COLUMN_ACTION_REMOVE: {
				table->remove_column(p_column);
			} break;
			case DataTableGrid::COLUMN_ACTION_ROW_HEADER: {
				table->set_key_column(p_value.booleanize() ? table->get_column_name(p_column) : StringName());
			} break;
		}
		return;
	}
	Dictionary cells;
	if (p_action == DataTableGrid::COLUMN_ACTION_RETYPE || p_action == DataTableGrid::COLUMN_ACTION_REMOVE) {
		for (int row = 0; row < table->get_row_count(); row++) {
			if (table->has_cell(row, p_column)) {
				cells[row] = table->get_cell(row, p_column);
			}
		}
	}
	switch (p_action) {
		case DataTableGrid::COLUMN_ACTION_RENAME: {
			undo_redo->create_action(RTR("Rename Column"));
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::rename_column).bind(p_column, StringName(p_value)));
			undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::rename_column).bind(p_column, table->get_column_name(p_column)));
		} break;
		case DataTableGrid::COLUMN_ACTION_RETYPE: {
			undo_redo->create_action(RTR("Change Column Type"));
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::set_column_type).bind(p_column, int(p_value)));
			undo_redo->add_undo_method(callable_mp_static(&restore_column).bind(table, p_column, table->get_column_name(p_column), int(table->get_column_type(p_column)), cells, Ref<DataTableColumn>()));
		} break;
		case DataTableGrid::COLUMN_ACTION_INSERT: {
			const Dictionary column = p_value;
			undo_redo->create_action(RTR("Insert Column"));
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::add_column).bind(column["name"], column["type"], p_column));
			undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::remove_column).bind(p_column));
		} break;
		case DataTableGrid::COLUMN_ACTION_REMOVE: {
			const Ref<DataTableColumn> live = Array(table->get_columns())[p_column];
			const Ref<DataTableColumn> settings = Ref<Resource>(live->duplicate());
			undo_redo->create_action(RTR("Remove Column"));
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::remove_column).bind(p_column));
			undo_redo->add_undo_method(callable_mp_static(&restore_column).bind(table, p_column, table->get_column_name(p_column), int(table->get_column_type(p_column)), cells, settings));
		} break;
		case DataTableGrid::COLUMN_ACTION_ROW_HEADER: {
			undo_redo->create_action(p_value.booleanize() ? RTR("Use Column as Row Header") : RTR("No Row Header"));
			undo_redo->add_do_method(callable_mp(table.ptr(), &DataTable::set_key_column).bind(p_value.booleanize() ? table->get_column_name(p_column) : StringName()));
			undo_redo->add_undo_method(callable_mp(table.ptr(), &DataTable::set_key_column).bind(table->get_key_column()));
		} break;
		default: {
			return;
		}
	}
	undo_redo->commit_action();
}

void DataTableContainer::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !is_visible_in_tree()) {
		return;
	}
	const Control *focus = get_viewport()->gui_get_focus_owner();
	if (!focus || !is_ancestor_of(focus)) {
		return;
	}
	if (is_loading() && p_event->is_action("ui_cancel", true)) {
		cancel_load();
		accept_event();
		return;
	}
	const bool in_text = Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus);
	const bool plain_command = key->is_command_or_control_pressed() && !key->is_alt_pressed() && !key->is_shift_pressed() && !in_text;
	if (p_event->is_action("ui_undo", true) && !in_text) {
		_undo();
	} else if (p_event->is_action("ui_redo", true) && !in_text) {
		_redo();
	} else if (plain_command && key->get_keycode() == Key::F && search_visible) {
		search->grab_focus();
		search->select_all();
	} else if (plain_command && key->get_keycode() == Key::G && grid->get_table().is_valid()) {
		_show_goto();
	} else {
		return;
	}
	get_viewport()->set_input_as_handled();
}

// Layout: toolbar (the search field is its last child), grid, status bar, separated by the theme constant.

void DataTableContainer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_shortcut_input(true);
		} break;

		case NOTIFICATION_PREDELETE: {
			// A running chunk task outlives the container: it must not call back into it.
			cancel_load();
			// Teardown frees the toolbar children one by one: the order callback would read the freed search field.
			toolbar->disconnect("child_order_changed", callable_mp(this, &DataTableContainer::_keep_search_last));
			// The members go after the children: a view that is cleared while the Ref is released would
			// signal rows_removed into a status bar built on the freed grid.
			if (connected_table.is_valid()) {
				connected_table->disconnect(SNAME("rows_inserted"), callable_mp(this, &DataTableContainer::_table_rows_changed));
				connected_table->disconnect(SNAME("rows_removed"), callable_mp(this, &DataTableContainer::_table_rows_changed));
				connected_table.unref();
			}
			_close_view();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_status();
			_update_page_size_items();
			_update_page_bar();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_update_status_text_width();
			goto_edit->set_custom_minimum_size(Size2(get_theme_default_font_size() * 10, 0));
			search->set_custom_minimum_size(Size2(get_theme_default_font_size() * 12, 0));
			update_minimum_size();
			queue_sort();
			queue_redraw();
		} break;

		case NOTIFICATION_DRAW: {
			theme_cache.panel_style->draw(get_canvas_item(), Rect2(Point2(), get_size()));
		} break;

		case NOTIFICATION_SORT_CHILDREN: {
			const Rect2 area(theme_cache.panel_style->get_offset(), get_size() - theme_cache.panel_style->get_minimum_size());
			const float separation = theme_cache.separation;
			float top = area.position.y;
			float bottom = area.get_end().y;
			if (toolbar_visible) {
				const float height = toolbar->get_combined_minimum_size().height;
				fit_child_in_rect(toolbar, Rect2(area.position.x, top, area.size.width, height));
				top += height + separation;
			}
			if (status_bar_visible) {
				_update_status_widths(area.size.width);
				const float height = status_bar->get_combined_minimum_size().height;
				fit_child_in_rect(status_bar, Rect2(area.position.x, bottom - height, area.size.width, height));
				bottom -= height + separation;
			}
			const Rect2 grid_rect(area.position.x, top, area.size.width, MAX(bottom - top, 0.0f));
			fit_child_in_rect(grid, grid_rect);
			fit_child_in_rect(empty_label, grid_rect);
		} break;
	}
}

Size2 DataTableContainer::get_minimum_size() const {
	const float separation = theme_cache.separation;
	Size2 size = grid->get_combined_minimum_size();
	if (toolbar_visible) {
		const Size2 toolbar_min = toolbar->get_combined_minimum_size();
		size.width = MAX(size.width, toolbar_min.width);
		size.height += toolbar_min.height + separation;
	}
	if (status_bar_visible) {
		// The texts clip and the paging bar collapses, so the bar needs no more than the shortest form of it.
		const float bar_separation = status_bar->get_theme_constant(SNAME("separation"));
		float status_width = status_label->get_minimum_size().width + bar_separation + message_label->get_combined_minimum_size().width;
		if (goto_edit->is_visible()) {
			status_width += bar_separation + goto_edit->get_combined_minimum_size().width;
		}
		if (page_bar->is_visible()) {
			status_width += bar_separation + _get_page_bar_width(2);
		}
		size.width = MAX(size.width, status_width);
		size.height += status_bar->get_combined_minimum_size().height + separation;
	}
	return size + theme_cache.panel_style->get_minimum_size();
}

// Properties.

// A scene never saves the page.
void DataTableContainer::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "page") {
		p_property.usage = PROPERTY_USAGE_EDITOR;
	}
}

void DataTableContainer::set_table(const Ref<DataTable> &p_table) {
	// A null table lets go of the view too: a closed view has no table, so it would equal null.
	if (view.is_valid() && !setting_view && (p_table != view->get_table() || p_table.is_null())) {
		_close_view();
		_update_paging();
	}
	if (load_task.is_valid() && is_loading() && p_table != load_task->get_table()) {
		cancel_load();
	}
	// The connected table, not the grid's: a subclass (the editor grid's set_source()) may set the grid's table itself.
	if (connected_table == p_table && grid->get_table() == p_table) {
		return;
	}
	if (connected_table.is_valid()) {
		connected_table->disconnect(SNAME("rows_inserted"), callable_mp(this, &DataTableContainer::_table_rows_changed));
		connected_table->disconnect(SNAME("rows_removed"), callable_mp(this, &DataTableContainer::_table_rows_changed));
	}
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_redo->clear_history();
	}
	grid->set_table(p_table);
	connected_table = p_table;
	_update_paging();
	if (p_table.is_valid()) {
		// After the grid's own connections, so the grid has updated its view when the status is built.
		p_table->connect(SNAME("rows_inserted"), callable_mp(this, &DataTableContainer::_table_rows_changed));
		p_table->connect(SNAME("rows_removed"), callable_mp(this, &DataTableContainer::_table_rows_changed));
	}
	_update_status();
}

Ref<DataTable> DataTableContainer::get_table() const {
	return grid->get_table();
}

Error DataTableContainer::load_table(const String &p_path, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options) {
	// A missing file or an unknown extension fails before the running load is touched.
	const Error err = DataTableLoadTask::check_path(p_path);
	if (err != OK) {
		return err;
	}
	cancel_load();
	_close_view();
	if (DataTableView::needs_view(p_path, p_options)) {
		return _open_view(p_path, p_schema, p_options);
	}
	Ref<DataTable> table;
	table.instantiate();
	if (p_schema.is_valid()) {
		table->set_schema(p_schema);
	}
	Ref<DataTableLoadTask> task;
	task.instantiate();
	const Error start_err = task->start(p_path, p_options, p_schema, table, callable_mp(this, &DataTableContainer::_load_chunk), callable_mp(this, &DataTableContainer::_load_end));
	ERR_FAIL_COND_V(start_err != OK, start_err);
	set_table(table);
	load_task = task;
	load_file = p_path.get_file();
	editable_before_load = grid->is_editable();
	sortable_before_load = grid->is_sortable();
	grid->set_editable(false);
	grid->set_sortable(false);
	search->set_editable(false);
	_update_status();
	return OK;
}

bool DataTableContainer::is_loading() const {
	if (view.is_valid()) {
		return view->get_state() == DataTableView::STATE_INDEXING;
	}
	return load_task.is_valid() && load_task->is_loading();
}

void DataTableContainer::cancel_load() {
	if (view.is_valid()) {
		if (view->get_state() == DataTableView::STATE_INDEXING) {
			_close_view();
			emit_signal(SNAME("load_finished"), int(ERR_SKIP));
		}
		return;
	}
	if (is_loading()) {
		load_task->cancel(); // Ends with _load_end(ERR_SKIP).
	}
}

float DataTableContainer::get_load_progress() const {
	if (view.is_valid()) {
		return view->get_state() == DataTableView::STATE_INDEXING ? view->get_progress() : 1.0f;
	}
	return is_loading() ? load_task->get_progress() : 1.0f;
}

// A file above filesystem/data_tables/memory_budget_mb: the grid shows the page table of a DataTableView. The columns are
// the columns of the file, so their edits are off; sorting and searching scan the file.
Error DataTableContainer::_open_view(const String &p_path, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options) {
	Ref<DataTableView> opened;
	opened.instantiate();
	const Error err = opened->open(p_path, p_options, p_schema);
	if (err != OK) {
		return err;
	}
	view_owned = true;
	_setup_view(opened);
	return OK;
}

void DataTableContainer::attach_view(const Ref<DataTableView> &p_view) {
	ERR_FAIL_COND(p_view.is_null());
	if (view == p_view) {
		return;
	}
	_close_view();
	view_owned = false;
	_setup_view(p_view);
}

void DataTableContainer::_setup_view(const Ref<DataTableView> &p_view) {
	view = p_view;
	view_estimate = DataTableView::estimate_table_bytes(view->get_path());
	view_load_signaled = view->get_state() == DataTableView::STATE_READY && !view_owned;
	view->connect(SNAME("state_changed"), callable_mp(this, &DataTableContainer::_view_state_changed));
	view->connect(SNAME("progressed"), callable_mp(this, &DataTableContainer::_view_progressed));
	setting_view = true;
	set_table(view->get_table());
	setting_view = false;
	load_file = view->get_path().get_file();
	editable_before_view = grid->is_editable();
	column_edit_before_view = int(grid->get_column_edit());
	grid->set_column_edit(BitField<DataTableGrid::ColumnPermission>(column_edit_before_view & int(DataTableGrid::COLUMN_PERMISSION_RESIZE)));
	if (filter_timer == nullptr) {
		filter_timer = memnew(Timer);
		filter_timer->set_one_shot(true);
		filter_timer->set_wait_time(0.3);
		filter_timer->connect("timeout", callable_mp(this, &DataTableContainer::_filter_timeout));
		add_child(filter_timer, false, INTERNAL_MODE_BACK);
	}
	_view_state_changed(view->get_state());
}

void DataTableContainer::_close_view() {
	if (view.is_null()) {
		return;
	}
	view->disconnect(SNAME("state_changed"), callable_mp(this, &DataTableContainer::_view_state_changed));
	view->disconnect(SNAME("progressed"), callable_mp(this, &DataTableContainer::_view_progressed));
	if (filter_timer) {
		filter_timer->stop();
	}
	if (view_owned) {
		view->close();
	}
	view.unref();
	view_owned = true;
	grid->set_editable(editable_before_view);
	grid->set_row_number_offset(0);
	grid->set_column_edit(BitField<DataTableGrid::ColumnPermission>(column_edit_before_view));
	search->set_editable(true);
}

void DataTableContainer::_view_state_changed(int p_state) {
	const bool ready = p_state == DataTableView::STATE_READY;
	grid->set_editable(ready && editable_before_view && !view->is_read_only());
	if (ready) {
		// A cancelled or failed scan leaves the view as it was: the sort arrow and the search text show what the view applies.
		if (grid->get_sort_column() != view->get_sort_column()) {
			grid->set_sort_order(view->get_sort_order());
			grid->set_sort_column(view->get_sort_column());
		} else if (grid->get_sort_order() != view->get_sort_order() && view->get_sort_column() >= 0) {
			grid->set_sort_order(view->get_sort_order());
		}
		if ((filter_timer == nullptr || filter_timer->is_stopped()) && search->get_text() != view->get_filter_text()) {
			search->set_text(view->get_filter_text());
		}
	}
	_update_paging();
	_update_status();
	if (ready && !view_load_signaled) {
		view_load_signaled = true;
		emit_signal(SNAME("load_finished"), int(OK));
	} else if (p_state == DataTableView::STATE_ERROR && !view_load_signaled) {
		view_load_signaled = true;
		emit_signal(SNAME("load_finished"), int(ERR_FILE_CORRUPT));
	}
}

void DataTableContainer::_view_progressed(float p_progress) {
	_update_status();
	emit_signal(SNAME("load_progressed"), p_progress);
}

void DataTableContainer::_filter_timeout() {
	if (view.is_valid() && view->get_state() != DataTableView::STATE_INDEXING) {
		view->filter(search->get_text());
	}
}

void DataTableContainer::_title_clicked(int p_column, const Vector2 &p_position, int p_button) {
	if (view.is_valid() && p_button == int(MouseButton::LEFT) && view->get_state() != DataTableView::STATE_INDEXING) {
		// The grid cycled its own sort of the page; the view sorts the whole file the same way.
		view->sort(grid->get_sort_column(), grid->get_sort_order());
	}
}

void DataTableContainer::_load_chunk(int p_rows) {
	_update_status();
	emit_signal(SNAME("load_progressed"), load_task->get_progress());
}

void DataTableContainer::_load_end(Error p_error) {
	const Ref<DataTableLoadTask> task = load_task; // Kept until the signal is out.
	grid->set_editable(editable_before_load);
	grid->set_sortable(sortable_before_load);
	search->set_editable(true);
	_update_status();
	emit_signal(SNAME("load_finished"), p_error);
}

void DataTableContainer::set_editable(bool p_editable) {
	if (view.is_valid()) {
		editable_before_view = p_editable; // Applied while the view is ready.
		grid->set_editable(p_editable && view->get_state() == DataTableView::STATE_READY && !view->is_read_only());
		return;
	}
	if (is_loading()) {
		editable_before_load = p_editable; // Applied when the load ends.
		return;
	}
	grid->set_editable(p_editable);
}

bool DataTableContainer::is_editable() const {
	if (view.is_valid()) {
		return editable_before_view;
	}
	return is_loading() ? editable_before_load : grid->is_editable();
}

void DataTableContainer::set_toolbar_visible(bool p_visible) {
	toolbar_visible = p_visible;
	_update_parts();
}

void DataTableContainer::set_search_visible(bool p_visible) {
	search_visible = p_visible;
	_update_parts();
}

void DataTableContainer::set_status_bar_visible(bool p_visible) {
	status_bar_visible = p_visible;
	_update_parts();
}

void DataTableContainer::set_toolbar_buttons(BitField<ToolbarButton> p_buttons) {
	toolbar_buttons = p_buttons;
	_update_parts();
}

void DataTableContainer::set_undo_redo(UndoRedo *p_undo_redo) {
	UndoRedo *old = _get_undo_redo();
	if (old == p_undo_redo) {
		return;
	}
	if (old) {
		old->disconnect(SNAME("version_changed"), callable_mp(this, &DataTableContainer::_update_history_buttons));
	}
	undo_redo_id = p_undo_redo ? p_undo_redo->get_instance_id() : ObjectID();
	if (p_undo_redo) {
		p_undo_redo->connect(SNAME("version_changed"), callable_mp(this, &DataTableContainer::_update_history_buttons));
		if (grid->is_commit_edits()) {
			grid->set_commit_edits(false);
			took_commit = true;
		}
	} else if (took_commit) {
		grid->set_commit_edits(true);
		took_commit = false;
	}
	_update_history_buttons();
}

void DataTableContainer::set_status_message(const String &p_text) {
	message_label->set_text(p_text);
	message_label->set_tooltip_text(p_text);
	message_label->set_h_size_flags(p_text.is_empty() ? SIZE_FILL : SIZE_EXPAND_FILL); // Only a message takes room from the status text.
}

void DataTableContainer::set_empty_text(const String &p_text) {
	empty_text = p_text;
	_update_status();
}

void DataTableContainer::set_undo_enabled(bool p_enabled) {
	undo_button->set_disabled(!p_enabled);
}

void DataTableContainer::set_redo_enabled(bool p_enabled) {
	redo_button->set_disabled(!p_enabled);
}

void DataTableContainer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_table", "table"), &DataTableContainer::set_table);
	ClassDB::bind_method(D_METHOD("load_table", "path", "schema", "options"), &DataTableContainer::load_table, DEFVAL(Ref<DataTableSchema>()), DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_method(D_METHOD("is_loading"), &DataTableContainer::is_loading);
	ClassDB::bind_method(D_METHOD("cancel_load"), &DataTableContainer::cancel_load);
	ClassDB::bind_method(D_METHOD("is_paged"), &DataTableContainer::is_paged);
	ClassDB::bind_method(D_METHOD("get_view"), &DataTableContainer::get_view);
	ClassDB::bind_method(D_METHOD("get_load_progress"), &DataTableContainer::get_load_progress);
	ClassDB::bind_method(D_METHOD("get_table"), &DataTableContainer::get_table);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &DataTableContainer::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &DataTableContainer::is_editable);
	ClassDB::bind_method(D_METHOD("set_toolbar_visible", "visible"), &DataTableContainer::set_toolbar_visible);
	ClassDB::bind_method(D_METHOD("is_toolbar_visible"), &DataTableContainer::is_toolbar_visible);
	ClassDB::bind_method(D_METHOD("set_search_visible", "visible"), &DataTableContainer::set_search_visible);
	ClassDB::bind_method(D_METHOD("is_search_visible"), &DataTableContainer::is_search_visible);
	ClassDB::bind_method(D_METHOD("set_status_bar_visible", "visible"), &DataTableContainer::set_status_bar_visible);
	ClassDB::bind_method(D_METHOD("is_status_bar_visible"), &DataTableContainer::is_status_bar_visible);
	ClassDB::bind_method(D_METHOD("set_toolbar_buttons", "buttons"), &DataTableContainer::set_toolbar_buttons);
	ClassDB::bind_method(D_METHOD("get_toolbar_buttons"), &DataTableContainer::get_toolbar_buttons);
	ClassDB::bind_method(D_METHOD("set_undo_redo", "undo_redo"), &DataTableContainer::set_undo_redo);
	ClassDB::bind_method(D_METHOD("get_undo_redo"), &DataTableContainer::get_undo_redo);
	ClassDB::bind_method(D_METHOD("set_page_size", "size"), &DataTableContainer::set_page_size);
	ClassDB::bind_method(D_METHOD("get_page_size"), &DataTableContainer::get_page_size);
	ClassDB::bind_method(D_METHOD("set_page", "page"), &DataTableContainer::set_page);
	ClassDB::bind_method(D_METHOD("get_page"), &DataTableContainer::get_page);
	ClassDB::bind_method(D_METHOD("get_page_count"), &DataTableContainer::get_page_count);

	ClassDB::bind_method(D_METHOD("get_grid"), &DataTableContainer::get_grid);
	ClassDB::bind_method(D_METHOD("get_toolbar"), &DataTableContainer::get_toolbar);
	ClassDB::bind_method(D_METHOD("get_status_bar"), &DataTableContainer::get_status_bar);
	ClassDB::bind_method(D_METHOD("update_status"), &DataTableContainer::update_status);
	ClassDB::bind_method(D_METHOD("set_status_message", "text"), &DataTableContainer::set_status_message);
	ClassDB::bind_method(D_METHOD("set_empty_text", "text"), &DataTableContainer::set_empty_text);
	ClassDB::bind_method(D_METHOD("set_undo_enabled", "enabled"), &DataTableContainer::set_undo_enabled);
	ClassDB::bind_method(D_METHOD("set_redo_enabled", "enabled"), &DataTableContainer::set_redo_enabled);

	GDVIRTUAL_BIND(_get_status_text);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "table", PROPERTY_HINT_RESOURCE_TYPE, "DataTable"), "set_table", "get_table");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "toolbar_visible"), "set_toolbar_visible", "is_toolbar_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "search_visible"), "set_search_visible", "is_search_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "status_bar_visible"), "set_status_bar_visible", "is_status_bar_visible");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "toolbar_buttons", PROPERTY_HINT_FLAGS, "Add Row:1,Remove Rows:2,Undo:4,Redo:8"), "set_toolbar_buttons", "get_toolbar_buttons");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "page_size", PROPERTY_HINT_RANGE, "0,100000,1,or_greater"), "set_page_size", "get_page_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "page", PROPERTY_HINT_RANGE, "0,1000,1,or_greater"), "set_page", "get_page");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "undo_redo", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "UndoRedo"), "set_undo_redo", "get_undo_redo");

	ADD_SIGNAL(MethodInfo("undo_requested"));
	ADD_SIGNAL(MethodInfo("load_progressed", PropertyInfo(Variant::FLOAT, "progress")));
	ADD_SIGNAL(MethodInfo("load_finished", PropertyInfo(Variant::INT, "error")));
	ADD_SIGNAL(MethodInfo("redo_requested"));

	BIND_BITFIELD_FLAG(TOOLBAR_ADD_ROW);
	BIND_BITFIELD_FLAG(TOOLBAR_REMOVE_ROWS);
	BIND_BITFIELD_FLAG(TOOLBAR_UNDO);
	BIND_BITFIELD_FLAG(TOOLBAR_REDO);

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, DataTableContainer, separation);
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, DataTableContainer, panel_style, "panel");
}

DataTableContainer::DataTableContainer() :
		DataTableContainer(memnew(DataTableGrid)) {}

DataTableContainer::DataTableContainer(DataTableGrid *p_grid) {
	toolbar = memnew(HFlowContainer);
	add_child(toolbar, false, INTERNAL_MODE_FRONT);
	const auto add_toolbar_button = [&](const String &p_text, void (DataTableContainer::*p_method)()) {
		Button *button = memnew(Button);
		button->set_text(p_text);
		button->set_focus_mode(FOCUS_ACCESSIBILITY);
		button->connect(SceneStringName(pressed), callable_mp(this, p_method));
		toolbar->add_child(button);
		return button;
	};
	add_button = add_toolbar_button(RTR("Add Row"), &DataTableContainer::_add_pressed);
	remove_button = add_toolbar_button(RTR("Remove Rows"), &DataTableContainer::_remove_pressed);
	undo_button = add_toolbar_button(RTR("Undo"), &DataTableContainer::_undo);
	redo_button = add_toolbar_button(RTR("Redo"), &DataTableContainer::_redo);

	search = memnew(LineEdit);
	search->set_placeholder(RTR("Search"));
	search->set_clear_button_enabled(true);
	search->connect(SceneStringName(text_changed), callable_mp(this, &DataTableContainer::_search_changed));
	// The search field ends the last toolbar line when it fits there, and wraps to a line of its own when it does not.
	search->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(search);
	toolbar->connect("child_order_changed", callable_mp(this, &DataTableContainer::_keep_search_last));

	grid = p_grid;
	add_child(grid, false, INTERNAL_MODE_FRONT);
	grid->connect(SNAME("selection_changed"), callable_mp(this, &DataTableContainer::_update_status));
	grid->connect(SNAME("filter_changed"), callable_mp(this, &DataTableContainer::_filter_changed));
	grid->connect(SNAME("row_range_changed"), callable_mp(this, &DataTableContainer::_update_page_bar));
	grid->connect(SNAME("row_range_changed"), callable_mp(this, &DataTableContainer::_update_status)); // "On this page".
	grid->connect(SNAME("cell_edited"), callable_mp(this, &DataTableContainer::_cell_edited));
	grid->connect(SNAME("cells_pasted"), callable_mp(this, &DataTableContainer::_cells_pasted));
	grid->connect(SNAME("cells_refused"), callable_mp(this, &DataTableContainer::_cells_refused));
	grid->connect(SNAME("row_add_requested"), callable_mp(this, &DataTableContainer::_row_add_requested));
	grid->connect(SNAME("rows_removal_requested"), callable_mp(this, &DataTableContainer::_rows_removal_requested));
	grid->connect(SNAME("column_edit_requested"), callable_mp(this, &DataTableContainer::_column_edit_requested));
	grid->connect(SNAME("column_title_clicked"), callable_mp(this, &DataTableContainer::_title_clicked));

	status_bar = memnew(HBoxContainer);
	add_child(status_bar, false, INTERNAL_MODE_BACK);
	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS); // No minimum width from the text.
	status_label->set_mouse_filter(MOUSE_FILTER_PASS); // The tooltip shows the full text.
	status_bar->add_child(status_label);
	goto_edit = memnew(LineEdit);
	goto_edit->set_placeholder(RTR("Go to row"));
	goto_edit->hide();
	goto_edit->connect(SNAME("text_submitted"), callable_mp(this, &DataTableContainer::_goto_submitted));
	goto_edit->connect(SceneStringName(focus_exited), callable_mp(this, &DataTableContainer::_goto_closed));
	status_bar->add_child(goto_edit);
	message_label = memnew(Label);
	message_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	message_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_bar->add_child(message_label);

	page_bar = memnew(HBoxContainer);
	status_bar->add_child(page_bar);
	const auto add_page_button = [&](const String &p_text, const String &p_tooltip, int p_which) {
		Button *button = memnew(Button);
		button->set_text(p_text);
		button->set_tooltip_text(p_tooltip);
		button->set_flat(true);
		button->set_focus_mode(FOCUS_ACCESSIBILITY);
		button->connect(SceneStringName(pressed), callable_mp(this, &DataTableContainer::_page_pressed).bind(p_which));
		page_bar->add_child(button);
		return button;
	};
	page_first_button = add_page_button(String(U"\u00ab"), RTR("First page"), 0);
	page_prev_button = add_page_button(String(U"\u2039"), RTR("Previous page (Ctrl+PageUp)"), 1);
	page_label = memnew(Label);
	page_label->set_tooltip_text(RTR("Rows shown / rows in the table"));
	page_label->set_mouse_filter(MOUSE_FILTER_PASS);
	page_bar->add_child(page_label);
	page_next_button = add_page_button(String(U"\u203a"), RTR("Next page (Ctrl+PageDown)"), 2);
	page_last_button = add_page_button(String(U"\u00bb"), RTR("Last page"), 3);
	page_size_button = memnew(OptionButton);
	page_size_button->set_tooltip_text(RTR("Rows per page"));
	page_size_button->add_item(String(), 100);
	page_size_button->add_item(String(), 500);
	page_size_button->add_item(String(), 1000);
	page_size_button->add_item(String(), 0);
	_update_page_size_items();
	page_size_button->connect(SceneStringName(item_selected), callable_mp(this, &DataTableContainer::_page_size_selected));
	page_bar->add_child(page_size_button);
	_update_page_bar();

	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(empty_label, false, INTERNAL_MODE_BACK);

	_update_parts();
	_update_status();
}
