/**************************************************************************/
/*  csv_text.h                                                            */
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
#include "core/templates/vector.h"

// The text rules of CSV files (RFC 4180): cells and rows, quoting, the delimiter. The one copy for the catalog, the SpriteSheet
// and the settings. Internal, not bound.
namespace CSVText {

// Reads rows of cells. A quoted cell may hold the delimiter, line breaks and `""`; blank lines are no rows; a byte order mark at
// the start is dropped. An unclosed quote takes the rest of the text as its cell.
Vector<Vector<String>> parse_rows(const String &p_text, char32_t p_delimiter);
// Like the first form, but fails with ERR_PARSE_ERROR on a quote that is not closed (r_error_line is 1-based).
Error parse_rows(const String &p_text, char32_t p_delimiter, Vector<Vector<String>> &r_rows, String &r_error, int &r_error_line);
// One row with its line break; a cell is quoted where it holds the delimiter, a quote, a line break or outer spaces.
String write_row(const Vector<String> &p_cells, char32_t p_delimiter);

// The delimiter of the Project Settings (`filesystem/resources/text_formats/csv_delimiter`): one character that is no quote and
// no line break, else a comma.
char32_t get_default_delimiter();

} // namespace CSVText
