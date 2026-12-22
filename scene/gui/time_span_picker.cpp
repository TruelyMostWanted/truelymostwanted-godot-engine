/**************************************************************************/
/*  time_span_picker.cpp                                                  */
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

#include "time_span_picker.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/picker_number_field.h"
#include "scene/theme/theme_db.h"

uint64_t TimeSpanPicker::_get_magnitude(const TimeSpan &p_value) {
	const uint64_t bits = uint64_t(p_value.total_microseconds);
	return p_value.total_microseconds < 0 ? 0 - bits : bits;
}

bool TimeSpanPicker::_is_negative() const {
	return value.total_microseconds < 0;
}

TimeSpan TimeSpanPicker::_compose(uint64_t p_magnitude) const {
	if (_is_negative()) {
		return TimeSpan::from_microseconds(p_magnitude > uint64_t(INT64_MAX) ? INT64_MIN : -int64_t(p_magnitude));
	}
	return TimeSpan::from_microseconds(int64_t(MIN(p_magnitude, uint64_t(INT64_MAX))));
}

uint64_t TimeSpanPicker::_split(uint64_t p_magnitude, int64_t (&r_numbers)[UNIT_MAX]) const {
	uint64_t rest = p_magnitude;
	for (int i = 0; i < UNIT_MAX; i++) {
		r_numbers[i] = 0;
		if (_is_unit_visible(Unit(i))) {
			r_numbers[i] = int64_t(rest / UNIT_MICROSECONDS[i]);
			rest %= UNIT_MICROSECONDS[i];
		}
	}
	return p_magnitude - rest;
}

bool TimeSpanPicker::_get_stepped_value(Unit p_unit, int p_direction, TimeSpan &r_value) const {
	int64_t numbers[UNIT_MAX];
	const uint64_t shown = _split(_get_magnitude(value), numbers);
	const uint64_t unit = UNIT_MICROSECONDS[p_unit];
	if (p_direction < 0 && shown < unit) {
		return false;
	}
	const uint64_t stepped = p_direction > 0 ? shown + unit : shown - unit;
	r_value = _compose(stepped);
	return _get_magnitude(r_value) == stepped && r_value >= min_value && r_value <= max_value;
}

void TimeSpanPicker::_update_fields() {
	int64_t numbers[UNIT_MAX];
	_split(_get_magnitude(value), numbers);
	for (int i = 0; i < UNIT_MAX; i++) {
		fields[i]->set_number(numbers[i]);
		TimeSpan stepped_value;
		const bool can_step_up = _get_stepped_value(Unit(i), 1, stepped_value);
		fields[i]->set_can_step(can_step_up, _get_stepped_value(Unit(i), -1, stepped_value));
	}
}

// The largest visible field takes the rest, every other one only what does not fit into the next larger one.
void TimeSpanPicker::_update_max_numbers() {
	const uint64_t longest = MAX(_get_magnitude(min_value), _get_magnitude(max_value));
	int64_t larger_unit = 0;
	for (int i = 0; i < UNIT_MAX; i++) {
		if (!_is_unit_visible(Unit(i))) {
			continue;
		}
		int64_t max_number = int64_t(longest / UNIT_MICROSECONDS[i]);
		if (larger_unit > 0) {
			max_number = MIN(max_number, larger_unit / UNIT_MICROSECONDS[i] - 1);
		}
		fields[i]->set_max_number(max_number);
		larger_unit = UNIT_MICROSECONDS[i];
	}
}

// Only for changes by the player. The signal comes last, a script may change everything in it.
void TimeSpanPicker::_change_value(const TimeSpan &p_value) {
	const TimeSpan old_value = value;
	value = CLAMP(p_value, min_value, max_value);
	_update_fields();
	if (value != old_value) {
		emit_signal(SceneStringName(value_changed), value);
	}
}

