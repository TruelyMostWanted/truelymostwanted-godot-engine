/**************************************************************************/
/*  toml_text.h                                                           */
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
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// The text rules of the TOML module (#856): the parser of TOML 1.0, the emitter of the writer and the statements of an old file
// that a named write copies through. Internal, not bound.
namespace TOMLText {

constexpr int MAX_DEPTH = 512;
constexpr int CHUNK_SIZE = 65536;
constexpr int64_t MAX_FILE_SIZE = 256 * 1024 * 1024;

bool is_bare_key_char(char32_t p_c);

// Where the records of a document start, for errors behind the parser.
struct RecordLines {
	String name; // Input: the key at the top that holds the records. Empty: the only key, when it is a list.
	int value_line = 0; // The first line of the value of that key, or of the document.
	PackedInt32Array top; // Of every key at the top.
	PackedInt32Array records; // Of every element or key of that value.
};

// Parses a TOML document into a tree of Dictionary, Array, String, int, float and bool in file order. Dates and times stay
// text in the form of the file. On an error, `r_line` and `r_column` (1-based) point at the problem.
Error parse(const String &p_text, Dictionary &r_data, String &r_error, int &r_line, int &r_column, int *r_line_count = nullptr, RecordLines *r_lines = nullptr);

// A whole tree of values as text, as the settings files and catalogs are written.
Error write(const Dictionary &p_data, String &r_text, String &r_error);

// A key: bare when it holds only `A-Za-z0-9_-`, else a basic string.
String format_key(const String &p_key);
// A basic string on one line: quote, backslash, line feed and tab escaped, the other control characters as unicode escapes.
String quote(const String &p_text);

// Writes records as TOML text (blank line before a header, plain values before tables, `[[name]]` for lists of records, inline
// only for lists that hold records and something else).
class Emitter {
	HashSet<const void *> stack;

	bool _enter(const void *p_id, const String &p_where);
	bool _value(const Variant &p_value, const String &p_where, String &r_text);
	bool _body(const Dictionary &p_table, const String &p_path, const String &p_where);
	void _header(const String &p_line);

public:
	String text;
	bool blank_line = true;
	bool has_content = false;
	bool last_blank = true;
	String error;

	// Text copied from an old file.
	void append_raw(const String &p_text);
	// `[[key]]` and the record below it; `p_where` names the record in an error (`items[3]`).
	bool write_list_record(const String &p_key, const String &p_where, const Dictionary &p_record);
	// `[key]` and the table below it; an empty key writes the plain values at the top of the file.
	bool write_table(const String &p_key, const Dictionary &p_table);
};

// One statement of a TOML text: a comment or blank line (OTHER), a `key = value` (KEY, a value can span lines), or a header.
struct Statement {
	enum Kind {
		OTHER,
		KEY,
		HEADER,
	};
	Kind kind = OTHER;
	String text; // The lines with their line breaks (LF).
	String first; // The first name of the key or of the header path.
};

void split_statements(const String &p_text, LocalVector<Statement> &r_statements);

} // namespace TOMLText
