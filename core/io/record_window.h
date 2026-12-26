/**************************************************************************/
/*  record_window.h                                                       */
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
#include "core/templates/safe_refcount.h"

// A file (or a buffer through FileAccessMemory) read in chunks of CHUNK_SIZE bytes, with the 1-based line of the next
// byte. Shared by the record readers: memory is one chunk, not the file.
class RecordWindow {
	String released_path; // Of a file closed by release_file(): the next read opens it again.

	int _fill();
	void _open_again();

public:
	static constexpr int CHUNK_SIZE = 65536;
	// Open record files (readers and writers): every one must be closed again (checked by the unit tests).
	static inline SafeNumeric<int> live_count{ 0 };

	Ref<FileAccess> file;
	LocalVector<uint8_t> chunk;
	int64_t chunk_start = 0;
	int chunk_length = 0;
	int chunk_position = 0;
	int line = 1;
	int bom_size = 0;

	bool is_open() const { return file.is_valid() || !released_path.is_empty(); }
	int64_t get_position() const { return chunk_start + chunk_position; }
	// Starts at the beginning of the file, after a UTF-8 byte order mark.
	void open(const Ref<FileAccess> &p_file);
	void close();
	// Closes the file between two reads, the place stays: others can replace or delete the file `p_path` then.
	void release_file(const String &p_path);
	void jump(int64_t p_position, int p_line);
	// Back to a position read before: inside the chunk without reading the file again.
	void rewind(int64_t p_position, int p_line);
	void rewind_to_start() { jump(bom_size, 1); }

	_FORCE_INLINE_ int peek() {
		return chunk_position < chunk_length ? chunk[chunk_position] : _fill();
	}
	_FORCE_INLINE_ int next() {
		const int c = peek();
		if (c >= 0) {
			chunk_position++;
			if (c == '\n') {
				line++;
			}
		}
		return c;
	}
	// The next line without its "\n" or "\r\n"; false at the end of the file. Longer than `p_max` bytes: false with
	// `r_too_long` set.
	bool read_line(LocalVector<uint8_t> &r_line, int64_t p_max, bool &r_too_long);
	// The bytes from the position on in one piece of memory: `r_available` of them, at least `p_min` unless the file ends
	// (then fewer). Reads on and moves the rest of the chunk to the front when needed; the pointer is valid until the
	// next call on the window. Scanners work on it, then call advance() with what they used.
	const char *view(int p_min, int &r_available);
	// Moves over `p_count` bytes of the last view(), counting lines.
	void advance(int p_count);
	// The size to ask view() for next when `p_available` bytes did not hold one whole record: twice as many, at most half of
	// INT32_MAX (computed in 64 bit). False when the record cannot grow any more (more than `p_max` bytes, or the largest
	// window is reached): the caller gives up.
	static bool grow_want(int p_available, int64_t p_max, int &r_want) {
		constexpr int64_t LIMIT = INT32_MAX / 2;
		if (int64_t(p_available) > p_max || int64_t(p_available) >= LIMIT) {
			return false;
		}
		r_want = int(MIN(int64_t(p_available) * 2, LIMIT));
		return true;
	}

	RecordWindow() = default;
	RecordWindow(const RecordWindow &) = delete;
	RecordWindow &operator=(const RecordWindow &) = delete;
	~RecordWindow() { close(); }
};

// The file of a row cursor that closes it between two reads (DataTableRowCursor::release_file()): tells whether it is another
// one now.
class RecordFileStamp {
	uint64_t time = 0;
	int64_t size = 0;
	bool released = false;
	bool changed = false;

	bool _differs(const String &p_path) const {
		return !FileAccess::exists(p_path) || FileAccess::get_modified_time(p_path) != time || FileAccess::get_size(p_path) != size;
	}

public:
	void take(const String &p_path) {
		time = FileAccess::get_modified_time(p_path);
		size = FileAccess::get_size(p_path);
		released = false;
		changed = false;
	}
	void release() { released = true; }
	bool is_changed(const String &p_path) const { return changed || (released && _differs(p_path)); }
	// Before a read: false if the file changed, now and from here on.
	bool resume(const String &p_path) {
		changed = is_changed(p_path);
		released = false;
		return !changed;
	}
};
