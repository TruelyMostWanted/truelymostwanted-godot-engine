/**************************************************************************/
/*  record_reader.h                                                       */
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
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/record_scan.h"
#include "core/io/record_window.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/serializer_options.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Reads a table file record by record: one record and one chunk in memory, not the file. One subclass per format
// (CSVRecordReader, INIRecordReader, XMLRecordReader, JSONRecordReader, and YAMLReader and TOMLRecordReader in their modules). The DataTable codecs and
// DataTableReader read through them. C++ reads records into a DataTableRowSink (read_into()): text cells arrive as UTF-8
// slices, without a Dictionary per record; read_record() builds a Dictionary on top for scripts.
class RecordReader : public RefCounted {
	GDCLASS(RecordReader, RefCounted);

public:
	static constexpr int INDEX_STEP = 1024;
	static constexpr int64_t DEFAULT_MAX_RECORD_SIZE = 16 * 1024 * 1024;

private:
	// The source to reopen after an automatic close at the end or on an error (seek_record()).
	PackedByteArray source_bytes;
	bool from_bytes = false;
	bool opened = false;

	// Where the first record starts after _start() (the prolog and the pre-scan are not repeated on a reopen).
	bool start_valid = false;
	int64_t first_record_position = 0;
	int first_record_line = 1;

	// Offset and line of records 0, INDEX_STEP, 2 * INDEX_STEP, ... that were reached.
	LocalVector<int64_t> index_positions;
	LocalVector<int> index_lines;

	// Parse-once fallback: the records of the whole file (Dictionaries, with the field Key when keyed).
	Array fallback_records;
	// The format instance given to open (its text properties, like the CSV delimiter); null = a new instance of the format.
	Ref<TextDataFile> format_source;

	// read_record(): a sink that builds one Dictionary.
	class DictionarySink : public DataTableRowSink {
	public:
		LocalVector<String> names;
		HashMap<String, int> columns;
		Dictionary record;
		// The records of a parse-once fallback are collected here, not handed out one by one.
		bool collect = false;
		Array records;
		virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override;
		virtual void add_row() override {
			record = Dictionary();
			if (collect) {
				records.push_back(record);
			}
		}
		virtual void set_cell(int p_column, const Variant &p_value) override { record[names[p_column]] = p_value; }
	};
	DictionarySink dictionary_sink;

	// Sink columns by field position: records of one file mostly have the same fields in the same order.
	DataTableRowSink *cached_sink = nullptr;
	LocalVector<CharString> cached_names;
	LocalVector<int> cached_columns;
	LocalVector<String> cached_keys;
	LocalVector<int> cached_key_columns;
	uint32_t field_position = 0;

	Error _reopen();
	Error _skip(int p_count);

protected:
	RecordWindow window;
	String path;
	Ref<SerializerOptions> options;
	ResourceTreeMapper::Options text_options; // The mapping options and the text options of the format instance.
	int64_t max_record_size = DEFAULT_MAX_RECORD_SIZE;
	// The table the caller asks for (C++, the codecs): a root key, a root element or an INI section prefix.
	String table_hint;
	// The file extension ("tsv" changes the CSV delimiter).
	String extension;
	String table_name;
	String row_name;
	// The records carry their key in the field Key (a dictionary of records, INI sections by name).
	bool keyed = false;
	// The name of the key column when it is not `Key` (XML: the root attribute `key`).
	String key_name;
	bool streamed = true;
	String warning;

	int record_index = 0;
	int record_total = -1;
	bool eof = false;
	Error error = OK;
	String error_message;
	int error_line = 0;

	// The sink of the record being read (null: the record is skipped).
	DataTableRowSink *sink = nullptr;
	// A reused buffer for one record or line.
	LocalVector<uint8_t> record_bytes;

	static void _bind_methods();

	// Reads what comes before the first record and stops at it. Called on open and on reopen.
	virtual Error _start() = 0;
	// True if another record follows; moves to its start (blank lines, separators).
	virtual bool _has_next() = 0;
	// Reads one record into `sink` (if set) with _begin_record() and the _field_*() functions. False on an error (_fail()).
	virtual bool _read_next() = 0;

