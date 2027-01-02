/**************************************************************************/
/*  data_table.h                                                          */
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
#include "core/io/data_mapper_options.h"
#include "core/io/data_result.h"
#include "core/io/data_table_codec.h"
#include "core/io/resource.h"
#include "core/string/string_column.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

// A table whose columns are the columns of a DataLayout. Cells are stored per column (Structure of Arrays): a
// packed array for int, float and bool columns, one UTF-8 buffer plus offsets (StringColumn) for String and
// StringName columns, a Variant array for every other type. A cell that a row does not have is absent (not null); a
// column marks absent cells with one bit per row, allocated with its first absent cell.
struct DataTableChunk;
struct DataTableRowBatch;
class DataOperation;

class DataTable : public Resource {
	GDCLASS(DataTable, Resource);
	friend class DataOperation; // Applies and reverts its edits through the storage functions below.

public:
	enum SortOrder {
		SORT_ORDER_ASCENDING,
		SORT_ORDER_DESCENDING,
	};

	// The file formats of table data, such as for DataSyntaxHighlighter. The numbers of the others stayed when 6, the .gdtable
	// format, was removed (#915). 8 is for TOON (#3191).
	enum Format {
		FORMAT_JSON,
		FORMAT_CSV,
		FORMAT_INI,
		FORMAT_XML,
		FORMAT_YAML,
		FORMAT_TOML,
		FORMAT_SQLITE = 7,
		FORMAT_TOON = 8,
		FORMAT_RON = 9,
		FORMAT_MAX,
	};

private:
	static inline HashMap<String, DataTableRowCursorOpen> row_cursors;

	struct Column {
		Ref<DataLayoutColumn> field;
		Variant::Type type = Variant::NIL;
		Vector<int64_t> ints;
		Vector<double> floats;
		StringColumn texts; // STRING and STRING_NAME.
		Vector<uint8_t> bools;
		Vector<Variant> values;
		LocalVector<uint64_t> absent_bits;
		int absent_count = 0;

		// Calls `p_function` with the array that stores the cells of this column type.
		template <typename F>
		void visit(F &&p_function) {
			switch (type) {
				case Variant::INT:
					p_function(ints);
					break;
				case Variant::FLOAT:
					p_function(floats);
					break;
				case Variant::STRING:
				case Variant::STRING_NAME:
					p_function(texts);
					break;
				case Variant::BOOL:
					p_function(bools);
					break;
				default:
					p_function(values);
					break;
			}
		}
		Variant get(int p_row) const;
		void set(int p_row, const Variant &p_value);
		Variant get_data() const;

		// For find_row(), without a copy of the cell where its type allows it. The keys have the type of the column.
		uint32_t hash_key(const Variant &p_key) const;
		bool has_key(int p_row, const Variant &p_key) const; // If the cell is the key, as in a HashMap: no int is a float.
	};

	// The present cells of one column, kept while the column is rebuilt.
	struct ColumnCells {
		StringName name;
		Ref<DataLayoutColumn> field;
		LocalVector<int32_t> rows;
		LocalVector<Variant> values;
		bool restored = false;
	};

	Ref<DataLayout> layout;
	StringName table_name;
	StringName row_name;
	LocalVector<Column> columns;
	int row_count = 0;
	bool updating_layout = false;
	// A matrix (create_matrix()): set_value() adds an unknown column of `matrix_type`. Not saved.
	bool matrix = false;
	Variant::Type matrix_type = Variant::NIL;
	// find_row(): the first row of each key + 1, at the hash of the key or in the next free place (0: free, -1: a removed row);
	// the key itself is read from its column. The next search enters new rows at the end, removed ones are taken out. Dropped
	// (also with blocked signals) when an entered key, the order or the columns change, kept when other cells change. Not
	// thread-safe.
	mutable LocalVector<int32_t> key_rows;
	mutable int key_rows_column = -1; // The column whose keys it holds; -1 if there is none.
	mutable int key_rows_count = 0; // The rows before this one are entered.
	mutable int key_rows_straight = 0; // The rows before this one have int keys without a gap (first key + row) and no place.
	mutable uint32_t key_rows_used = 0; // The places that are not free, those of removed rows too.
	mutable int key_rows_removals = 0; // The passes over the list for removed rows since the last search.
	mutable bool key_rows_repeated = false; // A key was there twice: a removed row can make a later one the first.
	bool load_running = false; // A DataTableLoadTask fills the table: apply_operation() returns ERR_BUSY.

