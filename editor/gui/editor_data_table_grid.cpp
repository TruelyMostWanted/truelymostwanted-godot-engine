/**************************************************************************/
/*  editor_data_table_grid.cpp                                            */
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

#include "editor_data_table_grid.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/data/editor_data_table.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"

bool EditorDataTableGrid::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name != StringName(CELL_PROPERTY) || !is_editing()) {
		return false;
	}
	r_ret = get_cell_edit_value();
	return true;
}

bool EditorDataTableGrid::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name != StringName(CELL_PROPERTY) || !is_editing()) {
		return false;
	}
	set_cell_edit_value(p_value);
	return true;
}

void EditorDataTableGrid::_property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing) {
	if (!is_editing()) {
		return;
	}
	set_cell_edit_value(p_value);
	// Pickers and toggles finish with one change; text and numbers wait for Enter, Tab or a focus change.
	const Variant::Type type = p_value.get_type();
	if (!p_changing && (type == Variant::OBJECT || type == Variant::COLOR || type == Variant::BOOL)) {
		submit_cell_edit(p_value);
	}
}

Control *EditorDataTableGrid::_create_cell_editor(int p_row, int p_column) {
	Control *editor = DataTableGrid::_create_cell_editor(p_row, p_column);
	if (editor) {
		return editor;
	}
	const Ref<DataTable> source = get_table();
	const Variant::Type type = source->get_column_type(p_column);
	if (type == Variant::NIL && get_cell_edit_value().get_type() == Variant::PACKED_STRING_ARRAY) {
		return nullptr; // Plural forms in a Variant column: the grid's lines editor, one form per line.
	}
	const Ref<DataTableSchema> schema = source->get_schema();
	const Ref<DataTableColumn> field = schema.is_valid() ? schema->get_column(source->get_column_name(p_column)) : Ref<DataTableColumn>();
	const PropertyHint hint = field.is_valid() ? field->get_hint() : PROPERTY_HINT_NONE;
	const String hint_string = field.is_valid() ? field->get_hint_string() : String();
	EditorProperty *property = EditorInspector::instantiate_property_editor(this, type, CELL_PROPERTY, hint, hint_string, PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_NIL_IS_VARIANT);
	if (!property) {
		return nullptr;
	}
	property->set_object_and_property(this, CELL_PROPERTY);
	property->set_draw_label(false);
	property->set_name_split_ratio(0);
	property->set_selectable(false);
	property->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	property->connect(SNAME("property_changed"), callable_mp(this, &EditorDataTableGrid::_property_changed));
	property->update_property();
	return property;
}

Ref<Texture2D> EditorDataTableGrid::_get_column_type_icon(int p_column) const {
	const Ref<DataTable> source = get_table();
	if (source.is_null()) {
		return Ref<Texture2D>();
	}
	const Variant::Type type = source->get_column_type(p_column);
	return get_editor_theme_icon(type == Variant::NIL ? StringName("Variant") : StringName(Variant::get_type_name(type)));
}

const EditorDataTable *EditorDataTableGrid::_get_editor_table() const {
	return Object::cast_to<EditorDataTable>(get_table().ptr());
}

Color EditorDataTableGrid::_get_state_color(int p_row, int p_column) const {
	const EditorDataTable *source = _get_editor_table();
	if (!source) {
		return Color(0, 0, 0, 0);
	}
	switch (source->get_cell_state(p_row, p_column)) {
		case EditorDataTable::CELL_STATE_INVALID:
			return get_theme_color(SNAME("error_color"), EditorStringName(Editor));
		case EditorDataTable::CELL_STATE_MISSING:
			return get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
		case EditorDataTable::CELL_STATE_MODIFIED:
			return get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
		default:
			return Color(0, 0, 0, 0);
	}
}

Color EditorDataTableGrid::_get_cell_background_color(int p_row, int p_column) const {
	const Color color = DataTableGrid::_get_cell_background_color(p_row, p_column);
	if (color.a > 0) {
		return color;
	}
	const Color state = _get_state_color(p_row, p_column);
	return state.a > 0 ? Color(state, 0.18) : state;
}

Color EditorDataTableGrid::_get_cell_font_color(int p_row, int p_column) const {
	const Color color = DataTableGrid::_get_cell_font_color(p_row, p_column);
	if (color.a > 0) {
		return color;
	}
	const EditorDataTable *source = _get_editor_table();
	// Invalid values stay readable in the error color; gaps and pending edits are marked by their background.
	return source && source->get_cell_state(p_row, p_column) == EditorDataTable::CELL_STATE_INVALID ? _get_state_color(p_row, p_column) : Color(0, 0, 0, 0);
}

