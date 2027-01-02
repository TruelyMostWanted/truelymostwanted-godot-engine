/**************************************************************************/
/*  toon_printer.h                                                        */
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
#include "core/variant/variant.h"

// The text of the TOON module (#3191): plain values, as DataMapper gives them, become TOON 4.4
// (https://github.com/toon-format/spec). check() finds everything that cannot be written, so the printer itself never fails.
// Internal, not bound.
namespace TOONPrinter {

constexpr int MAX_WARNINGS = 100;

// The parts of one line, in quotation marks where TOON needs them. `p_separator` is the one of the header above the value, in a
// `name: value` line the one of the whole text.
String format_key(const String &p_key);
String format_text(const String &p_text, char32_t p_separator);
// A plain value without parts. An infinite number and not-a-number are `null`.
String format_value(const Variant &p_value, char32_t p_separator);

struct Report {
	String error; // ERR_INVALID_DATA.
	String variable; // Where: `items[2].price`.
	PackedStringArray warnings; // The numbers that are saved as null, at most MAX_WARNINGS.
	int warning_count = 0; // All of them.
};

// Whether lists and dictionaries are nested deeper than TOONText::MAX_DEPTH, or hold themselves. `p_level` is the one of the value, 1
// for a whole text. Before the mapper, which has no limit.
bool is_too_deep(const Variant &p_value, int p_level);

// Everything that cannot be written or is lost, with its place below `p_where`. False on an error.
bool check(const Variant &p_value, const String &p_where, int p_level, Report &r_report);

// One field of a table, in the order of the header: a group (`position{x,y}`) stands in front of its fields.
struct Column {
	Variant key;
	bool is_group = false;
	uint32_t end = 0; // The index behind its last field, of a plain field the next one.
};

// The form of a list, or of the values of a dictionary. It follows from the elements, which are added one after the other.
struct ListShape {
	enum Kind {
		KIND_VALUES, // Plain values, on one line.
		KIND_TABLE, // Records with the same fields.
		KIND_ITEMS, // Anything else, each with a hyphen.
	};

	Kind kind = KIND_VALUES;
	int64_t count = 0;
	LocalVector<Column> columns; // Of KIND_TABLE.

	void add(const Variant &p_element);
};

// Appends to `text`, which may be taken out and emptied at any time. Writes no line break at the end.
class Printer {
	bool started = false;

	void _new_line(int p_depth);
	void _write_header(const ListShape &p_shape, bool p_keyed);
	void _write_fields(const LocalVector<Column> &p_columns, uint32_t p_from, uint32_t p_end);
	void _write_cells(const LocalVector<Column> &p_columns, uint32_t p_from, uint32_t p_end, const Dictionary &p_record, bool &r_first);
	void _write_element(const ListShape &p_shape, const Variant &p_element, int p_depth, bool p_first);
	void _write_list(const Array &p_list, int p_depth, bool p_can_be_table);
	bool _write_keyed_table(const Dictionary &p_dictionary, int p_depth);
	void _write_field(const String &p_key, const Variant &p_value, int p_depth);
	void _write_object(const Dictionary &p_dictionary, int p_depth, bool p_in_item);

public:
	char32_t separator = ',';
	int indent_width = 2;
	String line_break = "\n";
	String text;

	// The whole text of a value.
	void write_value(const Variant &p_value);
	// One `name: value` entry at the top, with the lines below it.
	void write_entry(const String &p_name, const Variant &p_value);

	// A list at the top in steps, under `p_name` when it is not empty: its header, then each element of the shape in order.
	void begin_list(const String &p_name, const ListShape &p_shape);
	void write_list_element(const ListShape &p_shape, const Variant &p_element, bool p_first);
};

} // namespace TOONPrinter
