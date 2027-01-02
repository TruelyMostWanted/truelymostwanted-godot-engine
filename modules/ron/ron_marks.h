/**************************************************************************/
/*  ron_marks.h                                                           */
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
#include "core/typedefs.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// What the reader and the writer of the RON module share (#3192): the marks of the small dictionaries that stand for the values
// only RON has, and the names of the extensions. Internal, not bound.
namespace RONMarks {

constexpr const char *STRUCT = "$struct"; // {"$struct": "Enemy", "hp": 12}
constexpr const char *TUPLE = "$tuple"; // {"$tuple": "Fire", "values": [5]}
constexpr const char *UNIT = "$unit"; // {"$unit": "Up"}
constexpr const char *SOME = "$some"; // {"$some": 5}
constexpr const char *CHARACTER = "$char"; // {"$char": "x"}
constexpr const char *RANGE = "$range"; // {"$range": [3, 5], "inclusive": false}
constexpr const char *BIG_INT = "$int"; // {"$int": "18446744073709551615"}
constexpr const char *MAP = "$map"; // {"$map": {...}}, around a real map that has one of these marks as a key.

constexpr const char *VALUES = "values"; // Beside TUPLE.
constexpr const char *INCLUSIVE = "inclusive"; // Beside RANGE.

constexpr const char *ALL[] = { STRUCT, TUPLE, UNIT, SOME, CHARACTER, RANGE, BIG_INT, MAP };

// Every bracket of the text is one level. One level is at most two levels of plain data, so the data stays below
// Variant::MAX_RECURSION_DEPTH. Rust itself stops at 128 by default.
constexpr int MAX_DEPTH = 256;

// The values of RONOptions::Extension, in the order of EXTENSION_NAMES.
constexpr uint32_t UNWRAP_NEWTYPES = 1 << 0;
constexpr uint32_t IMPLICIT_SOME = 1 << 1;
constexpr uint32_t UNWRAP_VARIANT_NEWTYPES = 1 << 2;
constexpr uint32_t EXPLICIT_STRUCT_NAMES = 1 << 3;

constexpr const char *EXTENSION_NAMES[] = { "unwrap_newtypes", "implicit_some", "unwrap_variant_newtypes", "explicit_struct_names" };

inline bool is_mark(const Variant &p_key) {
	if (!p_key.is_string()) {
		return false;
	}
	const String key = p_key;
	if (!key.begins_with("$")) {
		return false;
	}
	for (const char *mark : ALL) {
		if (key == mark) {
			return true;
		}
	}
	return false;
}

// Whether a real map needs the MAP around it, so that it is not taken for one of the small dictionaries.
inline bool has_mark(const Dictionary &p_map) {
	for (const KeyValue<Variant, Variant> &entry : p_map) {
		if (is_mark(entry.key)) {
			return true;
		}
	}
	return false;
}

} // namespace RONMarks
