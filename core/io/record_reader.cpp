/**************************************************************************/
/*  record_reader.cpp                                                     */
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

#include "record_reader.h"

#include "core/io/file_access_memory.h"
#include "core/io/ini_format.h"
#include "core/io/key_value_scanner.h"
#include "core/io/record_scan.h"
#include "core/io/resource_tree_mapper.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

// RecordWindow.

int RecordWindow::_fill() {
	chunk_start += chunk_length;
	chunk_position = 0;
	chunk_length = 0;
	if (file.is_null()) {
		return -1;
	}
	if (chunk.size() < (uint32_t)CHUNK_SIZE) {
		chunk.resize(CHUNK_SIZE);
	}
	// Never ask for more than is left: a memory file warns about a short read.
	const int64_t remaining = int64_t(file->get_length()) - int64_t(file->get_position());
	const int64_t want = MIN(int64_t(CHUNK_SIZE), remaining);
	if (want <= 0) {
		return -1;
	}
	chunk_length = (int)file->get_buffer(chunk.ptr(), want);
	return chunk_length > 0 ? chunk[0] : -1;
}

void RecordWindow::open(const Ref<FileAccess> &p_file) {
	close();
	file = p_file;
	live_count.increment();
	bom_size = 0;
	jump(0, 1);
	if (peek() == 0xEF && chunk_length >= 3 && chunk[1] == 0xBB && chunk[2] == 0xBF) {
		bom_size = 3;
		chunk_position = 3;
	}
}

void RecordWindow::close() {
	if (file.is_valid()) {
		file.unref();
		live_count.decrement();
	}
	chunk.reset();
	chunk_start = 0;
	chunk_length = 0;
	chunk_position = 0;
}

void RecordWindow::jump(int64_t p_position, int p_line) {
	if (file.is_valid()) {
		file->seek(p_position);
	}
	chunk_start = p_position;
	chunk_length = 0;
	chunk_position = 0;
	line = p_line;
}

void RecordWindow::rewind(int64_t p_position, int p_line) {
	if (p_position >= chunk_start && p_position <= chunk_start + chunk_length) {
		chunk_position = int(p_position - chunk_start);
		line = p_line;
		return;
	}
	jump(p_position, p_line);
}

bool RecordWindow::read_line(LocalVector<uint8_t> &r_line, int64_t p_max, bool &r_too_long) {
	r_line.clear();
	r_too_long = false;
	if (peek() < 0) {
		return false;
	}
	while (true) {
		if (chunk_position >= chunk_length && _fill() < 0) {
			break;
		}
		const uint8_t *start = chunk.ptr() + chunk_position;
		const int available = chunk_length - chunk_position;
		const uint8_t *end = (const uint8_t *)memchr(start, '\n', available);
		const int take = end ? int(end - start) : available;
		if (int64_t(r_line.size()) + take > p_max) {
			r_too_long = true;
			return false;
		}
		const uint32_t old_size = r_line.size();
		r_line.resize(old_size + take);
		memcpy(r_line.ptr() + old_size, start, take);
		chunk_position += take;
		if (end) {
			chunk_position++;
			line++;
			break;
		}
	}
	if (!r_line.is_empty() && r_line[r_line.size() - 1] == '\r') {
		r_line.resize(r_line.size() - 1);
	}
	return true;
}

const char *RecordWindow::view(int p_min, int &r_available) {
	int available = chunk_length - chunk_position;
	if (available < p_min && file.is_valid()) {
		if (chunk_position > 0) {
			if (available > 0) {
				memmove(chunk.ptr(), chunk.ptr() + chunk_position, available);
			}
			chunk_start += chunk_position;
			chunk_length = available;
			chunk_position = 0;
		}
		const uint32_t wanted = uint32_t(MAX(int64_t(CHUNK_SIZE), int64_t(p_min) + CHUNK_SIZE));
		if (chunk.size() < wanted) {
			chunk.resize(wanted);
		}
		while (chunk_length < p_min) {
			const int64_t remaining = int64_t(file->get_length()) - int64_t(file->get_position());
			const int64_t want = MIN(int64_t(chunk.size()) - chunk_length, remaining);
			if (want <= 0) {
				break;
			}
			const int64_t got = int64_t(file->get_buffer(chunk.ptr() + chunk_length, want));
			if (got <= 0) {
				break;
			}
			chunk_length += int(got);
		}
		available = chunk_length - chunk_position;
	}
	r_available = available;
	return chunk.is_empty() ? nullptr : (const char *)chunk.ptr() + chunk_position;
}

void RecordWindow::advance(int p_count) {
	const uint8_t *p = chunk.ptr() + chunk_position;
	const uint8_t *end = p + p_count;
	while (p < end) {
		const uint8_t *newline = (const uint8_t *)memchr(p, '\n', end - p);
		if (newline == nullptr) {
			break;
		}
		line++;
		p = newline + 1;
	}
	chunk_position += p_count;
}

// RecordReader.

int RecordReader::DictionarySink::add_column(const StringName &p_name, Variant::Type p_type) {
	const String name = p_name;
	const int *found = columns.getptr(name);
	if (found) {
		return *found;
	}
	names.push_back(name);
	columns.insert(name, names.size() - 1);
	return names.size() - 1;
}

void RecordReader::_fail(Error p_error, const String &p_message, int p_line) {
	if (error != OK) {
		return;
	}
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	// A loop `while not reader.is_eof()` ends on an error.
	eof = true;
}

bool RecordReader::_check_size(int64_t p_size) {
	if (p_size <= max_record_size) {
		return true;
	}
	_fail(ERR_OUT_OF_MEMORY, vformat("Line %d: a record is larger than max_record_size (%d bytes).", window.line, max_record_size), window.line);
	return false;
}

String RecordReader::_read_all_text() {
	if (from_bytes) {
		const int skip = source_bytes.size() >= 3 && source_bytes[0] == 0xEF && source_bytes[1] == 0xBB && source_bytes[2] == 0xBF ? 3 : 0;
		return String::utf8((const char *)source_bytes.ptr() + skip, source_bytes.size() - skip);
	}
	const Ref<FileAccess> &file = window.file;
	const int64_t length = int64_t(file->get_length()) - window.bom_size;
	LocalVector<uint8_t> bytes;
	bytes.resize(MAX(length, int64_t(0)));
	file->seek(window.bom_size);
	const int64_t read = int64_t(file->get_buffer(bytes.ptr(), bytes.size()));
	window.rewind_to_start();
	return String::utf8((const char *)bytes.ptr(), int(read));
}

Error RecordReader::_parse_document_text(const String &p_text, Variant &r_document) {
	// A copy of the given format: parsing sets its data, layout and error, the caller's instance stays as it is.
	Ref<TextDataFile> parser = format_source.is_valid() ? Ref<TextDataFile>(format_source->duplicate()) : _new_format();
	parser->apply_path_defaults(path.is_empty() ? "document." + extension : path);
	const Error err = parser->parse(p_text);
	if (err != OK) {
		const int error_at = parser->get_error_line() + (Object::cast_to<JSON>(parser.ptr()) ? 1 : 0); // JSON keeps Godot's 0-based error line, the message counts from 1.
		_fail(err, vformat("Line %d: %s", error_at, parser->get_error_message()), error_at);
		return err;
	}
	r_document = parser->get_data();
	return OK;
}

