/**************************************************************************/
/*  test_data_table_files.h                                               */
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

#include "core/io/data_table.h"
#include "core/io/data_table_reader.h"

namespace TestDataTableFiles {

// A layout of the columns of a Dictionary: name -> Variant.Type.
inline Ref<DataLayout> layout_from_types(const Dictionary &p_types) {
	TypedArray<DataLayoutColumn> columns;
	for (const KeyValue<Variant, Variant> &entry : p_types) {
		Ref<DataLayoutColumn> column;
		column.instantiate();
		column->set_name(entry.key);
		column->set_value_type(Variant::Type(int(entry.value)));
		columns.push_back(column);
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(columns);
	return layout;
}

// Reads a .gdtable or SQLite file into a table (the entry point of the resource loader); null on an error.
inline Ref<DataTable> load_table(const String &p_path, const Ref<DataLayout> &p_layout = Ref<DataLayout>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>()) {
	Ref<DataTable> table;
	table.instantiate();
	if (p_layout.is_valid()) {
		table->set_layout(p_layout);
	}
	if (table->load(p_path, p_options) != OK) {
		return Ref<DataTable>();
	}
	return table;
}

// Reads a CSV, JSON, .gdtable or SQLite file through its row cursor into a table; null on an error.
inline Ref<DataTable> read_table(const String &p_path, const Ref<DataLayout> &p_layout = Ref<DataLayout>()) {
	Ref<DataTableReader> reader;
	reader.instantiate();
	if (reader->open(p_path, p_layout) != OK) {
		return Ref<DataTable>();
	}
	Ref<DataTable> table;
	table.instantiate();
	if (p_layout.is_valid()) {
		table->set_layout(p_layout);
	}
	while (!reader->is_eof()) {
		const Error err = reader->read_rows(table, 4096);
		if (err != OK && err != ERR_FILE_EOF) {
			return Ref<DataTable>();
		}
	}
	return table;
}

} // namespace TestDataTableFiles
