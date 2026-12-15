/**************************************************************************/
/*  data_table_codec.h                                                    */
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
#include "core/templates/safe_refcount.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

class RecordReader;
class RecordWriter;

// The rows a codec writes: a DataTable, or any other row container (a typed array, #497).
class DataTableRowSource {
public:
	virtual int get_column_count() const = 0;
	virtual StringName get_column_name(int p_column) const = 0;
	virtual Variant::Type get_column_type(int p_column) const = 0;
	virtual int get_row_count() const = 0;
	// False when the row has no cell in the column (absent).
	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const = 0;
	virtual ~DataTableRowSource() {}
};

// The rows a codec reads, in order: a DataTable, or any other row container (#497).
class DataTableRowSink {
public:
	// The index of the column `p_name`, added on first use. `p_type` is the type the file declares (SQLite), NIL if none.
	virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) = 0;
	// Starts a new row; its cells are absent until set.
	virtual void add_row() = 0;
	// A cell of the current row. Text formats pass the cell text; the sink converts it to the column type.
	virtual void set_cell(int p_column, const Variant &p_value) = 0;
	// Typed cells of the current row (binary): same as set_cell() with the value, but a sink may store them without a Variant.
	// `set_text()` takes UTF-8 bytes that are valid until it returns. A sink that does not override them gets set_cell().
	virtual void set_int(int p_column, int64_t p_value) { set_cell(p_column, p_value); }
	virtual void set_float(int p_column, double p_value) { set_cell(p_column, p_value); }
	virtual void set_bool(int p_column, bool p_value) { set_cell(p_column, p_value); }
	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) { set_cell(p_column, String::utf8(p_utf8, p_length)); }
	// The number of rows that follow, when the file tells it before the rows: storage can be reserved once.
	virtual void reserve_rows(int64_t p_rows) {}
	virtual ~DataTableRowSink() {}
};

// The names of the table in the file and the options; readers set the names they find.
struct DataTableCodecContext {
	// The record list (YAML/TOML root key, XML root element, INI section prefix, SQLite table).
	StringName table_name;
	// The element of one row (XML).
	StringName row_name;
	// The key column (DataTable.key_column): keyed formats write its values as the keys of a dictionary of records, at any
	// position; readers set it to `Key` (KEY_COLUMN) when they read such a dictionary, binary and SQLite to the stored name.
	StringName key_column;
	Ref<SerializerOptions> options;
	// The JSON, CSV, INI, XML or YAML instance that sets the text (indent, delimiter, ...); null = the project settings.
	Ref<Resource> format;
	// The file extension (load()/save()), e.g. "tsv" for tab-separated CSV.
	String extension;
	// The columns the caller expects, in order (a schema, or the class of load_array()): column name to Variant.Type.
	// Layouts without a header read them (binary RAW).
	Dictionary expected_columns;
	String error;
	// Readers set it when they changed or dropped something of the file; DataTable prints it after reading.
	String warning;

	static constexpr const char *KEY_COLUMN = "Key";
	static constexpr const char *DEFAULT_TABLE_NAME = "Rows";
	static constexpr const char *DEFAULT_ROW_NAME = "Row";

	StringName get_table_name_or_default() const { return table_name == StringName() ? StringName(DEFAULT_TABLE_NAME) : table_name; }
	StringName get_row_name_or_default() const { return row_name == StringName() ? StringName(DEFAULT_ROW_NAME) : row_name; }
	// The column of `key_column` in the source, or -1: the table is written as a dictionary of records when it is not -1.
	int get_key_index(const DataTableRowSource &p_source) const;
	bool is_keyed(const DataTableRowSource &p_source) const { return get_key_index(p_source) != -1; }
};

// Reads the rows of a file one at a time (DataTableReader): bounded memory for large files. A format that can stream
// registers its opener with DataTable::register_row_cursor(). The cursor owns its file; deleting it closes the file and
// frees its buffers.
class DataTableRowCursor {
public:
	virtual int get_column_count() const = 0;
	virtual StringName get_column_name(int p_column) const = 0;
	// The type the file declares, NIL if none.
	virtual Variant::Type get_column_type(int p_column) const = 0;
	// -1 if unknown until the end (a streamed file).
	virtual int64_t get_row_count() const = 0;
	// The bytes of the file read so far, -1 if the cursor does not tell (progress by rows then).
	virtual int64_t get_byte_position() const { return -1; }
	// The reader passes the cells as text (CSV): converted to the column type, or inferred with `infer_types`.
	virtual bool has_text_cells() const { return false; }
	// The reader passes every number as a float (JSON): a column of integral numbers becomes an INT column.
	virtual bool has_float_numbers() const { return false; }
	virtual bool is_eof() const = 0;
	// Reads the next row into the sink: add_row(), then set_cell() with the cursor's column indices for its present cells.
	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) = 0;
	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) = 0;
	// The cursors alive: every cursor must be freed (checked by the unit tests).
	static inline SafeNumeric<int> live_count{ 0 };
	DataTableRowCursor() { live_count.increment(); }
	virtual ~DataTableRowCursor() { live_count.decrement(); }
};

// Opens a cursor on the file (memnew, the caller memdeletes it); null with `r_context.error` set on failure.
typedef DataTableRowCursor *(*DataTableRowCursorOpen)(const String &p_path, DataTableCodecContext &r_context);

