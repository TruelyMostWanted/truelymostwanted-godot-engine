/**************************************************************************/
/*  data_table_reader.h                                                   */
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

#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_schema.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// Reads a table file row by row. BINARY, CSV and SQLite stream from the file (memory bounded by a row and the read
// buffer); the other formats are parsed once and iterated. Not a Resource.
class DataTableReader : public RefCounted {
	GDCLASS(DataTableReader, RefCounted);

	// The row source behind the reader: a codec cursor (DataTableCodec::open_cursor), the CSV cursor or the whole table.
	DataTableRowCursor *cursor = nullptr;
	DataTableCodecContext context;
	String path;
	Ref<DataTableSchema> schema;
	// The conversion of the read cells (the codec flags, like DataTable::load()).
	bool text_cells = false;
	bool float_numbers = false;
	int64_t row_index = 0;
	// The column names so far; a cursor may add columns while reading.
	LocalVector<StringName> names;

	DataTableRowCursor *_open_cursor();
	void _sync_columns();
	Variant::Type _get_column_type(int p_column) const;
	// The next row; a null row skips it. A read error closes the reader.
	Error _read_next(Dictionary *r_row);
	// Opens the cursor again and reads forward to `p_row` (cursors that cannot seek).
	Error _skip_to(int64_t p_row);

protected:
	static void _bind_methods();

public:
	Error open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>());
	void close();
	bool is_open() const { return cursor != nullptr; }
	bool is_eof() const;

	TypedArray<DataTableColumn> get_columns() const;
	// -1 if the file does not tell before its end (a streamed .gdtable).
	int64_t get_row_count() const;
	int64_t get_row_index() const { return row_index; }

	Dictionary read_row();
	TypedArray<Dictionary> read_rows(int p_count);
	Error read_into(Object *p_target);
	Error seek_row(int64_t p_row);

	~DataTableReader();
};
