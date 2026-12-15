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
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"

namespace CSVText {

Vector<Vector<String>> parse_rows(const String &p_text, char32_t p_delimiter) {
	// An unclosed quote takes the rest of the text as its cell.
	Vector<Vector<String>> rows;
	String error;
	int error_line = 0;
	parse_rows(p_text, p_delimiter, rows, error, error_line);
	return rows;
}

Error parse_rows(const String &p_text, char32_t p_delimiter, Vector<Vector<String>> &r_rows, String &r_error, int &r_error_line, LocalVector<int> *r_row_lines) {
	r_rows.clear();
	Vector<String> row;
	String cell;
	bool in_quotes = false;
	bool row_has_content = false;
	int line = 1;
	int row_line = 1;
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
				if (r_row_lines != nullptr) {
					r_row_lines->push_back(row_line);
				}
			}
			row_line = line;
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
		if (r_row_lines != nullptr) {
			r_row_lines->push_back(row_line);
		}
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

void check_translation_header(const Vector<String> &p_header, TranslationHeader &r_header, PackedStringArray *r_messages) {
	const auto report = [r_messages](const String &p_message) {
		if (r_messages != nullptr) {
			r_messages->push_back(p_message);
		}
	};
	TranslationServer *ts = TranslationServer::get_singleton();
	HashSet<String> known_languages;
	for (const String &language : ts->get_all_languages()) {
		known_languages.insert(language);
	}

	for (int i = 1; i < p_header.size(); i++) {
		const String &column = p_header[i];
		if (column.begins_with("_")) {
			continue;
		}
		const String lower = column.to_lower();
		if (lower == "?context" || lower == "?plural") {
			int &special_column = lower == "?context" ? r_header.context_column : r_header.plural_column;
			if (special_column != -1) {
				r_header.duplicate_columns.push_back(lower);
				report(vformat("Multiple '%s' columns found. Only one is allowed. Subsequent ones are ignored.", lower));
			} else {
				special_column = i;
			}
			continue;
		}

		const String locale = ts->standardize_locale(column);
		if (locale.is_empty()) {
			r_header.invalid_columns.push_back(i);
			report(vformat("Invalid locale format '%s', should be 'language_Script_COUNTRY_VARIANT@extra'. The column is ignored.", column));
			continue;
		}
		if (known_languages.has(locale.get_slicec('_', 0))) {
			r_header.has_known_language = true;
		} else {
			r_header.unknown_columns.push_back(i);
			report(vformat("Unknown language code '%s'. The column is used as a locale anyway; prefix its name with '_' to ignore it.", column));
		}
		r_header.locale_columns[i] = locale;
	}

	if (!r_header.has_known_language) {
		report("No column of the header starts with a known language code: this is not a translation table.");
	}
}

} // namespace CSVText
