/**************************************************************************/
/*  ron_file.h                                                            */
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

#include "core/io/text_file.h"

#include <cstring>

// What loading and saving of RON files share (#3192). Internal, not bound.
namespace RONFile {

constexpr int64_t MAX_SIZE = 256 * 1024 * 1024; // As TOML: the whole file is read at once.

// The bytes as a text. False, and nothing is printed: they are no UTF-8, or hold a NUL, which would cut the text off.
inline bool decode(const Vector<uint8_t> &p_bytes, int64_t p_size, String &r_text) {
	const uint8_t *bytes = p_bytes.ptr();
	r_text = String();
	if (p_size == 0) {
		return true;
	}
	if (memchr(bytes, 0, size_t(p_size)) != nullptr || !TextFile::is_utf8(bytes, p_size)) {
		return false;
	}
	return r_text.append_utf8(reinterpret_cast<const char *>(bytes), int(p_size)) == OK;
}

} // namespace RONFile
