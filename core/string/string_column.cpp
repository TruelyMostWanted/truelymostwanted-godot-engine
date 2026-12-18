/**************************************************************************/
/*  string_column.cpp                                                     */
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

#include "string_column.h"

// Calls `p_use(utf8, length)` with the UTF-8 bytes of a non-empty text; short ASCII texts need no temporary String.
template <typename F>
static void _string_column_with_utf8(const String &p_text, F p_use) {
	constexpr int STACK_LENGTH = 512;
	const int length = p_text.length();
	if (length <= STACK_LENGTH) {
		char buffer[STACK_LENGTH];
		const char32_t *chars = p_text.ptr();
		bool ascii = true;
		for (int i = 0; i < length; i++) {
			ascii = ascii && chars[i] < 0x80;
			buffer[i] = (char)chars[i];
		}
		if (ascii) {
			p_use(buffer, (uint32_t)length);
			return;
		}
	}
	const CharString utf8 = p_text.utf8();
	p_use(utf8.get_data(), (uint32_t)utf8.length());
}

// Inserts `p_count` entries of `p_value` at `p_at`.
static void _string_column_insert(LocalVector<uint32_t> &r_values, uint32_t p_at, uint32_t p_count, uint32_t p_value) {
	const uint32_t old_size = r_values.size();
	r_values.resize(old_size + p_count);
	uint32_t *w = r_values.ptr();
	memmove(w + p_at + p_count, w + p_at, (old_size - p_at) * sizeof(uint32_t));
	for (uint32_t i = 0; i < p_count; i++) {
		w[p_at + i] = p_value;
	}
}

static void _string_column_remove(LocalVector<uint32_t> &r_values, uint32_t p_at, uint32_t p_count) {
	uint32_t *w = r_values.ptr();
	memmove(w + p_at, w + p_at + p_count, (r_values.size() - p_at - p_count) * sizeof(uint32_t));
	r_values.resize(r_values.size() - p_count);
}

void StringColumn::_make_loose() {
	if (!ends.is_empty() || is_empty()) {
		return;
	}
	const uint32_t rows = size();
	ends.resize(rows);
	memcpy(ends.ptr(), offsets.ptr() + 1, rows * sizeof(uint32_t));
}

bool StringColumn::_append_bytes(const char *p_utf8, uint32_t p_length) {
	const uint32_t start = bytes.size();
	ERR_FAIL_COND_V_MSG(uint64_t(start) + p_length >= UINT32_MAX, false, "A string column holds at most 4 GiB of text.");
	if (p_length > 0) {
		bytes.resize(start + p_length);
		memcpy(bytes.ptr() + start, p_utf8, p_length);
	}
	return true;
}

void StringColumn::_add_waste(uint32_t p_bytes) {
	waste += p_bytes;
	if (waste > bytes.size() / 2) {
		compact();
	}
}

String StringColumn::get(uint32_t p_row) const {
	const uint32_t length = get_length(p_row);
	if (length == 0) {
		return String();
	}
	const char *text = get_ptr(p_row);
	uint8_t ascii = 0;
	for (uint32_t i = 0; i < length; i++) {
		ascii |= (uint8_t)text[i];
	}
	return ascii < 0x80 ? String::latin1(Span(text, length)) : String::utf8(text, (int)length);
}

bool StringColumn::equals(uint32_t p_row, const char *p_utf8, uint32_t p_length) const {
	return get_length(p_row) == p_length && (p_length == 0 || memcmp(get_ptr(p_row), p_utf8, p_length) == 0);
}