void TimeSpanPicker::_number_submitted(int64_t p_number, int p_unit) {
	if (changing_visibility) {
		return;
	}
	const int64_t unit = UNIT_MICROSECONDS[p_unit];
	if (p_number > INT64_MAX / unit) {
		_change_value(_compose(UINT64_MAX));
		return;
	}
	int64_t numbers[UNIT_MAX];
	const uint64_t shown = _split(_get_magnitude(value), numbers);
	_change_value(_compose(shown - uint64_t(numbers[p_unit]) * unit + uint64_t(p_number) * unit));
}

void TimeSpanPicker::_stepped(int p_direction, int p_unit) {
	TimeSpan stepped_value;
	if (_get_stepped_value(Unit(p_unit), p_direction, stepped_value)) {
		_change_value(stepped_value);
	}
}

void TimeSpanPicker::_set_unit_visible(Unit p_unit, bool p_visible) {
	if (_is_unit_visible(p_unit) == p_visible) {
		return;
	}
	changing_visibility = true;
	fields[p_unit]->set_visible(p_visible);
	changing_visibility = false;
	_update_max_numbers();
	_update_fields();
	update_configuration_warnings();
}

bool TimeSpanPicker::_is_unit_visible(Unit p_unit) const {
	return fields[p_unit]->is_visible();
}

void TimeSpanPicker::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			for (PickerNumberField *field : fields) {
				field->set_buttons_height(theme_cache.buttons_height);
			}
		} break;
	}
}

void TimeSpanPicker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "value"), &TimeSpanPicker::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &TimeSpanPicker::get_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &TimeSpanPicker::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &TimeSpanPicker::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &TimeSpanPicker::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &TimeSpanPicker::get_max_value);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &TimeSpanPicker::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &TimeSpanPicker::is_editable);
	ClassDB::bind_method(D_METHOD("set_days_visible", "visible"), &TimeSpanPicker::set_days_visible);
	ClassDB::bind_method(D_METHOD("are_days_visible"), &TimeSpanPicker::are_days_visible);
	ClassDB::bind_method(D_METHOD("set_hours_visible", "visible"), &TimeSpanPicker::set_hours_visible);
	ClassDB::bind_method(D_METHOD("are_hours_visible"), &TimeSpanPicker::are_hours_visible);
	ClassDB::bind_method(D_METHOD("set_minutes_visible", "visible"), &TimeSpanPicker::set_minutes_visible);
	ClassDB::bind_method(D_METHOD("are_minutes_visible"), &TimeSpanPicker::are_minutes_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &TimeSpanPicker::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &TimeSpanPicker::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_milliseconds_visible", "visible"), &TimeSpanPicker::set_milliseconds_visible);
	ClassDB::bind_method(D_METHOD("are_milliseconds_visible"), &TimeSpanPicker::are_milliseconds_visible);

	ClassDB::bind_method(D_METHOD("focus_first_field"), &TimeSpanPicker::focus_first_field);

	// Scenes load in this order: the limits first, so a long duration is not cut.
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "days_visible"), "set_days_visible", "are_days_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hours_visible"), "set_hours_visible", "are_hours_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "minutes_visible"), "set_minutes_visible", "are_minutes_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "milliseconds_visible"), "set_milliseconds_visible", "are_milliseconds_visible");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::TIME_SPAN, "value")));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, TimeSpanPicker, buttons_height);
}

void TimeSpanPicker::set_value(const TimeSpan &p_value) {
	value = CLAMP(p_value, min_value, max_value);
	_update_fields();
}

TimeSpan TimeSpanPicker::get_value() const {
	return value;
}

void TimeSpanPicker::set_min_value(const TimeSpan &p_min_value) {
	min_value = p_min_value;
	max_value = MAX(max_value, min_value);
	_update_max_numbers();
	set_value(value);
}

TimeSpan TimeSpanPicker::get_min_value() const {
	return min_value;
}

void TimeSpanPicker::set_max_value(const TimeSpan &p_max_value) {
	max_value = MAX(p_max_value, min_value);
	_update_max_numbers();
	set_value(value);
}

