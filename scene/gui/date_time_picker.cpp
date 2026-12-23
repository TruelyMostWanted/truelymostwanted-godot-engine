/**************************************************************************/
/*  date_time_picker.cpp                                                  */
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

#include "date_time_picker.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/button.h"
#include "scene/gui/flex_container.h"
#include "scene/gui/label.h"
#include "scene/gui/picker_calendar.h"
#include "scene/gui/picker_number_field.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"

int64_t DateTimePicker::_get_clock(const DateTime &p_date) const {
	const Dictionary parts = p_date.to_dictionary(offset_minutes);
	return DateTime::from_parts(parts["year"], parts["month"], parts["day"], parts["hour"], parts["minute"], parts["second"], DateTime::UTC).get_unix_microseconds();
}

// The moment may lie outside of the range, then _apply_limits() takes the first or the last one.
int64_t DateTimePicker::_from_clock(int64_t p_clock) const {
	if (p_clock > DateTime::MAX_UNIX_MICROSECONDS) {
		return INT64_MAX;
	}
	// On the first and the last day the zone can lead out of the range, that would print an error. Two days further inside
	// it has the same offset.
	int64_t shift = 0;
	if (p_clock < DateTime::MIN_UNIX_MICROSECONDS + DAY) {
		shift = 2 * DAY;
	} else if (p_clock > DateTime::MAX_UNIX_MICROSECONDS - DAY) {
		shift = -2 * DAY;
	}
	const Dictionary parts = DateTime::from_unix_microseconds(p_clock + shift).to_dictionary(DateTime::UTC);
	return DateTime::from_parts(parts["year"], parts["month"], parts["day"], parts["hour"], parts["minute"], parts["second"], offset_minutes).get_unix_microseconds() - shift;
}

int64_t DateTimePicker::_get_shown_part(const DateTime &p_date) const {
	const int64_t clock = _get_clock(p_date);
	const int64_t time_of_day = Math::posmod(clock, DAY);
	return (date_visible ? clock - time_of_day : 0) + (time_visible ? _cut_hidden_part(time_of_day) : 0);
}

int64_t DateTimePicker::_cut_hidden_part(int64_t p_microseconds) const {
	return p_microseconds - Math::posmod(p_microseconds, UNIT_MICROSECONDS[seconds_visible ? UNIT_SECOND : UNIT_MINUTE]);
}

int64_t DateTimePicker::_get_base() const {
	return value.is_empty() ? DateTime::now().start_of_day(offset_minutes).get_unix_microseconds() : _cut_hidden_part(value.get_unix_microseconds());
}

// Exact, so an hour more never stands still when the clock changes. Without the calendar the day stays.
int64_t DateTimePicker::_get_moved_time(int64_t p_microseconds) const {
	const int64_t base = _get_base();
	const int64_t moved = base + p_microseconds;
	if (date_visible) {
		return moved;
	}
	const int64_t clock = _get_clock(DateTime::from_unix_microseconds(base));
	const int64_t day = clock - Math::posmod(clock, DAY);
	if (moved >= DateTime::MIN_UNIX_MICROSECONDS && moved <= DateTime::MAX_UNIX_MICROSECONDS) {
		const int64_t moved_clock = _get_clock(DateTime::from_unix_microseconds(moved));
		if (moved_clock >= day && moved_clock < day + DAY) {
			return moved;
		}
	}
	return _from_clock(day + Math::posmod(clock + p_microseconds, DAY));
}

// The first step in an empty field only brings 00:00 of today.
int64_t DateTimePicker::_get_stepped_time(int p_unit, int p_direction) const {
	return _get_moved_time(value.is_empty() ? 0 : UNIT_MICROSECONDS[p_unit] * p_direction);
}

