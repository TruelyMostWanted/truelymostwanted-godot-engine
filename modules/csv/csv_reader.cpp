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

#include "core/io/file_access.h"
#include "core/io/file_access_memory.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

void CSVReader::_fail(Error p_error, const String &p_message, int p_line, int p_column) {
	if (error == OK) {
		error = p_error;
		message = p_message;
		error_line = p_line;
		error_column = p_column;
	}
	eof = true;
}

int CSVReader::_read_cells(LocalVector<String> &r_cells, LocalVector<int> *r_cell_columns) {
	r_cells.clear();
	// Empty lines are skipped.
	while (true) {
		const int c = window.peek();
		if (c != '\r' && c != '\n') {
			break;
		}
		window.next();
		if (c == '\r' && window.peek() == '\n') {
			window.next();
		}
		column = 1;
	}
	if (window.peek() < 0) {
		return 0;
	}
	record_line = window.line;
	int64_t record_bytes = 0;
	LocalVector<uint8_t> buffer;
	String cell;
	while (true) {
		buffer.clear();
		if (r_cell_columns) {
			r_cell_columns->push_back(column);
		}
		int c = window.peek();
		bool taken = false;
		if (c == '"') {
			const int quote_line = window.line;
			const int quote_column = column;
			window.next();
			column++;
			// A quoted cell without a doubled quote or a line break that lies in the chunk: the run up to the closing quote.
			{
				const uint8_t *base = window.chunk.ptr() + window.chunk_position;
				const int available = window.chunk_length - window.chunk_position;
				int i = 0;
				while (i < available && base[i] != '"' && base[i] != '\n') {
					i++;
				}
				if (i + 1 < available && base[i] == '"' && base[i + 1] != '"' && record_bytes + i <= MAX_RECORD_SIZE) {
					const int next_byte = base[i + 1];
					if (next_byte == separator || next_byte == '\r' || next_byte == '\n') {
						cell = i == 0 ? String() : String::utf8((const char *)base, i);
						window.chunk_position += i + 1;
						column += i + 1;
						record_bytes += i;
						taken = true;
					}
				}
			}
			while (!taken) {
				c = window.next();
				if (c < 0) {
					_fail(ERR_PARSE_ERROR, "The quoted cell is not closed.", quote_line, quote_column);
					return -1;
				}
				if (c == '\n') {
					column = 1;
				} else {
					column++;
				}
				if (c == '"') {
					if (window.peek() == '"') {
						window.next();
						column++;
						buffer.push_back('"');
						record_bytes++;
						continue;
					}
					break;
				}
				buffer.push_back(uint8_t(c));
				if (++record_bytes > MAX_RECORD_SIZE) {
					_fail(ERR_OUT_OF_MEMORY, "A record is longer than 16 MiB (an unclosed quote?).", record_line, quote_column);
					return -1;
				}
			}
			if (!taken) {
				c = window.peek();
				if (c >= 0 && c != separator && c != '\r' && c != '\n') {
					_fail(ERR_PARSE_ERROR, "Text after the closing quote of a cell.", window.line, column);
					return -1;
				}
			}
		} else {
			// An unquoted cell that lies in the chunk with its end: the run up to the separator or line break.
			if (c >= 0) {
				const uint8_t *base = window.chunk.ptr() + window.chunk_position;
				const int available = window.chunk_length - window.chunk_position;
				int i = 0;
				while (i < available && base[i] != separator && base[i] != '\r' && base[i] != '\n') {
					i++;
				}
				if (i < available && record_bytes + i <= MAX_RECORD_SIZE) {
					cell = i == 0 ? String() : String::utf8((const char *)base, i);
					window.chunk_position += i;
					column += i;
					record_bytes += i;
					taken = true;
				}
			}
			while (!taken && (c = window.peek()) >= 0 && c != separator && c != '\r' && c != '\n') {
				window.next();
				column++;
				buffer.push_back(uint8_t(c));
				if (++record_bytes > MAX_RECORD_SIZE) {
					_fail(ERR_OUT_OF_MEMORY, "A record is longer than 16 MiB.", record_line, column);
					return -1;
				}
			}
		}
		r_cells.push_back(taken ? cell : (buffer.is_empty() ? String() : String::utf8((const char *)buffer.ptr(), int(buffer.size()))));
		c = window.peek();
		if (c == separator) {
			window.next();
			column++;
			continue;
		}
		if (c == '\r') {
			window.next();
			if (window.peek() == '\n') {
				window.next();
			}
		} else if (c == '\n') {
			window.next();
		}
		column = 1;
		return 1;
	}
}

// The separator that appears most often outside quotes in the first line; a tie goes `,` `;` tab, none gives `,`.
char CSVReader::_detect_separator() {
	int available = 0;
	const char *data = window.view(4096, available);
	int counts[3] = { 0, 0, 0 };
	bool quoted = false;
	for (int i = 0; i < available; i++) {
		const char c = data[i];
		if (c == '"') {
			quoted = !quoted;
		} else if (!quoted) {
			if (c == '\n' || c == '\r') {
				break;
			}
			if (c == ',') {
				counts[0]++;
			} else if (c == ';') {
				counts[1]++;
			} else if (c == '\t') {
				counts[2]++;
			}
		}
	}
	static const char found[3] = { ',', ';', '\t' };
	int best = 0;
	for (int i = 1; i < 3; i++) {
		if (counts[i] > counts[best]) {
			best = i;
		}
	}
	return found[best];
}

