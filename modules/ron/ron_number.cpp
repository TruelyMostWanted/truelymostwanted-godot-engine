/**************************************************************************/
/*  ron_number.cpp                                                        */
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

#include "ron_number.h"

#include "ron_marks.h"

#include "core/math/math_defs.h"
#include "core/string/char_utils.h"
#include "core/variant/dictionary.h"

#include <cmath>

int RONNumber::get_digit_value(char32_t p_char) {
	if (is_digit(p_char)) {
		return int(p_char - '0');
	}
	if (p_char >= 'a' && p_char <= 'f') {
		return int(p_char - 'a') + 10;
	}
	if (p_char >= 'A' && p_char <= 'F') {
		return int(p_char - 'A') + 10;
	}
	return -1;
}

/////////////////////////////////////////////////////////////////////////////
// Decimal numbers. String::to_float() takes 18 digits and rounds more than once, so a number of a Rust program could come back
// as its neighbor, and f64::MIN_POSITIVE as 0. Here every number is the nearest double.

// A whole number without a sign and without a limit, the lowest 32 bits first, no zeros at its end.
typedef LocalVector<uint32_t> RONBigNumber;

static void _ron_big_multiply_add(RONBigNumber &r_number, uint32_t p_factor, uint32_t p_add) {
	uint64_t carry = p_add;
	for (uint32_t &part : r_number) {
		carry += uint64_t(part) * p_factor;
		part = uint32_t(carry);
		carry >>= 32;
	}
	if (carry != 0) {
		r_number.push_back(uint32_t(carry));
	}
}

static void _ron_big_multiply_power_of_ten(RONBigNumber &r_number, int p_power) {
	for (; p_power >= 9; p_power -= 9) {
		_ron_big_multiply_add(r_number, 1000000000, 0);
	}
	for (; p_power > 0; p_power--) {
		_ron_big_multiply_add(r_number, 10, 0);
	}
}

static int _ron_big_bit_count(const RONBigNumber &p_number) {
	int count = (int(p_number.size()) - 1) * 32;
	for (uint32_t top = p_number[p_number.size() - 1]; top != 0; top >>= 1) {
		count++;
	}
	return count;
}

static void _ron_big_shift_left(RONBigNumber &r_number, int p_bits) {
	const uint32_t rest = uint32_t(p_bits % 32);
	if (rest != 0) {
		_ron_big_multiply_add(r_number, uint32_t(1) << rest, 0);
	}
	const uint32_t parts = uint32_t(p_bits / 32);
	if (parts == 0) {
		return;
	}
	const uint32_t size = r_number.size();
	r_number.resize(size + parts);
	for (uint32_t i = size; i > 0; i--) {
		r_number[i - 1 + parts] = r_number[i - 1];
	}
	for (uint32_t i = 0; i < parts; i++) {
		r_number[i] = 0;
	}
}

static int _ron_big_compare(const RONBigNumber &p_a, const RONBigNumber &p_b) {
	if (p_a.size() != p_b.size()) {
		return p_a.size() < p_b.size() ? -1 : 1;
	}
	for (uint32_t i = p_a.size(); i > 0; i--) {
		if (p_a[i - 1] != p_b[i - 1]) {
			return p_a[i - 1] < p_b[i - 1] ? -1 : 1;
		}
	}
	return 0;
}

// `p_b` is not larger than `r_a`.
static void _ron_big_subtract(RONBigNumber &r_a, const RONBigNumber &p_b) {
	uint64_t borrow = 0;
	for (uint32_t i = 0; i < r_a.size(); i++) {
		const uint64_t take = (i < p_b.size() ? uint64_t(p_b[i]) : 0) + borrow;
		borrow = uint64_t(r_a[i]) < take ? 1 : 0;
		r_a[i] = uint32_t(uint64_t(r_a[i]) - take);
	}
	while (!r_a.is_empty() && r_a[r_a.size() - 1] == 0) {
		r_a.resize(r_a.size() - 1);
	}
}

