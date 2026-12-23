/**************************************************************************/
/*  picker_calendar.cpp                                                   */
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

#include "picker_calendar.h"

#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/spin_box.h"
#include "scene/resources/style_box_flat.h"

int64_t PickerCalendar::_get_page_of(int64_t p_day) {
	const Dictionary parts = DateTime::from_unix_microseconds(p_day * DAY).to_dictionary(DateTime::UTC);
	return int64_t(parts["year"]) * 12 + int64_t(parts["month"]) - 1;
}

int64_t PickerCalendar::_get_first_day(int64_t p_page) {
	return DateTime::from_parts(p_page / 12, p_page % 12 + 1, 1, 0, 0, 0, DateTime::UTC).get_unix_microseconds() / DAY;
}

int64_t PickerCalendar::_to_day(const DateTime &p_date) const {
	const Dictionary parts = p_date.to_dictionary(offset_minutes);
	return DateTime::from_parts(parts["year"], parts["month"], parts["day"], 0, 0, 0, DateTime::UTC).get_unix_microseconds() / DAY;
}

void PickerCalendar::_count_days() {
	picked_day = day.is_empty() ? NO_DAY : _to_day(day);
	min_day = min_value.is_empty() ? FIRST_DAY : _to_day(min_value);
	max_day = max_value.is_empty() ? LAST_DAY : _to_day(max_value);
}

bool PickerCalendar::_can_pick(int64_t p_day) const {
	return editable && p_day >= min_day && p_day <= max_day;
}

int PickerCalendar::_get_focused_cell() const {
	for (int i = 0; i < CELLS; i++) {
		if (cells[i]->has_focus()) {
			return i;
		}
	}
	return -1;
}

void PickerCalendar::_show_page(int64_t p_page) {
	const int64_t new_page = CLAMP(p_page, _get_page_of(min_day), _get_page_of(max_day));
	if (new_page != page) {
		// The same day of the other month, or its last one.
		const int64_t day_of_month = cursor - _get_first_day(_get_page_of(cursor));
		cursor = _get_first_day(new_page) + MIN(day_of_month, DateTime::days_in_month(new_page / 12, new_page % 12 + 1) - 1);
		page = new_page;
	}
	_update();
}

void PickerCalendar::_turn_page(int p_direction) {
	if (editable) {
		_show_page(page + p_direction);
	}
}

void PickerCalendar::_update() {
	const int64_t first_day = _get_first_day(page);
	const int64_t last_day = first_day + DateTime::days_in_month(page / 12, page % 12 + 1) - 1;
	const int64_t weekday = Math::posmod(first_day + 4, int64_t(COLUMNS)); // 1 January 1970 was a Thursday.
	const int64_t today = _to_day(DateTime::now());
	const int focused_cell = _get_focused_cell();
	first_cell = first_day - Math::posmod(weekday - first_weekday, int64_t(COLUMNS));

	if (focused_cell < 0) {
		cursor = first_day;
		if (picked_day >= first_day && picked_day <= last_day) {
			cursor = picked_day;
		} else if (today >= first_day && today <= last_day) {
			cursor = today;
		}
	}
	cursor = CLAMP(cursor, MAX(min_day, first_cell), MIN(max_day, first_cell + CELLS - 1));

	_update_header();
	for (int i = 0; i < CELLS; i++) {
		const int64_t cell_day = first_cell + i;
		_update_cell(i, cell_day, (cell_day < first_day || cell_day > last_day ? LOOK_OTHER_MONTH : 0) | (cell_day == today ? LOOK_TODAY : 0) | (cell_day == picked_day ? LOOK_PICKED : 0));
	}

	// The focus stays on the date, not on the cell. It moves before the old cell may lose its focus mode.
	Button *cursor_cell = cells[cursor - first_cell];
	cursor_cell->set_focus_mode(editable ? FOCUS_ALL : FOCUS_NONE);
	if (editable && focused_cell >= 0 && cells[focused_cell] != cursor_cell && cursor_cell->is_visible_in_tree()) {
		cursor_cell->grab_focus(!cells[focused_cell]->has_focus(true));
	}
	for (int i = 0; i < CELLS; i++) {
		if (cells[i] != cursor_cell) {
			cells[i]->set_focus_mode(_can_pick(first_cell + i) ? FOCUS_CLICK : FOCUS_NONE);
		}
	}
}

