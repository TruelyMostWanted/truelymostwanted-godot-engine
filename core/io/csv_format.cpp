/**************************************************************************/
/*  csv_format.cpp                                                        */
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

#include "csv_format.h"

#include "core/io/csv_text.h"
#include "core/io/data_layout.h"
#include "core/io/data_table.h"
#include "core/io/ini_format.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/resource_tree_mapper_internal.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "core/variant/variant_utility.h"

static String _csv_format_cell_text(const Variant &p_value) {
	return p_value.get_type() == Variant::NIL ? String() : String(p_value);
}

Error CSV::parse_text(const String &p_text, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format, Array &r_data, String &r_error, int &r_line) {
	r_data = Array();
	r_error = String();
	r_line = 0;
	const ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, p_format);
	Vector<Vector<String>> rows;
	const Error err = CSV::parse_rows(p_text, CSV::get_delimiter_char(options), rows, r_error, r_line);
	if (err != OK) {
		return err;
	}

	Array result;
	if (!options.csv_headers) {
		for (const Vector<String> &row : rows) {
			PackedStringArray cells;
			for (const String &cell : row) {
				cells.push_back(cell);
			}
			result.push_back(cells);
		}
		r_data = result;
		return OK;
	}

	if (rows.is_empty()) {
		r_data = result;
		return OK;
	}
	const Vector<String> &columns = rows[0];
	for (int i = 1; i < rows.size(); i++) {
		const Vector<String> &row = rows[i];
		if (row.size() > columns.size()) {
			// The row number is the line number unless a quoted cell contains a line break.
			r_error = vformat("Row %d: %d cells, but the header has %d columns.", i + 1, row.size(), columns.size());
			r_line = i + 1;
			return ERR_PARSE_ERROR;
		}
		Dictionary record;
		for (int column = 0; column < columns.size(); column++) {
			record[columns[column]] = column < row.size() ? row[column] : String();
		}
		result.push_back(record);
	}
	r_data = result;
	return OK;
}

Error CSV::write_text(const Array &p_data, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format, String &r_text, String &r_error) {
	const ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, p_format);
	const char32_t delimiter = CSV::get_delimiter_char(options);
	if (p_data.is_empty()) {
		r_text = String();
		return OK;
	}

	const bool records = p_data[0].get_type() == Variant::DICTIONARY;
	Vector<String> columns;
	if (records) {
		HashSet<String> known;
		for (int i = 0; i < p_data.size(); i++) {
			if (p_data[i].get_type() != Variant::DICTIONARY) {
				r_error = vformat("Row %d: all rows must be dictionaries when the first row is one.", i + 1);
				return ERR_INVALID_DATA;
			}
			const Dictionary record = p_data[i];
			for (const KeyValue<Variant, Variant> &kv : record) {
				const String column = kv.key;
				if (!known.has(column)) {
					known.insert(column);
					columns.push_back(column);
				}
			}
		}
		if (options.sort_keys) {
			columns.sort();
		}
	}

	String text;
	if (records && options.csv_headers) {
		text += CSV::write_row(columns, delimiter);
	}
	for (int i = 0; i < p_data.size(); i++) {
		const Variant &row = p_data[i];
		Vector<String> cells;
		if (records) {
			const Dictionary record = row;
			for (const String &column : columns) {
				cells.push_back(_csv_format_cell_text(record.get(column, Variant())));
			}
		} else if (row.get_type() == Variant::ARRAY || row.get_type() == Variant::PACKED_STRING_ARRAY) {
			const Array values = row;
			for (int j = 0; j < values.size(); j++) {
				cells.push_back(_csv_format_cell_text(values[j]));
			}
		} else {
			r_error = vformat("Row %d: a row must be an Array, a PackedStringArray or a Dictionary.", i + 1);
			return ERR_INVALID_DATA;
		}
		text += CSV::write_row(cells, delimiter);
	}
	r_text = text;
	return OK;
}