Variant RecordReader::parse_document() {
	ERR_FAIL_COND_V_MSG(!opened, Variant(), "Open a file or a buffer first.");
	String text;
	if (from_bytes) {
		text = _read_all_text(); // Reads the buffer, the window stays where it is.
	} else {
		Error err = OK;
		text = FileAccess::get_file_as_string(path, &err);
		if (err != OK) {
			_fail(err, vformat("Cannot read \"%s\".", path), 0);
			return Variant();
		}
	}
	Variant document;
	if (_parse_document_text(text, document) != OK) {
		return Variant();
	}
	return document;
}

void RecordReader::_fall_back_records(const Array &p_records, const String &p_reason) {
	fallback_records = p_records;
	streamed = false;
	record_total = p_records.size();
	warning = vformat("%s reads \"%s\" whole once: %s", get_class(), from_bytes ? String("the buffer") : path, p_reason);
	WARN_PRINT(warning);
	window.close();
}

Error RecordReader::_fall_back(const Variant &p_document, const String &p_reason) {
	DataTableCodecContext context;
	context.table_name = table_hint;
	context.options = options;
	DictionarySink collector;
	collector.collect = true;
	const Error err = DataTableRecords::read(p_document, context, collector);
	if (err != OK) {
		_fail(err, context.error, 0);
		return err;
	}
	table_name = context.table_name;
	keyed = context.key_column != StringName();
	_fall_back_records(collector.records, p_reason);
	return OK;
}

void RecordReader::_emit_cell(const PendingCell &p_cell) {
	const int column = _column(p_cell.name, p_cell.name_length);
	switch (p_cell.kind) {
		case PendingCell::TEXT:
			sink->set_text(column, p_cell.text, p_cell.length);
			break;
		case PendingCell::ARENA_TEXT:
			sink->set_text(column, arena.ptr() + p_cell.integer, p_cell.length);
			break;
		case PendingCell::INT:
			sink->set_int(column, p_cell.integer);
			break;
		case PendingCell::FLOAT:
			sink->set_float(column, p_cell.number);
			break;
		case PendingCell::BOOL:
			sink->set_bool(column, p_cell.integer != 0);
			break;
		case PendingCell::NIL:
			sink->set_cell(column, Variant());
			break;
	}
}

void RecordReader::_pending_flush() {
	_begin_record();
	for (const PendingCell &cell : pending) {
		_emit_cell(cell);
	}
	pending.clear();
	arena.clear();
}

bool RecordReader::_pending_value(const char *p_name, uint32_t p_name_length, const RecordScan::Value &p_value) {
	PendingCell cell;
	cell.name = p_name;
	cell.name_length = p_name_length;
	cell.length = p_value.length;
	switch (p_value.kind) {
		case RecordScan::Value::TEXT:
			cell.kind = PendingCell::TEXT;
			cell.text = p_value.text;
			break;
		case RecordScan::Value::ARENA_TEXT:
			cell.kind = PendingCell::ARENA_TEXT;
			cell.integer = p_value.integer;
			break;
		case RecordScan::Value::INT:
			cell.kind = PendingCell::INT;
			cell.integer = p_value.integer;
			break;
		case RecordScan::Value::FLOAT:
			cell.kind = PendingCell::FLOAT;
			cell.number = p_value.number;
			break;
		case RecordScan::Value::BOOL:
			cell.kind = PendingCell::BOOL;
			cell.integer = p_value.integer;
			break;
		case RecordScan::Value::NIL:
			cell.kind = PendingCell::NIL;
			cell.integer = 0;
			break;
		default:
			return false;
	}
	pending.push_back(cell);
	return true;
}

void RecordReader::_begin_record() {
	field_position = 0;
	if (sink) {
		sink->add_row();
	}
}

int RecordReader::_column(const char *p_utf8, int p_length) {
	if (sink != cached_sink) {
		cached_sink = sink;
		cached_names.clear();
		cached_columns.clear();
		cached_keys.clear();
		cached_key_columns.clear();
	}
	const uint32_t position = field_position++;
	if (position < cached_names.size()) {
		const CharString &name = cached_names[position];
		if (name.length() == p_length && memcmp(name.get_data(), p_utf8, p_length) == 0) {
			return cached_columns[position];
		}
	}
	const String name = String::utf8(p_utf8, p_length);
	const int column = sink->add_column(StringName(name));
	if (position >= cached_names.size()) {
		cached_names.resize(position + 1);
		cached_columns.resize(position + 1);
	}
	cached_names[position] = name.utf8();
	cached_columns[position] = column;
	return column;
}

int RecordReader::_column(const String &p_name) {
	if (sink != cached_sink) {
		cached_sink = sink;
		cached_names.clear();
		cached_columns.clear();
		cached_keys.clear();
		cached_key_columns.clear();
	}
	const uint32_t position = field_position++;
	if (position < cached_keys.size() && cached_keys[position] == p_name) {
		return cached_key_columns[position];
	}
	const int column = sink->add_column(StringName(p_name));
	if (position >= cached_keys.size()) {
		cached_keys.resize(position + 1);
		cached_key_columns.resize(position + 1);
	}
	cached_keys[position] = p_name;
	cached_key_columns[position] = column;
	return column;
}

void RecordReader::_field_text(const char *p_name, int p_name_length, const char *p_utf8, int p_length) {
	if (sink) {
		sink->set_text(_column(p_name, p_name_length), p_utf8, p_length);
	}
}

void RecordReader::_field_text(const String &p_name, const char *p_utf8, int p_length) {
	if (sink) {
		sink->set_text(_column(p_name), p_utf8, p_length);
	}
}

void RecordReader::_field_value(const String &p_name, const Variant &p_value) {
	if (sink) {
		sink->set_cell(_column(p_name), p_value);
	}
}

void RecordReader::_field_record(const Dictionary &p_record, const Variant *p_key) {
	if (!sink) {
		return;
	}
	if (p_key) {
		_field_value(DataTableCodecContext::KEY_COLUMN, *p_key);
	}
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		_field_value(entry.key, entry.value);
	}
}

Error RecordReader::_reopen() {
	window.close();
	record_index = 0;
	eof = false;
	error = OK;
	error_message = String();
	error_line = 0;
	if (start_valid && !streamed) {
		// Read whole once: the records are in memory, the file is not needed again.
		eof = fallback_records.is_empty();
		return OK;
	}
	Ref<FileAccess> file;
	if (from_bytes) {
		Ref<FileAccessMemory> memory;
		memory.instantiate();
		memory->open_custom(source_bytes.ptr(), source_bytes.size());
		file = memory;
	} else {
		Error open_error = OK;
		file = FileAccess::open(path, FileAccess::READ, &open_error);
		if (file.is_null()) {
			_fail(open_error, vformat("Cannot open the file: %s.", String(error_names[open_error])), 0);
			return open_error;
		}
	}
	window.open(file);
	if (start_valid) {
		// The prolog and the pre-scan were done on open: jump to the first record.
		window.jump(first_record_position, first_record_line);
	} else {
		const Error err = _start();
		if (err != OK || error != OK) {
			_fail(err, "The file cannot be read.", window.line);
			window.close();
			return error;
		}
		start_valid = true;
		first_record_position = window.is_open() ? window.get_position() : 0;
		first_record_line = window.line;
	}
	if (streamed) {
		eof = !_has_next();
		if (error != OK) {
			window.close();
			return error;
		}
	} else {
		eof = fallback_records.is_empty();
	}
	if (eof) {
		record_total = 0;
		window.close();
	}
	return OK;
}

