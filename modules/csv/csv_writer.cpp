/**************************************************************************/
/*  csv_writer.cpp                                                        */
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

#include "csv_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

void CSVWriter::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		message = p_message;
	}
}

void CSVWriter::_begin(const Ref<CSVOptions> &p_options, const String &p_path_hint) {
	options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	const String set_separator = options->get_separator();
	if (!set_separator.is_empty()) {
		separator = set_separator[0];
	} else {
		separator = p_path_hint.get_extension().to_lower() == "tsv" ? '\t' : ',';
	}
	newline = options->get_line_ending() == CSVOptions::LINE_ENDING_CRLF ? "\r\n" : "\n";
	const Ref<DataLayout> layout = options->get_layout();
	if (layout.is_valid()) {
		PackedStringArray names;
		const TypedArray<DataLayoutColumn> layout_columns = layout->get_columns();
		for (int i = 0; i < layout_columns.size(); i++) {
			const Ref<DataLayoutColumn> column = layout_columns[i];
			if (column.is_valid()) {
				names.push_back(String(column->get_name()));
			}
		}
		if (!names.is_empty()) {
			_set_columns(names);
		}
	}
}

void CSVWriter::_set_columns(const PackedStringArray &p_columns) {
	columns = p_columns;
	column_set.clear();
	column_keys.clear();
	for (const String &name : columns) {
		column_set.insert(name);
		column_keys.push_back(name);
	}
	columns_known = true;
}

void CSVWriter::_open(const String &p_path, const Ref<CSVOptions> &p_options) {
	path = p_path;
	_begin(p_options, p_path);
	temp_path = p_path + ".tmp";
	Error open_error = OK;
	file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
	if (file.is_null()) {
		_fail(open_error == OK ? ERR_FILE_CANT_WRITE : open_error, vformat("Cannot open \"%s\" for writing.", temp_path));
		return;
	}
	opened = true;
}

Ref<CSVWriter> CSVWriter::open(const String &p_path, const Ref<CSVOptions> &p_options) {
	Ref<CSVWriter> writer;
	writer.instantiate();
	if (DataRequests::is_writing(p_path)) {
		writer->_fail(ERR_BUSY, vformat("\"%s\" is being saved in the background.", p_path));
		return writer;
	}
	writer->_open(p_path, p_options);
	return writer;
}

Ref<CSVWriter> CSVWriter::open_for_request(const String &p_path, const Ref<CSVOptions> &p_options) {
	Ref<CSVWriter> writer;
	writer.instantiate();
	writer->_open(p_path, p_options);
	return writer;
}

Ref<CSVWriter> CSVWriter::open_text(const Ref<CSVOptions> &p_options, const PackedStringArray &p_columns) {
	Ref<CSVWriter> writer;
	writer.instantiate();
	writer->text_mode = true;
	writer->_begin(p_options, String());
	if (!p_columns.is_empty()) {
		writer->_set_columns(p_columns);
	}
	writer->opened = true;
	return writer;
}

bool CSVWriter::value_to_text(const Variant &p_value, String &r_text) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			r_text = String();
			return true;
		case Variant::BOOL:
			r_text = bool(p_value) ? "true" : "false";
			return true;
		case Variant::FLOAT: {
			const double number = p_value;
			if (Math::is_nan(number)) {
				r_text = "nan";
			} else if (Math::is_inf(number)) {
				r_text = number > 0 ? "inf" : "-inf";
			} else {
				r_text = String::num_scientific(number);
			}
			return true;
		}
		case Variant::ARRAY: {
			const Array list = p_value;
			for (int i = 0; i < list.size(); i++) {
				const Variant::Type type = list[i].get_type();
				if (type == Variant::ARRAY || type == Variant::DICTIONARY || type == Variant::OBJECT) {
					return false;
				}
			}
			r_text = DataMapper::list_to_text(list);
			return true;
		}
		case Variant::DICTIONARY:
		case Variant::OBJECT:
			return false;
		default:
			r_text = String(p_value);
			return true;
	}
}

bool CSVWriter::_cell_text(const Variant &p_value, const String &p_column, String &r_text) {
	if (!value_to_text(p_value, r_text)) {
		_fail(ERR_INVALID_DATA, vformat("The column \"%s\" holds a Dictionary, an Object or a list of them; a CSV line holds simple values only (use CSVSerializer).", p_column));
		return false;
	}
	return true;
}

