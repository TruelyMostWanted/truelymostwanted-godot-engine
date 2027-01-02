/**************************************************************************/
/*  ron_emitter.h                                                         */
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
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// Writes plain data as RON (#3192): each small dictionary with a mark in the form it stands for, everything else as map, list
// or value. The layout is the one of Rust: 4 spaces, one line per field and list entry, tuples on one line, lines end with
// `\n`. Every mark is checked. Internal, not bound.
class RONEmitter {
	String *text = nullptr;
	int depth = 0; // Open brackets.
	int level = 0; // Indentation, tuples have none.
	int key_depth = -1; // Of the outermost map whose key is written, -1: no key.
	uint32_t extensions = 0;
	String message;
	String place;

	void _begin(String &r_text, int p_level);
	bool _fail(const String &p_message);
	bool _fail_at_index(const String &p_name, int64_t p_index); // Puts `name[index]` in front of the place.
	bool _fail_at(const String &p_segment); // Puts the segment in front of the place.
	bool _open(char32_t p_bracket);
	void _close(char32_t p_bracket);
	void _new_line();

	bool _write_value(const Variant &p_value);
	bool _write_dictionary(const Dictionary &p_dictionary);
	bool _write_map(const Dictionary &p_map);
	bool _write_list(const Array &p_list);
	bool _write_struct(const Variant &p_name, const Dictionary &p_fields);
	bool _write_tuple(const Variant &p_name, const Variant *p_values);
	bool _write_unit(const Variant &p_name);
	bool _write_some(const Variant &p_value);
	bool _write_character(const Variant &p_character);
	bool _write_range(const Variant &p_ends, const Variant *p_inclusive);
	bool _write_big_int(const Variant &p_digits);
	bool _write_name(const String &p_name, bool p_is_unwrapped_some = false);
	bool _write_string(const String &p_string);
	void _write_bytes(const PackedByteArray &p_bytes);

public:
	// The lines at the top that switch on the extensions, one each as Rust writes them. Empty without one.
	static String get_extension_lines(uint32_t p_extensions);

	// Adds the value to `r_text`. After an error it holds an unfinished value.
	Error write(const Variant &p_value, String &r_text);
	// Adds one entry of a list with its line and comma, for a list that is written entry by entry. The brackets are the caller's.
	Error write_entry(const Array &p_list, int p_index, String &r_text);

	String get_error_message() const { return message; }
	// Where the wrong value is, as a script reaches it: `enemies[0].attack`. Empty for the value itself.
	String get_error_place() const;

	// `p_extensions`: what the top of the text switches on, the bits of RONMarks.
	explicit RONEmitter(uint32_t p_extensions = 0) :
			extensions(p_extensions) {}
};
