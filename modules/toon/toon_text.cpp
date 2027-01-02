/**************************************************************************/
/*  toon_text.cpp                                                         */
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

#include "toon_text.h"

#include "core/io/file_access.h"
#include "core/io/key_cache.h"
#include "core/io/number_text.h"
#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

/////////////////////////////////////////////////////////////////////////////
// The parts of one line.

// The closing quotation mark of the one at `p_from`, `p_to` when there is none.
static int _toon_quote_end(const char32_t *p_src, int p_from, int p_to) {
	for (int i = p_from + 1; i < p_to; i++) {
		if (p_src[i] == '\\') {
			i++;
		} else if (p_src[i] == '"') {
			return i;
		}
	}
	return p_to;
}

static String _toon_text(const char32_t *p_src, int p_from, int p_to) {
	return String::utf32_unchecked(Span<char32_t>(p_src + p_from, p_to - p_from));
}

static bool _toon_line_error(const String &p_message, int p_at, String &r_error, int &r_error_at) {
	r_error = p_message;
	r_error_at = p_at;
	return false;
}

int TOONText::find_unquoted(const char32_t *p_src, int p_from, int p_to, char32_t p_first, char32_t p_second) {
	for (int i = p_from; i < p_to; i++) {
		const char32_t c = p_src[i];
		if (c == p_first || c == p_second) {
			return i;
		}
		if (c == '"') {
			i = _toon_quote_end(p_src, i, p_to);
		}
	}
	return p_to;
}

void TOONText::split_cells(const char32_t *p_src, int p_from, int p_to, char32_t p_separator, LocalVector<Vector2i> &r_cells) {
	r_cells.clear();
	if (p_from >= p_to) {
		return;
	}
	int from = p_from;
	while (true) {
		const int separator = find_unquoted(p_src, from, p_to, p_separator, p_separator);
		int to = separator;
		while (from < to && p_src[from] == ' ') {
			from++;
		}
		while (to > from && p_src[to - 1] == ' ') {
			to--;
		}
		r_cells.push_back(Vector2i(from, to));
		if (separator >= p_to) {
			return;
		}
		from = separator + 1;
	}
}

bool TOONText::read_quoted(const char32_t *p_src, int p_from, int p_to, String &r_text, String &r_error, int &r_error_at) {
	const int end = _toon_quote_end(p_src, p_from, p_to);
	if (end >= p_to) {
		return _toon_line_error("The text has no closing quotation mark.", p_from, r_error, r_error_at);
	}
	if (end + 1 != p_to) {
		return _toon_line_error("Something stands behind the closing quotation mark. A quotation mark inside a text is written \\\".", end + 1, r_error, r_error_at);
	}
	r_text = String();
	int from = p_from + 1; // Of the part that is not copied yet.
	for (int i = from; i < end; i++) {
		if (p_src[i] != '\\') {
			continue;
		}
		r_text += _toon_text(p_src, from, i);
		const int escape = i;
		i++; // Never the end: the closing mark is no part of an escape.
		switch (p_src[i]) {
			case '\\':
			case '"':
				r_text += p_src[i];
				break;
			case 'n':
				r_text += '\n';
				break;
			case 'r':
				r_text += '\r';
				break;
			case 't':
				r_text += '\t';
				break;
			case 'u': {
				uint32_t code = 0;
				for (int digit = 0; digit < 4; digit++) {
					i++;
					if (i >= end || !is_hex_digit(p_src[i])) {
						return _toon_line_error("Four hexadecimal digits have to follow \\u.", escape, r_error, r_error_at);
					}
					code = code * 16 + uint32_t(is_digit(p_src[i]) ? p_src[i] - '0' : (p_src[i] | 0x20) - 'a' + 10);
				}
				if (code >= 0xD800 && code <= 0xDFFF) {
					return _toon_line_error("Half of a surrogate pair is no character. Write the character itself.", escape, r_error, r_error_at);
				}
				if (code == 0) {
					return _toon_line_error("A String cannot hold the character \\u0000.", escape, r_error, r_error_at);
				}
				r_text += char32_t(code);
			} break;
			default:
				return _toon_line_error("Only \\\\, \\\", \\n, \\r, \\t and \\u with four digits may follow a backslash in quotation marks.", escape, r_error, r_error_at);
		}
		from = i + 1;
	}
	r_text += _toon_text(p_src, from, end);
	return true;
}