void StringColumn::set(uint32_t p_row, const char *p_utf8, uint32_t p_length) {
	if (p_length > 0 && p_utf8 >= bytes.ptr() && p_utf8 < bytes.ptr() + bytes.size()) {
		LocalVector<char> copy;
		copy.resize(p_length);
		memcpy(copy.ptr(), p_utf8, p_length);
		set(p_row, copy.ptr(), p_length);
		return;
	}
	const uint32_t start = offsets[p_row];
	const uint32_t old_length = get_length(p_row);
	if (p_length <= old_length && (p_length == old_length || !ends.is_empty())) {
		// In place.
		if (p_length > 0) {
			memmove(bytes.ptr() + start, p_utf8, p_length);
		}
		if (p_length < old_length) {
			ends[p_row] = start + p_length;
			_add_waste(old_length - p_length);
		}
		return;
	}
	if (ends.is_empty() && p_row == size() - 1) {
		// The last row of a compact column: its bytes end the buffer.
		ERR_FAIL_COND_MSG(uint64_t(start) + p_length >= UINT32_MAX, "A string column holds at most 4 GiB of text.");
		bytes.resize(start + p_length);
		if (p_length > 0) {
			memcpy(bytes.ptr() + start, p_utf8, p_length);
		}
		offsets[p_row + 1] = start + p_length;
		return;
	}
	_make_loose();
	if (p_length < old_length) {
		set(p_row, p_utf8, p_length);
		return;
	}
	// Longer: appended, the old bytes become waste.
	const uint32_t new_start = bytes.size();
	if (!_append_bytes(p_utf8, p_length)) {
		return;
	}
	offsets[p_row] = new_start;
	ends[p_row] = bytes.size();
	_add_waste(old_length);
}

void StringColumn::set(uint32_t p_row, const String &p_text) {
	if (p_text.is_empty()) {
		set(p_row, nullptr, 0);
		return;
	}
	_string_column_with_utf8(p_text, [&](const char *p_utf8, uint32_t p_length) { set(p_row, p_utf8, p_length); });
}

bool StringColumn::append(const char *p_utf8, uint32_t p_length) {
	if (p_length > 0 && p_utf8 >= bytes.ptr() && p_utf8 < bytes.ptr() + bytes.size()) {
		LocalVector<char> copy;
		copy.resize(p_length);
		memcpy(copy.ptr(), p_utf8, p_length);
		return append(copy.ptr(), p_length);
	}
	const uint32_t start = bytes.size();
	if (!_append_bytes(p_utf8, p_length)) {
		return false;
	}
	if (ends.is_empty()) {
		offsets.push_back(bytes.size());
	} else {
		offsets[size()] = start;
		offsets.push_back(0);
		ends.push_back(bytes.size());
	}
	return true;
}

bool StringColumn::append(const String &p_text) {
	if (p_text.is_empty()) {
		return append(nullptr, 0);
	}
	bool added = false;
	_string_column_with_utf8(p_text, [&](const char *p_utf8, uint32_t p_length) { added = append(p_utf8, p_length); });
	return added;
}

void StringColumn::append_rows(const StringColumn &p_rows) {
	const uint32_t rows = size();
	const uint32_t count = p_rows.size();
	const uint32_t start = bytes.size();
	if (!ends.is_empty() || !p_rows.ends.is_empty() || uint64_t(start) + p_rows.bytes.size() >= UINT32_MAX) {
		for (uint32_t row = 0; row < count; row++) {
			if (!append(p_rows.get_ptr(row), p_rows.get_length(row))) {
				append(nullptr, 0);
			}
		}
		return;
	}
	_append_bytes(p_rows.bytes.ptr(), p_rows.bytes.size());
	offsets.resize(rows + 1 + count);
	for (uint32_t row = 1; row <= count; row++) {
		offsets[rows + row] = start + p_rows.offsets[row];
	}
}

void StringColumn::insert_rows(uint32_t p_at, uint32_t p_count) {
	ERR_FAIL_COND(p_at > size());
	if (ends.is_empty()) {
		// Empty rows start and end where the row at `p_at` starts.
		_string_column_insert(offsets, p_at, p_count, offsets[p_at]);
	} else {
		_string_column_insert(offsets, p_at, p_count, 0);
		_string_column_insert(ends, p_at, p_count, 0);
	}
}

void StringColumn::remove_rows(uint32_t p_at, uint32_t p_count) {
	ERR_FAIL_COND(uint64_t(p_at) + p_count > size());
	if (p_count == 0) {
		return;
	}
	if (p_at + p_count == size() && ends.is_empty()) {
		if (p_at == 0) {
			clear();
			return;
		}
		bytes.resize(offsets[p_at]);
		offsets.resize(p_at + 1);
		return;
	}
	_make_loose();
	uint32_t removed = 0;
	for (uint32_t row = p_at; row < p_at + p_count; row++) {
		removed += get_length(row);
	}
	_string_column_remove(offsets, p_at, p_count);
	_string_column_remove(ends, p_at, p_count);
	if (is_empty()) {
		clear();
		return;
	}
	_add_waste(removed);
}

