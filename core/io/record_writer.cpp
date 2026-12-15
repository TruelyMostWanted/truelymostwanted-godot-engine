/**************************************************************************/
/*  record_writer.cpp                                                     */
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

#include "record_writer.h"

#include "core/io/data_layout_column.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/key_value_scanner.h"
#include "core/io/record_reader.h"
#include "core/object/class_db.h"

// RecordWriter.

void RecordWriter::_flush() {
	if (buffer_mode || file.is_null() || output.is_empty()) {
		return;
	}
	file->store_buffer(output.ptr(), output.size());
	output.clear();
}

void RecordWriter::_write_utf8(const char *p_utf8, int p_length) {
	if (error != OK || p_length <= 0) {
		return;
	}
	const uint32_t old_size = output.size();
	output.resize(old_size + p_length);
	memcpy(output.ptr() + old_size, p_utf8, p_length);
	bytes_written += p_length;
	last_byte = (uint8_t)p_utf8[p_length - 1];
	if (!buffer_mode && output.size() >= (uint32_t)CHUNK_SIZE) {
		_flush();
	}
}

void RecordWriter::_write(const String &p_text) {
	const CharString utf8 = p_text.utf8();
	_write_utf8(utf8.get_data(), utf8.length());
}

void RecordWriter::_clear_output() {
	output.clear();
	bytes_written = 0;
	last_byte = 0;
}

void RecordWriter::_release() {
	if (counted) {
		RecordWindow::live_count.decrement();
		counted = false;
	}
	written_keys.reset();
	cells.reset();
	present.reset();
}

Error RecordWriter::_fail(Error p_error, const String &p_message) {
	if (error != OK) {
		return error;
	}
	error = p_error;
	error_message = p_message;
	// Nothing replaces the original file: the temporary file goes.
	if (file.is_valid()) {
		file.unref();
		DirAccess::remove_absolute(temp_path);
	}
	output.reset();
	opened = false;
	_release();
	return error;
}

Error RecordWriter::_fail_file(const String &p_message) {
	DirAccess::remove_absolute(temp_path);
	output.reset();
	opened = false;
	_release();
	error = ERR_FILE_CANT_WRITE;
	error_message = p_message;
	return error;
}

Error RecordWriter::abort(const String &p_message) {
	return _fail(ERR_INVALID_DATA, p_message);
}

Error RecordWriter::_open(const String &p_path, bool p_buffer, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	close();
	error = OK;
	error_message = String();
	options = p_options;
	if (options.is_null()) {
		options.instantiate();
	}
	format = p_format;
	text_options = SerializerOptions::get_text_options(options, p_format);
	path = p_path;
	buffer_mode = p_buffer;
	record_mode = true;
	begun = false;
	record_count = 0;
	_clear_output();
	if (!buffer_mode) {
		temp_path = path + ".tmp";
		Error open_error = OK;
		file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
		if (file.is_null()) {
			error = open_error;
			error_message = vformat("Cannot open \"%s\" for writing.", temp_path);
			return error;
		}
	}
	opened = true;
	counted = true;
	RecordWindow::live_count.increment();
	return OK;
}

Error RecordWriter::open_file(const String &p_path, const Ref<SerializerOptions> &p_options, const String &p_extension, const Ref<Resource> &p_format) {
	extension = p_extension;
	return _open(p_path, false, p_options, p_format);
}

Error RecordWriter::open_bytes(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	return _open(String(), true, p_options, p_format);
}

void RecordWriter::set_table_name(const String &p_name) {
	ERR_FAIL_COND_MSG(begun, "Set the table name before the first record.");
	table_name = p_name;
}

void RecordWriter::set_row_name(const String &p_name) {
	ERR_FAIL_COND_MSG(begun, "Set the row name before the first record.");
	row_name = p_name;
}

void RecordWriter::set_key_column(const String &p_column) {
	ERR_FAIL_COND_MSG(begun, "Set the key column before the first record.");
	key_column = p_column;
	const int *found = column_indices.getptr(key_column);
	key_index = found ? *found : -1;
}