Error RecordReader::_open(const String &p_path, const PackedByteArray *p_bytes, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	close();
	options = p_options;
	if (options.is_null()) {
		options.instantiate();
	}
	text_options = SerializerOptions::get_text_options(options, p_format);
	format_source = Ref<TextDataFile>(Object::cast_to<TextDataFile>(p_format.ptr()));
	max_record_size = options->get_max_record_size() > 0 ? options->get_max_record_size() : DEFAULT_MAX_RECORD_SIZE;
	path = p_path;
	from_bytes = p_bytes != nullptr;
	if (from_bytes) {
		source_bytes = *p_bytes;
	}
	streamed = true;
	warning = String();
	table_name = table_hint;
	record_total = -1;
	start_valid = false;
	opened = true;
	const Error err = _reopen();
	if (err != OK) {
		const String message = error_message;
		const int line = error_line;
		close();
		error = err;
		error_message = message;
		error_line = line;
	}
	return err;
}

Error RecordReader::open_file(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	return _open(p_path, nullptr, p_options, p_format);
}

Error RecordReader::open_bytes(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	return _open(String(), &p_bytes, p_options, p_format);
}

void RecordReader::close() {
	window.close();
	opened = false;
	eof = true;
	record_bytes.reset();
	fallback_records = Array();
	index_positions.reset();
	index_lines.reset();
	source_bytes = PackedByteArray();
	dictionary_sink.record = Dictionary();
	cached_sink = nullptr;
}

bool RecordReader::_next(DataTableRowSink *r_sink) {
	if (!opened || eof || error != OK) {
		return false;
	}
	if (!streamed) {
		if (r_sink) {
			sink = r_sink;
			_begin_record();
			_field_record(fallback_records[record_index]);
			sink = nullptr;
		}
		record_index++;
		if (record_index >= fallback_records.size()) {
			eof = true;
			record_total = record_index;
		}
		return true;
	}
	if (!window.is_open()) {
		return false;
	}
	if (record_index % INDEX_STEP == 0 && record_index / INDEX_STEP == (int)index_positions.size()) {
		index_positions.push_back(window.get_position());
		index_lines.push_back(window.line);
	}
	sink = r_sink;
	const bool read = _read_next();
	sink = nullptr;
	if (!read) {
		_fail(ERR_PARSE_ERROR, vformat("Line %d: the record cannot be read.", window.line), window.line);
		window.close();
		return false;
	}
	record_index++;
	if (!_has_next()) {
		if (error == OK) {
			eof = true;
			record_total = record_index;
		}
		window.close();
	}
	return true;
}

Error RecordReader::_skip(int p_count) {
	for (int i = 0; i < p_count; i++) {
		if (!_next(nullptr)) {
			return error != OK ? error : ERR_FILE_EOF;
		}
	}
	return OK;
}

Error RecordReader::read_into(DataTableRowSink &r_sink) {
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The reader is closed.");
	if (_next(&r_sink)) {
		return OK;
	}
	return error != OK ? error : ERR_FILE_EOF;
}

Dictionary RecordReader::read_record() {
	ERR_FAIL_COND_V_MSG(!opened, Dictionary(), "The reader is closed.");
	if (!_next(&dictionary_sink)) {
		return Dictionary();
	}
	const Dictionary record = dictionary_sink.record;
	dictionary_sink.record = Dictionary();
	return record;
}

Array RecordReader::read_records(int p_count) {
	ERR_FAIL_COND_V(p_count < 0, Array());
	ERR_FAIL_COND_V_MSG(!opened, Array(), "The reader is closed.");
	Array records;
	for (int i = 0; i < p_count && _next(&dictionary_sink); i++) {
		records.push_back(dictionary_sink.record);
		dictionary_sink.record = Dictionary();
	}
	return records;
}

Error RecordReader::skip_records(int p_count) {
	ERR_FAIL_COND_V(p_count < 0, ERR_INVALID_PARAMETER);
	if (!opened) {
		return ERR_UNCONFIGURED;
	}
	return _skip(p_count);
}

Error RecordReader::seek_record(int p_record) {
	ERR_FAIL_COND_V(p_record < 0, ERR_INVALID_PARAMETER);
	if (!opened) {
		return ERR_UNCONFIGURED;
	}
	if (!streamed) {
		error = OK;
		record_index = MIN(p_record, fallback_records.size());
		eof = record_index >= fallback_records.size();
		return p_record > fallback_records.size() ? ERR_FILE_EOF : OK;
	}
	const bool failed = error != OK;
	if (failed || !window.is_open() || record_index > p_record) {
		const Error err = _reopen();
		if (err != OK) {
			return err;
		}
	}
	const int block = MIN(p_record / INDEX_STEP, (int)index_positions.size() - 1);
	if (block > 0 && record_index < block * INDEX_STEP) {
		window.jump(index_positions[block], index_lines[block]);
		record_index = block * INDEX_STEP;
		eof = false;
	}
	return _skip(p_record - record_index);
}

int RecordReader::count_records() {
	if (record_total >= 0) {
		return record_total;
	}
	ERR_FAIL_COND_V_MSG(!opened, -1, "The reader is closed.");
	// The position and the error of the reader are the same after the call.
	const int saved = record_index;
	const Error saved_error = error;
	const String saved_message = error_message;
	const int saved_line = error_line;
	const Error err = seek_record(INT32_MAX);
	const int total = err == ERR_FILE_EOF ? record_total : -1;
	seek_record(saved);
	error = saved_error;
	error_message = saved_message;
	error_line = saved_line;
	return total;
}

RecordReader::~RecordReader() {
	close();
}

void RecordReader::_bind_methods() {
	ClassDB::bind_method(D_METHOD("close"), &RecordReader::close);
	ClassDB::bind_method(D_METHOD("parse_document"), &RecordReader::parse_document);
	ClassDB::bind_method(D_METHOD("is_open"), &RecordReader::is_open);
	ClassDB::bind_method(D_METHOD("get_path"), &RecordReader::get_path);
	ClassDB::bind_method(D_METHOD("is_eof"), &RecordReader::is_eof);
	ClassDB::bind_method(D_METHOD("is_keyed"), &RecordReader::is_keyed);
	ClassDB::bind_method(D_METHOD("is_streamed"), &RecordReader::is_streamed);
	ClassDB::bind_method(D_METHOD("get_record_index"), &RecordReader::get_record_index);
	ClassDB::bind_method(D_METHOD("get_line"), &RecordReader::get_line);
	ClassDB::bind_method(D_METHOD("get_table_name"), &RecordReader::get_table_name);
	ClassDB::bind_method(D_METHOD("get_warning"), &RecordReader::get_warning);
	ClassDB::bind_method(D_METHOD("get_error"), &RecordReader::get_error);
	ClassDB::bind_method(D_METHOD("get_error_message"), &RecordReader::get_error_message);
	ClassDB::bind_method(D_METHOD("get_error_line"), &RecordReader::get_error_line);
	ClassDB::bind_method(D_METHOD("read_record"), &RecordReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &RecordReader::read_records);
	ClassDB::bind_method(D_METHOD("skip_records", "count"), &RecordReader::skip_records);
	ClassDB::bind_method(D_METHOD("seek_record", "record"), &RecordReader::seek_record);
	ClassDB::bind_method(D_METHOD("count_records"), &RecordReader::count_records);
}

