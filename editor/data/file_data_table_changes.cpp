/**************************************************************************/
/*  file_data_table_changes.cpp                                           */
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

#include "file_data_table_changes.h"

#include "core/io/data_result.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "scene/main/load_request_data.h"

#include "modules/modules_enabled.gen.h" // For csv.

#ifdef MODULE_CSV_ENABLED
#include "modules/csv/csv_reader.h"
#include "modules/csv/csv_writer.h"
#endif

static constexpr int64_t BLOCK_SIZE = 1024 * 1024;

static bool _is_json_space(uint8_t p_char) {
	return p_char == ' ' || p_char == '\t' || p_char == '\r' || p_char == '\n';
}

bool FileDataTableTextSave::can_page(const String &p_path) {
	if (!DataTableView::is_pageable(p_path)) {
		return false;
	}
	const String extension = p_path.get_extension().to_lower();
	if (extension == "csv" || extension == "tsv") {
		return true;
	}
	if (extension != "json") {
		return false;
	}
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	uint8_t start[256];
	const int64_t size = file.is_valid() ? int64_t(file->get_buffer(start, MIN(uint64_t(sizeof(start)), file->get_length()))) : 0;
	int64_t i = size >= 3 && start[0] == 0xEF && start[1] == 0xBB && start[2] == 0xBF ? 3 : 0;
	while (i < size && _is_json_space(start[i])) {
		i++;
	}
	return i < size && start[i] == '[';
}

bool FileDataTableTextSave::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		message = p_message;
	}
	return false;
}

Error FileDataTableTextSave::open(const DataTableView *p_view, const LocalVector<int32_t> &p_order) {
	view = p_view;
	order = p_order;
	path = view->get_path();
	json = path.has_extension("json");
	for (const ChangedColumn &column : view->get_changed_columns()) {
		names.push_back(column.name);
	}
	if (DataRequests::is_writing(path)) {
		_fail(ERR_BUSY, TTR("the file is being saved in the background."));
		return error;
	}
#ifdef MODULE_CSV_ENABLED
	if (!json) {
		const Ref<CSVReader> reader = CSVReader::open(path);
		separator = char(reader->get_separator()[0]);
		if (!reader->is_open() || reader->get_column_names().size() != int(names.size())) {
			_fail(ERR_FILE_CORRUPT, TTR("the file changed since it was read."));
			return error;
		}
	}
#endif
	Error err = OK;
	source = FileAccess::open(path, FileAccess::READ, &err);
	if (source.is_null()) {
		_fail(err == OK ? ERR_FILE_CANT_OPEN : err, TTR("the file cannot be opened."));
		return error;
	}
	const String temp = path + ".tmp";
	target = FileAccess::open(temp, FileAccess::WRITE, &err);
	if (target.is_null()) {
		_fail(err == OK ? ERR_FILE_CANT_WRITE : err, vformat(TTR("\"%s\" cannot be written."), temp.get_file()));
		return error;
	}
	temp_path = temp;
	_read_block();
	if (json) {
		// The start of the file up to the first record stays; the space behind the `[` also stands between the records.
		int64_t i = _skip_bom();
		while (i < input_size && _is_json_space(input[i])) {
			i++;
		}
		if (i >= input_size || input[i] != '[') {
			_fail(ERR_FILE_CORRUPT, TTR("the file changed since it was read."));
			return error;
		}
		const int64_t space = ++i;
		while (i < input_size && _is_json_space(input[i])) {
			i++;
		}
		String between = ",";
		between += String::utf8((const char *)input.ptr() + space, int(i - space));
		comma = between.utf8();
		_put_input(0, i);
		at = i;
	} else if (_scan_csv(false) == 1) { // The header is no longer than a block: a record is not either.
		if (record_end > record.to) {
			line_break = String::utf8((const char *)input.ptr() + record.to, int(record_end - record.to)).utf8();
		}
		_put_input(gap_from, record_end);
		line_open = record_end == record.to;
		at = record_end;
	} else {
		_fail(ERR_FILE_CORRUPT, TTR("the header of the file cannot be read."));
	}
	return error;
}

