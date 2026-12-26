/**************************************************************************/
/*  toml_reader.h                                                         */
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

#include "toml_options.h"

#include "core/io/data_result.h"
#include "core/object/ref_counted.h"
#include "core/variant/array.h"

// Reads a TOML file record by record (#856). A record is a `[[name]]` table with its sub-tables, or the whole top table, or the
// table `[name]`. The file is parsed as a whole (TOML 1.0); a file over 256 MiB is refused. Dates and times are text in the form of
// the file, `#` comments are dropped.
class TOMLReader : public RefCounted {
	GDCLASS(TOMLReader, RefCounted);

	Ref<TOMLOptions> options;
	Array records;
	int next_record = 0;
	bool opened = false;
	bool eof = true;
	bool single = false;
	int line_count = 0;
	int value_line = 0;
	PackedInt32Array record_lines;
	Error error = OK;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	PackedStringArray warnings;

	void _fail(Error p_error, const String &p_message, int p_line = 0, int p_column = 0);
	void _load(const String &p_text, const Ref<TOMLOptions> &p_options);

protected:
	static void _bind_methods();

public:
	static Ref<TOMLReader> open(const String &p_path, const Ref<TOMLOptions> &p_options = Ref<TOMLOptions>());

	// C++: reads a text instead of a file (text calls).
	static Ref<TOMLReader> open_text(const String &p_text, const Ref<TOMLOptions> &p_options = Ref<TOMLOptions>());

	bool is_open() const { return opened; }
	Variant read_record();
	Array read_records(int p_count);
	bool is_eof() const { return eof; }
	int get_line() const { return error_line > 0 ? error_line : line_count; }
	Ref<DataResult> get_result() const;
	void close();

	// C++: the file is one record that is not an element of a list (the top table, or the table of `options.name`).
	bool is_single() const { return single; }
	// C++, for errors: the first line of the value that holds the records, and of each of them (of a key when the one record
	// is a table).
	int get_value_line() const { return value_line; }
	PackedInt32Array get_record_lines() const { return record_lines; }

	~TOMLReader();
};