DateTimePicker::Limit DateTimePicker::_apply_limits(int64_t p_wanted, DateTime &r_value) const {
	const int64_t earliest = min_value.is_empty() ? DateTime::MIN_UNIX_MICROSECONDS : min_value.get_unix_microseconds();
	const int64_t latest = max_value.is_empty() ? DateTime::MAX_UNIX_MICROSECONDS : max_value.get_unix_microseconds();
	r_value = DateTime::from_unix_microseconds(CLAMP(p_wanted, earliest, latest));
	if (p_wanted >= earliest && p_wanted <= latest) {
		return LIMIT_NONE;
	}
	const bool possible = p_wanted >= DateTime::MIN_UNIX_MICROSECONDS && p_wanted <= DateTime::MAX_UNIX_MICROSECONDS;
	if (possible && _get_shown_part(DateTime::from_unix_microseconds(p_wanted)) == _get_shown_part(r_value)) {
		return LIMIT_NONE;
	}
	return p_wanted < earliest ? LIMIT_EARLIEST : LIMIT_LATEST;
}

void DateTimePicker::_update_value() {
	calendar->set_day(value);
	calendar->show_month_of(value);

	int64_t numbers[UNIT_MAX] = {};
	if (!value.is_empty()) {
		const int64_t time_of_day = Math::posmod(_get_clock(value), DAY);
		numbers[UNIT_HOUR] = time_of_day / UNIT_MICROSECONDS[UNIT_HOUR];
		numbers[UNIT_MINUTE] = time_of_day / UNIT_MICROSECONDS[UNIT_MINUTE] % 60;
		numbers[UNIT_SECOND] = time_of_day / UNIT_MICROSECONDS[UNIT_SECOND] % 60;
	}
	am_pm->set_text(numbers[UNIT_HOUR] < 12 ? ETR("AM") : ETR("PM"));
	if (twelve_hour_clock) {
		numbers[UNIT_HOUR] = (numbers[UNIT_HOUR] + 11) % 12 + 1;
	}
	for (int i = 0; i < UNIT_MAX; i++) {
		if (value.is_empty()) {
			fields[i]->clear_number();
			fields[i]->set_can_step(true, true);
			continue;
		}
		fields[i]->set_number(numbers[i]);
		DateTime stepped;
		const bool can_step_up = _apply_limits(_get_stepped_time(i, 1), stepped) == LIMIT_NONE;
		fields[i]->set_can_step(can_step_up, _apply_limits(_get_stepped_time(i, -1), stepped) == LIMIT_NONE);
	}
}

void DateTimePicker::_update_buttons() {
	for (Button *button : { am_pm, now, clear }) {
		button->set_disabled(!editable);
		button->set_focus_mode(editable ? FOCUS_ALL : FOCUS_NONE);
	}
	for (VBoxContainer *colon_box : colon_boxes) {
		colon_box->set_modulate(Color(1, 1, 1, editable ? 1.0 : 0.5)); // As the units of the fields.
	}
}

void DateTimePicker::_update_visibility() {
	const bool any_button = now_button_visible || clear_button_visible;
	changing_visibility = true;
	calendar->set_visible(date_visible);
	time_box->set_visible(time_visible || (date_visible && any_button));
	fields[UNIT_HOUR]->set_visible(time_visible);
	colon_boxes[0]->set_visible(time_visible);
	fields[UNIT_MINUTE]->set_visible(time_visible);
	colon_boxes[1]->set_visible(time_visible && seconds_visible);
	fields[UNIT_SECOND]->set_visible(time_visible && seconds_visible);
	am_pm_box->set_visible(time_visible && twelve_hour_clock);
	time_gap->set_visible(!date_visible && any_button);
	buttons_box->set_visible(any_button);
	now->set_visible(now_button_visible);
	clear->set_visible(clear_button_visible);
	changing_visibility = false;

	// 18:30 stays 18:30 in every language, but buttons alone follow the calendar.
	time_box->set_layout_direction(time_visible ? LAYOUT_DIRECTION_LTR : LAYOUT_DIRECTION_INHERITED);
	Object::cast_to<Control>(buttons_box->get_child(0))->set_visible(time_visible);
	buttons->set_vertical(time_visible);
	now->set_text(time_visible ? ETR("Now") : ETR("Today"));
	now->set_tooltip_text(time_visible ? ETR("Use the current date and time") : ETR("Use the current date"));

	fields[UNIT_HOUR]->set_two_digits(!twelve_hour_clock);
	fields[UNIT_HOUR]->set_max_number(twelve_hour_clock ? 12 : 23);
	_update_value();
	_update_layout();
	_update_limit_label();
	update_configuration_warnings();
}

