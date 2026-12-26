/**************************************************************************/
/*  time_span.cpp                                                         */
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

#include "time_span.h"

#include "core/error/error_macros.h"
#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/variant/variant.h"

static constexpr int64_t TIME_SPAN_MILLISECOND = 1000;
static constexpr int64_t TIME_SPAN_SECOND = 1000 * TIME_SPAN_MILLISECOND;
static constexpr int64_t TIME_SPAN_MINUTE = 60 * TIME_SPAN_SECOND;
static constexpr int64_t TIME_SPAN_HOUR = 60 * TIME_SPAN_MINUTE;
static constexpr int64_t TIME_SPAN_DAY = 24 * TIME_SPAN_HOUR;

// Every result is calculated twice: exactly in 64 bits that wrap around, and roughly as a `double`. The rough one tells
// whether the exact one wrapped around, so only the end result is limited, never a step on the way.
static int64_t _time_span_limit(double p_rough, uint64_t p_wrapped) {
	const int64_t exact = int64_t(p_wrapped);
	// Beyond 1e19 (2^63 is about 9.2e18) the sign of the exact result says nothing any more.
	if (p_rough >= 1e19 || (p_rough > 4e18 && exact < 0)) {
		ERR_FAIL_V_MSG(INT64_MAX, "The TimeSpan is too large, it stays at the largest value.");
	}
	if (p_rough <= -1e19 || (p_rough < -4e18 && exact >= 0)) {
		ERR_FAIL_V_MSG(INT64_MIN, "The TimeSpan is too small, it stays at the smallest value.");
	}
	return exact;
}

// A whole number as 64 bits that wrap around. Numbers that are out of range in every sum, such as infinity, give 0.
static uint64_t _time_span_wrap(double p_whole) {
	if (!(Math::abs(p_whole) < 1e36)) {
		return 0;
	}
	const uint64_t magnitude = uint64_t(Math::fmod(Math::abs(p_whole), 18446744073709551616.0));
	return p_whole < 0.0 ? 0 - magnitude : magnitude;
}

static int64_t _time_span_sum(int64_t p_total, double p_microseconds) {
	const double rounded = Math::round(p_microseconds);
	return _time_span_limit(double(p_total) + rounded, uint64_t(p_total) + _time_span_wrap(rounded));
}

static TimeSpan _time_span_from(double p_value, int64_t p_unit) {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_value), TimeSpan(), "Cannot create a TimeSpan from NAN, it is zero.");
	return TimeSpan::from_microseconds(_time_span_sum(0, p_value * double(p_unit)));
}

static void _time_span_add(int64_t &r_total, double p_value, int64_t p_unit) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value) || p_value < 0.0, "Only a positive number can be added to a TimeSpan, it is unchanged.");
	r_total = _time_span_sum(r_total, p_value * double(p_unit));
}

static void _time_span_subtract(int64_t &r_total, double p_value, int64_t p_unit) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value) || p_value < 0.0, "Only a positive number can be subtracted from a TimeSpan, it is unchanged.");
	r_total = _time_span_sum(r_total, -p_value * double(p_unit));
}

static void _time_span_set_part(int64_t &r_total, int64_t p_old, int64_t p_new, int64_t p_unit) {
	const int64_t rest = r_total - p_old * p_unit;
	r_total = _time_span_limit(double(rest) + double(p_new) * double(p_unit), uint64_t(rest) + uint64_t(p_new) * uint64_t(p_unit));
}

static void _time_span_set_part(int64_t &r_total, int64_t p_old, double p_new, int64_t p_unit) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_new), "Cannot set a part of a TimeSpan to NAN, it is unchanged.");
	if (Math::abs(p_new) < 9223372036854775808.0) {
		_time_span_set_part(r_total, p_old, int64_t(p_new), p_unit);
	} else {
		r_total = _time_span_sum(r_total - p_old * p_unit, p_new * double(p_unit));
	}
}

