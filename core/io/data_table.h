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

#include "core/io/data_table_codec.h"
#include "core/io/data_table_schema.h"
#include "core/io/resource.h"
#include "core/string/string_column.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

// A table whose columns are the columns of a DataTableSchema. Cells are stored per column (Structure of Arrays): a
// packed array for int, float and bool columns, one UTF-8 buffer plus offsets (StringColumn) for String and
// StringName columns, a Variant array for every other type. A cell that a row does not have is absent (not null); a
// column marks absent cells with one bit per row, allocated with its first absent cell.
struct DataTableChunk;
class DataOperation;
class Node;

class DataTable : public Resource {
	GDCLASS(DataTable, Resource);
	friend class DataOperation; // Applies and reverts its edits through the storage functions below.

public:
	enum SortOrder {
		SORT_ORDER_ASCENDING,
		SORT_ORDER_DESCENDING,
	};

	// The file formats of to_text(), load() and save(): one codec each (DataTableCodec), registered by core and the
	// modules (YAML, TOML, SQLite).
	enum Format {
		FORMAT_JSON,
		FORMAT_CSV,
		FORMAT_INI,
		FORMAT_XML,
		FORMAT_YAML,
		FORMAT_TOML,
		FORMAT_BINARY,
		FORMAT_SQLITE,
		FORMAT_MAX,
	};

private:
	class RowSink;
	class RowSource;

	static inline DataTableCodec codecs[FORMAT_MAX];
	static void _register_core_codecs();
	static void _register_binary_codec();
	static DataTableCodecContext _make_context(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format = Ref<Resource>());
	// Replaces the columns and rows with the rows read into `p_sink`; `p_hint` gives the types of matching columns.
	// Moves the dense cells of a sink column into the table column of the same type.
	void _take_dense_cells(int p_column, RowSink &p_sink, int p_rows);
	void _take_rows(RowSink &p_sink, const DataTableCodec &p_codec, const Ref<DataTableSchema> &p_hint, const DataTableCodecContext &p_context);
	static Ref<DataTable> _create_from(const Variant &p_input, Format p_format, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format, const StringName &p_table_name = StringName());
	// The file of `p_path` through its codec (the format from the extension); used by load()/save() and the array functions.
	static Error _read_file(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink, const DataTableCodec *&r_codec);
	// The reason of the last failed file read of this thread (C++ only); the editor shows it when a file does not open.
	static inline thread_local String last_load_error;
	static Error _write_file(const String &p_path, DataTableCodecContext &r_context, const DataTableRowSource &p_source);

	struct Column {
		Ref<DataTableColumn> field;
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
	};

	// The present cells of one column, kept while the column is rebuilt.
	struct ColumnCells {
		StringName name;
		Ref<DataTableColumn> field;
		LocalVector<int32_t> rows;
		LocalVector<Variant> values;
		bool restored = false;
	};

	Ref<DataTableSchema> schema;
	StringName table_name;
	StringName row_name;
	LocalVector<Column> columns;
	int row_count = 0;
	bool updating_schema = false;
	// find_row(): the row of each key, built on first use and dropped by every mutator (also with blocked signals) and by every change signal. Not thread-safe.
	mutable HashMap<Variant, int> key_rows;
	mutable bool key_rows_valid = false;
	bool load_running = false; // A DataTableLoadTask fills the table: apply_operation() returns ERR_BUSY.

	void _key_rows_changed();
	void _schema_changed();
	void _field_changed();
	void _watch_field(const Ref<DataTableColumn> &p_field, bool p_watch);
	void _insert_field(int p_column, const Ref<DataTableColumn> &p_field);
	Ref<DataTableValidation> _sync_columns();
	ColumnCells _take_cells(int p_column) const;
	void _restore_cells(int p_column, const ColumnCells &p_cells, DataTableValidation *r_validation);
	bool _write_row(int p_row, const Dictionary &p_values, bool p_erase_missing);
	void _emit_columns_changed();
	void _set_data(const Array &p_data);
	Array _get_data() const;
	void _compact_texts();
	// The table's own schema before a change that only this table should see: created if none, a shared saved schema is
	// duplicated first (as _duplicate()).
	void _own_schema();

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
	static void _bind_node_methods(); // data_table_nodes.cpp: the bindings that name Node (#614).
	// A table of create_from_nodes() with Dictionary cells, as dotted columns for a CSV file (nested_mode DEFAULT writes
	// flat there); null if the table or the options need no change.
	Ref<DataTable> _get_flat_node_table(Format p_format, const Ref<SerializerOptions> &p_options) const;
	virtual Ref<Resource> _duplicate(const DuplicateParams &p_params) const override;

public:
	void set_schema(const Ref<DataTableSchema> &p_schema);
	Ref<DataTableSchema> get_schema() const { return schema; }
	void set_table_name(const StringName &p_name);
	StringName get_table_name() const { return table_name; }
	void set_row_name(const StringName &p_name);
	StringName get_row_name() const { return row_name; }

	// The columns of the schema (a copy of the list); setting them keeps the cells of columns whose name survives.
	void set_columns(const TypedArray<DataTableColumn> &p_columns);
	TypedArray<DataTableColumn> get_columns() const;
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
	// Converts the cells with DataTableColumn.coerce(); cells that do not convert become absent and are reported.
	Ref<DataTableValidation> set_column_type(int p_column, Variant::Type p_type);

