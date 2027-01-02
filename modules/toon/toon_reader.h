/**************************************************************************/
/*  toon_reader.h                                                         */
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

#include "core/io/data_result.h"
#include "core/object/ref_counted.h"
#include "core/variant/array.h"

// Reads a TOON file record by record (#3191). The records are the elements of the list at the top, of the only entry when that is
// a list of records, or of the entry `options.name`; anything else is one record. The file is parsed as a whole when it is opened,
// so a broken one gives no record. Prints nothing, the error and the warnings stand in `get_result()`.
class TOONReader : public RefCounted {
	GDCLASS(TOONReader, RefCounted);

	Variant value; // The whole file, or the entry `options.name`.
	bool has_only_list = false; // `value` is the whole file, and its only entry is a list.
	Array records;
	int next_record = 0;
	bool opened = false;
	int value_line = 0;
	PackedInt32Array record_lines;

	Error error = OK;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	PackedStringArray warnings;
	int warning_count = 0;

	void _fail(Error p_error, const String &p_message, int p_line = 0, int p_column = 0);
	void _load(const String &p_text, const Ref<TOONOptions> &p_options);

protected:
	static void _bind_methods();

public:
	static Ref<TOONReader> open(const String &p_path, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	// C++ (text calls): the same reader over a String.
	static Ref<TOONReader> open_text(const String &p_text, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());

	bool is_open() const { return opened; }
	Variant read_record();
	Array read_records(int p_count);
	bool is_eof() const { return next_record >= records.size(); }
	int get_line() const { return error_line; }
	Ref<DataResult> get_result() const;
	void close();

	// C++: everything at once, without reading records. `p_as_list`: the caller wants a list, so a list that is the only entry of
	// the file comes without its name.
	Variant get_value(bool p_as_list) const;
	// C++, for errors, also after close(): the first line of an element or a key of that value, and of the whole value. An element
	// without a line of its own (`[3]: 1,2,3`) has the line of the value.
	int get_record_line(int p_record, bool p_as_list) const;
	int get_value_line() const { return value_line; }
	Error get_error() const { return error; }
	// C++: each of them says that data changed while reading; the list ends after 100, the count has all.
	PackedStringArray get_warnings() const { return warnings; }
	int get_warning_count() const { return warning_count; }
};
