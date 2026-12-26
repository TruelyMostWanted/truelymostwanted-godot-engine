/**************************************************************************/
/*  yaml_reader.h                                                         */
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

#include "yaml_options.h"

#include "core/io/data_result.h"
#include "core/object/ref_counted.h"
#include "core/variant/dictionary.h"

// Reads a YAML file record by record (#853). A record is an element of the top sequence, or of the sequence under
// `options.name`; a top mapping without `name` is one record. The first document is read; `read_documents()` gives all of
// them. The file is parsed once when it is opened and the records are handed out one by one.
class YAMLReader : public RefCounted {
	GDCLASS(YAMLReader, RefCounted);

public:
	static constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;

private:
	enum Mode {
		MODE_NONE,
		MODE_LIST, // The records are the elements of a sequence.
		MODE_VALUE, // One value (a top mapping or the value of a named entry) is the only record.
	};

	Ref<YAMLOptions> options;
	String path;
	Mode mode = MODE_NONE;
	bool opened = false;
	bool eof = false;
	bool value_pending = false;
	bool consumed = false;
	bool documents_read = false;
	bool more_documents = false;
	bool more_warned = false;
	int record_index = 0;
	int64_t byte_size = 0;
	Array documents;
	Array records;
	Variant single;
	int value_line = 0;
	PackedInt32Array record_lines;

	Error error = OK;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	String error_variable;
	PackedStringArray warnings;

	bool _fail(Error p_error, const String &p_message);
	void _finish();
	bool _select(const Variant &p_document);
	Error _open(const String &p_path, const String *p_text, const Ref<YAMLOptions> &p_options);

protected:
	static void _bind_methods();

public:
	static Ref<YAMLReader> open(const String &p_path, const Ref<YAMLOptions> &p_options = Ref<YAMLOptions>());
	// C++ (text calls): the same reader over a String.
	static Ref<YAMLReader> open_text(const String &p_text, const Ref<YAMLOptions> &p_options = Ref<YAMLOptions>());

	bool is_open() const { return opened; }
	Variant read_record();
	Array read_records(int p_count);
	Array read_documents();
	bool is_eof() const { return eof; }
	int get_line() const { return error_line; }
	Ref<DataResult> get_result() const;
	void close();

	// C++: the records are the elements of a sequence (not one value); their number and the next index (request progress).
	bool is_list() const { return mode == MODE_LIST; }
	int get_record_count() const { return records.size(); }
	int get_record_index() const { return record_index; }
	// C++, for errors: the first line of an element of the records (of a key when the one value is a mapping), and of the
	// whole value. An element without a line of its own, as in an alias, has the line of the value.
	int get_record_line(int p_record) const { return p_record >= 0 && p_record < record_lines.size() ? record_lines[p_record] : value_line; }
	int get_value_line() const { return value_line; }
	// C++: the whole rest as plain values: the records as an Array, or the one value. False on an error.
	bool read_document(Variant &r_value);
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }
	PackedStringArray get_warnings() const { return warnings; }

	~YAMLReader() override { close(); }
};
