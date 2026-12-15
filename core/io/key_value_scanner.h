/**************************************************************************/
/*  key_value_scanner.h                                                   */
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

// Internal line scanner of the `key=value` text of INI and CFG files (no class, not bound). The one place that decides
// what a line is: INI and CFG documents (scan()), the streaming INIRecordReader (classify() and classify_bytes() per line)
// and the Tree dock's INI text edits use it. The callers turn the value text into Variants (ResourceTreeMapper::ini_text_to_value())
// and decide what a section means (INI: a Dictionary of keys; CFG: an error).
class KeyValueScanner {
public:
	enum Kind {
		KIND_SKIP, // A blank line or a comment (`;` or `#`).
		KIND_SECTION,
		KIND_ENTRY,
		KIND_ERROR, // r_error is set (without the line number).
		KIND_SLOW, // Only from classify_bytes(): classify() decides.
	};

	struct Line {
		bool is_section = false;
		int number = 0; // 1-based.
		String name; // The section name, or the key (a quoted key is decoded).
		String value; // The text after the `=` of an entry, not stripped.
	};

	// One line without its line break. `p_first`: the first line of the text (a byte order mark is dropped). A section
	// gives its name without brackets, an entry its decoded key and the text after the `=`.
	static Kind classify(const String &p_line, bool p_first, String &r_name, String &r_value, String &r_error);
	// The ASCII fast path on UTF-8 bytes: blank and comment lines, sections whose name is ASCII (r_name..r_name_end),
	// and entries with an unquoted ASCII key (the caller splits at the first `=`). KIND_SLOW for everything else.
	static Kind classify_bytes(const char *p_begin, const char *p_end, const char *&r_name, const char *&r_name_end);
	// The key text before the `=`, stripped; a quoted key is decoded.
	static String decode_key(const String &p_key);

	// Blank lines and lines starting with `;` or `#` are skipped. Without `p_allow_sections`, a `[section]` line is an error.
	// On error, r_line is the 1-based line and r_error the message with the line number.
	static Error scan(const String &p_text, bool p_allow_sections, LocalVector<Line> &r_lines, String &r_error, int &r_line);
};
