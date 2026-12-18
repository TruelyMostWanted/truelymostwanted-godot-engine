/**************************************************************************/
/*  string_column.h                                                       */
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

#include "core/io/file_access.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"

// A column of texts stored as one UTF-8 buffer plus `uint32` offsets (#530): one allocation for the bytes of all
// rows instead of one UTF-32 String per row. Used by DataTable (String and StringName columns) and
// LocalizationCatalog (keys and locale columns). Not thread-safe; not bound.
//
// Compact layout: row `r` is bytes[offsets[r], offsets[r + 1]), the layout of a `.lcat` file. A change that does
// not fit in place (a longer text in the middle, removed rows) switches to `ends` (end per row) and appends the
// text; the unused bytes are dropped by compact(), which runs by itself once they are more than half of the buffer.
class StringColumn {
	LocalVector<uint32_t> offsets = { 0 }; // Start per row, plus the end of the last row while compact.
	LocalVector<uint32_t> ends; // End per row; empty while compact.
	LocalVector<char> bytes;
	uint32_t waste = 0; // Bytes no row points to.

	_FORCE_INLINE_ uint32_t _end(uint32_t p_row) const { return ends.is_empty() ? offsets[p_row + 1] : ends[p_row]; }
	void _make_loose();
	bool _append_bytes(const char *p_utf8, uint32_t p_length);
	void _add_waste(uint32_t p_bytes);

public:
	_FORCE_INLINE_ uint32_t size() const { return offsets.size() - 1; }
	_FORCE_INLINE_ bool is_empty() const { return offsets.size() == 1; }
	_FORCE_INLINE_ uint32_t get_length(uint32_t p_row) const { return _end(p_row) - offsets[p_row]; }
	// The UTF-8 bytes of a row (not null-terminated), valid until the next change.
	_FORCE_INLINE_ const char *get_ptr(uint32_t p_row) const { return bytes.ptr() + offsets[p_row]; }
	String get(uint32_t p_row) const;
	bool equals(uint32_t p_row, const char *p_utf8, uint32_t p_length) const;

	// `p_utf8` may point into this column (it is copied first).
	void set(uint32_t p_row, const char *p_utf8, uint32_t p_length);
	void set(uint32_t p_row, const String &p_text);
	// False (nothing added) if the column would exceed 4 GiB.
	bool append(const char *p_utf8, uint32_t p_length);
	bool append(const String &p_text);
	// The rows of another column at the end.
	void append_rows(const StringColumn &p_rows);
	// Empty rows.
	void insert_rows(uint32_t p_at, uint32_t p_count);
	void remove_rows(uint32_t p_at, uint32_t p_count);
	// Adds or removes rows at the end.
	void resize(uint32_t p_rows);
	void clear();
	// Drops the unused bytes and the per-row ends: the compact layout, with no spare capacity.
	void compact();
	// Makes room for `p_bytes` more bytes without further reallocation.
	void reserve_bytes(uint32_t p_bytes);
	// True if compact() would free the per-row ends, unused bytes or more than 1/8 spare capacity.
	bool needs_compaction() const { return !ends.is_empty() || bytes.get_capacity() > bytes.size() + bytes.size() / 8; }

	bool is_compact() const { return ends.is_empty(); }
	uint32_t get_byte_count() const { return bytes.size(); }
	uint32_t get_waste() const { return waste; }
	// Heap bytes held (capacity of the buffers).
	uint64_t get_memory_usage() const;

	// Writes the compact layout (size() + 1 `uint32` offsets, then the bytes) without changing the column.
	void write_to(const Ref<FileAccess> &p_file) const;
	// Takes a compact layout; false (and an empty column) if the offsets are not ascending from 0 to the byte count.
	bool set_compact_data(LocalVector<uint32_t> &&p_offsets, LocalVector<char> &&p_bytes);
};