void RecordWriter::set_columns(const PackedStringArray &p_columns) {
	ERR_FAIL_COND_MSG(begun, "Set the columns before the first record.");
	columns.clear();
	column_indices.clear();
	for (const String &column : p_columns) {
		if (!column_indices.has(column)) {
			column_indices.insert(column, columns.size());
			columns.push_back(column);
		}
	}
	set_key_column(key_column);
}

PackedStringArray RecordWriter::get_columns() const {
	PackedStringArray names;
	for (const String &column : columns) {
		names.push_back(column);
	}
	return names;
}

String RecordWriter::_key_text() const {
	return key_index >= 0 ? DataTable::value_to_text(cells[key_index]) : String();
}

Dictionary RecordWriter::_record_tree(bool p_skip_null) const {
	Dictionary record;
	for (uint32_t column = 0; column < columns.size(); column++) {
		if (int(column) == key_index || !present[column]) {
			continue;
		}
		const Variant value = DataTableRecords::to_tree_value(cells[column]);
		if (p_skip_null && value.get_type() == Variant::NIL) {
			continue;
		}
		record[columns[column]] = value;
	}
	return record;
}

Error RecordWriter::_write_cells() {
	if (!begun) {
		begun = true;
		const Error err = _write_begin();
		if (err != OK) {
			return _fail(err, error_message.is_empty() ? String("The beginning cannot be written.") : error_message);
		}
	}
	if (key_index >= 0) {
		if (!present[key_index]) {
			return _fail(ERR_INVALID_DATA, vformat("row %d has no Key, a dictionary of records needs one", record_count));
		}
		if (!keys_checked) {
			const String key = _key_text();
			if (written_keys.has(key)) {
				return _fail(ERR_INVALID_DATA, vformat("the Key \"%s\" of row %d is repeated, a dictionary of records needs unique keys", key, record_count));
			}
			written_keys.insert(key);
		}
	}
	const Error err = _write_record();
	if (err != OK) {
		return _fail(err, error_message);
	}
	record_count++;
	return error;
}

Error RecordWriter::write_row_from(const DataTableRowSource &p_source, int p_row) {
	ERR_FAIL_COND_V_MSG(!opened, error != OK ? error : ERR_UNCONFIGURED, "The writer is closed.");
	if (columns.is_empty() && !begun) {
		PackedStringArray names;
		for (int column = 0; column < p_source.get_column_count(); column++) {
			names.push_back(p_source.get_column_name(column));
		}
		set_columns(names);
	}
	const int count = MIN(int(columns.size()), p_source.get_column_count());
	cells.resize(columns.size());
	present.resize(columns.size());
	for (uint32_t column = 0; column < columns.size(); column++) {
		present[column] = int(column) < count && p_source.get_cell(p_row, column, cells[column]);
	}
	return _write_cells();
}

Error RecordWriter::write_record(const Dictionary &p_record) {
	ERR_FAIL_COND_V_MSG(!opened, error != OK ? error : ERR_UNCONFIGURED, "The writer is closed.");
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		const String name = entry.key;
		if (column_indices.has(name)) {
			continue;
		}
		if (begun && _columns_fixed()) {
			return _fail(ERR_INVALID_DATA, vformat("The field \"%s\" is no column of the table (the header is written).", name));
		}
		column_indices.insert(name, columns.size());
		columns.push_back(name);
		if (name == key_column) {
			key_index = columns.size() - 1;
		}
	}
	cells.resize(columns.size());
	present.resize(columns.size());
	for (uint32_t column = 0; column < columns.size(); column++) {
		present[column] = 0;
	}
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		const int column = column_indices[String(entry.key)];
		cells[column] = entry.value;
		present[column] = 1;
	}
	return _write_cells();
}