// One file format of DataTable. Registered per DataTable::Format with DataTable::register_codec(); modules register theirs
// (YAML, TOML, SQLite). Text codecs set read_text/write_text; the bytes and file functions are optional (null: the text as
// UTF-8, the file read or written as a whole).
struct DataTableCodec {
	// Recognized extensions, comma separated, the first is the default ("csv,tsv").
	const char *extensions = nullptr;
	// The reader passes cell text (CSV, INI, XML): converted to the column type, or inferred with `infer_types`.
	bool text_cells = false;
	// The reader passes every number as a float (JSON): a column of integral numbers becomes an INT column.
	bool float_numbers = false;
	// Flat formats store nested cells (Array, Dictionary) as text; get_format_issue() names such columns.
	bool flat = false;
	// Writes the key column as a dictionary of records (the DataTableRecords rules); get_format_issue() checks the keys.
	bool keyed = false;

	Error (*read_text)(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_text)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) = nullptr;
	Error (*read_bytes)(const PackedByteArray &p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_bytes)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, PackedByteArray &r_bytes) = nullptr;
	Error (*read_file)(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_file)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, const String &p_path) = nullptr;
	// The tables of a file in file order (INI section prefixes, SQLite tables), for DataTable.get_file_table_names() (#728).
	// Null: the format holds one table per file.
	Error (*get_table_names)(const String &p_path, DataTableCodecContext &r_context, PackedStringArray &r_names) = nullptr;
	// The record reader and writer of a text format (new instances): files, bytes and text are
	// read and written through them, and DataTableReader streams the file with the reader.
	Ref<RecordReader> (*create_reader)() = nullptr;
	Ref<RecordWriter> (*create_writer)() = nullptr;
};

// Reading and writing a table through the record reader and writer of a format.
namespace DataTableRecordIO {
// Reads every record of an opened reader into the sink; sets the table, row and key names of the context.
Error read(RecordReader &r_reader, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
// Opens the reader of the codec on a file (`p_bytes` null) or on bytes and reads it.
Error read_with(const DataTableCodec &p_codec, const String &p_path, const PackedByteArray *p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
// Writes the rows to an opened writer (column names, table name, key column from the context) and closes it.
Error write(RecordWriter &r_writer, const DataTableRowSource &p_source, DataTableCodecContext &r_context, bool p_keyed);
} //namespace DataTableRecordIO

// Shared rules of the nested formats (JSON, YAML, TOML): a list of records, or a dictionary of records keyed by `Key`.
namespace DataTableRecords {
// The column of the elements that are no records (as_records()).
constexpr const char *VALUE_COLUMN = "value";
// A cell as a value of a JSON-like tree: bool, int, float, String, Array and Dictionary stay, other types become their
// text (Godot Variant syntax), null for nothing.
Variant to_tree_value(const Variant &p_value);
// The rows as an Array of records, or a Dictionary of records when the table is keyed. A keyed table whose Key is absent or
// repeated is an error (ERR_INVALID_DATA, `r_context.error`).
Error write(const DataTableRowSource &p_source, DataTableCodecContext &r_context, Variant &r_data, bool p_skip_null = false);
// What stops a keyed table from being written as a dictionary of records (an absent or repeated Key), or an empty string.
String get_key_issue(const DataTableRowSource &p_source, const DataTableCodecContext &p_context);
// A non-empty dictionary whose values are all records (Dictionary): the shape of a dictionary of records.
bool is_record_map(const Dictionary &p_dictionary);
// A dictionary of records as a list of records, each with its key as the first field `Key`, and back. to_map() leaves out
// records without a `Key` or with a repeated one and counts them in `r_dropped`.
Array to_list(const Dictionary &p_map);
Dictionary to_map(const Array &p_list, int *r_dropped = nullptr);
// A Dictionary, or an Array that holds a Dictionary or an Array: a node of a data tree, not a plain value.
bool is_tree_node(const Variant &p_value);
// A non-empty Dictionary whose values are all plain (no is_tree_node()): a single node, such as an XML element with
// attributes, an INI section or a JSON object of values.
bool is_single_record(const Variant &p_container);
// The shape rule of every container the editor shows as a table (Tree dock, Data Table): an Array is one row per element, a
// Dictionary one row per entry with its key in the column `Key`. An element that is no record becomes the record `{ value: element }`,
// so plain values are the column `value`. With `p_single_as_row`, a single node (is_single_record()) is one row instead, its
// keys the columns (#729). Returns the Array or Dictionary of records that read_records() reads; anything else is returned
// as it is.
Variant as_records(const Variant &p_container, bool p_single_as_row = false);
// Finds the records in a parsed document: an Array at the root, a dictionary of records at the root, or either under one
// root key (that key, or `table_name` if set, becomes the table name). Then reads them into the sink.
Error read(const Variant &p_document, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
// Reads an Array of records or a Dictionary of records (keys into the column `Key`).
Error read_records(const Variant &p_records, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
} //namespace DataTableRecords

// The XML names of columns (shared with the Tables dock): characters that are no XML name characters are written as
// _xHHHH_ (Max HP is Max_x0020_HP), and read back.
namespace DataTableXml {
String escape_name(const String &p_name);
StringName unescape_name(const String &p_name);
} //namespace DataTableXml