static uint64_t _time_span_magnitude(int64_t p_total) {
	return p_total < 0 ? 0 - uint64_t(p_total) : uint64_t(p_total);
}

static String _time_span_digits(uint64_t p_number, int p_digits) {
	return String::num_uint64(p_number).pad_zeros(p_digits);
}

TimeSpan TimeSpan::from_days(double p_days) {
	return _time_span_from(p_days, TIME_SPAN_DAY);
}

TimeSpan TimeSpan::from_hours(double p_hours) {
	return _time_span_from(p_hours, TIME_SPAN_HOUR);
}

TimeSpan TimeSpan::from_minutes(double p_minutes) {
	return _time_span_from(p_minutes, TIME_SPAN_MINUTE);
}

TimeSpan TimeSpan::from_seconds(double p_seconds) {
	return _time_span_from(p_seconds, TIME_SPAN_SECOND);
}

TimeSpan TimeSpan::from_milliseconds(double p_milliseconds) {
	return _time_span_from(p_milliseconds, TIME_SPAN_MILLISECOND);
}

TimeSpan TimeSpan::from_microseconds(int64_t p_microseconds) {
	TimeSpan span;
	span.total_microseconds = p_microseconds;
	return span;
}

// Reads digits from `r_position` on and returns how many there are. A number too large for every TimeSpan stops growing.
static int _time_span_read_number(const String &p_text, int &r_position, uint64_t &r_number) {
	const int start = r_position;
	r_number = 0;
	while (r_position < p_text.length() && is_digit(p_text[r_position])) {
		if (r_number < 1000000000) {
			r_number = r_number * 10 + uint64_t(p_text[r_position] - '0');
		}
		r_position++;
	}
	return r_position - start;
}

static bool _time_span_read_character(const String &p_text, int &r_position, char32_t p_character) {
	if (r_position >= p_text.length() || p_text[r_position] != p_character) {
		return false;
	}
	r_position++;
	return true;
}

// Reads `[-][days.]hours:minutes:seconds[.fraction]`.
static bool _time_span_parse(const String &p_text, bool &r_negative, uint64_t &r_days, uint64_t &r_rest) {
	int position = 0;
	r_negative = _time_span_read_character(p_text, position, '-');

	r_days = 0;
	uint64_t hours = 0;
	int digits = _time_span_read_number(p_text, position, hours);
	if (digits > 0 && _time_span_read_character(p_text, position, '.')) {
		r_days = hours;
		digits = _time_span_read_number(p_text, position, hours);
	}
	if (digits < 1 || digits > 2 || hours > 23) {
		return false;
	}

	uint64_t sixtieths[2] = {}; // Minutes and seconds.
	for (uint64_t &number : sixtieths) {
		if (!_time_span_read_character(p_text, position, ':')) {
			return false;
		}
		digits = _time_span_read_number(p_text, position, number);
		if (digits < 1 || digits > 2 || number > 59) {
			return false;
		}
	}

	uint64_t fraction = 0;
	if (_time_span_read_character(p_text, position, '.')) {
		digits = _time_span_read_number(p_text, position, fraction);
		if (digits < 1 || digits > 7) {
			return false;
		}
		for (; digits < 6; digits++) {
			fraction *= 10;
		}
		if (digits == 7) {
			fraction /= 10;
		}
	}
	r_rest = hours * TIME_SPAN_HOUR + sixtieths[0] * TIME_SPAN_MINUTE + sixtieths[1] * TIME_SPAN_SECOND + fraction;
	return position == p_text.length();
}

TimeSpan TimeSpan::from_text(const String &p_text) {
	bool negative = false;
	uint64_t days = 0;
	uint64_t rest = 0;
	ERR_FAIL_COND_V_MSG(!_time_span_parse(p_text.strip_edges(), negative, days, rest), TimeSpan(), vformat("Cannot read \"%s\" as a TimeSpan, it is zero. The form is [-][days.]hours:minutes:seconds[.fraction].", p_text));

	const double rough = double(days) * double(TIME_SPAN_DAY) + double(rest);
	const uint64_t wrapped = days * uint64_t(TIME_SPAN_DAY) + rest;
	return from_microseconds(negative ? _time_span_limit(-rough, 0 - wrapped) : _time_span_limit(rough, wrapped));
}

