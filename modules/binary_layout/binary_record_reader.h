/**************************************************************************/
/*  binary_record_reader.h                                                */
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

#include "binary_layout.h"
#include "binary_record_codec.h"

#include "core/io/data_result.h"
#include "core/io/file_access.h"
#include "core/object/ref_counted.h"

// Reads a binary layout file record by record (#859, model #858): one chunk of 64 KiB (or one record, in field order (#2216)
// one block, if larger) in memory. The count is the file size divided by the record size; `seek_record()` is one seek of the
// file. A record is a flat Dictionary of the fields in layout order. `read_field_values()` reads one field alone (#2217) and has
// its own buffer. Not thread safe: one reader belongs to one thread at a time.
class BinaryRecordReader : public RefCounted {
	GDCLASS(BinaryRecordReader, RefCounted);

public:
	static constexpr int64_t CHUNK_SIZE = 64 * 1024;

private:
	String path; // Empty for open_bytes().
	Ref<FileAccess> file;
	PackedByteArray backing;
	BinaryRecordPlan plan;
	TightLocalVector<uint8_t> chunk;
	int64_t chunk_first = 0;
	int64_t chunk_count = 0;
	int64_t record_count = 0;
	int64_t record_index = 0;
	bool opened = false;
	Error error = OK;
	String message;
	int error_line = 0;
	int error_column = 0;

	void _fail(Error p_error, const String &p_message, int64_t p_record, int p_column);
	void _start(const Ref<FileAccess> &p_file, const Ref<BinaryLayout> &p_layout);
	bool _fill(int64_t p_record);
	String _get_message_prefix() const;
	template <typename T>
	Variant _read_values(const BinaryLayout::Field &p_field, int64_t p_first, int64_t p_count);
	static Ref<BinaryRecordReader> _open_bind(const String &p_path, const Ref<BinaryLayout> &p_layout);

protected:
	static void _bind_methods();

public:
	static Ref<BinaryRecordReader> open(const String &p_path, const Ref<BinaryLayout> &p_layout);
	// C++ only: the same reader over bytes.
	static Ref<BinaryRecordReader> open_bytes(const PackedByteArray &p_bytes, const Ref<BinaryLayout> &p_layout);

	bool is_open() const { return opened; }
	int64_t get_record_count() const { return record_count; }
	Error seek_record(int64_t p_index);
	int64_t get_record_index() const { return record_index; }
	Variant read_record();
	Array read_records(int p_count);
	Variant read_field_values(const String &p_field, int64_t p_first = 0, int64_t p_count = -1);
	bool is_eof() const;
	Ref<DataResult> get_result() const;
	void close();

	~BinaryRecordReader() { close(); }
};