void PickerCalendar::_update_header() {
	const int64_t first_page = _get_page_of(min_day);
	const int64_t last_page = _get_page_of(max_day);
	previous->set_disabled(!editable || page <= first_page);
	next->set_disabled(!editable || page >= last_page);

	month->set_disabled(!editable);
	month->select(page % 12);
	for (int i = 0; i < 12; i++) {
		const int64_t item_page = page - page % 12 + i;
		month->set_item_disabled(i, item_page < first_page || item_page > last_page);
	}

	updating = true;
	year->set_editable(editable);
	year->set_self_modulate(Color(1, 1, 1, editable ? 1.0 : 0.5)); // Only its arrows. SpinBox never draws them in its own colors for this.
	year->set_min(first_page / 12);
	year->set_max(last_page / 12);
	year->set_value(page / 12);
	updating = false;

	for (Control *control : { (Control *)previous, (Control *)month, (Control *)year->get_line_edit(), (Control *)next }) {
		control->set_focus_mode(editable ? FOCUS_ALL : FOCUS_NONE);
	}
	for (Label *weekday : weekdays) {
		weekday->set_self_modulate(Color(1, 1, 1, editable ? 0.8 : 0.4)); // Weaker than the days.
	}
	for (int i = 0; i < COLUMNS; i++) {
		const String names[COLUMNS] = { ETR("Su"), ETR("Mo"), ETR("Tu"), ETR("We"), ETR("Th"), ETR("Fr"), ETR("Sa") };
		weekdays[i]->set_text(names[(first_weekday + i) % COLUMNS]);
	}
}

void PickerCalendar::_update_cell(int p_cell, int64_t p_day, int p_look) {
	Button *cell = cells[p_cell];
	cell->set_disabled(!_can_pick(p_day));
	_update_look(p_cell, p_look);
	if (p_day < FIRST_DAY || p_day > LAST_DAY) { // Before the year 1 or after 9999.
		cell->set_text(String());
		cell->set_accessibility_name(String());
		return;
	}

	const DateTime date = DateTime::from_unix_microseconds(p_day * DAY);
	cell->set_text(date.format("d", DateTime::UTC));
	cell->set_accessibility_name(date.format("dddd, d MMMM yyyy", DateTime::UTC));
}

// Every day is flat, with a box only under the mouse. The picked day is filled, today has a frame.
void PickerCalendar::_update_look(int p_cell, int p_look) {
	if (looks[p_cell] == p_look || picked_style.is_null() || today_style.is_null()) {
		return;
	}
	looks[p_cell] = p_look;
	Button *cell = cells[p_cell];
	const bool is_picked = (p_look & LOOK_PICKED) != 0;
	PickerNumberField::add_flat_styles(cell, this);

	cell->begin_bulk_theme_override();
	for (const String state : PickerNumberField::BUTTON_STATES) {
		if (!(p_look & (LOOK_PICKED | LOOK_TODAY)) || !cell->has_theme_stylebox_override(state)) {
			continue;
		}
		const Ref<StyleBox> cell_style = cell->get_theme_stylebox(state);
		const bool is_disabled = state.begins_with("disabled");
		if (!is_picked && !is_disabled && !state.begins_with("normal")) {
			// The box under the mouse keeps the frame of today.
			const Ref<StyleBoxFlat> box = cell_style;
			const Ref<StyleBoxFlat> frame = today_style;
			if (box.is_valid() && frame.is_valid()) {
				for (const Side side : { SIDE_LEFT, SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM }) {
					box->set_border_width(side, frame->get_border_width(side));
				}
				box->set_border_color(frame->get_border_color());
			}
			continue;
		}

		const Ref<StyleBox> style = (is_picked ? picked_style : today_style)->duplicate();
		const Ref<StyleBoxFlat> flat = style;
		if (is_picked && is_disabled && flat.is_valid()) {
			flat->set_bg_color(flat->get_bg_color() * Color(1, 1, 1, 0.5));
		}
		// As low as the other days.
		style->set_content_margin_individual(cell_style->get_margin(SIDE_LEFT), 0, cell_style->get_margin(SIDE_RIGHT), 0);
		cell->add_theme_style_override(state, style);
	}

	for (const char *color : { "font_color", "font_focus_color", "font_hover_color", "font_pressed_color", "font_disabled_color" }) {
		cell->remove_theme_color_override(color);
	}
	const Color label_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	if (is_picked) {
		for (const char *color : { "font_color", "font_focus_color", "font_hover_color", "font_pressed_color" }) {
			cell->add_theme_color_override(color, picked_font_color);
		}
		cell->add_theme_color_override("font_disabled_color", picked_font_color * Color(1, 1, 1, 0.54));
	} else {
		const Color day_color = label_color * Color(1, 1, 1, p_look & LOOK_OTHER_MONTH ? 0.5 : 1.0);
		cell->add_theme_color_override(SceneStringName(font_color), day_color);
		cell->add_theme_color_override("font_focus_color", day_color);
		if (p_look & LOOK_OTHER_MONTH) {
			cell->add_theme_color_override("font_disabled_color", label_color * Color(1, 1, 1, 0.28));
		}
	}
	cell->end_bulk_theme_override();
}