bool TimeSpan::try_from_text(const String &p_text, TimeSpan &r_span) {
	bool negative = false;
	uint64_t days = 0;
	uint64_t rest = 0;
	if (!_time_span_parse(p_text.strip_edges(), negative, days, rest)) {
		return false;
	}
	const uint64_t limit = uint64_t(INT64_MAX) + (negative ? 1 : 0);
	if (days > (limit - rest) / uint64_t(TIME_SPAN_DAY)) {
		return false;
	}
	const uint64_t magnitude = days * uint64_t(TIME_SPAN_DAY) + rest;
	r_span = from_microseconds(int64_t(negative ? 0 - magnitude : magnitude));
	return true;
}

int64_t TimeSpan::get_days() const {
	return total_microseconds / TIME_SPAN_DAY;
}

int64_t TimeSpan::get_hours() const {
	return total_microseconds / TIME_SPAN_HOUR % 24;
}

int64_t TimeSpan::get_minutes() const {
	return total_microseconds / TIME_SPAN_MINUTE % 60;
}

int64_t TimeSpan::get_seconds() const {
	return total_microseconds / TIME_SPAN_SECOND % 60;
}

int64_t TimeSpan::get_milliseconds() const {
	return total_microseconds / TIME_SPAN_MILLISECOND % 1000;
}

int64_t TimeSpan::get_microseconds() const {
	return total_microseconds % 1000;
}

void TimeSpan::set_days(int64_t p_days) {
	_time_span_set_part(total_microseconds, get_days(), p_days, TIME_SPAN_DAY);
}

void TimeSpan::set_days(double p_days) {
	_time_span_set_part(total_microseconds, get_days(), p_days, TIME_SPAN_DAY);
}

void TimeSpan::set_hours(int64_t p_hours) {
	_time_span_set_part(total_microseconds, get_hours(), p_hours, TIME_SPAN_HOUR);
}

void TimeSpan::set_hours(double p_hours) {
	_time_span_set_part(total_microseconds, get_hours(), p_hours, TIME_SPAN_HOUR);
}

void TimeSpan::set_minutes(int64_t p_minutes) {
	_time_span_set_part(total_microseconds, get_minutes(), p_minutes, TIME_SPAN_MINUTE);
}

void TimeSpan::set_minutes(double p_minutes) {
	_time_span_set_part(total_microseconds, get_minutes(), p_minutes, TIME_SPAN_MINUTE);
}

void TimeSpan::set_seconds(int64_t p_seconds) {
	_time_span_set_part(total_microseconds, get_seconds(), p_seconds, TIME_SPAN_SECOND);
}

void TimeSpan::set_seconds(double p_seconds) {
	_time_span_set_part(total_microseconds, get_seconds(), p_seconds, TIME_SPAN_SECOND);
}

void TimeSpan::set_milliseconds(int64_t p_milliseconds) {
	_time_span_set_part(total_microseconds, get_milliseconds(), p_milliseconds, TIME_SPAN_MILLISECOND);
}

void TimeSpan::set_milliseconds(double p_milliseconds) {
	_time_span_set_part(total_microseconds, get_milliseconds(), p_milliseconds, TIME_SPAN_MILLISECOND);
}

void TimeSpan::set_microseconds(int64_t p_microseconds) {
	_time_span_set_part(total_microseconds, get_microseconds(), p_microseconds, 1);
}

void TimeSpan::set_microseconds(double p_microseconds) {
	_time_span_set_part(total_microseconds, get_microseconds(), p_microseconds, 1);
}

double TimeSpan::get_total_days() const {
	return double(total_microseconds) / double(TIME_SPAN_DAY);
}