// The numbers are the ones of the mockup #982 with a font size of 16.
void DateTimePicker::_update_layout() {
	const int font_size = now->get_theme_font_size(SceneStringName(font_size));
	content->add_theme_constant_override("gap", Math::round(font_size * 1.25f)); // 20

	// As high as the numbers, only the size for touch makes them higher.
	const float number_height = fields[UNIT_HOUR]->get_number_height();
	const int height = theme_cache.buttons_height > number_height * 1.25f ? theme_cache.buttons_height : 0;
	for (Button *button : { am_pm, now, clear }) {
		button->set_custom_minimum_size(Size2(Math::round(font_size * (button == am_pm ? 2.75f : 3.5f)), height)); // 44 or 56
	}

	for (VBoxContainer *colon_box : colon_boxes) {
		Control *colon = Object::cast_to<Control>(colon_box->get_child(1));
		const Size2 colon_size = Size2(Math::round(font_size * 0.25f), 0); // 4
		colon->set_custom_minimum_size(colon_size);
		colon->set_custom_maximum_size(Size2(colon_size.width, -1)); // Else it takes the width of its text if there is room.
	}
	for (VBoxContainer *box : { colon_boxes[0], colon_boxes[1], am_pm_box, buttons_box }) {
		const float center = fields[UNIT_HOUR]->get_buttons_height() + number_height / 2;
		const float box_height = Object::cast_to<Control>(box->get_child(1))->get_combined_minimum_size().height;
		Object::cast_to<Control>(box->get_child(0))->set_custom_minimum_size(Size2(0, MAX(Math::floor(center - box_height / 2), 0)));
	}

	// Below the calendar the time is as wide as it, so the buttons end at the same edge.
	const float widest = MAX(calendar->get_combined_minimum_size().width, time_box->get_combined_minimum_size().width);
	time_box->set_custom_maximum_size(Size2(date_visible ? widest : -1, -1));
}

void DateTimePicker::_update_limit_label() {
	if (shown_limit != LIMIT_NONE) {
		const bool is_earliest = shown_limit == LIMIT_EARLIEST;
		DateTime limit = is_earliest ? min_value : max_value;
		if (limit.is_empty()) {
			limit = DateTime::from_unix_microseconds(is_earliest ? DateTime::MIN_UNIX_MICROSECONDS : DateTime::MAX_UNIX_MICROSECONDS);
		}
		String format = date_visible ? "d MMMM yyyy" : "";
		if (time_visible) {
			format += date_visible ? ", " : "";
			format += twelve_hour_clock ? "h:mm" : "HH:mm";
			format += seconds_visible ? ":ss" : "";
			format += twelve_hour_clock ? " tt" : "";
		}
		const String limit_text = format.is_empty() ? String() : limit.format(format, offset_minutes);
		limit_label->set_text(vformat(is_earliest ? atr(ETR("Earliest: %s")) : atr(ETR("Latest: %s")), limit_text));
	}
	limit_label->set_visible(shown_limit != LIMIT_NONE);
}

void DateTimePicker::_set_shown_limit(Limit p_limit) {
	shown_limit = p_limit;
	limit_unread = p_limit != LIMIT_NONE;
	_update_limit_label();
}

