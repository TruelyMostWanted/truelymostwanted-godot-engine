/**************************************************************************/
/*  clock_alarm.cpp                                                       */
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

#include "clock_alarm.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/time_server.h"

// A field of -1 matches any value. REPEAT_EVERY_WEEK compares `day` with the weekday (0 = Sunday), REPEAT_EVERY_MONTH
// and REPEAT_ONCE with the day of the month (a duration clock: the days passed).
bool ClockAlarm::_matches(const Dictionary &p_time) const {
	if (minute >= 0 && (int)p_time["minute"] != minute) {
		return false;
	}
	if (repeat == REPEAT_EVERY_HOUR) {
		return true;
	}
	if (hour >= 0 && (int)p_time["hour"] != hour) {
		return false;
	}
	switch (repeat) {
		case REPEAT_EVERY_WEEK:
			return day < 0 || (int)p_time["weekday"] == day;
		case REPEAT_EVERY_MONTH:
		case REPEAT_ONCE:
			return day < 0 || (int)p_time["day"] == day;
		default:
			return true;
	}
}

void ClockAlarm::_sync_minute() {
	const TimeServer *server = TimeServer::get_singleton();
	last_minute = server && server->has_clock(clock) ? (int64_t)Math::floor(server->clock_get_time(clock) / 60.0) : INT64_MIN;
}

// A fast clock passes several minutes in one frame: every minute in (last check, now] is tested, so the moment is
// never missed (one signal per frame). The span is capped (about one year of minutes), older minutes after a huge step are dropped.
void ClockAlarm::_unit_changed(const StringName &p_clock, int p_unit, int64_t p_value) {
	if (p_clock != clock || p_unit != (int)Clock::CLOCK_UNIT_MINUTE || (repeat == REPEAT_ONCE && fired)) {
		return;
	}
	TimeServer *server = TimeServer::get_singleton();
	const int64_t now = (int64_t)Math::floor(server->clock_get_time(clock) / 60.0);
	const int64_t first = last_minute == INT64_MIN ? now : MAX(last_minute + 1, now - 527040);
	last_minute = now;
	for (int64_t minute_index = first; minute_index <= now; minute_index++) {
		if (_matches(server->clock_get_datetime_at(clock, double(minute_index * 60)))) {
			// Once per frame, however many of the passed minutes match.
			fired = true;
			emit_signal(SNAME("triggered"));
			return;
		}
	}
}

void ClockAlarm::_clock_set(const StringName &p_clock) {
	if (p_clock == clock) {
		_sync_minute(); // A jump triggers nothing.
	}
}

void ClockAlarm::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "clock") {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = TimeServer::get_clock_suggestions();
	} else if (p_property.name == "day" && (repeat == REPEAT_EVERY_HOUR || repeat == REPEAT_EVERY_DAY)) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY;
	} else if (p_property.name == "hour" && repeat == REPEAT_EVERY_HOUR) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY;
	}
}

void ClockAlarm::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			fired = false;
			_sync_minute();
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->connect(SNAME("clock_unit_changed"), callable_mp(this, &ClockAlarm::_unit_changed));
				server->connect(SNAME("clock_time_set"), callable_mp(this, &ClockAlarm::_clock_set));
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->disconnect(SNAME("clock_unit_changed"), callable_mp(this, &ClockAlarm::_unit_changed));
				server->disconnect(SNAME("clock_time_set"), callable_mp(this, &ClockAlarm::_clock_set));
			}
		} break;
	}
}

void ClockAlarm::set_clock(const StringName &p_clock) {
	clock = p_clock;
	fired = false;
	if (is_inside_tree()) {
		_sync_minute();
	}
}

void ClockAlarm::set_repeat(RepeatMode p_repeat) {
	ERR_FAIL_INDEX(int(p_repeat), REPEAT_EVERY_MONTH + 1);
	repeat = p_repeat;
	fired = false;
	notify_property_list_changed();
}

void ClockAlarm::set_day(int p_day) {
	day = MAX(p_day, -1);
	fired = false;
}

void ClockAlarm::set_hour(int p_hour) {
	hour = MAX(p_hour, -1);
	fired = false;
}

void ClockAlarm::set_minute(int p_minute) {
	minute = MAX(p_minute, -1);
	fired = false;
}

void ClockAlarm::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_clock", "clock"), &ClockAlarm::set_clock);
	ClassDB::bind_method(D_METHOD("get_clock"), &ClockAlarm::get_clock);
	ClassDB::bind_method(D_METHOD("set_repeat", "repeat"), &ClockAlarm::set_repeat);
	ClassDB::bind_method(D_METHOD("get_repeat"), &ClockAlarm::get_repeat);
	ClassDB::bind_method(D_METHOD("set_day", "day"), &ClockAlarm::set_day);
	ClassDB::bind_method(D_METHOD("get_day"), &ClockAlarm::get_day);
	ClassDB::bind_method(D_METHOD("set_hour", "hour"), &ClockAlarm::set_hour);
	ClassDB::bind_method(D_METHOD("get_hour"), &ClockAlarm::get_hour);
	ClassDB::bind_method(D_METHOD("set_minute", "minute"), &ClockAlarm::set_minute);
	ClassDB::bind_method(D_METHOD("get_minute"), &ClockAlarm::get_minute);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "repeat", PROPERTY_HINT_ENUM, "Once,Every Hour,Every Day,Every Week,Every Month"), "set_repeat", "get_repeat");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "day", PROPERTY_HINT_RANGE, "-1,366,1,or_greater"), "set_day", "get_day");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hour", PROPERTY_HINT_RANGE, "-1,23,1,or_greater"), "set_hour", "get_hour");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "minute", PROPERTY_HINT_RANGE, "-1,59,1,or_greater"), "set_minute", "get_minute");

	ADD_SIGNAL(MethodInfo("triggered"));

	BIND_ENUM_CONSTANT(REPEAT_ONCE);
	BIND_ENUM_CONSTANT(REPEAT_EVERY_HOUR);
	BIND_ENUM_CONSTANT(REPEAT_EVERY_DAY);
	BIND_ENUM_CONSTANT(REPEAT_EVERY_WEEK);
	BIND_ENUM_CONSTANT(REPEAT_EVERY_MONTH);
}
