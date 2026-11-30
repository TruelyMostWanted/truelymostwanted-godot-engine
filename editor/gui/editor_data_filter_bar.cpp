/**************************************************************************/
/*  editor_data_filter_bar.cpp                                            */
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

#include "editor_data_filter_bar.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"

DataTableGrid *EditorDataFilterBar::_get_grid() const {
	return Object::cast_to<DataTableGrid>(ObjectDB::get_instance(grid_id));
}

void EditorDataFilterBar::_text_changed(const String &p_text) {
	timer->start(); // Filter once typing pauses: every pass reads all cells.
}

// "column: text" searches one column when the part before the colon names one; otherwise all columns.
void EditorDataFilterBar::_apply() {
	DataTableGrid *grid = _get_grid();
	if (!grid) {
		return;
	}
	String needle = field->get_text().strip_edges();
	int column = DataTableGrid::FILTER_ALL_COLUMNS;
	const Ref<DataTable> table = grid->get_table();
	const int colon = needle.find_char(':');
	if (colon > 0 && table.is_valid()) {
		const String column_name = needle.substr(0, colon).strip_edges();
		for (int index = 0; index < table->get_column_count(); index++) {
			if (String(table->get_column_name(index)).nocasecmp_to(column_name) == 0) {
				column = index;
				needle = needle.substr(colon + 1).strip_edges();
				break;
			}
		}
	}
	applying = true;
	grid->set_filter(needle, column);
	applying = false;
	_filter_changed();
}

void EditorDataFilterBar::_filter_changed() {
	DataTableGrid *grid = _get_grid();
	if (!grid) {
		return;
	}
	if (!applying && grid->get_filter_text().is_empty() && !field->get_text().is_empty() && timer->is_stopped()) {
		field->set_text(String()); // The grid was cleared from outside (another table).
	}
	const Ref<DataTable> table = grid->get_table();
	count->set_visible(table.is_valid() && !grid->get_filter_text().is_empty());
	count->set_text(count->is_visible() ? vformat(TTR("%d / %d rows"), grid->get_shown_row_count(), table->get_row_count()) : String());
}

void EditorDataFilterBar::_field_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	DataTableGrid *grid = _get_grid();
	if (key->get_keycode() == Key::ESCAPE) {
		if (field->get_text().is_empty() && grid) {
			grid->grab_focus(); // A second Escape returns to the table.
		}
		field->set_text(String());
		timer->stop();
		_apply();
	} else if (key->get_keycode() == Key::ENTER || key->get_keycode() == Key::KP_ENTER || key->get_keycode() == Key::DOWN) {
		timer->stop();
		_apply();
		if (grid) {
			grid->grab_focus();
		}
	} else {
		return;
	}
	field->accept_event();
}

void EditorDataFilterBar::_grid_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	DataTableGrid *grid = _get_grid();
	if (grid && key.is_valid() && key->is_pressed() && !key->is_echo() && find_shortcut->matches_event(p_event)) {
		field->grab_focus();
		field->select_all();
		grid->accept_event();
	}
}

EditorDataFilterBar::EditorDataFilterBar(DataTableGrid *p_grid) {
	ERR_FAIL_NULL(p_grid);
	grid_id = p_grid->get_instance_id();
	find_shortcut = ED_SHORTCUT("data_table_grid/find", TTRC("Filter Rows"), KeyModifierMask::CMD_OR_CTRL | Key::F);
	set_h_size_flags(SIZE_EXPAND_FILL);

	field = memnew(LineEdit);
	field->set_placeholder(TTR("Filter rows"));
	field->set_tooltip_text(vformat(TTR("Shows the rows with a cell that contains the text (%s in the table, Escape clears). \"column: text\" searches one column. Edited and new rows stay shown until the text changes."), find_shortcut->get_as_text()));
	field->set_clear_button_enabled(true);
	field->set_h_size_flags(SIZE_EXPAND_FILL);
	field->connect(SceneStringName(text_changed), callable_mp(this, &EditorDataFilterBar::_text_changed));
	field->connect(SceneStringName(gui_input), callable_mp(this, &EditorDataFilterBar::_field_gui_input));
	add_child(field);

	count = memnew(Label);
	count->hide();
	add_child(count);

	timer = memnew(Timer);
	timer->set_one_shot(true);
	timer->set_wait_time(0.2);
	timer->connect("timeout", callable_mp(this, &EditorDataFilterBar::_apply));
	add_child(timer);

	p_grid->connect(SNAME("filter_changed"), callable_mp(this, &EditorDataFilterBar::_filter_changed));
	p_grid->connect(SceneStringName(gui_input), callable_mp(this, &EditorDataFilterBar::_grid_gui_input));
}
