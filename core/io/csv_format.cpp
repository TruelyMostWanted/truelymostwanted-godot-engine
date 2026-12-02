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

#include "core/io/data_table_schema.h"
#include "core/io/ini_format.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/resource_text_serializer_internal.h"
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
	const ResourceTextSerializer::Options options = ResourceTextSerializer::get_options(p_options, p_format);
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
	const ResourceTextSerializer::Options options = ResourceTextSerializer::get_options(p_options, p_format);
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
	const ResourceTextSerializer::Options options = ResourceTextSerializer::get_options(p_options, Ref<Resource>(const_cast<CSV *>(this)));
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
	const ResourceTextSerializer::Options options = ResourceTextSerializer::get_options(p_options, Ref<Resource>(const_cast<CSV *>(this)));
	const char32_t separator = CSV::get_delimiter_char(options);
	const Array rows = p_data;
	String text;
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
		text += CSV::write_row(cells, separator);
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
		text += CSV::write_row(cells, separator);
	}
	r_text = text;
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

Dictionary CSV::get_row_as_dictionary(int p_row) const {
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

String CSV::serialize(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	const ResourceTextSerializer *serializer = ResourceTextSerializer::get_singleton();
	ERR_FAIL_NULL_V(serializer, String());
	return serializer->serialize(p_resource, ResourceTextSerializer::FORMAT_CSV, p_options, p_format);
}

Ref<Resource> CSV::deserialize(const String &p_text, const StringName &p_type_hint, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	const ResourceTextSerializer *serializer = ResourceTextSerializer::get_singleton();
	ERR_FAIL_NULL_V(serializer, Ref<Resource>());
	return serializer->deserialize(p_text, ResourceTextSerializer::FORMAT_CSV, p_type_hint, p_options, p_format);
}

Ref<DataTableValidation> CSV::_validate_data(const Ref<DataTableSchema> &p_schema, const Ref<DataTableValidationOptions> &p_options) const {
	Ref<DataTableValidation> result;
	result.instantiate();
	result->apply_options(p_options);
	p_schema->validate_table(_get_rows(), header, result.ptr());
	return result;
}

void CSV::_resolve_issue_lines(const Ref<DataTableValidation> &p_validation, const String &p_text) const {
	// The line on which each record starts, with the quote and line break rules of parse_csv_rows():
	// a quoted cell can span lines, empty lines are no records.
	const char32_t separator = CSV::get_delimiter_char(ResourceTextSerializer::get_options(Ref<SerializerOptions>(), Ref<Resource>(const_cast<CSV *>(this))));
	LocalVector<int> record_lines;
	bool in_quotes = false;
	bool in_record = false;
	bool cell_start = true;
	int line = 1;
	const int length = p_text.length();
	for (int i = (length > 0 && p_text[0] == 0xFEFF) ? 1 : 0; i < length; i++) {
		const char32_t c = p_text[i];
		if (in_quotes) {
			if (c == '"') {
				if (i + 1 < length && p_text[i + 1] == '"') {
					i++;
				} else {
					in_quotes = false;
				}
			} else if (c == '\n') {
				line++;
			}
			continue;
		}
		if (c == '\n' || c == '\r') {
			if (c == '\r' && i + 1 < length && p_text[i + 1] == '\n') {
				i++;
			}
			if (c == '\n' || p_text[i] == '\n') {
				line++;
			}
			in_record = false;
			cell_start = true;
			continue;
		}
		if (!in_record) {
			in_record = true;
			record_lines.push_back(line);
		}
		in_quotes = c == '"' && cell_start;
		cell_start = c == separator;
	}

	// Data row n is record n + 1 when the first record is the header; issues without a row belong to the header.
	const int offset = header.is_empty() ? 0 : 1;
	for (int i = 0; i < p_validation->get_issue_count(); i++) {
		const int row = p_validation->get_issue_row(i);
		if (p_validation->get_issue_line(i) != DataTableValidation::POSITION_NONE || (row == DataTableValidation::POSITION_NONE && offset == 0)) {
			continue;
		}
		const int record = row == DataTableValidation::POSITION_NONE ? 0 : row + offset;
		if (record < (int)record_lines.size()) {
			p_validation->set_issue_line(i, record_lines[record]);
		}
	}
}

Dictionary CSV::get_typed_row(int p_row, const Ref<DataTableSchema> &p_schema) const {
	ERR_FAIL_COND_V(p_schema.is_null(), Dictionary());
	const PackedStringArray cells = get_row(p_row);
	const DataTableColumn *extra_template = p_schema->get_extra_column_template().ptr();
	Dictionary result;
	const int count = header.is_empty() ? cells.size() : header.size();
	for (int column = 0; column < count; column++) {
		const DataTableColumn *field = p_schema->get_column_field(header, column);
		Variant key = column;
		if (!header.is_empty()) {
			key = header[column];
		} else if (field && field != extra_template) {
			key = field->get_column_name();
		}
		const String cell = column < cells.size() ? cells[column] : String();
		Variant value = cell;
		if (field && !field->convert_text(cell, value)) {
			value = field->get_default_value();
		}
		result[key] = value;
	}
	return result;
}

Error CSV::append_typed_row(const Dictionary &p_values, const Ref<DataTableSchema> &p_schema) {
	ERR_FAIL_COND_V(p_schema.is_null(), ERR_INVALID_PARAMETER);
	PackedStringArray cells;
	const int count = header.is_empty() ? p_schema->get_columns().size() : header.size();
	for (int column = 0; column < count; column++) {
		const DataTableColumn *field = p_schema->get_column_field(header, column);
		const StringName key = !header.is_empty() ? StringName(header[column]) : (field ? field->get_column_name() : StringName());
		const Variant *value = p_values.getptr(String(key));
		Variant typed;
		if (!value) {
			typed = field ? field->get_default_value() : Variant();
		} else if (!field) {
			typed = *value;
		} else if (!DataTableColumn::coerce(field->get_value_type(), *value, typed)) {
			return ERR_INVALID_DATA;
		}
		cells.push_back(DataTableColumn::value_to_text(typed));
	}
	append_row(cells);
	return OK;
}

Variant CSV::get_typed_column(int p_column, const Ref<DataTableSchema> &p_schema) const {
	ERR_FAIL_COND_V(p_schema.is_null(), Variant());
	const DataTableColumn *field = p_schema->get_column_field(header, p_column);
	const Array rows = _get_rows();
	Array values;
	values.resize(rows.size());
	for (int i = 0; i < rows.size(); i++) {
		const PackedStringArray cells = rows[i];
		const String cell = p_column < cells.size() ? cells[p_column] : String();
		Variant value = cell;
		if (field && !field->convert_text(cell, value)) {
			value = field->get_default_value();
		}
		values[i] = value;
	}
	// Packed arrays by field type (one allocation, no Variant per value), an Array for other types.
	Variant::Type packed_type = Variant::ARRAY;
	switch (field ? field->get_value_type() : Variant::STRING) {
		case Variant::INT:
			packed_type = Variant::PACKED_INT64_ARRAY;
			break;
		case Variant::FLOAT:
			packed_type = Variant::PACKED_FLOAT64_ARRAY;
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			packed_type = Variant::PACKED_STRING_ARRAY;
			break;
		case Variant::VECTOR2:
			packed_type = Variant::PACKED_VECTOR2_ARRAY;
			break;
		case Variant::VECTOR3:
			packed_type = Variant::PACKED_VECTOR3_ARRAY;
			break;
		case Variant::VECTOR4:
			packed_type = Variant::PACKED_VECTOR4_ARRAY;
			break;
		case Variant::COLOR:
			packed_type = Variant::PACKED_COLOR_ARRAY;
			break;
		default:
			return values;
	}
	return VariantUtilityFunctions::type_convert(values, packed_type);
}

CSV::CSV() {
	_get_data_ref() = Array();
}

void CSV::check_translation_header(const Vector<String> &p_header, TranslationHeader &r_header, DataTableValidation *r_validation) {
	ERR_FAIL_NULL(r_validation);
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
				r_validation->add_issue(DataTableValidation::ISSUE_KIND_DUPLICATE_KEY, vformat("Multiple '%s' columns found. Only one is allowed. Subsequent ones are ignored.", lower), lower, String(), DataTableValidation::POSITION_NONE, i);
			} else {
				special_column = i;
			}
			continue;
		}

		const String locale = ts->standardize_locale(column);
		if (locale.is_empty()) {
			r_header.invalid_columns.push_back(i);
			r_validation->add_issue(DataTableValidation::ISSUE_KIND_INVALID_LOCALE, vformat("Invalid locale format '%s', should be 'language_Script_COUNTRY_VARIANT@extra'. The column is ignored.", column), column, String(), DataTableValidation::POSITION_NONE, i);
			continue;
		}
		if (known_languages.has(locale.get_slicec('_', 0))) {
			r_header.has_known_language = true;
		} else {
			r_header.unknown_columns.push_back(i);
			r_validation->add_issue(DataTableValidation::ISSUE_KIND_INVALID_LOCALE, vformat("Unknown language code '%s'. The column is used as a locale anyway; prefix its name with '_' to ignore it.", column), column, String(), DataTableValidation::POSITION_NONE, i);
		}
		r_header.locale_columns[i] = locale;
	}

	if (!r_header.has_known_language) {
		r_validation->add_issue(DataTableValidation::ISSUE_KIND_INVALID_LOCALE, "No column of the header starts with a known language code: this is not a translation table.");
	}
}