	void _key_rows_changed() const;
	int _find_key(const Column &p_column, const Variant &p_key, uint32_t &r_place) const;
	void _enter_keys(int p_column) const;
	void _layout_changed();
	void _field_changed();
	void _watch_field(const Ref<DataLayoutColumn> &p_field, bool p_watch);
	void _insert_field(int p_column, const Ref<DataLayoutColumn> &p_field);
	Ref<DataResult> _sync_columns(bool p_layout_changed = false);
	ColumnCells _take_cells(int p_column) const;
	void _restore_cells(int p_column, const ColumnCells &p_cells, PackedStringArray &r_misfits);
	bool _write_row(int p_row, const Dictionary &p_values, bool p_erase_missing);
	void _emit_columns_changed();
	void _set_data(const Array &p_data);
	Array _get_data() const;
	void _compact_texts();
	// The table's own schema before a change that only this table should see: created if none, a shared saved schema is
	// duplicated first (as _duplicate()).
	void _own_layout();

	// Storage: the cells are kept in memory. Indices are checked before; _set_cell() gets a value of the column type;
	// _insert_rows() and _insert_column() add absent cells; the column of _insert_column() and _remove_column()
	// is already (still) in columns and the schema.
	int _get_row_count() const;
	Variant _get_cell(int p_row, int p_column) const;
	bool _has_cell(int p_row, int p_column) const;
	void _set_cell(int p_row, int p_column, const Variant &p_value);
	void _erase_cell(int p_row, int p_column);
	void _insert_rows(int p_row, int p_count);
	void _remove_rows(int p_row, int p_count);
	void _insert_column(int p_column);
	void _remove_column(int p_column);

protected:
	static void _bind_methods();
	virtual Ref<Resource> _duplicate(const DuplicateParams &p_params) const override;

public:
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const { return layout; }
	void set_table_name(const StringName &p_name);
	StringName get_table_name() const { return table_name; }
	void set_row_name(const StringName &p_name);
	StringName get_row_name() const { return row_name; }

