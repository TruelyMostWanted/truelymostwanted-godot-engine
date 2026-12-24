/**************************************************************************/
/*  json_writer.h                                                         */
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

#include "json_options.h"
#include "json_reader.h"

#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"

// Writes a JSON file record by record through a 64 KiB buffer (#840). The file is written as `<path>.tmp` and renamed on
// close(); a writer destroyed without close(), or after an error, deletes the temp file and leaves the old file alone. With
// `options.name` the other top entries of an existing file are copied through the buffer in order.
class JSONWriter : public RefCounted, private JSONByteSink {
	GDCLASS(JSONWriter, RefCounted);

	static constexpr int BUFFER_SIZE = 65536;
	static constexpr int MAX_DEPTH = 512;

	enum State {
		STATE_EMPTY, // Nothing of the value written yet.
		STATE_LIST, // Records are written into the list.
		STATE_DOCUMENT, // One value was written.
	};

	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.
	String path;
	String temp_path;
	Ref<JSONOptions> options;
	String indent;
	String entry_name;
	bool compact = false;
	bool text_mode = false;
	bool opened = false;
	LocalVector<uint8_t> buffer;
	State state = STATE_EMPTY;
	int64_t count = 0;
	// The old file of a named write: its entries after the replaced one are copied on close().
	Ref<JSONReader> source;
	bool first_entry = true;
	Error error = OK;
	String error_message;

	virtual void put(const uint8_t *p_bytes, int p_count) override;
	void _put(const String &p_ascii);
	void _put_char(char p_char);
	void _put_string(const String &p_text);
	void _put_newline(int p_depth);
	void _put_entry_prefix(const String &p_key);
	void _flush();
	bool _fail(Error p_error, const String &p_message);
	void _abort();
	Error _open(const String &p_path, const Ref<JSONOptions> &p_options, bool p_text);
	bool _write_value(const Variant &p_value, int p_depth);
	static bool _is_simple(const Variant &p_value);
	int _base_depth() const { return entry_name.is_empty() ? 0 : 1; }
	Error _finish();

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<JSONWriter> open(const String &p_path, const Ref<JSONOptions> &p_options = Ref<JSONOptions>());
	// C++: the writer of the request itself.
	static Ref<JSONWriter> open_for_request(const String &p_path, const Ref<JSONOptions> &p_options);
	// C++ (text calls): the same printer into a String.
	static Ref<JSONWriter> open_text(const Ref<JSONOptions> &p_options = Ref<JSONOptions>());

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	// C++: one value instead of a list of records (an Object already mapped to a Dictionary, or any plain value).
	Error write_document(const Variant &p_value);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();
	// C++: the text of an open_text() writer, after close().
	String get_text() const;
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }

	~JSONWriter() override;
};
