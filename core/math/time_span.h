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
// value and prints an error.
struct [[nodiscard]] TimeSpan {
	int64_t total_microseconds = 0;

	static TimeSpan from_days(double p_days);
	static TimeSpan from_hours(double p_hours);
	static TimeSpan from_minutes(double p_minutes);
	static TimeSpan from_seconds(double p_seconds);
	static TimeSpan from_milliseconds(double p_milliseconds);
	static TimeSpan from_microseconds(int64_t p_microseconds);
	static TimeSpan from_text(const String &p_text);
	// Reads the same text without printing. `false` for a text of another form or out of range, `r_span` is unchanged then.
	static bool try_from_text(const String &p_text, TimeSpan &r_span);

	// One part of the duration, negative for a negative duration.
	int64_t get_days() const;
	int64_t get_hours() const;
	int64_t get_minutes() const;
	int64_t get_seconds() const;
	int64_t get_milliseconds() const;
	int64_t get_microseconds() const;

	// Replaces one part, too large a number carries over. The fraction of a `double` is cut off, NaN changes nothing.
	void set_days(int64_t p_days);
	void set_days(double p_days);
	void set_hours(int64_t p_hours);
	void set_hours(double p_hours);
	void set_minutes(int64_t p_minutes);
	void set_minutes(double p_minutes);
	void set_seconds(int64_t p_seconds);
	void set_seconds(double p_seconds);
	void set_milliseconds(int64_t p_milliseconds);
	void set_milliseconds(double p_milliseconds);
	void set_microseconds(int64_t p_microseconds);
	void set_microseconds(double p_microseconds);

	// The whole duration in one unit.
	double get_total_days() const;
	double get_total_hours() const;
	double get_total_minutes() const;
	double get_total_seconds() const;
	double get_total_milliseconds() const;

	// Change this duration itself. A negative number or NaN changes nothing and prints an error.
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

	String to_text() const;
	String format(const String &p_format) const;

	TimeSpan operator+(const TimeSpan &p_right) const;
	TimeSpan operator-(const TimeSpan &p_right) const;
	TimeSpan operator-() const;

	constexpr bool operator==(const TimeSpan &p_right) const { return total_microseconds == p_right.total_microseconds; }
	constexpr bool operator!=(const TimeSpan &p_right) const { return total_microseconds != p_right.total_microseconds; }
	constexpr bool operator<(const TimeSpan &p_right) const { return total_microseconds < p_right.total_microseconds; }
	constexpr bool operator<=(const TimeSpan &p_right) const { return total_microseconds <= p_right.total_microseconds; }
	constexpr bool operator>(const TimeSpan &p_right) const { return total_microseconds > p_right.total_microseconds; }
	constexpr bool operator>=(const TimeSpan &p_right) const { return total_microseconds >= p_right.total_microseconds; }

	constexpr TimeSpan() = default;
	TimeSpan(int64_t p_days, int64_t p_hours, int64_t p_minutes, int64_t p_seconds, double p_milliseconds);
};
