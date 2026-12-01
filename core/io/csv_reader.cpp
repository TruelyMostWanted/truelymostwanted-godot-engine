/**************************************************************************/
/*  csv_reader.cpp                                                        */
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

#include "csv_reader.h"

#include "core/object/class_db.h"

void CSVReader::_add_column_name(const String &p_header) {
	const uint32_t index = column_names.size();
	String name = p_header.is_empty() ? vformat("column_%d", index + 1) : p_header;
	if (used_names.has(name)) {
		if (!p_header.is_empty()) {
			duplicates += (duplicates.is_empty() ? "" : ", ") + vformat("\"%s\"", p_header);
		}
		const String base = name;
		for (int count = 2; used_names.has(name); count++) {
			name = vformat("%s_%d", base, count);
		}
	}
	used_names.insert(name);
	column_names.push_back(name.utf8());
}

bool CSVReader::_read_cells() {
	record_bytes.clear();
	cell_ends.clear();
	cell_quoted.clear();
	bool in_quotes = false;
	bool quoted = false;
	int quote_line = 0;
	uint32_t cell_start = 0;
	while (true) {
		const int c = window.next();
		if (c < 0) {
			break;
		}
		if (in_quotes) {
			if (c == '"') {
				if (window.peek() == '"') {
					window.next();
					record_bytes.push_back('"');
					if (!_check_size(record_bytes.size())) {
						return false;
					}
				} else {
					in_quotes = false;
				}
			} else {
				record_bytes.push_back((uint8_t)c);
				if (!_check_size(record_bytes.size())) {
					return false;
				}
			}
			continue;
		}
		if (c == '"' && !quoted && record_bytes.size() == cell_start) {
			in_quotes = true;
			quoted = true;
			quote_line = window.line;
		} else if ((char32_t)c == delimiter) {
			cell_ends.push_back(record_bytes.size());
			cell_quoted.push_back(quoted);
			quoted = false;
			cell_start = record_bytes.size();
		} else if (c == '\n' || c == '\r') {
			if (c == '\r' && window.peek() == '\n') {
				window.next();
			}
			break;
		} else {
			record_bytes.push_back((uint8_t)c);
			if (!_check_size(record_bytes.size())) {
				return false;
			}
		}
	}
	if (in_quotes) {
		_fail(ERR_PARSE_ERROR, vformat("Line %d: the quoted cell is not closed.", quote_line), quote_line);
		return false;
	}
	cell_ends.push_back(record_bytes.size());
	cell_quoted.push_back(quoted);
	column_count = MAX(column_count, cell_ends.size());
	return true;
}

Error CSVReader::_start() {
	String text = options->get_csv_delimiter();
	if (extension == "tsv" && text == ",") {
		text = "\t";
	}
	delimiter = text.is_empty() ? ',' : text[0];
	if (delimiter > 0x7F) {
		_fail(ERR_INVALID_PARAMETER, "CSVReader needs an ASCII delimiter.", 0);
		return ERR_INVALID_PARAMETER;
	}
	header.clear();
	column_names.clear();
	used_names.clear();
	duplicates = String();
	column_count = 0;
	keyed = false;
	if (!options->is_csv_headers()) {
		return OK;
	}
	if (!_has_next()) {
		return error;
	}
	if (!_read_cells()) {
		return error;
	}
	const char *bytes = (const char *)record_bytes.ptr();
	uint32_t start = 0;
	for (uint32_t i = 0; i < cell_ends.size(); i++) {
		header.push_back(String::utf8(bytes + start, cell_ends[i] - start));
		// An empty corner cell (Excel, pandas) marks the first column as the row keys: the key column `Key`.
		if (i == 0 && cell_ends.size() > 1 && header[0].is_empty()) {
			keyed = true;
			_add_column_name("Key");
		} else {
			_add_column_name(header[header.size() - 1]);
		}
		start = cell_ends[i];
	}
	if (!duplicates.is_empty() && warning.is_empty()) {
		warning = vformat("Repeated column names %s were numbered (name_2, name_3, ...).", duplicates);
		WARN_PRINT(warning);
	}
	return OK;
}

bool CSVReader::_has_next() {
	while (true) {
		const int c = window.peek();
		if (c < 0) {
			return false;
		}
		if (c != '\n' && c != '\r') {
			return true;
		}
		// A blank line is no row, except in a table of one column: there it is a row without a cell.
		if (column_count == 1 && (header.size() == 1 || !options->is_csv_headers())) {
			return true;
		}
		window.next();
		if (c == '\r' && window.peek() == '\n') {
			window.next();
		}
	}
}

bool CSVReader::_read_next() {
	if (!_read_cells()) {
		return false;
	}
	const char *bytes = (const char *)record_bytes.ptr();
	if (row_out) {
		uint32_t start = 0;
		for (uint32_t i = 0; i < cell_ends.size(); i++) {
			row_out->push_back(cell_ends[i] == start ? String() : String::utf8(bytes + start, cell_ends[i] - start));
			start = cell_ends[i];
		}
	}
	if (!sink) {
		return true;
	}
	_begin_record();
	uint32_t start = 0;
	for (uint32_t i = 0; i < cell_ends.size(); i++) {
		while (column_names.size() <= i) {
			_add_column_name(String());
		}
		const uint32_t end = cell_ends[i];
		const CharString &name = column_names[i];
		if (end > start || cell_quoted[i]) {
			_field_text(name.get_data(), name.length(), bytes + start, end - start);
		} else {
			_column(name.get_data(), name.length()); // An absent cell: keeps the field positions of the column cache.
		}
		start = end;
	}
	return true;
}

Ref<CSVReader> CSVReader::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<CSVReader>(p_path, nullptr, p_options);
}

Ref<CSVReader> CSVReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options) {
	return _open_as<CSVReader>(String(), &p_bytes, p_options);
}

PackedStringArray CSVReader::read_row() {
	ERR_FAIL_COND_V_MSG(!is_open(), PackedStringArray(), "The CSVReader is closed.");
	PackedStringArray cells;
	row_out = &cells;
	_next(nullptr);
	row_out = nullptr;
	return cells;
}

Array CSVReader::read_rows(int p_count) {
	ERR_FAIL_COND_V(p_count < 0, Array());
	ERR_FAIL_COND_V_MSG(!is_open(), Array(), "The CSVReader is closed.");
	Array rows;
	for (int i = 0; i < p_count; i++) {
		PackedStringArray cells;
		row_out = &cells;
		const bool read = _next(nullptr);
		row_out = nullptr;
		if (!read) {
			break;
		}
		rows.push_back(cells);
	}
	return rows;
}

void CSVReader::_bind_methods() {
	ClassDB::bind_static_method("CSVReader", D_METHOD("open", "path", "options"), &CSVReader::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("CSVReader", D_METHOD("open_buffer", "bytes", "options"), &CSVReader::open_buffer, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_method(D_METHOD("get_header"), &CSVReader::get_header);
	ClassDB::bind_method(D_METHOD("read_row"), &CSVReader::read_row);
	ClassDB::bind_method(D_METHOD("read_rows", "count"), &CSVReader::read_rows);
}