Error CSV::_parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) {
	r_column = 0;
	header = PackedStringArray();
	const ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, Ref<Resource>(const_cast<CSV *>(this)));
	Vector<Vector<String>> rows;
	const Error err = CSV::parse_rows(p_text, CSV::get_delimiter_char(options), rows, r_error, r_line);
	if (err != OK) {
		return err;
	}
	Array result;
	int first = 0;
	if (options.csv_headers && !rows.is_empty()) {
		for (const String &column : rows[0]) {
			header.push_back(column);
		}
		first = 1;
	}
	for (int i = first; i < rows.size(); i++) {
		const Vector<String> &row = rows[i];
		if (first == 1 && row.size() > header.size()) {
			// The row number is the line number unless a quoted cell contains a line break.
			r_error = vformat("Row %d: %d cells, but the header has %d columns.", i + 1, row.size(), header.size());
			r_line = i + 1;
			header = PackedStringArray();
			return ERR_PARSE_ERROR;
		}
		PackedStringArray cells;
		for (const String &cell : row) {
			cells.push_back(cell);
		}
		result.push_back(cells);
	}
	r_data = result;
	return OK;
}

Error CSV::_encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const {
	const ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, Ref<Resource>(const_cast<CSV *>(this)));
	const char32_t separator = CSV::get_delimiter_char(options);
	const Array rows = p_data;
	String result;
	if (!header.is_empty()) {
		Vector<String> cells;
		for (const String &column : header) {
			cells.push_back(column);
		}
		// A row wider than the header (set_cell(), set_cells()) gets unnamed columns: the parser rejects
		// rows wider than the header, and a failed re-parse of this text would drop the data.
		for (int i = 0; i < rows.size(); i++) {
			const PackedStringArray values = rows[i];
			cells.resize(MAX(cells.size(), values.size()));
		}
		result += CSV::write_row(cells, separator);
	}
	for (int i = 0; i < rows.size(); i++) {
		const Variant &row = rows[i];
		if (row.get_type() != Variant::PACKED_STRING_ARRAY && row.get_type() != Variant::ARRAY) {
			r_error = vformat("Row %d: a row must be a PackedStringArray.", i + 1);
			return ERR_INVALID_DATA;
		}
		const PackedStringArray values = row;
		Vector<String> cells;
		for (const String &value : values) {
			cells.push_back(value);
		}
		result += CSV::write_row(cells, separator);
	}
	r_text = result;
	return OK;
}

void CSV::_get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("csv");
	r_extensions->push_back("tsv");
}

void CSV::_apply_path_defaults(const String &p_path) {
	// Tab-separated values: the other properties keep their values.
	if (p_path.get_extension().nocasecmp_to("tsv") == 0 && delimiter == ",") {
		delimiter = "\t";
	}
}

void CSV::set_delimiter(const String &p_delimiter) {
	delimiter = p_delimiter;
	emit_changed();
}

void CSV::set_headers(bool p_enable) {
	headers = p_enable;
	emit_changed();
}

Array CSV::_get_rows() const {
	return get_data();
}

void CSV::set_header(const PackedStringArray &p_header) {
	header = p_header;
	_mark_data_changed();
}

int CSV::get_row_count() const {
	return _get_rows().size();
}

int CSV::get_column_count() const {
	int count = header.size();
	const Array rows = _get_rows();
	for (int i = 0; i < rows.size(); i++) {
		count = MAX(count, (int)PackedStringArray(rows[i]).size());
	}
	return count;
}

PackedStringArray CSV::get_row(int p_row) const {
	const Array rows = _get_rows();
	ERR_FAIL_INDEX_V(p_row, rows.size(), PackedStringArray());
	return rows[p_row];
}

Dictionary CSV::get_row_values(int p_row) const {
	const Array rows = _get_rows();
	ERR_FAIL_INDEX_V(p_row, rows.size(), Dictionary());
	ERR_FAIL_COND_V_MSG(header.is_empty(), Dictionary(), "The CSV has no header: use get_row() instead.");
	const PackedStringArray cells = rows[p_row];
	Dictionary result;
	for (int column = 0; column < header.size(); column++) {
		result[header[column]] = column < cells.size() ? cells[column] : String();
	}
	return result;
}

