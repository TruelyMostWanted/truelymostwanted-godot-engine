/**************************************************************************/
/*  record_writer.h                                                       */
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

#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/serializer_options.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Writes a table file record by record: one record and a 64 KiB buffer in memory, not the document. One subclass per
// format (CSVRecordWriter, INIRecordWriter, XMLRecordWriter, JSONRecordWriter, and YAMLWriter and TOMLRecordWriter in their modules); the DataTable
// codecs write through them. A file is written to `<path>.tmp` and renamed on close(); on an error the original file stays
// untouched. Buffer mode (open_buffer()) keeps the output for get_text() and get_buffer().
class RecordWriter : public RefCounted {
	GDCLASS(RecordWriter, RefCounted);

public:
	static constexpr int CHUNK_SIZE = 65536;

private:
	Ref<FileAccess> file;
	String temp_path;
	// File mode: the bytes not yet written; buffer mode: the whole output.
	LocalVector<uint8_t> output;
	bool buffer_mode = false;
	bool opened = false;
	bool counted = false;
	bool begun = false;
	bool keys_checked = false;
	HashSet<String> written_keys;

	void _flush();
	void _release();
	Error _write_cells();

protected:
	String path;
	Ref<SerializerOptions> options;
	Ref<Resource> format; // The JSON, CSV, INI, XML or YAML instance that sets the text.
	ResourceTextSerializer::Options text_options;
	String extension;
	String table_name;
	String row_name;
	String key_column;
	String marked_key;
	LocalVector<String> columns;
	HashMap<String, int> column_indices;
	// The column whose text is the key of each record (a dictionary of records), -1 if none.
	int key_index = -1;
	int64_t record_count = 0;
	Error error = OK;
	String error_message;
	int64_t bytes_written = 0;
	uint8_t last_byte = 0;
	// Opened as a record writer (open(), open_buffer()); XMLRecordWriter.new() writes elements only.
	bool record_mode = true;

	// The record being written: a value per column and whether the cell is present.
	LocalVector<Variant> cells;
	LocalVector<uint8_t> present;

	static void _bind_methods();

	void _write(const String &p_text);
	void _write_utf8(const char *p_utf8, int p_length);
	void _write_ascii(const char *p_text) { _write_utf8(p_text, int(strlen(p_text))); }
	Error _fail(Error p_error, const String &p_message);
	Error _fail_file(const String &p_message);
	bool _is_begun() const { return begun; }
	bool _is_buffer_mode() const { return buffer_mode; }
	// Buffer mode: drops the output written so far.
	void _clear_output();
	String _get_table_name_or_default() const { return table_name.is_empty() ? String(DataTableCodecContext::DEFAULT_TABLE_NAME) : table_name; }
	String _get_row_name_or_default() const { return row_name.is_empty() ? String(DataTableCodecContext::DEFAULT_ROW_NAME) : row_name; }
	// The present cells of the record (without the key) as a Dictionary of tree values (JSON, YAML, TOML).
	Dictionary _record_tree(bool p_skip_null) const;
	String _key_text() const;

	// What comes before the first record (a header, an opening bracket); called before the first record or by close().
	virtual Error _write_begin() { return OK; }
	// One record from `cells` and `present`.
	virtual Error _write_record() = 0;
	// What ends the document; `record_count` records were written.
	virtual Error _write_end() { return OK; }
	virtual Error _write_comment(const String &p_text) { return ERR_UNAVAILABLE; }
	// New columns may come with a record after the first one.
	virtual bool _columns_fixed() const { return false; }

	Error _open(const String &p_path, bool p_buffer, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());
	template <typename T>
	static Ref<T> _open_as(const String &p_path, bool p_buffer, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>()) {
		Ref<T> writer;
		writer.instantiate();
		const Error err = writer->_open(p_path, p_buffer, p_options, p_format);
		ERR_FAIL_COND_V_MSG(err != OK, Ref<T>(), vformat("Cannot open \"%s\" with %s: %s", p_path, T::get_class_static(), writer->error_message));
		return writer;
	}

public:
	// C++ (codecs): open a file or a buffer on an existing writer, with the file extension ("tsv").
	Error open_file(const String &p_path, const Ref<SerializerOptions> &p_options, const String &p_extension = String(), const Ref<Resource> &p_format = Ref<Resource>());
	Error open_bytes(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());
	// C++: the cells of a row straight from a table, without a Dictionary.
	Error write_row_from(const DataTableRowSource &p_source, int p_row);
	// C++: the key column of a table whose format has no dictionary of records: CSV leaves the first header cell empty, XML
	// writes the root attribute `key`. The readers take it back as the key column (RecordReader::get_key_name()).
	void set_marked_key(const String &p_column) { marked_key = p_column; }
	// C++: the keys were checked before (DataTableRecords::get_key_issue()); no set of the written keys is kept.
	void set_keys_checked(bool p_checked) { keys_checked = p_checked; }
	// C++: ends the writer with an error without writing the end: the `.tmp` file is removed, the original stays.
	Error abort(const String &p_message);

	void set_table_name(const String &p_name);
	String get_table_name() const { return table_name; }
	void set_row_name(const String &p_name);
	String get_row_name() const { return row_name; }
	void set_key_column(const String &p_column);
	String get_key_column() const { return key_column; }
	void set_columns(const PackedStringArray &p_columns);
	PackedStringArray get_columns() const;

