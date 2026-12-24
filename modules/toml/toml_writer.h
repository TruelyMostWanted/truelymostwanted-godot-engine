/**************************************************************************/
/*  toml_writer.h                                                         */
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
#include "toml_text.h"

#include "core/io/file_access.h"
#include "core/object/ref_counted.h"

// Writes records as TOML tables (#856): `[[name]]` for a list, `[name]` or the top keys for one record. The name is
// `options.name`, else the file name without its ending, else `records`. The file is written to `<path>.tmp` and renamed on
// close(); a writer freed without close() or after an error leaves the old file as it was. With `options.name`, the other
// entries of the old file are copied through in order and the entry of that name is replaced. A call without a name replaces
// the whole file. A list is written in one 64 KiB buffer that goes to the file in chunks; a named write keeps the new entry in memory.
class TOMLWriter : public RefCounted {
	GDCLASS(TOMLWriter, RefCounted);

	Ref<TOMLOptions> options;
	String path;
	String temp_path;
	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.
	bool text_mode = false;
	bool closed = false;
	TOMLText::Emitter emitter;
	String name;
	String key;
	bool name_set = false;
	int record_index = 0;
	bool document_written = false;
	Error error = OK;
	String error_message;
	String final_text;

	// The old file of a named write.
	bool has_old = false;
	String old_text;

	void _begin(const Ref<TOMLOptions> &p_options, const String &p_path);
	Error _fail(Error p_error, const String &p_message);
	Error _flush(bool p_force);
	bool _to_record(const Variant &p_value, Dictionary &r_record);
	String _compose();

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<TOMLWriter> open(const String &p_path, const Ref<TOMLOptions> &p_options = Ref<TOMLOptions>());
	// C++: the writer of the request itself.
	static Ref<TOMLWriter> open_for_request(const String &p_path, const Ref<TOMLOptions> &p_options);

	// C++: writes into memory; get_text() after close().
	static Ref<TOMLWriter> open_text(const Ref<TOMLOptions> &p_options = Ref<TOMLOptions>());
	String get_text() const { return final_text; }
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	// C++: one record alone: its values at the top of the file, or under `[name]` with a name.
	Error write_document(const Variant &p_value);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();

	~TOMLWriter();
};
