/**************************************************************************/
/*  toml_data_syntax_highlighter.cpp                                      */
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

#include "toml_data_syntax_highlighter.h"

void TOMLSyntaxHighlighter::_setup(CodeHighlighter *p_highlighter) {
	// Multi-line strings first; basic and literal strings end with the line.
	p_highlighter->add_color_region("\"\"\"", "\"\"\"", colors.string);
	p_highlighter->add_color_region("'''", "'''", colors.string);
	p_highlighter->add_color_region("\"", "\"", colors.string, true);
	p_highlighter->add_color_region("'", "'", colors.string, true);

	p_highlighter->add_keyword_color("true", colors.keyword);
	p_highlighter->add_keyword_color("false", colors.keyword);
	p_highlighter->add_keyword_color("inf", colors.keyword);
	p_highlighter->add_keyword_color("nan", colors.keyword);

	p_highlighter->add_color_region("#", "", colors.comment, true);
}

int TOMLSyntaxHighlighter::_find_key(const String &p_line, int &r_start, bool &r_section) const {
	int start = 0;
	while (start < p_line.length() && (p_line[start] == ' ' || p_line[start] == '\t')) {
		start++;
	}
	if (start >= p_line.length() || p_line[start] == '#') {
		return -1;
	}
	r_start = start;
	// `[table]` and `[[array.of.tables]]` at the start of a line; otherwise `key = value`.
	r_section = p_line[start] == '[';
	if (r_section) {
		const String close = p_line.substr(start, 2) == "[[" ? "]]" : "]";
		const int end = p_line.find(close, start);
		return end < 0 ? -1 : end + close.length();
	}
	int end = p_line.find("=", start);
	if (end < 0) {
		return -1;
	}
	while (end > start && (p_line[end - 1] == ' ' || p_line[end - 1] == '\t')) {
		end--;
	}
	return end;
}