String EditorDataTableGrid::_get_cell_tooltip(int p_row, int p_column) const {
	const String tooltip = DataTableGrid::_get_cell_tooltip(p_row, p_column);
	if (!tooltip.is_empty()) {
		return tooltip;
	}
	const EditorDataTable *source = _get_editor_table();
	return source ? source->get_cell_message(p_row, p_column) : String();
}

Vector2i EditorDataTableGrid::get_cell_at_position(const Point2 &p_position) const {
	int view_row = -1;
	int column = -1;
	if (!_get_cell_at(p_position, view_row, column) || view_row < 0 || column < 0) {
		return Vector2i(-1, -1);
	}
	return Vector2i(column, get_table_row(view_row));
}

// Search.

void EditorDataTableGrid::_apply_filter() {
	const Ref<DataTable> source = get_table();
	if (source.is_null()) {
		_update_count();
		return;
	}
	// "column: text" searches one column when the part before the colon names one; otherwise all columns.
	String needle = filter_text.strip_edges();
	int scope = -1;
	const int colon = needle.find_char(':');
	if (colon > 0) {
		const String column_name = needle.substr(0, colon).strip_edges();
		for (int column = 0; column < source->get_column_count(); column++) {
			if (String(source->get_column_name(column)).nocasecmp_to(column_name) == 0) {
				scope = column;
				needle = needle.substr(colon + 1).strip_edges();
				break;
			}
		}
	}
	LocalVector<uint8_t> hidden;
	const EditorDataTable *editor_table = _get_editor_table();
	PackedInt32Array found;
	if (!needle.is_empty() && editor_table && editor_table->find_rows(needle, scope, found)) {
		hidden.resize(source->get_row_count());
		for (uint8_t &flag : hidden) {
			flag = 1;
		}
		for (int row : found) {
			if (row >= 0 && row < int(hidden.size())) {
				hidden[row] = 0;
			}
		}
	} else if (!needle.is_empty()) {
		const int rows = source->get_row_count();
		const int columns = source->get_column_count();
		hidden.resize_initialized(rows);
		for (int row = 0; row < rows; row++) {
			bool found = false;
			for (int column = scope >= 0 ? scope : 0; column < (scope >= 0 ? scope + 1 : columns) && !found; column++) {
				found = _get_cell_text(row, column).containsn(needle);
			}
			hidden[row] = found ? 0 : 1;
		}
	}
	_set_rows_hidden(hidden);
}

void EditorDataTableGrid::set_filter_text(const String &p_text) {
	filter_text = p_text;
	search_timer->stop();
	LineEdit *field = Object::cast_to<LineEdit>(ObjectDB::get_instance(search_field_id));
	if (field && field->get_text() != p_text) {
		field->set_text(p_text);
	}
	_apply_filter();
}

void EditorDataTableGrid::set_table(const Ref<DataTable> &p_table) {
	const Ref<DataTable> old_table = get_table();
	if (old_table.is_valid() && old_table != p_table) {
		old_table->disconnect(SNAME("columns_changed"), callable_mp(this, &EditorDataTableGrid::_apply_filter));
	}
	if (old_table != p_table) {
		// Another file or table: its rows are not filtered by the text typed for the last one.
		filter_text = String();
		search_timer->stop();
		LineEdit *field = Object::cast_to<LineEdit>(ObjectDB::get_instance(search_field_id));
		if (field) {
			field->set_text(String());
		}
	}
	DataTableGrid::set_table(p_table);
	// A reload or a column change: filter again (after DataTableGrid's own handler, connected first).
	if (p_table.is_valid() && !p_table->is_connected(SNAME("columns_changed"), callable_mp(this, &EditorDataTableGrid::_apply_filter))) {
		p_table->connect(SNAME("columns_changed"), callable_mp(this, &EditorDataTableGrid::_apply_filter));
	}
	_apply_filter();
}

void EditorDataTableGrid::_rows_changed() {
	DataTableGrid::_rows_changed();
	_update_count();
}

void EditorDataTableGrid::_update_count() {
	Label *count = Object::cast_to<Label>(ObjectDB::get_instance(match_label_id));
	if (count) {
		const Ref<DataTable> source = get_table();
		count->set_visible(source.is_valid() && !filter_text.strip_edges().is_empty());
		count->set_text(count->is_visible() ? vformat(TTR("%d / %d rows"), get_shown_row_count(), source->get_row_count()) : String());
	}
	if (no_match_label) {
		no_match_label->set_visible(get_table().is_valid() && !filter_text.strip_edges().is_empty() && get_shown_row_count() == 0);
	}
}

void EditorDataTableGrid::_search_text_changed(const String &p_text) {
	filter_text = p_text;
	search_timer->start(); // Filter once typing pauses: every pass reads all cells.
}