void CSV::append_row(const PackedStringArray &p_values) {
	Array rows = _get_rows();
	rows.push_back(p_values);
	_mark_data_changed();
}

void CSV::insert_row(int p_row, const PackedStringArray &p_values) {
	Array rows = _get_rows();
	ERR_FAIL_INDEX(p_row, rows.size() + 1);
	rows.insert(p_row, p_values);
	_mark_data_changed();
}

void CSV::remove_row(int p_row) {
	Array rows = _get_rows();
	ERR_FAIL_INDEX(p_row, rows.size());
	rows.remove_at(p_row);
	_mark_data_changed();
}

void CSV::set_row(int p_row, const PackedStringArray &p_values) {
	Array rows = _get_rows();
	ERR_FAIL_INDEX(p_row, rows.size());
	rows[p_row] = p_values;
	_mark_data_changed();
}

String CSV::get_cell(int p_row, int p_column) const {
	const Array rows = _get_rows();
	ERR_FAIL_INDEX_V(p_row, rows.size(), String());
	ERR_FAIL_COND_V(p_column < 0, String());
	const PackedStringArray cells = rows[p_row];
	return p_column < cells.size() ? cells[p_column] : String();
}

void CSV::set_cell(int p_row, int p_column, const String &p_value) {
	Array rows = _get_rows();
	ERR_FAIL_INDEX(p_row, rows.size());
	ERR_FAIL_COND(p_column < 0);
	PackedStringArray cells = rows[p_row];
	while (cells.size() <= p_column) {
		cells.push_back(String());
	}
	cells.set(p_column, p_value);
	rows[p_row] = cells;
	_mark_data_changed();
}

Array CSV::get_cells(int p_row, int p_column, int p_row_count, int p_column_count) const {
	ERR_FAIL_COND_V(p_row < 0 || p_column < 0 || p_row_count < 0 || p_column_count < 0, Array());
	const Array rows = _get_rows();
	Array result;
	for (int row = p_row; row < MIN(p_row + p_row_count, rows.size()); row++) {
		const PackedStringArray cells = rows[row];
		PackedStringArray block_row;
		block_row.resize(p_column_count);
		for (int column = 0; column < p_column_count; column++) {
			block_row.set(column, p_column + column < cells.size() ? cells[p_column + column] : String());
		}
		result.push_back(block_row);
	}
	return result;
}

void CSV::set_cells(int p_row, int p_column, const Array &p_cells) {
	Array rows = _get_rows();
	ERR_FAIL_INDEX(p_row, rows.size() + 1);
	ERR_FAIL_COND(p_column < 0);
	for (int i = 0; i < p_cells.size(); i++) {
		const PackedStringArray values = p_cells[i];
		if (p_row + i == rows.size()) {
			rows.push_back(PackedStringArray());
		}
		PackedStringArray cells = rows[p_row + i];
		if (cells.size() < p_column + values.size()) {
			cells.resize(p_column + values.size());
		}
		for (int column = 0; column < values.size(); column++) {
			cells.set(p_column + column, values[column]);
		}
		rows[p_row + i] = cells;
	}
	_mark_data_changed();
}

// Inserts p_value at p_column of a row (or header) wider than p_column; a shorter one gets it only if it is not empty.
// Rows may be shorter than the header, so an empty cell past their end is left out; the header always gets the cell
// (`p_always`), else a column appended without a name would not count.
static PackedStringArray _insert_cell(PackedStringArray p_cells, int p_column, const String &p_value, bool p_always = false) {
	if (p_column < p_cells.size()) {
		p_cells.insert(p_column, p_value);
	} else if (p_always || !p_value.is_empty()) {
		p_cells.resize(p_column);
		p_cells.push_back(p_value);
	}
	return p_cells;
}

