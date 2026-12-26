/**************************************************************************/
/*  yaml_writer.h                                                         */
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

#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"

// Writes a YAML file record by record through a 64 KiB buffer (#853). The records are a block sequence at the top of the
// file or, with `options.name`, under that name. The file is written as `<path>.tmp` and renamed on close(); a writer
// destroyed without close(), or after an error, deletes the temp file and leaves the old file alone. With `options.name`
// the other top entries of an existing file are copied line by line with their comments, and the entry of that name is
// replaced in place or appended.
class YAMLWriter : public RefCounted {
	GDCLASS(YAMLWriter, RefCounted);

	static constexpr int BUFFER_SIZE = 65536;

	enum State {
		STATE_EMPTY, // Nothing of the value written yet.
		STATE_LIST, // Records are written into the sequence.
		STATE_DOCUMENT, // One value was written.
	};

	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.
	String path;
	String temp_path;
	Ref<YAMLOptions> options;
	YAMLText::EmitOptions emit_options;
	String entry_name;
	String entry_key;
	bool text_mode = false;
	bool opened = false;
	LocalVector<uint8_t> buffer;
	State state = STATE_EMPTY;
	int64_t count = 0;
	// The lines of an old file after the replaced entry, written on close().
	String suffix;
	Error error = OK;
	String error_message;

	void _put(const String &p_text);
	void _flush();
	bool _fail(Error p_error, const String &p_message);
	void _abort();
	Error _open(const String &p_path, const Ref<YAMLOptions> &p_options, bool p_text);
	bool _read_old_file();
	bool _split_old_file(const String &p_old_text);
	void _begin_entry();
	Error _finish();

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<YAMLWriter> open(const String &p_path, const Ref<YAMLOptions> &p_options = Ref<YAMLOptions>());
	// C++: the writer of the request itself.
	static Ref<YAMLWriter> open_for_request(const String &p_path, const Ref<YAMLOptions> &p_options);
	// C++ (text calls): the same printer into a String.
	static Ref<YAMLWriter> open_text(const Ref<YAMLOptions> &p_options = Ref<YAMLOptions>());

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	// C++: one value instead of a sequence of records (an Object already mapped to a Dictionary, or any plain value).
	Error write_document(const Variant &p_value);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();
	// C++: the text of an open_text() writer, after close().
	String get_text() const;
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }

	~YAMLWriter() override;
};
