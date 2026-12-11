/**************************************************************************/
/*  toml_records.h                                                        */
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

#include "core/io/record_reader.h"
#include "core/io/record_writer.h"

// A TOML table: `[[Items]]` tables, or `[Items.<key>]` tables keyed by the column Key, with their sub-tables. Each record
// is cut out at its header line and parsed with TOML. Other shapes (inline arrays, keys at the root, several tables) are
// read whole once.
class TOMLRecordReader : public RecordReader {
	GDCLASS(TOMLRecordReader, RecordReader);

	// The key of the record being read (keyed tables).
	String record_key;
	// Inside a multi-line string ("""/''') while scanning lines.
	int multiline = 0;
	// The text of the record being read (kept for the next one).
	LocalVector<uint8_t> slice_bytes;

	// The parts of a header line (`[[T]]`, `[T.key]`) as Strings; false if the line is no header (or inside a multi-line string).
	bool _header(const char *p_begin, const char *p_end, bool &r_array, Vector<String> &r_parts);
	// The same without Strings: the first two parts as bytes in the line (HEADER_SLOW: a non-ASCII line, _header() reads it).
	struct HeaderParts {
		const char *begin[2] = { nullptr, nullptr };
		const char *end[2] = { nullptr, nullptr };
		int count = 0;
		bool array = false;
	};
	enum HeaderKind {
		HEADER_NONE,
		HEADER_YES,
		HEADER_SLOW
	};
	HeaderKind _scan_header(const char *p_begin, const char *p_end, HeaderParts &r_parts) const;
	void _track_multiline(const char *p_begin, const char *p_end);
	bool _is_record_start(const char *p_begin, const char *p_end, String *r_key);
	Error _read_whole(const String &p_reason);
	bool _read_flat(const LocalVector<uint8_t> &p_slice);
	// One `key = value` line (trimmed) of a flat record, or its `[[T]]` header (`r_header` false until then); false if not flat.
	bool _flat_line(const char *p_begin, const char *p_end, bool &r_header);
	// The record at the window in the window's memory (plain values only). False: the generic code reads it.
	bool _read_record_view();

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override;
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<TOMLRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	static Ref<TOMLRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
};

// Writes `[[Items]]` tables (or `[Items.<key>]` with a key column), each emitted by TOML the same way as the whole
// document. TOML has no null: null cells are left out.
class TOMLRecordWriter : public RecordWriter {
	GDCLASS(TOMLRecordWriter, RecordWriter);

	Error _emit(const Variant &p_records, String &r_text);

protected:
	static void _bind_methods();
	virtual Error _write_record() override;
	virtual Error _write_end() override;
	virtual Error _write_comment(const String &p_text) override;

public:
	static Ref<TOMLRecordWriter> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	static Ref<TOMLRecordWriter> open_buffer(const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	virtual ~TOMLRecordWriter() override { close(); }
};
