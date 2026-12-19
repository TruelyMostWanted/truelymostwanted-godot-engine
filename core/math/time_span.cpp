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

#include "core/math/math_funcs.h"
#include "core/string/ustring.h"
#include "core/variant/variant.h"

// All sums are calculated twice: `p_wrapped` is exact but modulo 2^64, `p_approx` has no limit but is rounded. They are
// more than 2^63 apart only if the exact sum does not fit.
static int64_t _limit_sum(double p_approx, uint64_t p_wrapped) {
	constexpr double HALF_RANGE = 9223372036854775808.0; // 2^63.
	const int64_t sum = int64_t(p_wrapped);
	const double difference = p_approx - double(sum);
	if (unlikely(difference > HALF_RANGE)) {
		ERR_PRINT("The duration is out of range, it stays at the largest value.");
		return INT64_MAX;
	}
	if (unlikely(difference < -HALF_RANGE)) {
		ERR_PRINT("The duration is out of range, it stays at the smallest value.");
		return INT64_MIN;
	}
	return sum;
}

// A whole number modulo 2^64.
static uint64_t _wrap(double p_whole) {
	if (!Math::is_finite(p_whole)) {
		return 0; // Out of range anyway, the rounded sum shows it.
	}
	const double rest = Math::fmod(p_whole, 18446744073709551616.0); // 2^64.
	return rest < 0.0 ? uint64_t(0) - uint64_t(-rest) : uint64_t(rest);
}

static TimeSpan _from_unit(double p_value, int64_t p_unit) {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_value), TimeSpan(), "A duration cannot be created from NAN.");
	const double microseconds = Math::round(p_value * double(p_unit));
	return TimeSpan::from_microseconds(_limit_sum(microseconds, _wrap(microseconds)));
}

// `p_sign` is 1 to add and -1 to subtract.
static void _change(TimeSpan &r_span, double p_value, int64_t p_unit, double p_sign) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value), "NAN cannot be added to or subtracted from a duration.");
	ERR_FAIL_COND_MSG(p_value < 0.0, "Only a positive number can be added to or subtracted from a duration.");
	const double microseconds = Math::round(p_value * double(p_unit)) * p_sign;
	r_span.total_microseconds = _limit_sum(double(r_span.total_microseconds) + microseconds, uint64_t(r_span.total_microseconds) + _wrap(microseconds));
}

void TimeSpan::set_part(int64_t p_old_value, int64_t p_unit, int64_t p_value) {
	const double approx = double(total_microseconds) + (double(p_value) - double(p_old_value)) * double(p_unit);
	const uint64_t wrapped = uint64_t(total_microseconds) + (uint64_t(p_value) - uint64_t(p_old_value)) * uint64_t(p_unit);
	total_microseconds = _limit_sum(approx, wrapped);
}

void TimeSpan::set_part_float(int64_t p_old_value, int64_t p_unit, double p_value) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value), "A part of a duration cannot be NAN.");
	const double value = std::trunc(p_value);
	const double approx = double(total_microseconds) + (value - double(p_old_value)) * double(p_unit);
	const uint64_t wrapped = uint64_t(total_microseconds) + (_wrap(value) - uint64_t(p_old_value)) * uint64_t(p_unit);
	total_microseconds = _limit_sum(approx, wrapped);
}

TimeSpan TimeSpan::from_days(double p_days) {
	return _from_unit(p_days, USEC_PER_DAY);
}

TimeSpan TimeSpan::from_hours(double p_hours) {
	return _from_unit(p_hours, USEC_PER_HOUR);
}

TimeSpan TimeSpan::from_minutes(double p_minutes) {
	return _from_unit(p_minutes, USEC_PER_MINUTE);
}

TimeSpan TimeSpan::from_seconds(double p_seconds) {
	return _from_unit(p_seconds, USEC_PER_SECOND);
}

TimeSpan TimeSpan::from_milliseconds(double p_milliseconds) {
	return _from_unit(p_milliseconds, USEC_PER_MSEC);
}

TimeSpan TimeSpan::from_microseconds(int64_t p_microseconds) {
	TimeSpan span;
	span.total_microseconds = p_microseconds;
	return span;
}

// Reads digits from `r_pos` on and returns how many there are.
static int _read_digits(const String &p_text, int &r_pos, int64_t &r_number) {
	const int from = r_pos;
	r_number = 0;
	while (r_pos < p_text.length() && is_digit(p_text[r_pos])) {
		// Only days can be that long, and that many are out of range.
		r_number = MIN(r_number * 10 + int64_t(p_text[r_pos] - '0'), int64_t(100000000000000000));
		r_pos++;
	}
	return r_pos - from;
}