Error RecordWriter::write_row(const Array &p_values) {
	ERR_FAIL_COND_V_MSG(!opened, error != OK ? error : ERR_UNCONFIGURED, "The writer is closed.");
	ERR_FAIL_COND_V_MSG(p_values.size() > int(columns.size()), ERR_INVALID_PARAMETER, vformat("The row has %d values, but the writer has %d columns (set_columns() first).", p_values.size(), columns.size()));
	cells.resize(columns.size());
	present.resize(columns.size());
	for (uint32_t column = 0; column < columns.size(); column++) {
		present[column] = int(column) < p_values.size();
		if (present[column]) {
			cells[column] = p_values[column];
		}
	}
	return _write_cells();
}

Error RecordWriter::write_records(const Array &p_records) {
	for (const Variant &record : p_records) {
		const Error err = record.get_type() == Variant::DICTIONARY ? write_record(record) : write_row(record);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Error RecordWriter::write_comment(const String &p_text) {
	ERR_FAIL_COND_V_MSG(!opened, error != OK ? error : ERR_UNCONFIGURED, "The writer is closed.");
	if (!begun) {
		begun = true;
		const Error err = _write_begin();
		if (err != OK) {
			return _fail(err, error_message);
		}
	}
	return _write_comment(p_text);
}

Error RecordWriter::close() {
	if (!opened) {
		return error;
	}
	if (!begun) {
		begun = true;
		const Error begin_error = _write_begin();
		if (begin_error != OK) {
			return _fail(begin_error, error_message.is_empty() ? String("The beginning cannot be written.") : error_message);
		}
	}
	const Error end_error = _write_end();
	if (end_error != OK) {
		return _fail(end_error, error_message.is_empty() ? String("The end cannot be written.") : error_message);
	}
	if (!buffer_mode) {
		_flush();
		const Error file_error = file->get_error();
		file.unref();
		if (file_error != OK && file_error != ERR_FILE_EOF) {
			return _fail_file(vformat("Cannot write \"%s\".", temp_path));
		}
		// The rename replaces the original in one step (it is removed by the rename itself on Windows).
		Ref<DirAccess> dir = DirAccess::create_for_path(path);
		if (dir->rename(temp_path, path) != OK) {
			return _fail_file(vformat("Cannot rename \"%s\" to \"%s\".", temp_path, path));
		}
		output.reset();
	}
	opened = false;
	_release();
	return OK;
}

String RecordWriter::get_text() const {
	ERR_FAIL_COND_V_MSG(!buffer_mode, String(), "The writer writes a file: get_text() is for open_buffer().");
	return String::utf8((const char *)output.ptr(), output.size());
}

PackedByteArray RecordWriter::get_buffer() const {
	ERR_FAIL_COND_V_MSG(!buffer_mode, PackedByteArray(), "The writer writes a file: get_buffer() is for open_buffer().");
	PackedByteArray bytes;
	bytes.resize(output.size());
	if (!output.is_empty()) {
		memcpy(bytes.ptrw(), output.ptr(), output.size());
	}
	return bytes;
}

RecordWriter::~RecordWriter() {
	close();
}

void RecordWriter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_table_name", "name"), &RecordWriter::set_table_name);
	ClassDB::bind_method(D_METHOD("get_table_name"), &RecordWriter::get_table_name);
	ClassDB::bind_method(D_METHOD("set_row_name", "name"), &RecordWriter::set_row_name);
	ClassDB::bind_method(D_METHOD("get_row_name"), &RecordWriter::get_row_name);
	ClassDB::bind_method(D_METHOD("set_key_column", "column"), &RecordWriter::set_key_column);
	ClassDB::bind_method(D_METHOD("get_key_column"), &RecordWriter::get_key_column);
	ClassDB::bind_method(D_METHOD("set_columns", "columns"), &RecordWriter::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &RecordWriter::get_columns);
	ClassDB::bind_method(D_METHOD("write_record", "record"), &RecordWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_row", "values"), &RecordWriter::write_row);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &RecordWriter::write_records);
	ClassDB::bind_method(D_METHOD("write_comment", "text"), &RecordWriter::write_comment);
	ClassDB::bind_method(D_METHOD("get_record_count"), &RecordWriter::get_record_count);
	ClassDB::bind_method(D_METHOD("is_open"), &RecordWriter::is_open);
	ClassDB::bind_method(D_METHOD("get_path"), &RecordWriter::get_path);
	ClassDB::bind_method(D_METHOD("get_error"), &RecordWriter::get_error);
	ClassDB::bind_method(D_METHOD("get_error_message"), &RecordWriter::get_error_message);
	ClassDB::bind_method(D_METHOD("close"), &RecordWriter::close);
	ClassDB::bind_method(D_METHOD("get_text"), &RecordWriter::get_text);
	ClassDB::bind_method(D_METHOD("get_buffer"), &RecordWriter::get_buffer);
}

// CSVRecordWriter.

void CSVRecordWriter::_write_field(const String &p_field) {
	bool quote = p_field.is_empty() || p_field[0] == ' ' || p_field[p_field.length() - 1] == ' ';
	for (int i = 0; i < p_field.length() && !quote; i++) {
		const char32_t c = p_field[i];
		quote = c == delimiter || c == '"' || c == '\n' || c == '\r';
	}
	if (!quote) {
		_write(p_field);
		return;
	}
	_write_ascii("\"");
	_write(p_field.replace("\"", "\"\""));
	_write_ascii("\"");
}

void CSVRecordWriter::_write_delimiter() {
	const char text = char(delimiter);
	_write_utf8(&text, 1);
}

Error CSVRecordWriter::_write_begin() {
	const String text = text_options.csv_delimiter;
	delimiter = text.is_empty() ? ',' : text[0];
	if (extension == "tsv" && text == ",") {
		delimiter = '\t';
	}
	if (delimiter > 0x7F) {
		error_message = "CSVRecordWriter needs an ASCII delimiter (the CSVRecordReader reads no other).";
		return ERR_INVALID_PARAMETER;
	}
	if (!text_options.csv_headers) {
		return OK;
	}
	for (uint32_t column = 0; column < columns.size(); column++) {
		if (column > 0) {
			_write_delimiter();
		}
		if (column == 0 && !marked_key.is_empty() && columns[0] == marked_key) {
			continue; // The empty corner cell marks the first column as the row keys.
		}
		_write_field(columns[column]);
	}
	_write_ascii("\n");
	return OK;
}

Error CSVRecordWriter::_write_record() {
	for (uint32_t column = 0; column < columns.size(); column++) {
		if (column > 0) {
			_write_delimiter();
		}
		if (present[column]) {
			_write_field(DataTable::value_to_text(cells[column]));
		}
	}
	_write_ascii("\n");
	return OK;
}

Ref<CSVRecordWriter> CSVRecordWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	return _open_as<CSVRecordWriter>(p_path, false, p_options, p_format);
}

Ref<CSVRecordWriter> CSVRecordWriter::open_buffer(const Ref<SerializerOptions> &p_options, const Ref<CSV> &p_format) {
	return _open_as<CSVRecordWriter>(String(), true, p_options, p_format);
}

void CSVRecordWriter::_bind_methods() {
	ClassDB::bind_static_method("CSVRecordWriter", D_METHOD("open", "path", "options", "format"), &CSVRecordWriter::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
	ClassDB::bind_static_method("CSVRecordWriter", D_METHOD("open_buffer", "options", "format"), &CSVRecordWriter::open_buffer, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<CSV>()));
}

// INIRecordWriter.

static bool _ini_writer_header(const String &p_line, String &r_name) {
	const String line = p_line.strip_edges();
	if (line.length() < 2 || line[0] != '[' || line[line.length() - 1] != ']') {
		return false;
	}
	r_name = line.substr(1, line.length() - 2).strip_edges();
	return true;
}

static bool _ini_writer_comment(const String &p_line) {
	const String line = p_line.strip_edges();
	return !line.is_empty() && (line[0] == ';' || line[0] == '#');
}

bool INIRecordWriter::split_table_text(const String &p_text, const String &p_table, TableText &r_text) {
	r_text = TableText();
	r_text.before = p_text;
	const Vector<String> lines = p_text.split("\n");
	// The empty element after a final line break is no line of a block.
	const int line_count = lines.size() > 0 && lines[lines.size() - 1].is_empty() ? lines.size() - 1 : lines.size();
	// A section starts with the comment lines directly above its header; it ends where the next section starts.
	LocalVector<int> starts;
	LocalVector<int> headers;
	LocalVector<bool> own;
	LocalVector<String> names;
	bool listed = false;
	bool bare = false;
	for (int i = 0; i < lines.size(); i++) {
		String name;
		if (!_ini_writer_header(lines[i], name)) {
			continue;
		}
		int start = i;
		const int limit = headers.is_empty() ? 0 : headers[headers.size() - 1] + 1;
		while (start > limit && _ini_writer_comment(lines[start - 1])) {
			start--;
		}
		const bool mine = !name.is_empty() && INIRecordReader::get_section_table(name) == p_table;
		if (mine && name.length() > p_table.length()) {
			listed = true;
			if (r_text.separator.is_empty()) {
				r_text.separator = name.substr(p_table.length(), 1);
			}
		} else if (mine) {
			bare = true;
		}
		starts.push_back(start);
		headers.push_back(i);
		own.push_back(mine);
		names.push_back(name);
	}
	r_text.one_section = bare && !listed;
	if (bare && listed) {
		// `[item]` next to `[item_1]` or `[item.0]` is no record of the list (the reader skips it): it stays as it is.
		for (uint32_t k = 0; k < headers.size(); k++) {
			own[k] = own[k] && names[k] != p_table;
		}
	}
	int first = -1;
	for (uint32_t k = 0; k < headers.size(); k++) {
		if (own[k]) {
			first = int(k);
			break;
		}
	}
	if (first == -1) {
		return false;
	}
	// The text before the first header of the table (with its comment lines), every other section after it.
	r_text.before = String("\n").join(lines.slice(0, headers[first]));
	if (headers[first] > 0) {
		r_text.before += "\n";
	}
	PackedStringArray kept;
	for (uint32_t k = first; k < headers.size(); k++) {
		const int end = k + 1 < headers.size() ? starts[k + 1] : line_count;
		if (own[k]) {
			r_text.names.push_back(names[k]);
			r_text.blocks.push_back(lines.slice(k == uint32_t(first) ? headers[k] : starts[k], MAX(end, headers[k] + 1)));
			continue;
		}
		if (kept.is_empty() && k > uint32_t(first) && own[k - 1]) {
			r_text.rest_after = int(r_text.blocks.size()) - 1;
		}
		for (int i = starts[k]; i < (k + 1 < headers.size() ? starts[k + 1] : lines.size()); i++) {
			kept.push_back(lines[i]);
		}
	}
	r_text.rest = String("\n").join(kept);
	return true;
}

Error INIRecordWriter::_write_begin() {
	rest = String();
	one_section = false;
	held = String();
	held_body = String();
	old_sections.clear();
	old_blocks.clear();
	record_sections.clear();
	next_number = 0;
	rest_after = -1;
	last_block = -2;
	last_blank = false;
	const bool merge = _is_buffer_mode() ? has_base_text : FileAccess::exists(path);
	if (!merge) {
		return OK;
	}
	// The file keeps its other tables (#728).
	TableText text;
	const bool found = split_table_text(_is_buffer_mode() ? base_text : FileAccess::get_file_as_string(path), _get_table_name_or_default(), text);
	if (!text.separator.is_empty()) {
		text_options.ini_list_separator = text.separator;
	}
	rest = text.rest;
	one_section = text.one_section && key_index < 0;
	for (uint32_t k = 0; k < text.names.size(); k++) {
		if (!old_sections.has(text.names[k])) {
			old_sections.insert(text.names[k], int(k));
		}
	}
	// The numbered sections keep their names in file order (`[item_1]`, `[item_5]`, `[item_01]`): an edit does not rename
	// them. New records count on from the largest number.
	const String table = _get_table_name_or_default();
	HashSet<String> listed;
	for (const String &name : text.names) {
		const String id = name.length() > table.length() ? name.substr(table.length() + 1).get_slicec('.', 0).get_slicec('/', 0) : String();
		if (!id.is_valid_int() || listed.has(id)) {
			continue;
		}
		listed.insert(id);
		record_sections.push_back(name.substr(0, table.length() + 1 + id.length()));
		next_number = MAX(next_number, id.to_int() + 1);
	}
	old_blocks = text.blocks;
	rest_after = text.rest_after;
	String before = text.before;
	if (!found && !before.strip_edges().is_empty()) {
		// Appended after the last section, one blank line apart.
		before = before.strip_edges(false, true) + "\n\n";
	}
	if (found || !before.strip_edges().is_empty()) {
		_write(before);
	}
	return OK;
}

String INIRecordWriter::_section_of_record() const {
	if (key_index >= 0) {
		return _get_table_name_or_default() + text_options.ini_list_separator + _key_text();
	}
	if (record_count < int64_t(record_sections.size())) {
		return record_sections[record_count];
	}
	return _get_table_name_or_default() + text_options.ini_list_separator + itos(next_number + record_count - int64_t(record_sections.size()));
}

// The lines of a section of the file with the keys of the record: a key whose value is the same keeps its line, a
// changed one gets the new value after its `=`, a key the record does not have goes, a new one follows the last key.
// Comment and blank lines stay, so the comments around a changed key do too (#578 edits the Tree dock's INI the same way).
String INIRecordWriter::_patch_block(const Vector<String> &p_lines, const LocalVector<int> &p_columns) const {
	HashMap<String, int> wanted;
	for (const int column : p_columns) {
		wanted.insert(columns[column], column);
	}
	HashSet<String> written;
	PackedStringArray result;
	int header = -1;
	int insert_at = -1;
	for (int i = 0; i < p_lines.size(); i++) {
		String name;
		String value;
		String scan_error;
		const KeyValueScanner::Kind kind = KeyValueScanner::classify(p_lines[i].trim_suffix("\r"), false, name, value, scan_error);
		if (kind == KeyValueScanner::KIND_SECTION && header < 0) {
			header = i;
			insert_at = result.size() + 1;
		} else if (kind == KeyValueScanner::KIND_ENTRY && header >= 0) {
			const HashMap<String, int>::ConstIterator column = wanted.find(name);
			if (!column) {
				continue; // The record has no such key.
			}
			written.insert(name);
			const Variant cell = DataTableRecords::to_tree_value(cells[column->value]);
			const String text = ResourceTreeMapper::ini_value_to_text(cell, text_options.ini_plain_values);
			const String old_text = value.trim_suffix("\r").strip_edges();
			bool same = text == old_text;
			if (!same) {
				const Variant old_value = ResourceTreeMapper::ini_text_to_value(old_text);
				bool valid = false;
				Variant equal;
				Variant::evaluate(Variant::OP_EQUAL, old_value, cell, equal, valid);
				same = valid && bool(equal) && (old_value.get_type() == cell.get_type() || (old_value.is_num() && cell.is_num()));
			}
			if (same) {
				result.push_back(p_lines[i]);
			} else {
				const String line = p_lines[i].trim_suffix("\r");
				const int equal_at = line.find_char('=');
				const bool space = line.substr(equal_at + 1).begins_with(" ");
				result.push_back(line.substr(0, equal_at + 1) + (space ? " " : "") + text + (p_lines[i].ends_with("\r") ? "\r" : ""));
			}
			insert_at = result.size();
			continue;
		}
		result.push_back(p_lines[i]);
	}
	const String cr = header >= 0 && p_lines[header].ends_with("\r") ? "\r" : "";
	// The line of a key in the result, -1 if the section has none.
	const auto line_of = [&](const String &p_key) -> int {
		for (int i = header + 1; header >= 0 && i < result.size(); i++) {
			String name;
			String value;
			String scan_error;
			const KeyValueScanner::Kind kind = KeyValueScanner::classify(result[i].trim_suffix("\r"), false, name, value, scan_error);
			if (kind == KeyValueScanner::KIND_ENTRY && name == p_key) {
				return i;
			}
		}
		return -1;
	};
	// A new key goes after the key of the previous column the section has, else before the one of the next column.
	for (int c = 0; c < (int)p_columns.size(); c++) {
		const String &key = columns[p_columns[c]];
		if (written.has(key)) {
			continue;
		}
		int at = insert_at < 0 ? result.size() : insert_at;
		bool placed = false;
		for (int p = c - 1; p >= 0 && !placed; p--) {
			const int line = line_of(columns[p_columns[p]]);
			if (line >= 0) {
				at = line + 1;
				placed = true;
			}
		}
		for (int n = c + 1; n < (int)p_columns.size() && !placed; n++) {
			const int line = line_of(columns[p_columns[n]]);
			if (line >= 0) {
				at = line;
				placed = true;
			}
		}
		result.insert(at, key.property_name_encode() + "=" + ResourceTreeMapper::ini_value_to_text(DataTableRecords::to_tree_value(cells[p_columns[c]]), text_options.ini_plain_values) + cr);
		written.insert(key);
	}
	return String("\n").join(result) + "\n";
}

// Writes the text of one section; a blank line apart from the one before, unless both were next to each other in the file.
void INIRecordWriter::_write_block(const String &p_text, int p_block) {
	const bool adjacent = p_block >= 0 && last_block >= 0 && p_block == last_block + 1;
	if (last_block != -2 && !last_blank && !adjacent) {
		_write("\n");
	}
	_write(p_text);
	last_block = p_block;
	last_blank = p_text.ends_with("\n\n") || p_text.ends_with("\n\r\n");
}

Error INIRecordWriter::_write_record() {
	if (ordered_columns != columns.size()) {
		// The order of the keys: the columns, sorted with sort_keys.
		ordered_columns = columns.size();
		order.clear();
		LocalVector<String> names;
		for (uint32_t column = 0; column < columns.size(); column++) {
			names.push_back(columns[column]);
		}
		if (text_options.sort_keys) {
			names.sort();
		}
		for (const String &name : names) {
			order.push_back(column_indices[name]);
		}
	}
	if (key_index >= 0) {
		const String key = _key_text();
		if (key.is_empty() || key.contains_char('.') || key.contains_char('/')) {
			error_message = vformat("The Key \"%s\" cannot be a section name: it is empty or holds '.' or '/'.", key);
			return ERR_INVALID_DATA;
		}
	}
	const String section = _section_of_record();
	if (section.contains_char('\n') || section.contains_char(']')) {
		error_message = vformat("\"%s\" is not a valid INI section name.", section);
		return ERR_INVALID_DATA;
	}
	LocalVector<int> keys;
	for (const int column : order) {
		if (column == key_index || !present[column]) {
			continue;
		}
		if (columns[column].is_empty()) {
			error_message = vformat("The section \"%s\" has an empty key.", section);
			return ERR_INVALID_DATA;
		}
		keys.push_back(column);
	}
	String body;
	for (const int column : keys) {
		body += columns[column].property_name_encode() + "=" + ResourceTreeMapper::ini_value_to_text(DataTableRecords::to_tree_value(cells[column]), text_options.ini_plain_values) + "\n";
	}
	if (one_section && record_count == 0) {
		// `[Window]` if no second record follows.
		const HashMap<String, int>::ConstIterator old = old_sections.find(_get_table_name_or_default());
		held = old ? _patch_block(old_blocks[old->value], keys) : "[" + _get_table_name_or_default() + "]\n" + body;
		held_body = body;
		return OK;
	}
	if (one_section && record_count == 1) {
		_write_block("[" + _get_table_name_or_default() + text_options.ini_list_separator + "0]\n" + held_body, -1);
		held = String();
	}
	const HashMap<String, int>::ConstIterator old = old_sections.find(section);
	if (old) {
		_write_block(_patch_block(old_blocks[old->value], keys), old->value);
	} else {
		_write_block("[" + section + "]\n" + body, -1);
	}
	return OK;
}

Error INIRecordWriter::_write_end() {
	if (one_section && record_count == 1) {
		const HashMap<String, int>::ConstIterator old = old_sections.find(_get_table_name_or_default());
		_write_block(held, old ? old->value : -1);
		held = String();
	}
	if (!rest.is_empty()) {
		const bool adjacent = rest_after >= 0 && last_block == rest_after;
		_write(rest.begins_with("\n") || record_count == 0 || last_blank || adjacent ? rest : "\n" + rest);
	}
	rest = String();
	return OK;
}

Error INIRecordWriter::_write_comment(const String &p_text) {
	ERR_FAIL_COND_V_MSG(p_text.contains_char('\n'), ERR_INVALID_PARAMETER, "An INI comment is one line.");
	_write("; " + p_text + "\n");
	return OK;
}

Ref<INIRecordWriter> INIRecordWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	return _open_as<INIRecordWriter>(p_path, false, p_options, p_format);
}