void DateTimePicker::_limits_changed() {
	if (!value.is_empty()) {
		(void)_apply_limits(value.get_unix_microseconds(), value);
	}
	calendar->set_limits(min_value, max_value);
	_update_value();
	_set_shown_limit(LIMIT_NONE);
}

// Only for changes by the player. The signal comes last, a script may change everything in it.
void DateTimePicker::_change_value(int64_t p_wanted) {
	const DateTime old_value = value;
	const Limit limit = _apply_limits(p_wanted, value);
	_update_value();
	// A field that is hidden with the picker still reports its number. The line must not wait for the next opening.
	_set_shown_limit(is_visible_in_tree() ? limit : LIMIT_NONE);
	if (value != old_value) {
		emit_signal(SceneStringName(value_changed), value);
	}
}

void DateTimePicker::_day_picked() {
	const bool only_date = !time_visible;
	const DateTime day = calendar->get_day();
	const bool confirmed = calendar->is_picked_by_accept() && !value.is_empty() && day == value.start_of_day(offset_minutes);
	int64_t wanted = day.get_unix_microseconds();
	if (time_visible && !value.is_empty()) {
		DateTime moved = DateTime::from_unix_microseconds(_get_base());
		const int64_t day_clock = _get_clock(day);
		wanted = _from_clock(day_clock - Math::posmod(day_clock, DAY) + Math::posmod(_get_clock(moved), DAY));
		if (wanted >= DateTime::MIN_UNIX_MICROSECONDS && wanted <= DateTime::MAX_UNIX_MICROSECONDS) {
			const Dictionary parts = day.to_dictionary(offset_minutes);
			moved.change_date(parts["year"], parts["month"], parts["day"], offset_minutes);
			wanted = moved.get_unix_microseconds();
		}
	}
	_change_value(wanted);
	if ((only_date || confirmed) && is_inside_tree()) {
		_accepted();
	}
}

void DateTimePicker::_number_submitted(int64_t p_number, int p_unit) {
	if (changing_visibility) {
		return;
	}
	const int64_t unit = UNIT_MICROSECONDS[p_unit];
	// More than all years together changes nothing, but could overflow.
	int64_t number = MIN(p_number, (DateTime::MAX_UNIX_MICROSECONDS - DateTime::MIN_UNIX_MICROSECONDS) / unit + 1);
	if (!date_visible) {
		number = p_number % (DAY / unit);
	}
	const int64_t clock = _get_clock(DateTime::from_unix_microseconds(_get_base()));
	const int64_t time_of_day = Math::posmod(clock, DAY);
	if (p_unit != UNIT_HOUR) {
		_change_value(_get_moved_time((number - time_of_day / unit % 60) * unit));
		return;
	}
	if (twelve_hour_clock && number > 0 && number <= 12) {
		number = number % 12 + (time_of_day < DAY / 2 ? 0 : 12);
	}
	_change_value(_from_clock(clock - time_of_day + number * unit + time_of_day % unit));
}

void DateTimePicker::_stepped(int p_direction, int p_unit) {
	const int64_t stepped = _get_stepped_time(p_unit, p_direction);
	DateTime limited;
	if (value.is_empty() || _apply_limits(stepped, limited) == LIMIT_NONE) {
		_change_value(stepped);
	}
}

// A button that is hidden while held sends `pressed` too.
void DateTimePicker::_am_pm_pressed() {
	if (is_visible_in_tree() && am_pm->is_visible_in_tree()) {
		accept_event(); // As in PickerCalendar::_day_pressed().
		const int64_t clock = _get_clock(DateTime::from_unix_microseconds(_get_base()));
		_change_value(_from_clock(clock + (Math::posmod(clock, DAY) < DAY / 2 ? DAY / 2 : -DAY / 2)));
	}
}