// INIRecordReader: lines straight from the window; values like ConfigFile (ResourceTreeMapper::ini_text_to_value()).

INIRecordReader::LineKind INIRecordReader::_classify_fast(const char *p_begin, const char *p_end, const char *&r_name, const char *&r_name_end) const {
	switch (KeyValueScanner::classify_bytes(p_begin, p_end, r_name, r_name_end)) {
		case KeyValueScanner::KIND_SKIP:
			return LINE_SKIP;
		case KeyValueScanner::KIND_SECTION:
			return LINE_SECTION;
		case KeyValueScanner::KIND_ENTRY:
			return LINE_KEY;
		default:
			return LINE_SLOW;
	}
}

INIRecordReader::LineKind INIRecordReader::_classify_line(const char *p_begin, const char *p_end, int p_line, const char *&r_name, const char *&r_name_end) {
	line_fast = false;
	if (fast_scan) {
		const LineKind kind = _classify_fast(p_begin, p_end, r_name, r_name_end);
		if (kind != LINE_SLOW) {
			line_fast = true;
			return kind;
		}
	}
	String name;
	String value;
	String scan_error;
	switch (KeyValueScanner::classify(String::utf8(p_begin, int(p_end - p_begin)), p_line == 1, name, value, scan_error)) {
		case KeyValueScanner::KIND_SKIP:
			return LINE_SKIP;
		case KeyValueScanner::KIND_SECTION: {
			const CharString name_utf8 = name.utf8();
			name_scratch.clear();
			if (name_utf8.length() > 0) {
				RecordScan::append(name_scratch, name_utf8.get_data(), name_utf8.get_data() + name_utf8.length());
			}
			r_name = name_scratch.ptr();
			r_name_end = r_name + name_scratch.size();
			return LINE_SECTION;
		}
		case KeyValueScanner::KIND_ENTRY:
			return LINE_KEY;
		default:
			_fail(ERR_PARSE_ERROR, vformat("Line %d: %s", p_line, scan_error), p_line);
			return LINE_ERROR;
	}
}

bool INIRecordReader::_read_line_bytes(int &r_line) {
	bool too_long = false;
	r_line = window.line;
	if (!window.read_line(record_bytes, max_record_size, too_long)) {
		if (too_long) {
			_check_size(max_record_size + 1);
		}
		return false;
	}
	return true;
}

// The `_` before a row number in a section name without `.` or `/` (`item_1` is row 1 of the table `item`, #823 decision
// of 2026-12-15), else null. The name before it and the digits after it are not empty.
static const char *_ini_number_underscore(const char *p_begin, const char *p_end) {
	const char *underscore = nullptr;
	for (const char *p = p_begin; p < p_end; p++) {
		if (*p == '.' || *p == '/') {
			return nullptr;
		}
		if (*p == '_') {
			underscore = p;
		}
	}
	if (underscore == nullptr || underscore == p_begin || underscore + 1 == p_end) {
		return nullptr;
	}
	for (const char *p = underscore + 1; p < p_end; p++) {
		if (*p < '0' || *p > '9') {
			return nullptr;
		}
	}
	return underscore;
}

bool INIRecordReader::_section_range(const char *p_name, const char *p_name_end, const char *&r_id, const char *&r_id_end, const char *&r_sub, const char *&r_sub_end) const {
	r_sub = p_name_end;
	r_sub_end = p_name_end;
	const size_t prefix_length = prefix_utf8.length();
	const size_t length = size_t(p_name_end - p_name);
	if (!listed) {
		// A one-row table: only the section named like the table.
		r_id = p_name;
		r_id_end = p_name_end;
		return length > 0 && length == prefix_length && memcmp(p_name, prefix_utf8.get_data(), prefix_length) == 0;
	}
	if (length <= prefix_length + 1 || memcmp(p_name, prefix_utf8.get_data(), prefix_length) != 0) {
		return false;
	}
	if (p_name[prefix_length] == '_') {
		// `item_1`: the number is the id, there is no sub-section.
		if (_ini_number_underscore(p_name, p_name_end) != p_name + prefix_length) {
			return false;
		}
		r_id = p_name + prefix_length + 1;
		r_id_end = p_name_end;
		return true;
	}
	if (p_name[prefix_length] != '.' && p_name[prefix_length] != '/') {
		return false;
	}
	r_id = p_name + prefix_length + 1;
	r_id_end = p_name_end;
	const char *separator = (const char *)memchr(r_id, '.', r_id_end - r_id);
	if (separator == nullptr) {
		separator = (const char *)memchr(r_id, '/', r_id_end - r_id);
	}
	if (separator != nullptr) {
		r_sub = separator + 1;
		r_sub_end = r_id_end;
		r_id_end = separator;
	}
	return true;
}

static bool _ini_is_int(const char *p_begin, const char *p_end) {
	if (p_begin == p_end) {
		return false;
	}
	const char *p = p_begin;
	if (p_end - p_begin != 1 && (*p == '+' || *p == '-')) {
		p++;
	}
	for (; p < p_end; p++) {
		if (*p < '0' || *p > '9') {
			return false;
		}
	}
	return true;
}

String INIRecordReader::get_section_table(const String &p_section) {
	for (int i = 0; i < p_section.length(); i++) {
		if (p_section[i] == '.' || p_section[i] == '/') {
			return i > 0 ? p_section.substr(0, i) : p_section;
		}
	}
	const CharString name = p_section.utf8();
	const char *underscore = _ini_number_underscore(name.get_data(), name.get_data() + name.length());
	return underscore ? String::utf8(name.get_data(), int(underscore - name.get_data())) : p_section;
}

