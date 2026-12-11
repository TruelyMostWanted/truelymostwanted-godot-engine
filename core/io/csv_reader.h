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

#include "core/io/csv_format.h"
#include "core/io/record_reader.h"
#include "core/templates/hash_set.h"

// Reads a CSV file (UTF-8, RFC 4180, the rules of the CSV codec) record by record. Each record is one row: a Dictionary
// of its cells keyed by the header (read_record()), or all cells as text (read_row()). An empty cell that is not quoted
// is absent, "" is an empty text; blank lines are skipped (in a table of one column they are rows without a cell). Empty
// header names become column_N, repeated ones name_2, name_3, ...
class CSVRecordReader : public RecordReader {
	GDCLASS(CSVRecordReader, RecordReader);

	PackedStringArray header;
	LocalVector<CharString> column_names;
	HashSet<String> used_names;
	String duplicates;
	char32_t delimiter = ',';
	uint32_t column_count = 0;

	// The cells of the last record: their ends in record_bytes and whether they were quoted.
	LocalVector<uint32_t> cell_ends;
	LocalVector<uint8_t> cell_quoted;
	PackedStringArray *row_out = nullptr;

	bool _read_cells();
	bool _read_cells_fast();
	void _add_column_name(const String &p_header);

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override { return memnew(CSV); }
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<CSVRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<CSV> &p_format = Ref<CSV>());
	static Ref<CSVRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<CSV> &p_format = Ref<CSV>());
	PackedStringArray get_header() const { return header; }
	PackedStringArray read_row();
	Array read_rows(int p_count);
};