void DateTimePicker::_now_pressed() {
	if (!now->is_visible_in_tree()) {
		return;
	}
	accept_event();
	const DateTime current = DateTime::now();
	if (!time_visible) {
		_change_value(current.start_of_day(offset_minutes).get_unix_microseconds());
	} else if (date_visible || value.is_empty()) {
		_change_value(_cut_hidden_part(current.get_unix_microseconds()));
	} else {
		const int64_t clock = _get_clock(value);
		_change_value(_from_clock(clock - Math::posmod(clock, DAY) + _cut_hidden_part(Math::posmod(_get_clock(current), DAY))));
	}
}

void DateTimePicker::_clear_pressed() {
	if (!clear->is_visible_in_tree()) {
		return;
	}
	accept_event();
	const bool was_empty = value.is_empty();
	value = DateTime();
	_update_value();
	_set_shown_limit(LIMIT_NONE);
	if (!was_empty) {
		emit_signal(SceneStringName(value_changed), value);
	}
}

// The callback may close a popup around the picker, so it comes last.
void DateTimePicker::_accepted() {
	if (limit_unread) {
		limit_unread = false;
	} else if (accept_callback.is_valid()) {
		accept_callback.call();
	}
}

void DateTimePicker::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			calendar->set_buttons_height(theme_cache.buttons_height);
			calendar->set_look(theme_cache.day_picked, theme_cache.day_picked_font_color, theme_cache.day_today, theme_cache.weekday_font_size);
			content->add_theme_constant_override("line_gap", Math::round(8 * get_theme_default_base_scale()));
			for (PickerNumberField *field : fields) {
				field->set_buttons_height(theme_cache.buttons_height);
			}
			callable_mp(this, &DateTimePicker::_update_layout).call_deferred(); // The children get their theme after this node.
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_limit_label();
			callable_mp(this, &DateTimePicker::_update_layout).call_deferred(); // And their words.
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				break;
			}
			[[fallthrough]];
		}
		case NOTIFICATION_EXIT_TREE: {
			_set_shown_limit(LIMIT_NONE);
		} break;
	}
}

void DateTimePicker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &DateTimePicker::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &DateTimePicker::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &DateTimePicker::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &DateTimePicker::get_max_value);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &DateTimePicker::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &DateTimePicker::get_value);
	ClassDB::bind_method(D_METHOD("set_offset_minutes", "offset_minutes"), &DateTimePicker::set_offset_minutes);
	ClassDB::bind_method(D_METHOD("get_offset_minutes"), &DateTimePicker::get_offset_minutes);
	ClassDB::bind_method(D_METHOD("set_first_weekday", "weekday"), &DateTimePicker::set_first_weekday);
	ClassDB::bind_method(D_METHOD("get_first_weekday"), &DateTimePicker::get_first_weekday);
	ClassDB::bind_method(D_METHOD("set_twelve_hour_clock", "enabled"), &DateTimePicker::set_twelve_hour_clock);
	ClassDB::bind_method(D_METHOD("is_twelve_hour_clock"), &DateTimePicker::is_twelve_hour_clock);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &DateTimePicker::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &DateTimePicker::is_editable);
	ClassDB::bind_method(D_METHOD("set_date_visible", "visible"), &DateTimePicker::set_date_visible);
	ClassDB::bind_method(D_METHOD("is_date_visible"), &DateTimePicker::is_date_visible);
	ClassDB::bind_method(D_METHOD("set_time_visible", "visible"), &DateTimePicker::set_time_visible);
	ClassDB::bind_method(D_METHOD("is_time_visible"), &DateTimePicker::is_time_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &DateTimePicker::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &DateTimePicker::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_now_button_visible", "visible"), &DateTimePicker::set_now_button_visible);
	ClassDB::bind_method(D_METHOD("is_now_button_visible"), &DateTimePicker::is_now_button_visible);
	ClassDB::bind_method(D_METHOD("set_clear_button_visible", "visible"), &DateTimePicker::set_clear_button_visible);
	ClassDB::bind_method(D_METHOD("is_clear_button_visible"), &DateTimePicker::is_clear_button_visible);

	ClassDB::bind_method(D_METHOD("focus_first_field"), &DateTimePicker::focus_first_field);

	// Scenes load in this order: the limits first, then the value.
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "offset_minutes", PROPERTY_HINT_ENUM, "Local Time:-2147483648,UTC:0"), "set_offset_minutes", "get_offset_minutes");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "first_weekday", PROPERTY_HINT_ENUM, "Sunday,Monday,Tuesday,Wednesday,Thursday,Friday,Saturday"), "set_first_weekday", "get_first_weekday");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "twelve_hour_clock"), "set_twelve_hour_clock", "is_twelve_hour_clock");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "date_visible"), "set_date_visible", "is_date_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "time_visible"), "set_time_visible", "is_time_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "now_button_visible"), "set_now_button_visible", "is_now_button_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "clear_button_visible"), "set_clear_button_visible", "is_clear_button_visible");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::DATE_TIME, "value")));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, DateTimePicker, buttons_height);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, DateTimePicker, weekday_font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, DateTimePicker, day_picked);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, DateTimePicker, day_today);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, DateTimePicker, day_picked_font_color);
}