bool TOONText::is_number(const char32_t *p_src, int p_from, int p_to, bool &r_whole) {
	const auto skip_digits = [&](int &r_at) {
		const int from = r_at;
		while (r_at < p_to && is_digit(p_src[r_at])) {
			r_at++;
		}
		return r_at > from;
	};
	int at = p_from + (p_src[p_from] == '-' ? 1 : 0);
	const int first = at;
	if (!skip_digits(at) || (p_src[first] == '0' && at > first + 1)) {
		return false;
	}
	r_whole = at == p_to;
	if (at < p_to && p_src[at] == '.') {
		at++;
		if (!skip_digits(at)) {
			return false;
		}
	}
	if (at < p_to && (p_src[at] == 'e' || p_src[at] == 'E')) {
		at++;
		if (at < p_to && (p_src[at] == '+' || p_src[at] == '-')) {
			at++;
		}
		if (!skip_digits(at)) {
			return false;
		}
	}
	return at == p_to;
}

// The field list of a header. `r_at` is the opening brace, then the character behind the closing one.
static bool _toon_read_fields(const char32_t *p_src, int &r_at, int p_to, int p_depth, TOONText::Header &r_header, String &r_error, int &r_error_at) {
	const int open = r_at;
	if (p_depth > TOONText::MAX_FIELD_DEPTH) {
		return _toon_line_error(vformat("More than %d levels of fields in one table header.", TOONText::MAX_FIELD_DEPTH), open, r_error, r_error_at);
	}
	r_header.group_depth = MAX(r_header.group_depth, p_depth);
	HashSet<String> names;
	r_at++;
	while (true) {
		while (r_at < p_to && p_src[r_at] == ' ') {
			r_at++;
		}
		const int from = r_at;
		char32_t c = 0;
		for (; r_at < p_to; r_at++) {
			c = p_src[r_at];
			if (c == '"') {
				r_at = _toon_quote_end(p_src, r_at, p_to);
			} else if (c == ',' || c == '\t' || c == '|' || c == '{' || c == '}') {
				break;
			}
		}
		if (r_at >= p_to) {
			return _toon_line_error("The list of fields has no closing brace.", open, r_error, r_error_at);
		}
		if (c != '{' && c != '}' && c != r_header.separator) {
			return _toon_line_error("The fields need the separator that stands behind the number in the brackets, a comma when there is none.", r_at, r_error, r_error_at);
		}
		int to = r_at;
		while (to > from && p_src[to - 1] == ' ') {
			to--;
		}
		if (to == from) {
			return _toon_line_error("A field has no name.", from, r_error, r_error_at);
		}
		if (c == '{' && to != r_at) {
			return _toon_line_error("No space may stand between a name and its brace.", to, r_error, r_error_at);
		}
		TOONText::Field field;
		if (p_src[from] != '"') {
			field.name = _toon_text(p_src, from, to);
		} else if (!TOONText::read_quoted(p_src, from, to, field.name, r_error, r_error_at)) {
			return false;
		}
		if (names.has(field.name)) {
			return _toon_line_error(vformat("The field \"%s\" stands twice in the header.", field.name), from, r_error, r_error_at);
		}
		names.insert(field.name);
		field.is_group = c == '{';
		const uint32_t index = r_header.fields.size();
		r_header.fields.push_back(field);
		if (field.is_group) {
			if (!_toon_read_fields(p_src, r_at, p_to, p_depth + 1, r_header, r_error, r_error_at)) {
				return false;
			}
			while (r_at < p_to && p_src[r_at] == ' ') {
				r_at++;
			}
			c = r_at < p_to ? p_src[r_at] : 0;
			if (c != '}' && c != r_header.separator) {
				return _toon_line_error("A separator or a closing brace has to follow here.", r_at, r_error, r_error_at);
			}
		} else {
			r_header.cell_count++;
		}
		r_header.fields[index].end = r_header.fields.size();
		r_at++;
		if (c == '}') {
			return true;
		}
	}
}

bool TOONText::is_header(const char32_t *p_src, int p_from, int p_to) {
	const int at = find_unquoted(p_src, p_from, p_to, '[', ':');
	return at < p_to && p_src[at] == '[' && find_unquoted(p_src, at, p_to, ':', ':') < p_to;
}

