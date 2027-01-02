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

#include "core/io/data_layout.h"
#include "core/io/data_layout_column.h"
#include "core/io/data_table_codec.h"
#include "core/object/ref_counted.h"
#include "core/string/string_column.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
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

class DataTable;

// Rows read without touching an Object (DataTableLoadTask reads one on a worker): the converted cells per reader column
// (plain Variants, no Objects) and whether each cell is present. The buffers are reused by the next chunk.
struct DataTableChunk {
	struct Cells {
		LocalVector<Variant> values;
		LocalVector<uint8_t> present;
	};
	LocalVector<Cells> columns;
	int rows = 0;
	void clear();
};

// The rows of one read_rows() step: the converted cells per reader column in the array of their type, as DataTable stores
// them. A column whose cells have different or other types keeps them as Variants.
struct DataTableRowBatch {
	struct Cells {
		// INT, FLOAT, BOOL or STRING: the array that holds the cells. NIL: `values`. VARIANT_MAX: no cell yet.
		Variant::Type type = Variant::VARIANT_MAX;
		LocalVector<int64_t> ints;
		LocalVector<double> floats;
		LocalVector<uint8_t> bools;
		StringColumn texts;
		LocalVector<Variant> values;
		LocalVector<uint8_t> present; // One per row so far, also the size of the array in use.

		bool is_typed() const { return type != Variant::NIL && type != Variant::VARIANT_MAX; }
		Variant get(uint32_t p_row) const;
		// Sets the cell of `p_row`, the last row so far or a later one.
		void set(uint32_t p_row, const Variant &p_value);
		void set_text(uint32_t p_row, const char *p_utf8, uint32_t p_length);
		// Cuts the rows from `p_rows` on, or adds rows without a cell.
		void resize(uint32_t p_rows);

	private:
		void _resize_cells(uint32_t p_rows);
		// Ready for a cell of `p_type` in `p_row`: false if it goes into `values`.
		bool _start(uint32_t p_row, Variant::Type p_type);
	};
	LocalVector<Cells> columns;
	int rows = 0;
};

// Reads a table file row by row. CSV, JSON, SQLite and Parquet stream from the file (memory bounded by a row and the read
// buffer); a JSON file with an object at the top is parsed once and iterated. Not a Resource.
class DataTableReader : public RefCounted {
	GDCLASS(DataTableReader, RefCounted);

	// The row source behind the reader: a row cursor (DataTable::register_row_cursor()).
	DataTableRowCursor *cursor = nullptr;
	DataTableCodecContext context;
	String path;
	Ref<DataLayout> layout;
	// The conversion of the read cells (the flags of the cursor).
	bool text_cells = false;
	bool float_numbers = false;
	bool warnings_enabled = true;
	int64_t row_index = 0;
	bool file_changed = false; // Of the cursor a read error closed.
	bool unnamed_column = false; // The file has an empty column name or key: no table can hold it, its cells are left out.
	// The columns so far; a cursor may add columns while reading. Their names, as the keys of the row dictionaries, and
	// the types the cells convert to (the layout, else what the file declares).
	LocalVector<StringName> names;
	// The columns as properties of the objects read_object() and read_each_into() fill; looked up once per class and column.
	LocalVector<StringName> target_columns;
	LocalVector<StringName> target_properties;
	LocalVector<uint8_t> refused_texts; // Per column of the last row: the cell is absent, its text did not convert to the column type.
	LocalVector<Dictionary> target_enums; // Name to value of an enum property (ResourceTreeMapper::get_enum_cell_values()).
	StringName target_class;
	ObjectID target_script;
	LocalVector<Variant> keys;
	LocalVector<Variant::Type> types;
	DataTableRowCapture capture{ names };
	// The running type of each column over the rows read so far (widened INT -> FLOAT -> STRING, else NIL); VARIANT_MAX
	// before the first cell. `applied_types` is what append_chunk() has given the table's columns.
	LocalVector<Variant::Type> running_types;
	LocalVector<Variant::Type> applied_types;
	// The absent cells of the columns of the last read_columns().
	Vector<PackedInt64Array> page_absent;

	class BatchSink; // The rows of a cursor into a DataTableRowBatch.