bool FileDataTableTextSave::_read_block() {
	if (source_ended) {
		return false;
	}
	const int64_t rest = input_size - at;
	if (at > 0 && rest > 0) {
		memmove(input.ptr(), input.ptr() + at, rest);
	}
	at = 0;
	input_size = rest;
	// A record that does not fit doubles the block, so it is scanned again only a few times.
	const int64_t left = int64_t(source->get_length()) - int64_t(source->get_position());
	const int64_t wanted = MIN(MAX(BLOCK_SIZE, rest), left);
	if (wanted > 0) {
		if (int64_t(input.size()) < rest + wanted) {
			input.resize(uint32_t(rest + wanted));
		}
		input_size += int64_t(source->get_buffer(input.ptr() + rest, wanted));
	}
	source_ended = wanted == left || input_size == rest;
	return input_size > rest;
}

int64_t FileDataTableTextSave::_skip_bom() const {
	return input_size >= 3 && input[0] == 0xEF && input[1] == 0xBB && input[2] == 0xBF ? 3 : 0;
}

// The rules of CSVReader: empty lines are no records, a quote counts only at the start of a cell.
int FileDataTableTextSave::_scan_csv(bool p_cells) {
	const uint8_t *bytes = input.ptr();
	const int64_t size = input_size;
	const int none = source_ended ? 0 : -1;
	int64_t i = at;
	if (!any_written) { // The header.
		i += _skip_bom();
	}
	while (i < size && (bytes[i] == '\r' || bytes[i] == '\n')) {
		i++;
	}
	if (i == size) {
		return none;
	}
	gap_from = at;
	record.from = i;
	cells.clear();
	while (true) {
		const int64_t cell_from = i;
		if (i < size && bytes[i] == '"') {
			i++;
			while (true) {
				while (i < size && bytes[i] != '"') {
					i++;
				}
				if (i == size) {
					return none; // At the end: an open quote, which the view would have refused.
				}
				i++;
				if (i == size || bytes[i] != '"') {
					break;
				}
				i++;
			}
		} else {
			while (i < size && bytes[i] != uint8_t(separator) && bytes[i] != '\r' && bytes[i] != '\n') {
				i++;
			}
		}
		if (i == size && !source_ended) {
			return -1;
		}
		if (p_cells) {
			cells.push_back({ cell_from, i });
		}
		if (i == size || bytes[i] != uint8_t(separator)) {
			break;
		}
		i++;
	}
	record.to = i;
	if (i < size && bytes[i] == '\r') {
		i++;
		if (i == size && !source_ended) {
			return -1;
		}
	}
	if (i < size && bytes[i] == '\n') {
		i++;
	}
	record_end = i;
	any_written = true;
	return 1;
}

int FileDataTableTextSave::_scan_json() {
	const uint8_t *bytes = input.ptr();
	const int64_t size = input_size;
	const int none = source_ended ? 0 : -1;
	int64_t i = at;
	while (i < size && (_is_json_space(bytes[i]) || (row > 0 && bytes[i] == ','))) {
		i++;
	}
	if (i == size) {
		return none;
	}
	if (bytes[i] == ']') {
		return 0;
	}
	gap_from = at;
	record.from = i;
	int depth = 0;
	for (; i < size; i++) {
		if (bytes[i] == '"') {
			for (i++; i < size && bytes[i] != '"'; i++) {
				i += bytes[i] == '\\' ? 1 : 0;
			}
		} else if (bytes[i] == '{' || bytes[i] == '[') {
			depth++;
		} else if ((bytes[i] == '}' || bytes[i] == ']') && --depth <= 0) {
			record.to = i + 1;
			record_end = i + 1;
			return 1;
		}
	}
	return none;
}

bool FileDataTableTextSave::_read_record() {
	while (true) {
		const int found = json ? _scan_json() : _scan_csv(false);
		if (found == 1) {
			at = record_end;
			row++;
			return true;
		}
		if (found == 0 || !_read_block()) {
			return _fail(ERR_FILE_CORRUPT, TTR("the file has fewer rows than when it was read."));
		}
	}
}

void FileDataTableTextSave::_put(const uint8_t *p_bytes, int64_t p_size) {
	const uint32_t size = output.size();
	output.resize(uint32_t(size + p_size));
	if (p_size > 0) {
		memcpy(output.ptr() + size, p_bytes, p_size);
	}
}

