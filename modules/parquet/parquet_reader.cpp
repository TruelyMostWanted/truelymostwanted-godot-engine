/**************************************************************************/
/*  parquet_reader.cpp                                                    */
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

#include "parquet_reader.h"

#include "core/io/file_access_memory.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

static constexpr const char *PARQUET_COLUMNS_HINT = "Name the other columns in ParquetOptions.columns to read them.";
static constexpr uint32_t MAX_LISTED_NAMES = 32;

String ParquetReader::_get_message(const String &p_reason) const {
	return memory_mode ? vformat("Reading Parquet: %s", p_reason) : vformat("Reading \"%s\": %s", path, p_reason);
}

// ERR_UNAVAILABLE: the reason is the end of a sentence, `holds nested values`.
String ParquetReader::_get_column_reason(Error p_error, uint32_t p_column, const String &p_reason) const {
	return vformat(p_error == ERR_UNAVAILABLE ? "column \"%s\" %s." : "column \"%s\": %s.", footer.columns[p_column].name, p_reason);
}

// Keeps the first error.
void ParquetReader::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		message = _get_message(p_message);
	}
}

// `p_record` counts from 0; -1 = the whole column.
void ParquetReader::_fail_column(Error p_error, uint32_t p_column, const String &p_reason, int64_t p_record) {
	if (error != OK) {
		return;
	}
	String reason = _get_column_reason(p_error, p_column, p_reason);
	if (p_error == ERR_UNAVAILABLE) {
		reason += String(" ") + PARQUET_COLUMNS_HINT;
	}
	_fail(p_error, reason);
	error_record = int(MIN(p_record, int64_t(INT32_MAX) - 1)) + 1;
	error_column = int(p_column) + 1;
	error_name = footer.columns[p_column].name;
}