bool CSVReader::_read_header() {
	if (!options->has_header()) {
		const Ref<DataLayout> layout = options->get_layout();
		if (layout.is_null()) {
			_fail(ERR_UNCONFIGURED, "CSVOptions.header is off and the options have no layout: the columns have no names.", 0, 0);
			return false;
		}
		const TypedArray<DataLayoutColumn> columns = layout->get_columns();
		for (int i = 0; i < columns.size(); i++) {
			const Ref<DataLayoutColumn> column_info = columns[i];
			if (column_info.is_valid()) {
				column_names.push_back(String(column_info->get_name()));
			}
		}
		return true;
	}
	LocalVector<String> cells;
	LocalVector<int> cell_columns;
	const int state = _read_cells(cells, &cell_columns);
	if (state < 0) {
		return false;
	}
	if (state == 0) {
		eof = true;
		return true;
	}
	HashSet<String> seen;
	HashSet<String> seen_normal;
	for (uint32_t i = 0; i < cells.size(); i++) {
		const String &name = cells[i];
		if (name.is_empty()) {
			_fail(ERR_INVALID_DATA, vformat("The header has an empty column name (column %d).", i + 1), 1, cell_columns[i]);
			return false;
		}
		if (seen.has(name)) {
			_fail(ERR_DUPLICATE_SYMBOL, vformat("The column \"%s\" appears twice in the header.", name), 1, cell_columns[i]);
			return false;
		}
		seen.insert(name);
		const String normal = name.to_lower().replace("_", "");
		if (seen_normal.has(normal) && similar_name.is_empty()) {
			similar_name = name;
			similar_column = cell_columns[i];
		}
		seen_normal.insert(normal);
		column_names.push_back(name);
	}
	record_line = 1;
	return true;
}

bool CSVReader::refuse_similar_names() {
	if (similar_name.is_empty()) {
		return true;
	}
	_fail(ERR_DUPLICATE_SYMBOL, vformat("The column \"%s\" is ambiguous: another column has the same name except for case and underscores, and both fit the same variable.", similar_name), 1, similar_column);
	close();
	return false;
}

void CSVReader::_start(const Ref<FileAccess> &p_file, const Ref<CSVOptions> &p_options) {
	options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	window.open(p_file);
	const String set_separator = options->get_separator();
	if (!set_separator.is_empty()) {
		if (set_separator[0] > 0x7F) {
			_fail(ERR_INVALID_PARAMETER, "The separator of a CSV file has to be an ASCII character.", 0, 0);
			window.close();
			return;
		}
		separator = char(set_separator[0]);
	} else {
		separator = _detect_separator();
	}
	opened = true;
	if (!_read_header()) {
		opened = false;
		window.close();
	} else if (options->get_layout().is_valid()) {
		refuse_similar_names();
	}
}

Ref<CSVReader> CSVReader::open(const String &p_path, const Ref<CSVOptions> &p_options) {
	Ref<CSVReader> reader;
	reader.instantiate();
	Error open_error = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (file.is_null()) {
		reader->_fail(open_error, vformat("Cannot open \"%s\".", p_path), 0, 0);
		return reader;
	}
	reader->_start(file, p_options);
	return reader;
}

Ref<CSVReader> CSVReader::open_text(const String &p_text, const Ref<CSVOptions> &p_options) {
	Ref<CSVReader> reader;
	reader.instantiate();
	reader->text_backing = p_text.utf8();
	Ref<FileAccessMemory> memory;
	memory.instantiate();
	memory->open_custom((const uint8_t *)reader->text_backing.get_data(), reader->text_backing.length());
	reader->_start(memory, p_options);
	return reader;
}

bool CSVReader::jump_record(int64_t p_position, int p_line) {
	if (!opened || error != OK) {
		return false;
	}
	window.rewind(p_position, p_line);
	column = 1;
	eof = false;
	return true;
}

const LocalVector<String> *CSVReader::read_cells() {
	if (!opened || eof) {
		return nullptr;
	}
	LocalVector<String> &cells = row_cells;
	const int state = _read_cells(cells);
	if (state <= 0) {
		eof = true;
		return nullptr;
	}
	if (cells.size() > uint32_t(column_names.size())) {
		_fail(ERR_INVALID_DATA, vformat("The line has %d cells but there are %d columns.", int(cells.size()), column_names.size()), record_line, 0);
		return nullptr;
	}
	if (cells.size() < uint32_t(column_names.size())) {
		if (short_records++ == 0) {
			first_short_line = record_line;
		}
	}
	return &cells;
}

Variant CSVReader::read_record() {
	const LocalVector<String> *cells = read_cells();
	if (cells == nullptr) {
		return Variant();
	}
	Dictionary record;
	for (uint32_t i = 0; i < cells->size(); i++) {
		record[column_names[i]] = (*cells)[i];
	}
	return record;
}

Array CSVReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		const Variant record = read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool CSVReader::is_eof() {
	return eof || !opened || window.peek() < 0;
}

Ref<DataResult> CSVReader::get_result() const {
	PackedStringArray warnings;
	if (short_records > 0) {
		warnings.push_back(vformat("%d lines have fewer cells than columns (first: line %d); the missing cells are absent.", short_records, first_short_line));
	}
	return DataResult::create(Variant(), error, message, error_line, error_column, String(), warnings);
}

void CSVReader::close() {
	window.close();
	opened = false;
	eof = true;
}

void CSVReader::_bind_methods() {
	ClassDB::bind_static_method("CSVReader", D_METHOD("open", "path", "options"), &CSVReader::open, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &CSVReader::is_open);
	ClassDB::bind_method(D_METHOD("get_column_names"), &CSVReader::get_column_names);
	ClassDB::bind_method(D_METHOD("get_separator"), &CSVReader::get_separator);
	ClassDB::bind_method(D_METHOD("read_record"), &CSVReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &CSVReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &CSVReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &CSVReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &CSVReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &CSVReader::close);
}
