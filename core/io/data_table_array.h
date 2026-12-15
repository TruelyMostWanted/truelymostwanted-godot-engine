/**************************************************************************/
/*  data_table_array.h                                                    */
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

#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/variant/array.h"

// Finds the elements of a typed array of objects by the value of one property (the key column, #552), for the arrays
// DataTable.fill_array() fills (#590). The index is built on the first lookup.
class DataTableArrayIndex : public RefCounted {
	GDCLASS(DataTableArrayIndex, RefCounted);

	Array array;
	StringName key_column;
	StringName key_property; // The declared name of the key column in the elements (`ItemId` for `item_id`).
	HashMap<String, int> index;
	bool built = false;
	int built_size = 0;

	void _build();
	int _find(const String &p_key);

protected:
	static void _bind_methods();

public:
	// `p_key_column` empty: the key column of the schema of the array's class.
	static Ref<DataTableArrayIndex> create(const Array &p_array, const StringName &p_key_column = StringName());

	StringName get_key_column() const { return key_column; }
	// The first element whose key column equals `p_key` (compared as text), or null.
	Variant get_by_key(const Variant &p_key);
	bool has_key(const Variant &p_key);
	// Forgets the index; the next lookup builds it again. A lookup also rebuilds it once when the array changed.
	void rebuild() { built = false; }
};