double TimeSpan::get_total_hours() const {
	return double(total_microseconds) / double(TIME_SPAN_HOUR);
}

double TimeSpan::get_total_minutes() const {
	return double(total_microseconds) / double(TIME_SPAN_MINUTE);
}

double TimeSpan::get_total_seconds() const {
	return double(total_microseconds) / double(TIME_SPAN_SECOND);
}

double TimeSpan::get_total_milliseconds() const {
	return double(total_microseconds) / double(TIME_SPAN_MILLISECOND);
}

void TimeSpan::add_days(double p_days) {
	_time_span_add(total_microseconds, p_days, TIME_SPAN_DAY);
}

void TimeSpan::add_hours(double p_hours) {
	_time_span_add(total_microseconds, p_hours, TIME_SPAN_HOUR);
}

void TimeSpan::add_minutes(double p_minutes) {
	_time_span_add(total_microseconds, p_minutes, TIME_SPAN_MINUTE);
}

void TimeSpan::add_seconds(double p_seconds) {
	_time_span_add(total_microseconds, p_seconds, TIME_SPAN_SECOND);
}

void TimeSpan::add_milliseconds(double p_milliseconds) {
	_time_span_add(total_microseconds, p_milliseconds, TIME_SPAN_MILLISECOND);
}

void TimeSpan::add_microseconds(int64_t p_microseconds) {
	ERR_FAIL_COND_MSG(p_microseconds < 0, "Only a positive number can be added to a TimeSpan, it is unchanged.");
	*this = *this + from_microseconds(p_microseconds);
}

void TimeSpan::subtract_days(double p_days) {
	_time_span_subtract(total_microseconds, p_days, TIME_SPAN_DAY);
}

void TimeSpan::subtract_hours(double p_hours) {
	_time_span_subtract(total_microseconds, p_hours, TIME_SPAN_HOUR);
}

void TimeSpan::subtract_minutes(double p_minutes) {
	_time_span_subtract(total_microseconds, p_minutes, TIME_SPAN_MINUTE);
}

void TimeSpan::subtract_seconds(double p_seconds) {
	_time_span_subtract(total_microseconds, p_seconds, TIME_SPAN_SECOND);
}

void TimeSpan::subtract_milliseconds(double p_milliseconds) {
	_time_span_subtract(total_microseconds, p_milliseconds, TIME_SPAN_MILLISECOND);
}

void TimeSpan::subtract_microseconds(int64_t p_microseconds) {
	ERR_FAIL_COND_MSG(p_microseconds < 0, "Only a positive number can be subtracted from a TimeSpan, it is unchanged.");
	*this = *this - from_microseconds(p_microseconds);
}

String TimeSpan::to_text() const {
	const uint64_t magnitude = _time_span_magnitude(total_microseconds);
	const uint64_t days = magnitude / TIME_SPAN_DAY;
	const uint64_t fraction = magnitude % TIME_SPAN_SECOND;

	String text = total_microseconds < 0 ? "-" : "";
	if (days > 0) {
		text += String::num_uint64(days) + ".";
	}
	text += _time_span_digits(magnitude / TIME_SPAN_HOUR % 24, 2) + ":";
	text += _time_span_digits(magnitude / TIME_SPAN_MINUTE % 60, 2) + ":";
	text += _time_span_digits(magnitude / TIME_SPAN_SECOND % 60, 2);
	if (fraction > 0) {
		text += "." + _time_span_digits(fraction, 6);
	}
	return text;
}

static bool _time_span_is_letter(char32_t p_character) {
	return p_character != '_' && is_unicode_identifier_start(p_character);
}

