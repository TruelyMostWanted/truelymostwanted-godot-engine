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
#include "core/variant/variant.h"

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
	virtual ~DataTableRowSink() {}
};

// The names of the table in the file and the options; readers set the names they find.
struct DataTableCodecContext {
	// The record list (YAML/TOML root key, XML root element, INI section prefix, SQLite table).
	StringName table_name;
	// The element of one row (XML).
	StringName row_name;
	// The column whose values are the keys of a dictionary of records. Writers use it when it is the first column and
	// named `Key` (KEY_COLUMN); readers set it when they read such a dictionary.
	StringName key_column;
	Ref<SerializerOptions> options;
	// The file extension (load()/save()), e.g. "tsv" for tab-separated CSV.
	String extension;
	String error;

	static constexpr const char *KEY_COLUMN = "Key";
	static constexpr const char *DEFAULT_TABLE_NAME = "Rows";
	static constexpr const char *DEFAULT_ROW_NAME = "Row";

	StringName get_table_name_or_default() const { return table_name == StringName() ? StringName(DEFAULT_TABLE_NAME) : table_name; }
	StringName get_row_name_or_default() const { return row_name == StringName() ? StringName(DEFAULT_ROW_NAME) : row_name; }
	// True when the table is written as a dictionary of records (keyed by its first column `Key`).
	bool is_keyed(const DataTableRowSource &p_source) const;
};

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

	Error (*read_text)(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_text)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) = nullptr;
	Error (*read_bytes)(const PackedByteArray &p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_bytes)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, PackedByteArray &r_bytes) = nullptr;
	Error (*read_file)(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink) = nullptr;
	Error (*write_file)(const DataTableRowSource &p_source, DataTableCodecContext &r_context, const String &p_path) = nullptr;
};

// Shared rules of the nested formats (JSON, YAML, TOML): a list of records, or a dictionary of records keyed by `Key`.
namespace DataTableRecords {
// A cell as a value of a JSON-like tree: bool, int, float, String, Array and Dictionary stay, other types become their
// text (Godot Variant syntax), null for nothing.
Variant to_tree_value(const Variant &p_value);
// The rows as an Array of records, or a Dictionary of records when the table is keyed.
Variant write(const DataTableRowSource &p_source, const DataTableCodecContext &p_context, bool p_skip_null = false);
// Finds the records in a parsed document: an Array at the root, a dictionary of records at the root, or either under one
// root key (that key, or `table_name` if set, becomes the table name). Then reads them into the sink.
Error read(const Variant &p_document, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
// Reads an Array of records or a Dictionary of records (keys into the column `Key`).
Error read_records(const Variant &p_records, DataTableCodecContext &r_context, DataTableRowSink &r_sink);
} //namespace DataTableRecords