	// Reads the next record through _read_next(), keeping the index, the end and the error.
	bool _next(DataTableRowSink *r_sink);
	void _fail(Error p_error, const String &p_message, int p_line);
	// The whole file parsed once (shapes that do not stream): reads the records of `p_document` like the codecs do.
	Error _fall_back(const Variant &p_document, const String &p_reason);
	// The file as one String (parse-once fallback), from the start.
	String _read_all_text();
	// A new instance of the format of this reader (JSON, CSV, INI, XML, YAML, TOML).
	virtual Ref<TextDataFile> _new_format() const = 0;
	// The whole document as a tree, read by the format's document parser: the parser of parse_document() and of the
	// parse-once fallback. On an error, the reader fails with the line of the parser.
	Error _parse_document_text(const String &p_text, Variant &r_document);
	bool _check_size(int64_t p_size);
	// Calls `p_each(begin, end, line)` for every line from the window position on, in the window's memory without a copy
	// (`end` is before the "\n" and a "\r" in front of it; `line` is the 1-based line number). `p_each` returns false to stop,
	// the window is then at the start of that line. False when a line is longer than max_record_size (the error is set).
	template <typename F>
	bool _for_each_line(F &&p_each) {
		constexpr int LOOKAHEAD = 65536;
		int want = LOOKAHEAD;
		int line_number = window.line;
		while (true) {
			int available = 0;
			const char *data = window.view(want, available);
			if (available <= 0) {
				return true;
			}
			const bool at_end = available < want;
			const char *p = data;
			const char *end = data + available;
			bool stopped = false;
			while (p < end) {
				const char *newline = (const char *)memchr(p, '\n', end - p);
				if (newline == nullptr && !at_end) {
					break; // The line goes on beyond the view.
				}
				const char *line_end = newline ? newline : end;
				const char *text_end = line_end > p && line_end[-1] == '\r' ? line_end - 1 : line_end;
				if (text_end - p > max_record_size) {
					window.advance(int(p - data));
					return _check_size(max_record_size + 1);
				}
				if (!p_each(p, text_end, line_number)) {
					stopped = true;
					break;
				}
				line_number++;
				p = newline ? newline + 1 : end;
			}
			if (p == data && !stopped && !at_end) {
				if (!RecordWindow::grow_want(available, max_record_size, want)) {
					return _check_size(max_record_size + 1); // Not one whole line in the view and no room to grow.
				}
				continue;
			}
			window.advance(int(p - data));
			if (stopped || at_end) {
				return true;
			}
			want = LOOKAHEAD;
		}
	}

	// The cells of one record collected before they reach the sink: a scanner that may have to read the record again (more
	// bytes needed, or a shape only the generic parser reads) emits nothing until the record is complete. Names and texts
	// point into the window or into `arena`; both stay valid until _pending_flush().
	struct PendingCell {
		enum Kind : uint8_t {
			TEXT,
			ARENA_TEXT,
			INT,
			FLOAT,
			BOOL,
			NIL
		};
		const char *name = nullptr;
		uint32_t name_length = 0;
		uint32_t length = 0;
		Kind kind = TEXT;
		union {
			const char *text;
			int64_t integer;
			double number;
		};
	};
	LocalVector<PendingCell> pending;
	LocalVector<char> arena;
	// Starts the record and hands every pending cell to the sink; the list is empty afterwards.
	void _pending_flush();
	// One pending cell to the sink.
	void _emit_cell(const PendingCell &p_cell);
	// Adds the cell of a value classified by RecordScan::classify() (text in the arena or in the window); false for GENERIC.
	bool _pending_value(const char *p_name, uint32_t p_name_length, const RecordScan::Value &p_value);

