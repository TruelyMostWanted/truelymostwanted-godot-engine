/**************************************************************************/
/*  key_value_scanner.cpp                                                 */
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

#include "key_value_scanner.h"

#include "core/io/resource_tree_mapper.h"

String KeyValueScanner::decode_key(const String &p_key) {
	const String key = p_key.strip_edges();
	if (key.begins_with("\"")) {
		const Variant parsed = ResourceTreeMapper::ini_text_to_value(key);
		if (parsed.get_type() == Variant::STRING) {
			return parsed;
		}
	}
	return key;
}

KeyValueScanner::Kind KeyValueScanner::classify(const String &p_line, bool p_first, String &r_name, String &r_value, String &r_error) {
	String line = p_line.strip_edges();
	if (p_first && !line.is_empty() && line[0] == 0xFEFF) {
		line = line.substr(1).strip_edges();
	}
	if (line.is_empty() || line[0] == ';' || line[0] == '#') {
		return KIND_SKIP;
	}
	if (line[0] == '[') {
		if (!line.ends_with("]")) {
			r_error = "']' expected.";
			return KIND_ERROR;
		}
		r_name = line.substr(1, line.length() - 2).strip_edges();
		return KIND_SECTION;
	}
	const int equal = line.find_char('=');
	if (equal <= 0) {
		r_error = "'key=value' expected.";
		return KIND_ERROR;
	}
	r_name = decode_key(line.substr(0, equal));
	r_value = line.substr(equal + 1);
	return KIND_ENTRY;
}

KeyValueScanner::Kind KeyValueScanner::classify_bytes(const char *p_begin, const char *p_end, const char *&r_name, const char *&r_name_end) {
	const char *begin = p_begin;
	const char *end = p_end;
	while (begin < end && uint8_t(*begin) <= ' ') {
		begin++;
	}
	if (begin == end || *begin == ';' || *begin == '#') {
		return KIND_SKIP;
	}
	if (*begin == '[') {
		const char *stop = end;
		while (stop > begin && uint8_t(stop[-1]) <= ' ') {
			stop--;
		}
		if (stop - begin < 2 || stop[-1] != ']') {
			return KIND_SLOW;
		}
		const char *inner = begin + 1;
		const char *inner_end = stop - 1;
		while (inner < inner_end && uint8_t(*inner) <= ' ') {
			inner++;
		}
		while (inner_end > inner && uint8_t(inner_end[-1]) <= ' ') {
			inner_end--;
		}
		for (const char *c = inner; c < inner_end; c++) {
			if (uint8_t(*c) >= 0x80) {
				return KIND_SLOW;
			}
		}
		r_name = inner;
		r_name_end = inner_end;
		return KIND_SECTION;
	}
	if (uint8_t(*begin) < 0x80) {
		const char *equal = (const char *)memchr(begin, '=', end - begin);
		if (equal != nullptr && equal != begin) {
			return KIND_ENTRY;
		}
	}
	return KIND_SLOW;
}

Error KeyValueScanner::scan(const String &p_text, bool p_allow_sections, LocalVector<Line> &r_lines, String &r_error, int &r_line) {
	r_lines.clear();
	r_line = 0;
	const Vector<String> lines = p_text.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		Line entry;
		entry.number = i + 1;
		String error;
		const Kind kind = classify(lines[i], i == 0, entry.name, entry.value, error);
		if (kind == KIND_SKIP) {
			continue;
		}
		if (kind == KIND_SECTION && !p_allow_sections) {
			error = "sections are not supported, use INI or ConfigFile.";
		}
		if (kind == KIND_ERROR || !error.is_empty()) {
			r_line = i + 1;
			r_error = vformat("Line %d: %s", i + 1, error);
			return ERR_PARSE_ERROR;
		}
		entry.is_section = kind == KIND_SECTION;
		r_lines.push_back(entry);
	}
	return OK;
}