Error INIRecordReader::_start() {
	// Pass 1 over the section lines: the tables of the file (#728), one per prefix before '.' or '/' (a list of records) and
	// one per section without a separator (a one-row table). The table is the table name, else the first one; a name that
	// is no table of the file reads the first one too (the SQLite rule). Pass 2: numbered ids, the records together, the
	// record count. Both read the bytes of the window; no String is made for a plain section line.
	file_tables.clear();
	HashMap<String, bool> table_listed; // Table name -> one of its sections has a separator.
	LocalVector<char> last_table; // The table of the last section line, as bytes.
	bool has_last_table = false;
	bool last_listed = false;
	_for_each_line([&](const char *p_begin, const char *p_end, int p_line) {
		if (fast_scan) {
			const char *first = p_begin;
			while (first < p_end && uint8_t(*first) <= ' ') {
				first++;
			}
			if (first < p_end && *first != '[') {
				return true; // No section line, a key or a comment: pass 2 checks it.
			}
		}
		const char *name = nullptr;
		const char *name_end = nullptr;
		const LineKind kind = _classify_line(p_begin, p_end, p_line, name, name_end);
		if (kind == LINE_ERROR) {
			return false;
		}
		if (kind != LINE_SECTION || name == name_end) {
			return true;
		}
		const char *separator = name;
		while (separator < name_end && *separator != '.' && *separator != '/') {
			separator++;
		}
		if (separator == name_end) {
			const char *underscore = _ini_number_underscore(name, name_end);
			separator = underscore ? underscore : name_end;
		}
		const bool has_separator = separator > name && separator < name_end;
		const size_t length = size_t((has_separator ? separator : name_end) - name);
		if (has_last_table && has_separator == last_listed && last_table.size() == length && memcmp(last_table.ptr(), name, length) == 0) {
			return true; // The next section of the same table: no String.
		}
		last_table.resize(length);
		memcpy(last_table.ptr(), name, length);
		has_last_table = true;
		last_listed = has_separator;
		const String table = String::utf8(name, int(length));
		bool *found = table_listed.getptr(table);
		if (found == nullptr) {
			file_tables.push_back(table);
			table_listed.insert(table, has_separator);
		} else if (has_separator) {
			*found = true;
		}
		return true;
	});
	if (error != OK) {
		return error;
	}
	prefix = String();
	if (!table_hint.is_empty() && table_listed.has(table_hint)) {
		prefix = table_hint;
	} else if (!file_tables.is_empty()) {
		prefix = file_tables[0];
	}
	prefix_utf8 = prefix.utf8();
	listed = !prefix.is_empty() && table_listed[prefix];
	window.rewind_to_start();
	bool numbered = listed;
	bool together = true;
	int count = 0;
	LocalVector<char> last_id;
	bool has_last = false;
	uint64_t last_hash = 0;
	HashSet<uint64_t> finished;
	_for_each_line([&](const char *p_begin, const char *p_end, int p_line) {
		if (fast_scan) {
			// The common line, `key=value`, needs no more than this.
			const char *first = p_begin;
			while (first < p_end && uint8_t(*first) <= ' ') {
				first++;
			}
			if (first < p_end && *first != '[' && *first != ';' && *first != '#' && uint8_t(*first) < 0x80) {
				const char *equal = (const char *)memchr(first, '=', p_end - first);
				if (equal != nullptr && equal != first) {
					return true;
				}
			}
		}
		const char *name = nullptr;
		const char *name_end = nullptr;
		const LineKind kind = _classify_line(p_begin, p_end, p_line, name, name_end);
		if (kind == LINE_ERROR) {
			return false;
		}
		const char *id = nullptr;
		const char *id_end = nullptr;
		const char *sub = nullptr;
		const char *sub_end = nullptr;
		if (kind != LINE_SECTION || !_section_range(name, name_end, id, id_end, sub, sub_end)) {
			return true;
		}
		const size_t length = size_t(id_end - id);
		if (has_last && last_id.size() == length && memcmp(last_id.ptr(), id, length) == 0) {
			return true;
		}
		if (has_last) {
			finished.insert(last_hash);
		}
		last_hash = RecordScan::hash64(id, length);
		if (finished.has(last_hash)) {
			together = false;
		}
		numbered = numbered && _ini_is_int(id, id_end);
		last_id.resize(length);
		if (length > 0) {
			memcpy(last_id.ptr(), id, length);
		}
		has_last = true;
		count++;
		return true;
	});
	if (error != OK) {
		return error;
	}
	window.rewind_to_start();
	keyed = listed && !numbered;
	if (!prefix.is_empty()) {
		table_name = prefix;
	}
	if (together) {
		record_total = count;
		return OK;
	}
	// The sections of a record are spread over the file: merge them as the whole-file reader does.
	Dictionary sections;
	int error_at = 0;
	String parse_error;
	const Error err = INI::parse_text(_read_all_text(), sections, parse_error, error_at);
	if (err != OK) {
		_fail(err, parse_error.begins_with("Line ") || error_at <= 0 ? parse_error : vformat("Line %d: %s", error_at, parse_error), error_at);
		return err;
	}
	Array rows;
	HashMap<String, int> row_of_id;
	for (const KeyValue<Variant, Variant> &entry : sections) {
		const CharString section = String(entry.key).utf8();
		const char *id_begin = nullptr;
		const char *id_end = nullptr;
		const char *sub_begin = nullptr;
		const char *sub_end = nullptr;
		if (!_section_range(section.get_data(), section.get_data() + section.length(), id_begin, id_end, sub_begin, sub_end)) {
			continue;
		}
		const String id = String::utf8(id_begin, int(id_end - id_begin));
		const String sub = String::utf8(sub_begin, int(sub_end - sub_begin));
		const int *found = row_of_id.getptr(id);
		Dictionary row;
		if (found) {
			row = rows[*found];
		} else {
			row_of_id.insert(id, rows.size());
			if (keyed) {
				row[DataTableCodecContext::KEY_COLUMN] = id;
			}
			rows.push_back(row);
		}
		if (sub.is_empty()) {
			row.merge(entry.value, true);
		} else {
			row[sub] = entry.value;
		}
	}
	_fall_back_records(rows, "the sections of a record are not together.");
	return OK;
}