	void _begin_record();
	int _column(const char *p_utf8, int p_length);
	int _column(const String &p_name);
	// The records of a file that does not stream, read whole once (Dictionaries, Key first when keyed).
	void _fall_back_records(const Array &p_records, const String &p_reason);
	void _field_text(const char *p_name, int p_name_length, const char *p_utf8, int p_length);
	void _field_text(const String &p_name, const char *p_utf8, int p_length);
	void _field_value(const String &p_name, const Variant &p_value);
	// The fields of a record Dictionary; with `p_key`, the field Key first.
	void _field_record(const Dictionary &p_record, const Variant *p_key = nullptr);

	Error _open(const String &p_path, const PackedByteArray *p_bytes, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());

	template <typename T>
	static Ref<T> _open_as(const String &p_path, const PackedByteArray *p_bytes, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>()) {
		Ref<T> reader;
		reader.instantiate();
		const Error err = reader->_open(p_path, p_bytes, p_options, p_format);
		ERR_FAIL_COND_V_MSG(err != OK, Ref<T>(), vformat("Cannot open \"%s\" with %s: %s", p_bytes ? String("the buffer") : p_path, T::get_class_static(), reader->error_message));
		return reader;
	}

public:
	// Tests: false makes every reader take its generic path (the fast scanners read what the generic path reads, #597).
	// Atomic: background loaders (DataTableLoadTask) read it on every record while a test may set it.
	static inline std::atomic<bool> fast_scan{ true };
	// The bytes read so far (DataTableLoadTask progress).
	int64_t get_byte_position() const { return window.get_position(); }
	// C++ (codecs): the table to choose and the file extension, before opening with open_file() or open_bytes().
	void set_table_hint(const String &p_table) { table_hint = p_table; }
	void set_extension(const String &p_extension) { extension = p_extension; }
	// `p_format`: a JSON, CSV, INI, XML or YAML instance that sets the text; null = the project settings.
	Error open_file(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());
	Error open_bytes(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());
	// Reads the next record into the sink: add_row(), then add_column() and set_text()/set_cell() for its fields.
	Error read_into(DataTableRowSink &r_sink);
	bool is_keyed() const { return keyed; }
	String get_key_name() const { return key_name.is_empty() ? String(DataTableCodecContext::KEY_COLUMN) : key_name; }
	String get_row_name() const { return row_name; }
	String get_warning() const { return warning; }

	void close();
	bool is_open() const { return opened; }
	String get_path() const { return path; }
	bool is_eof() const { return eof; }
	bool is_streamed() const { return streamed; }
	int get_record_index() const { return record_index; }
	int get_line() const { return window.line; }
	String get_table_name() const { return table_name; }
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }

	// The whole file or buffer as one tree (Dictionary or Array), read by the same document parser the reader hands its
	// nested records and its parse-once fallback to. The record position does not change. Null on an error.
	Variant parse_document();
	Dictionary read_record();
	Array read_records(int p_count);
	Error skip_records(int p_count);
	Error seek_record(int p_record);
	int count_records();

	virtual ~RecordReader() override;
};

// An INI table: one record per section `[Items.0]`, `[Items.<key>]` or `[Items_0]` (the prefix is the table name), its
// sub-sections `[Items.0.Stats]` as nested cells; or one record per section, its name in Key. Values like ConfigFile or plain text.
class INIRecordReader : public RecordReader {
	GDCLASS(INIRecordReader, RecordReader);

	String prefix;
	// The selected table is a list of `[prefix.id]` sections; false: the one section `[prefix]` (a one-row table).
	bool listed = false;
	// The tables of the file in file order (pass 1 of _start()): one per section prefix before '.' or '/', one per
	// section without a separator (#728).
	PackedStringArray file_tables;

	CharString prefix_utf8;
	// The last line given to _classify_line() was told from its bytes (not by the String code).
	bool line_fast = false;
	LocalVector<char> name_scratch;

