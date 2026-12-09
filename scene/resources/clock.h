/**************************************************************************/
/*  clock.h                                                               */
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

#include "scene/resources/clock_calendar.h"

// Shareable description of a named clock of `TimeServer` (#790): kind, start time, speed, pausing, frame type, which
// unit signals it emits and an optional calendar. Holds no running state: `TimeServer.add_clock()` copies the values.
class Clock : public Resource {
	GDCLASS(Clock, Resource);

public:
	enum ClockKind {
		CLOCK_KIND_REAL,
		CLOCK_KIND_SESSION,
		CLOCK_KIND_PLAY,
		CLOCK_KIND_SIMULATION,
	};

	enum ClockProcessMode {
		PROCESS_MODE_PAUSABLE,
		PROCESS_MODE_ALWAYS,
	};

	enum ClockProcessCallback {
		PROCESS_CALLBACK_IDLE,
		PROCESS_CALLBACK_PHYSICS,
	};

	enum ClockUnit {
		CLOCK_UNIT_SECOND,
		CLOCK_UNIT_MINUTE,
		CLOCK_UNIT_HOUR,
		CLOCK_UNIT_DAY,
		CLOCK_UNIT_MONTH,
		CLOCK_UNIT_YEAR,
		CLOCK_UNIT_MAX,
	};

	static constexpr int ALL_UNITS = (1 << CLOCK_UNIT_MAX) - 1;

private:
	StringName clock_name;
	ClockKind kind = CLOCK_KIND_SESSION;
	double start_time = 0.0;
	double time_scale = 1.0;
	bool ignore_time_scale = false;
	ClockProcessMode process_mode = PROCESS_MODE_PAUSABLE;
	ClockProcessCallback process_callback = PROCESS_CALLBACK_IDLE;
	int notify_units = ALL_UNITS;
	bool pause_unfocused = true;
	Ref<ClockCalendar> calendar;

protected:
	static void _bind_methods();

public:
	void set_clock_name(const StringName &p_name);
	StringName get_clock_name() const;

	void set_kind(ClockKind p_kind);
	ClockKind get_kind() const;

	void set_start_time(double p_time);
	double get_start_time() const;

	void set_time_scale(double p_scale);
	double get_time_scale() const;

	void set_ignore_time_scale(bool p_ignore);
	bool is_ignoring_time_scale() const;

	void set_process_mode(ClockProcessMode p_mode);
	ClockProcessMode get_process_mode() const;

	void set_process_callback(ClockProcessCallback p_callback);
	ClockProcessCallback get_process_callback() const;

	void set_notify_units(int p_units);
	int get_notify_units() const;

	void set_pause_unfocused(bool p_pause);
	bool is_pause_unfocused() const;

	void set_calendar(const Ref<ClockCalendar> &p_calendar);
	Ref<ClockCalendar> get_calendar() const;
};

VARIANT_ENUM_CAST(Clock::ClockKind);
VARIANT_ENUM_CAST(Clock::ClockProcessMode);
VARIANT_ENUM_CAST(Clock::ClockProcessCallback);
VARIANT_ENUM_CAST(Clock::ClockUnit);
