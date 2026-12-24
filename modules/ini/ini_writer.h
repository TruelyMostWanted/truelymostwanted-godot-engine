/**************************************************************************/
/*  ini_writer.h                                                          */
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

#include "ini_options.h"

#include "core/io/file_access.h"
#include "core/io/ini_text.h"
#include "core/object/ref_counted.h"

// Writes records as INI sections (#847): `[0]`, `[0/reward]`, `[0/objectives/0]` or `[<name>/0]`. The file is written to
// `<path>.tmp` and renamed on close(); a writer freed without close() or after an error leaves the old file as it was. With
// `options.name`, the other sections of the old file are copied through in order, the block of that name is replaced.
// One 64 KiB buffer in memory.
class INIWriter : public RefCounted {
	GDCLASS(INIWriter, RefCounted);

	Ref<INIOptions> options;
	String path;
	String temp_path;
	Ref<FileAccess> file;
	uint64_t written = 0; // Bytes stored in the file.
	bool text_mode = false;
	bool closed = false;
	INIText::Emitter emitter;
	String label_prefix;
	LocalVector<String> name_path;
	int record_index = 0;
	Error error = OK;

	// The old file of a named write.
	INIText::LineSource old_file;
	bool has_old = false;
	bool in_block = false;
	bool block_seen = false;
	bool separator_pending = false;

	void _begin(const Ref<INIOptions> &p_options);
	Error _fail(Error p_error);
	Error _flush(bool p_force);
	void _copy(bool p_stop_at_block);
	bool _in_name(const String &p_head) const;
	Error _prepare();
	bool _to_record(const Variant &p_value, Dictionary &r_record);

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<INIWriter> open(const String &p_path, const Ref<INIOptions> &p_options = Ref<INIOptions>());
	// C++: the writer of the request itself.
	static Ref<INIWriter> open_for_request(const String &p_path, const Ref<INIOptions> &p_options);

	// C++: writes into memory; get_text() after close().
	static Ref<INIWriter> open_text(const Ref<INIOptions> &p_options = Ref<INIOptions>());
	String get_text() const { return emitter.text; }

	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	// C++: one record as the keys of the file, without a section (a typed Dictionary writes one section per key).
	Error write_document(const Variant &p_value);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();

	~INIWriter();
};
