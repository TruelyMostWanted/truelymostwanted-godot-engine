/**************************************************************************/
/*  csv_text.cpp                                                          */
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

#include "csv_text.h"

#include "core/config/project_settings.h"

namespace CSVText {

Vector<Vector<String>> parse_rows(const String &p_text, char32_t p_delimiter) {
	// An unclosed quote takes the rest of the text as its cell.
	Vector<Vector<String>> rows;
	String error;
	int error_line = 0;
	parse_rows(p_text, p_delimiter, rows, error, error_line);
	return rows;
}

Error parse_rows(const String &p_text, char32_t p_delimiter, Vector<Vector<String>> &r_rows, String &r_error, int &r_error_line) {
	r_rows.clear();
	Vector<String> row;
	String cell;
	bool in_quotes = false;
	bool row_has_content = false;
	int line = 1;
	int quote_line = 0;
	int start = 0;
	if (!p_text.is_empty() && p_text[0] == 0xFEFF) {
		start = 1; // UTF-8 byte order mark.
	}
	const int length = p_text.length();
	for (int i = start; i < length; i++) {
		const char32_t c = p_text[i];
		if (c == '\n') {
			line++;
		}
		if (in_quotes) {
			if (c == '"') {
				if (i + 1 < length && p_text[i + 1] == '"') {
					cell += '"';
					i++;
				} else {
					in_quotes = false;
				}
			} else {
				cell += c;
			}
			continue;
		}
		if (c == '"' && cell.is_empty()) {
			in_quotes = true;
			quote_line = line;
			row_has_content = true;
		} else if (c == p_delimiter) {
			row.push_back(cell);
			cell = String();
			row_has_content = true;
		} else if (c == '\n' || c == '\r') {
			if (c == '\r' && i + 1 < length && p_text[i + 1] == '\n') {
				i++;
				line++;
			}
			if (row_has_content || !cell.is_empty()) {
				row.push_back(cell);
				r_rows.push_back(row);
			}
			row.clear();
			cell = String();
			row_has_content = false;
		} else {
			cell += c;
		}
	}
	if (row_has_content || !cell.is_empty()) {
		row.push_back(cell);
		r_rows.push_back(row);
	}
	if (in_quotes) {
		r_error = vformat("Line %d: the quoted cell is not closed.", quote_line);
		r_error_line = quote_line;
		return ERR_PARSE_ERROR;
	}
	return OK;
}

String write_row(const Vector<String> &p_cells, char32_t p_delimiter) {
	String line;
	if (p_cells.size() == 1 && p_cells[0].is_empty()) {
		return "\"\"\n"; // An empty line is no row when reading.
	}
	for (int i = 0; i < p_cells.size(); i++) {
		if (i > 0) {
			line += p_delimiter;
		}
		const String &cell = p_cells[i];
		if (cell.contains_char(p_delimiter) || cell.contains_char('"') || cell.contains_char('\n') || cell.contains_char('\r') || cell != cell.strip_edges()) {
			line += "\"" + cell.replace("\"", "\"\"") + "\"";
		} else {
			line += cell;
		}
	}
	return line + "\n";
}

char32_t get_default_delimiter() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String name = "filesystem/resources/text_formats/csv_delimiter";
	const String delimiter = settings != nullptr && settings->has_setting(name) ? String(settings->get_setting_with_override(name)) : String(",");
	if (delimiter.length() != 1 || delimiter[0] == '"' || delimiter[0] == '\n' || delimiter[0] == '\r') {
		return ',';
	}
	return delimiter[0];
}

} // namespace CSVText
