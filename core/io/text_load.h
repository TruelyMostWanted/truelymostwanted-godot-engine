/**************************************************************************/
/*  text_load.h                                                           */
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
#include "core/templates/vector.h"

// Reading a whole text file for the readers that parse a String (YAML, TOML). Internal, not bound.
namespace TextLoad {

// The text of a file from its start, as FileAccess::get_as_text() gives it. A file of ASCII without NUL (nearly every data
// file) is widened byte by byte; any other file goes through the UTF-8 decoder as before.
inline String file_as_text(const Ref<FileAccess> &p_file) {
	const uint64_t length = p_file->get_length();
	Vector<uint8_t> bytes;
	bytes.resize(length + 1);
	uint8_t *data = bytes.ptrw();
	ERR_FAIL_COND_V(p_file->get_buffer(data, length) != length, String());
	data[length] = 0;
	bool plain = true;
	for (uint64_t i = 0; i < length; i++) {
		plain &= uint8_t(data[i] - 1) < 0x7F;
	}
	String text;
	if (!plain) {
		text.append_utf8((const char *)data, length);
		return text;
	}
	text.resize_uninitialized(length + 1);
	char32_t *out = text.ptrw();
	for (uint64_t i = 0; i <= length; i++) {
		out[i] = data[i];
	}
	return text;
}

} // namespace TextLoad
