/**************************************************************************/
/*  time_span.h                                                           */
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

class String;

// One duration, positive or negative, exact to one microsecond. A result out of range stays at the largest or smallest
// value, with an error.
struct [[nodiscard]] TimeSpan {
	static constexpr int64_t USEC_PER_MSEC = 1000;
	static constexpr int64_t USEC_PER_SECOND = 1000 * USEC_PER_MSEC;
	static constexpr int64_t USEC_PER_MINUTE = 60 * USEC_PER_SECOND;
	static constexpr int64_t USEC_PER_HOUR = 60 * USEC_PER_MINUTE;
	static constexpr int64_t USEC_PER_DAY = 24 * USEC_PER_HOUR;

	int64_t total_microseconds = 0;

	// The parts. All of them are negative for a negative duration.
	constexpr int64_t get_days() const { return total_microseconds / USEC_PER_DAY; }
	constexpr int64_t get_hours() const { return total_microseconds / USEC_PER_HOUR % 24; }
	constexpr int64_t get_minutes() const { return total_microseconds / USEC_PER_MINUTE % 60; }
	constexpr int64_t get_seconds() const { return total_microseconds / USEC_PER_SECOND % 60; }
	constexpr int64_t get_milliseconds() const { return total_microseconds / USEC_PER_MSEC % 1000; }
	constexpr int64_t get_microseconds() const { return total_microseconds % 1000; }

	// Replaces one part and keeps the others, too large a number carries over.
	void set_days(int64_t p_days) { set_part(get_days(), USEC_PER_DAY, p_days); }
	void set_hours(int64_t p_hours) { set_part(get_hours(), USEC_PER_HOUR, p_hours); }
	void set_minutes(int64_t p_minutes) { set_part(get_minutes(), USEC_PER_MINUTE, p_minutes); }
	void set_seconds(int64_t p_seconds) { set_part(get_seconds(), USEC_PER_SECOND, p_seconds); }
	void set_milliseconds(int64_t p_milliseconds) { set_part(get_milliseconds(), USEC_PER_MSEC, p_milliseconds); }
	void set_microseconds(int64_t p_microseconds) { set_part(get_microseconds(), 1, p_microseconds); }

	// `p_old_value` is the part as it is now, `p_unit` its length in microseconds. The fraction of a float is cut off.
	void set_part(int64_t p_old_value, int64_t p_unit, int64_t p_value);
	void set_part_float(int64_t p_old_value, int64_t p_unit, double p_value);

	// The whole duration in one unit.
	constexpr double get_total_days() const { return double(total_microseconds) / double(USEC_PER_DAY); }
	constexpr double get_total_hours() const { return double(total_microseconds) / double(USEC_PER_HOUR); }
	constexpr double get_total_minutes() const { return double(total_microseconds) / double(USEC_PER_MINUTE); }
	constexpr double get_total_seconds() const { return double(total_microseconds) / double(USEC_PER_SECOND); }
	constexpr double get_total_milliseconds() const { return double(total_microseconds) / double(USEC_PER_MSEC); }
	constexpr int64_t get_total_microseconds() const { return total_microseconds; }

	static TimeSpan from_days(double p_days);
	static TimeSpan from_hours(double p_hours);
	static TimeSpan from_minutes(double p_minutes);
	static TimeSpan from_seconds(double p_seconds);
	static TimeSpan from_milliseconds(double p_milliseconds);
	static TimeSpan from_microseconds(int64_t p_microseconds);
	static TimeSpan from_text(const String &p_text);

	void add_days(double p_days);
	void add_hours(double p_hours);
	void add_minutes(double p_minutes);
	void add_seconds(double p_seconds);
	void add_milliseconds(double p_milliseconds);
	void add_microseconds(int64_t p_microseconds);

	void subtract_days(double p_days);
	void subtract_hours(double p_hours);
	void subtract_minutes(double p_minutes);
	void subtract_seconds(double p_seconds);
	void subtract_milliseconds(double p_milliseconds);
	void subtract_microseconds(int64_t p_microseconds);

	String format(const String &p_format) const;
	String to_text() const;

	TimeSpan operator+(const TimeSpan &p_right) const;
	TimeSpan operator-(const TimeSpan &p_right) const;
	TimeSpan operator-() const;

	constexpr bool operator==(const TimeSpan &p_right) const { return total_microseconds == p_right.total_microseconds; }
	constexpr bool operator!=(const TimeSpan &p_right) const { return total_microseconds != p_right.total_microseconds; }
	constexpr bool operator<(const TimeSpan &p_right) const { return total_microseconds < p_right.total_microseconds; }
	constexpr bool operator<=(const TimeSpan &p_right) const { return total_microseconds <= p_right.total_microseconds; }
	constexpr bool operator>(const TimeSpan &p_right) const { return total_microseconds > p_right.total_microseconds; }
	constexpr bool operator>=(const TimeSpan &p_right) const { return total_microseconds >= p_right.total_microseconds; }

	explicit operator String() const;

	constexpr TimeSpan() = default;
	TimeSpan(int64_t p_days, int64_t p_hours, int64_t p_minutes, int64_t p_seconds, double p_milliseconds);
};