void DateTimePicker::set_value(const DateTime &p_value) {
	DateTime new_value = p_value;
	if (!p_value.is_empty()) {
		(void)_apply_limits(p_value.get_unix_microseconds(), new_value);
	}
	const bool changed = value != new_value;
	value = new_value;
	_update_value(); // Also for the same date: the player may have turned the page.
	if (changed) {
		_set_shown_limit(LIMIT_NONE); // Else a script may write the value back in `value_changed`: the line stays.
	}
}

DateTime DateTimePicker::get_value() const {
	return value;
}

void DateTimePicker::set_min_value(const DateTime &p_min_value) {
	if (min_value == p_min_value) {
		return;
	}
	min_value = p_min_value;
	if (!max_value.is_empty()) {
		max_value = MAX(max_value, min_value);
	}
	_limits_changed();
}

DateTime DateTimePicker::get_min_value() const {
	return min_value;
}

void DateTimePicker::set_max_value(const DateTime &p_max_value) {
	const DateTime new_max_value = p_max_value.is_empty() ? p_max_value : MAX(p_max_value, min_value);
	if (max_value == new_max_value) {
		return;
	}
	max_value = new_max_value;
	_limits_changed();
}

DateTime DateTimePicker::get_max_value() const {
	return max_value;
}

void DateTimePicker::set_offset_minutes(int64_t p_offset_minutes) {
	ERR_FAIL_COND_MSG(p_offset_minutes != DateTime::LOCAL_TIME && (p_offset_minutes < -840 || p_offset_minutes > 840 || p_offset_minutes % 15 != 0), "No time zone has this offset. Use DateTime.LOCAL_TIME, DateTime.UTC or -840 to 840 minutes in steps of 15.");
	if (offset_minutes == p_offset_minutes) {
		return;
	}
	offset_minutes = p_offset_minutes;
	calendar->set_offset_minutes(offset_minutes);
	_update_value();
	_set_shown_limit(LIMIT_NONE);
}

int64_t DateTimePicker::get_offset_minutes() const {
	return offset_minutes;
}

void DateTimePicker::set_first_weekday(Weekday p_weekday) {
	ERR_FAIL_INDEX(int(p_weekday), 7);
	first_weekday = p_weekday;
	calendar->set_first_weekday(int(first_weekday));
}

Weekday DateTimePicker::get_first_weekday() const {
	return first_weekday;
}

void DateTimePicker::set_editable(bool p_editable) {
	editable = p_editable;
	calendar->set_editable(editable);
	for (PickerNumberField *field : fields) {
		field->set_editable(editable);
	}
	_update_buttons();
}

bool DateTimePicker::is_editable() const {
	return editable;
}

