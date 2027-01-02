/**************************************************************************/
/*  toon_text.h                                                           */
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

#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// The text rules of the TOON module (#3191): the parser of TOON 4.4 (https://github.com/toon-format/spec), strict, and the parts
// of a line for the writer and the editor. The width of the indentation is the one of the first indented line, not an option.
// Internal, not bound.
namespace TOONText {

constexpr int MAX_DEPTH = 512;
// The levels of fields in one table header: `{id}` has 1, `{id,position{x,y}}` has 2. Each level is a Dictionary per row, so a
// short text with a deep header would fill the memory. Deeper records are written as a list.
constexpr int MAX_FIELD_DEPTH = 32;
constexpr int64_t MAX_FILE_SIZE = 256 * 1024 * 1024;
constexpr int MAX_WARNINGS = 100;

struct ParseOptions {
	// False: a wrong number in brackets is a warning, and all that is there is read.
	bool check_counts = true;
	// The entry at the top that holds the records, for `value_line` and `record_lines`. Empty: the whole file, or its only entry
	// when that is a list.
	String record_name;
};

// One entry at the top, with its lines (1-based). Comments above it belong to no entry.
struct TopEntry {
	String key;
	int first_line = 0;
	int last_line = 0;
};

struct ParseResult {
	enum Top {
		TOP_EMPTY, // No text, or comments only. `data` is an empty Dictionary.
		TOP_VALUE, // One plain value.
		TOP_LIST,
		TOP_ENTRIES, // A Dictionary of `name: value` lines.
		TOP_KEYED_TABLE, // A Dictionary as one table with a key per row (`[2:]{hp}:`).
	};

	Variant data; // Null after an error.
	Top top = TOP_EMPTY;

	Error error = OK; // ERR_PARSE_ERROR, from read_file() also those of the file.
	String message;
	int line = 0; // 1-based, 0 = none.
	int column = 0;

	// Each says that data changed: a number of rows that was allowed, a rounded number. With their line, at most MAX_WARNINGS and
	// then one line with how many more there are; `warning_count` has all.
	PackedStringArray warnings;
	int warning_count = 0;

	// What the file looks like, for an edit that keeps it: 0 when the file shows none.
	int indent_width = 0;
	char32_t separator = 0; // Of the first header.

	LocalVector<TopEntry> entries; // Of TOP_ENTRIES and TOP_KEYED_TABLE, in the order of `data`.

	// For errors behind the parser: the first line of the value of the records, and the line of each of its elements or keys
	// (none when they stand on that one line, or the value is plain).
	int value_line = 0;
	PackedInt32Array record_lines;
};

Error parse(const String &p_text, const ParseOptions &p_options, ParseResult &r_result);

// A whole file as text. An error stands in `r_result`: the file cannot be opened, is larger than MAX_FILE_SIZE or is not UTF-8
// (ERR_PARSE_ERROR with its line). Prints nothing.
Error read_file(const String &p_path, String &r_text, ParseResult &r_result);

// The parts of one line. They take the characters `p_from` to `p_to` (exclusive) of any text and give positions in it.

// The first `p_first` or `p_second` outside quotation marks, `p_to` when there is none.
int find_unquoted(const char32_t *p_src, int p_from, int p_to, char32_t p_first, char32_t p_second);

// The values of a row or a list on one line, without the spaces around them. No text gives no value.
void split_cells(const char32_t *p_src, int p_from, int p_to, char32_t p_separator, LocalVector<Vector2i> &r_cells);

// A complete text in quotation marks, unescaped.
bool read_quoted(const char32_t *p_src, int p_from, int p_to, String &r_text, String &r_error, int &r_error_at);

// Whether a value is a number of JSON, `r_whole` without a point and an exponent. `05`, `+5`, `.5` and `1_000` are texts.
bool is_number(const char32_t *p_src, int p_from, int p_to, bool &r_whole);

// One field of a header, in the order of the text: a group (`position{x,y}`) stands in front of its fields.
struct Field {
	String name;
	bool is_group = false;
	uint32_t end = 0; // Of a group: the index behind its last field.
};

// `key[2|]{id|price}:`, `key[2:]{hp}:`, `[3]:`
struct Header {
	bool has_key = false;
	String key;
	Vector2i count_span; // The digits of the number.
	int64_t count = 0; // INT64_MAX when it is larger.
	bool is_keyed = false; // A table with a key per row.
	char32_t separator = ',';
	LocalVector<Field> fields; // Empty: a list without a table.
	uint32_t cell_count = 0; // The fields that are no group.
	int group_depth = 0;
	int content = 0; // Where the values behind the colon start, `p_to` when there are none.
};

// Whether the line is a header: a bracket in front of the first colon. Without the spaces in front and a `- `.
bool is_header(const char32_t *p_src, int p_from, int p_to);
// A line of is_header(); false with the reason when it breaks the rules.
bool read_header(const char32_t *p_src, int p_from, int p_to, Header &r_header, String &r_error, int &r_error_at);

} // namespace TOONText
