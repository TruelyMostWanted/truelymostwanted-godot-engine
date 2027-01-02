/**************************************************************************/
/*  bson_decimal.cpp                                                      */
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

#include "bson_decimal.h"

static constexpr int DECIMAL_DIGITS = 34;
static constexpr int DECIMAL_MIN_EXPONENT = -6176;
static constexpr int DECIMAL_MAX_EXPONENT = 6111;
static constexpr uint64_t DECIMAL_SIGN = uint64_t(1) << 63;
static constexpr uint64_t DECIMAL_INFINITY = uint64_t(0x78) << 56;
static constexpr uint64_t DECIMAL_NAN = uint64_t(0x7C) << 56;
static constexpr uint64_t DECIMAL_HIGH_DIGITS = (uint64_t(1) << 49) - 1; // The other bits of the high half are sign and exponent.

String BSONDecimal::to_text(uint64_t p_high, uint64_t p_low) {
	if ((p_high & DECIMAL_NAN) == DECIMAL_NAN) {
		return "NaN";
	}
	const bool negative = p_high & DECIMAL_SIGN;
	if ((p_high & DECIMAL_NAN) == DECIMAL_INFINITY) {
		return negative ? "-Infinity" : "Infinity";
	}
	// The second form of the exponent belongs to more than 34 digits. The standard reads those as 0.
	const bool too_many = (p_high >> 61 & 3) == 3;
	int exponent = int(p_high >> (too_many ? 47 : 49) & 0x3FFF) + DECIMAL_MIN_EXPONENT;
	uint32_t parts[4] = { uint32_t((p_high & DECIMAL_HIGH_DIGITS) >> 32), uint32_t(p_high), uint32_t(p_low >> 32), uint32_t(p_low) };
	char digits[DECIMAL_DIGITS + 6]; // From the last digit to the first.
	int count = 0;
	while (!too_many && (parts[0] | parts[1] | parts[2] | parts[3]) != 0) {
		uint64_t rest = 0;
		for (uint32_t &part : parts) {
			rest = (rest << 32) | part;
			part = uint32_t(rest / 10);
			rest %= 10;
		}
		digits[count++] = char('0' + rest);
	}
	if (count == 0 || count > DECIMAL_DIGITS) {
		digits[0] = '0';
		count = 1;
	}

	char text[DECIMAL_DIGITS + 16];
	int length = 0;
	if (negative) {
		text[length++] = '-';
	}
	int scientific = exponent + count - 1;
	const bool is_scientific = exponent > 0 || scientific < -6;
	// How many digits stand in front of the point.
	const int whole = is_scientific ? 1 : count + exponent;
	if (whole <= 0) {
		text[length++] = '0';
		text[length++] = '.';
		for (int i = whole; i < 0; i++) {
			text[length++] = '0';
		}
	}
	for (int i = 0; i < count; i++) {
		if (i > 0 && i == whole) {
			text[length++] = '.';
		}
		text[length++] = digits[count - 1 - i];
	}
	if (is_scientific) {
		text[length++] = 'E';
		text[length++] = scientific < 0 ? '-' : '+';
		scientific = scientific < 0 ? -scientific : scientific;
		for (int unit = scientific >= 1000 ? 1000 : (scientific >= 100 ? 100 : (scientific >= 10 ? 10 : 1)); unit > 0; unit /= 10) {
			text[length++] = char('0' + scientific / unit % 10);
		}
	}
	text[length] = 0;
	return String(text);
}

// Whether the text from `p_from` to its end is `p_word`, in small or capital letters.
static bool _decimal_is_word(const char32_t *p_text, int p_from, int p_length, const char *p_word) {
	int i = p_from;
	for (; i < p_length && *p_word != 0; i++, p_word++) {
		if ((p_text[i] | 0x20) != char32_t(*p_word)) {
			return false;
		}
	}
	return i == p_length && *p_word == 0;
}

bool BSONDecimal::from_text(const String &p_text, uint64_t &r_high, uint64_t &r_low) {
	const char32_t *text = p_text.ptr();
	const int length = p_text.length();
	int i = 0;
	r_high = 0;
	r_low = 0;
	if (length > 0 && (text[0] == '-' || text[0] == '+')) {
		r_high = text[0] == '-' ? DECIMAL_SIGN : 0;
		i++;
	}
	if (_decimal_is_word(text, i, length, "nan")) {
		r_high |= DECIMAL_NAN;
		return true;
	}
	if (_decimal_is_word(text, i, length, "inf") || _decimal_is_word(text, i, length, "infinity")) {
		r_high |= DECIMAL_INFINITY;
		return true;
	}

	char digits[DECIMAL_DIGITS];
	int count = 0;
	int64_t zeros = 0; // After the last digit that is not 0: they may fit into the exponent.
	int64_t exponent = 0;
	bool has_digit = false;
	bool has_point = false;
	for (; i < length && text[i] != 'e' && text[i] != 'E'; i++) {
		if (text[i] == '.' && !has_point) {
			has_point = true;
			continue;
		}
		if (text[i] < '0' || text[i] > '9') {
			return false;
		}
		has_digit = true;
		exponent -= has_point ? 1 : 0;
		if (text[i] == '0') {
			zeros += count > 0 ? 1 : 0;
			continue;
		}
		if (count + zeros >= DECIMAL_DIGITS) {
			return false;
		}
		for (; zeros > 0; zeros--) {
			digits[count++] = 0;
		}
		digits[count++] = char(text[i] - '0');
	}
	if (!has_digit) {
		return false;
	}
	if (i < length) {
		i++;
		const bool negative = i < length && text[i] == '-';
		if (i < length && (text[i] == '-' || text[i] == '+')) {
			i++;
		}
		if (i == length) {
			return false;
		}
		int64_t number = 0;
		for (; i < length; i++) {
			if (text[i] < '0' || text[i] > '9') {
				return false;
			}
			number = MIN(number * 10 + int64_t(text[i] - '0'), int64_t(1) << 40); // Far outside, whatever follows.
		}
		exponent += negative ? -number : number;
	}
	if (count == 0) {
		exponent = CLAMP(exponent, int64_t(DECIMAL_MIN_EXPONENT), int64_t(DECIMAL_MAX_EXPONENT));
	} else {
		// As many zeros as fit stay digits, the others go into the exponent.
		exponent += zeros;
		while (zeros > 0 && count < DECIMAL_DIGITS && exponent > DECIMAL_MIN_EXPONENT) {
			digits[count++] = 0;
			zeros--;
			exponent--;
		}
		while (exponent > DECIMAL_MAX_EXPONENT && count < DECIMAL_DIGITS) {
			digits[count++] = 0;
			exponent--;
		}
		if (exponent < DECIMAL_MIN_EXPONENT || exponent > DECIMAL_MAX_EXPONENT) {
			return false;
		}
	}
	uint32_t parts[4] = {};
	for (int k = 0; k < count; k++) {
		uint64_t carry = digits[k];
		for (int part = 3; part >= 0; part--) {
			carry += uint64_t(parts[part]) * 10;
			parts[part] = uint32_t(carry);
			carry >>= 32;
		}
	}
	r_high |= uint64_t(exponent - DECIMAL_MIN_EXPONENT) << 49 | uint64_t(parts[0]) << 32 | parts[1];
	r_low = uint64_t(parts[2]) << 32 | parts[3];
	return true;
}