bool TOONText::read_header(const char32_t *p_src, int p_from, int p_to, Header &r_header, String &r_error, int &r_error_at) {
	r_header = Header();
	const int bracket = find_unquoted(p_src, p_from, p_to, '[', '[');
	if (bracket > p_from) {
		if (p_src[bracket - 1] == ' ' || p_src[bracket - 1] == '\t') {
			return _toon_line_error("No space may stand between a name and its bracket.", bracket - 1, r_error, r_error_at);
		}
		r_header.has_key = true;
		if (p_src[p_from] != '"') {
			r_header.key = _toon_text(p_src, p_from, bracket);
		} else if (!read_quoted(p_src, p_from, bracket, r_header.key, r_error, r_error_at)) {
			return false;
		}
	}
	int at = bracket + 1;
	r_header.count_span.x = at;
	for (; at < p_to && is_digit(p_src[at]); at++) {
		const int64_t digit = int64_t(p_src[at] - '0');
		r_header.count = r_header.count > (INT64_MAX - digit) / 10 ? INT64_MAX : r_header.count * 10 + digit;
	}
	r_header.count_span.y = at;
	const int digits = r_header.count_span.y - r_header.count_span.x;
	if (digits == 0 || (digits > 1 && p_src[bracket + 1] == '0')) {
		return _toon_line_error("The brackets need the number of rows, without a sign or a leading zero.", bracket + 1, r_error, r_error_at);
	}
	if (at < p_to && p_src[at] == ':') {
		r_header.is_keyed = true;
		at++;
	}
	if (at < p_to && (p_src[at] == '\t' || p_src[at] == '|')) {
		r_header.separator = p_src[at];
		at++;
	}
	if (at >= p_to || p_src[at] != ']') {
		return _toon_line_error("Only a colon and then a tab or a | may stand behind the number in the brackets.", at, r_error, r_error_at);
	}
	at++;
	if (at < p_to && p_src[at] == '{') {
		if (!_toon_read_fields(p_src, at, p_to, 1, r_header, r_error, r_error_at)) {
			return false;
		}
	} else if (r_header.is_keyed) {
		return _toon_line_error("A table with a name per row needs its fields in braces.", at, r_error, r_error_at);
	}
	if (at >= p_to || p_src[at] != ':') {
		return _toon_line_error("A colon has to follow here.", at, r_error, r_error_at);
	}
	at++;
	while (at < p_to && p_src[at] == ' ') {
		at++;
	}
	if (at < p_to && !r_header.fields.is_empty()) {
		return _toon_line_error("Nothing may stand behind the colon of a table, its rows follow on their own lines.", at, r_error, r_error_at);
	}
	r_header.content = at;
	return true;
}

/////////////////////////////////////////////////////////////////////////////
// The parser.

namespace {

struct TOONTextParser {
	// A line that is neither empty nor a comment.
	struct Line {
		bool valid = false; // False behind the last line.
		int number = 0;
		int begin = 0;
		int start = 0; // Behind the indentation, in a list item behind its `- `.
		int end = 0; // Without the line break and the spaces in front of it.
		int depth = 0;
	};

	const char32_t *src = nullptr;
	int len = 0;
	int pos = 0;
	int line_number = 0;
	Line line; // The next one to read.
	int last_line = 0; // The number of the one before.

	// The depth of the rows of the outermost list, -1 outside of a list: no empty line is allowed in it.
	int list_depth = -1;

	TOONText::ParseOptions options;
	TOONText::ParseResult *result = nullptr;
	LocalVector<Vector2i> cells;
	KeyCache key_cache;

	bool fail_line(const String &p_message, int p_line, int p_column) {
		result->error = ERR_PARSE_ERROR;
		result->message = p_message;
		result->line = p_line;
		result->column = p_column;
		return false;
	}

	bool fail(const String &p_message, int p_at) {
		return fail_line(p_message, line.number, p_at - line.begin + 1);
	}

	// Models like to put their answer between two lines of three backticks.
	bool is_code_fence() const {
		return line.end - line.start >= 3 && src[line.start] == '`' && src[line.start + 1] == '`' && src[line.start + 2] == '`';
	}

	// For a line that is no TOON at its place.
	bool fail_line_or_fence(const String &p_message) {
		return fail(is_code_fence() ? "The line is a code fence. Load only the lines between the two fences." : p_message, line.start);
	}

	bool fail_too_deep() {
		return fail("The line is indented too far, it belongs to nothing above it.", line.start);
	}

