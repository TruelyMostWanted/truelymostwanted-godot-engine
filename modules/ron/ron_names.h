/**************************************************************************/
/*  ron_names.h                                                           */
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

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// The names of structs and the fields a class does not have (#3192). Loading keeps both in the metadata of the object, saving
// writes them back. No name is guessed: when all objects of a save are known, check() tells which new one needs a name.
// Internal, not bound.
class RONNames {
	struct WrittenObject {
		Dictionary fields; // With the mark of a struct.
		String class_key;
		String place;
		String name;
		String neighbor; // The name of one in the same list.
		bool is_new = false; // No metadata `ron_name`.
		bool has_no_fields = false; // No metadata `ron_fields`.
		Dictionary other_fields; // What the metadata holds.
		bool is_beside_unnamed = false;
	};

	LocalVector<WrittenObject> objects;
	HashMap<const void *, uint32_t> by_id; // Dictionary::id() of the fields.

public:
	static void keep(Object *p_object, const Dictionary &p_values, const Dictionary &p_unknown);

	// Makes a struct of the variables, with the name and the other fields.
	void add_object(const Object *p_object, const String &p_path, Dictionary &r_fields);
	void add_list(const Array &p_values, const String &p_path);

	bool is_empty() const { return objects.is_empty(); }
	// False: an object needs a name. The warnings are about what may be missing, at most one for names and one for fields.
	bool check(bool p_explicit_names, String &r_error, String &r_place, PackedStringArray &r_warnings) const;
};
