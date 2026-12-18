/**************************************************************************/
/*  data_layout.h                                                         */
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

#include "core/io/data_layout_column.h"
#include "core/io/data_mapper_options.h"
#include "core/io/data_result.h"
#include "core/io/resource.h"
#include "core/variant/typed_array.h"

// The names and types of one record (#833): what a file does not hold. Docks and the CSV, INI and XML readers use it to type
// text values. Replaces DataTableSchema without an alias in the data files; a layout file `<name>_data_layout.<ext>` next to the
// data is written by the format module as the record set `columns`.
class DataLayout : public Resource {
	GDCLASS(DataLayout, Resource);

	TypedArray<DataLayoutColumn> columns;
	StringName key_column;

protected:
	static void _bind_methods();

public:
	void set_columns(const TypedArray<DataLayoutColumn> &p_columns);
	TypedArray<DataLayoutColumn> get_columns() const;
	// The column that names the rows of a table (a String or int column); empty = none. The layout holds the name only: DataTable checks it.
	void set_key_column(const StringName &p_column);
	StringName get_key_column() const;

	// The type forms of DataMapper.from_values (no Variant.Type). `options.selection` picks the columns.
	// Null and an error for an unknown type (ERR_INVALID_PARAMETER) or two names that differ only in case (ERR_DUPLICATE_SYMBOL).
	static Ref<DataLayout> create_from_class(const Variant &p_type, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());
	static Ref<DataLayout> create_from_array(const Array &p_array, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());
	static Ref<DataLayout> create_from_record(const Dictionary &p_record);

	// The index of the column called `p_name` in any of the four cases (`grid_size.x` matches `grid_size`), or -1.
	int find_column(const String &p_name) const;
	Ref<DataLayoutColumn> get_column(const String &p_name) const;

	// Types the text values of one record or a list of records. The value of the result is a typed copy; a cell that does not
	// convert keeps its text and adds a warning (variable, first record, count). Error only if `p_values` is no record or list.
	Ref<DataResult> convert_values(const Variant &p_values) const;
};