	// The columns of the layout (a copy of the list); setting them keeps the cells of columns whose name survives.
	void set_columns(const TypedArray<DataLayoutColumn> &p_columns);
	TypedArray<DataLayoutColumn> get_columns() const;
	int get_column_count() const { return columns.size(); }
	StringName get_column_name(int p_column) const;
	Variant::Type get_column_type(int p_column) const;
	int find_column(const StringName &p_name) const;
	void add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL, int p_at = -1);
	// Name -> Variant.Type, appended in order; nothing is added if one of them fails.
	void add_columns(const Dictionary &p_columns);
	Dictionary get_column_types() const;
	void remove_column(int p_column);
	void rename_column(int p_column, const StringName &p_name);
	// Converts the cells with DataLayoutColumn.coerce(); cells that do not convert become absent and are reported.
	Ref<DataResult> set_column_type(int p_column, Variant::Type p_type);

	int get_row_count() const;
	void add_row(const Dictionary &p_values = Dictionary());
	void add_rows(const TypedArray<Dictionary> &p_rows);
	void insert_row(int p_row, const Dictionary &p_values = Dictionary());
	void insert_rows(int p_at, const TypedArray<Dictionary> &p_rows);
	// C++ (DataTableReader::append_chunk()): appends the rows of a chunk, column by column (`p_columns`: the table column
	// of each chunk column, -1 leaves it out), with one rows_inserted.
	void append_chunk(const DataTableChunk &p_chunk, const LocalVector<int> &p_columns);
	// C++ (DataTableReader::read_rows()): the same for typed cells, a column of the same type is copied as a whole.
	void append_batch(const DataTableRowBatch &p_batch, const LocalVector<int> &p_columns);
	void remove_rows(int p_row, int p_count = 1);
	void clear_rows();
	Dictionary get_row(int p_row) const;
	void set_row(int p_row, const Dictionary &p_values);
	// All rows as records (absent cells are missing keys); setting them replaces every row.
	void set_rows(const TypedArray<Dictionary> &p_rows);
	TypedArray<Dictionary> get_rows() const;

	Variant get_cell(int p_row, int p_column) const;
	void set_cell(int p_row, int p_column, const Variant &p_value);
	bool has_cell(int p_row, int p_column) const;
	void erase_cell(int p_row, int p_column);
	Variant get_column_values(int p_column) const;
	// The absent cells of a column as a bitmap (bit `row` of word `row / 64`); empty if every cell is present.
	PackedInt64Array get_absent_cells(int p_column) const;
	// Replaces all cells of a column with a typed array (PackedInt64Array for INT, PackedFloat64Array, PackedByteArray for BOOL,
	// PackedStringArray, else Array); `p_absent` (the bitmap of get_absent_cells()) marks the cells without a value. A table
	// without rows takes its rows from the array.
	Error set_column_values(int p_column, const Variant &p_values, const PackedInt64Array &p_absent = PackedInt64Array());

	PackedInt32Array find_rows(int p_column, const Variant &p_value) const;
	// The first row whose cell in the schema's key_column is `p_key`, or -1.
	int find_row(const Variant &p_key) const;
	// The key column (row header): a proxy to the schema's key_column. String (StringName, untyped) or int columns only.
	void set_key_column(const StringName &p_column);
	StringName get_key_column() const;
	// ConfigFile-like access by row key and column name; the key converts to the key column type (`3` and `"3"` find the same row).
	Variant get_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_default = Variant()) const;
	// A new key adds a row; an unknown column is added with the template type in a matrix (EXTRA_COLUMN_POLICY_MATCH_TEMPLATE).
	void set_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_value);
	bool has_value(const Variant &p_row_key, const StringName &p_column) const;
	// A keyed table with one column of `p_type` per column key; the schema adds further columns of that type.
	static Ref<DataTable> create_matrix(const Array &p_row_keys, const PackedStringArray &p_column_keys, Variant::Type p_type, const Variant &p_default = Variant(), const StringName &p_key_column = StringName(), Variant::Type p_key_type = Variant::STRING);
	static bool is_key_type(Variant::Type p_type) { return p_type == Variant::STRING || p_type == Variant::STRING_NAME || p_type == Variant::INT || p_type == Variant::NIL; }
	// The table rows in the order of `p_column`, without changing the data (for views that sort).
	PackedInt32Array get_sorted_rows(int p_column, SortOrder p_order = SORT_ORDER_ASCENDING) const;
	void sort_rows(int p_column, SortOrder p_order = SORT_ORDER_ASCENDING);
	// Edits that can be undone (DataOperation): apply also redoes, revert undoes the last applied operation (LIFO).
	Error apply_operation(const Ref<DataOperation> &p_operation);
	Error revert_operation(const Ref<DataOperation> &p_operation);
	// C++ (DataTableLoadTask): the table is being filled; operations are refused until it ends.
	void set_load_running(bool p_running) { load_running = p_running; }
	Ref<DataResult> validate() const;

	static Ref<DataTable> create_from_records(const Array &p_records);

	// Arrays: a typed array of resources (RefCounted classes, scripts) gives one column per stored property, an
	// Array[Dictionary] or untyped array is a list of records. A schema overrides the columns of the class.
	// `p_options` chooses the columns (`selection.properties`) and the case of their names (`name_case`).
	static Ref<DataTable> create_from_array(const Array &p_array, const Ref<DataLayout> &p_layout = Ref<DataLayout>(), const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());
	// Clears `p_target` and adds one element per row. Absent cells keep the default of the property.
	Error fill_array(Array p_target) const;

	// C++ only: why a file of the removed .gdtable format does not open (#915); empty for every other file.
	static String get_removed_format_error(const String &p_path);
	// Row cursors (C++ only): `p_endings` is comma separated ("csv,tsv"). The module that reads a file type registers its
	// opener at initialization and removes it at uninitialization; DataTableReader opens the file through it.
	static void register_row_cursor(const String &p_endings, DataTableRowCursorOpen p_open);
	static void unregister_row_cursor(const String &p_endings);
	// The opener of the file ending of `p_path`, or null.
	static DataTableRowCursorOpen get_row_cursor_opener(const String &p_path);
	// The layout column of a file column by its exact name, or -1 (C++ only). DataLayout::find_column() also matches
	// "HP" and "hp", "pos.x" and "pos"; a file may hold both as columns of their own types.
	static int find_layout_column(const Ref<DataLayout> &p_layout, const String &p_name);
	// The value as cell text: numbers, bools and strings plainly, other types with var_to_str().
	static String value_to_text(const Variant &p_value);
	// Converts `p_value` to `p_type` if it has that type, is text of that type, or is a compatible number or
	// array (an int field takes a float without fraction, as JSON numbers are floats). NIL = any type.
	static bool coerce(Variant::Type p_type, const Variant &p_value, Variant &r_value);
	static bool text_to_type(Variant::Type p_type, const String &p_text, Variant &r_value);
	static bool is_data_type(Variant::Type p_type);
	// A value as a cell of a column of `p_type` (set_cell() rules); false if it does not convert.
	static bool convert_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value);
	// A cell a row cursor read, as a cell of a column of `p_type`; false if it does not convert. A cell text of a Variant column
	// (NIL) becomes the type of its literal with `p_infer` (`7` an int), else stays text. Used by DataTableReader.
	static bool convert_read_cell(Variant::Type p_type, const Variant &p_value, bool p_text, bool p_infer, Variant &r_value);
	// The type of a column of cell texts as a reader infers it: INT, FLOAT or BOOL when every text is that
	// literal (INT and FLOAT make FLOAT), else STRING. Used by the Tree dock for XML attributes (#729).
	static Variant::Type infer_text_type(const LocalVector<Variant> &p_texts);

	DataTable();
};

VARIANT_ENUM_CAST(DataTable::SortOrder);
VARIANT_ENUM_CAST(DataTable::Format);
