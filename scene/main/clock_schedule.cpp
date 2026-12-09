/**************************************************************************/
/*  clock_schedule.cpp                                                    */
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

#include "clock_schedule.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/time_server.h"

// Compares (hour, minute) pairs as one number, so it works for calendars with other day lengths. A window over
// midnight (from > to) belongs to the weekday it starts on; equal times mean the whole day.
bool ClockSchedule::_evaluate() const {
	const TimeServer *server = TimeServer::get_singleton();
	if (!server || !server->has_clock(clock)) {
		return false;
	}
	const Dictionary time = server->clock_get_datetime(clock);
	const int now = (int)time["hour"] * 10000 + (int)time["minute"];
	const int from = from_hour * 10000 + from_minute;
	const int to = to_hour * 10000 + to_minute;
	int weekday = time["weekday"];
	const int week = MAX(1, MIN((int)time["weekday_count"], 31));
	bool inside = true;
	if (from < to) {
		inside = now >= from && now < to;
	} else if (from > to) {
		inside = now >= from || now < to;
		if (now < to) {
			weekday = (weekday + week - 1) % week;
		}
	}
	return inside && weekday >= 0 && weekday < week && (weekdays & (1 << weekday));
}

void ClockSchedule::_apply_effect() {
	Node *parent = get_parent();
	if (!parent) {
		return;
	}
	if (effect == EFFECT_VISIBLE) {
		bool valid = false;
		parent->set("visible", active, &valid);
	} else if (effect == EFFECT_PROCESS) {
		if (!saved_mode_valid) {
			saved_process_mode = parent->get_process_mode();
			saved_mode_valid = true;
		}
		parent->set_process_mode(active ? saved_process_mode : PROCESS_MODE_DISABLED);
	}
}

void ClockSchedule::_restore_effect() {
	Node *parent = get_parent();
	if (parent && saved_mode_valid) {
		parent->set_process_mode(saved_process_mode);
	}
	saved_mode_valid = false;
}

void ClockSchedule::_update(bool p_emit) {
	const bool now = _evaluate();
	if (now == active) {
		return;
	}
	active = now;
	_apply_effect();
	if (p_emit) {
		emit_signal(active ? SNAME("activated") : SNAME("deactivated"));
	}
}

// A schedule that is active when the scene starts reports it once, after the scripts connected in _ready().
void ClockSchedule::_emit_initial() {
	if (active && is_inside_tree()) {
		emit_signal(SNAME("activated"));
	}
}

void ClockSchedule::_unit_changed(const StringName &p_clock, int p_unit, int64_t p_value) {
	if (p_clock == clock && p_unit == (int)Clock::CLOCK_UNIT_MINUTE) {
		_update(true);
	}
}

void ClockSchedule::_clock_set(const StringName &p_clock) {
	if (p_clock == clock) {
		_update(true); // Only the state after the jump counts; skipped changes in between are not replayed.
	}
}

void ClockSchedule::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "clock") {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = TimeServer::get_clock_suggestions();
	}
}

void ClockSchedule::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->connect(SNAME("clock_unit_changed"), callable_mp(this, &ClockSchedule::_unit_changed));
				server->connect(SNAME("clock_time_set"), callable_mp(this, &ClockSchedule::_clock_set));
			}
			active = _evaluate();
			_apply_effect();
			if (active) {
				callable_mp(this, &ClockSchedule::_emit_initial).call_deferred();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->disconnect(SNAME("clock_unit_changed"), callable_mp(this, &ClockSchedule::_unit_changed));
				server->disconnect(SNAME("clock_time_set"), callable_mp(this, &ClockSchedule::_clock_set));
			}
			_restore_effect();
			active = false;
		} break;
	}
}

void ClockSchedule::set_clock(const StringName &p_clock) {
	clock = p_clock;
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_from_hour(int p_hour) {
	from_hour = MAX(p_hour, 0);
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_from_minute(int p_minute) {
	from_minute = MAX(p_minute, 0);
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_to_hour(int p_hour) {
	to_hour = MAX(p_hour, 0);
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_to_minute(int p_minute) {
	to_minute = MAX(p_minute, 0);
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_weekdays(int p_weekdays) {
	weekdays = p_weekdays & 0x7fffffff;
	if (is_inside_tree()) {
		_update(true);
	}
}

void ClockSchedule::set_effect(EffectMode p_effect) {
	ERR_FAIL_INDEX(int(p_effect), EFFECT_PROCESS + 1);
	if (effect == p_effect) {
		return;
	}
	if (is_inside_tree()) {
		_restore_effect();
	}
	effect = p_effect;
	if (is_inside_tree()) {
		_apply_effect();
	}
}

void ClockSchedule::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_active"), &ClockSchedule::is_active);
	ClassDB::bind_method(D_METHOD("set_clock", "clock"), &ClockSchedule::set_clock);
	ClassDB::bind_method(D_METHOD("get_clock"), &ClockSchedule::get_clock);
	ClassDB::bind_method(D_METHOD("set_from_hour", "hour"), &ClockSchedule::set_from_hour);
	ClassDB::bind_method(D_METHOD("get_from_hour"), &ClockSchedule::get_from_hour);
	ClassDB::bind_method(D_METHOD("set_from_minute", "minute"), &ClockSchedule::set_from_minute);
	ClassDB::bind_method(D_METHOD("get_from_minute"), &ClockSchedule::get_from_minute);
	ClassDB::bind_method(D_METHOD("set_to_hour", "hour"), &ClockSchedule::set_to_hour);
	ClassDB::bind_method(D_METHOD("get_to_hour"), &ClockSchedule::get_to_hour);
	ClassDB::bind_method(D_METHOD("set_to_minute", "minute"), &ClockSchedule::set_to_minute);
	ClassDB::bind_method(D_METHOD("get_to_minute"), &ClockSchedule::get_to_minute);
	ClassDB::bind_method(D_METHOD("set_weekdays", "weekdays"), &ClockSchedule::set_weekdays);
	ClassDB::bind_method(D_METHOD("get_weekdays"), &ClockSchedule::get_weekdays);
	ClassDB::bind_method(D_METHOD("set_effect", "effect"), &ClockSchedule::set_effect);
	ClassDB::bind_method(D_METHOD("get_effect"), &ClockSchedule::get_effect);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "from_hour", PROPERTY_HINT_RANGE, "0,23,1,or_greater"), "set_from_hour", "get_from_hour");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "from_minute", PROPERTY_HINT_RANGE, "0,59,1,or_greater"), "set_from_minute", "get_from_minute");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "to_hour", PROPERTY_HINT_RANGE, "0,24,1,or_greater"), "set_to_hour", "get_to_hour");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "to_minute", PROPERTY_HINT_RANGE, "0,59,1,or_greater"), "set_to_minute", "get_to_minute");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "weekdays", PROPERTY_HINT_FLAGS, "Sunday,Monday,Tuesday,Wednesday,Thursday,Friday,Saturday"), "set_weekdays", "get_weekdays");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "effect", PROPERTY_HINT_ENUM, "None,Visible,Process"), "set_effect", "get_effect");

	ADD_SIGNAL(MethodInfo("activated"));
	ADD_SIGNAL(MethodInfo("deactivated"));

	BIND_ENUM_CONSTANT(EFFECT_NONE);
	BIND_ENUM_CONSTANT(EFFECT_VISIBLE);
	BIND_ENUM_CONSTANT(EFFECT_PROCESS);
}
