/**************************************************************************/
/*  parquet_reader.h                                                      */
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

#include "parquet_encoding.h"
#include "parquet_format.h"
#include "parquet_options.h"

#include "core/io/data_layout_column.h"
#include "core/io/data_result.h"
#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// Reads a Parquet file record by record, or one column alone (#2222). open() reads only the end of the file; after that one page
// per column is in memory, and a page that is not needed is not unpacked. No size in the file decides alone how much is reserved:
// lists grow page by page. One reader belongs to one thread at a time.
class ParquetReader : public RefCounted {
	GDCLASS(ParquetReader, RefCounted);

	// The page of one column that holds the next record.
	struct Cursor {
		uint32_t column = 0;
		ParquetPageReader pages;
		int64_t group = -1;
		// Records count from the start of the file. No page: 0 records.
		int64_t first_record = 0;
		int64_t record_count = 0;
		ParquetColumnValues values;
	};

	String path;
	bool memory_mode = false;
	Ref<FileAccess> file;
	PackedByteArray backing;
	ParquetFooter footer;
	// The columns of a record, in the order of the file.
	LocalVector<Cursor> cursors;
	int64_t record_index = 0;
	bool opened = false;
	// The file as it was opened, to know it again after release_file().
	uint64_t file_time = 0;
	int64_t file_size = -1;
	uint32_t file_end_hash = 0;

	Error error = OK;
	String message;
	int error_record = 0;
	int error_column = 0;
	String error_name;

	void _fail(Error p_error, const String &p_message);
	void _fail_column(Error p_error, uint32_t p_column, const String &p_reason, int64_t p_record);
	String _get_message(const String &p_reason) const;
	String _get_column_reason(Error p_error, uint32_t p_column, const String &p_reason) const;
	void _start(const Ref<FileAccess> &p_file, const Ref<ParquetOptions> &p_options);
	// The file again after release_file(). False if it is another one now or cannot be opened.
	bool _open_again();
	bool _select_columns(const Vector<String> &p_names);
	int64_t _find_column(const String &p_name) const;
	uint32_t _find_group(int64_t p_record) const;
	Error _open_part(ParquetPageReader &r_pages, uint32_t p_column, uint32_t p_group, String &r_message) const;
	Error _fill(Cursor &r_cursor, int64_t p_record, String &r_message);
	// The page of every column for the next record. False at the end or after an error.
	bool _load_record();

	// Prints why these records of a column cannot be read, also the error that stopped the reader. `r_count` becomes the number of records that are there.
	bool _check_range(const String &p_column, int64_t p_first, int64_t &r_count, uint32_t &r_column) const;
	// Calls `p_take(values, from, count, first_record)` for each page, `from` counts inside the page. Prints an error; a broken page
	// stops the reader, an encoding that is not read does not.
	template <typename F>
	bool _read_range(uint32_t p_column, int64_t p_first, int64_t p_count, F p_take);
	template <typename T>
	Variant _read_values(uint32_t p_column, LocalVector<T> ParquetColumnValues::*p_list, int64_t p_first, int64_t p_count);

protected:
	static void _bind_methods();

public:
	static Ref<ParquetReader> open(const String &p_path, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	// C++ only: the same reader over bytes.
	static Ref<ParquetReader> open_bytes(const PackedByteArray &p_bytes, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());

	// C++ only, for a table that is looked at (#2225): a column that cannot be read is left out, it does not stop reading.
	void leave_out_unreadable_columns();
	// Why a column of get_columns() cannot be read, as `column "tags" holds nested values.`; empty = it can be read.
	String get_column_issue(int p_column) const;
	// How the file was written, for the one who writes it again (#2227): the packing of its first group and the records per group.
	ParquetOptions::CompressionKind get_compression() const;
	int get_records_per_group() const;
	// read_record() without a Dictionary: one value per column of get_columns(), null = missing or not read.
	bool read_cells(LocalVector<Variant> &r_cells);

	// C++ only: closes the file until the next page is needed, so others can replace or delete it (Windows). The list of columns and the
	// unpacked pages stay. A file that changed in the meantime gives an error, never records of the new file.
	void release_file();
	// True if the file is released and is not the one that was opened.
	bool is_file_changed() const;

	bool is_open() const { return opened; }
	TypedArray<DataLayoutColumn> get_columns() const;
	int64_t get_record_count() const { return footer.record_count; }
	int64_t get_record_index() const { return record_index; }
	Error seek_record(int64_t p_index);
	Variant read_record();
	Array read_records(int64_t p_count);
	Variant read_column_values(const String &p_column, int64_t p_first = 0, int64_t p_count = -1);
	PackedInt64Array get_missing_records(const String &p_column, int64_t p_first = 0, int64_t p_count = -1);
	bool is_eof() const;
	Ref<DataResult> get_result() const;
	void close();

	~ParquetReader() { close(); }
};
