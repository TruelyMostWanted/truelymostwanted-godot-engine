/**************************************************************************/
/*  date_time.h                                                           */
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

#include "core/typedefs.h"

class Dictionary;
class String;
struct TimeSpan;

// One moment, exact to one microsecond, or no date. Inside it is UTC. A moment out of range stays at the earliest or latest
// one and prints an error. `OS::DateTime` is another type: inside of `OS` write `::DateTime` for this one.
struct [[nodiscard]] DateTime {
	// For `p_offset_minutes`: the time zone of the device, or UTC. Other zones are -840 to 840 in steps of 15.
	static constexpr int64_t LOCAL_TIME = INT32_MIN;
	static constexpr int64_t UTC = 0;

	// 1 January of year 1 to 31 December 9999.
	static constexpr int64_t MIN_UNIX_MICROSECONDS = -62135596800000000;
	static constexpr int64_t MAX_UNIX_MICROSECONDS = 253402300799999999;

	// Microseconds since 1 January 1970, 00:00 UTC. 0 without a date.
	// Aligned to 8 bytes, so the size is 16 on 32-bit Linux too.
	alignas(8) int64_t unix_microseconds = 0;
	bool is_set = false;

	static DateTime from_parts(int64_t p_year, int64_t p_month, int64_t p_day, int64_t p_hour = 0, int64_t p_minute = 0, int64_t p_second = 0, int64_t p_offset_minutes = LOCAL_TIME);
	static DateTime from_unix_time(double p_unix_time);
	static DateTime from_unix_microseconds(int64_t p_unix_microseconds);
	// Reads ISO 8601 text. `p_offset_minutes` counts only for a text without an offset.
	static DateTime from_text(const String &p_text, int64_t p_offset_minutes = LOCAL_TIME);
	// Reads the same text without printing, local time without an offset. `false` for a text of another form or out of range,
	// `r_date` is unchanged then.
	static bool try_from_text(const String &p_text, DateTime &r_date);
	static DateTime now();
	static int64_t days_in_month(int64_t p_year, int64_t p_month);

	constexpr bool is_empty() const { return !is_set; }

	// One part in local time, 0 without a date.
	int64_t get_year() const;
	int64_t get_month() const;
	int64_t get_day() const;
	int64_t get_hour() const;
	int64_t get_minute() const;
	int64_t get_second() const;
	int64_t get_millisecond() const;
	int64_t get_microsecond() const;
	int64_t get_weekday() const;

	// Replaces one part in local time, the clock time stays. The day is at most the last one of the month. A number the part
	// cannot have, NaN and no date change nothing and print an error. The fraction of a `double` is cut off.
	void set_year(int64_t p_year);
	void set_year(double p_year);
	void set_month(int64_t p_month);
	void set_month(double p_month);
	void set_day(int64_t p_day);
	void set_day(double p_day);
	void set_hour(int64_t p_hour);
	void set_hour(double p_hour);
	void set_minute(int64_t p_minute);
	void set_minute(double p_minute);
	void set_second(int64_t p_second);
	void set_second(double p_second);
	void set_millisecond(int64_t p_millisecond);
	void set_millisecond(double p_millisecond);
	void set_microsecond(int64_t p_microsecond);
	void set_microsecond(double p_microsecond);

	// Replaces the day, the clock time stays. No date becomes that day at 00:00.
	void change_date(int64_t p_year, int64_t p_month, int64_t p_day, int64_t p_offset_minutes = LOCAL_TIME);

	// Change this date itself. Years, months and days keep the clock time of the zone, the others are exact. A negative number,
	// NaN and no date change nothing and print an error.
	void add_years(int64_t p_years, int64_t p_offset_minutes = LOCAL_TIME);
	void add_months(int64_t p_months, int64_t p_offset_minutes = LOCAL_TIME);
	void add_days(int64_t p_days, int64_t p_offset_minutes = LOCAL_TIME);
	void add_hours(double p_hours);
	void add_minutes(double p_minutes);
	void add_seconds(double p_seconds);
	void add_milliseconds(double p_milliseconds);
	void add_microseconds(int64_t p_microseconds);
	void subtract_years(int64_t p_years, int64_t p_offset_minutes = LOCAL_TIME);
	void subtract_months(int64_t p_months, int64_t p_offset_minutes = LOCAL_TIME);
	void subtract_days(int64_t p_days, int64_t p_offset_minutes = LOCAL_TIME);
	void subtract_hours(double p_hours);
	void subtract_minutes(double p_minutes);
	void subtract_seconds(double p_seconds);
	void subtract_milliseconds(double p_milliseconds);
	void subtract_microseconds(int64_t p_microseconds);

	double get_unix_time() const;
	constexpr int64_t get_unix_microseconds() const { return unix_microseconds; }

	Dictionary to_dictionary(int64_t p_offset_minutes = LOCAL_TIME) const;
	DateTime start_of_day(int64_t p_offset_minutes = LOCAL_TIME) const;

	// ISO 8601 text, or a text in the letters of C#, with names in the language of the game. "" without a date.
	String to_text(int64_t p_offset_minutes = LOCAL_TIME) const;
	String format(const String &p_format, int64_t p_offset_minutes = LOCAL_TIME) const;

	// Exact durations, 24 hours are 24 hours. No date stays no date or gives a duration of zero, both with an error.
	DateTime operator+(const TimeSpan &p_right) const;
	DateTime operator-(const TimeSpan &p_right) const;
	TimeSpan operator-(const DateTime &p_right) const;

	// No date is earlier than every other date.
	constexpr bool operator==(const DateTime &p_right) const { return is_set == p_right.is_set && unix_microseconds == p_right.unix_microseconds; }
	constexpr bool operator!=(const DateTime &p_right) const { return !(*this == p_right); }
	constexpr bool operator<(const DateTime &p_right) const { return is_set == p_right.is_set ? unix_microseconds < p_right.unix_microseconds : p_right.is_set; }
	constexpr bool operator<=(const DateTime &p_right) const { return !(p_right < *this); }
	constexpr bool operator>(const DateTime &p_right) const { return p_right < *this; }
	constexpr bool operator>=(const DateTime &p_right) const { return !(*this < p_right); }

	// Only exists in builds with tests, see TESTS_ENABLED in `core/math/SCsub`: replaces the time zone of the device by a rule
	// that gives the offset of each moment. `nullptr` ends it.
	static void set_test_offset_rule(int (*p_utc_rule)(int64_t p_unix_time));

	constexpr DateTime() = default;
};

static_assert(sizeof(DateTime) == 16, "GDExtension and C# rely on this size.");
