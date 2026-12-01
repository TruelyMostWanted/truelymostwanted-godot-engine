/**************************************************************************/
/*  data_rows_bench.h                                                     */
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

#ifdef TOOLS_ENABLED

#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/variant/array.h"

// #588 bench only (editor builds, never documented or shipped): loads the rows of a table file into objects of a user
// class through a DataTableRowSink that writes every cell with Object::set(), to size the parse, object creation and set() shares.
class DataTableRowSink;

class DataRowsBench : public RefCounted {
	GDCLASS(DataRowsBench, RefCounted);

protected:
	static void _bind_methods();

public:
	// Reads the file into the sink (friend of DataTable for its private reader).
	static Error read_file(const String &p_path, const Dictionary &p_expected_columns, DataTableRowSink &r_sink);
	// Parses the file and counts a checksum; no object is created.
	static int64_t parse_only(const String &p_path, const Variant &p_row_class);
	// One new object per row, returned in an Array typed with the class.
	static Array load_objects(const String &p_path, const Variant &p_row_class);
	// One reused object; returns the checksum.
	static int64_t iterate(const String &p_path, const Variant &p_row_class);
};

// Native bench row with the 10 fields of the #471 Item (the upper bound of a class without a script).
class BenchRow : public Resource {
	GDCLASS(BenchRow, Resource);

	int64_t id = 0;
	String name;
	String description;
	int64_t item_level = 0;
	int64_t buy_price = 0;
	int64_t sell_price = 0;
	int64_t required_level = 0;
	int64_t item_type = 0;
	int64_t rarity = 0;
	int64_t max_stack_size = 0;

protected:
	static void _bind_methods();

public:
#define BENCH_ROW_PROPERTY(m_type, m_name, m_member) \
	void set_##m_name(m_type p_value) { \
		m_member = p_value; \
	} \
	m_type get_##m_name() const { \
		return m_member; \
	}
	BENCH_ROW_PROPERTY(int64_t, id, id)
	BENCH_ROW_PROPERTY(const String &, item_name, name)
	BENCH_ROW_PROPERTY(const String &, description, description)
	BENCH_ROW_PROPERTY(int64_t, item_level, item_level)
	BENCH_ROW_PROPERTY(int64_t, buy_price, buy_price)
	BENCH_ROW_PROPERTY(int64_t, sell_price, sell_price)
	BENCH_ROW_PROPERTY(int64_t, required_level, required_level)
	BENCH_ROW_PROPERTY(int64_t, item_type, item_type)
	BENCH_ROW_PROPERTY(int64_t, rarity, rarity)
	BENCH_ROW_PROPERTY(int64_t, max_stack_size, max_stack_size)
#undef BENCH_ROW_PROPERTY
};

#endif // TOOLS_ENABLED
