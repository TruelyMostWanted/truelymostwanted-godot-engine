/**************************************************************************/
/*  clock_calendar.h                                                      */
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

#include "core/io/resource.h"

// Calendar of an own world for a simulation `Clock` (#790): hours per day, minutes per hour, months with their length,
// names. No leap years. Time 0 is year 1, month 1, day 1, 00:00:00. A second is always a second.
class ClockCalendar : public Resource {
	GDCLASS(ClockCalendar, Resource);

	int hours_per_day = 24;
	int minutes_per_hour = 60;
	PackedInt32Array days_per_month;
	PackedStringArray month_names;
	PackedStringArray weekday_names;
	int64_t days_per_year = 365;

	void _update_days_per_year();

protected:
	static void _bind_methods();

public:
	void set_hours_per_day(int p_hours);
	int get_hours_per_day() const;

	void set_minutes_per_hour(int p_minutes);
	int get_minutes_per_hour() const;

	void set_days_per_month(const PackedInt32Array &p_days);
	PackedInt32Array get_days_per_month() const;

	void set_month_names(const PackedStringArray &p_names);
	PackedStringArray get_month_names() const;

	void set_weekday_names(const PackedStringArray &p_names);
	PackedStringArray get_weekday_names() const;

	int64_t get_seconds_per_hour() const { return (int64_t)minutes_per_hour * 60; }
	int64_t get_seconds_per_day() const { return get_seconds_per_hour() * hours_per_day; }
	int64_t get_days_per_year() const { return days_per_year; }
	int get_month_count() const { return days_per_month.size(); }
	int get_weekday_count() const { return weekday_names.is_empty() ? 7 : weekday_names.size(); }

	// Division that rounds toward negative infinity, for times before the epoch.
	static _FORCE_INLINE_ int64_t floor_div(int64_t p_a, int64_t p_b) {
		int64_t q = p_a / p_b;
		if ((p_a % p_b != 0) && ((p_a < 0) != (p_b < 0))) {
			q--;
		}
		return q;
	}

	// Splits whole days since the epoch into year, month (1-based), day of month (1-based) and weekday (0-based).
	void split_days(int64_t p_days, int64_t &r_year, int &r_month, int &r_day, int &r_weekday) const;
	// The inverse of split_days(): whole days since the epoch of a year, month (1-based) and day (1-based).
	int64_t days_from_date(int64_t p_year, int p_month, int p_day) const;

	ClockCalendar();
};