TimeSpan TimeSpanPicker::get_max_value() const {
	return max_value;
}

void TimeSpanPicker::set_editable(bool p_editable) {
	editable = p_editable;
	for (PickerNumberField *field : fields) {
		field->set_editable(editable);
	}
}

bool TimeSpanPicker::is_editable() const {
	return editable;
}

void TimeSpanPicker::set_days_visible(bool p_visible) {
	_set_unit_visible(UNIT_DAYS, p_visible);
}

bool TimeSpanPicker::are_days_visible() const {
	return _is_unit_visible(UNIT_DAYS);
}

void TimeSpanPicker::set_hours_visible(bool p_visible) {
	_set_unit_visible(UNIT_HOURS, p_visible);
}

bool TimeSpanPicker::are_hours_visible() const {
	return _is_unit_visible(UNIT_HOURS);
}

void TimeSpanPicker::set_minutes_visible(bool p_visible) {
	_set_unit_visible(UNIT_MINUTES, p_visible);
}

bool TimeSpanPicker::are_minutes_visible() const {
	return _is_unit_visible(UNIT_MINUTES);
}

void TimeSpanPicker::set_seconds_visible(bool p_visible) {
	_set_unit_visible(UNIT_SECONDS, p_visible);
}

bool TimeSpanPicker::are_seconds_visible() const {
	return _is_unit_visible(UNIT_SECONDS);
}

void TimeSpanPicker::set_milliseconds_visible(bool p_visible) {
	_set_unit_visible(UNIT_MILLISECONDS, p_visible);
}

bool TimeSpanPicker::are_milliseconds_visible() const {
	return _is_unit_visible(UNIT_MILLISECONDS);
}

void TimeSpanPicker::focus_first_field() {
	for (PickerNumberField *field : fields) {
		if (field->is_visible()) {
			field->focus_number();
			return;
		}
	}
}

PackedStringArray TimeSpanPicker::get_configuration_warnings() const {
	PackedStringArray warnings = VBoxContainer::get_configuration_warnings();
	for (const PickerNumberField *field : fields) {
		if (field->is_visible()) {
			return warnings;
		}
	}
	warnings.push_back(RTR("All fields are hidden, so the player cannot set a duration. Show at least one of them."));
	return warnings;
}

TimeSpanPicker::TimeSpanPicker() {
	fields_box = memnew(HBoxContainer);
	fields_box->set_name("Fields");
	fields_box->set_layout_direction(LAYOUT_DIRECTION_LTR); // The days stay on the left in every language.
	add_child(fields_box, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().

	static constexpr const char *names[UNIT_MAX] = { "Days", "Hours", "Minutes", "Seconds", "Milliseconds" };
	for (int i = 0; i < UNIT_MAX; i++) {
		fields[i] = memnew(PickerNumberField);
		fields[i]->set_name(names[i]);
		fields[i]->connect("number_submitted", callable_mp(this, &TimeSpanPicker::_number_submitted).bind(i));
		fields[i]->connect("stepped", callable_mp(this, &TimeSpanPicker::_stepped).bind(i));
		fields_box->add_child(fields[i]);
	}
	// The nodes translate these.
	fields[UNIT_DAYS]->set_unit(ETR("Days"), ETR("Days"), ETR("One day more"), ETR("One day less"));
	fields[UNIT_HOURS]->set_unit(ETR("Hours"), ETR("Hours"), ETR("One hour more"), ETR("One hour less"));
	fields[UNIT_MINUTES]->set_unit(ETR("Minutes"), ETR("Minutes"), ETR("One minute more"), ETR("One minute less"));
	fields[UNIT_SECONDS]->set_unit(ETR("Seconds"), ETR("Seconds"), ETR("One second more"), ETR("One second less"));
	fields[UNIT_MILLISECONDS]->set_unit(ETR("Millisec."), ETR("Milliseconds"), ETR("One millisecond more"), ETR("One millisecond less"));

	_update_max_numbers();
	_update_fields();
}
