/**************************************************************************/
/*  ron_scanner.cpp                                                       */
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

#include "ron_scanner.h"

#include "ron_marks.h"
#include "ron_number.h"

#include "core/math/math_defs.h"
#include "core/string/char_utils.h"
#include "core/variant/dictionary.h"

#include <cstring>

static bool _ron_is_space(char32_t p_char) {
	switch (p_char) {
		case ' ':
		case '\t':
		case '\n':
		case '\r':
		case 0x0B:
		case 0x0C:
		case 0x85:
		case 0x200E:
		case 0x200F:
		case 0x2028:
		case 0x2029:
			return true;
		default:
			return false;
	}
}

static bool _ron_is_name_start(char32_t p_char) {
	return is_ascii_alphabet_char(p_char) || p_char == '_' || (p_char >= 0x80 && is_unicode_identifier_start(p_char));
}

static bool _ron_is_name_char(char32_t p_char) {
	return is_ascii_alphanumeric_char(p_char) || p_char == '_' || (p_char >= 0x80 && is_unicode_identifier_continue(p_char));
}

// Of a name with `r#`.
static bool _ron_is_raw_name_char(char32_t p_char) {
	return p_char == '.' || p_char == '+' || p_char == '-' || _ron_is_name_char(p_char);
}

static bool _ron_is_code_point(uint32_t p_code) {
	return p_code <= 0x10FFFF && (p_code < 0xD800 || p_code > 0xDFFF);
}

/////////////////////////////////////////////////////////////////////////////
// Numbers.

bool RONScanner::_read_integer(RONToken &r_token, const LocalVector<char> &p_digits, int p_base, bool p_negative) {
	const int start = at.pos;
	if (_peek() == 'i' || _peek() == 'u') {
		while (_ron_is_name_char(_peek())) {
			_advance();
		}
	}
	const String suffix = String::utf32(Span(src + start, at.pos - start));
	String message;
	if (!RONNumber::to_integer(p_digits, p_base, suffix, p_negative, r_token.value, message)) {
		return fail(message, r_token);
	}
	return _end_number(r_token);
}

// No letter and no second point directly behind a number.
bool RONScanner::_end_number(const RONToken &p_token) {
	if (_ron_is_name_char(_peek()) || (_peek() == '.' && _peek(1) != '.')) {
		return fail(vformat("The number \"%s\" is not written right.", String::utf32(Span(src + p_token.from, at.pos + 1 - p_token.from))), p_token);
	}
	return true;
}