Ref<INIRecordWriter> INIRecordWriter::open_buffer(const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	return _open_as<INIRecordWriter>(String(), true, p_options, p_format);
}

void INIRecordWriter::_bind_methods() {
}

// JSONRecordWriter: the framing of JSON.stringify() around one stringified record at a time.

Error JSONRecordWriter::_write_begin() {
	indent = text_options.indent;
	end_statement = indent.is_empty() ? "" : "\n";
	spacing = text_options.json_spacing;
	colon = (indent.is_empty() && !(spacing & JSON::SPACE_AFTER_COLON)) ? ":" : ": ";
	comma = (indent.is_empty() && (spacing & JSON::SPACE_AFTER_COMMA)) ? ", " : ",";
	depth = 0;
	if (text_options.json_root_key) {
		_write("{" + end_statement + indent + JSON::stringify(_get_table_name_or_default()) + colon);
		depth = 1;
	}
	return OK;
}

Error JSONRecordWriter::_write_record() {
	String text = JSON::stringify_spaced(_record_tree(false), indent, text_options.sort_keys, true, spacing);
	if (!indent.is_empty()) {
		text = text.replace("\n", "\n" + indent.repeat(depth + 1));
	}
	const bool keyed = key_index >= 0;
	String head = record_count == 0 ? String(keyed ? "{" : "[") + end_statement : comma + end_statement;
	head += indent.repeat(depth + 1);
	if (keyed) {
		head += JSON::stringify(_key_text()) + colon;
	}
	_write(head + text);
	return OK;
}

Error JSONRecordWriter::_write_end() {
	const bool keyed = key_index >= 0;
	if (record_count == 0) {
		_write_ascii(keyed ? "{}" : "[]");
	} else {
		_write(end_statement + indent.repeat(depth) + (keyed ? "}" : "]"));
	}
	if (depth == 1) {
		_write(end_statement + "}");
	}
	return OK;
}

Ref<JSONRecordWriter> JSONRecordWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<JSON> &p_format) {
	return _open_as<JSONRecordWriter>(p_path, false, p_options, p_format);
}

Ref<JSONRecordWriter> JSONRecordWriter::open_buffer(const Ref<SerializerOptions> &p_options, const Ref<JSON> &p_format) {
	return _open_as<JSONRecordWriter>(String(), true, p_options, p_format);
}

void JSONRecordWriter::_bind_methods() {
}
