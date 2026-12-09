/**************************************************************************/
/*  number_text.h                                                         */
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

#include "core/math/math_funcs.h"
#include "core/string/ustring.h"

// Number texts without console output. String::to_int() prints an error for a whole number beyond 64 bits and
// String::to_float() a warning for a decimal exponent beyond 511 (`1e999`). The readers of our text formats infer and
// convert cell and value texts with these first, so such a text stays text instead of printing once per cell (#721).
namespace NumberText {

// Whether `p_text` (String::is_valid_int()) fits in int64_t, so to_int() reads it without an error.
inline bool int_fits(const String &p_text) {
	const char32_t *c = p_text.get_data();
	bool negative = false;
	if (*c == '+' || *c == '-') {
		negative = *c == '-';
		c++;
	}
	while (*c == '0') {
		c++;
	}
	const char32_t *start = c;
	while (*c >= '0' && *c <= '9') {
		c++;
	}
	const int64_t digits = c - start;
	if (digits != 19) {
		return digits < 19;
	}
	const char *limit = negative ? "9223372036854775808" : "9223372036854775807";
	for (int i = 0; i < 19; i++) {
		if (start[i] != char32_t(limit[i])) {
			return start[i] < char32_t(limit[i]);
		}
	}
	return true;
}

// The value of `p_text` (String::is_valid_float()) as to_float() reads it. I count the decimal exponent the way
// to_float() does and return false before it would warn (above 511) or when the value is not finite (`1e400` is inf).
// An exponent below -511 is a zero, also without the warning.
inline bool to_float(const String &p_text, double &r_value) {
	const char32_t *c = p_text.get_data();
	while (*c == ' ' || (*c >= 9 && *c <= 13)) {
		c++; // to_float() skips leading white space too.
	}
	bool negative = false;
	if (*c == '+' || *c == '-') {
		negative = *c == '-';
		c++;
	}
	int64_t digits = 0;
	int64_t point = -1;
	bool zero = true;
	for (;; c++) {
		if (*c >= '0' && *c <= '9') {
			digits++;
			zero = zero && *c == '0';
		} else if (*c == '.' && point < 0) {
			point = digits;
		} else {
			break;
		}
	}
	if (point < 0) {
		point = digits;
	}
	// to_float() reads 18 digits of the mantissa at most.
	int64_t exponent = digits > 18 ? point - 18 : point - digits;
	if (*c == 'e' || *c == 'E') {
		c++;
		bool exponent_negative = false;
		if (*c == '+' || *c == '-') {
			exponent_negative = *c == '-';
			c++;
		}
		int64_t value = 0;
		for (; *c >= '0' && *c <= '9'; c++) {
			if (value < 1000000) {
				value = value * 10 + (*c - '0');
			}
		}
		exponent += exponent_negative ? -value : value;
	}
	if (exponent < -511) {
		r_value = negative ? -0.0 : 0.0;
		return true;
	}
	if (exponent > 511) {
		return false;
	}
	if (zero) {
		// to_float() multiplies the zero by a power of ten that is an infinity for `0e400`, which is a NaN.
		r_value = negative ? -0.0 : 0.0;
		return true;
	}
	r_value = p_text.to_float();
	return Math::is_finite(r_value);
}

// String::to_int() without its error: the same reading (digits up to the first `.`, a `-` before them), but a number
// beyond 64 bits is clamped to INT64_MAX or INT64_MIN silently. For any text: a cell, a tag, a path segment.
inline int64_t to_int(const String &p_text) {
	uint64_t integer = 0;
	bool positive = true;
	for (const char32_t *c = p_text.get_data(); *c != 0 && *c != '.'; c++) {
		if (*c >= '0' && *c <= '9') {
			const uint64_t digit = uint64_t(*c - '0');
			const uint64_t limit = positive ? uint64_t(INT64_MAX) : uint64_t(INT64_MAX) + 1;
			if (integer > (limit - digit) / 10) {
				return positive ? INT64_MAX : INT64_MIN;
			}
			integer = integer * 10 + digit;
		} else if (integer == 0 && *c == '-') {
			positive = !positive;
		}
	}
	if (positive) {
		return int64_t(integer);
	}
	return integer == uint64_t(INT64_MAX) + 1 ? INT64_MIN : -int64_t(integer);
}

// String::to_float() without its warning: an exponent beyond 511 gives an infinity of the sign of the text (zero
// for a zero mantissa) instead of a warning.
inline double to_float(const String &p_text) {
	double value = 0.0;
	if (to_float(p_text, value) || !Math::is_finite(value)) {
		return value;
	}
	bool negative = false;
	for (const char32_t *c = p_text.get_data(); *c != 0 && *c != 'e' && *c != 'E'; c++) {
		if (*c == '-') {
			negative = true;
		} else if (*c >= '1' && *c <= '9') {
			return negative ? -Math::INF : Math::INF;
		}
	}
	return negative ? -0.0 : 0.0;
}

// A double as a whole number of 64 bits, truncated like int64_t(); false for a NaN or a value beyond 64 bits, where
// the cast is undefined behavior.
inline bool float_to_int(double p_value, int64_t &r_value) {
	if (!(p_value >= -9223372036854775808.0 && p_value < 9223372036854775808.0)) {
		return false;
	}
	r_value = int64_t(p_value);
	return true;
}

} // namespace NumberText