bool RONScanner::_read_number(RONToken &r_token) {
	r_token.kind = RONToken::NUMBER;
	const bool negative = _peek() == '-';
	if (negative || _peek() == '+') {
		_advance();
		if (_ron_is_name_start(_peek())) {
			const int start = at.pos;
			while (_ron_is_name_char(_peek())) {
				_advance();
			}
			const String word = String::utf32(Span(src + start, at.pos - start));
			if (word == "inf" || word == "inff32" || word == "inff64") {
				r_token.value = negative ? -Math::INF : Math::INF;
			} else if (word == "NaN" || word == "NaNf32" || word == "NaNf64") {
				r_token.value = Math::NaN;
			} else {
				return fail("A number is missing behind the sign.", r_token);
			}
			return true;
		}
	}

	LocalVector<char> digits;
	int base = 10;
	if (_peek() == '0') {
		const char32_t letter = _peek(1);
		base = letter == 'x' ? 16 : (letter == 'o' ? 8 : (letter == 'b' ? 2 : 10));
	}
	if (base != 10) {
		_advance();
		_advance();
		if (_peek() == '_') {
			return _fail("A number cannot begin with \"_\".");
		}
		while (_peek() == '_' || RONNumber::get_digit_value(_peek()) >= 0) {
			if (_peek() != '_') {
				if (RONNumber::get_digit_value(_peek()) >= base) {
					return _fail(vformat("\"%s\" is no digit of a number with base %d.", String::chr(_peek()), base));
				}
				digits.push_back(char(_peek()));
			}
			_advance();
		}
		if (digits.is_empty()) {
			return fail("The number has no digits.", r_token);
		}
		return _read_integer(r_token, digits, base, negative);
	}

	const auto read_digits = [&]() {
		while (_peek() == '_' || is_digit(_peek())) {
			if (_peek() != '_') {
				digits.push_back(char(_peek()));
			}
			_advance();
		}
	};
	if (_peek() == '_') {
		return _fail("A number cannot begin with \"_\".");
	}
	read_digits();
	bool whole = true;
	int64_t exponent = 0;
	if (_peek() == '.' && _peek(1) != '.') {
		whole = false;
		_advance();
		if (_peek() == '_') {
			return _fail("\"_\" cannot stand directly behind the point.");
		}
		const uint32_t before = digits.size();
		read_digits();
		exponent = -int64_t(digits.size() - before);
	}
	if (digits.is_empty()) {
		return fail("The number has no digits.", r_token);
	}
	if (_peek() == 'e' || _peek() == 'E') {
		whole = false;
		_advance();
		const bool minus = _peek() == '-';
		if (minus || _peek() == '+') {
			_advance();
		}
		int64_t written = 0;
		bool has_digit = false;
		while (_peek() == '_' || is_digit(_peek())) {
			if (_peek() != '_') {
				has_digit = true;
				// The limit is far above the length of any text, so it never changes the result.
				written = MIN(written * 10 + int64_t(_peek() - '0'), int64_t(1) << 40);
			}
			_advance();
		}
		if (!has_digit) {
			return fail("The exponent of the number has no digits.", r_token);
		}
		exponent += minus ? -written : written;
	}
	if (_peek() == 'f' && ((_peek(1) == '3' && _peek(2) == '2') || (_peek(1) == '6' && _peek(2) == '4'))) {
		whole = false;
		_advance();
		_advance();
		_advance();
	}
	if (whole) {
		return _read_integer(r_token, digits, 10, negative);
	}
	if (!_end_number(r_token)) {
		return false;
	}
	const double number = RONNumber::to_double(digits, exponent);
	r_token.value = negative ? -number : number;
	return true;
}

/////////////////////////////////////////////////////////////////////////////
// Texts, characters and bytes.

bool RONScanner::_read_hex(int p_count, uint32_t &r_value) {
	r_value = 0;
	for (int i = 0; i < p_count; i++) {
		const int digit = RONNumber::get_digit_value(_peek());
		if (digit < 0) {
			return _fail("A hexadecimal digit is missing.");
		}
		r_value = r_value * 16 + uint32_t(digit);
		_advance();
	}
	return true;
}

// Behind a backslash. `p_bytes`: for raw bytes, where `\xFF` is one byte (`r_is_byte`). `p_single`: for one character, where
// several `\x` cannot make one character together.
bool RONScanner::_read_escape(bool p_bytes, bool p_single, char32_t &r_char, bool &r_is_byte) {
	r_is_byte = false;
	const char32_t letter = _peek();
	switch (letter) {
		case '\'':
		case '"':
		case '\\':
			r_char = letter;
			break;
		case 'n':
			r_char = '\n';
			break;
		case 'r':
			r_char = '\r';
			break;
		case 't':
			r_char = '\t';
			break;
		case '0':
			r_char = 0;
			break;
		case 'x': {
			_advance();
			uint32_t code = 0;
			if (!_read_hex(2, code)) {
				return false;
			}
			if (p_bytes || code < 0x80) {
				r_char = code;
				r_is_byte = p_bytes;
				return true;
			}
			// The bytes of one character in UTF-8, each with its own `\x`.
			const int more = code >= 0xF0 && code <= 0xF4 ? 3 : (code >= 0xE0 && code < 0xF0 ? 2 : (code >= 0xC2 && code < 0xE0 ? 1 : 0));
			if (more == 0 || p_single) {
				return _fail("\"\\x\" above 7F is no character, write \"\\u{...}\".");
			}
			code &= uint32_t(0x3F) >> more;
			bool valid = true;
			for (int i = 0; i < more && valid; i++) {
				uint32_t part = 0;
				valid = _peek() == '\\' && _peek(1) == 'x';
				if (valid) {
					_advance();
					_advance();
					if (!_read_hex(2, part)) {
						return false;
					}
					valid = (part & 0xC0) == 0x80;
					code = (code << 6) | (part & 0x3F);
				}
			}
			if (!valid || !_ron_is_code_point(code) || (more == 2 && code < 0x800) || (more == 3 && code < 0x10000)) {
				return _fail("The bytes with \"\\x\" are no whole character, write \"\\u{...}\".");
			}
			r_char = code;
			return true;
		}
		case 'u': {
			_advance();
			if (_peek() != '{') {
				return _fail("\"{\" is missing behind \"\\u\".");
			}
			_advance();
			int count = 0;
			while (count < 6 && RONNumber::get_digit_value(_peek(count)) >= 0) {
				count++;
			}
			uint32_t code = 0;
			if (!_read_hex(MAX(count, 1), code)) {
				return false;
			}
			if (_peek() != '}') {
				return _fail("\"}\" is missing behind the 1 to 6 digits of \"\\u{\".");
			}
			if (!_ron_is_code_point(code)) {
				return _fail(vformat("\"\\u{%x}\" is no character.", code));
			}
			r_char = code;
			break;
		}
		default:
			return _fail(at.pos < len ? vformat("\"\\%s\" is not known in RON.", String::chr(letter)) : String("The text has no end."));
	}
	_advance();
	return true;
}