void EditorDataTableGrid::_search_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	LineEdit *field = Object::cast_to<LineEdit>(ObjectDB::get_instance(search_field_id));
	if (key->get_keycode() == Key::ESCAPE) {
		if (filter_text.is_empty()) {
			grab_focus(); // A second Escape returns to the table.
		}
		set_filter_text(String());
	} else if (key->get_keycode() == Key::ENTER || key->get_keycode() == Key::KP_ENTER || key->get_keycode() == Key::DOWN) {
		set_filter_text(filter_text);
		grab_focus();
	} else {
		return;
	}
	if (field) {
		field->accept_event();
	}
}

void EditorDataTableGrid::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	LineEdit *field = Object::cast_to<LineEdit>(ObjectDB::get_instance(search_field_id));
	if (field && key.is_valid() && key->is_pressed() && !key->is_echo() && find_shortcut->matches_event(p_event)) {
		field->grab_focus();
		field->select_all();
		accept_event();
		return;
	}
	DataTableGrid::gui_input(p_event);
}

HBoxContainer *EditorDataTableGrid::create_search_bar() {
	ERR_FAIL_COND_V_MSG(search_field_id.is_valid(), nullptr, "The search bar of this grid exists already.");
	HBoxContainer *bar = memnew(HBoxContainer);
	bar->set_h_size_flags(SIZE_EXPAND_FILL);
	LineEdit *field = memnew(LineEdit);
	field->set_placeholder(TTR("Filter rows"));
	field->set_tooltip_text(vformat(TTR("Shows the rows with a cell that contains the text (%s in the table, Escape clears). \"column: text\" searches one column. Edited and new rows stay shown until the text changes."), find_shortcut->get_as_text()));
	field->set_clear_button_enabled(true);
	field->set_h_size_flags(SIZE_EXPAND_FILL);
	field->set_text(filter_text);
	field->connect(SceneStringName(text_changed), callable_mp(this, &EditorDataTableGrid::_search_text_changed));
	field->connect(SceneStringName(gui_input), callable_mp(this, &EditorDataTableGrid::_search_gui_input));
	bar->add_child(field);
	Label *count = memnew(Label);
	count->hide();
	bar->add_child(count);
	search_field_id = field->get_instance_id();
	match_label_id = count->get_instance_id();
	return bar;
}

void EditorDataTableGrid::populate_editor_theme(const Ref<Theme> &p_theme) {
	const StringName tree = SNAME("Tree");
	const StringName grid = SNAME("DataTableGrid");
	for (const char *style_name : { "panel", "focus", "title_button_normal", "hovered", "selected", "selected_focus", "cursor", "cursor_unfocused" }) {
		p_theme->set_stylebox(style_name, grid, p_theme->get_stylebox(style_name, tree));
	}
	for (const char *color_name : { "font_color", "font_selected_color", "font_disabled_color", "title_button_color", "guide_color" }) {
		p_theme->set_color(color_name, grid, p_theme->get_color(color_name, tree));
	}
	for (const char *font_name : { "font", "title_button_font" }) {
		p_theme->set_font(font_name, grid, p_theme->get_font(font_name, tree));
	}
	for (const char *size_name : { "font_size", "title_button_font_size" }) {
		p_theme->set_font_size(size_name, grid, p_theme->get_font_size(size_name, tree));
	}
	for (const char *icon_name : { "checked", "unchecked" }) {
		p_theme->set_icon(icon_name, grid, p_theme->get_icon(icon_name, tree));
	}
	p_theme->set_icon("sort_ascending", grid, p_theme->get_icon(SNAME("ArrowUp"), EditorStringName(EditorIcons)));
	p_theme->set_icon("sort_descending", grid, p_theme->get_icon(SNAME("ArrowDown"), EditorStringName(EditorIcons)));
	for (const char *constant_name : { "h_separation", "v_separation" }) {
		p_theme->set_constant(constant_name, grid, p_theme->get_constant(constant_name, tree));
	}
}

EditorDataTableGrid::EditorDataTableGrid() {
	find_shortcut = ED_SHORTCUT("data_table_grid/find", TTRC("Filter Rows"), KeyModifierMask::CMD_OR_CTRL | Key::F);
	no_match_label = memnew(Label(TTR("No rows match")));
	no_match_label->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	no_match_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	no_match_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	no_match_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	no_match_label->set_theme_type_variation("HeaderSmall");
	no_match_label->hide();
	add_child(no_match_label, false, INTERNAL_MODE_FRONT);

	search_timer = memnew(Timer);
	search_timer->set_one_shot(true);
	search_timer->set_wait_time(0.2);
	search_timer->connect("timeout", callable_mp(this, &EditorDataTableGrid::_apply_filter));
	add_child(search_timer, false, INTERNAL_MODE_FRONT);
}