bool FileDataTableTextSave::_flush(bool p_all) {
	if (output.is_empty() || (!p_all && int64_t(output.size()) < BLOCK_SIZE)) {
		return true;
	}
	written += output.size();
	const bool stored = target->store_buffer(output.ptr(), output.size());
	output.clear();
	return stored || _fail(ERR_FILE_CANT_WRITE, vformat(TTR("\"%s\" cannot be written."), temp_path.get_file()));
}

// The text of a cell as CSVWriter writes it.
String FileDataTableTextSave::_quoted(const String &p_text, char32_t p_separator) {
	const bool quote = p_text.begins_with(" ") || p_text.ends_with(" ") || p_text.contains_char(p_separator) || p_text.contains_char('"') || p_text.contains_char('\n') || p_text.contains_char('\r');
	return quote ? "\"" + p_text.replace("\"", "\"\"") + "\"" : p_text;
}

bool FileDataTableTextSave::_write_csv_line(const HashMap<int, DataTableChanges::Cell> *p_edits, bool p_new) {
#ifdef MODULE_CSV_ENABLED
	if (line_open) {
		_put(line_break); // The file ended without one, now a row follows.
		line_open = false;
	}
	if (!p_new && !p_edits) {
		_put_input(gap_from, record_end);
		line_open = record_end == record.to;
		return true;
	}
	LocalVector<CharString> line;
	if (!p_new) {
		_put_input(gap_from, record.from);
		// The same record again, now with its cells: it is whole in the memory.
		const int64_t behind = at;
		at = gap_from;
		_scan_csv(true);
		at = behind;
		for (const Span &cell : cells) {
			line.push_back(CharString());
			line[line.size() - 1].resize_uninitialized(int(cell.to - cell.from) + 1);
			char *text = line[line.size() - 1].ptrw();
			memcpy(text, input.ptr() + cell.from, cell.to - cell.from);
			text[cell.to - cell.from] = 0;
		}
	} else {
		line.resize(names.size());
	}
	if (p_edits) {
		for (const KeyValue<int, DataTableChanges::Cell> &edit : *p_edits) {
			if (edit.key < 0 || edit.key >= int(names.size())) {
				continue;
			}
			if (edit.key >= int(line.size())) {
				line.resize(edit.key + 1); // A short line: the cells between stay empty.
			}
			String text;
			if (edit.value.present && !CSVWriter::value_to_text(edit.value.value, text)) {
				return _fail(ERR_INVALID_DATA, vformat(TTR("a cell of the column \"%s\" holds no simple value."), names[edit.key]));
			}
			line[edit.key] = _quoted(text, separator).utf8();
		}
	}
	if (line.size() == 1 && line[0].length() == 0) { // Also a short row of a file with more columns.
		line[0] = "\"\""; // An empty line is no row.
	}
	for (uint32_t i = 0; i < line.size(); i++) {
		if (i > 0) {
			_put((const uint8_t *)&separator, 1);
		}
		_put(line[i]);
	}
	if (p_new) {
		_put(line_break);
	} else {
		_put_input(record.to, record_end);
		line_open = record_end == record.to;
	}
#endif
	return true;
}

