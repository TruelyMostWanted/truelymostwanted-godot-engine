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

// The cells of one row, in the order of the cursor's columns. The buffers are reused by every row: a cursor that sets typed
// cells allocates nothing per row but the text of its string cells.
class DataTableRowCapture : public DataTableRowSink {
public:
	LocalVector<StringName> &names;
	LocalVector<Variant> values;
	LocalVector<uint8_t> present;

	virtual int add_column(const StringName &p_name, Variant::Type p_type) override;
	virtual void add_row() override;
	virtual void set_cell(int p_column, const Variant &p_value) override;
	virtual void set_int(int p_column, int64_t p_value) override;
	virtual void set_float(int p_column, double p_value) override;
	virtual void set_bool(int p_column, bool p_value) override;
	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override;

	// Slots for `p_count` columns (the buffers only grow).
	void reserve_columns(uint32_t p_count);
	// The slot of a cell of the current row, marked present.
	Variant &slot(int p_column);

	explicit DataTableRowCapture(LocalVector<StringName> &p_names) :
			names(p_names) {}
};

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
	// The columns so far; a cursor may add columns while reading. Their names, as the keys of the row dictionaries, and
	// the types the cells convert to (the schema, else what the file declares).
	LocalVector<StringName> names;
	LocalVector<Variant> keys;
	LocalVector<Variant::Type> types;
	DataTableRowCapture capture{ names };
	// The absent cells of the columns of the last read_columns().
	Vector<PackedInt64Array> page_absent;

	DataTableRowCursor *_open_cursor();
	void _sync_columns();
	Variant::Type _get_column_type(int p_column) const;
	// The next row into `capture`, converted to the column types unless `p_convert` is false (skipped). A read error closes the
	// reader.
	Error _read_next(bool p_convert);
	// The cells of the row in `capture`.
	Dictionary _get_row() const;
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
	// The column of the row keys (DataTable.key_column) the file declares, or an empty name.
	StringName get_key_column() const { return context.key_column; }
	// -1 if the file does not tell before its end (a streamed .gdtable).
	int64_t get_row_count() const;
	int64_t get_row_index() const { return row_index; }

	// C++ fast path of read_row(): the cells of the next row in buffers that are reused by every row, no Dictionary. The cells
	// are in the order of get_columns(); `r_present` is 0 for a cell the row does not have. Valid until the next read.
	Error read_row_cells(const LocalVector<Variant> *&r_cells, const LocalVector<uint8_t> *&r_present);

	Dictionary read_row();
	TypedArray<Dictionary> read_rows(int p_count);
	Error read_into(Object *p_target);
	// Fills `p_target` with every remaining row (at most `p_count`, -1: all) and calls `p_callback(target)` after each; one
	// object for all rows. The callback returning `true` stops. Returns the rows read.
	int64_t read_each_into(Object *p_target, const Callable &p_callback, int64_t p_count = -1);
	// Reads up to `p_count` rows into one typed array per column (get_columns() order): PackedInt64Array, PackedFloat64Array,
	// PackedByteArray (bool), PackedStringArray, Array (StringName and other types). An absent cell holds the type default.
	Array read_columns(int p_count);
	// The bitmap of the absent cells of a column of the last read_columns(): bit `row` of word `row / 64`. Empty if all present.
	PackedInt64Array get_absent_cells(int p_column) const;
	Error seek_row(int64_t p_row);

	~DataTableReader();
};
