/**************************************************************************/
/*  ron_scanner.h                                                         */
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

#include "core/io/key_cache.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// One piece of a RON text: a single value, a name, a bracket or another sign. Between two pieces stand only white space and
// comments. `from` and `to` are its place in the text.
struct RONToken {
	enum Kind {
		END,
		NAME, // `hp`, `Enemy`, `r#max-hp`, and `Some`.
		TEXT,
		CHARACTER, // `value` is the small dictionary with its mark.
		NUMBER, // int, float, or the small dictionary of a number over 64 bits.
		BYTES,
		BOOLEAN,
		NONE,
		RANGE, // `..` or `..=`.
		SIGN, // One of `()[]{}:,#!=`.
	};
	Kind kind = END;
	int from = 0;
	int to = 0;
	int line = 1;
	int column = 1;
	Variant value;
	String name; // Of a NAME, and of a word such as `true`, `None` or `inf`: a field may be called so too.
	bool raw = false; // The name is written with `r#`.
	bool inclusive = false; // A RANGE with `=`.
	char32_t sign = 0;

	bool is_sign(char32_t p_sign) const { return kind == SIGN && sign == p_sign; }
	bool is_value() const { return kind == TEXT || kind == CHARACTER || kind == NUMBER || kind == BYTES || kind == BOOLEAN || kind == NONE; }
};

// Reads the pieces of a RON text one after the other (#3192), by the grammar of RON 0.12.3. Internal, not bound.
class RONScanner {
public:
	struct State {
		int pos = 0;
		int line = 1;
		int line_start = 0;
		int piece_end = 0; // Of the last piece.
	};

private:
	String text; // Keeps `src` alive.
	const char32_t *src = nullptr;
	int len = 0;
	State at;
	KeyCache names;
	LocalVector<char32_t> characters; // Of the text that is read.
	LocalVector<uint8_t> bytes;

	String error;
	int error_line = 0;
	int error_column = 0;

	char32_t _peek(int p_offset = 0) const { return at.pos + p_offset < len ? src[at.pos + p_offset] : 0; }
	void _advance();
	bool _fail(const String &p_message) { return fail(p_message, at.line, at.pos - at.line_start + 1); }

	bool _read_hex(int p_count, uint32_t &r_value);
	bool _read_escape(bool p_bytes, bool p_single, char32_t &r_char, bool &r_is_byte);
	void _put(char32_t p_char, bool p_bytes);
	bool _finish_quoted(RONToken &r_token, bool p_bytes);
	bool _read_quoted(RONToken &r_token, bool p_bytes);
	bool _read_raw_quoted(RONToken &r_token, bool p_bytes);
	bool _read_character(RONToken &r_token);
	bool _read_byte(RONToken &r_token);
	bool _read_name(RONToken &r_token);
	bool _read_number(RONToken &r_token);
	bool _read_integer(RONToken &r_token, const LocalVector<char> &p_digits, int p_base, bool p_negative);
	bool _end_number(const RONToken &p_token);

public:
	// Skips white space and comments. False when a comment has no end.
	bool skip_space();
	// The next piece; END behind the last one. False on a mistake, which the get_error methods tell.
	bool next(RONToken &r_token);
	// Whether the next piece, behind white space and comments, begins with `p_char`.
	bool is_next(char32_t p_char);
	// Whether `..` stands directly behind the piece, without white space.
	bool is_range_behind(const RONToken &p_token) const { return p_token.to + 1 < len && src[p_token.to] == '.' && src[p_token.to + 1] == '.'; }

	State get_state() const { return at; }
	void set_state(const State &p_state) { at = p_state; }

	String get_text(int p_from, int p_to) const { return String::utf32(Span(src + p_from, p_to - p_from)); }
	// The piece as an error shows it.
	String describe(const RONToken &p_token) const;

	// Keeps the first mistake; always false.
	bool fail(const String &p_message, int p_line, int p_column);
	bool fail(const String &p_message, const RONToken &p_token) { return fail(p_message, p_token.line, p_token.column); }
	String get_error() const { return error; }
	int get_error_line() const { return error_line; }
	int get_error_column() const { return error_column; }

	explicit RONScanner(const String &p_text);
};
