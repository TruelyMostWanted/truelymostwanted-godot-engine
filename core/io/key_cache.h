/**************************************************************************/
/*  key_cache.h                                                           */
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

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"

#include <type_traits>

// The keys a text reader (INI, JSON, TOML, YAML) read last, as shared Strings: a key that every record has is built once.
// Two places per hash, a new key takes the place of an older one: the time per key does not grow with the number of
// different keys. Internal, not bound.
class KeyCache {
	static constexpr uint32_t SIZE = 256; // A power of two.
	static constexpr int64_t MAX_LENGTH = 64;

	LocalVector<String> keys;

	template <typename T>
	static bool _equals(const String &p_key, const T *p_chars, int64_t p_length) {
		if (p_key.length() != p_length) {
			return false;
		}
		const char32_t *key = p_key.ptr();
		for (int64_t i = 0; i < p_length; i++) {
			if (key[i] != char32_t(p_chars[i])) {
				return false;
			}
		}
		return true;
	}

public:
	// The key of `p_length` characters (UTF-32) or bytes (UTF-8); `p_make()` gives its String when the cache does not hold it.
	template <typename T, typename F>
	String get(const T *p_chars, int64_t p_length, F p_make) {
		static_assert(std::is_same_v<T, char32_t> || std::is_same_v<T, uint8_t>);
		if (p_length <= 0 || p_length > MAX_LENGTH) {
			return p_make();
		}
		uint32_t hash = 5381;
		uint32_t all = 0;
		for (int64_t i = 0; i < p_length; i++) {
			hash = (hash * 33) ^ uint32_t(p_chars[i]);
			all |= uint32_t(p_chars[i]);
		}
		if constexpr (std::is_same_v<T, uint8_t>) {
			if (all >= 0x80) {
				return p_make(); // Bytes outside ASCII are no characters.
			}
		}
		if (keys.is_empty()) {
			keys.resize(SIZE);
		}
		const uint32_t at = (hash ^ (hash >> 8) ^ (hash >> 16)) & (SIZE - 1);
		for (const uint32_t place : { at, at ^ 1 }) {
			if (_equals(keys[place], p_chars, p_length)) {
				return keys[place];
			}
		}
		const String key = p_make();
		keys[at ^ 1] = keys[at];
		keys[at] = key;
		return key;
	}

	void clear() { keys.reset(); }
};
