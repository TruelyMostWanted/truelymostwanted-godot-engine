/**************************************************************************/
/*  toon_data_syntax_highlighter.cpp                                      */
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

#include "toon_data_syntax_highlighter.h"

#include "toon_text.h"

#include "core/string/char_utils.h"

// What the line above leaves for the next ones: the rows of a table have their own separator, and only a table with a name per row
// has names in them. Bits: 0 to 1 the separator + 1 (0: no table), 2 a name per row, from 3 on the spaces in front of a row + 1
// (0: the first row comes now).
static constexpr int STATE_SEPARATOR = 3;
static constexpr int STATE_KEYED = 4;
static constexpr int STATE_INDENT_SHIFT = 3;
static constexpr char32_t SEPARATORS[] = { ',', '\t', '|' };

void TOONSyntaxHighlighter::_color_value(const String &p_line, int p_from, int p_to, Dictionary &r_colors) const {
	if (p_from >= p_to) {
		return;
	}
	const char32_t *src = p_line.ptr();
	const String value = p_to - p_from <= 5 ? p_line.substr(p_from, p_to - p_from) : String(); // Only for the three words.
	bool whole = false;
	if (src[p_from] == '"') {
		_set_color(r_colors, p_from, colors.string);
	} else if (value == "true" || value == "false" || value == "null") {
		_set_color(r_colors, p_from, colors.keyword);
	} else if (TOONText::is_number(src, p_from, p_to, whole)) {
		_set_color(r_colors, p_from, colors.number);
	} else {
		_set_color(r_colors, p_from, colors.text);
	}
}

void TOONSyntaxHighlighter::_color_cells(const String &p_line, int p_from, int p_to, char32_t p_separator, Dictionary &r_colors) const {
	LocalVector<Vector2i> cells;
	TOONText::split_cells(p_line.ptr(), p_from, p_to, p_separator, cells);
	for (const Vector2i &cell : cells) {
		_color_value(p_line, cell.x, cell.y, r_colors);
		_set_color(r_colors, cell.y, colors.symbol);
	}
}

// `items[3]{id,position{x,y}}:`, the names, the number and the signs between them.
void TOONSyntaxHighlighter::_color_header(const String &p_line, int p_from, int p_to, Dictionary &r_colors) const {
	const char32_t *src = p_line.ptr();
	int at = TOONText::find_unquoted(src, p_from, p_to, '[', '[');
	if (at > p_from) {
		_set_color(r_colors, p_from, colors.member);
	}
	_set_color(r_colors, at, colors.symbol);
	at++;
	_set_color(r_colors, at, colors.number);
	while (at < p_to && is_digit(src[at])) {
		at++;
	}
	_set_color(r_colors, at, colors.symbol);
	bool in_name = false;
	bool in_quotes = false;
	for (at = TOONText::find_unquoted(src, at, p_to, '{', '{'); at < p_to; at++) {
		const char32_t c = src[at];
		const bool is_sign = !in_quotes && (c == '{' || c == '}' || c == ',' || c == '|' || c == '\t' || c == ':');
		if (is_sign == in_name) {
			in_name = !is_sign;
			_set_color(r_colors, at, in_name ? colors.member : colors.symbol);
		}
		if (c == '"') {
			in_quotes = !in_quotes;
		} else if (c == '\\' && in_quotes) {
			at++;
		}
	}
}

int TOONSyntaxHighlighter::_highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const {
	const char32_t *src = p_line.ptr();
	int start = 0;
	int end = p_line.length();
	const auto skip_spaces = [&](int p_from) {
		while (p_from < end && src[p_from] == ' ') {
			p_from++;
		}
		return p_from;
	};
	start = skip_spaces(0);
	while (end > start && src[end - 1] == ' ') {
		end--;
	}
	if (start >= end) {
		return p_state;
	}
	if (src[start] == '#') {
		_set_color(r_colors, start, colors.comment);
		return p_state;
	}
	// The name in front of a colon; gives where its value starts.
	const auto color_name = [&]() {
		const int colon = TOONText::find_unquoted(src, start, end, ':', ':');
		if (colon >= end) {
			return start;
		}
		_set_color(r_colors, start, colors.member);
		_set_color(r_colors, colon, colors.symbol);
		return skip_spaces(colon + 1);
	};

	const int row_indent = (p_state >> STATE_INDENT_SHIFT) - 1;
	if (p_state != 0 && start > 0 && (row_indent < 0 || row_indent == start)) {
		const bool is_keyed = p_state & STATE_KEYED;
		const int separator = p_state & STATE_SEPARATOR;
		_color_cells(p_line, is_keyed ? color_name() : start, end, SEPARATORS[separator - 1], r_colors);
		return separator | (is_keyed ? STATE_KEYED : 0) | ((start + 1) << STATE_INDENT_SHIFT);
	}

	if (src[start] == '-' && (start + 1 == end || src[start + 1] == ' ')) {
		_set_color(r_colors, start, colors.symbol);
		start = skip_spaces(start + 1);
	}
	if (!TOONText::is_header(src, start, end)) {
		_color_value(p_line, color_name(), end, r_colors);
		return 0;
	}
	TOONText::Header header;
	String error;
	int error_at = 0;
	const bool is_valid = TOONText::read_header(src, start, end, header, error, error_at);
	_color_header(p_line, start, is_valid ? header.content : end, r_colors);
	if (!is_valid) {
		return 0;
	}
	_color_cells(p_line, header.content, end, header.separator, r_colors);
	if (header.fields.is_empty() || header.count == 0) {
		return 0;
	}
	const int separator = header.separator == '|' ? 3 : (header.separator == '\t' ? 2 : 1);
	return separator | (header.is_keyed ? STATE_KEYED : 0);
}