void PickerCalendar::_update_theme() {
	const float scale = get_theme_default_base_scale();
	days->add_theme_constant_override("h_separation", Math::round(2 * scale));
	days->add_theme_constant_override("v_separation", Math::round(2 * scale));

	// As wide as four digits need.
	LineEdit *line_edit = year->get_line_edit();
	const float text_width = get_theme_font(SceneStringName(font), SNAME("LineEdit"))->get_string_size("8888", HORIZONTAL_ALIGNMENT_LEFT, -1, get_theme_font_size(SceneStringName(font_size), SNAME("LineEdit"))).width;
	const float margins = MAX(get_theme_stylebox(CoreStringName(normal), SNAME("LineEdit"))->get_minimum_size().width, get_theme_stylebox(SNAME("read_only"), SNAME("LineEdit"))->get_minimum_size().width);
	line_edit->set_custom_minimum_size(Size2(Math::ceil(text_width + margins + get_theme_constant(SNAME("caret_width"), SNAME("LineEdit"))), 0));

	// The icons are made for the folded items of a Tree, more than half transparent.
	for (Button *button : { previous, next }) {
		PickerNumberField::add_flat_styles(button, this);
		for (const char *color : { "icon_normal_color", "icon_focus_color", "icon_hover_color", "icon_pressed_color", "icon_disabled_color" }) {
			button->add_theme_color_override(color, get_theme_color(color, SNAME("Button")) * Color(1, 1, 1, 2.1));
		}
	}
	_update_arrows();

	for (int &look : looks) {
		look = -1;
	}
	_update();
}

void PickerCalendar::_update_arrows() {
	const Ref<Texture2D> left = get_theme_icon(SNAME("arrow_collapsed_mirrored"), SNAME("Tree"));
	const Ref<Texture2D> right = get_theme_icon(SNAME("arrow_collapsed"), SNAME("Tree"));
	previous->set_button_icon(is_layout_rtl() ? right : left);
	next->set_button_icon(is_layout_rtl() ? left : right);
}

bool PickerCalendar::_move_cursor(int64_t p_day) {
	if (!_can_pick(p_day)) {
		return false;
	}
	cursor = p_day;
	if (p_day < first_cell || p_day >= first_cell + CELLS) {
		_show_page(_get_page_of(p_day));
	} else {
		_update();
	}
	return true;
}

// A stick sends many events while it is held, only the one that pressed the action counts.
static bool _picker_calendar_is_pressed(const Ref<InputEvent> &p_event, const StringName &p_action) {
	return p_event->is_action_pressed(p_action, true, true) &&
			(Ref<InputEventJoypadMotion>(p_event).is_null() || Input::get_singleton()->is_action_just_pressed_by_event(p_action, p_event));
}

// For every control inside, a key event only reaches the focused one.
void PickerCalendar::_page_gui_input(const Ref<InputEvent> &p_event) {
	int direction = 0;
	const Ref<InputEventJoypadButton> joypad_button = p_event;
	if (joypad_button.is_valid() && joypad_button->is_pressed()) {
		// They lie like the arrows of the header, from right to left the left one is the next month.
		if (joypad_button->get_button_index() == JoyButton::LEFT_SHOULDER) {
			direction = is_layout_rtl() ? 1 : -1;
		} else if (joypad_button->get_button_index() == JoyButton::RIGHT_SHOULDER) {
			direction = is_layout_rtl() ? -1 : 1;
		}
	}
	if (direction == 0 && _picker_calendar_is_pressed(p_event, SNAME("ui_page_up"))) {
		direction = -1;
	} else if (direction == 0 && _picker_calendar_is_pressed(p_event, SNAME("ui_page_down"))) {
		direction = 1;
	}
	if (direction != 0) {
		accept_event();
		_turn_page(direction);
	}
}