// The double nearest to `p_digits` * 10 ^ `p_exponent`.
double RONNumber::to_double(const LocalVector<char> &p_digits, int64_t p_exponent) {
	uint32_t from = 0;
	uint32_t to = p_digits.size();
	while (from < to && p_digits[from] == '0') {
		from++;
	}
	while (to > from && p_digits[to - 1] == '0') {
		to--;
		p_exponent++;
	}
	if (from == to) {
		return 0.0;
	}
	const int64_t size = int64_t(to - from) + p_exponent; // The digits before the point.
	if (size > 310) {
		return Math::INF;
	}
	if (size < -330) {
		return 0.0;
	}
	if (to - from <= 15 && p_exponent >= -22 && p_exponent <= 22) {
		// Both numbers are exact, so the one operation is rounded right.
		static const double powers[] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
		int64_t number = 0;
		for (uint32_t i = from; i < to; i++) {
			number = number * 10 + (p_digits[i] - '0');
		}
		return p_exponent < 0 ? double(number) / powers[-p_exponent] : double(number) * powers[p_exponent];
	}

	// No more than 768 digits decide; a 1 stands for the rest, which is not 0.
	constexpr uint32_t MAX_DIGITS = 800;
	RONBigNumber number;
	uint32_t end = to;
	if (to - from > MAX_DIGITS) {
		end = from + MAX_DIGITS;
		p_exponent += int64_t(to - end) - 1;
	}
	for (uint32_t i = from; i < end; i++) {
		_ron_big_multiply_add(number, 10, uint32_t(p_digits[i] - '0'));
	}
	if (end < to) {
		_ron_big_multiply_add(number, 10, 1);
	}
	RONBigNumber divisor;
	divisor.push_back(1);
	_ron_big_multiply_power_of_ten(p_exponent < 0 ? divisor : number, int(p_exponent < 0 ? -p_exponent : p_exponent));

	// number / divisor becomes 1 or more and less than 2, times 2 ^ power.
	int power = _ron_big_bit_count(number) - _ron_big_bit_count(divisor);
	if (power > 0) {
		_ron_big_shift_left(divisor, power);
	} else if (power < 0) {
		_ron_big_shift_left(number, -power);
	}
	if (_ron_big_compare(number, divisor) < 0) {
		_ron_big_shift_left(number, 1);
		power--;
	}
	const int bit_count = power < -1022 ? 53 + 1022 + power : 53; // A very small double has fewer bits.
	if (bit_count < 0) {
		return 0.0;
	}
	uint64_t bits = 0;
	for (int i = 0; i < bit_count; i++) {
		bits <<= 1;
		if (_ron_big_compare(number, divisor) >= 0) {
			_ron_big_subtract(number, divisor);
			bits |= 1;
		}
		_ron_big_shift_left(number, 1);
	}
	const int rest = _ron_big_compare(number, divisor); // 0 is exactly the half: the even neighbor.
	if (rest > 0 || (rest == 0 && (bits & 1) != 0)) {
		bits++;
	}
	return std::ldexp(double(bits), power - bit_count + 1);
}

/////////////////////////////////////////////////////////////////////////////
// Whole numbers.

struct RONIntegerType {
	const char *suffix;
	const char *highest;
	const char *lowest; // Without its sign.
};

static const RONIntegerType _ron_integer_types[] = {
	{ "i8", "127", "128" },
	{ "i16", "32767", "32768" },
	{ "i32", "2147483647", "2147483648" },
	{ "i64", "9223372036854775807", "9223372036854775808" },
	{ "i128", "170141183460469231731687303715884105727", "170141183460469231731687303715884105728" },
	{ "u8", "255", "0" },
	{ "u16", "65535", "0" },
	{ "u32", "4294967295", "0" },
	{ "u64", "18446744073709551615", "0" },
	{ "u128", "340282366920938463463374607431768211455", "0" },
};

// `p_digits` has no zeros at its start, 0 is empty.
static bool _ron_is_at_most(const String &p_digits, const char *p_limit) {
	if (p_digits.is_empty()) {
		return true;
	}
	const String limit = p_limit;
	return p_digits.length() != limit.length() ? p_digits.length() < limit.length() : p_digits <= limit;
}

// The decimal digits of a number in another base, without zeros at its start. Empty for 0; false over 128 bits.
static bool _ron_to_decimal(const LocalVector<char> &p_digits, int p_base, String &r_decimal) {
	uint32_t from = 0;
	while (from < p_digits.size() && p_digits[from] == '0') {
		from++;
	}
	if (p_digits.size() - from > 128) {
		return false;
	}
	LocalVector<uint8_t> decimal; // The lowest digit first.
	for (uint32_t i = from; i < p_digits.size(); i++) {
		int carry = RONNumber::get_digit_value(char32_t(p_digits[i]));
		for (uint8_t &digit : decimal) {
			carry += digit * p_base;
			digit = uint8_t(carry % 10);
			carry /= 10;
		}
		for (; carry > 0; carry /= 10) {
			decimal.push_back(uint8_t(carry % 10));
		}
	}
	for (uint32_t i = decimal.size(); i > 0; i--) {
		r_decimal += char32_t('0' + decimal[i - 1]);
	}
	return _ron_is_at_most(r_decimal, "340282366920938463463374607431768211455");
}

bool RONNumber::to_integer(const LocalVector<char> &p_digits, int p_base, const String &p_suffix, bool p_negative, Variant &r_value, String &r_error) {
	String digits;
	if (p_base == 10) {
		uint32_t from = 0;
		while (from < p_digits.size() && p_digits[from] == '0') {
			from++;
		}
		digits = String::ascii(Span<char>(p_digits.ptr() + from, p_digits.size() - from));
	} else if (!_ron_to_decimal(p_digits, p_base, digits)) {
		r_error = "The number has more than 128 bits.";
		return false;
	}
	if (!p_suffix.is_empty()) {
		const RONIntegerType *type = nullptr;
		for (const RONIntegerType &candidate : _ron_integer_types) {
			if (p_suffix == candidate.suffix) {
				type = &candidate;
				break;
			}
		}
		if (type == nullptr) {
			r_error = vformat("\"%s\" is no ending of a number.", p_suffix);
			return false;
		}
		if (!_ron_is_at_most(digits, p_negative ? type->lowest : type->highest)) {
			r_error = vformat("The number does not fit into %s.", p_suffix);
			return false;
		}
	}
	if (_ron_is_at_most(digits, p_negative ? "9223372036854775808" : "9223372036854775807")) {
		uint64_t number = 0;
		for (int i = 0; i < digits.length(); i++) {
			number = number * 10 + uint64_t(digits[i] - '0');
		}
		r_value = int64_t(p_negative ? uint64_t(0) - number : number);
	} else {
		Dictionary big;
		big[RONMarks::BIG_INT] = p_negative ? "-" + digits : digits;
		r_value = big;
	}
	return true;
}