void RONScanner::_put(char32_t p_char, bool p_bytes) {
	if (!p_bytes) {
		characters.push_back(p_char);
	} else if (p_char < 0x80) {
		bytes.push_back(uint8_t(p_char));
	} else if (p_char < 0x800) {
		bytes.push_back(uint8_t(0xC0 | (p_char >> 6)));
		bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	} else if (p_char < 0x10000) {
		bytes.push_back(uint8_t(0xE0 | (p_char >> 12)));
		bytes.push_back(uint8_t(0x80 | ((p_char >> 6) & 0x3F)));
		bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	} else {
		bytes.push_back(uint8_t(0xF0 | (p_char >> 18)));
		bytes.push_back(uint8_t(0x80 | ((p_char >> 12) & 0x3F)));
		bytes.push_back(uint8_t(0x80 | ((p_char >> 6) & 0x3F)));
		bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	}
}

bool RONScanner::_finish_quoted(RONToken &r_token, bool p_bytes) {
	if (p_bytes) {
		r_token.kind = RONToken::BYTES;
		r_token.value = Vector<uint8_t>(bytes);
		return true;
	}
	r_token.kind = RONToken::TEXT;
	String result;
	result.append_utf32_unchecked(Span<char32_t>(characters.ptr(), characters.size()));
	r_token.value = result;
	return true;
}

// At the quote.
bool RONScanner::_read_quoted(RONToken &r_token, bool p_bytes) {
	_advance();
	characters.clear();
	bytes.clear();
	while (at.pos < len) {
		const char32_t c = _peek();
		if (c == '"') {
			_advance();
			return _finish_quoted(r_token, p_bytes);
		}
		if (c != '\\') {
			_put(c, p_bytes);
			_advance();
			continue;
		}
		_advance();
		if (_peek() == '\n' || (_peek() == '\r' && _peek(1) == '\n')) {
			// The line goes on in the next one.
			while (_peek() == ' ' || _peek() == '\t' || _peek() == '\n' || _peek() == '\r') {
				_advance();
			}
			continue;
		}
		char32_t escaped = 0;
		bool is_byte = false;
		if (!_read_escape(p_bytes, false, escaped, is_byte)) {
			return false;
		}
		if (is_byte) {
			bytes.push_back(uint8_t(escaped));
		} else if (escaped == 0 && !p_bytes) {
			return fail("A text in Godot cannot hold the character 0.", r_token);
		} else {
			_put(escaped, p_bytes);
		}
	}
	return fail("The text has no closing quote.", r_token);
}