static bool _parse_text(const String &p_text, bool &r_negative, int64_t &r_days, int64_t &r_rest) {
	int pos = 0;
	r_negative = p_text.begins_with("-");
	if (r_negative) {
		pos++;
	}

	int64_t hours = 0;
	int digits = _read_digits(p_text, pos, hours);
	r_days = 0;
	if (digits > 0 && pos < p_text.length() && p_text[pos] == '.') {
		r_days = hours;
		pos++;
		digits = _read_digits(p_text, pos, hours);
	}
	if (digits < 1 || digits > 2 || hours > 23) {
		return false;
	}
	r_rest = hours * TimeSpan::USEC_PER_HOUR;

	for (const int64_t unit : { TimeSpan::USEC_PER_MINUTE, TimeSpan::USEC_PER_SECOND }) {
		if (pos >= p_text.length() || p_text[pos] != ':') {
			return false;
		}
		pos++;
		int64_t number = 0;
		digits = _read_digits(p_text, pos, number);
		if (digits < 1 || digits > 2 || number > 59) {
			return false;
		}
		r_rest += number * unit;
	}

	if (pos < p_text.length() && p_text[pos] == '.') {
		pos++;
		int64_t fraction = 0;
		digits = _read_digits(p_text, pos, fraction);
		if (digits < 1 || digits > 7) {
			return false;
		}
		for (int i = digits; i < 7; i++) {
			fraction *= 10;
		}
		r_rest += fraction / 10; // The seventh digit comes from .NET and is dropped.
	}
	return pos == p_text.length();
}

TimeSpan TimeSpan::from_text(const String &p_text) {
	bool negative = false;
	int64_t days = 0;
	int64_t rest = 0;
	ERR_FAIL_COND_V_MSG(!_parse_text(p_text.strip_edges(), negative, days, rest), TimeSpan(), vformat("\"%s\" is not a duration. The form is [-][days.]hours:minutes:seconds[.fraction], such as \"04:00:00\".", p_text));

	const double approx = double(days) * double(USEC_PER_DAY) + double(rest);
	const uint64_t wrapped = uint64_t(days) * uint64_t(USEC_PER_DAY) + uint64_t(rest);
	return from_microseconds(negative ? _limit_sum(-approx, uint64_t(0) - wrapped) : _limit_sum(approx, wrapped));
}

void TimeSpan::add_days(double p_days) {
	_change(*this, p_days, USEC_PER_DAY, 1.0);
}

void TimeSpan::add_hours(double p_hours) {
	_change(*this, p_hours, USEC_PER_HOUR, 1.0);
}

void TimeSpan::add_minutes(double p_minutes) {
	_change(*this, p_minutes, USEC_PER_MINUTE, 1.0);
}

void TimeSpan::add_seconds(double p_seconds) {
	_change(*this, p_seconds, USEC_PER_SECOND, 1.0);
}

void TimeSpan::add_milliseconds(double p_milliseconds) {
	_change(*this, p_milliseconds, USEC_PER_MSEC, 1.0);
}

void TimeSpan::add_microseconds(int64_t p_microseconds) {
	ERR_FAIL_COND_MSG(p_microseconds < 0, "Only a positive number can be added to or subtracted from a duration.");
	*this = *this + from_microseconds(p_microseconds);
}

void TimeSpan::subtract_days(double p_days) {
	_change(*this, p_days, USEC_PER_DAY, -1.0);
}

void TimeSpan::subtract_hours(double p_hours) {
	_change(*this, p_hours, USEC_PER_HOUR, -1.0);
}

void TimeSpan::subtract_minutes(double p_minutes) {
	_change(*this, p_minutes, USEC_PER_MINUTE, -1.0);
}

void TimeSpan::subtract_seconds(double p_seconds) {
	_change(*this, p_seconds, USEC_PER_SECOND, -1.0);
}

void TimeSpan::subtract_milliseconds(double p_milliseconds) {
	_change(*this, p_milliseconds, USEC_PER_MSEC, -1.0);
}

void TimeSpan::subtract_microseconds(int64_t p_microseconds) {
	ERR_FAIL_COND_MSG(p_microseconds < 0, "Only a positive number can be added to or subtracted from a duration.");
	*this = *this - from_microseconds(p_microseconds);
}

// The length without the sign. The smallest value has no positive counterpart.
static uint64_t _get_length(const TimeSpan &p_span) {
	const uint64_t length = uint64_t(p_span.total_microseconds);
	return p_span.total_microseconds < 0 ? uint64_t(0) - length : length;
}

static String _pad(uint64_t p_number, int p_digits) {
	return String::num_uint64(p_number).lpad(p_digits, "0");
}