void DateTimePicker::set_twelve_hour_clock(bool p_enabled) {
	if (twelve_hour_clock != p_enabled) {
		twelve_hour_clock = p_enabled;
		_update_visibility();
	}
}

bool DateTimePicker::is_twelve_hour_clock() const {
	return twelve_hour_clock;
}

void DateTimePicker::set_date_visible(bool p_visible) {
	if (date_visible != p_visible) {
		date_visible = p_visible;
		_update_visibility();
	}
}

bool DateTimePicker::is_date_visible() const {
	return date_visible;
}

void DateTimePicker::set_time_visible(bool p_visible) {
	if (time_visible != p_visible) {
		time_visible = p_visible;
		_update_visibility();
	}
}

bool DateTimePicker::is_time_visible() const {
	return time_visible;
}

void DateTimePicker::set_seconds_visible(bool p_visible) {
	if (seconds_visible != p_visible) {
		seconds_visible = p_visible;
		_update_visibility();
	}
}

bool DateTimePicker::are_seconds_visible() const {
	return seconds_visible;
}

void DateTimePicker::set_now_button_visible(bool p_visible) {
	if (now_button_visible != p_visible) {
		now_button_visible = p_visible;
		_update_visibility();
	}
}

bool DateTimePicker::is_now_button_visible() const {
	return now_button_visible;
}

void DateTimePicker::set_clear_button_visible(bool p_visible) {
	if (clear_button_visible != p_visible) {
		clear_button_visible = p_visible;
		_update_visibility();
	}
}

bool DateTimePicker::is_clear_button_visible() const {
	return clear_button_visible;
}

void DateTimePicker::focus_first_field() {
	if (date_visible) {
		calendar->focus_day();
	} else if (time_visible) {
		fields[UNIT_HOUR]->focus_number();
	}
}

bool DateTimePicker::is_limit_shown() const {
	return shown_limit != LIMIT_NONE;
}

void DateTimePicker::set_instant_keys(bool p_enabled) {
	for (PickerNumberField *field : fields) {
		field->set_instant_keys(p_enabled);
	}
}

void DateTimePicker::update_layout() {
	_update_layout();
}

Size2 DateTimePicker::get_fitting_size(const Size2 &p_available) const {
	const Size2 calendar_size = date_visible ? calendar->get_combined_minimum_size() : Size2();
	const Size2 time_size = time_box->is_visible() ? time_box->get_combined_minimum_size() : Size2();
	const bool both = date_visible && time_box->is_visible();
	Size2 upright(MAX(calendar_size.width, time_size.width), calendar_size.height + time_size.height + (both ? content->get_line_gap() : 0));
	Size2 beside(calendar_size.width + time_size.width + (both ? content->get_gap() : 0), MAX(calendar_size.height, time_size.height));
	if (limit_label->is_visible()) {
		const Size2 line = limit_label->get_combined_minimum_size();
		const int separation = get_theme_constant(SNAME("separation"));
		upright = Size2(MAX(upright.width, line.width), upright.height + separation + line.height);
		beside = Size2(MAX(beside.width, line.width), beside.height + separation + line.height);
	}
	return upright.height > p_available.height && beside.width <= p_available.width ? beside : upright;
}

void DateTimePicker::set_accept_callback(const Callable &p_callback) {
	accept_callback = p_callback;
}

PackedStringArray DateTimePicker::get_configuration_warnings() const {
	PackedStringArray warnings = VBoxContainer::get_configuration_warnings();
	if (!date_visible && !time_visible) {
		warnings.push_back(RTR("The date and the time are hidden, so the player cannot change anything. Show at least one of them."));
	}
	return warnings;
}