// At the first `#` or the quote, behind `r` or `br`.
bool RONScanner::_read_raw_quoted(RONToken &r_token, bool p_bytes) {
	int hashes = 0;
	while (_peek() == '#') {
		hashes++;
		_advance();
	}
	if (_peek() != '"') {
		return fail("A quote is missing behind \"r#\".", r_token);
	}
	_advance();
	characters.clear();
	bytes.clear();
	while (at.pos < len) {
		const char32_t c = _peek();
		_advance();
		if (c != '"') {
			_put(c, p_bytes);
			continue;
		}
		int found = 0;
		while (found < hashes && _peek() == '#') {
			found++;
			_advance();
		}
		if (found == hashes) {
			return _finish_quoted(r_token, p_bytes);
		}
		_put('"', p_bytes);
		for (int i = 0; i < found; i++) {
			_put('#', p_bytes);
		}
	}
	return fail(hashes == 0 ? String("The text has no closing quote.") : vformat("The text has no closing quote with %d \"#\" behind it.", hashes), r_token);
}

bool RONScanner::_read_character(RONToken &r_token) {
	_advance();
	char32_t c = _peek();
	if (at.pos >= len) {
		return fail("The character has no closing quote.", r_token);
	}
	if (c == '\'' && _peek(1) != '\'') {
		return fail("There is no character between the quotes.", r_token);
	}
	_advance();
	if (c == '\\') {
		bool is_byte = false;
		if (!_read_escape(false, true, c, is_byte)) {
			return false;
		}
	}
	if (_peek() != '\'') {
		return fail("A character is one letter in single quotes. A text needs double quotes.", r_token);
	}
	_advance();
	if (c == 0) {
		return fail("A text in Godot cannot hold the character 0.", r_token);
	}
	Dictionary character;
	character[RONMarks::CHARACTER] = String::chr(c);
	r_token.kind = RONToken::CHARACTER;
	r_token.value = character;
	return true;
}

// `b'a'`, a number from 0 to 255.
bool RONScanner::_read_byte(RONToken &r_token) {
	_advance();
	_advance();
	char32_t c = _peek();
	const bool is_ascii = c > 0 && c < 0x80;
	_advance();
	if (c == '\\') {
		bool is_byte = false;
		if (_peek() == 'u') {
			return _fail("\"\\u\" is not allowed in a byte.");
		}
		if (!_read_escape(true, true, c, is_byte)) {
			return false;
		}
	}
	if (!is_ascii || _peek() != '\'') {
		return fail("A byte is one letter of ASCII in single quotes, or \"\\x\" with two digits.", r_token);
	}
	_advance();
	r_token.kind = RONToken::NUMBER;
	r_token.value = int64_t(c);
	return true;
}

/////////////////////////////////////////////////////////////////////////////
// Names and the rest.

bool RONScanner::_read_name(RONToken &r_token) {
	r_token.kind = RONToken::NAME;
	r_token.raw = _peek() == 'r' && _peek(1) == '#';
	if (r_token.raw) {
		_advance();
		_advance();
	}
	const int start = at.pos;
	while (r_token.raw ? _ron_is_raw_name_char(_peek()) : _ron_is_name_char(_peek())) {
		_advance();
	}
	const int count = at.pos - start;
	r_token.name = names.get(src + start, count, [&]() { return String::utf32(Span(src + start, count)); });
	if (r_token.raw) {
		return true;
	}
	if (_peek() == '-' || _peek() == '+' || (_peek() == '.' && _peek(1) != '.')) {
		while (_ron_is_raw_name_char(_peek())) {
			_advance();
		}
		return fail(vformat("A name with \".\", \"+\" or \"-\" needs \"r#\" in front: r#%s.", String::utf32(Span(src + start, at.pos - start))), r_token);
	}

	const String &name = r_token.name;
	if (name == "true" || name == "false") {
		r_token.kind = RONToken::BOOLEAN;
		r_token.value = name == "true";
	} else if (name == "None") {
		r_token.kind = RONToken::NONE;
	} else if (name == "inf" || name == "inff32" || name == "inff64") {
		r_token.kind = RONToken::NUMBER;
		r_token.value = Math::INF;
	} else if (name == "NaN" || name == "NaNf32" || name == "NaNf64") {
		r_token.kind = RONToken::NUMBER;
		r_token.value = Math::NaN;
	}
	return true;
}