bool INIRecordReader::_has_next() {
	int line = 0;
	while (true) {
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		if (!_read_line_bytes(line)) {
			return false;
		}
		const char *name = nullptr;
		const char *name_end = nullptr;
		const LineKind kind = _classify_line((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size(), line, name, name_end);
		if (kind == LINE_ERROR) {
			return false;
		}
		const char *id = nullptr;
		const char *id_end = nullptr;
		const char *sub = nullptr;
		const char *sub_end = nullptr;
		if (kind == LINE_SECTION && _section_range(name, name_end, id, id_end, sub, sub_end)) {
			window.rewind(mark, mark_line);
			return true;
		}
	}
}

// A `key=value` line whose value has a plain form (RecordScan::classify()), straight from the bytes. False: the generic
// code reads the line.
bool INIRecordReader::_read_ini_cell() {
	const char *begin = (const char *)record_bytes.ptr();
	const char *end = begin + record_bytes.size();
	while (begin < end && uint8_t(*begin) <= ' ') {
		begin++;
	}
	while (end > begin && uint8_t(end[-1]) <= ' ') {
		end--;
	}
	const char *equal = (const char *)memchr(begin, '=', end - begin);
	if (equal == nullptr || *begin == '"') {
		return false;
	}
	const char *key_end = equal;
	while (key_end > begin && uint8_t(key_end[-1]) <= ' ') {
		key_end--;
	}
	const char *value_begin = equal + 1;
	while (value_begin < end && uint8_t(*value_begin) <= ' ') {
		value_begin++;
	}
	if (key_end == begin) {
		return false;
	}
	if (!sink) {
		return true;
	}
	arena.clear();
	pending.clear();
	const RecordScan::Value value = RecordScan::classify(value_begin, end, RecordScan::Value::INI, arena);
	if (!_pending_value(begin, uint32_t(key_end - begin), value)) {
		return false;
	}
	_emit_cell(pending[0]);
	pending.clear();
	arena.clear();
	return true;
}

// The record at the window in the window's memory: its section line, then `key=value` lines with plain values
// (RecordScan::classify()), up to the section line of another record. Nothing reaches the sink before the record is
// complete; sub-sections, other lines and other shapes are read by the generic code from the same position.
bool INIRecordReader::_read_record_view() {
	constexpr int LOOKAHEAD = 4096;
	enum Result {
		DONE,
		MORE,
		GENERIC
	};
	int want = LOOKAHEAD;
	while (true) {
		int available = 0;
		const char *data = window.view(want, available);
		if (available <= 0) {
			return false;
		}
		const bool at_end = available < want;
		const char *end = data + available;
		const char *p = data;
		const char *id = nullptr;
		size_t id_length = 0;
		bool header = false;
		Result result = at_end ? DONE : MORE;
		int used = available;
		pending.clear();
		arena.clear();
		while (p < end) {
			const char *newline = (const char *)memchr(p, '\n', end - p);
			if (newline == nullptr && !at_end) {
				result = MORE;
				break;
			}
			const char *line_end = newline ? newline : end;
			const char *text_end = line_end > p && line_end[-1] == '\r' ? line_end - 1 : line_end;
			const char *name = nullptr;
			const char *name_end = nullptr;
			const char *b = p;
			while (b < text_end && uint8_t(*b) <= ' ') {
				b++;
			}
			// A line that starts with a plain character is a key line; blank lines, comments and sections are told apart.
			const LineKind kind = (b < text_end && *b != '[' && *b != ';' && *b != '#' && uint8_t(*b) < 0x80) ? LINE_KEY : _classify_fast(b, text_end, name, name_end);
			if (kind == LINE_SLOW) {
				result = GENERIC;
				break;
			}
			if (kind == LINE_SECTION) {
				const char *section_id = nullptr;
				const char *section_id_end = nullptr;
				const char *sub = nullptr;
				const char *sub_end = nullptr;
				if (!_section_range(name, name_end, section_id, section_id_end, sub, sub_end)) {
					result = GENERIC; // A section between the records.
					break;
				}
				if (!header) {
					if (sub != sub_end) {
						result = GENERIC;
						break;
					}
					header = true;
					id = section_id;
					id_length = size_t(section_id_end - section_id);
				} else if (size_t(section_id_end - section_id) != id_length || memcmp(section_id, id, id_length) != 0) {
					result = DONE; // The next record starts here.
					used = int(p - data);
					break;
				} else {
					result = GENERIC; // A sub-section of this record.
					break;
				}
			} else if (!header) {
				result = GENERIC;
				break;
			} else if (kind == LINE_KEY) {
				const char *e = text_end;
				while (e > b && uint8_t(e[-1]) <= ' ') {
					e--;
				}
				const char *equal = (const char *)memchr(b, '=', e - b);
				if (equal == nullptr || equal == b || *b == '"') {
					result = GENERIC;
					break;
				}
				const char *key_end = equal;
				while (key_end > b && uint8_t(key_end[-1]) <= ' ') {
					key_end--;
				}
				const char *value_begin = equal + 1;
				while (value_begin < e && uint8_t(*value_begin) <= ' ') {
					value_begin++;
				}
				if (sink && !_pending_value(b, uint32_t(key_end - b), RecordScan::classify(value_begin, e, RecordScan::Value::INI, arena))) {
					result = GENERIC;
					break;
				}
			}
			p = newline ? newline + 1 : end;
		}
		if (result == MORE) {
			if (at_end || !RecordWindow::grow_want(available, max_record_size, want)) {
				result = GENERIC;
			} else {
				continue;
			}
		}
		if (result == GENERIC || !header || used > max_record_size) {
			pending.clear();
			arena.clear();
			return false;
		}
		window.advance(used);
		if (sink) {
			_pending_flush();
		} else {
			pending.clear();
			arena.clear();
		}
		return true;
	}
}

bool INIRecordReader::_read_next() {
	if (fast_scan && !keyed && window.is_open() && _read_record_view()) {
		return true;
	}
	int line = 0;
	if (!_read_line_bytes(line)) {
		return false;
	}
	const char *name = nullptr;
	const char *name_end = nullptr;
	const char *id_begin = nullptr;
	const char *id_end = nullptr;
	const char *sub_begin = nullptr;
	const char *sub_end = nullptr;
	if (_classify_line((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size(), line, name, name_end) != LINE_SECTION) {
		return false;
	}
	_section_range(name, name_end, id_begin, id_end, sub_begin, sub_end);
	const String id = String::utf8(id_begin, int(id_end - id_begin));
	_begin_record();
	if (keyed) {
		_field_value(DataTableCodecContext::KEY_COLUMN, id);
	}
	String current_sub = String::utf8(sub_begin, int(sub_end - sub_begin));
	bool in_record = true;
	Dictionary sub_cells;
	while (true) {
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		if (!_read_line_bytes(line)) {
			if (error != OK) {
				return false;
			}
			break;
		}
		const LineKind kind = _classify_line((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size(), line, name, name_end);
		if (kind == LINE_ERROR) {
			return false;
		}
		if (kind == LINE_SKIP) {
			continue;
		}
		if (kind == LINE_SECTION) {
			if (!current_sub.is_empty() && in_record) {
				_field_value(current_sub, sub_cells);
				sub_cells = Dictionary();
			}
			if (_section_range(name, name_end, id_begin, id_end, sub_begin, sub_end)) {
				if (String::utf8(id_begin, int(id_end - id_begin)) != id) {
					window.rewind(mark, mark_line);
					return true;
				}
				in_record = true;
				current_sub = String::utf8(sub_begin, int(sub_end - sub_begin));
			} else {
				in_record = false; // Another section between the records: skipped.
				current_sub = String();
			}
			continue;
		}
		if (line_fast && in_record && current_sub.is_empty() && _read_ini_cell()) {
			continue;
		}
		if (!in_record) {
			continue;
		}
		String key;
		String value_text;
		String scan_error;
		KeyValueScanner::classify(String::utf8((const char *)record_bytes.ptr(), record_bytes.size()), false, key, value_text, scan_error);
		const Variant value = ResourceTreeMapper::ini_text_to_value(value_text);
		if (current_sub.is_empty()) {
			_field_value(key, value);
		} else {
			sub_cells[key] = value;
		}
	}
	if (!current_sub.is_empty() && in_record) {
		_field_value(current_sub, sub_cells);
	}
	return true;
}

Ref<INIRecordReader> INIRecordReader::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	return _open_as<INIRecordReader>(p_path, nullptr, p_options, p_format);
}

Ref<INIRecordReader> INIRecordReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	return _open_as<INIRecordReader>(String(), &p_bytes, p_options, p_format);
}

void INIRecordReader::_bind_methods() {
}

// JSONRecordReader: a boundary scanner finds one record, JSON parses it.

bool JSONRecordReader::_skip_space() {
	int c = window.peek();
	while (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
		window.next();
		c = window.peek();
	}
	return c >= 0;
}

bool JSONRecordReader::_scan_string(LocalVector<uint8_t> *r_bytes) {
	const int start_line = window.line;
	bool escaped = false;
	window.next();
	if (r_bytes) {
		r_bytes->push_back('"');
	}
	while (true) {
		const int c = window.next();
		// A raw line break inside a string is accepted like JSON.parse() does (max_record_size bounds an unclosed string).
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the string is not closed.", start_line), start_line);
			return false;
		}
		if (r_bytes) {
			r_bytes->push_back((uint8_t)c);
			if (!_check_size(r_bytes->size())) {
				return false;
			}
		}
		if (escaped) {
			escaped = false;
		} else if (c == '\\') {
			escaped = true;
		} else if (c == '"') {
			return true;
		}
	}
}

bool JSONRecordReader::_scan_value(LocalVector<uint8_t> *r_bytes) {
	const int start_line = window.line;
	int c = window.peek();
	if (c == '"') {
		return _scan_string(r_bytes);
	}
	if (c != '{' && c != '[') {
		while (c >= 0 && c != ',' && c != ']' && c != '}' && c != ' ' && c != '\t' && c != '\r' && c != '\n') {
			if (r_bytes) {
				r_bytes->push_back((uint8_t)c);
			}
			window.next();
			c = window.peek();
		}
		return true;
	}
	int depth = 0;
	while (true) {
		c = window.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the value is not closed.", start_line), start_line);
			return false;
		}
		if (c == '"') {
			if (!_scan_string(r_bytes)) {
				return false;
			}
			continue;
		}
		window.next();
		if (r_bytes) {
			r_bytes->push_back((uint8_t)c);
			if (!_check_size(r_bytes->size())) {
				return false;
			}
		}
		if (c == '{' || c == '[') {
			depth++;
		} else if (c == '}' || c == ']') {
			depth--;
			if (depth == 0) {
				return true;
			}
		}
	}
}