	Error write_record(const Dictionary &p_record);
	Error write_row(const Array &p_values);
	Error write_records(const Array &p_records);
	Error write_comment(const String &p_text);

	int64_t get_record_count() const { return record_count; }
	bool is_open() const { return opened; }
	String get_path() const { return path; }
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }
	Error close();
	String get_text() const;
	PackedByteArray get_buffer() const;

	virtual ~RecordWriter() override;
};

// CSV (RFC 4180): a header row from the columns (CSV.headers), then one line per record. An absent cell
// is an empty field, an empty text is "".
class CSVRecordWriter : public RecordWriter {
	GDCLASS(CSVRecordWriter, RecordWriter);

	char32_t delimiter = ',';
	void _write_field(const String &p_field);
	void _write_delimiter();

protected:
	static void _bind_methods();
	virtual Error _write_begin() override;
	virtual Error _write_record() override;
	virtual bool _columns_fixed() const override { return _is_begun(); }

public:
	static Ref<CSVRecordWriter> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<CSV> &p_format = Ref<CSV>());
	static Ref<CSVRecordWriter> open_buffer(const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<CSV> &p_format = Ref<CSV>());
	virtual ~CSVRecordWriter() override { close(); }
};

// INI: one section per record, `[Items.0]` or `[Items.<key>]` (the table name and INI.list_separator). A file that exists
// keeps its other tables (#728): the sections of this table are replaced where the first of them was, every other line
// stays. The separator of the file's sections is kept; a table that was one section `[Window]` stays one while it has one
// row and no key column. A section that was in the file keeps its lines: only the lines of changed, added and removed keys
// change, its comments and blank lines stay (as the Tree dock's INI edits, #578).
class INIRecordWriter : public RecordWriter {
	GDCLASS(INIRecordWriter, RecordWriter);

	LocalVector<int> order;
	uint32_t ordered_columns = 0;
	String rest; // The lines of the file after this table's sections, written by _write_end().
	bool one_section = false; // The file had the table as one section `[Window]`.
	String held; // one_section: the first record with its header `[Window]`, until a second record or the end.
	String held_body; // one_section: the first record's keys as new text, if a second record follows.
	String base_text; // set_base_text(): the text the table is written into (buffer mode).
	bool has_base_text = false;
	HashMap<String, int> old_sections; // The sections of this table in the file: the index in `old_blocks`.
	LocalVector<String> record_sections; // The numbered record sections of this table in the file, in file order.
	int64_t next_number = 0; // The number of the first new record: one above the largest in the file.
	LocalVector<Vector<String>> old_blocks;
	int rest_after = -1; // The block of the file directly above `rest`.
	int last_block = -2; // The block written last (-1: a new section).
	bool last_blank = false; // The text written last ends with a blank line.

	String _section_of_record() const;
	String _patch_block(const Vector<String> &p_lines, const LocalVector<int> &p_columns) const;
	void _write_block(const String &p_text, int p_block);

protected:
	static void _bind_methods();
	virtual Error _write_begin() override;
	virtual Error _write_record() override;
	virtual Error _write_end() override;
	virtual Error _write_comment(const String &p_text) override;

public:
	static Ref<INIRecordWriter> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<INI> &p_format = Ref<INI>());
	static Ref<INIRecordWriter> open_buffer(const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<INI> &p_format = Ref<INI>());
	// C++: an INI text split around the sections of a table (the prefix before '.' or '/', or a section without one).
	struct TableText {
		String before; // Up to the first section of the table (the end of the text if none), with the comment lines directly above it.
		String rest; // Every other line after it.
		String separator; // The separator of the table's first listed section, empty if none.
		bool one_section = false; // The table is one section `[name]`.
		LocalVector<String> names; // The table's sections in file order, each with its lines in `blocks`:
		LocalVector<Vector<String>> blocks; // the comment lines directly above its header (not for the first), the header, its keys, the lines up to the next section.
		int rest_after = -1; // The block directly above the first line of `rest`, -1 if none.
	};
	// C++: false if the text has no section of the table.
	static bool split_table_text(const String &p_text, const String &p_table, TableText &r_text);
	// C++: the text the table is written into in buffer mode, like the file that exists in file mode (the Tables dock).
	void set_base_text(const String &p_text) {
		base_text = p_text;
		has_base_text = true;
	}
	virtual ~INIRecordWriter() override { close(); }
};

// JSON: `[ {...}, ... ]`, or `{ "key": {...}, ... }` with a key column; under the table name with
// JSON.root_key. Each record is written with JSON.stringify().
class JSONRecordWriter : public RecordWriter {
	GDCLASS(JSONRecordWriter, RecordWriter);

	String indent;
	String end_statement;
	String colon;
	String comma;
	int spacing = 0;
	int depth = 0;

protected:
	static void _bind_methods();
	virtual Error _write_begin() override;
	virtual Error _write_record() override;
	virtual Error _write_end() override;

public:
	static Ref<JSONRecordWriter> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<JSON> &p_format = Ref<JSON>());
	static Ref<JSONRecordWriter> open_buffer(const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<JSON> &p_format = Ref<JSON>());
	virtual ~JSONRecordWriter() override { close(); }
};
