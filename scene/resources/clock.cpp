/**************************************************************************/
/*  clock.cpp                                                             */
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

#include "clock.h"

#include "core/object/class_db.h"

void Clock::set_clock_name(const StringName &p_name) {
	if (clock_name == p_name) {
		return;
	}
	clock_name = p_name;
	emit_changed();
}

StringName Clock::get_clock_name() const {
	return clock_name;
}

void Clock::set_kind(ClockKind p_kind) {
	ERR_FAIL_INDEX((int)p_kind, (int)CLOCK_KIND_SIMULATION + 1);
	if (kind == p_kind) {
		return;
	}
	kind = p_kind;
	emit_changed();
	notify_property_list_changed(); // The editor shows the start time as a date for a simulation clock.
}

Clock::ClockKind Clock::get_kind() const {
	return kind;
}

void Clock::set_start_time(double p_time) {
	if (start_time == p_time) {
		return;
	}
	start_time = p_time;
	emit_changed();
}

double Clock::get_start_time() const {
	return start_time;
}

void Clock::set_time_scale(double p_scale) {
	ERR_FAIL_COND_MSG(p_scale < 0, "Time scale can't be negative.");
	if (time_scale == p_scale) {
		return;
	}
	time_scale = p_scale;
	emit_changed();
}

double Clock::get_time_scale() const {
	return time_scale;
}

void Clock::set_ignore_time_scale(bool p_ignore) {
	if (ignore_time_scale == p_ignore) {
		return;
	}
	ignore_time_scale = p_ignore;
	emit_changed();
}

bool Clock::is_ignoring_time_scale() const {
	return ignore_time_scale;
}

void Clock::set_process_mode(ClockProcessMode p_mode) {
	ERR_FAIL_INDEX((int)p_mode, (int)PROCESS_MODE_ALWAYS + 1);
	if (process_mode == p_mode) {
		return;
	}
	process_mode = p_mode;
	emit_changed();
}

Clock::ClockProcessMode Clock::get_process_mode() const {
	return process_mode;
}

void Clock::set_process_callback(ClockProcessCallback p_callback) {
	ERR_FAIL_INDEX((int)p_callback, (int)PROCESS_CALLBACK_PHYSICS + 1);
	if (process_callback == p_callback) {
		return;
	}
	process_callback = p_callback;
	emit_changed();
}

Clock::ClockProcessCallback Clock::get_process_callback() const {
	return process_callback;
}

void Clock::set_notify_units(int p_units) {
	p_units &= ALL_UNITS;
	if (notify_units == p_units) {
		return;
	}
	notify_units = p_units;
	emit_changed();
}

int Clock::get_notify_units() const {
	return notify_units;
}

void Clock::set_pause_unfocused(bool p_pause) {
	if (pause_unfocused == p_pause) {
		return;
	}
	pause_unfocused = p_pause;
	emit_changed();
}

bool Clock::is_pause_unfocused() const {
	return pause_unfocused;
}

void Clock::set_calendar(const Ref<ClockCalendar> &p_calendar) {
	if (calendar == p_calendar) {
		return;
	}
	calendar = p_calendar;
	emit_changed();
}

Ref<ClockCalendar> Clock::get_calendar() const {
	return calendar;
}

void Clock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_clock_name", "name"), &Clock::set_clock_name);
	ClassDB::bind_method(D_METHOD("get_clock_name"), &Clock::get_clock_name);
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &Clock::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &Clock::get_kind);
	ClassDB::bind_method(D_METHOD("set_start_time", "time_sec"), &Clock::set_start_time);
	ClassDB::bind_method(D_METHOD("get_start_time"), &Clock::get_start_time);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &Clock::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &Clock::get_time_scale);
	ClassDB::bind_method(D_METHOD("set_ignore_time_scale", "ignore"), &Clock::set_ignore_time_scale);
	ClassDB::bind_method(D_METHOD("is_ignoring_time_scale"), &Clock::is_ignoring_time_scale);
	ClassDB::bind_method(D_METHOD("set_process_mode", "mode"), &Clock::set_process_mode);
	ClassDB::bind_method(D_METHOD("get_process_mode"), &Clock::get_process_mode);
	ClassDB::bind_method(D_METHOD("set_process_callback", "callback"), &Clock::set_process_callback);
	ClassDB::bind_method(D_METHOD("get_process_callback"), &Clock::get_process_callback);
	ClassDB::bind_method(D_METHOD("set_notify_units", "units"), &Clock::set_notify_units);
	ClassDB::bind_method(D_METHOD("get_notify_units"), &Clock::get_notify_units);
	ClassDB::bind_method(D_METHOD("set_pause_unfocused", "pause"), &Clock::set_pause_unfocused);
	ClassDB::bind_method(D_METHOD("is_pause_unfocused"), &Clock::is_pause_unfocused);
	ClassDB::bind_method(D_METHOD("set_calendar", "calendar"), &Clock::set_calendar);
	ClassDB::bind_method(D_METHOD("get_calendar"), &Clock::get_calendar);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "name"), "set_clock_name", "get_clock_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Real,Session,Play,Simulation"), "set_kind", "get_kind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_time", PROPERTY_HINT_NONE, "suffix:s"), "set_start_time", "get_start_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ignore_time_scale"), "set_ignore_time_scale", "is_ignoring_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "process_mode", PROPERTY_HINT_ENUM, "Pausable,Always"), "set_process_mode", "get_process_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "process_callback", PROPERTY_HINT_ENUM, "Idle,Physics"), "set_process_callback", "get_process_callback");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "notify_units", PROPERTY_HINT_FLAGS, "Second,Minute,Hour,Day,Month,Year"), "set_notify_units", "get_notify_units");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pause_unfocused"), "set_pause_unfocused", "is_pause_unfocused");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "calendar", PROPERTY_HINT_RESOURCE_TYPE, "ClockCalendar"), "set_calendar", "get_calendar");

	BIND_ENUM_CONSTANT(CLOCK_KIND_REAL);
	BIND_ENUM_CONSTANT(CLOCK_KIND_SESSION);
	BIND_ENUM_CONSTANT(CLOCK_KIND_PLAY);
	BIND_ENUM_CONSTANT(CLOCK_KIND_SIMULATION);

	BIND_ENUM_CONSTANT(PROCESS_MODE_PAUSABLE);
	BIND_ENUM_CONSTANT(PROCESS_MODE_ALWAYS);

	BIND_ENUM_CONSTANT(PROCESS_CALLBACK_IDLE);
	BIND_ENUM_CONSTANT(PROCESS_CALLBACK_PHYSICS);

	BIND_ENUM_CONSTANT(CLOCK_UNIT_SECOND);
	BIND_ENUM_CONSTANT(CLOCK_UNIT_MINUTE);
	BIND_ENUM_CONSTANT(CLOCK_UNIT_HOUR);
	BIND_ENUM_CONSTANT(CLOCK_UNIT_DAY);
	BIND_ENUM_CONSTANT(CLOCK_UNIT_MONTH);
	BIND_ENUM_CONSTANT(CLOCK_UNIT_YEAR);
}