Ref<DataTableValidation> CSV::validate_translation(const Ref<DataTableValidationOptions> &p_options) const {
	Ref<DataTableValidation> result;
	result.instantiate();
	result->apply_options(p_options);
	if (header.is_empty()) {
		result->add_issue(DataTableValidation::ISSUE_KIND_MISSING_COLUMN, "A translation CSV needs a header row: the keys, then one column per locale.");
		return result;
	}

	TranslationHeader columns;
	check_translation_header(header, columns, result.ptr());
	if (columns.has_known_language) {
		const Array rows = _get_rows();
		HashSet<String> keys;
		for (int row = 0; row < rows.size() && !result->is_full(); row++) {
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
				result->add_issue(DataTableValidation::ISSUE_KIND_DUPLICATE_KEY, vformat("Key '%s' is used twice%s.", key, context.is_empty() ? String() : vformat(" in context '%s'", context)), header[0], String(), row, 0);
			} else {
				keys.insert(id);
			}
			for (const KeyValue<int, String> &E : columns.locale_columns) {
				if (cell(E.key).is_empty()) {
					result->add_issue(DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED, vformat("Missing translation of '%s' for locale '%s'.", key, E.value), header[E.key], String(), row, E.key);
				}
			}
		}
	}

	if (p_options.is_valid() && p_options->is_keep_positions() && !get_parsed_text().is_empty()) {
		_resolve_issue_lines(result, get_parsed_text());
	}
	return result;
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
	ClassDB::bind_method(D_METHOD("get_row_as_dictionary", "row"), &CSV::get_row_as_dictionary);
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
	ClassDB::bind_method(D_METHOD("get_typed_row", "row", "schema"), &CSV::get_typed_row);
	ClassDB::bind_method(D_METHOD("append_typed_row", "values", "schema"), &CSV::append_typed_row);
	ClassDB::bind_method(D_METHOD("get_typed_column", "column", "schema"), &CSV::get_typed_column);
	ClassDB::bind_method(D_METHOD("validate_translation", "options"), &CSV::validate_translation, DEFVAL(Ref<DataTableValidationOptions>()));

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "delimiter"), "set_delimiter", "get_delimiter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "headers"), "set_headers", "has_headers");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "header"), "set_header", "get_header");

	ClassDB::bind_static_method("CSV", D_METHOD("parse_string", "text", "options", "format"), &CSV::parse_string, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
	ClassDB::bind_static_method("CSV", D_METHOD("stringify", "data", "options", "format"), &CSV::stringify, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
	ClassDB::bind_static_method("CSV", D_METHOD("serialize", "resource", "options", "format"), &CSV::serialize, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
	ClassDB::bind_static_method("CSV", D_METHOD("deserialize", "text", "type_hint", "options", "format"), &CSV::deserialize, DEFVAL(StringName()), DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
}

static char32_t _csv_delimiter(const ResourceTextSerializer::Options &p_options) {
	if (p_options.csv_delimiter.length() != 1) {
		return ',';
	}
	const char32_t c = p_options.csv_delimiter[0];
	if (c == '"' || c == '\n' || c == '\r') {
		return ',';
	}
	return c;
}

/////////////////////////////////////////////////////////////////////////////
// CSV.

Vector<Vector<String>> CSV::parse_rows(const String &p_text, char32_t p_delimiter) {
	// An unclosed quote takes the rest of the text as its cell.
	Vector<Vector<String>> rows;
	String error;
	int error_line = 0;
	CSV::parse_rows(p_text, p_delimiter, rows, error, error_line);
	return rows;
}

Error CSV::parse_rows(const String &p_text, char32_t p_delimiter, Vector<Vector<String>> &r_rows, String &r_error, int &r_error_line) {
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

char32_t CSV::get_delimiter_char(const ResourceTextSerializer::Options &p_options) {
	return _csv_delimiter(p_options);
}

String CSV::write_row(const Vector<String> &p_cells, char32_t p_delimiter) {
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

static bool _is_simple_csv_type(Variant::Type p_type) {
	return p_type != Variant::OBJECT && p_type != Variant::ARRAY && p_type != Variant::DICTIONARY && !ResourceTextSerializerInternal::is_packed_type(p_type) && p_type != Variant::RID && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL;
}

// The one typed resource array of a list resource.
static Error _find_csv_list(const Ref<Resource> &p_resource, PropertyInfo &r_list, String &r_error) {
	LocalVector<PropertyInfo> properties;
	ResourceTextSerializer::get_serialized_properties(p_resource.ptr(), properties);
	int found = 0;
	for (const PropertyInfo &info : properties) {
		if (info.type != Variant::ARRAY) {
			continue;
		}
		const Array array = p_resource->get(info.name);
		if (array.is_typed() && array.get_typed_builtin() == Variant::OBJECT) {
			r_list = info;
			found++;
		}
	}
	if (found != 1) {
		r_error = vformat("CSV needs exactly one typed array of resources (for example Array[Entry]) in %s; found %d.", ResourceTextSerializer::get_type_name(p_resource.ptr()), found);
		return ERR_INVALID_DATA;
	}
	return OK;
}

// Columns of a CSV without header row: the stored properties of the element class, in property order.
static bool _is_csv_positional_column(const PropertyInfo &p_info) {
	return !(p_info.name == "resource_local_to_scene" || p_info.name == "resource_name" || p_info.name.begins_with("metadata/"));
}

static Ref<Resource> _instantiate_element(const Array &p_list, String &r_error) {
	const Ref<Script> script = p_list.get_typed_script();
	if (script.is_valid()) {
		return ResourceTextSerializerInternal::instantiate_script(script, r_error);
	}
	return ResourceTextSerializer::instantiate_type(p_list.get_typed_class_name(), r_error);
}

static String _csv_cell_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(p_value);
		case Variant::FLOAT:
			return INI::value_to_text(p_value, true);
		case Variant::ARRAY: {
			const Array array = p_value;
			String text;
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					text += ", ";
				}
				text += _csv_cell_text(array[i]);
			}
			return text;
		}
		default:
			return p_value;
	}
}

Error CSV::check_resource(const Ref<Resource> &p_resource, String &r_error) {
	if (p_resource.is_null()) {
		r_error = "The resource is null.";
		return ERR_INVALID_PARAMETER;
	}
	PropertyInfo list_info;
	Error err = _find_csv_list(p_resource, list_info, r_error);
	if (err != OK) {
		return err;
	}
	const String type = ResourceTextSerializer::get_type_name(p_resource.ptr());

	// Other properties are not lost only if they keep their defaults.
	String instantiate_error;
	const Ref<Resource> fresh = ResourceTextSerializerInternal::instantiate_like(p_resource, instantiate_error);
	if (fresh.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_DATA;
	}
	LocalVector<PropertyInfo> properties;
	ResourceTextSerializer::get_serialized_properties(p_resource.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		if (info.name == list_info.name) {
			continue;
		}
		const Variant value = p_resource->get(info.name);
		if (ResourceTextSerializerInternal::is_skipped_default(info.name, value)) {
			continue;
		}
		if (info.name.begins_with("metadata/") || !bool(Variant::evaluate(Variant::OP_EQUAL, value, fresh->get(info.name)))) {
			r_error = vformat("%s can't be saved as CSV: the property '%s' is not the list and would be lost. Use JSON or INI.", type, info.name);
			return ERR_INVALID_DATA;
		}
	}

	const Array list = p_resource->get(list_info.name);
	Variant element_script;
	const PropertyInfo element_info = ResourceTextSerializerInternal::get_element_info(list_info, list, element_script);
	const String element_type = ResourceTextSerializerInternal::get_declared_type(element_info, element_script);
	// CSV::write_resource() instantiates the element class for the columns: an abstract one (Array[InputEvent]) can't be written (#404).
	String element_error;
	if (_instantiate_element(list, element_error).is_null()) {
		r_error = vformat("%s can't be saved as CSV: %s", type, element_error);
		return ERR_INVALID_DATA;
	}
	for (int i = 0; i < list.size(); i++) {
		const Ref<Resource> element = list[i];
		if (element.is_null()) {
			r_error = vformat("%s can't be saved as CSV: element %d of '%s' is null.", type, i, list_info.name);
			return ERR_INVALID_DATA;
		}
		if (ResourceTextSerializer::get_type_name(element.ptr()) != element_type || element->get_script().get_validated_object() != list.get_typed_script().get_validated_object()) {
			r_error = vformat("%s can't be saved as CSV: element %d of '%s' is a %s, not a %s.", type, i, list_info.name, ResourceTextSerializer::get_type_name(element.ptr()), element_type);
			return ERR_INVALID_DATA;
		}
		LocalVector<PropertyInfo> element_properties;
		ResourceTextSerializer::get_serialized_properties(element.ptr(), element_properties);
		for (const PropertyInfo &info : element_properties) {
			const Variant value = element->get(info.name);
			const Variant::Type value_type = info.type == Variant::NIL ? value.get_type() : info.type;
			if (info.name.begins_with("metadata/") || !_is_simple_csv_type(value_type)) {
				r_error = vformat("%s can't be saved as CSV: the property '%s' of element %d is not a simple value (%s). Use JSON or INI.", type, info.name, i, info.name.begins_with("metadata/") ? String("metadata") : Variant::get_type_name(value_type));
				return ERR_INVALID_DATA;
			}
		}
	}
	return OK;
}

Error CSV::write_resource(const Ref<Resource> &p_resource, const ResourceTextSerializer::Options &p_options, String &r_text, String &r_error) {
	Error err = CSV::check_resource(p_resource, r_error);
	if (err != OK) {
		return err;
	}
	PropertyInfo list_info;
	err = _find_csv_list(p_resource, list_info, r_error);
	if (err != OK) {
		return err;
	}
	const Array list = p_resource->get(list_info.name);
	const char32_t delimiter = _csv_delimiter(p_options);

	// Columns: the stored properties of the element class.
	String instantiate_error;
	const Ref<Resource> sample = _instantiate_element(list, instantiate_error);
	if (sample.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_DATA;
	}
	LocalVector<PropertyInfo> columns;
	LocalVector<PropertyInfo> properties;
	ResourceTextSerializer::get_serialized_properties(sample.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		if (!p_options.csv_headers) {
			// Without a header the reader maps the cells by position: always the same columns.
			if (_is_csv_positional_column(info)) {
				columns.push_back(info);
			}
			continue;
		}
		bool used = !(info.name == "resource_local_to_scene" || info.name == "resource_name");
		for (int i = 0; i < list.size() && !used; i++) {
			const Ref<Resource> element = list[i];
			used = !ResourceTextSerializerInternal::is_skipped_default(info.name, element->get(info.name));
		}
		if (used) {
			columns.push_back(info);
		}
	}

	String text;
	if (p_options.csv_headers) {
		Vector<String> header;
		for (const PropertyInfo &info : columns) {
			header.push_back(info.name);
		}
		text += CSV::write_row(header, delimiter);
	}
	for (int i = 0; i < list.size(); i++) {
		const Ref<Resource> element = list[i];
		Vector<String> cells;
		for (const PropertyInfo &info : columns) {
			bool omit = false;
			const Variant value = ResourceTextSerializerInternal::encode_plain_value(element->get(info.name), info, p_options.enums_as_names, p_options.full_precision_floats, vformat("%s/%d/%s", list_info.name, i, info.name), omit);
			cells.push_back(omit ? String() : _csv_cell_text(value));
		}
		text += CSV::write_row(cells, delimiter);
	}
	r_text = text;
	return OK;
}

Error CSV::parse_resource(const String &p_text, const String &p_type_hint, const ResourceTextSerializer::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	if (hint.is_empty()) {
		r_error = "A CSV file has no type of its own: load it with a type hint, for example ResourceLoader.load(path, \"MyList\").";
		return ERR_INVALID_PARAMETER;
	}
	String instantiate_error;
	const Ref<Resource> probe = ResourceTextSerializer::instantiate_type(hint, instantiate_error);
	if (probe.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_PARAMETER;
	}
	PropertyInfo list_info;
	const Error err = _find_csv_list(probe, list_info, r_error);
	if (err != OK) {
		return err;
	}

	const Vector<Vector<String>> rows = CSV::parse_rows(p_text, _csv_delimiter(p_options));
	Array items;
	Vector<String> header;
	int first_row = 1;
	if (!p_options.csv_headers) {
		// No header row: the columns are the stored properties of the element class.
		String element_error;
		const Ref<Resource> sample = _instantiate_element(probe->get(list_info.name), element_error);
		if (sample.is_null()) {
			r_error = element_error;
			return ERR_INVALID_DATA;
		}
		LocalVector<PropertyInfo> properties;
		ResourceTextSerializer::get_serialized_properties(sample.ptr(), properties);
		for (const PropertyInfo &info : properties) {
			if (_is_csv_positional_column(info)) {
				header.push_back(info.name);
			}
		}
		first_row = 0;
	} else if (!rows.is_empty()) {
		header = rows[0];
		for (int c = 0; c < header.size(); c++) {
			header.write[c] = header[c].strip_edges();
		}
	}
	if (!rows.is_empty()) {
		bool warned = false;
		for (int r = first_row; r < rows.size(); r++) {
			const Vector<String> &row = rows[r];
			if (row.size() > header.size() && !warned) {
				WARN_PRINT(vformat("CSV row %d has more cells than the header; extra cells are skipped.", r + 1));
				warned = true;
			}
			Dictionary item;
			for (int c = 0; c < MIN(row.size(), header.size()); c++) {
				if (!header[c].is_empty()) {
					item[header[c]] = row[c];
				}
			}
			items.push_back(item);
		}
	}

	Dictionary tree;
	tree[ResourceTextSerializer::KEY_TYPE] = hint;
	tree[list_info.name] = items;
	return ResourceTextSerializer::decode_resource(tree, hint, r_resource, r_error);
}
