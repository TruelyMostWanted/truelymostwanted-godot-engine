/**************************************************************************/
/*  record_scan.h                                                         */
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

#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "core/typedefs.h"

#include <string.h>

// Scanners shared by the record readers (#597): numbers and bytes straight from the window's memory, no String.
namespace RecordScan {

// A 64-bit hash of the bytes (two 32-bit hashes with different seeds): a set of ids of a file without String keys.
inline uint64_t hash64(const char *p_bytes, size_t p_length) {
	return (uint64_t(hash_murmur3_buffer(p_bytes, int(p_length))) << 32) | hash_murmur3_buffer(p_bytes, int(p_length), 0x9E3779B9u);
}

// `-?` and 1 to 18 digits. False for anything else (the caller takes the generic path).
inline bool parse_int(const char *p_begin, const char *p_end, int64_t &r_value) {
	const char *p = p_begin;
	const bool negative = p < p_end && *p == '-';
	if (negative) {
		p++;
	}
	const ptrdiff_t digits = p_end - p;
	if (digits < 1 || digits > 18) {
		return false;
	}
	int64_t value = 0;
	for (; p < p_end; p++) {
		const unsigned digit = unsigned(*p) - '0';
		if (digit > 9) {
			return false;
		}
		value = value * 10 + digit;
	}
	r_value = negative ? -value : value;
	return true;
}

// `-?digits[.digits][e[+-]digits]` whose value is exact in a double without a big-number step: at most 15 digits and a
// decimal exponent of at most 22 (the exact fast path of Clinger's algorithm, correctly rounded). False otherwise.
inline bool parse_float(const char *p_begin, const char *p_end, double &r_value) {
	static const double powers[23] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
	const char *p = p_begin;
	const bool negative = p < p_end && *p == '-';
	if (negative) {
		p++;
	}
	int64_t mantissa = 0;
	int digits = 0;
	int fraction = 0;
	bool seen_digit = false;
	while (p < p_end && unsigned(*p) - '0' <= 9) {
		mantissa = mantissa * 10 + (*p - '0');
		digits++;
		seen_digit = true;
		p++;
		if (digits > 15) {
			return false;
		}
	}
	if (p < p_end && *p == '.') {
		p++;
		bool seen_fraction = false;
		while (p < p_end && unsigned(*p) - '0' <= 9) {
			mantissa = mantissa * 10 + (*p - '0');
			digits++;
			fraction++;
			seen_fraction = true;
			p++;
			if (digits > 15) {
				return false;
			}
		}
		if (!seen_fraction) {
			return false;
		}
	}
	if (!seen_digit) {
		return false;
	}
	int exponent = 0;
	if (p < p_end && (*p == 'e' || *p == 'E')) {
		p++;
		const bool exponent_negative = p < p_end && *p == '-';
		if (p < p_end && (*p == '-' || *p == '+')) {
			p++;
		}
		const char *exponent_start = p;
		while (p < p_end && unsigned(*p) - '0' <= 9 && p - exponent_start < 4) {
			exponent = exponent * 10 + (*p - '0');
			p++;
		}
		if (p == exponent_start) {
			return false;
		}
		exponent = exponent_negative ? -exponent : exponent;
	}
	if (p != p_end) {
		return false;
	}
	const int net = exponent - fraction;
	if (net < -22 || net > 22) {
		return false;
	}
	const double value = net < 0 ? double(mantissa) / powers[-net] : double(mantissa) * powers[net];
	r_value = negative ? -value : value;
	return true;
}

// The next '"' or '\\' at or after `p_begin`, or `p_end`.
inline const char *find_quote_or_escape(const char *p_begin, const char *p_end) {
	const char *quote = (const char *)memchr(p_begin, '"', p_end - p_begin);
	const char *stop = quote != nullptr ? quote : p_end;
	const char *escape = (const char *)memchr(p_begin, '\\', stop - p_begin);
	return escape != nullptr ? escape : stop;
}

// The first byte at or after `p_begin` that is `p_a`, `p_b` or `p_c`, or `p_end` (8 bytes at a time).
inline const char *find_any_of_3(const char *p_begin, const char *p_end, char p_a, char p_b, char p_c) {
	constexpr uint64_t ONES = 0x0101010101010101ULL;
	constexpr uint64_t HIGHS = 0x8080808080808080ULL;
	const uint64_t mask_a = ONES * uint8_t(p_a);
	const uint64_t mask_b = ONES * uint8_t(p_b);
	const uint64_t mask_c = ONES * uint8_t(p_c);
	const char *p = p_begin;
	// Most cells are short: the first bytes one by one, the long rest 8 at a time.
	const char *short_end = p_end - p_begin > 6 ? p_begin + 6 : p_end;
	while (p < short_end) {
		if (*p == p_a || *p == p_b || *p == p_c) {
			return p;
		}
		p++;
	}
	while (p_end - p >= 8) {
		uint64_t word;
		memcpy(&word, p, 8);
		const uint64_t xa = word ^ mask_a;
		const uint64_t xb = word ^ mask_b;
		const uint64_t xc = word ^ mask_c;
		if ((((xa - ONES) & ~xa) | ((xb - ONES) & ~xb) | ((xc - ONES) & ~xc)) & HIGHS) {
			break; // A byte of this word matches: the loop below finds it.
		}
		p += 8;
	}
	while (p < p_end && *p != p_a && *p != p_b && *p != p_c) {
		p++;
	}
	return p;
}

// The 4 hex digits at `p_begin` (JSON \uXXXX), or -1.
inline int hex4(const char *p_begin) {
	int value = 0;
	for (int i = 0; i < 4; i++) {
		const char c = p_begin[i];
		value <<= 4;
		if (c >= '0' && c <= '9') {
			value |= c - '0';
		} else if (c >= 'a' && c <= 'f') {
			value |= c - 'a' + 10;
		} else if (c >= 'A' && c <= 'F') {
			value |= c - 'A' + 10;
		} else {
			return -1;
		}
	}
	return value;
}

// Appends the code point as UTF-8 (at most 4 bytes) and returns the end of what was written.
inline char *put_utf8(char *p_out, uint32_t p_code) {
	if (p_code < 0x80) {
		*p_out++ = char(p_code);
	} else if (p_code < 0x800) {
		*p_out++ = char(0xC0 | (p_code >> 6));
		*p_out++ = char(0x80 | (p_code & 0x3F));
	} else if (p_code < 0x10000) {
		*p_out++ = char(0xE0 | (p_code >> 12));
		*p_out++ = char(0x80 | ((p_code >> 6) & 0x3F));
		*p_out++ = char(0x80 | (p_code & 0x3F));
	} else {
		*p_out++ = char(0xF0 | (p_code >> 18));
		*p_out++ = char(0x80 | ((p_code >> 12) & 0x3F));
		*p_out++ = char(0x80 | ((p_code >> 6) & 0x3F));
		*p_out++ = char(0x80 | (p_code & 0x3F));
	}
	return p_out;
}

// Appends [p_begin, p_end) to the vector.
inline void append(LocalVector<char> &r_out, const char *p_begin, const char *p_end) {
	const uint32_t old_size = r_out.size();
	r_out.resize(old_size + uint32_t(p_end - p_begin));
	memcpy(r_out.ptr() + old_size, p_begin, p_end - p_begin);
}

// The text between the quotes of a string with the escapes \" \ \b \f \n \r \t \uXXXX (and \/ if `p_slash`) decoded into
// `r_out`. False for any other escape: the generic parser decides.
inline bool unescape(const char *p_begin, const char *p_end, bool p_slash, LocalVector<char> &r_out) {
	const char *p = p_begin;
	while (p < p_end) {
		const char *start = p;
		while (p < p_end && *p != '\\') {
			p++;
		}
		append(r_out, start, p);
		if (p >= p_end) {
			break;
		}
		if (++p >= p_end) {
			return false;
		}
		const char escape = *p++;
		char decoded[4];
		int length = 1;
		switch (escape) {
			case '"':
			case '\\':
				decoded[0] = escape;
				break;
			case '/':
				if (!p_slash) {
					return false;
				}
				decoded[0] = '/';
				break;
			case 'b':
				decoded[0] = '\b';
				break;
			case 'f':
				decoded[0] = '\f';
				break;
			case 'n':
				decoded[0] = '\n';
				break;
			case 'r':
				decoded[0] = '\r';
				break;
			case 't':
				decoded[0] = '\t';
				break;
			case 'u': {
				if (p + 4 > p_end) {
					return false;
				}
				const int code = hex4(p);
				if (code <= 0 || (code >= 0xD800 && code <= 0xDFFF)) {
					return false;
				}
				p += 4;
				length = int(put_utf8(decoded, uint32_t(code)) - decoded);
				break;
			}
			default:
				return false;
		}
		append(r_out, decoded, decoded + length);
	}
	return true;
}

// The value of a `key = value` or `key: value` line of INI, YAML or TOML, when it is one of the plain forms every reader
// of the format reads the same way (numbers, true, false, quoted text, plain words); GENERIC for anything else.
struct Value {
	enum Kind {
		TEXT,
		ARENA_TEXT,
		INT,
		FLOAT,
		BOOL,
		NIL,
		GENERIC
	};
	enum Syntax {
		INI,
		YAML,
		TOML
	};
	Kind kind = GENERIC;
	const char *text = nullptr;
	// ARENA_TEXT: the offset in the arena.
	int64_t integer = 0;
	uint32_t length = 0;
	double number = 0;
};

inline bool is_letter(char p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z');
}

inline bool is_word_char(char p_c) {
	return is_letter(p_c) || (p_c >= '0' && p_c <= '9') || p_c == '_';
}

// Reserved words of YAML and INI that are no plain text (any case): true, false, null, yes, no, on, off, y, n, nan, inf, inf_neg.
inline bool is_reserved_word(const char *p_begin, const char *p_end) {
	const size_t length = size_t(p_end - p_begin);
	if (length == 0 || length > 7) {
		return false;
	}
	char lower[8];
	for (size_t i = 0; i < length; i++) {
		const char c = p_begin[i];
		lower[i] = (c >= 'A' && c <= 'Z') ? char(c + 32) : c;
	}
	switch (lower[0]) {
		case 't':
			return length == 4 && memcmp(lower, "true", 4) == 0;
		case 'f':
			return length == 5 && memcmp(lower, "false", 5) == 0;
		case 'y':
			return length == 1 || (length == 3 && memcmp(lower, "yes", 3) == 0);
		case 'n':
			return length == 1 || (length == 2 && lower[1] == 'o') || (length == 3 && memcmp(lower, "nan", 3) == 0) || (length == 4 && memcmp(lower, "null", 4) == 0);
		case 'o':
			return (length == 2 && lower[1] == 'n') || (length == 3 && memcmp(lower, "off", 3) == 0);
		case 'i':
			return (length == 3 && memcmp(lower, "inf", 3) == 0) || (length == 7 && memcmp(lower, "inf_neg", 7) == 0);
		default:
			return false;
	}
}

// Byte classes of plain keys and words: WORD (letters, digits, '_'), DASH, SPACE, DOT.
struct ByteClasses {
	enum : uint8_t {
		WORD = 1,
		DASH = 2,
		SPACE = 4,
		DOT = 8
	};
	uint8_t flags[256];
	constexpr ByteClasses() :
			flags() {
		for (int c = 0; c < 256; c++) {
			const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
			flags[c] = uint8_t((word ? WORD : 0) | (c == '-' ? DASH : 0) | (c == ' ' ? SPACE : 0) | (c == '.' ? DOT : 0));
		}
	}
};
inline constexpr ByteClasses byte_classes;

inline Value classify(const char *p_begin, const char *p_end, Value::Syntax p_syntax, LocalVector<char> &r_arena) {
	Value value;
	const size_t length = size_t(p_end - p_begin);
	if (length == 0) {
		if (p_syntax == Value::INI) {
			value.kind = Value::TEXT;
			value.text = p_begin;
		}
		return value;
	}
	const char c = *p_begin;
	if (c == '"') {
		if (length < 2 || p_end[-1] != '"' || (length > 2 && p_begin[1] == '"')) {
			return value;
		}
		const char *inner = p_begin + 1;
		const char *inner_end = p_end - 1;
		const char *stop = find_quote_or_escape(inner, inner_end);
		if (stop == inner_end) {
			value.kind = Value::TEXT;
			value.text = inner;
			value.length = uint32_t(inner_end - inner);
		} else if (*stop == '\\') {
			const uint32_t offset = r_arena.size();
			if (!unescape(inner, inner_end, p_syntax != Value::TOML, r_arena)) {
				r_arena.resize(offset);
				return value;
			}
			value.kind = Value::ARENA_TEXT;
			value.integer = offset;
			value.length = r_arena.size() - offset;
		}
		return value;
	}
	if (c == '\'') {
		if (p_syntax == Value::INI || length < 2 || p_end[-1] != '\'' || (length > 2 && p_begin[1] == '\'') || memchr(p_begin + 1, '\'', length - 2) != nullptr) {
			return value;
		}
		value.kind = Value::TEXT;
		value.text = p_begin + 1;
		value.length = uint32_t(length - 2);
		return value;
	}
	if ((c >= '0' && c <= '9') || c == '-') {
		const char *digits = p_begin + (c == '-' ? 1 : 0);
		if (p_syntax != Value::INI && digits + 1 < p_end && digits[0] == '0' && digits[1] >= '0' && digits[1] <= '9') {
			return value; // Leading zeros: octal or an error in YAML and TOML.
		}
		if (parse_int(p_begin, p_end, value.integer)) {
			value.kind = Value::INT;
		} else if ((p_syntax != Value::YAML || (memchr(p_begin, 'e', length) == nullptr && memchr(p_begin, 'E', length) == nullptr)) && parse_float(p_begin, p_end, value.number)) {
			value.kind = Value::FLOAT;
		}
		return value;
	}
	if (length == 4 && memcmp(p_begin, "true", 4) == 0) {
		value.kind = Value::BOOL;
		value.integer = 1;
		return value;
	}
	if (length == 5 && memcmp(p_begin, "false", 5) == 0) {
		value.kind = Value::BOOL;
		return value;
	}
	if (length == 4 && memcmp(p_begin, "null", 4) == 0) {
		if (p_syntax == Value::INI) {
			value.kind = Value::NIL;
		}
		return value;
	}
	if (is_letter(c) && p_syntax != Value::TOML) {
		if (p_syntax == Value::INI) {
			for (const char *p = p_begin; p < p_end; p++) {
				const char d = *p;
				if (byte_classes.flags[uint8_t(d)] == 0) {
					return value;
				}
			}
		} else if (find_any_of_3(p_begin, p_end, ':', '#', '\t') != p_end) {
			return value; // A ':' , a comment or a tab: the YAML parser decides.
		}
		if (!is_reserved_word(p_begin, p_end)) {
			value.kind = Value::TEXT;
			value.text = p_begin;
			value.length = uint32_t(length);
		}
	}
	return value;
}

} // namespace RecordScan
