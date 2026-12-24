/**************************************************************************/
/*  csv_writer.h                                                          */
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
#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// Writes flat records as CSV lines (#843). Writes `<path>.tmp` and renames it on close(); a writer freed without close() or
// after an error deletes the temp file and leaves the old file as it was. One 64 KiB buffer. One thread at a time.
class CSVWriter : public RefCounted {
	GDCLASS(CSVWriter, RefCounted);

	static constexpr int BUFFER_SIZE = 65536;

	Ref<CSVOptions> options;
	String path;
	String temp_path;
	Ref<FileAccess> file;
	String buffer;
	uint64_t written = 0; // Bytes stored in the file.
	bool text_mode = false;
	bool opened = false;
	bool columns_known = false;
	bool header_written = false;
	char32_t separator = ',';
	String newline = "\n";
	PackedStringArray columns;
	HashSet<String> column_set;
	LocalVector<Variant> column_keys; // The columns as keys of a record.
	LocalVector<const Variant *> record_values; // The values of the record being written, null where it has none.
	Error error = OK;
	String message;

	void _begin(const Ref<CSVOptions> &p_options, const String &p_path_hint);
	void _open(const String &p_path, const Ref<CSVOptions> &p_options);
	void _fail(Error p_error, const String &p_message);
	void _set_columns(const PackedStringArray &p_columns);
	void _write_cell(const String &p_cell, bool p_only_column);
	void _write_line(const Vector<String> &p_cells);
	void _flush(bool p_force);
	void _discard();
	Error _write_header();
	bool _cell_text(const Variant &p_value, const String &p_column, String &r_text);

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<CSVWriter> open(const String &p_path, const Ref<CSVOptions> &p_options = Ref<CSVOptions>());
	// C++ only: the writer of the request itself.
	static Ref<CSVWriter> open_for_request(const String &p_path, const Ref<CSVOptions> &p_options);
	// C++ only: writes into memory; get_text() holds the file after close().
	static Ref<CSVWriter> open_text(const Ref<CSVOptions> &p_options = Ref<CSVOptions>(), const PackedStringArray &p_columns = PackedStringArray());

	// The text of a simple value as one cell; false for a Dictionary, an Object or a list that holds one.
	static bool value_to_text(const Variant &p_value, String &r_text);

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();
	bool is_open() const { return opened; }
	String get_text() const { return buffer; }
	Ref<DataResult> get_result() const;

	~CSVWriter();
};
