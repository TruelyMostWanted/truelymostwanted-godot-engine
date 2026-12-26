/**************************************************************************/
/*  yaml_text.h                                                           */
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
#include "core/variant/array.h"
#include "core/variant/variant.h"

// The YAML text of the module (#853): a parser for the YAML 1.2 subset of the data files and a block-style printer.
// Tags are ignored, anchors and aliases are read (the value is copied), merge keys `<<` are read; the printer never writes
// tags, anchors, merge keys, comments or several documents.
namespace YAMLText {

// All anchored values of one document together, and all copies of them, are capped.
constexpr int64_t MAX_ANCHOR_BYTES = 16 * 1024 * 1024;

struct ParseResult {
	// At least one document when the text is valid; an empty text is one null document.
	Array documents;
	Error error = OK;
	String message;
	int line = 0; // 1-based, 0 = none.
	int column = 0;
	PackedStringArray warnings;
	// Of the first document, for errors behind the parser: the line where the value of the records starts, and the line of
	// each of its elements or keys (none when it is no collection, or an alias).
	int value_line = 0;
	PackedInt32Array record_lines;
};

// Parses every document of the text. The records are the value of the key `p_record_name` at the top, or the whole document.
void parse(const String &p_text, ParseResult &r_result, const String &p_record_name = String());

struct EmitOptions {
	int indent_width = 2;
	bool single_quotes = false;
	// The flow style (`{a: 1}` on one line) and sorted keys are for the DataTable codec only.
	bool flow = false;
	bool sort_keys = false;
};

// One value as a document at column 0 (block style, final newline).
Error emit_document(const Variant &p_value, const EmitOptions &p_options, String &r_text, String &r_error);
// The items as a block sequence at `p_column` spaces.
Error emit_items(const Array &p_items, const EmitOptions &p_options, int p_column, String &r_text, String &r_error);
// A mapping key, quoted when it would read back as something else.
String key_text(const String &p_key, const EmitOptions &p_options);

} // namespace YAMLText
