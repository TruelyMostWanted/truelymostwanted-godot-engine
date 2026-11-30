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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/text_edit.h"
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

String DataTableContainer::_get_status_text() const {
	String text;
	if (GDVIRTUAL_CALL(_get_status_text, text)) {
		return text;
	}
	const Ref<DataTable> table = grid->get_table();
	return vformat(RTR("%d / %d rows, %d selected"), grid->get_shown_row_count(), table.is_valid() ? table->get_row_count() : 0, grid->get_selected_rows().size());
}

void DataTableContainer::_update_status() {
	status_label->set_text(_get_status_text());
	const Ref<DataTable> table = grid->get_table();
	empty_label->set_text(!empty_text.is_empty() ? empty_text : (table.is_valid() ? RTR("No rows") : RTR("No table")));
	empty_label->set_visible(table.is_null() || table->get_row_count() == 0);
}

void DataTableContainer::_table_rows_changed(int p_row, int p_count) {
	_update_status();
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

void DataTableContainer::_search_changed(const String &p_text) {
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
		const int row = grid->get_table_row(CLAMP(p_text.to_int() - 1, 0, count - 1));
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
	const PackedInt32Array rows = grid->get_selected_rows();
	if (grid->is_editable() && !rows.is_empty()) {
		grid->emit_signal(SNAME("rows_removal_requested"), rows);
	}
}

void DataTableContainer::_cell_edited(int p_row, int p_column, const Variant &p_value) {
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

void DataTableContainer::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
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

// Layout: [toolbar | search], grid, status bar, separated by the theme constant.

void DataTableContainer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_shortcut_input(true);
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_status();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			goto_edit->set_custom_minimum_size(Size2(get_theme_default_font_size() * 10, 0));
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
			if (toolbar_visible || search_visible) {
				const Size2 search_min = search->get_combined_minimum_size();
				const float search_width = search_visible ? CLAMP(area.size.width / 3, search_min.width, MAX(search_min.width, 400.0f)) : 0.0f;
				const float height = MAX(toolbar_visible ? toolbar->get_combined_minimum_size().height : 0.0f, search_visible ? search_min.height : 0.0f);
				const float toolbar_width = MAX(area.size.width - search_width - (toolbar_visible && search_visible ? separation : 0.0f), 0.0f);
				fit_child_in_rect(toolbar, Rect2(area.position.x, top, toolbar_width, height));
				fit_child_in_rect(search, Rect2(area.get_end().x - search_width, top, search_width, height));
				top += height + separation;
			}
			if (status_bar_visible) {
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
	if (toolbar_visible || search_visible) {
		const Size2 toolbar_min = toolbar_visible ? toolbar->get_combined_minimum_size() : Size2();
		const Size2 search_min = search_visible ? search->get_combined_minimum_size() : Size2();
		size.width = MAX(size.width, toolbar_min.width + search_min.width);
		size.height += MAX(toolbar_min.height, search_min.height) + separation;
	}
	if (status_bar_visible) {
		const Size2 status_min = status_bar->get_combined_minimum_size();
		size.width = MAX(size.width, status_min.width);
		size.height += status_min.height + separation;
	}
	return size + theme_cache.panel_style->get_minimum_size();
}

// Properties.

void DataTableContainer::set_table(const Ref<DataTable> &p_table) {
	const Ref<DataTable> old_table = grid->get_table();
	if (old_table == p_table) {
		return;
	}
	if (old_table.is_valid()) {
		old_table->disconnect(SNAME("rows_inserted"), callable_mp(this, &DataTableContainer::_table_rows_changed));
		old_table->disconnect(SNAME("rows_removed"), callable_mp(this, &DataTableContainer::_table_rows_changed));
	}
	if (UndoRedo *undo_redo = _get_undo_redo()) {
		undo_redo->clear_history();
	}
	grid->set_table(p_table);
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

void DataTableContainer::set_editable(bool p_editable) {
	grid->set_editable(p_editable);
}

bool DataTableContainer::is_editable() const {
	return grid->is_editable();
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
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "undo_redo", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "UndoRedo"), "set_undo_redo", "get_undo_redo");

	ADD_SIGNAL(MethodInfo("undo_requested"));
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
	toolbar = memnew(HBoxContainer);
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
	add_child(search, false, INTERNAL_MODE_FRONT);

	grid = p_grid;
	add_child(grid, false, INTERNAL_MODE_FRONT);
	grid->connect(SNAME("selection_changed"), callable_mp(this, &DataTableContainer::_update_status));
	grid->connect(SNAME("filter_changed"), callable_mp(this, &DataTableContainer::_update_status));
	grid->connect(SNAME("cell_edited"), callable_mp(this, &DataTableContainer::_cell_edited));
	grid->connect(SNAME("cells_pasted"), callable_mp(this, &DataTableContainer::_cells_pasted));
	grid->connect(SNAME("row_add_requested"), callable_mp(this, &DataTableContainer::_row_add_requested));
	grid->connect(SNAME("rows_removal_requested"), callable_mp(this, &DataTableContainer::_rows_removal_requested));
	grid->connect(SNAME("column_edit_requested"), callable_mp(this, &DataTableContainer::_column_edit_requested));

	status_bar = memnew(HBoxContainer);
	add_child(status_bar, false, INTERNAL_MODE_BACK);
	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_clip_text(true);
	status_bar->add_child(status_label);
	goto_edit = memnew(LineEdit);
	goto_edit->set_placeholder(RTR("Go to row"));
	goto_edit->hide();
	goto_edit->connect(SNAME("text_submitted"), callable_mp(this, &DataTableContainer::_goto_submitted));
	goto_edit->connect(SceneStringName(focus_exited), callable_mp(this, &DataTableContainer::_goto_closed));
	status_bar->add_child(goto_edit);
	message_label = memnew(Label);
	status_bar->add_child(message_label);

	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(empty_label, false, INTERNAL_MODE_BACK);

	_update_parts();
	_update_status();
}
