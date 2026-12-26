/**************************************************************************/
/*  binary_record_writer.h                                                */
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

// Writes flat records as fixed-size records (#859, model #858). Writes `<path>.tmp` and renames it on close(); a writer freed
// without close() or after an error deletes the temp file and leaves the old file as it was. One 64 KiB buffer and one
// record in memory, in field order (#2216) also one block. One thread at a time.
// A writer from `open_existing()` (#2217) has no temp file: `overwrite_value()` writes the bytes of one value at their place.
class BinaryRecordWriter : public RefCounted {
	GDCLASS(BinaryRecordWriter, RefCounted);

	static constexpr int BUFFER_SIZE = 65536;

	BinaryRecordPlan plan;
	String path;
	String temp_path;
	Ref<FileAccess> file;
	// File mode: the bytes not written yet. Memory mode: the whole file.
	LocalVector<uint8_t> pending;
	LocalVector<uint8_t> record_bytes;
	// Field order: the records of the block that is not full yet, one after the other.
	TightLocalVector<uint8_t> block;
	bool memory_mode = false;
	bool overwrite_mode = false; // From open_existing(), also after it failed.
	bool opened = false;
	int64_t record_count = 0; // Written so far; with open_existing() the records of the file.
	uint64_t written = 0; // Bytes stored in the file.
	Error error = OK;
	String message;
	// Only open_existing(): `error` is the last error there, close() returns one of these.
	Error existing_error = OK;
	Error disk_error = OK;
	LocalVector<int64_t> missing_count;
	LocalVector<int64_t> missing_first;
	int64_t unknown_count = 0;
	int64_t unknown_first_record = 0;
	String unknown_first_key;

	void _fail(Error p_error, const String &p_message);
	void _flush();
	void _write_block();
	void _discard();
	Error _begin(const Ref<BinaryLayout> &p_layout);
	Error _open_existing(const Ref<BinaryLayout> &p_layout);
	Error _refuse_value(Error p_error, const String &p_message);

protected:
	static void _bind_methods();

public:
	// `ERR_BUSY` while a request writes the same file: both would use the same temporary file.
	static Ref<BinaryRecordWriter> open(const String &p_path, const Ref<BinaryLayout> &p_layout);
	// C++: the writer of the request itself.
	static Ref<BinaryRecordWriter> open_for_request(const String &p_path, const Ref<BinaryLayout> &p_layout);
	// C++ only: writes into memory; get_bytes() holds the file.
	static Ref<BinaryRecordWriter> open_bytes(const Ref<BinaryLayout> &p_layout);

	static Ref<BinaryRecordWriter> open_existing(const String &p_path, const Ref<BinaryLayout> &p_layout);
	// C++ only: a background save marks each file it writes, from any thread; open_existing() refuses it with ERR_BUSY.
	static void begin_background_save(const String &p_path);
	static void end_background_save(const String &p_path);

	Error overwrite_value(int64_t p_index, const String &p_field, const Variant &p_value);
	Error write_record(const Variant &p_record);
	Error write_records(const Array &p_records);
	Error close();
	// C++: close() without the last step: `<path>.tmp` is complete, the caller replaces the file (`FileAccess::replace_with_temp()`).
	Error close_temp();
	bool is_open() const { return opened; }
	PackedByteArray get_bytes() const;
	Ref<DataResult> get_result() const;

	~BinaryRecordWriter();
};