// Returns false on an invalid format.
static bool _format_length(uint64_t p_length, const String &p_format, String &r_text) {
	const int size = p_format.length();
	const String fraction = _pad(p_length % TimeSpan::USEC_PER_SECOND, 6) + "0"; // .NET has a seventh digit.

	for (int i = 0; i < size; i++) {
		const char32_t c = p_format[i];

		if (c == '\\') {
			i++;
			if (i == size) {
				return false;
			}
			r_text += p_format[i];
			continue;
		}
		if (c == '\'' || c == '"') {
			for (i++; i < size && p_format[i] != c; i++) {
				if (p_format[i] == '\\' && i + 1 < size) {
					i++;
				}
				r_text += p_format[i];
			}
			if (i >= size) {
				return false; // The quote is still open.
			}
			continue;
		}
		if (c == '%' && i + 1 < size && is_unicode_letter(p_format[i + 1])) {
			continue;
		}
		if (!is_unicode_letter(c)) {
			r_text += c;
			continue;
		}

		int count = 1;
		while (i + 1 < size && p_format[i + 1] == c) {
			count++;
			i++;
		}
		int max_count = 0;
		switch (c) {
			case 'd':
				max_count = 8;
				r_text += _pad(p_length / TimeSpan::USEC_PER_DAY, count);
				break;
			case 'h':
				max_count = 2;
				r_text += _pad(p_length / TimeSpan::USEC_PER_HOUR % 24, count);
				break;
			case 'm':
				max_count = 2;
				r_text += _pad(p_length / TimeSpan::USEC_PER_MINUTE % 60, count);
				break;
			case 's':
				max_count = 2;
				r_text += _pad(p_length / TimeSpan::USEC_PER_SECOND % 60, count);
				break;
			case 'f':
				max_count = 7;
				r_text += fraction.left(count);
				break;
			case 'F':
				max_count = 7;
				r_text += fraction.left(count).rstrip("0");
				break;
			default:
				break; // Another letter.
		}
		if (count > max_count) {
			return false;
		}
	}
	return true;
}

String TimeSpan::format(const String &p_format) const {
	if (p_format.is_empty() || p_format == "c") {
		return to_text();
	}
	String text = total_microseconds < 0 ? "-" : "";
	ERR_FAIL_COND_V_MSG(!_format_length(_get_length(*this), p_format, text), to_text(), vformat("\"%s\" is not a format for a duration. Use the letters d, h, m, s, f and F, and put other text in quotes.", p_format));
	return text;
}

String TimeSpan::to_text() const {
	const uint64_t length = _get_length(*this);
	const uint64_t days = length / USEC_PER_DAY;
	const uint64_t fraction = length % USEC_PER_SECOND;

	String text = total_microseconds < 0 ? "-" : "";
	if (days > 0) {
		text += String::num_uint64(days) + ".";
	}
	text += _pad(length / USEC_PER_HOUR % 24, 2) + ":" + _pad(length / USEC_PER_MINUTE % 60, 2) + ":" + _pad(length / USEC_PER_SECOND % 60, 2);
	if (fraction > 0) {
		text += "." + _pad(fraction, 6);
	}
	return text;
}

TimeSpan TimeSpan::operator+(const TimeSpan &p_right) const {
	return from_microseconds(_limit_sum(double(total_microseconds) + double(p_right.total_microseconds), uint64_t(total_microseconds) + uint64_t(p_right.total_microseconds)));
}

TimeSpan TimeSpan::operator-(const TimeSpan &p_right) const {
	return from_microseconds(_limit_sum(double(total_microseconds) - double(p_right.total_microseconds), uint64_t(total_microseconds) - uint64_t(p_right.total_microseconds)));
}

TimeSpan TimeSpan::operator-() const {
	return TimeSpan() - *this;
}

TimeSpan::operator String() const {
	return to_text();
}

TimeSpan::TimeSpan(int64_t p_days, int64_t p_hours, int64_t p_minutes, int64_t p_seconds, double p_milliseconds) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_milliseconds), "A duration cannot be created from NAN.");
	const double microseconds = Math::round(p_milliseconds * double(USEC_PER_MSEC));
	const double approx = double(p_days) * double(USEC_PER_DAY) + double(p_hours) * double(USEC_PER_HOUR) + double(p_minutes) * double(USEC_PER_MINUTE) + double(p_seconds) * double(USEC_PER_SECOND) + microseconds;
	const uint64_t wrapped = uint64_t(p_days) * uint64_t(USEC_PER_DAY) + uint64_t(p_hours) * uint64_t(USEC_PER_HOUR) + uint64_t(p_minutes) * uint64_t(USEC_PER_MINUTE) + uint64_t(p_seconds) * uint64_t(USEC_PER_SECOND) + _wrap(microseconds);
	total_microseconds = _limit_sum(approx, wrapped);
}
