/**************************************************************************/
/*  ron_text_places.h                                                     */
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

#include "../ron_scanner.h"

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// One element, field or key with its value, as places in the text.
struct RONMember {
	int from = 0; // Of the key, of the name of the field, or of the value.
	int key_to = 0;
	int value_from = 0;
	int to = 0; // Behind the value.
	int comma_to = -1; // Behind its comma, -1 without one.
	Variant key; // Of a map, or the name of a field.
};

// A value in the text with the members directly in it.
struct RONPlace {
	enum Kind {
		VALUE, // One piece, or a range.
		LIST,
		MAP,
		GROUP, // `Enemy(hp: 12)`
		TUPLE, // `Fire(5)`, `()`
		SOME,
	};
	Kind kind = VALUE;
	int from = 0;
	int to = 0;
	String name;
	int name_to = 0; // `from` without a name.
	int open = 0; // The place of the bracket.
	int close = 0;
	LocalVector<RONMember> members;
};

// What a path leads to: a value, or a row that belongs to a value (`$tuple`, `values`, ...), then `from` and `to` are that value.
struct RONTarget {
	int from = 0;
	int to = 0;
	bool has_parent = false;
	RONPlace parent;
	int index = 0;
	PackedStringArray row; // The path inside the value, empty for the value itself.
};

// Finds the places of the values in a RON text that was read without a mistake, by the paths the docks use (#3192). Internal.
class RONTextPlaces {
	String top; // The extensions of the file, for a part of it that is read alone.
	RONScanner scanner;

	int _find_member(const RONPlace &p_place, const String &p_segment) const;

protected:
	String text;
	Error error = OK;
	String message;

	bool fail(Error p_error, const String &p_message) {
		error = p_error;
		message = p_message;
		return false;
	}
	bool fail_edit() { return fail(ERR_INVALID_DATA, "The edit cannot be made in the text without rewriting it."); }

	// Reads a part of the text as plain data.
	bool read(const String &p_part, Variant &r_value) const;
	bool scan(int p_from, int p_to, RONPlace &r_place);
	bool locate(const PackedStringArray &p_path, int p_from, int p_to, RONTarget &r_target);

	int line_start(int p_at) const;
	String indent_of(int p_at) const;
	bool is_first_on_line(int p_at) const;
	int line_end_behind(int p_at) const;

	static bool is_same(const Variant &p_a, const Variant &p_b) { return p_a.hash_compare(p_b); }

public:
	Error get_error() const { return error; }
	String get_error_message() const { return message; }

	RONTextPlaces(const String &p_text, uint32_t p_extensions);
};
