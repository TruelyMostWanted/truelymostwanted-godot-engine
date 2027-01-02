/**************************************************************************/
/*  second_property_name.h                                                */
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

#include "core/string/string_name.h"
#include "core/templates/local_vector.h"

class Object;

// A few properties have two names for one value (#3394). The older name is the stored one: files, animation tracks and
// pinned values hold it. The newer name is the shown one: the Inspector holds it. A file may be written by hand with either.
class SecondPropertyName {
public:
	// The name that files hold for `p_name`; `p_name` itself when it has no second name.
	static StringName get_stored(const StringName &p_class, const StringName &p_name);
	// The same for an object; a variable of its own script with this name is no second name.
	static StringName get_stored(const Object *p_object, const StringName &p_name);
	// The name that the Inspector shows for the stored name `p_name`; `p_name` itself when it has no second name.
	static StringName get_shown(const StringName &p_class, const StringName &p_name);
	// What a reader says when a file holds both names.
	static String get_twice_message(const String &p_shown, const String &p_stored);
};

// For a reader that sets one property after the other: when a file holds both names of a value, the stored one counts.
class SecondPropertyNameReader {
	LocalVector<StringName> seen; // Only names that have a second one, so it is nearly always empty.

public:
	// Whether the value of `p_name` is left out. Warns once per value.
	bool is_left_out(const Object *p_object, const StringName &p_name);
};