String TimeSpan::format(const String &p_format) const {
	if (p_format.is_empty() || p_format == "c") {
		return to_text();
	}

	const uint64_t magnitude = _time_span_magnitude(total_microseconds);
	const int length = p_format.length();
	String text = total_microseconds < 0 ? "-" : "";
	int position = 0;
	while (position < length) {
		const char32_t character = p_format[position];

		if (character == '\'' || character == '"') {
			const int end = p_format.find_char(character, position + 1);
			ERR_FAIL_COND_V_MSG(end < 0, to_text(), vformat("The TimeSpan format \"%s\" has an open quote, the fixed text is used.", p_format));
			text += p_format.substr(position + 1, end - position - 1);
			position = end + 1;
			continue;
		}
		if (character == '\\' && position + 1 < length) {
			text += p_format[position + 1];
			position += 2;
			continue;
		}

		if (!_time_span_is_letter(character)) {
			// A `%` in front of a single letter changes nothing.
			const int next = position + 1;
			const bool skipped = character == '%' && next < length && _time_span_is_letter(p_format[next]) && (next + 1 == length || p_format[next + 1] != p_format[next]);
			if (!skipped) {
				text += character;
			}
			position++;
			continue;
		}
		int count = 1;
		while (position + count < length && p_format[position + count] == character) {
			count++;
		}
		position += count;

		int max_count = 0;
		switch (character) {
			case 'd': {
				max_count = 8;
				text += _time_span_digits(magnitude / TIME_SPAN_DAY, count);
			} break;
			case 'h': {
				max_count = 2;
				text += _time_span_digits(magnitude / TIME_SPAN_HOUR % 24, count);
			} break;
			case 'm': {
				max_count = 2;
				text += _time_span_digits(magnitude / TIME_SPAN_MINUTE % 60, count);
			} break;
			case 's': {
				max_count = 2;
				text += _time_span_digits(magnitude / TIME_SPAN_SECOND % 60, count);
			} break;
			case 'f':
			case 'F': {
				max_count = 7;
				// Seven digits as in C#, the last one is always 0.
				const String fraction = _time_span_digits(magnitude % TIME_SPAN_SECOND * 10, 7).left(count);
				text += character == 'f' ? fraction : fraction.rstrip("0");
			} break;
			default:
				break;
		}
		ERR_FAIL_COND_V_MSG(count > max_count, to_text(), vformat("The TimeSpan format \"%s\" has an unknown letter or too many of \"%s\", the fixed text is used.", p_format, String::chr(character)));
	}
	return text;
}

TimeSpan TimeSpan::operator+(const TimeSpan &p_right) const {
	return from_microseconds(_time_span_limit(double(total_microseconds) + double(p_right.total_microseconds), uint64_t(total_microseconds) + uint64_t(p_right.total_microseconds)));
}

TimeSpan TimeSpan::operator-(const TimeSpan &p_right) const {
	return from_microseconds(_time_span_limit(double(total_microseconds) - double(p_right.total_microseconds), uint64_t(total_microseconds) - uint64_t(p_right.total_microseconds)));
}

TimeSpan TimeSpan::operator-() const {
	return TimeSpan() - *this;
}

TimeSpan::TimeSpan(int64_t p_days, int64_t p_hours, int64_t p_minutes, int64_t p_seconds, double p_milliseconds) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_milliseconds), "Cannot create a TimeSpan from NAN, it is zero.");
	const double microseconds = Math::round(p_milliseconds * double(TIME_SPAN_MILLISECOND));
	const double rough = double(p_days) * double(TIME_SPAN_DAY) + double(p_hours) * double(TIME_SPAN_HOUR) + double(p_minutes) * double(TIME_SPAN_MINUTE) + double(p_seconds) * double(TIME_SPAN_SECOND) + microseconds;
	const uint64_t wrapped = uint64_t(p_days) * uint64_t(TIME_SPAN_DAY) + uint64_t(p_hours) * uint64_t(TIME_SPAN_HOUR) + uint64_t(p_minutes) * uint64_t(TIME_SPAN_MINUTE) + uint64_t(p_seconds) * uint64_t(TIME_SPAN_SECOND) + _time_span_wrap(microseconds);
	total_microseconds = _time_span_limit(rough, wrapped);
}