void PickerCalendar::_day_gui_input(const Ref<InputEvent> &p_event, int p_cell) {
	by_accept = p_event->is_action("ui_accept", true);
	const int64_t cell_day = first_cell + p_cell;
	const int forward = is_layout_rtl() ? -1 : 1;
	if (_picker_calendar_is_pressed(p_event, SNAME("ui_left"))) {
		accept_event();
		_move_cursor(cell_day - forward);
	} else if (_picker_calendar_is_pressed(p_event, SNAME("ui_right"))) {
		accept_event();
		_move_cursor(cell_day + forward);
	} else if (_picker_calendar_is_pressed(p_event, SNAME("ui_up"))) {
		// Above the first and below the last row the focus leaves the days, else a gamepad could never do that.
		if (p_cell >= COLUMNS && _move_cursor(cell_day - COLUMNS)) {
			accept_event();
		}
	} else if (_picker_calendar_is_pressed(p_event, SNAME("ui_down"))) {
		if (p_cell < CELLS - COLUMNS && _move_cursor(cell_day + COLUMNS)) {
			accept_event();
		}
	} else {
		_page_gui_input(p_event);
	}
}

void PickerCalendar::_day_pressed(int p_cell) {
	const int64_t picked = first_cell + p_cell;
	if (!is_visible_in_tree() || !_can_pick(picked)) { // A cell that is hidden while held sends `pressed` too.
		return;
	}
	if (picked == FIRST_DAY) {
		// East of UTC, 00:00 is before the range, so it comes from the second day.
		const int64_t second_day = DateTime::from_parts(1, 1, 2, 0, 0, 0, offset_minutes).get_unix_microseconds();
		day = DateTime::from_unix_microseconds(MAX(second_day - DAY, DateTime::MIN_UNIX_MICROSECONDS));
	} else {
		const Dictionary parts = DateTime::from_unix_microseconds(picked * DAY).to_dictionary(DateTime::UTC);
		day = DateTime::from_parts(parts["year"], parts["month"], parts["day"], 0, 0, 0, offset_minutes);
	}
	picked_day = picked;
	cursor = picked;
	_show_page(_get_page_of(picked));
	accept_event(); // A script may remove the popup around it, then the viewport cannot mark the click as handled.
	emit_signal(SNAME("day_picked")); // The last line: a script may have freed the calendar.
}

void PickerCalendar::_month_selected(int p_index) {
	_show_page(page - page % 12 + p_index);
}

void PickerCalendar::_year_changed(double p_value) {
	if (!updating) {
		_show_page(int64_t(p_value) * 12 + page % 12);
	}
}

void PickerCalendar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED: {
			_update_arrows();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_arrows();
			_update(); // The names for a screen reader.
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				_update(); // It may be another day by now.
			}
		} break;
	}
}

void PickerCalendar::_bind_methods() {
	ADD_SIGNAL(MethodInfo("day_picked"));
}

void PickerCalendar::set_day(const DateTime &p_day) {
	if (day != p_day) {
		day = p_day;
		_count_days();
		_update();
	}
}

DateTime PickerCalendar::get_day() const {
	return day.start_of_day(offset_minutes);
}

void PickerCalendar::set_limits(const DateTime &p_min_value, const DateTime &p_max_value) {
	if (min_value != p_min_value || max_value != p_max_value) {
		min_value = p_min_value;
		max_value = p_max_value;
		_count_days();
		_show_page(page);
	}
}

void PickerCalendar::set_first_weekday(int p_weekday) {
	ERR_FAIL_INDEX(p_weekday, COLUMNS);
	first_weekday = p_weekday;
	_update();
}

void PickerCalendar::set_offset_minutes(int64_t p_offset_minutes) {
	offset_minutes = p_offset_minutes;
	_count_days();
	_show_page(page);
}

void PickerCalendar::set_editable(bool p_editable) {
	if (editable != p_editable) {
		editable = p_editable;
		_update();
	}
}

void PickerCalendar::set_buttons_height(int p_height) {
	const int height = MAX(p_height, 0);
	for (Button *button : { previous, next }) {
		button->set_custom_minimum_size(Size2(height, height));
	}
	month->set_custom_minimum_size(Size2(0, height));
	year->set_custom_minimum_size(Size2(0, height));
	for (Button *cell : cells) {
		cell->set_custom_minimum_size(Size2(height, height));
	}
}