	enum LineKind {
		LINE_SKIP, // A blank line or a comment.
		LINE_SECTION,
		LINE_KEY,
		LINE_ERROR, // The error is set.
		LINE_SLOW // Only for _classify_fast(): the String code decides.
	};
	// The kind of the line; a section line gives its name (without the brackets) as bytes.
	LineKind _classify_fast(const char *p_begin, const char *p_end, const char *&r_name, const char *&r_name_end) const;
	LineKind _classify_line(const char *p_begin, const char *p_end, int p_line, const char *&r_name, const char *&r_name_end);
	// Reads one line into record_bytes; false at the end or on an error.
	bool _read_line_bytes(int &r_line);
	bool _read_ini_cell();
	// The id and the sub-section of a section name (bytes); false if it is no record section.
	bool _section_range(const char *p_name, const char *p_name_end, const char *&r_id, const char *&r_id_end, const char *&r_sub, const char *&r_sub_end) const;
	// The record at the window in the window's memory (plain values only). False: the generic code reads it.
	bool _read_record_view();

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override { return memnew(INI); }
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<INIRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<INI> &p_format = Ref<INI>());
	static Ref<INIRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<INI> &p_format = Ref<INI>());
	// C++: the tables of the opened file in file order (DataTable.get_file_table_names()).
	PackedStringArray get_file_tables() const { return file_tables; }
	// The table of a section name: the text before the first '.' or '/'; for a name without them that ends in `_<digits>`
	// the text before that underscore (`item_1` is row 1 of `item`); else the whole name.
	static String get_section_table(const String &p_section);
};

// A JSON table: an array of records, or a dictionary of records, at the root or under one root key.
class JSONRecordReader : public RecordReader {
	GDCLASS(JSONRecordReader, RecordReader);

	// The container of the records: '[' or '{'.
	uint8_t container = 0;
	Ref<JSON> parser;

	// What _scan_record() found: a complete record, a record that goes on beyond the bytes it was given, or one that
	// only the generic parser reads (nesting, an unusual escape or number).
	enum ScanResult {
		SCAN_DONE,
		SCAN_MORE,
		SCAN_GENERIC
	};
	ScanResult _scan_record(const char *p_begin, const char *p_end, int &r_used);
	bool _read_flat();
	bool _skip_space();
	bool _scan_value(LocalVector<uint8_t> *r_bytes);
	bool _scan_string(LocalVector<uint8_t> *r_bytes);
	bool _scan_entries(bool &r_records, int &r_count);
	Error _locate();

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override { return memnew(JSON); }
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<JSONRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<JSON> &p_format = Ref<JSON>());
	static Ref<JSONRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<JSON> &p_format = Ref<JSON>());
};

// The rows of a RecordReader as a DataTableReader cursor (#528): the column indices are the cursor's own.
class RecordReaderCursor : public DataTableRowCursor {
	class Columns : public DataTableRowSink {
	public:
		DataTableRowSink *target = nullptr;
		LocalVector<StringName> names;
		HashMap<StringName, int> indices;
		virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override;
		virtual void add_row() override { target->add_row(); }
		virtual void set_cell(int p_column, const Variant &p_value) override { target->set_cell(p_column, p_value); }
		virtual void set_int(int p_column, int64_t p_value) override { target->set_int(p_column, p_value); }
		virtual void set_float(int p_column, double p_value) override { target->set_float(p_column, p_value); }
		virtual void set_bool(int p_column, bool p_value) override { target->set_bool(p_column, p_value); }
		virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override { target->set_text(p_column, p_utf8, p_length); }
	};
	Ref<RecordReader> reader;
	Columns columns;
	bool float_numbers = false;

public:
	explicit RecordReaderCursor(const Ref<RecordReader> &p_reader, bool p_float_numbers = false);
	virtual int get_column_count() const override { return columns.names.size(); }
	virtual StringName get_column_name(int p_column) const override { return columns.names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::NIL; }
	virtual int64_t get_row_count() const override { return reader->is_eof() ? reader->get_record_index() : -1; }
	virtual int64_t get_byte_position() const override { return reader->get_byte_position(); }
	virtual bool is_eof() const override { return reader->is_eof(); }
	virtual bool has_float_numbers() const override { return float_numbers; }
	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override;
	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override;
	virtual ~RecordReaderCursor() override;
};
