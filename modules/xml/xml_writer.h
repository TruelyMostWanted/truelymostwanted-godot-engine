/**************************************************************************/
/*  xml_writer.h                                                          */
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

#include "xml_options.h"
#include "xml_text.h"

#include "core/io/file_access.h"
#include "core/object/ref_counted.h"

// Writes records as `record` elements below one top element (#850). The file is written to `<path>.tmp` and renamed on close();
// a writer freed without close() or after an error leaves the old file as it was. There is one top element, so a write replaces
// the whole file. One 64 KiB buffer in memory.
class XMLWriter : public RefCounted {
	GDCLASS(XMLWriter, RefCounted);

	Ref<XMLOptions> options;
	String path;
	String temp_path;
	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.
	bool text_mode = false;
	bool closed = false;
	bool top_open = false;
	bool document_written = false;
	String top_name;
	XMLText::Emitter emitter;
	Error error = OK;
	String error_message;
	String error_variable;
	int record_count = 0;

	void _begin(const Ref<XMLOptions> &p_options);
	Error _fail(Error p_error, const String &p_message = String(), const String &p_variable = String());
	Error _flush(bool p_force);
	Error _check_emitter();
	bool _to_record(const Variant &p_value, Variant &r_record);

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<XMLWriter> open(const String &p_path, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	// C++: the writer of the request itself.
	static Ref<XMLWriter> open_for_request(const String &p_path, const Ref<XMLOptions> &p_options);

	// C++: writes into memory; get_text() after close().
	static Ref<XMLWriter> open_text(const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	String get_text() const { return emitter.text; }
	// C++: why a call failed, and the variable it names.
	String get_error_message() const { return error_message; }
	String get_error_variable() const { return error_variable; }

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	// C++: the top element is the value itself (its attributes and children), without a list.
	Error write_document(const Variant &p_value);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();

	~XMLWriter();
};