void PickerCalendar::set_look(const Ref<StyleBox> &p_day_picked, const Color &p_day_picked_font_color, const Ref<StyleBox> &p_day_today, int p_weekday_font_size) {
	picked_style = p_day_picked;
	picked_font_color = p_day_picked_font_color;
	today_style = p_day_today;
	for (Label *weekday : weekdays) {
		weekday->add_theme_font_size_override(SceneStringName(font_size), p_weekday_font_size);
	}
	for (int &look : looks) {
		look = -1;
	}
	_update();
}

void PickerCalendar::show_month_of(const DateTime &p_date) {
	_show_page(_get_page_of(_to_day(p_date.is_empty() ? DateTime::now() : p_date)));
}

void PickerCalendar::focus_day() {
	if (!editable || !is_inside_tree() || !is_visible_in_tree()) {
		return;
	}
	cursor = CLAMP(picked_day == NO_DAY ? _to_day(DateTime::now()) : picked_day, min_day, max_day);
	const int64_t target = cursor;
	_show_page(_get_page_of(target));
	cells[target - first_cell]->grab_focus();
	cursor = target;
	_update();
}

PickerCalendar::PickerCalendar() {
	HBoxContainer *header = memnew(HBoxContainer);
	header->set_name("Header");
	add_child(header);

	previous = memnew(Button);
	previous->set_name("Previous");
	previous->set_tooltip_text(ETR("Previous month"));
	previous->set_accessibility_name(ETR("Previous month"));
	previous->connect(SceneStringName(pressed), callable_mp(this, &PickerCalendar::_turn_page).bind(-1));
	header->add_child(previous);

	month = memnew(OptionButton);
	month->set_name("Month");
	month->set_accessibility_name(ETR("Month"));
	month->set_h_size_flags(SIZE_EXPAND_FILL);
	const String names[12] = { ETR("January"), ETR("February"), ETR("March"), ETR("April"), ETR("May"), ETR("June"), ETR("July"), ETR("August"), ETR("September"), ETR("October"), ETR("November"), ETR("December") };
	for (const String &month_name : names) {
		month->add_item(month_name);
	}
	month->connect(SceneStringName(item_selected), callable_mp(this, &PickerCalendar::_month_selected));
	header->add_child(month);

	year = memnew(SpinBox);
	year->set_name("Year");
	year->set_accessibility_name(ETR("Year"));
	year->set_localize_numeral_system(false);
	year->set_select_all_on_focus(true);
	year->connect(SceneStringName(value_changed), callable_mp(this, &PickerCalendar::_year_changed));
	header->add_child(year);
	LineEdit *line_edit = year->get_line_edit();
	line_edit->add_theme_constant_override("minimum_character_width", 0); // The width comes from _update_theme().
	line_edit->set_virtual_keyboard_type(LineEdit::KEYBOARD_TYPE_NUMBER);

	next = memnew(Button);
	next->set_name("Next");
	next->set_tooltip_text(ETR("Next month"));
	next->set_accessibility_name(ETR("Next month"));
	next->connect(SceneStringName(pressed), callable_mp(this, &PickerCalendar::_turn_page).bind(1));
	header->add_child(next);

	for (Button *button : { previous, next }) {
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	}
	for (Control *control : { (Control *)previous, (Control *)month, (Control *)line_edit, (Control *)next }) {
		control->connect(SceneStringName(gui_input), callable_mp(this, &PickerCalendar::_page_gui_input));
	}

	days = memnew(GridContainer);
	days->set_name("Days");
	days->set_columns(COLUMNS);
	add_child(days);
	for (Label *&weekday : weekdays) {
		weekday = memnew(Label);
		weekday->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		weekday->set_h_size_flags(SIZE_EXPAND_FILL);
		days->add_child(weekday);
	}
	for (int i = 0; i < CELLS; i++) {
		cells[i] = memnew(Button);
		cells[i]->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		cells[i]->set_h_size_flags(SIZE_EXPAND_FILL);
		cells[i]->connect(SceneStringName(gui_input), callable_mp(this, &PickerCalendar::_day_gui_input).bind(i));
		cells[i]->connect(SceneStringName(pressed), callable_mp(this, &PickerCalendar::_day_pressed).bind(i));
		days->add_child(cells[i]);
	}

	set_buttons_height(24);
	show_month_of(DateTime());
}
