/**************************************************************************/
/*  ini_text.h                                                            */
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
#include "core/variant/dictionary.h"

// The text rules of INI files (#847, core since #879): lines, quoting, name paths and the section layout of a record. Internal, not bound.
namespace INIText {

constexpr int CHUNK_SIZE = 65536;
constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;

// One name of a key or section path. A quoted name is never split and never an array index.
struct Segment {
	String text;
	bool quoted = false;
};

enum LineKind {
	LINE_SKIP, // A blank line or a comment (`;` or `#` as the first character).
	LINE_SECTION,
	LINE_ENTRY,
	LINE_ERROR,
};

// Reads the lines of a file in chunks of CHUNK_SIZE bytes, or of a text, without a copy of the file. LF and CRLF end a line,
// a UTF-8 byte order mark at the start is dropped.
class LineSource {
	Ref<FileAccess> file;
	LocalVector<uint8_t> chunk;
	CharString text;
	const uint8_t *data = nullptr;
	int64_t length = 0;
	int64_t position = 0;
	int line = 0;
	bool from_text = false;
	bool open = false;
	LocalVector<uint8_t> bytes;

	bool _fill();

public:
	Error open_file(const String &p_path);
	void open_text(const String &p_text);
	void close();
	bool is_open() const { return open; }
	// The next line without its line break; false at the end of the data, or when the line is longer than `p_max`
	// bytes (`r_too_long`).
	bool read_line(String &r_line, int64_t p_max, bool &r_too_long);
	// The same line as bytes, without a String: `r_data` stays valid until the next read.
	bool read_line_view(const uint8_t *&r_data, int64_t &r_length, int64_t p_max, bool &r_too_long);
	// The 1-based number of the line read last.
	int get_line() const { return line; }
};

// The kind of one line. A section gives the text between the brackets in `r_head`; an entry gives the key text and the value
// text after the `=` (stripped), both still encoded.
LineKind classify(const String &p_line, String &r_head, String &r_value, String &r_error);
// Splits a key (`.`) or a section label (`/`) into names; quoted names are decoded and not split.
bool split_path(const String &p_text, char32_t p_separator, LocalVector<Segment> &r_segments, String &r_error);
// A value text: `"..."` with `\"`, `\\` and `\n` is decoded when the whole text is one quoted string, else it is returned as it is.
String decode_value(const String &p_text);
// The value text as the writer writes it: quoted only where needed.
String format_value(const String &p_text);
// A key or a section label, quoted where it holds `=`, `[`, `]`, `/`, `.` or outer spaces.
String format_name(const String &p_name);

// What a record is written with.
struct Emitter {
	String text;
	bool blank_line = true;
	bool has_content = false;
	bool last_blank = true;

	void append(const String &p_text);
};

// The text of a plain value (null, bool, int, float, String).
String scalar_text(const Variant &p_value);
// Writes a record: `p_path` is the section path (`0`, `items/0`); empty with `p_header` false: the keys without a section.
// Nested objects and lists of records follow as sections below the path.
void emit_record(Emitter &r_emitter, const String &p_path, const Dictionary &p_record, bool p_header);

// Puts `p_value` (or only the container, when `p_value` is null and `p_container` is set) at `p_path` of a record tree.
// Names that are plain numbers address list elements. False with `r_error` set when the path crosses a value or skips an index.
bool place_value(Dictionary &r_root, const LocalVector<Segment> &p_path, const Variant &p_value, bool p_container, bool &r_replaced, String &r_error);

// True when a text without an entry name is one document, not a list of records: a section below a name has no record of
// that name before it (`[weapons/0]` without `[weapons]`), as emit_record() writes a list in a Dictionary.
bool is_document(const String &p_text);
// Reads such a text as one tree: the keys before the first section at the root, each section at its path. False with
// `r_error` and the 1-based `r_line` on a broken line or path. `r_root_lines` takes the line where every name of the root
// starts.
bool parse_document(const String &p_text, Dictionary &r_root, String &r_error, int &r_line, PackedInt32Array *r_root_lines = nullptr);

} // namespace INIText