// The entries of the object at the window: whether all values are objects (a dictionary of records), and their count.
bool JSONRecordReader::_scan_entries(bool &r_records, int &r_count) {
	r_records = true;
	r_count = 0;
	window.next(); // '{'
	while (true) {
		if (!_skip_space()) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the object is not closed.", window.line), window.line);
			return false;
		}
		int c = window.peek();
		if (c == '}') {
			window.next();
			return true;
		}
		if (c == ',') {
			window.next();
			continue;
		}
		if (c != '"' || !_scan_string(nullptr) || !_skip_space() || window.next() != ':' || !_skip_space()) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: a key and ':' expected.", window.line), window.line);
			return false;
		}
		r_records = r_records && window.peek() == '{';
		r_count++;
		if (!_scan_value(nullptr)) {
			return false;
		}
	}
}

static String _json_decode_key(const LocalVector<uint8_t> &p_bytes) {
	const char *data = (const char *)p_bytes.ptr();
	if (memchr(data, '\\', p_bytes.size()) == nullptr) {
		return String::utf8(data + 1, p_bytes.size() - 2);
	}
	return JSON::parse_string(String::utf8(data, p_bytes.size()));
}

Error JSONRecordReader::_locate() {
	keyed = false;
	container = 0;
	if (!_skip_space()) {
		_fail(ERR_PARSE_ERROR, "Line 1: the text is empty.", 1);
		return ERR_PARSE_ERROR;
	}
	const int first = window.peek();
	if (first == '[') {
		window.next();
		container = '[';
		return OK;
	}
	if (first != '{') {
		_fail(ERR_INVALID_DATA, "The document holds no list of records.", window.line);
		return ERR_INVALID_DATA;
	}
	const int64_t root_position = window.get_position();
	const int root_line = window.line;
	// The root entries: their count, whether all are records, the first one and the one named like the table.
	window.next();
	int count = 0;
	bool all_records = true;
	String first_key;
	int64_t first_position = -1;
	int first_line = 0;
	bool first_fits = false;
	int64_t hint_position = -1;
	int hint_line = 0;
	LocalVector<uint8_t> key_bytes;
	while (true) {
		if (!_skip_space()) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the object is not closed.", root_line), root_line);
			return ERR_PARSE_ERROR;
		}
		const int c = window.peek();
		if (c == '}') {
			break;
		}
		if (c == ',') {
			window.next();
			continue;
		}
		key_bytes.clear();
		if (c != '"' || !_scan_string(&key_bytes) || !_skip_space() || window.next() != ':' || !_skip_space()) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: a key and ':' expected.", window.line), window.line);
			return ERR_PARSE_ERROR;
		}
		const String key = _json_decode_key(key_bytes);
		const int64_t value_position = window.get_position();
		const int value_line = window.line;
		const int kind = window.peek();
		bool fits = kind == '[';
		if (kind == '{') {
			bool records = false;
			int entries = 0;
			if (!_scan_entries(records, entries)) {
				return error;
			}
			fits = records && entries > 0;
		} else if (!_scan_value(nullptr)) {
			return error;
		}
		all_records = all_records && kind == '{';
		if (count == 0) {
			first_key = key;
			first_position = value_position;
			first_line = value_line;
			first_fits = fits;
		}
		if (!table_hint.is_empty() && key == table_hint && fits) {
			hint_position = value_position;
			hint_line = value_line;
		}
		count++;
	}
	int64_t position = -1;
	int line = 0;
	if (hint_position >= 0) {
		position = hint_position;
		line = hint_line;
	} else if (count == 1 && first_fits) {
		position = first_position;
		line = first_line;
		table_name = first_key;
	} else if (count > 0 && all_records) {
		position = root_position;
		line = root_line;
	} else {
		_fail(ERR_INVALID_DATA, "The document holds no list of records: expected a list, a dictionary of records, or one of them under one key.", root_line);
		return ERR_INVALID_DATA;
	}
	window.jump(position, line);
	container = window.next();
	keyed = container == '{';
	return OK;
}

Error JSONRecordReader::_start() {
	if (parser.is_null()) {
		parser.instantiate();
	}
	return _locate();
}

bool JSONRecordReader::_has_next() {
	if (!_skip_space()) {
		_fail(ERR_PARSE_ERROR, vformat("Line %d: the list of records is not closed.", window.line), window.line);
		return false;
	}
	const int c = window.peek();
	return c != ']' && c != '}';
}