bool FileDataTableTextSave::_write_json_record(const HashMap<int, DataTableChanges::Cell> *p_edits, bool p_new) {
	if (!p_new && row > 1) {
		comma = String::utf8((const char *)input.ptr() + gap_from, int(record.from - gap_from)).utf8();
	}
	if (any_written) {
		_put(comma);
	}
	any_written = true;
	if (!p_new && !p_edits) {
		_put_input(record.from, record.to);
		return true;
	}
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	const Ref<EditorDataFormat> format = formats ? formats->get_format_for_file(path) : Ref<EditorDataFormat>();
	if (format.is_null()) {
		return _fail(ERR_UNAVAILABLE, TTR("this engine was built without JSON."));
	}
	String text = p_new ? sample : String::utf8((const char *)input.ptr() + record.from, int(record.to - record.from));
	const Variant tree = format->get_tree_from_text(text);
	const Dictionary old = tree.get_type() == Variant::DICTIONARY ? Dictionary(tree) : Dictionary();
	Dictionary values = p_new ? Dictionary() : old.duplicate();
	for (uint32_t column = 0; p_edits && column < names.size(); column++) { // In the order of the columns.
		const DataTableChanges::Cell *edit = p_edits->getptr(int(column));
		if (edit && edit->present) {
			values[names[column]] = edit->value;
		} else if (edit) {
			values.erase(names[column]);
		}
	}
	// Edits of the text, so everything else in the record keeps its spelling. A new record is made out of another one.
	bool patched = tree.get_type() == Variant::DICTIONARY;
	const auto patch = [&](const Dictionary &p_edit) {
		EditorDataFormat::TextPatch result;
		patched = patched && format->patch_text(text, p_edit, Ref<Resource>(), result)->is_ok();
		text = patched ? result.text : text;
	};
	for (const KeyValue<Variant, Variant> &entry : values) {
		if (!old.has(entry.key)) {
			patch(EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, PackedStringArray(), entry.key, entry.value));
		} else if (p_new || old[entry.key] != entry.value) {
			patch(EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, { String(entry.key) }, String(), entry.value));
		}
	}
	for (const KeyValue<Variant, Variant> &entry : old) {
		if (!values.has(entry.key)) {
			patch(EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, { String(entry.key) }));
		}
	}
	const auto same = [&]() {
		return JSON::stringify(format->get_tree_from_text(text), "", true, true) == JSON::stringify(values, "", true, true);
	};
	if (!patched || !same()) {
		text = JSON::stringify(values, "", false, true); // An odd record (a key twice): right, in one line.
		if (!same()) {
			return _fail(ERR_INVALID_DATA, TTR("a value cannot be written as JSON."));
		}
	}
	_put(text.utf8());
	return true;
}

bool FileDataTableTextSave::_write_next() {
	const int32_t id = order[next];
	const HashMap<int, DataTableChanges::Cell> *edits = view->get_changes().cells.getptr(id);
	const bool is_new = id >= view->get_source_row_count();
	if (json && is_new && sample.is_empty() && view->get_source_row_count() > 0) {
		// A row before the first record of the file: that one is the sample, and is read again.
		const int64_t before = at;
		if (row == 0) {
			if (!_read_record()) {
				return false;
			}
			sample = String::utf8((const char *)input.ptr() + record.from, int(record.to - record.from));
			at = gap_from;
			row = 0;
		} else {
			at = before;
		}
	}
	if (!is_new) {
		if (!_read_record()) {
			return false;
		}
		if (row <= id) {
			return true; // A removed row: this one is asked for again.
		}
		if (json && sample.is_empty()) {
			sample = String::utf8((const char *)input.ptr() + record.from, int(record.to - record.from));
		}
	}
	next++;
	return json ? _write_json_record(edits, is_new) : _write_csv_line(edits, is_new);
}

// What stands behind the last record, such as the end of the list, stays.
bool FileDataTableTextSave::_write_rest() {
	while (_read_block()) {
	}
	for (int64_t i = at; i < input_size; i++) {
		if (!_is_json_space(input[i]) && !(json && input[i] == ']')) {
			return _fail(ERR_FILE_CORRUPT, TTR("the file has more rows than when it was read."));
		}
	}
	_put_input(at, input_size);
	return _flush(true);
}

bool FileDataTableTextSave::work(uint64_t p_usec) {
	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	uint32_t steps = 0;
	while (error == OK && (next < order.size() || row < view->get_source_row_count())) {
		// Behind the last written row only removed ones are left: they are read to be left out.
		if (next < order.size() ? !_write_next() || !_flush(false) : !_read_record()) {
			return true;
		}
		// The clock is read every 64 rows.
		if (++steps % 64 == 0 && OS::get_singleton()->get_ticks_usec() - begin >= p_usec) {
			return false;
		}
	}
	if (error == OK) {
		_write_rest();
	}
	return true;
}

Error FileDataTableTextSave::commit() {
	source.unref();
	if (error == OK && FileAccess::close_temp(target, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat(TTR("\"%s\" cannot be written."), temp_path.get_file()));
	} else if (error == OK) {
		const Error err = FileAccess::replace_with_temp(temp_path, path);
		temp_path = String(); // Moved, removed, or kept as the last copy.
		if (err != OK) {
			_fail(err, TTR("the file cannot be replaced."));
		}
	}
	return error;
}

FileDataTableTextSave::~FileDataTableTextSave() {
	source.unref();
	target.unref();
	if (!temp_path.is_empty() && FileAccess::exists(temp_path)) {
		DirAccess::remove_absolute(temp_path);
	}
}