void RONScanner::_advance() {
	if (at.pos < len) {
		if (src[at.pos] == '\n') {
			at.line++;
			at.line_start = at.pos + 1;
		}
		at.pos++;
	}
}

bool RONScanner::skip_space() {
	while (true) {
		while (_ron_is_space(_peek())) {
			_advance();
		}
		if (_peek() != '/') {
			return true;
		}
		if (_peek(1) == '/') {
			while (at.pos < len && _peek() != '\n') {
				_advance();
			}
		} else if (_peek(1) == '*') {
			const int line = at.line;
			const int column = at.pos - at.line_start + 1;
			int open = 0; // A comment can hold others.
			do {
				if (at.pos >= len) {
					return fail("The comment has no \"*/\".", line, column);
				}
				const bool opens = _peek() == '/' && _peek(1) == '*';
				if (opens || (_peek() == '*' && _peek(1) == '/')) {
					open += opens ? 1 : -1;
					_advance();
				}
				_advance();
			} while (open > 0);
		} else {
			return _fail("A comment begins with \"//\" or \"/*\".");
		}
	}
}

bool RONScanner::is_next(char32_t p_char) {
	return skip_space() && _peek() == p_char;
}

bool RONScanner::next(RONToken &r_token) {
	r_token = RONToken();
	// A mistake can come from is_next() too.
	if (!skip_space() || !error.is_empty()) {
		return false;
	}
	r_token.from = at.pos;
	r_token.to = at.pos;
	r_token.line = at.line;
	r_token.column = at.pos - at.line_start + 1;
	if (at.pos >= len) {
		return true;
	}

	const char32_t c = _peek();
	const char32_t second = _peek(1);
	bool valid = true;
	if (c == '"') {
		valid = _read_quoted(r_token, false);
	} else if (c == '\'') {
		valid = _read_character(r_token);
	} else if (c == 'b' && second == '"') {
		_advance();
		valid = _read_quoted(r_token, true);
	} else if (c == 'b' && second == '\'') {
		valid = _read_byte(r_token);
	} else if (c == 'b' && second == 'r' && (_peek(2) == '"' || _peek(2) == '#')) {
		_advance();
		_advance();
		valid = _read_raw_quoted(r_token, true);
	} else if (c == 'r' && (second == '"' || (second == '#' && !_ron_is_raw_name_char(_peek(2))))) {
		_advance();
		valid = _read_raw_quoted(r_token, false);
	} else if (c == '.' && second == '.') {
		r_token.kind = RONToken::RANGE;
		r_token.inclusive = _peek(2) == '=';
		_advance();
		_advance();
		if (r_token.inclusive) {
			_advance();
		}
	} else if (is_digit(c) || c == '+' || c == '-' || c == '.') {
		valid = _read_number(r_token);
	} else if (_ron_is_name_start(c)) {
		valid = _read_name(r_token);
	} else if (c > 0 && c < 0x80 && strchr("()[]{}:,#!=", int(c)) != nullptr) {
		r_token.kind = RONToken::SIGN;
		r_token.sign = c;
		_advance();
	} else {
		return _fail(vformat("\"%s\" cannot stand here.", String::chr(c)));
	}
	r_token.to = at.pos;
	at.piece_end = at.pos;
	return valid;
}

String RONScanner::describe(const RONToken &p_token) const {
	if (p_token.kind == RONToken::END) {
		return "the end of the text";
	}
	constexpr int MAX_LENGTH = 24;
	const int count = p_token.to - p_token.from;
	return "\"" + String::utf32(Span(src + p_token.from, MIN(count, MAX_LENGTH))) + (count > MAX_LENGTH ? "...\"" : "\"");
}

bool RONScanner::fail(const String &p_message, int p_line, int p_column) {
	if (error.is_empty()) {
		error = p_message;
		error_line = p_line;
		error_column = p_column;
	}
	return false;
}

RONScanner::RONScanner(const String &p_text) {
	text = p_text;
	src = text.ptr();
	len = text.length();
	if (_peek() == 0xFEFF) {
		at.pos = 1; // The mark some editors write at the start of a file.
		at.line_start = 1;
	}
}
