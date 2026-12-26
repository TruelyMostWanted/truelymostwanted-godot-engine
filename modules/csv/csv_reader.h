/**************************************************************************/
/*  csv_reader.h                                                          */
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

#pragma once

#include "csv_options.h"

#include "core/io/data_result.h"
#include "core/io/record_window.h"
#include "core/object/ref_counted.h"

// Reads a CSV file (RFC 4180, UTF-8) line by line: one 64 KiB chunk and one record in memory (#843). One record is one
// line: a Dictionary of column name to text. Not thread safe: one reader belongs to one thread at a time.
class CSVReader : public RefCounted {
	GDCLASS(CSVReader, RefCounted);

public:
	static constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;

private:
	RecordWindow window;
	Ref<CSVOptions> options;
	CharString text_backing;
	char separator = ',';
	PackedStringArray column_names;
	String similar_name; // The first column whose name differs from another one only in case or underscores.
	int similar_column = 0;
	bool opened = false;
	bool eof = false;
	int column = 1;
	int record_line = 0;
	Error error = OK;
	String message;
	int error_line = 0;
	int error_column = 0;
	// The cells of the record being read, kept between records.
	LocalVector<String> row_cells;
	int short_records = 0;
	int first_short_line = 0;

	void _fail(Error p_error, const String &p_message, int p_line, int p_column);
	// 1: a record was read, 0: the end of the file, -1: an error (set).
	int _read_cells(LocalVector<String> &r_cells, LocalVector<int> *r_cell_columns = nullptr);
	char _detect_separator();
	bool _read_header();
	void _start(const Ref<FileAccess> &p_file, const Ref<CSVOptions> &p_options);

protected:
	static void _bind_methods();

public:
	static Ref<CSVReader> open(const String &p_path, const Ref<CSVOptions> &p_options = Ref<CSVOptions>());
	// C++ only: the same reader over a text.
	static Ref<CSVReader> open_text(const String &p_text, const Ref<CSVOptions> &p_options = Ref<CSVOptions>());

	// C++ only: for a read into a class or a layout. Fails when two columns fit the same variable, such as `Name` and `name`.
	bool refuse_similar_names();

	bool is_open() const { return opened; }
	PackedStringArray get_column_names() const { return column_names; }
	String get_separator() const { return String::chr(separator); }
	Variant read_record();
	// C++ only (the row cursor): the cells of the next record in the order of the columns (a short line has fewer), valid until
	// the next read. Null at the end or on an error, as read_record().
	const LocalVector<String> *read_cells();
	Array read_records(int p_count);
	bool is_eof();
	int get_line() const { return record_line; }
	// C++ only: the bytes read so far, 0 after close().
	int64_t get_byte_position() const { return window.get_position(); }
	// C++ only (the row cursor): the line of the next byte, and back to a place where a record begins. False after an error.
	int get_byte_line() const { return window.line; }
	bool jump_record(int64_t p_position, int p_line);
	// C++ only (the row cursor): closes the file until the next read; `p_path` is the path of open().
	void release_file(const String &p_path) { window.release_file(p_path); }
	Ref<DataResult> get_result() const;
	void close();

	~CSVReader() { close(); }
};
