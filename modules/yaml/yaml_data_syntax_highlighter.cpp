/**************************************************************************/
/*  yaml_data_syntax_highlighter.cpp                                      */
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

#include "yaml_data_syntax_highlighter.h"

void YAMLSyntaxHighlighter::_setup(CodeHighlighter *p_highlighter) {
	// Quoted strings end with the line, so an apostrophe in a plain value (`title: Don't`) colors one line at most.
	p_highlighter->add_color_region("\"", "\"", colors.string, true);
	p_highlighter->add_color_region("'", "'", colors.string, true);

	// YAML 1.2 core schema.
	for (const char *keyword : { "true", "True", "TRUE", "false", "False", "FALSE", "null", "Null", "NULL" }) {
		p_highlighter->add_keyword_color(keyword, colors.keyword);
	}

	p_highlighter->add_color_region("#", "", colors.comment, true);
}

int YAMLSyntaxHighlighter::_find_key(const String &p_line, int &r_start, bool &r_section) const {
	// Indentation and sequence items (`- `) before the key.
	const int length = p_line.length();
	int start = 0;
	while (start < length && (p_line[start] == ' ' || p_line[start] == '\t' || (p_line[start] == '-' && (start + 1 == length || p_line[start + 1] == ' ')))) {
		start++;
	}
	if (start >= length || p_line[start] == '#') {
		return -1;
	}
	// `key:` ends at the first colon followed by a space or the end of the line.
	for (int i = start; i < length; i++) {
		if (p_line[i] == '#' && p_line[i - 1] == ' ') {
			return -1;
		}
		if (p_line[i] == ':' && (i + 1 == length || p_line[i + 1] == ' ' || p_line[i + 1] == '\t')) {
			r_start = start;
			r_section = false;
			return i;
		}
	}
	return -1;
}
