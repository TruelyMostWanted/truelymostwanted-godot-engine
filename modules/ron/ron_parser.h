/**************************************************************************/
/*  ron_parser.h                                                          */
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

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/variant/variant.h"

// Reads a RON text into plain data (#3192). What only RON has becomes a small dictionary with a mark (ron_marks.h), so the
// data can be written in the same form again. The extensions change nothing in the data: a value stays as it is spelled.
// Internal, not bound.
namespace RONParser {

struct ParseResult {
	Variant value; // null on a mistake.
	uint32_t extensions = 0; // Switched on at the top, the bits of RONMarks.
	// The other lines of the top, `#![type = "..."]` and `#![schema = "..."]`, as they are written, each with a line break. A save
	// over the file writes them again behind RONEmitter::get_extension_lines(). Empty without one.
	String attribute_lines;
	Error error = OK; // ERR_PARSE_ERROR on every mistake.
	String message;
	int line = 0; // 1-based, 0 = none.
	int column = 0;
	PackedStringArray warnings; // Keys of a map that stand twice.
	// For errors behind the parser: the line of the value, and of each of its elements, fields or keys.
	int value_line = 0;
	PackedInt32Array record_lines;
	// The place of the value in the text.
	int value_from = 0;
	int value_to = 0;
};

void parse(const String &p_text, ParseResult &r_result);

} // namespace RONParser