DateTimePicker::DateTimePicker() {
	content = memnew(FlexContainer);
	content->set_name("Content");
	content->set_wrap(FlexContainer::WRAP_WRAP);
	content->set_align_items(FlexContainer::ALIGN_START);
	add_child(content, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().

	calendar = memnew(PickerCalendar);
	calendar->set_name("Calendar");
	calendar->connect("day_picked", callable_mp(this, &DateTimePicker::_day_picked));
	content->add_child(calendar);

	time_box = memnew(HBoxContainer);
	time_box->set_name("Time");
	time_box->set_h_size_flags(SIZE_EXPAND_FILL);
	content->add_child(time_box);

	const auto add_column = [this](const String &p_name) {
		VBoxContainer *column = memnew(VBoxContainer);
		column->set_name(p_name);
		column->add_theme_constant_override("separation", 0); // As in the fields.
		Control *space = memnew(Control);
		space->set_name("Space");
		space->set_mouse_filter(MOUSE_FILTER_IGNORE);
		column->add_child(space);
		time_box->add_child(column);
		return column;
	};

	static constexpr const char *names[UNIT_MAX] = { "Hour", "Minute", "Second" };
	for (int i = 0; i < UNIT_MAX; i++) {
		if (i > 0) {
			colon_boxes[i - 1] = add_column(vformat("Colon%d", i));
			Label *colon = memnew(Label(":"));
			colon->set_name("Colon");
			colon->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
			colon->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
			colon->set_clip_text(true); // The width comes from _update_layout().
			colon_boxes[i - 1]->add_child(colon);
		}
		fields[i] = memnew(PickerNumberField);
		fields[i]->set_name(names[i]);
		fields[i]->set_two_digits(true);
		fields[i]->set_max_number(59);
		fields[i]->set_name_visible(false); // The colon says it already.
		fields[i]->connect("number_submitted", callable_mp(this, &DateTimePicker::_number_submitted).bind(i));
		fields[i]->connect("stepped", callable_mp(this, &DateTimePicker::_stepped).bind(i));
		fields[i]->connect("accepted", callable_mp(this, &DateTimePicker::_accepted));
		time_box->add_child(fields[i]);
	}
	// The nodes translate these.
	fields[UNIT_HOUR]->set_unit(ETR("Hour"), ETR("Hour"), ETR("One hour more"), ETR("One hour less"));
	fields[UNIT_MINUTE]->set_unit(ETR("Minute"), ETR("Minute"), ETR("One minute more"), ETR("One minute less"));
	fields[UNIT_SECOND]->set_unit(ETR("Second"), ETR("Second"), ETR("One second more"), ETR("One second less"));

	am_pm_box = add_column("AmPmBox");
	am_pm = memnew(Button);
	am_pm->set_name("AmPm");
	am_pm->connect(SceneStringName(pressed), callable_mp(this, &DateTimePicker::_am_pm_pressed));
	am_pm_box->add_child(am_pm);

	time_gap = memnew(Control);
	time_gap->set_name("Gap");
	time_gap->set_mouse_filter(MOUSE_FILTER_IGNORE);
	time_box->add_child(time_gap);

	buttons_box = add_column("ButtonsBox");
	buttons_box->set_h_size_flags(SIZE_EXPAND | SIZE_SHRINK_END);
	buttons = memnew(BoxContainer);
	buttons->set_name("Buttons");
	buttons_box->add_child(buttons);
	now = memnew(Button);
	now->set_name("Now");
	now->connect(SceneStringName(pressed), callable_mp(this, &DateTimePicker::_now_pressed));
	buttons->add_child(now);
	clear = memnew(Button);
	clear->set_name("Clear");
	clear->set_text(ETR("Clear"));
	clear->set_tooltip_text(ETR("Remove the date"));
	clear->connect(SceneStringName(pressed), callable_mp(this, &DateTimePicker::_clear_pressed));
	buttons->add_child(clear);

	limit_label = memnew(Label);
	limit_label->set_name("Limit");
	limit_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Its text is translated already.
	limit_label->set_accessibility_live(AccessibilityServerEnums::LIVE_POLITE);
	limit_label->hide();
	add_child(limit_label, false, INTERNAL_MODE_FRONT);

	_update_visibility();
}