	DataTableRowCursor *_open_cursor();
	void _sync_columns();
	bool _is_left_out(int p_column) const { return unnamed_column && names[p_column] == StringName(); }
	Variant::Type _get_column_type(int p_column) const;
	// The next row of the cursor into `r_sink`. A read error closes the reader.
	Error _read_cursor_row(DataTableRowSink &r_sink);
	// The cell as a cell of its column; false if it does not convert.
	bool _convert_cell(int p_column, Variant &r_cell) const;
	// The table column of each of the first `p_count` reader columns, added or retyped to its running type; -1 without a name.
	void _prepare_columns(const Ref<DataTable> &p_table, uint32_t p_count, LocalVector<int> &r_columns);
	Error _read_batch(DataTableRowBatch &r_batch, int p_max_rows, uint64_t p_max_usec);
	// The next row into `capture`, converted to the column types unless `p_convert` is false (skipped). A read error closes the
	// reader.
	Error _read_next(bool p_convert);
	void _find_target_properties(Object *p_target);
	void _leave_out_second_name(const Object *p_target, uint32_t p_column);
	// Sets the property of a cell; an enum also by its name, as DataTable.fill_array() and the deserializers do. False for an
	// absent cell.
	bool _set_target(Object *p_target, uint32_t p_column) const;
	// The cells of the row in `capture`.
	Dictionary _get_row() const;
	// Opens the cursor again and reads forward to `p_row` (cursors that cannot seek).
	Error _skip_to(int64_t p_row);

protected:
	static void _bind_methods();

public:
	Error open(const String &p_path, const Ref<DataLayout> &p_layout = Ref<DataLayout>());
	// C++ only: false when the same file was opened before, so open() does not print the same warning again.
	void set_warnings_enabled(bool p_enabled) { warnings_enabled = p_enabled; }
	// C++ only: whether the rows so far have cells without a column name, and the warning about them (open() to close() prints one).
	bool has_unnamed_column() const { return unnamed_column; }
	void warn_unnamed_column() const;
	void close();
	bool is_open() const { return cursor != nullptr; }
	bool is_eof() const;
	// C++ only: closes the file between two reads if the format can (Parquet), so others can replace or delete it.
	void release_file();
	// C++ only: the file was replaced or deleted after release_file(). Its rows are not read any more; open() reads the new file.
	bool is_file_changed() const { return cursor ? cursor->is_file_changed() : file_changed; }

	// C++ only: why the last open() or read failed (`Line 12: ...`), also after the error closed the reader.
	String get_error_message() const { return context.error; }

	TypedArray<DataLayoutColumn> get_columns() const;
	// The column of the row keys (DataTable.key_column) the file declares, or an empty name.
	StringName get_key_column() const { return context.key_column; }
	// -1 if the file does not tell before its end (a CSV or JSON file).
	int64_t get_row_count() const;
	int64_t get_row_index() const { return row_index; }

	// C++ fast path of read_row(): the cells of the next row in buffers that are reused by every row, no Dictionary. The cells
	// are in the order of get_columns(); `r_present` is 0 for a cell the row does not have. Valid until the next read.
	Error read_row_cells(const LocalVector<Variant> *&r_cells, const LocalVector<uint8_t> *&r_present);

	// The bytes of the file read so far, -1 if the format does not tell (parsed once, SQLite).
	int64_t get_byte_position() const;
	// The wider of two cell types: INT and FLOAT give FLOAT, a number or bool and STRING give STRING, others NIL.
	// VARIANT_MAX stands for "no cell yet".
	static Variant::Type widen_type(Variant::Type p_a, Variant::Type p_b);

	// Reads up to `p_max_rows` rows into `r_chunk` (cleared first), stopping after `p_max_usec` (0: no limit) or when
	// `p_cancel` is set (checked every 256 rows). Touches only the reader: safe on a worker that owns it. OK = more rows,
	// ERR_FILE_EOF = the end was reached (the chunk may still hold rows).
	Error read_chunk(DataTableChunk &r_chunk, int p_max_rows, uint64_t p_max_usec = 0, const SafeFlag *p_cancel = nullptr);
	// Main thread: appends the chunk to `p_table`, adding the columns it lacks and widening a column whose running type
	// grew (one columns_changed) before the rows are appended (one rows_inserted).
	void append_chunk(const Ref<DataTable> &p_table, const DataTableChunk &p_chunk);

	Dictionary read_row();
	Error read_rows(const Ref<DataTable> &p_table, int p_max_rows = 4096, int p_max_usec = 0);
	Error read_object(Object *p_target);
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
