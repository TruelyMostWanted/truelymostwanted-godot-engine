/**************************************************************************/
/*  test_key_cache.cpp                                                    */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_key_cache)

#include "core/io/key_cache.h"

namespace TestKeyCache {

TEST_CASE("[KeyCache] A key comes from the cache the second time, whatever else was read") {
	KeyCache cache;
	int made = 0;
	const auto get = [&](const String &p_key) {
		return cache.get(p_key.ptr(), p_key.length(), [&]() {
			made++;
			return String(p_key);
		});
	};
	CHECK(get("name") == "name");
	CHECK(get("name") == "name");
	CHECK(made == 1);
	// Far more keys than places: every key is right, and a key of the last records is found again.
	for (int i = 0; i < 5000; i++) {
		REQUIRE(get("key" + itos(i)) == "key" + itos(i));
	}
	made = 0;
	CHECK(get("name") == "name");
	CHECK(get("name") == "name");
	CHECK(made <= 1);
	CHECK(get("").is_empty());
	const String long_key = String("x").repeat(100);
	CHECK(get(long_key) == long_key);
	CHECK(get(long_key) == long_key);
	cache.clear();
	CHECK(get("name") == "name");
}

TEST_CASE("[KeyCache] Bytes outside ASCII never match a character of the same number") {
	KeyCache cache;
	const uint8_t utf8[] = { 0xC3, 0xA9 }; // U+00E9.
	const uint8_t invalid[] = { 0xE9 };
	const auto get = [&](const uint8_t *p_bytes, int p_length) {
		return cache.get(p_bytes, p_length, [&]() { return String::utf8((const char *)p_bytes, p_length); });
	};
	CHECK(get(utf8, 2) == String::chr(0xE9));
	ERR_PRINT_OFF;
	CHECK(get(invalid, 1) == String::chr(0xFFFD));
	ERR_PRINT_ON;
	CHECK(get(nullptr, 0).is_empty());
}

} // namespace TestKeyCache
