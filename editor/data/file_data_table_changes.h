/**************************************************************************/
/*  file_data_table_changes.h                                             */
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

#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/templates/local_vector.h"

// Writes a CSV or JSON file with the changes of its DataTableView (#919). The records of the file are copied byte for byte, only
// changed and new ones are written anew; in a changed record the other values keep their text. It writes `<path>.tmp`, which
// replaces the file in commit(). Memory: a block of the file, not the file. Editor only.
class FileDataTableTextSave {
	struct Span {
		int64_t from = 0;
		int64_t to = 0;
	};

	String path;
	String temp_path;
	Ref<FileAccess> source;
	Ref<FileAccess> target;
	uint64_t written = 0;
	const DataTableView *view = nullptr;
	LocalVector<int32_t> order;
	uint32_t next = 0;
	bool json = false;
	Error error = OK;
	String message;

	// The part of the file in memory. A record is read whole: its offsets are valid until the next one is read.
	LocalVector<uint8_t> input;
	int64_t input_size = 0;
	int64_t at = 0; // The byte behind the last record.
	bool source_ended = false;
	int32_t row = 0; // The records read so far.
	// The last record: what stands before it (line breaks, the comma), its text and its line break (CSV).
	int64_t gap_from = 0;
	Span record;
	int64_t record_end = 0;
	LocalVector<Span> cells; // CSV: the cells of the record as they are written.

	LocalVector<uint8_t> output;
	bool line_open = false; // CSV: the last line has no line break.
	bool any_written = false; // JSON: a comma comes before the next record.

	LocalVector<String> names;
	char separator = ',';
	CharString line_break = "\n";
	CharString comma = ",";
	String sample; // JSON: a record of the file, new ones look like it.

	bool _fail(Error p_error, const String &p_message);
	// Reads on; what is behind `at` stays. False at the end of the file.
	bool _read_block();
	int64_t _skip_bom() const;
	// 1: the next record is in `record`, 0: there is none, -1: more of the file is needed.
	int _scan_csv(bool p_cells);
	int _scan_json();
	bool _read_record();
	void _put(const uint8_t *p_bytes, int64_t p_size);
	void _put(const CharString &p_text) { _put((const uint8_t *)p_text.get_data(), p_text.length()); }
	void _put_input(int64_t p_from, int64_t p_to) { _put(input.ptr() + p_from, p_to - p_from); }
	bool _flush(bool p_all);

	static String _quoted(const String &p_text, char32_t p_separator);
	bool _write_csv_line(const HashMap<int, DataTableChanges::Cell> *p_edits, bool p_new);
	bool _write_json_record(const HashMap<int, DataTableChanges::Cell> *p_edits, bool p_new);
	bool _write_next();
	bool _write_rest();

public:
	// Whether the Tables dock can show the file in pages: CSV, or JSON with a list at the top.
	static bool can_page(const String &p_path);

	// `p_order`: the row ids of DataTableView::begin_save().
	Error open(const DataTableView *p_view, const LocalVector<int32_t> &p_order);
	// Goes on for about `p_usec`; true at the end or after an error.
	bool work(uint64_t p_usec);
	// Closes both files, then the new one replaces the old one. The view must have released the file before.
	Error commit();
	Error get_error() const { return error; }
	String get_error_message() const { return message; }
	float get_progress() const { return order.is_empty() ? 1.0f : float(double(next) / double(order.size())); }

	// Without a commit(): the old file stays as it was, the temporary one is removed.
	~FileDataTableTextSave();
};
