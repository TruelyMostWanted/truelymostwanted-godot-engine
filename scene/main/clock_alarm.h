/**************************************************************************/
/*  clock_alarm.h                                                         */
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

#pragma once

#include "scene/main/node.h"
#include "scene/resources/clock.h"

// Emits `triggered` when a clock of TimeServer (#790) shows a moment (day, hour, minute). Checks on the minute
// signal of the server, never per frame, and every minute since the last check (a fast clock skips minutes between
// two frames); a clock jump (`clock_set_time()`, `set_state()`) triggers nothing.
class ClockAlarm : public Node {
	GDCLASS(ClockAlarm, Node);

public:
	enum RepeatMode {
		REPEAT_ONCE,
		REPEAT_EVERY_HOUR,
		REPEAT_EVERY_DAY,
		REPEAT_EVERY_WEEK,
		REPEAT_EVERY_MONTH,
	};

private:
	StringName clock;
	RepeatMode repeat = REPEAT_EVERY_DAY;
	int day = -1;
	int hour = -1;
	int minute = 0;
	bool fired = false; // REPEAT_ONCE: has triggered.
	int64_t last_minute = INT64_MIN; // The minute of the clock at the last check; INT64_MIN: none yet.

	void _unit_changed(const StringName &p_clock, int p_unit, int64_t p_value);
	void _sync_minute();
	void _clock_set(const StringName &p_clock);
	bool _matches(const Dictionary &p_time) const;

protected:
	void _validate_property(PropertyInfo &p_property) const;
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_clock(const StringName &p_clock);
	StringName get_clock() const { return clock; }
	void set_repeat(RepeatMode p_repeat);
	RepeatMode get_repeat() const { return repeat; }
	void set_day(int p_day);
	int get_day() const { return day; }
	void set_hour(int p_hour);
	int get_hour() const { return hour; }
	void set_minute(int p_minute);
	int get_minute() const { return minute; }
};

VARIANT_ENUM_CAST(ClockAlarm::RepeatMode);