void CSV::insert_column(int p_column, const String &p_name, const String &p_value) {
	ERR_FAIL_INDEX(p_column, get_column_count() + 1);
	if (!header.is_empty() || !p_name.is_empty()) {
		header = _insert_cell(header, p_column, p_name, true);
	}
	Array rows = _get_rows();
	for (int i = 0; i < rows.size(); i++) {
		rows[i] = _insert_cell(rows[i], p_column, p_value);
	}
	_mark_data_changed();
}

void CSV::remove_column(int p_column) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	if (p_column < header.size()) {
		header.remove_at(p_column);
	}
	Array rows = _get_rows();
	for (int i = 0; i < rows.size(); i++) {
		PackedStringArray cells = rows[i];
		if (p_column < cells.size()) {
			cells.remove_at(p_column);
			rows[i] = cells;
		}
	}
	_mark_data_changed();
}

int CSV::find_column(const String &p_name) const {
	return (int)header.find(p_name);
}

PackedStringArray CSV::get_column(int p_column) const {
	ERR_FAIL_COND_V(p_column < 0, PackedStringArray());
	const Array rows = _get_rows();
	PackedStringArray result;
	for (int i = 0; i < rows.size(); i++) {
		const PackedStringArray cells = rows[i];
		result.push_back(p_column < cells.size() ? cells[p_column] : String());
	}
	return result;
}

PackedInt32Array CSV::find_rows(int p_column, const String &p_value) const {
	ERR_FAIL_COND_V(p_column < 0, PackedInt32Array());
	const Array rows = _get_rows();
	PackedInt32Array result;
	for (int i = 0; i < rows.size(); i++) {
		const PackedStringArray cells = rows[i];
		if (p_column < cells.size() && cells[p_column] == p_value) {
			result.push_back(i);
		}
	}
	return result;
}

Array CSV::parse_string(const String &p_text, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	Array result;
	String error;
	int line = 0;
	if (parse_text(p_text, p_options, p_format, result, error, line) != OK) {
		ERR_PRINT("CSV parse error: " + error);
		return Array();
	}
	return result;
}

String CSV::stringify(const Array &p_data, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	String text;
	String error;
	if (write_text(p_data, p_options, p_format, text, error) != OK) {
		ERR_PRINT(error);
		return String();
	}
	return text;
}

CSV::CSV() {
	_get_data_ref() = Array();
}

// The problems of the header and the rows as a translation table (locales, duplicate keys, missing translations): ERR_INVALID_DATA
// with the first as message and all as warnings ("Row 3: ..."; rows count from 1), else ok.
Ref<DataResult> CSV::validate_translation() const {
	PackedStringArray problems;
	if (header.is_empty()) {
		problems.push_back("A translation CSV needs a header row: the keys, then one column per locale.");
	} else {
		CSVText::TranslationHeader columns;
		CSVText::check_translation_header(header, columns, &problems);
		if (columns.has_known_language) {
			const Array rows = _get_rows();
			HashSet<String> keys;
			for (int row = 0; row < rows.size(); row++) {
				const PackedStringArray cells = rows[row];
				const auto cell = [&cells](int p_column) {
					return p_column >= 0 && p_column < cells.size() ? cells[p_column] : String();
				};
				// Rows without a key are empty or further plural forms (a locale may have fewer forms).
				const String key = cell(0);
				if (key.is_empty() || key.to_lower() == "?pluralrule") {
					continue;
				}
				// The importer adds messages by key and context: a second row replaces the first.
				const String context = cell(columns.context_column);
				const String id = context.is_empty() ? key : context + String::chr(4) + key;
				if (keys.has(id)) {
					problems.push_back(vformat("Row %d: Key '%s' is used twice%s.", row + 1, key, context.is_empty() ? String() : vformat(" in context '%s'", context)));
				} else {
					keys.insert(id);
				}
				for (const KeyValue<int, String> &E : columns.locale_columns) {
					if (cell(E.key).is_empty()) {
						problems.push_back(vformat("Row %d: Missing translation of '%s' for locale '%s'.", row + 1, key, E.value));
					}
				}
			}
		}
	}
	if (problems.is_empty()) {
		return DataResult::create(Variant(), OK);
	}
	return DataResult::create(Variant(), ERR_INVALID_DATA, problems[0], 0, 0, String(), problems);
}

