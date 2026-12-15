/**************************************************************************/
/*  property_filter.h                                                     */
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

#include "core/io/serializer_options.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// Chooses the properties of a table or a file from the `property_filter` of a SerializerOptions (#611).
// Entries are `prefix:value`; no prefix means `p:`.
// - `p:visible`: one property; `p:data.price` a property of a nested resource.
// - `c:Control`: every property the class itself declares (ClassDB without inheritance; script classes by `class_name`).
// - `t:Color`: every property of that Variant type.
// Only the given properties are considered; an unknown entry gives one warning.
class PropertyFilter {
public:
	struct Property {
		String name;
		Variant::Type type = Variant::NIL;
	};

	// With FILTER_INCLUDE_ONLY, `r_columns` are the matches in filter order (a name appears once, at its first position; dotted
	// paths stay). With FILTER_EXCLUDE, `r_columns` are the properties of `p_available` without the matches, in their order,
	// and `r_excluded` holds the matches including dotted paths (to leave out fields of nested resources). Returns false if the
	// filter is empty: all properties, nothing done.
	static bool select(const LocalVector<Property> &p_available, const PackedStringArray &p_filter, SerializerOptions::FilterRule p_mode, LocalVector<String> &r_columns, HashSet<String> &r_excluded);

	// The prefix (`p`, `c` or `t`; `p` if there is none) and the trimmed value of a filter entry.
	static void split_entry(const String &p_entry, String &r_prefix, String &r_value);
	// Whether the entry matches anything of a node set: `p:` needs a stored property in `p_stored` (its first path segment),
	// `c:` an existing class, `t:` a Variant type. Nothing is printed, unlike select().
	static bool is_entry_valid(const String &p_entry, const HashSet<String> &p_stored);

	// The properties a class declares itself (`c:`), in declaration order. False if there is no such class.
	static bool get_declared_properties(const String &p_class, LocalVector<String> &r_names);
};