// The first one: a second column of the same name cannot be read. -1 = the file does not have it.
int64_t ParquetReader::_find_column(const String &p_name) const {
	for (uint32_t i = 0; i < footer.columns.size(); i++) {
		if (footer.columns[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

// No names: all columns.
bool ParquetReader::_select_columns(const Vector<String> &p_names) {
	HashSet<uint32_t> selected;
	for (const String &name : p_names) {
		const int64_t column = _find_column(name);
		if (column < 0) {
			_fail(ERR_DOES_NOT_EXIST, vformat("the file has no column \"%s\", which ParquetOptions.columns names.", name));
			error_name = name;
			return false;
		}
		selected.insert(uint32_t(column));
	}
	for (uint32_t i = 0; i < footer.columns.size(); i++) {
		if (p_names.is_empty() || selected.has(i)) {
			Cursor cursor;
			cursor.column = i;
			cursors.push_back(std::move(cursor));
		}
	}
	return true;
}

void ParquetReader::_start(const Ref<FileAccess> &p_file, const Ref<ParquetOptions> &p_options) {
	String reason;
	const Error end_error = ParquetFormat::read_file_end(p_file, footer, reason);
	if (end_error != OK) {
		_fail(end_error, reason + ".");
		return;
	}
	if (!_select_columns(ParquetOptions::resolve(p_options)->get_columns())) {
		footer.clear();
		return;
	}
	file = p_file;
	opened = true;
}

Ref<ParquetReader> ParquetReader::open(const String &p_path, const Ref<ParquetOptions> &p_options) {
	Ref<ParquetReader> reader;
	reader.instantiate();
	reader->path = p_path;
	Error open_error = OK;
	const Ref<FileAccess> opened_file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (opened_file.is_null()) {
		reader->_fail(open_error == OK ? ERR_FILE_CANT_OPEN : open_error, open_error == ERR_FILE_NOT_FOUND ? "the file does not exist." : "cannot open the file.");
		return reader;
	}
	reader->file_time = FileAccess::get_modified_time(p_path);
	reader->_start(opened_file, p_options);
	return reader;
}

void ParquetReader::release_file() {
	if (memory_mode || file.is_null()) {
		return;
	}
	if (file_size < 0) {
		file_size = int64_t(file->get_length());
		file_end_hash = ParquetFormat::hash_file_end(file);
	}
	for (Cursor &cursor : cursors) {
		cursor.pages = ParquetPageReader(); // It holds the file too.
		cursor.group = -1;
	}
	file.unref();
}

bool ParquetReader::is_file_changed() const {
	if (!opened || memory_mode || file.is_valid()) {
		return false;
	}
	return !FileAccess::exists(path) || FileAccess::get_modified_time(path) != file_time || FileAccess::get_size(path) != file_size;
}

bool ParquetReader::_open_again() {
	bool is_changed = is_file_changed();
	if (!is_changed) {
		Error open_error = OK;
		file = FileAccess::open(path, FileAccess::READ, &open_error);
		if (file.is_null()) {
			_fail(open_error == OK ? ERR_FILE_CANT_OPEN : open_error, "cannot open the file.");
			return false;
		}
		// The time counts whole seconds: the end of the file tells the rest.
		is_changed = int64_t(file->get_length()) != file_size || ParquetFormat::hash_file_end(file) != file_end_hash;
	}
	if (is_changed) {
		file.unref();
		file_size = -2; // It stays another file.
		_fail(ERR_FILE_CORRUPT, "the file changed since it was opened.");
		return false;
	}
	return true;
}

Ref<ParquetReader> ParquetReader::open_bytes(const PackedByteArray &p_bytes, const Ref<ParquetOptions> &p_options) {
	Ref<ParquetReader> reader;
	reader.instantiate();
	reader->memory_mode = true;
	reader->backing = p_bytes;
	Ref<FileAccessMemory> memory;
	memory.instantiate();
	// A memory file without data is an error for FileAccessMemory: no bytes need an address too.
	static const uint8_t no_bytes = 0;
	memory->open_custom(reader->backing.is_empty() ? &no_bytes : reader->backing.ptr(), reader->backing.size());
	reader->_start(memory, p_options);
	return reader;
}

TypedArray<DataLayoutColumn> ParquetReader::get_columns() const {
	TypedArray<DataLayoutColumn> list;
	for (const ParquetColumn &column : footer.columns) {
		Ref<DataLayoutColumn> layout_column;
		layout_column.instantiate();
		layout_column->set_name(column.name);
		layout_column->set_value_type(Variant::Type(column.value_type));
		list.push_back(layout_column);
	}
	return list;
}

// The group that holds the record: the last one that does not start behind it, so groups without records are passed over.
uint32_t ParquetReader::_find_group(int64_t p_record) const {
	uint32_t low = 0;
	uint32_t high = footer.groups.size();
	while (low + 1 < high) {
		const uint32_t middle = low + (high - low) / 2;
		if (footer.groups[middle].first_record <= p_record) {
			low = middle;
		} else {
			high = middle;
		}
	}
	return low;
}

Error ParquetReader::_open_part(ParquetPageReader &r_pages, uint32_t p_column, uint32_t p_group, String &r_message) const {
	return r_pages.open(file, footer.columns[p_column], footer.groups[p_group].parts[p_column], r_message);
}

// Unpacks the page that holds the record. The pages in front of it are passed over.
Error ParquetReader::_fill(Cursor &r_cursor, int64_t p_record, String &r_message) {
	const uint32_t group = _find_group(p_record);
	if (r_cursor.group != int64_t(group) || p_record < r_cursor.first_record) {
		r_cursor.group = -1;
		const Error open_error = _open_part(r_cursor.pages, r_cursor.column, group, r_message);
		if (open_error != OK) {
			return open_error;
		}
		r_cursor.group = group;
	}
	r_cursor.record_count = 0;
	const int64_t group_first = footer.groups[group].first_record;
	while (true) {
		const Error page_error = r_cursor.pages.next_page(r_message);
		if (page_error == ERR_FILE_EOF) {
			r_message = "the pages end too early";
			return ERR_FILE_CORRUPT;
		}
		if (page_error != OK) {
			return page_error;
		}
		const int64_t first = group_first + r_cursor.pages.get_first_record();
		const int64_t count = r_cursor.pages.get_record_count();
		if (p_record >= first + count) {
			continue;
		}
		const Error read_error = r_cursor.pages.read_page(r_cursor.values, r_message);
		if (read_error == OK) {
			r_cursor.first_record = first;
			r_cursor.record_count = count;
		}
		return read_error;
	}
}

Error ParquetReader::seek_record(int64_t p_index) {
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The ParquetReader is not open.");
	if (p_index < 0 || p_index > footer.record_count) {
		return ERR_PARAMETER_RANGE_ERROR;
	}
	record_index = p_index;
	return OK;
}

bool ParquetReader::_load_record() {
	if (!opened || error != OK) {
		return false;
	}
	// Before the end is checked: a table without records must not lose a column without a word.
	for (const Cursor &cursor : cursors) {
		if (footer.columns[cursor.column].value_type == Variant::NIL) {
			_fail_column(ERR_UNAVAILABLE, cursor.column, footer.unreadable[cursor.column], -1);
			return false;
		}
	}
	if (record_index >= footer.record_count) {
		return false;
	}
	for (Cursor &cursor : cursors) {
		if (record_index < cursor.first_record || record_index >= cursor.first_record + cursor.record_count) {
			if (file.is_null() && !_open_again()) {
				return false;
			}
			String reason;
			const Error fill_error = _fill(cursor, record_index, reason);
			if (fill_error != OK) {
				_fail_column(fill_error, cursor.column, reason, record_index);
				return false;
			}
		}
	}
	return true;
}

Variant ParquetReader::read_record() {
	if (!_load_record()) {
		return Variant();
	}
	Dictionary record;
	for (const Cursor &cursor : cursors) {
		const Variant value = cursor.values.get_value(uint32_t(record_index - cursor.first_record));
		if (value.get_type() != Variant::NIL) {
			record[String(footer.columns[cursor.column].name)] = value;
		}
	}
	record_index++;
	return record;
}

bool ParquetReader::read_cells(LocalVector<Variant> &r_cells) {
	if (!_load_record()) {
		return false;
	}
	r_cells.resize(footer.columns.size());
	for (const Cursor &cursor : cursors) {
		r_cells[cursor.column] = cursor.values.get_value(uint32_t(record_index - cursor.first_record));
	}
	record_index++;
	return true;
}

void ParquetReader::leave_out_unreadable_columns() {
	for (uint32_t i = cursors.size(); i > 0; i--) {
		if (footer.columns[cursors[i - 1].column].value_type == Variant::NIL) {
			cursors.remove_at(i - 1);
		}
	}
}

String ParquetReader::get_column_issue(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, int(footer.columns.size()), String());
	const uint32_t column = uint32_t(p_column);
	return footer.columns[column].value_type == Variant::NIL ? _get_column_reason(ERR_UNAVAILABLE, column, footer.unreadable[column]) : String();
}

ParquetOptions::CompressionKind ParquetReader::get_compression() const {
	for (const ParquetGroup &group : footer.groups) {
		if (group.record_count > 0 && !group.parts.is_empty()) {
			return ParquetOptions::CompressionKind(group.parts[0].compression);
		}
	}
	return ParquetOptions::COMPRESSION_ZSTD;
}

int ParquetReader::get_records_per_group() const {
	int64_t largest = 0;
	for (const ParquetGroup &group : footer.groups) {
		largest = MAX(largest, group.record_count);
	}
	// The number the writer stored, unless a group proves it wrong.
	if (footer.records_per_group > 0 && footer.records_per_group >= largest) {
		return footer.records_per_group;
	}
	Ref<ParquetOptions> defaults;
	defaults.instantiate();
	// One group is a file that ended before its group was full: its size says only what a group holds at least.
	const int64_t count = footer.groups.size() > 1 ? largest : MAX(largest, int64_t(defaults->get_records_per_group()));
	return int(MIN(count, int64_t(ParquetOptions::MAX_RECORDS_PER_GROUP)));
}

Array ParquetReader::read_records(int64_t p_count) {
	Array records;
	for (int64_t i = 0; i < p_count; i++) {
		const Variant record = read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool ParquetReader::_check_range(const String &p_column, int64_t p_first, int64_t &r_count, uint32_t &r_column) const {
	ERR_FAIL_COND_V_MSG(!opened, false, "The ParquetReader is not open.");
	// A column that cannot be read stops only `read_record()`; a broken file stops everything.
	if (error != OK && error != ERR_UNAVAILABLE) {
		ERR_PRINT(message);
		return false;
	}
	const int64_t column = _find_column(p_column);
	if (column < 0) {
		String names;
		for (uint32_t i = 0; i < MIN(footer.columns.size(), MAX_LISTED_NAMES); i++) {
			names += (i == 0 ? String() : String(", ")) + String(footer.columns[i].name);
		}
		if (footer.columns.size() > MAX_LISTED_NAMES) {
			names += ", ...";
		}
		ERR_PRINT(_get_message(vformat("the file has no column \"%s\". Its columns are %s.", p_column, names)));
		return false;
	}
	r_column = uint32_t(column);
	if (footer.columns[r_column].value_type == Variant::NIL) {
		ERR_PRINT(_get_message(_get_column_reason(ERR_UNAVAILABLE, r_column, footer.unreadable[r_column])));
		return false;
	}
	if (p_first < 0 || p_first > footer.record_count) {
		ERR_PRINT(_get_message(vformat("the first record %d is outside the file, it has %d records.", p_first, footer.record_count)));
		return false;
	}
	const int64_t left = footer.record_count - p_first;
	r_count = r_count < 0 ? left : MIN(r_count, left);
	return true;
}

// `p_take` returns false when there is no memory for the values.
template <typename F>
bool ParquetReader::_read_range(uint32_t p_column, int64_t p_first, int64_t p_count, F p_take) {
	const int64_t end = p_first + p_count;
	int64_t next = p_first;
	if (file.is_null() && !_open_again()) {
		ERR_PRINT(message);
		return false;
	}
	Error read_error = OK;
	String reason;
	while (next < end && read_error == OK) {
		const uint32_t group = _find_group(next);
		const int64_t group_first = footer.groups[group].first_record;
		const int64_t group_end = MIN(end, group_first + footer.groups[group].record_count);
		ParquetPageReader pages;
		ParquetColumnValues values;
		read_error = _open_part(pages, p_column, group, reason);
		while (next < group_end && read_error == OK) {
			read_error = pages.next_page(reason);
			if (read_error == ERR_FILE_EOF) {
				read_error = ERR_FILE_CORRUPT;
				reason = "the pages end too early";
			}
			if (read_error != OK) {
				break;
			}
			const int64_t page_first = group_first + pages.get_first_record();
			const int64_t page_end = MIN(group_end, page_first + pages.get_record_count());
			if (page_end <= next) {
				continue;
			}
			read_error = pages.read_page(values, reason);
			if (read_error == OK && !p_take(values, uint32_t(next - page_first), uint32_t(page_end - next), next)) {
				read_error = ERR_OUT_OF_MEMORY;
				reason = "there is not enough memory for the values";
			}
			if (read_error == OK) {
				next = page_end;
			}
		}
	}
	if (read_error != OK) {
		if (read_error != ERR_UNAVAILABLE) {
			if (error == ERR_UNAVAILABLE) {
				// It stopped only `read_record()`; the broken page is the reason why the reader stops now.
				error = OK;
			}
			_fail_column(read_error, p_column, reason, next);
		}
		ERR_PRINT(_get_message(_get_column_reason(read_error, p_column, reason)));
		return false;
	}
	return true;
}

template <typename T>
Variant ParquetReader::_read_values(uint32_t p_column, LocalVector<T> ParquetColumnValues::*p_list, int64_t p_first, int64_t p_count) {
	Vector<T> result;
	const bool is_read = _read_range(p_column, p_first, p_count, [&result, p_list](const ParquetColumnValues &p_values, uint32_t p_from, uint32_t p_page_count, int64_t p_record) {
		const int64_t old_size = result.size();
		if (result.resize(old_size + p_page_count) != OK) {
			return false;
		}
		const LocalVector<T> &list = p_values.*p_list;
		T *target = result.ptrw() + old_size;
		for (uint32_t i = 0; i < p_page_count; i++) {
			target[i] = list[p_from + i];
		}
		return true;
	});
	return is_read ? Variant(result) : Variant();
}

Variant ParquetReader::read_column_values(const String &p_column, int64_t p_first, int64_t p_count) {
	uint32_t column = 0;
	if (!_check_range(p_column, p_first, p_count, column)) {
		return Variant();
	}
	switch (Variant::Type(footer.columns[column].value_type)) {
		case Variant::BOOL: {
			return _read_values<uint8_t>(column, &ParquetColumnValues::bools, p_first, p_count);
		} break;
		case Variant::INT: {
			return _read_values<int64_t>(column, &ParquetColumnValues::ints, p_first, p_count);
		} break;
		case Variant::FLOAT: {
			return _read_values<double>(column, &ParquetColumnValues::floats, p_first, p_count);
		} break;
		case Variant::STRING: {
			return _read_values<String>(column, &ParquetColumnValues::texts, p_first, p_count);
		} break;
		default: {
		} break;
	}
	Array result;
	const bool is_read = _read_range(column, p_first, p_count, [&result](const ParquetColumnValues &p_values, uint32_t p_from, uint32_t p_page_count, int64_t p_record) {
		const int old_size = result.size();
		if (int64_t(old_size) + p_page_count > INT32_MAX || result.resize(old_size + int(p_page_count)) != OK) {
			return false;
		}
		for (uint32_t i = 0; i < p_page_count; i++) {
			result[old_size + int(i)] = p_values.byte_arrays[p_from + i];
		}
		return true;
	});
	return is_read ? Variant(result) : Variant();
}

PackedInt64Array ParquetReader::get_missing_records(const String &p_column, int64_t p_first, int64_t p_count) {
	PackedInt64Array records;
	uint32_t column = 0;
	if (!_check_range(p_column, p_first, p_count, column)) {
		return records;
	}
	const bool is_read = _read_range(column, p_first, p_count, [&records](const ParquetColumnValues &p_values, uint32_t p_from, uint32_t p_page_count, int64_t p_record) {
		for (uint32_t i = 0; i < p_page_count; i++) {
			if (p_values.present[p_from + i] == 0 && records.push_back(p_record + i)) {
				return false;
			}
		}
		return true;
	});
	return is_read ? records : PackedInt64Array();
}

bool ParquetReader::is_eof() const {
	return !opened || error != OK || record_index >= footer.record_count;
}

Ref<DataResult> ParquetReader::get_result() const {
	return DataResult::create(Variant(), error, message, error_record, error_column, error_name);
}

void ParquetReader::close() {
	file.unref();
	cursors.reset();
	footer.clear();
	backing = PackedByteArray();
	opened = false;
}

void ParquetReader::_bind_methods() {
	ClassDB::bind_static_method("ParquetReader", D_METHOD("open", "path", "options"), &ParquetReader::open, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &ParquetReader::is_open);
	ClassDB::bind_method(D_METHOD("get_columns"), &ParquetReader::get_columns);
	ClassDB::bind_method(D_METHOD("get_record_count"), &ParquetReader::get_record_count);
	ClassDB::bind_method(D_METHOD("get_record_index"), &ParquetReader::get_record_index);
	ClassDB::bind_method(D_METHOD("seek_record", "index"), &ParquetReader::seek_record);
	ClassDB::bind_method(D_METHOD("read_record"), &ParquetReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &ParquetReader::read_records);
	ClassDB::bind_method(D_METHOD("read_column_values", "column", "first", "count"), &ParquetReader::read_column_values, DEFVAL(0), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_missing_records", "column", "first", "count"), &ParquetReader::get_missing_records, DEFVAL(0), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("is_eof"), &ParquetReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_result"), &ParquetReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &ParquetReader::close);
}