void StringColumn::resize(uint32_t p_rows) {
	if (p_rows > size()) {
		insert_rows(size(), p_rows - size());
	} else {
		remove_rows(p_rows, size() - p_rows);
	}
}

void StringColumn::clear() {
	offsets.reset();
	offsets.push_back(0);
	ends.reset();
	bytes.reset();
	waste = 0;
}

void StringColumn::compact() {
	const uint32_t rows = size();
	if (ends.is_empty() && bytes.get_capacity() == bytes.size() && offsets.get_capacity() == offsets.size()) {
		return;
	}
	LocalVector<uint32_t> new_offsets;
	LocalVector<char> new_bytes;
	new_offsets.reserve(rows + 1);
	new_bytes.reserve(bytes.size() - waste);
	new_offsets.resize(rows + 1);
	new_bytes.resize(bytes.size() - waste);
	uint32_t at = 0;
	for (uint32_t row = 0; row < rows; row++) {
		const uint32_t length = get_length(row);
		new_offsets[row] = at;
		if (length > 0) {
			memcpy(new_bytes.ptr() + at, get_ptr(row), length);
		}
		at += length;
	}
	new_offsets[rows] = at;
	offsets = std::move(new_offsets);
	bytes = std::move(new_bytes);
	ends.reset();
	waste = 0;
}

uint64_t StringColumn::get_memory_usage() const {
	return uint64_t(offsets.get_capacity() + ends.get_capacity()) * sizeof(uint32_t) + bytes.get_capacity();
}

void StringColumn::reserve_bytes(uint32_t p_bytes) {
	bytes.reserve(bytes.size() + p_bytes);
}

void StringColumn::write_to(const Ref<FileAccess> &p_file) const {
	if (ends.is_empty()) {
		p_file->store_buffer((const uint8_t *)offsets.ptr(), offsets.size() * sizeof(uint32_t));
		if (bytes.size() > 0) {
			p_file->store_buffer((const uint8_t *)bytes.ptr(), bytes.size());
		}
		return;
	}
	const uint32_t rows = size();
	LocalVector<uint32_t> compact_offsets;
	compact_offsets.resize(rows + 1);
	uint32_t at = 0;
	for (uint32_t row = 0; row < rows; row++) {
		compact_offsets[row] = at;
		at += get_length(row);
	}
	compact_offsets[rows] = at;
	p_file->store_buffer((const uint8_t *)compact_offsets.ptr(), compact_offsets.size() * sizeof(uint32_t));
	constexpr uint32_t CHUNK = 65536;
	LocalVector<uint8_t> chunk;
	chunk.reserve(CHUNK);
	for (uint32_t row = 0; row < rows; row++) {
		const uint32_t length = get_length(row);
		if (chunk.size() + length > CHUNK && !chunk.is_empty()) {
			p_file->store_buffer(chunk.ptr(), chunk.size());
			chunk.clear();
		}
		if (length > CHUNK) {
			p_file->store_buffer((const uint8_t *)get_ptr(row), length);
		} else if (length > 0) {
			const uint32_t old_size = chunk.size();
			chunk.resize(old_size + length);
			memcpy(chunk.ptr() + old_size, get_ptr(row), length);
		}
	}
	if (!chunk.is_empty()) {
		p_file->store_buffer(chunk.ptr(), chunk.size());
	}
}

bool StringColumn::set_compact_data(LocalVector<uint32_t> &&p_offsets, LocalVector<char> &&p_bytes) {
	bool valid = !p_offsets.is_empty() && p_offsets[0] == 0 && p_offsets[p_offsets.size() - 1] == p_bytes.size();
	for (uint32_t i = 1; valid && i < p_offsets.size(); i++) {
		valid = p_offsets[i] >= p_offsets[i - 1];
	}
	if (!valid) {
		clear();
		return false;
	}
	this->offsets = std::move(p_offsets);
	this->bytes = std::move(p_bytes);
	ends.reset();
	waste = 0;
	return true;
}