	void warn(const String &p_message, int p_line) {
		result->warning_count++;
		if (result->warning_count <= TOONText::MAX_WARNINGS) {
			result->warnings.push_back(vformat("Line %d: %s", p_line, p_message));
		}
	}

	bool check_level(int p_level) {
		return p_level <= TOONText::MAX_DEPTH || fail(vformat("The file is nested deeper than %d levels.", TOONText::MAX_DEPTH), line.start);
	}

	bool advance();
	bool read_value(int p_from, int p_to, Variant &r_value);
	bool read_number(int p_from, int p_to, bool p_whole, Variant &r_value);
	bool read_key(int p_from, int p_to, const Dictionary &p_object, String &r_key);
	bool parse_root();
	bool parse_object(int p_depth, int p_level, Dictionary &r_object, PackedInt32Array *r_lines, bool p_top = false);
	bool parse_field(int p_depth, int p_level, Dictionary &r_object, bool p_top, String &r_key);
	bool parse_list(const TOONText::Header &p_header, int p_depth, int p_level, Variant &r_value, PackedInt32Array *r_lines);
	bool parse_item(int p_depth, int p_level, Variant &r_value);
	bool parse_row(const TOONText::Header &p_header, int p_from, Dictionary &r_record);
	bool build_record(const TOONText::Header &p_header, uint32_t &r_field, uint32_t p_end, uint32_t &r_cell, Dictionary &r_record);
	void set_record_lines();
};

// The next line that is neither empty nor a comment.
bool TOONTextParser::advance() {
	last_line = line.number;
	line.valid = false;
	int empty_line = 0;
	while (pos < len) {
		line.begin = pos;
		while (pos < len && src[pos] != '\n') {
			pos++;
		}
		line.end = pos;
		pos++;
		line_number++;
		if (line.end > line.begin && src[line.end - 1] == '\r') {
			line.end--;
		}
		while (line.end > line.begin && src[line.end - 1] == ' ') {
			line.end--;
		}
		line.start = line.begin;
		while (line.start < line.end && src[line.start] == ' ') {
			line.start++;
		}
		if (line.start == line.end) {
			if (empty_line == 0) {
				empty_line = line_number;
			}
			continue;
		}
		if (src[line.start] == '#') {
			continue;
		}
		line.number = line_number;
		if (src[line.start] == '\t') {
			return fail("The line is indented with a tab. TOON allows only spaces.", line.start);
		}
		const int spaces = line.start - line.begin;
		if (spaces > 0 && result->indent_width == 0) {
			result->indent_width = spaces;
		}
		line.depth = spaces > 0 ? spaces / result->indent_width : 0;
		if (spaces > 0 && spaces % result->indent_width != 0) {
			return fail(vformat("The line is indented by %d spaces, but a level of this file has %d.", spaces, result->indent_width), line.start);
		}
		if (empty_line > 0 && list_depth >= 0 && line.depth >= list_depth) {
			return fail_line("An empty line stands inside a list. Only a comment may stand there.", empty_line, 1);
		}
		line.valid = true;
		return true;
	}
	return true;
}

// Whether a whole number above 64 bits comes back with other digits when its float is written again. Our own writer gives such
// numbers too: `100000000000000000000` is the float 1e20.
static bool _toon_loses_digits(const String &p_number, double p_value) {
	const String digits = String::num_scientific(Math::abs(p_value)).get_slicec('e', 0).replace(".", "");
	return p_number.trim_prefix("-").rstrip("0") != digits.rstrip("0");
}

bool TOONTextParser::read_number(int p_from, int p_to, bool p_whole, Variant &r_value) {
	if (p_whole) {
		const bool negative = src[p_from] == '-';
		const uint64_t limit = uint64_t(INT64_MAX) + (negative ? 1 : 0);
		uint64_t value = 0;
		bool fits = true;
		for (int i = p_from + (negative ? 1 : 0); i < p_to && fits; i++) {
			const uint64_t digit = uint64_t(src[i] - '0');
			fits = value <= (limit - digit) / 10;
			value = value * 10 + digit;
		}
		if (fits) {
			r_value = negative ? int64_t(0 - value) : int64_t(value);
			return true;
		}
	}
	const String number = _toon_text(src, p_from, p_to);
	double value = 0.0;
	if (!NumberText::to_float(number, value)) {
		return fail("The number is too large for a float.", p_from);
	}
	if (p_whole && _toon_loses_digits(number, value)) {
		warn(vformat("The whole number %s is too large for 64 bits, it was rounded.", number), line.number);
	}
	r_value = value == 0.0 ? 0.0 : value; // `-0.0` is 0.
	return true;
}

// One value without the spaces around it. Nothing at all is an empty text.
bool TOONTextParser::read_value(int p_from, int p_to, Variant &r_value) {
	if (p_from >= p_to) {
		r_value = String();
		return true;
	}
	const char32_t c = src[p_from];
	if (c == '"') {
		String text;
		String error;
		int error_at = 0;
		if (!TOONText::read_quoted(src, p_from, p_to, text, error, error_at)) {
			return fail(error, error_at);
		}
		r_value = text;
		return true;
	}
	bool whole = false;
	if ((is_digit(c) || c == '-') && TOONText::is_number(src, p_from, p_to, whole)) {
		return read_number(p_from, p_to, whole, r_value);
	}
	const String text = _toon_text(src, p_from, p_to);
	if (c == 't' && text == "true") {
		r_value = true;
	} else if (c == 'f' && text == "false") {
		r_value = false;
	} else if (c == 'n' && text == "null") {
		r_value = Variant();
	} else {
		r_value = text;
	}
	return true;
}

// The name in front of a colon. Any text is allowed, `p_object` must not have it yet.
bool TOONTextParser::read_key(int p_from, int p_to, const Dictionary &p_object, String &r_key) {
	int to = p_to;
	while (to > p_from && src[to - 1] == ' ') {
		to--;
	}
	if (to > p_from && src[p_from] == '"') {
		String error;
		int error_at = 0;
		if (!TOONText::read_quoted(src, p_from, to, r_key, error, error_at)) {
			return fail(error, error_at);
		}
	} else {
		r_key = key_cache.get(src + p_from, to - p_from, [&]() { return _toon_text(src, p_from, to); });
	}
	return !p_object.has(r_key) || fail(vformat("The name \"%s\" stands twice.", r_key), p_from);
}

bool TOONTextParser::parse_root() {
	result->data = Dictionary();
	if (len > 0 && src[0] == 0xFEFF) {
		pos = 1;
	}
	if (!advance()) {
		return false;
	}
	if (!line.valid) {
		return true;
	}
	result->value_line = line.number;
	if (is_code_fence()) {
		return fail_line_or_fence(String());
	}
	if (line.depth > 0) {
		return fail_too_deep();
	}
	const Line first = line;
	if (src[first.start] == '[' && TOONText::is_header(src, first.start, first.end)) {
		TOONText::Header header;
		String error;
		int error_at = 0;
		if (!TOONText::read_header(src, first.start, first.end, header, error, error_at)) {
			return fail(error, error_at);
		}
		if (!parse_list(header, 0, 1, result->data, &result->record_lines)) {
			return false;
		}
		result->top = header.is_keyed ? TOONText::ParseResult::TOP_KEYED_TABLE : TOONText::ParseResult::TOP_LIST;
	} else if (first.end - first.start == 2 && src[first.start] == '[' && src[first.start + 1] == ']') {
		result->data = Array();
		result->top = TOONText::ParseResult::TOP_LIST;
		if (!advance()) {
			return false;
		}
	} else if (TOONText::find_unquoted(src, first.start, first.end, ':', ':') < first.end) {
		Dictionary object;
		result->data = object;
		result->top = TOONText::ParseResult::TOP_ENTRIES;
		return parse_object(0, 1, object, nullptr, true);
	} else {
		result->top = TOONText::ParseResult::TOP_VALUE;
		if (!read_value(first.start, first.end, result->data) || !advance()) {
			return false;
		}
		// Several lines are no value: then the first one has no colon.
		return !line.valid || fail_line("The line has no colon. A name and a colon stand in front of each value.", first.number, 1);
	}
	return !line.valid || fail_line_or_fence("Nothing may follow a list without a name. Give the list a name, or remove the line.");
}

// The `name: value` lines of one depth. The caller has checked that there is one, or it stays empty.
bool TOONTextParser::parse_object(int p_depth, int p_level, Dictionary &r_object, PackedInt32Array *r_lines, bool p_top) {
	if (!check_level(p_level)) {
		return false;
	}
	while (line.valid && line.depth == p_depth) {
		const int first_line = line.number;
		String key;
		if (!parse_field(p_depth, p_level, r_object, p_top, key)) {
			return false;
		}
		if (r_lines != nullptr) {
			r_lines->push_back(first_line);
		}
		if (p_top) {
			result->entries.push_back({ key, first_line, last_line });
		}
	}
	return !line.valid || line.depth < p_depth || fail_too_deep();
}

bool TOONTextParser::parse_field(int p_depth, int p_level, Dictionary &r_object, bool p_top, String &r_key) {
	const int colon = TOONText::find_unquoted(src, line.start, line.end, ':', ':');
	if (colon >= line.end) {
		return fail_line_or_fence("The line has no colon. A name and a colon stand in front of each value.");
	}
	const auto get_lines = [&]() -> PackedInt32Array * {
		const bool is_records = p_top && (options.record_name.is_empty() ? r_object.is_empty() : r_key == options.record_name);
		return is_records ? &result->record_lines : nullptr;
	};
	if (TOONText::is_header(src, line.start, line.end)) {
		TOONText::Header header;
		String error;
		int error_at = 0;
		if (!TOONText::read_header(src, line.start, line.end, header, error, error_at)) {
			return fail(error, error_at);
		}
		if (!header.has_key) {
			return fail("The list needs a name here.", line.start);
		}
		if (r_object.has(header.key)) {
			return fail(vformat("The name \"%s\" stands twice.", header.key), line.start);
		}
		r_key = header.key;
		Variant value;
		if (!parse_list(header, p_depth, p_level + 1, value, get_lines())) {
			return false;
		}
		r_object[r_key] = value;
		return true;
	}
	if (!read_key(line.start, colon, r_object, r_key)) {
		return false;
	}
	int from = colon + 1;
	while (from < line.end && src[from] == ' ') {
		from++;
	}
	if (from >= line.end) {
		Dictionary object;
		if (!advance() || (line.valid && line.depth > p_depth && !parse_object(p_depth + 1, p_level + 1, object, get_lines()))) {
			return false;
		}
		r_object[r_key] = object;
		return true;
	}
	Variant value;
	if (line.end - from == 2 && src[from] == '[' && src[from + 1] == ']') {
		value = Array();
	} else if (!read_value(from, line.end, value)) {
		return false;
	}
	r_object[r_key] = value;
	return advance();
}

// What stands below a header at `p_depth`, or behind it on its line.
bool TOONTextParser::parse_list(const TOONText::Header &p_header, int p_depth, int p_level, Variant &r_value, PackedInt32Array *r_lines) {
	// The records of a table and their groups are levels too.
	if (!check_level(p_level + p_header.group_depth)) {
		return false;
	}
	if (result->separator == 0) {
		result->separator = p_header.separator;
	}
	const int header_line = line.number;
	const int header_column = p_header.count_span.x - line.begin;
	const String count_text = _toon_text(src, p_header.count_span.x, p_header.count_span.y);
	const bool is_table = !p_header.fields.is_empty();
	const char *unit = is_table ? "row" : "item";
	int64_t count = 0;
	Array list;
	Dictionary table;
	if (p_header.content < line.end) {
		unit = "value";
		TOONText::split_cells(src, p_header.content, line.end, p_header.separator, cells);
		for (const Vector2i &cell : cells) {
			Variant value;
			if (!read_value(cell.x, cell.y, value)) {
				return false;
			}
			list.push_back(value);
		}
		count = list.size();
		if (!advance()) {
			return false;
		}
	} else {
		if (!advance()) {
			return false;
		}
		const int depth = p_depth + 1;
		const bool is_outermost = list_depth < 0;
		if (is_outermost) {
			list_depth = depth;
		}
		for (; line.valid && line.depth == depth; count++) {
			if (r_lines != nullptr) {
				r_lines->push_back(line.number);
			}
			if (!is_table) {
				Variant item;
				if (!parse_item(depth, p_level + 1, item)) {
					return false;
				}
				list.push_back(item);
				continue;
			}
			Dictionary record;
			if (p_header.is_keyed) {
				const int colon = TOONText::find_unquoted(src, line.start, line.end, ':', ':');
				if (colon >= line.end) {
					return fail("The row has no name. A name and a colon stand in front of its values.", line.start);
				}
				String key;
				if (!read_key(line.start, colon, table, key) || !parse_row(p_header, colon + 1, record)) {
					return false;
				}
				table[key] = record;
			} else {
				const int at = TOONText::find_unquoted(src, line.start, line.end, p_header.separator, ':');
				if (at < line.end && src[at] == ':') {
					return fail("The line is no row of the table. A text with a colon needs quotation marks.", at);
				}
				if (!parse_row(p_header, line.start, record)) {
					return false;
				}
				list.push_back(record);
			}
			if (!advance()) {
				return false;
			}
		}
		if (is_outermost) {
			list_depth = -1;
		}
	}
	if (line.valid && line.depth > p_depth) {
		return fail_too_deep();
	}
	if (p_header.is_keyed) {
		r_value = table;
	} else {
		r_value = list;
	}
	if (count == p_header.count) {
		return true;
	}
	const String message = vformat("The header says %s %s%s, but %d %s.", count_text, unit, p_header.count == 1 ? "" : "s", count, count == 1 ? "follows" : "follow");
	if (options.check_counts) {
		return fail_line(message, header_line, header_column + 1);
	}
	warn(message, header_line);
	return true;
}

// One line of a list that starts with `- `, with the lines below it.
bool TOONTextParser::parse_item(int p_depth, int p_level, Variant &r_value) {
	if (src[line.start] != '-' || (line.end - line.start > 1 && src[line.start + 1] != ' ')) {
		return fail("The line is no item of the list. Each item starts with a hyphen and a space.", line.start);
	}
	int from = line.start + 1;
	while (from < line.end && src[from] == ' ') {
		from++;
	}
	if (from >= line.end) {
		r_value = Dictionary();
		return advance();
	}
	if (line.end - from == 2 && src[from] == '[' && src[from + 1] == ']') {
		r_value = Array();
		return advance();
	}
	if (src[from] == '[' && TOONText::is_header(src, from, line.end)) {
		TOONText::Header header;
		String error;
		int error_at = 0;
		if (!TOONText::read_header(src, from, line.end, header, error, error_at)) {
			return fail(error, error_at);
		}
		if (!header.fields.is_empty()) {
			return fail("A table without a name can only stand at the top of the file.", from);
		}
		return parse_list(header, p_depth, p_level, r_value, nullptr);
	}
	if (TOONText::find_unquoted(src, from, line.end, ':', ':') >= line.end) {
		return read_value(from, line.end, r_value) && advance();
	}
	// The first field stands behind the hyphen, as if it had a line of its own one level deeper.
	line.start = from;
	line.depth = p_depth + 1;
	Dictionary object;
	if (!parse_object(p_depth + 1, p_level, object, nullptr)) {
		return false;
	}
	r_value = object;
	return true;
}

// The values of one row, from `p_from` to the end of the line.
bool TOONTextParser::parse_row(const TOONText::Header &p_header, int p_from, Dictionary &r_record) {
	TOONText::split_cells(src, p_from, line.end, p_header.separator, cells);
	if (cells.size() != p_header.cell_count) {
		return fail(vformat("The row has %d value%s, but the header names %d field%s.", cells.size(), cells.size() == 1 ? "" : "s", p_header.cell_count, p_header.cell_count == 1 ? "" : "s"), line.start);
	}
	uint32_t field = 0;
	uint32_t cell = 0;
	return build_record(p_header, field, p_header.fields.size(), cell, r_record);
}

bool TOONTextParser::build_record(const TOONText::Header &p_header, uint32_t &r_field, uint32_t p_end, uint32_t &r_cell, Dictionary &r_record) {
	while (r_field < p_end) {
		const TOONText::Field &field = p_header.fields[r_field];
		r_field++;
		if (field.is_group) {
			Dictionary group;
			if (!build_record(p_header, r_field, field.end, r_cell, group)) {
				return false;
			}
			r_record[field.name] = group;
			continue;
		}
		const Vector2i cell = cells[r_cell];
		r_cell++;
		Variant value;
		if (!read_value(cell.x, cell.y, value)) {
			return false;
		}
		r_record[field.name] = value;
	}
	return true;
}

// Which lines belong to the records, once the whole file is read.
void TOONTextParser::set_record_lines() {
	if (result->top == TOONText::ParseResult::TOP_KEYED_TABLE) {
		const Array keys = Dictionary(result->data).keys();
		for (int i = 0; i < keys.size(); i++) {
			result->entries.push_back({ keys[i], result->record_lines[i], result->record_lines[i] });
		}
	}
	if (result->entries.is_empty()) {
		return;
	}
	if (!options.record_name.is_empty()) {
		if (result->top == TOONText::ParseResult::TOP_KEYED_TABLE) {
			result->record_lines.clear();
		}
		for (const TOONText::TopEntry &entry : result->entries) {
			if (entry.key == options.record_name) {
				result->value_line = entry.first_line;
				return;
			}
		}
		return;
	}
	if (result->entries.size() == 1 && Dictionary(result->data)[result->entries[0].key].get_type() == Variant::ARRAY) {
		return; // The lines of that list.
	}
	result->record_lines.clear();
	for (const TOONText::TopEntry &entry : result->entries) {
		result->record_lines.push_back(entry.first_line);
	}
}

} // namespace

