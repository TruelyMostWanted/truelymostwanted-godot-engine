/**************************************************************************/
/*  toon_writer.h                                                         */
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

#include "toon_options.h"
#include "toon_printer.h"

#include "core/io/data_result.h"
#include "core/io/file_access.h"
#include "core/object/ref_counted.h"

// Collects records and writes them as one list (#3191). The number of rows and the fields stand in front of the rows, so nothing
// is written before the end: then the text goes to `<path>.tmp`, which replaces the file in the last step. After an error, or
// without close(), the old file is as it was. With `options.name` the other entries of the old file are copied as they are, with
// their comments, and only the entry of that name is replaced or appended.
class TOONWriter : public RefCounted {
	GDCLASS(TOONWriter, RefCounted);

	static constexpr int CHUNK_SIZE = 64 * 1024;

	enum State {
		STATE_COLLECTING,
		STATE_WRITING,
		STATE_CLOSED,
	};

	Ref<TOONOptions> options;
	String path; // Empty: into memory.
	String name;
	State state = STATE_COLLECTING;

	Array records;
	bool is_list = true; // False: `records` holds the one value of set_value().
	TOONPrinter::ListShape shape;
	TOONPrinter::Report report;

	TOONPrinter::Printer printer;
	int next_record = 0;
	String old_end; // The old file behind the replaced entry.
	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.

	Error error = OK;
	String error_message;
	String error_variable;
	bool error_printed = false;

	Error _fail(Error p_error, const String &p_message, const String &p_variable = String());
	Error _print_error();
	bool _check(const Variant &p_value, const String &p_where, int p_level);
	bool _read_old_file();
	bool _begin();
	void _flush(bool p_force);
	String _get_temp_path() const { return path + ".tmp"; }

protected:
	static void _bind_methods();

public:
	static Ref<TOONWriter> open(const String &p_path, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	Error close();

	// C++, for the calls of TOONSerializer. They print nothing and take plain values.

	// The plain values of objects. What is nested too deep is refused before the mapper, which has no limit.
	static Ref<DataResult> to_plain(const Variant &p_value, const Ref<TOONOptions> &p_options, bool &r_needs_copy);
	// Without the look for a background save of the same file: it is that save.
	static Ref<TOONWriter> open_for_request(const String &p_path, const Ref<TOONOptions> &p_options);
	static Ref<TOONWriter> open_text(const Ref<TOONOptions> &p_options);
	Error add_record(const Variant &p_plain);
	Error set_value(const Variant &p_plain); // Instead of records.
	// One step of the writing: the next record. `r_done` counts them, `r_last` is true after the last one.
	Error write_next(int64_t &r_done, bool &r_last);
	// Writes what is left. `<path>.tmp` is complete then, the caller replaces the file.
	Error close_temp();
	Error finish(); // close() without printing.
	String get_text() const { return printer.text; } // Of open_text(), after finish().
	Error get_error() const { return error; }
	// The error, or `p_value` with what was lost: the numbers that became null.
	Ref<DataResult> get_result(const Variant &p_value = Variant()) const;
	// One line for a call without `try_`: the first lost number and how many more.
	void print_lost(const String &p_class) const;

	~TOONWriter();
};