void CSVWriter::_write_cell(const String &p_cell, bool p_only_column) {
	bool quote = p_only_column && p_cell.is_empty();
	if (!quote && !p_cell.is_empty()) {
		const char32_t *chars = p_cell.ptr();
		const int length = p_cell.length();
		quote = chars[0] == ' ' || chars[length - 1] == ' ';
		for (int i = 0; i < length && !quote; i++) {
			quote = chars[i] == separator || chars[i] == '"' || chars[i] == '\n' || chars[i] == '\r';
		}
	}
	if (quote) {
		buffer += "\"" + p_cell.replace("\"", "\"\"") + "\"";
	} else {
		buffer += p_cell;
	}
}

void CSVWriter::_write_line(const Vector<String> &p_cells) {
	for (int i = 0; i < p_cells.size(); i++) {
		if (i > 0) {
			buffer += separator;
		}
		_write_cell(p_cells[i], p_cells.size() == 1);
	}
	buffer += newline;
	_flush(false);
}

void CSVWriter::_flush(bool p_force) {
	if (text_mode || file.is_null() || (!p_force && buffer.length() < BUFFER_SIZE)) {
		return;
	}
	if (!buffer.is_empty()) {
		const CharString utf8 = buffer.utf8();
		file->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
		written += utf8.length();
		buffer = String();
	}
}

Error CSVWriter::_write_header() {
	header_written = true;
	if (options->has_header() && columns_known) {
		Vector<String> cells;
		for (const String &name : columns) {
			cells.push_back(name);
		}
		_write_line(cells);
	}
	return error;
}

Error CSVWriter::write_record(const Variant &p_record) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The CSVWriter is not open.");
	if (p_record.get_type() != Variant::DICTIONARY) {
		_fail(ERR_INVALID_PARAMETER, "A CSV record is a Dictionary of column name to value.");
		return error;
	}
	const Dictionary record = p_record;
	if (!columns_known) {
		PackedStringArray names;
		for (const Variant &key : record.get_key_list()) {
			names.push_back(String(key));
		}
		_set_columns(names);
	}
	if (!header_written && _write_header() != OK) {
		return error;
	}
	int found = 0;
	record_values.clear();
	for (const Variant &key : column_keys) {
		const Variant *value = record.has(key) ? record.getptr(key) : nullptr;
		record_values.push_back(value);
		found += value ? 1 : 0;
	}
	// Every key is a column when as many columns (each name once) were found as the record has keys.
	if (found != record.size() || column_set.size() != column_keys.size()) {
		for (const Variant &key : record.get_key_list()) {
			if (!column_set.has(String(key))) {
				_fail(ERR_INVALID_DATA, vformat("The record has the column \"%s\", which the first record (or the layout) does not have.", String(key)));
				return error;
			}
		}
	}
	Vector<String> cells;
	cells.resize(columns.size());
	String *texts = cells.ptrw();
	for (int i = 0; i < columns.size(); i++) {
		if (record_values[i] && !_cell_text(*record_values[i], columns[i], texts[i])) {
			return error;
		}
	}
	_write_line(cells);
	return error;
}

Error CSVWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return error;
}

void CSVWriter::_discard() {
	if (file.is_valid()) {
		file.unref();
		DirAccess::remove_absolute(temp_path);
	}
}

Error CSVWriter::close_temp() {
	if (!opened) {
		return error;
	}
	opened = false;
	if (error == OK && !header_written) {
		_write_header();
	}
	if (text_mode) {
		return error;
	}
	if (error != OK) {
		_discard();
		return error;
	}
	_flush(true);
	if (FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}
	return error;
}

Error CSVWriter::close() {
	if (!opened || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot rename \"%s\" to \"%s\".", temp_path, path));
	}
	return error;
}

Ref<DataResult> CSVWriter::get_result() const {
	return DataResult::create(Variant(), error, message);
}

CSVWriter::~CSVWriter() {
	if (opened && !text_mode) {
		_discard();
	}
}

void CSVWriter::_bind_methods() {
	ClassDB::bind_static_method("CSVWriter", D_METHOD("open", "path", "options"), &CSVWriter::open, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &CSVWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &CSVWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &CSVWriter::close);
}