Error TOONText::parse(const String &p_text, const ParseOptions &p_options, ParseResult &r_result) {
	r_result = ParseResult();
	TOONTextParser parser;
	parser.src = p_text.ptr();
	parser.len = p_text.length();
	parser.options = p_options;
	parser.result = &r_result;
	if (!parser.parse_root()) {
		r_result.data = Variant();
		r_result.entries.clear();
		r_result.record_lines.clear();
		r_result.value_line = 0;
		return r_result.error;
	}
	parser.set_record_lines();
	if (r_result.warning_count > MAX_WARNINGS) {
		r_result.warnings.push_back(vformat("%d more", r_result.warning_count - MAX_WARNINGS));
	}
	return OK;
}

// The first byte that is no UTF-8, -1 when all are. A zero counts too: a String ends there.
static int64_t _toon_find_bad_utf8(const uint8_t *p_bytes, int64_t p_size) {
	int64_t i = 0;
	while (i < p_size) {
		const uint8_t c = p_bytes[i];
		if (c < 0x80) {
			if (c == 0) {
				return i;
			}
			i++;
			continue;
		}
		const int more = c >= 0xC2 && c <= 0xDF ? 1 : ((c & 0xF0) == 0xE0 ? 2 : (c >= 0xF0 && c <= 0xF4 ? 3 : 0));
		if (more == 0 || i + more >= p_size) {
			return i;
		}
		// The second byte is limited: no longer form than needed, no surrogates, nothing above U+10FFFF.
		const uint8_t low = c == 0xE0 ? 0xA0 : (c == 0xF0 ? 0x90 : 0x80);
		const uint8_t high = c == 0xED ? 0x9F : (c == 0xF4 ? 0x8F : 0xBF);
		if (p_bytes[i + 1] < low || p_bytes[i + 1] > high) {
			return i;
		}
		for (int j = 2; j <= more; j++) {
			if ((p_bytes[i + j] & 0xC0) != 0x80) {
				return i;
			}
		}
		i += more + 1;
	}
	return -1;
}

