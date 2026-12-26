/**************************************************************************/
/*  record_window.cpp                                                     */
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

#include "record_window.h"

#include "core/io/file_access_memory.h"

int RecordWindow::_fill() {
	chunk_start += chunk_length;
	chunk_position = 0;
	chunk_length = 0;
	_open_again();
	if (file.is_null()) {
		return -1;
	}
	if (chunk.size() < (uint32_t)CHUNK_SIZE) {
		chunk.resize(CHUNK_SIZE);
	}
	// Never ask for more than is left: a memory file warns about a short read.
	const int64_t remaining = int64_t(file->get_length()) - int64_t(file->get_position());
	const int64_t want = MIN(int64_t(CHUNK_SIZE), remaining);
	if (want <= 0) {
		return -1;
	}
	chunk_length = (int)file->get_buffer(chunk.ptr(), want);
	return chunk_length > 0 ? chunk[0] : -1;
}

void RecordWindow::release_file(const String &p_path) {
	if (file.is_valid() && !p_path.is_empty()) {
		released_path = p_path;
		file.unref();
		live_count.decrement();
	}
}

void RecordWindow::_open_again() {
	if (file.is_valid() || released_path.is_empty()) {
		return;
	}
	file = FileAccess::open(released_path, FileAccess::READ);
	if (file.is_valid()) {
		released_path = String();
		live_count.increment();
		file->seek(chunk_start + chunk_length);
	}
}

void RecordWindow::open(const Ref<FileAccess> &p_file) {
	close();
	file = p_file;
	live_count.increment();
	bom_size = 0;
	jump(0, 1);
	if (peek() == 0xEF && chunk_length >= 3 && chunk[1] == 0xBB && chunk[2] == 0xBF) {
		bom_size = 3;
		chunk_position = 3;
	}
}

void RecordWindow::close() {
	if (file.is_valid()) {
		file.unref();
		live_count.decrement();
	}
	released_path = String();
	chunk.reset();
	chunk_start = 0;
	chunk_length = 0;
	chunk_position = 0;
}

void RecordWindow::jump(int64_t p_position, int p_line) {
	if (file.is_valid()) {
		file->seek(p_position);
	}
	chunk_start = p_position;
	chunk_length = 0;
	chunk_position = 0;
	line = p_line;
}

void RecordWindow::rewind(int64_t p_position, int p_line) {
	if (p_position >= chunk_start && p_position <= chunk_start + chunk_length) {
		chunk_position = int(p_position - chunk_start);
		line = p_line;
		return;
	}
	jump(p_position, p_line);
}

bool RecordWindow::read_line(LocalVector<uint8_t> &r_line, int64_t p_max, bool &r_too_long) {
	r_line.clear();
	r_too_long = false;
	if (peek() < 0) {
		return false;
	}
	while (true) {
		if (chunk_position >= chunk_length && _fill() < 0) {
			break;
		}
		const uint8_t *start = chunk.ptr() + chunk_position;
		const int available = chunk_length - chunk_position;
		const uint8_t *end = (const uint8_t *)memchr(start, '\n', available);
		const int take = end ? int(end - start) : available;
		if (int64_t(r_line.size()) + take > p_max) {
			r_too_long = true;
			return false;
		}
		const uint32_t old_size = r_line.size();
		r_line.resize(old_size + take);
		memcpy(r_line.ptr() + old_size, start, take);
		chunk_position += take;
		if (end) {
			chunk_position++;
			line++;
			break;
		}
	}
	if (!r_line.is_empty() && r_line[r_line.size() - 1] == '\r') {
		r_line.resize(r_line.size() - 1);
	}
	return true;
}

const char *RecordWindow::view(int p_min, int &r_available) {
	int available = chunk_length - chunk_position;
	if (available < p_min) {
		_open_again();
	}
	if (available < p_min && file.is_valid()) {
		if (chunk_position > 0) {
			if (available > 0) {
				memmove(chunk.ptr(), chunk.ptr() + chunk_position, available);
			}
			chunk_start += chunk_position;
			chunk_length = available;
			chunk_position = 0;
		}
		const uint32_t wanted = uint32_t(MAX(int64_t(CHUNK_SIZE), int64_t(p_min) + CHUNK_SIZE));
		if (chunk.size() < wanted) {
			chunk.resize(wanted);
		}
		while (chunk_length < p_min) {
			const int64_t remaining = int64_t(file->get_length()) - int64_t(file->get_position());
			const int64_t want = MIN(int64_t(chunk.size()) - chunk_length, remaining);
			if (want <= 0) {
				break;
			}
			const int64_t got = int64_t(file->get_buffer(chunk.ptr() + chunk_length, want));
			if (got <= 0) {
				break;
			}
			chunk_length += int(got);
		}
		available = chunk_length - chunk_position;
	}
	r_available = available;
	return chunk.is_empty() ? nullptr : (const char *)chunk.ptr() + chunk_position;
}

void RecordWindow::advance(int p_count) {
	const uint8_t *p = chunk.ptr() + chunk_position;
	const uint8_t *end = p + p_count;
	while (p < end) {
		const uint8_t *newline = (const uint8_t *)memchr(p, '\n', end - p);
		if (newline == nullptr) {
			break;
		}
		line++;
		p = newline + 1;
	}
	chunk_position += p_count;
}