	int get_row_count() const;
	void add_row(const Dictionary &p_values = Dictionary());
	void add_rows(const TypedArray<Dictionary> &p_rows);
	void insert_row(int p_row, const Dictionary &p_values = Dictionary());
	void insert_rows(int p_at, const TypedArray<Dictionary> &p_rows);
	// C++ (DataTableReader::append_chunk()): appends the rows of a chunk, column by column (`p_columns`: the table column
	// of each chunk column), with one rows_inserted.
	void append_chunk(const DataTableChunk &p_chunk, const LocalVector<int> &p_columns);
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
	// C++: a copy for a background save (EditorDataFile): packed columns are shared until one side writes, text
	// columns and the fields are copied, so edits of this table during the save do not reach the copy.
	Ref<DataTable> create_snapshot() const;
	Ref<DataTableValidation> validate(const Ref<DataTableValidationOptions> &p_options = Ref<DataTableValidationOptions>()) const;

	static Ref<DataTable> create_from_records(const Array &p_records);

	// Arrays: a typed array of resources (RefCounted classes, scripts) gives one column per stored property, an
	// Array[Dictionary] or untyped array is a list of records. A schema overrides the columns of the class.
	// `p_options` chooses the properties (`property_filter`, `filter_mode`) and how nested resources become cells (`nested_mode`).
	static Ref<DataTable> create_from_array(const Array &p_array, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	// Clears `p_target` and adds one element per row. Absent cells keep the default of the property.
	Error fill_array(Array p_target) const;
	// Like save() and load_table() + fill_array(), without the intermediate table.
	static Error save_array(const Array &p_array, const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>());
	static Error load_array(const String &p_path, Array p_target, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<DataTableValidation> &p_validation = Ref<DataTableValidation>(), const Ref<Resource> &p_text_format = Ref<Resource>());

	// Node tables (#614, data_table_nodes.cpp). `p_mode` is a Node::NodeTableMode. The first column `node_path` (the key)
	// holds the path of each node: relative to `p_root` (`p_root` itself is ".") or absolute. The other columns are the
	// stored properties of the nodes, chosen by the options like create_from_array(); a node without a property leaves
	// its cell absent.
	static Ref<DataTable> create_from_nodes(Node *p_root, int p_mode, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), bool p_use_relative_paths = true);
	// The same for the given nodes (they should be `p_root` and its descendants; the paths are relative to `p_root`).
	static Ref<DataTable> create_from_node_list(Node *p_root, const LocalVector<Node *> &p_nodes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), bool p_use_relative_paths = true);
	// Writes the present cells that differ from the node's value back, finding each row's node by `node_path` (or the
	// key column) from `p_root`. A missing node is skipped with one warning.
	Error apply_to_nodes(Node *p_root) const;

	// Formats. The text written is canonical: no comments, the order and indent of the options.
	String to_text(Format p_format, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	PackedByteArray to_bytes(Format p_format, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	static Ref<DataTable> create_from_text(const String &p_text, Format p_format, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>());
	static Ref<DataTable> create_from_bytes(const PackedByteArray &p_bytes, Format p_format, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>());
	// The format from the file extension. The current schema gives the types of the matching columns.
	Error load(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>());
	Error save(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	// Writes `p_source` (rows streamed by the caller, DataTableView #557) to a file in the format of the path, with the table name and key column of this table. Not bound.
	Error save_rows(const DataTableRowSource &p_source, const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	static String take_last_load_error() {
		const String error = last_load_error;
		last_load_error = String();
		return error;
	}
	static Ref<DataTable> load_table(const String &p_path, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>());
	// The tables of a file in file order (#728): the INI section prefixes, the SQLite tables. Empty for a format with one
	// table per file or a file that cannot be read. `table_name` selects one of them for load().
	static PackedStringArray get_file_table_names(const String &p_path);
	// C++: one table of a text with several (an INI section prefix, #728), as create_from_text(). Not bound.
	static Ref<DataTable> create_from_text_table(const String &p_text, Format p_format, const StringName &p_table_name, const Ref<Resource> &p_text_format = Ref<Resource>());
	// Empty if the table fits the format, else why not (no codec, a nested column in a flat format).
	String get_format_issue(Format p_format) const;

	// Codecs (C++ only): modules register theirs at initialization and remove them at uninitialization.
	static void register_codec(Format p_format, const DataTableCodec &p_codec);
	static void unregister_codec(Format p_format);
	// Null if the format has no codec in this build.
	static const DataTableCodec *get_codec(Format p_format);
	// FORMAT_MAX if no codec reads the extension of `p_path`.
	static Format get_format_from_path(const String &p_path);
	static String get_format_name(Format p_format);
	// A value as a cell of a column of `p_type` (set_cell() rules); false if it does not convert.
	static bool convert_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value);
	// A cell a codec read, as a cell of a column of `p_type`; false if it does not convert. A cell text of a Variant column
	// (NIL) becomes the type of its literal with `p_infer` (`7` an int), else stays text. Used by DataTableReader.
	static bool convert_read_cell(Variant::Type p_type, const Variant &p_value, bool p_text, bool p_infer, Variant &r_value);
	// The type of a column of cell texts as load() infers it with `infer_types`: INT, FLOAT or BOOL when every text is that
	// literal (INT and FLOAT make FLOAT), else STRING. Used by the Data Tree for XML attributes (#729).
	static Variant::Type infer_text_type(const LocalVector<Variant> &p_texts);

	DataTable();
};

VARIANT_ENUM_CAST(DataTable::SortOrder);
VARIANT_ENUM_CAST(DataTable::Format);