// Reads the flat record at `p_begin` (an object of strings, numbers, true, false and null, no nesting) into `pending`.
JSONRecordReader::ScanResult JSONRecordReader::_scan_record(const char *p_begin, const char *p_end, int &r_used) {
	pending.clear();
	arena.clear();
	const char *p = p_begin;
	if (p >= p_end) {
		return SCAN_MORE;
	}
	if (*p != '{') {
		return SCAN_GENERIC;
	}
	p++;
	auto skip_space = [&]() {
		while (p < p_end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
			p++;
		}
	};
	skip_space();
	if (p >= p_end) {
		return SCAN_MORE;
	}
	while (*p != '}') {
		if (*p != '"') {
			return SCAN_GENERIC;
		}
		PendingCell cell;
		const char *key_end = RecordScan::find_quote_or_escape(p + 1, p_end);
		if (key_end >= p_end) {
			return SCAN_MORE;
		}
		if (*key_end == '\\') {
			return SCAN_GENERIC;
		}
		cell.name = p + 1;
		cell.name_length = uint32_t(key_end - p - 1);
		p = key_end + 1;
		skip_space();
		if (p >= p_end) {
			return SCAN_MORE;
		}
		if (*p != ':') {
			return SCAN_GENERIC;
		}
		p++;
		skip_space();
		if (p >= p_end) {
			return SCAN_MORE;
		}
		const char c = *p;
		if (c == '"') {
			const char *start = p + 1;
			const char *stop = RecordScan::find_quote_or_escape(start, p_end);
			if (stop >= p_end) {
				return SCAN_MORE;
			}
			if (*stop == '"') {
				cell.kind = PendingCell::TEXT;
				cell.text = start;
				cell.length = uint32_t(stop - start);
				p = stop + 1;
			} else {
				// Escapes: the text is decoded into the arena.
				const uint32_t offset = arena.size();
				const char *piece = start;
				while (true) {
					const uint32_t old_size = arena.size();
					arena.resize(old_size + (stop - piece));
					memcpy(arena.ptr() + old_size, piece, stop - piece);
					if (*stop == '"') {
						break;
					}
					if (stop + 1 >= p_end) {
						return SCAN_MORE;
					}
					char decoded[4];
					int decoded_length = 1;
					const char escape = stop[1];
					stop += 2;
					switch (escape) {
						case '"':
						case '\\':
						case '/':
							decoded[0] = escape;
							break;
						case 'b':
							decoded[0] = '\b';
							break;
						case 'f':
							decoded[0] = '\f';
							break;
						case 'n':
							decoded[0] = '\n';
							break;
						case 'r':
							decoded[0] = '\r';
							break;
						case 't':
							decoded[0] = '\t';
							break;
						case 'u': {
							if (stop + 4 > p_end) {
								return SCAN_MORE;
							}
							int code = RecordScan::hex4(stop);
							if (code <= 0) {
								return SCAN_GENERIC;
							}
							stop += 4;
							if (code >= 0xD800 && code <= 0xDBFF) {
								if (stop + 6 > p_end) {
									return SCAN_MORE;
								}
								const int low = stop[0] == '\\' && stop[1] == 'u' ? RecordScan::hex4(stop + 2) : -1;
								if (low < 0xDC00 || low > 0xDFFF) {
									return SCAN_GENERIC;
								}
								code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
								stop += 6;
							} else if (code >= 0xDC00 && code <= 0xDFFF) {
								return SCAN_GENERIC;
							}
							decoded_length = int(RecordScan::put_utf8(decoded, uint32_t(code)) - decoded);
							break;
						}
						default:
							return SCAN_GENERIC;
					}
					const uint32_t at = arena.size();
					arena.resize(at + decoded_length);
					memcpy(arena.ptr() + at, decoded, decoded_length);
					piece = stop;
					stop = RecordScan::find_quote_or_escape(piece, p_end);
					if (stop >= p_end) {
						return SCAN_MORE;
					}
				}
				cell.kind = PendingCell::ARENA_TEXT;
				cell.integer = offset;
				cell.length = arena.size() - offset;
				p = stop + 1;
			}
		} else if (c == '-' || (c >= '0' && c <= '9')) {
			const char *start = p;
			while (p < p_end && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) {
				p++;
			}
			if (p >= p_end) {
				return SCAN_MORE;
			}
			double number = 0;
			if (!RecordScan::parse_float(start, p, number)) {
				return SCAN_GENERIC; // Long numbers and malformed tokens (`1-2`, `1.2.3`): the generic parser decides.
			}
			cell.kind = PendingCell::FLOAT;
			cell.number = number;
		} else if (c == 't' || c == 'f' || c == 'n') {
			const int length = c == 'f' ? 5 : 4;
			if (p + length >= p_end) {
				return SCAN_MORE;
			}
			if (memcmp(p, c == 't' ? "true" : (c == 'f' ? "false" : "null"), length) != 0) {
				return SCAN_GENERIC;
			}
			cell.kind = c == 'n' ? PendingCell::NIL : PendingCell::BOOL;
			cell.integer = c == 't' ? 1 : 0;
			p += length;
		} else {
			return SCAN_GENERIC; // Nested values and anything else.
		}
		pending.push_back(cell);
		skip_space();
		if (p >= p_end) {
			return SCAN_MORE;
		}
		if (*p == ',') {
			p++;
			skip_space();
			if (p >= p_end) {
				return SCAN_MORE;
			}
		} else if (*p != '}') {
			return SCAN_GENERIC;
		}
	}
	r_used = int(p + 1 - p_begin);
	return SCAN_DONE;
}

// The flat record at the window, read from the window's memory. False: the generic reader takes the record.
bool JSONRecordReader::_read_flat() {
	constexpr int LOOKAHEAD = 4096;
	if (!_skip_space()) {
		return false;
	}
	int want = LOOKAHEAD;
	int available = 0;
	const char *data = window.view(want, available);
	ScanResult result = SCAN_GENERIC;
	int used = 0;
	while (true) {
		result = _scan_record(data, data + available, used);
		if (result != SCAN_MORE) {
			break;
		}
		if (available < want || !RecordWindow::grow_want(available, max_record_size, want)) {
			result = SCAN_GENERIC; // The file ends inside the record: the generic reader reports it.
			break;
		}
		data = window.view(want, available);
	}
	if (result != SCAN_DONE || used > max_record_size) {
		pending.clear();
		arena.clear();
		return false;
	}
	window.advance(used);
	if (sink) {
		_pending_flush();
	} else {
		pending.clear();
		arena.clear();
	}
	return true;
}

bool JSONRecordReader::_read_next() {
	if (fast_scan && !keyed && window.is_open() && _read_flat()) {
		_skip_space();
		if (window.peek() == ',') {
			window.next();
		}
		return true;
	}
	Variant key;
	if (keyed) {
		record_bytes.clear();
		if (window.peek() != '"' || !_scan_string(&record_bytes) || !_skip_space() || window.next() != ':' || !_skip_space()) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: a key and ':' expected.", window.line), window.line);
			return false;
		}
		key = _json_decode_key(record_bytes);
	}
	const int line = window.line;
	if (window.peek() != '{') {
		_fail(ERR_INVALID_DATA, keyed ? vformat("The entry \"%s\" is no record (Dictionary).", String(key)) : String("Every element of the list must be a record (Dictionary)."), line);
		return false;
	}
	record_bytes.clear();
	if (!_scan_value(&record_bytes)) {
		return false;
	}
	if (sink) {
		const Error err = parser->parse(String::utf8((const char *)record_bytes.ptr(), record_bytes.size()));
		if (err != OK) {
			const int error_at = line + parser->get_error_line(); // JSON::get_error_line() is 0-based.
			_fail(err, vformat("Line %d: %s", error_at, parser->get_error_message()), error_at);
			return false;
		}
		_begin_record();
		_field_record(parser->get_data(), keyed ? &key : nullptr);
	}
	_skip_space();
	if (window.peek() == ',') {
		window.next();
	}
	return true;
}

Ref<JSONRecordReader> JSONRecordReader::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<JSON> &p_format) {
	return _open_as<JSONRecordReader>(p_path, nullptr, p_options, p_format);
}

Ref<JSONRecordReader> JSONRecordReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options, const Ref<JSON> &p_format) {
	return _open_as<JSONRecordReader>(String(), &p_bytes, p_options, p_format);
}

void JSONRecordReader::_bind_methods() {
}

// RecordReaderCursor.

int RecordReaderCursor::Columns::add_column(const StringName &p_name, Variant::Type p_type) {
	const int *found = indices.getptr(p_name);
	if (found) {
		return *found;
	}
	names.push_back(p_name);
	indices.insert(p_name, names.size() - 1);
	return names.size() - 1;
}

RecordReaderCursor::RecordReaderCursor(const Ref<RecordReader> &p_reader, bool p_float_numbers) :
		reader(p_reader), float_numbers(p_float_numbers) {}

Error RecordReaderCursor::read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) {
	columns.target = &r_sink;
	const Error err = reader->read_into(columns);
	columns.target = nullptr;
	if (err != OK && err != ERR_FILE_EOF) {
		r_context.error = reader->get_error_message();
	}
	return err;
}

Error RecordReaderCursor::seek_row(int64_t p_row, DataTableCodecContext &r_context) {
	const int saved = reader->get_record_index();
	const Error err = reader->seek_record(int(MIN(p_row, int64_t(INT32_MAX))));
	if (err == ERR_FILE_EOF) {
		reader->seek_record(saved);
		r_context.error = vformat("Row %d is after the end of the file.", p_row);
		return ERR_PARAMETER_RANGE_ERROR;
	}
	if (err != OK) {
		r_context.error = vformat("The file cannot be read up to row %d: %s", p_row, reader->get_error_message());
	}
	return err;
}

RecordReaderCursor::~RecordReaderCursor() {
	reader->close();
}
