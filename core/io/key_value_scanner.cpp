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

#include "core/io/ini_format.h"
#include "core/io/resource_text_serializer.h"

Error KeyValueScanner::scan(const String &p_text, bool p_allow_sections, LocalVector<Line> &r_lines, String &r_error, int &r_line) {
	r_lines.clear();
	r_line = 0;
	const Vector<String> lines = p_text.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i].strip_edges();
		if (i == 0 && !line.is_empty() && line[0] == 0xFEFF) {
			line = line.substr(1).strip_edges();
		}
		if (line.is_empty() || line[0] == ';' || line[0] == '#') {
			continue;
		}
		Line entry;
		entry.number = i + 1;
		if (line[0] == '[') {
			if (!p_allow_sections) {
				r_line = i + 1;
				r_error = vformat("Line %d: sections are not supported, use INI or ConfigFile.", i + 1);
				return ERR_PARSE_ERROR;
			}
			if (!line.ends_with("]")) {
				r_line = i + 1;
				r_error = vformat("Line %d: ']' expected.", i + 1);
				return ERR_PARSE_ERROR;
			}
			entry.is_section = true;
			entry.name = line.substr(1, line.length() - 2).strip_edges();
			r_lines.push_back(entry);
			continue;
		}
		const int equal = line.find_char('=');
		if (equal <= 0) {
			r_line = i + 1;
			r_error = vformat("Line %d: 'key=value' expected.", i + 1);
			return ERR_PARSE_ERROR;
		}
		entry.name = line.substr(0, equal).strip_edges();
		if (entry.name.begins_with("\"")) {
			const Variant parsed = INI::text_to_value(entry.name);
			if (parsed.get_type() == Variant::STRING) {
				entry.name = parsed;
			}
		}
		entry.value = line.substr(equal + 1);
		r_lines.push_back(entry);
	}
	return OK;
}
