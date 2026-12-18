/**************************************************************************/
/*  xml_text.h                                                            */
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

// The text rules of the XML module (#850): the byte source of the reader, XML names, escaping and the element writer.
// Internal, not bound.
namespace XMLText {

constexpr int CHUNK_SIZE = 65536;
constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;
constexpr int MAX_DEPTH = 128;

// Reads bytes of a file in chunks of CHUNK_SIZE bytes, or of a text, without a copy of the file. A UTF-8 byte order mark at
// the start is dropped; `get_line()` counts the line feeds read.
class ByteSource {
	Ref<FileAccess> file;
	LocalVector<uint8_t> chunk;
	CharString text;
	const uint8_t *data = nullptr;
	int64_t length = 0;
	int64_t position = 0;
	int line = 1;
	int64_t consumed = 0;
	bool from_text = false;
	bool open = false;
	bool first = true;

	bool _fill();
	int _peek_slow();
	int _next_slow();

public:
	Error open_file(const String &p_path);
	void open_text(const String &p_text);
	void close();
	bool is_open() const { return open; }
	// The next byte without taking it, or -1 at the end.
	int peek() { return position < length ? data[position] : _peek_slow(); }
	// Takes the next byte, or -1 at the end.
	int next() {
		if (position >= length) {
			return _next_slow();
		}
		const int c = data[position++];
		consumed++;
		if (c == '\n') {
			line++;
		}
		return c;
	}
	// The bytes left in the current chunk (none at a chunk border, or at the end). Run helpers read here and take with skip().
	const uint8_t *window() const { return data + position; }
	int64_t window_size() const { return length - position; }
	// Takes `p_count` bytes of the window, which hold `p_lines` line feeds.
	void skip(int64_t p_count, int p_lines) {
		position += p_count;
		consumed += p_count;
		line += p_lines;
	}
	// Appends the bytes up to (not including) the next `<`, `&` or CR to `r_bytes`, at most `p_max` of them, across chunk borders.
	void take_text(LocalVector<uint8_t> &r_bytes, int64_t p_max);
	int get_line() const { return line; }
	// The number of bytes taken so far (a record counts its own bytes against MAX_RECORD_SIZE).
	int64_t get_consumed() const { return consumed; }
};

bool is_name_start(char32_t p_char);
bool is_name_char(char32_t p_char);
// An XML name: a letter, `_` or `:` first, then also digits, `-` and `.`.
bool is_valid_name(const String &p_name);
// False for a character that XML 1.0 cannot hold (U+0000 to U+001F except tab, LF and CR, U+FFFE, U+FFFF).
bool is_valid_text(const String &p_text);
// The text of an attribute value: `&amp; &lt; &quot; &#9; &#10; &#13;`.
String escape_attribute(const String &p_text);
// Appends the UTF-8 bytes of a code point.
void append_utf8(LocalVector<uint8_t> &r_bytes, char32_t p_char);

// The text of a plain value (null, bool, int, float, String) as an attribute value.
String scalar_text(const Variant &p_value);
// Whether a value is written as an attribute: not a Dictionary and not a list that holds a Dictionary or a list.
bool is_attribute_value(const Variant &p_value);

// Writes an element of a plain value: a Dictionary is an element with attributes and child elements, a list holds one
// `p_record_name` element per entry, any other value is `<name value="..."/>`.
struct Emitter {
	String text;
	String indent;
	String record_name = "record";
	Error error = OK;
	String error_message;
	String error_variable;

	void fail(Error p_error, const String &p_message, const String &p_variable);
	// `p_depth` is the number of indents in front of the element.
	void emit_element(const String &p_name, const Variant &p_value, int p_depth);
	// The declaration line.
	void emit_declaration();
	void emit_open(const String &p_name, int p_depth);
	void emit_close(const String &p_name, int p_depth);
	void emit_empty(const String &p_name, int p_depth);
	void new_line();
};

} // namespace XMLText