Error TOONText::read_file(const String &p_path, String &r_text, ParseResult &r_result) {
	r_result = ParseResult();
	r_text = String();
	const auto fail = [&](Error p_error, const String &p_message) {
		r_result.error = p_error;
		r_result.message = p_message;
		return p_error;
	};
	Error error = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &error);
	if (file.is_null()) {
		return fail(error == OK ? ERR_CANT_OPEN : error, vformat("Cannot open \"%s\".", p_path));
	}
	const uint64_t size = file->get_length();
	if (size > uint64_t(MAX_FILE_SIZE)) {
		return fail(ERR_OUT_OF_MEMORY, "The file is larger than 256 MiB.");
	}
	Vector<uint8_t> bytes;
	bytes.resize(size);
	if (file->get_buffer(bytes.ptrw(), size) != size) {
		return fail(ERR_FILE_CANT_READ, vformat("Cannot read \"%s\".", p_path));
	}
	const int64_t bad = _toon_find_bad_utf8(bytes.ptr(), bytes.size());
	if (bad >= 0) {
		r_result.line = 1;
		for (int64_t i = 0; i < bad; i++) {
			r_result.line += bytes[i] == '\n' ? 1 : 0;
		}
		return fail(ERR_PARSE_ERROR, "The file is not UTF-8. Save it with this encoding.");
	}
	if (size > 0) {
		r_text.append_utf8((const char *)bytes.ptr(), size);
	}
	return OK;
}
