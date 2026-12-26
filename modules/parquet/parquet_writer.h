/**************************************************************************/
/*  parquet_writer.h                                                      */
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

#include "parquet_encoding.h"
#include "parquet_format.h"
#include "parquet_options.h"

#include "core/io/data_result.h"
#include "core/io/file_access.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// Writes flat records as a Parquet file (#2221). Collects one group of records, packs it and writes it to `<path>.tmp`;
// close() renames the file. A writer freed without close() or after an error deletes the temp file and leaves the old file as it
// was. The first error is printed. One thread at a time.
class ParquetWriter : public RefCounted {
	GDCLASS(ParquetWriter, RefCounted);

	struct Column {
		StringName name;
		// The records of the current group. The type is NIL, and nothing is stored, until the first value is there.
		ParquetColumnValues values;
		// The type came from the layout or was written already.
		bool is_fixed = false;
		// An enum of the layout; its hint is NONE for every other column.
		PropertyInfo enum_info;
		// What the values that came so far are stored as.
		HashMap<Variant, Variant, HashMapHasherDefault, StringLikeVariantComparator> enum_values;
	};

	String path;
	String temp_path;
	Ref<FileAccess> file;
	// File mode: the bytes not written yet. Memory mode: the whole file.
	LocalVector<uint8_t> buffer;
	int64_t flushed_size = 0;
	bool memory_mode = false;
	bool silent = false;
	bool opened = false;
	bool has_end = false; // prepare_close() is done: only the rename is missing.
	bool has_layout = false;
	DataMapperOptions::EnumStyle enum_form = DataMapperOptions::ENUM_FORM_NAME;
	uint32_t records_per_group = 0;
	ParquetOptions::CompressionKind compression = ParquetOptions::COMPRESSION_ZSTD;

	LocalVector<Column> columns;
	HashMap<String, uint32_t> column_indices;
	// The columns of the layout that hold an object: only its inner values are columns.
	HashSet<String> object_names;
	LocalVector<Variant> record_values; // The record being written, one slot per column.
	uint32_t group_size = 0; // The records of the current group.
	int64_t record_count = 0;
	ParquetFooter footer;

	Error error = OK;
	String message;
	String error_column;
	int64_t unknown_count = 0;
	int64_t unknown_first_record = 0;
	String unknown_first_name;

	static Ref<ParquetWriter> _open(const String &p_path, const Ref<ParquetOptions> &p_options, bool p_memory_mode, bool p_silent);
	static bool _to_plain(const Variant &p_value, Variant &r_plain, String &r_reason);

	Error _fail(Error p_error, const String &p_message, const String &p_column = String());
	void _discard();
	Error _add_layout(const Ref<DataLayout> &p_layout);
	Error _add_column(const String &p_name, Variant::Type p_type, bool p_is_fixed);
	Error _convert_enum(Column &r_column, Variant &r_value);
	Error _append_value(Column &r_column, const Variant &p_value, const Dictionary &p_record);
	Error _flush();
	Error _write_group();
	Error _write_end();

protected:
	static void _bind_methods();

public:
	static Ref<ParquetWriter> open(const String &p_path, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	// C++ only: these two print no error. open_bytes() writes into memory; get_bytes() holds the file after close().
	static Ref<ParquetWriter> open_silent(const String &p_path, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<ParquetWriter> open_bytes(const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());

	Error write_record(const Dictionary &p_record);
	Error write_records(const Array &p_records);
	// C++ only: everything of close() that takes time, on any thread. The old file is still there until close(). Nothing can be
	// written afterwards.
	Error prepare_close();
	Error close();
	bool is_open() const { return opened; }
	PackedByteArray get_bytes() const;
	Ref<DataResult> get_result() const;

	~ParquetWriter();
};