void CSV::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_delimiter", "delimiter"), &CSV::set_delimiter);
	ClassDB::bind_method(D_METHOD("get_delimiter"), &CSV::get_delimiter);
	ClassDB::bind_method(D_METHOD("set_headers", "enable"), &CSV::set_headers);
	ClassDB::bind_method(D_METHOD("has_headers"), &CSV::has_headers);
	ClassDB::bind_method(D_METHOD("set_header", "header"), &CSV::set_header);
	ClassDB::bind_method(D_METHOD("get_header"), &CSV::get_header);
	ClassDB::bind_method(D_METHOD("get_row_count"), &CSV::get_row_count);
	ClassDB::bind_method(D_METHOD("get_column_count"), &CSV::get_column_count);
	ClassDB::bind_method(D_METHOD("get_row", "row"), &CSV::get_row);
	ClassDB::bind_method(D_METHOD("get_row_values", "row"), &CSV::get_row_values);
	ClassDB::bind_method(D_METHOD("append_row", "values"), &CSV::append_row);
	ClassDB::bind_method(D_METHOD("insert_row", "row", "values"), &CSV::insert_row);
	ClassDB::bind_method(D_METHOD("remove_row", "row"), &CSV::remove_row);
	ClassDB::bind_method(D_METHOD("set_row", "row", "values"), &CSV::set_row);
	ClassDB::bind_method(D_METHOD("get_cell", "row", "column"), &CSV::get_cell);
	ClassDB::bind_method(D_METHOD("set_cell", "row", "column", "value"), &CSV::set_cell);
	ClassDB::bind_method(D_METHOD("get_cells", "row", "column", "row_count", "column_count"), &CSV::get_cells);
	ClassDB::bind_method(D_METHOD("set_cells", "row", "column", "cells"), &CSV::set_cells);
	ClassDB::bind_method(D_METHOD("insert_column", "column", "name", "value"), &CSV::insert_column, DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("remove_column", "column"), &CSV::remove_column);
	ClassDB::bind_method(D_METHOD("find_column", "name"), &CSV::find_column);
	ClassDB::bind_method(D_METHOD("get_column", "column"), &CSV::get_column);
	ClassDB::bind_method(D_METHOD("find_rows", "column", "value"), &CSV::find_rows);
	ClassDB::bind_method(D_METHOD("validate_translation"), &CSV::validate_translation);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "delimiter"), "set_delimiter", "get_delimiter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "headers"), "set_headers", "has_headers");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "header"), "set_header", "get_header");

	ClassDB::bind_static_method("CSV", D_METHOD("parse_string", "text", "options", "format"), &CSV::parse_string, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
	ClassDB::bind_static_method("CSV", D_METHOD("stringify", "data", "options", "format"), &CSV::stringify, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
}

/////////////////////////////////////////////////////////////////////////////
// CSV.

Vector<Vector<String>> CSV::parse_rows(const String &p_text, char32_t p_delimiter) {
	return CSVText::parse_rows(p_text, p_delimiter);
}

Error CSV::parse_rows(const String &p_text, char32_t p_delimiter, Vector<Vector<String>> &r_rows, String &r_error, int &r_error_line) {
	return CSVText::parse_rows(p_text, p_delimiter, r_rows, r_error, r_error_line);
}

char32_t CSV::get_delimiter_char(const ResourceTreeMapper::Options &p_options) {
	if (p_options.csv_delimiter.length() != 1) {
		return ',';
	}
	const char32_t c = p_options.csv_delimiter[0];
	if (c == '"' || c == '\n' || c == '\r') {
		return ',';
	}
	return c;
}

String CSV::write_row(const Vector<String> &p_cells, char32_t p_delimiter) {
	return CSVText::write_row(p_cells, p_delimiter);
}
