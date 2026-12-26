/**************************************************************************/
/*  json_reader.h                                                         */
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

#include "json_options.h"

#include "core/io/data_result.h"
#include "core/io/key_cache.h"
#include "core/io/record_window.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"

// Receives the bytes of a value that JSONReader.copy_value() passes through (the writer copies the entries of a file that
// it does not replace).
class JSONByteSink {
public:
	virtual void put(const uint8_t *p_bytes, int p_count) = 0;
	virtual ~JSONByteSink() = default;
};

// Reads a JSON file record by record: one 64 KiB chunk and one record in memory, not the file (#840). A record is an element
// of the top list, or of the list under `options.name`; a top object is one record.
class JSONReader : public RefCounted {
	GDCLASS(JSONReader, RefCounted);

public:
	static constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;
	static constexpr int MAX_DEPTH = 512;

	// One entry of a record read by read_row_entries(): the key (valid until the next read) and its value, or the place of
	// its text in `r_texts`. `column` is for the caller: -1 until it sets it, kept for the key in the records that follow.
	struct RowEntry {
		const StringName *name = nullptr;
		int *column = nullptr;
		Variant value;
		bool is_text = false;
		uint32_t text_start = 0;
		uint32_t text_length = 0;
	};

private:
	enum Mode {
		MODE_NONE,
		MODE_LIST, // Inside a list, records follow.
		MODE_VALUE, // One value (a top object or the value of a named entry) is the only record.
		MODE_ENTRIES, // Raw walk over the entries of the top object (the writer).
	};

	RecordWindow window;
	CharString text_buffer;
	Ref<JSONOptions> options;
	String path;
	Mode mode = MODE_NONE;
	bool opened = false;
	bool eof = false;
	bool named = false;
	bool pending_value = false;
	bool entries_first = true;
	int column = 1;
	int64_t record_start = 0;
	int record_line = 0;
	int64_t byte_size = 0;
	// The key whose value is being read (a local of _parse_value()), for the variable of an error and a warning.
	const String *current_key = nullptr;
	KeyCache key_cache;
	// A key of the rows read by read_row_entries(), kept for the rows that follow.
	struct RowKey {
		String key;
		StringName name;
		// The row that last had the key (`row_stamp`) and the place of its entry there.
		uint32_t stamp = 0;
		uint32_t index = 0;
		uint32_t order = 0; // The place in `row_key_order`.
		int column = -1;
	};
	static constexpr uint32_t MAX_ROW_KEYS = 65536; // With more, the next row starts again without keys.
	HashMap<String, RowKey *> row_keys;
	LocalVector<RowKey *> row_key_order;
	uint32_t row_key_next = 0; // The key expected next: rows mostly have the same keys in the same order.
	uint32_t row_stamp = 0;
	LocalVector<uint8_t> scratch;

	Error error = OK;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	String error_variable;
	PackedStringArray warnings;
	HashSet<String> warned;

	_FORCE_INLINE_ int _peek() { return window.peek(); }
	_FORCE_INLINE_ int _next() {
		const int c = window.next();
		if (c == '\n') {
			column = 1;
		} else if (c >= 0 && (c & 0xC0) != 0x80) {
			column++;
		}
		return c;
	}

	bool _fail(Error p_error, const String &p_message);
	void _warn(const String &p_message);
	bool _skip_space();
	bool _expect(char p_char);
	bool _parse_value(Variant &r_value, int p_depth);
	bool _take_plain_string(const uint8_t *&r_bytes, int &r_length);
	bool _parse_string(String &r_string);
	bool _parse_key(String &r_key);
	RowKey *_row_key(const uint8_t *p_bytes, int p_length);
	RowKey *_row_key(const String &p_key);
	int _take_plain_entry(LocalVector<RowEntry> &r_entries, LocalVector<char> &r_texts);
	bool _parse_row_object(LocalVector<RowEntry> &r_entries, LocalVector<char> *r_texts);
	static bool _scan_number(const uint8_t *p_bytes, int p_available, int &r_length, Variant &r_value);
	bool _parse_number_fast(Variant &r_value);
	void _clear_keys();
	bool _parse_number(Variant &r_value);
	bool _parse_literal(const char *p_word, const Variant &p_value, Variant &r_value);
	bool _check_size();
	bool _scan_raw(JSONByteSink *p_sink);
	bool _scan_raw_string(JSONByteSink *p_sink);
	int _next_entry(String &r_key);
	bool _advance_list(bool p_first);
	void _finish();
	bool _start();
	Error _open(const String &p_path, const String *p_text, const Ref<JSONOptions> &p_options);

protected:
	static void _bind_methods();

public:
	static Ref<JSONReader> open(const String &p_path, const Ref<JSONOptions> &p_options = Ref<JSONOptions>());
	// C++ (text calls, JSONFormatter, JSONEdit): the same parser over a String.
	static Ref<JSONReader> open_text(const String &p_text, const Ref<JSONOptions> &p_options = Ref<JSONOptions>());
	// C++ (JSONWriter): opens a file whose top is an object and walks its entries without options.name.
	static Ref<JSONReader> open_entries(const String &p_path);

	bool is_open() const { return opened; }
	Variant read_record();
	// C++: steps over the next record of a list without building its values (a cursor seeks with it). False at the end or on an error.
	bool skip_record();
	// C++ (the JSON row cursor): the next record of a list without a Dictionary. An object gives its entries in the order of
	// their first appearance, a repeated key keeping its place and its last value (a null stays as an entry): 1. Any other
	// value is in `r_other`: 2. 0 at the end or on an error. The same warnings and errors as read_record().
	// With `r_texts` the plain texts are bytes there (cleared first), not a String in the value.
	int read_row_entries(LocalVector<RowEntry> &r_entries, Variant &r_other, LocalVector<char> *r_texts = nullptr);
	Array read_records(int p_count);
	bool is_eof() const { return eof; }
	// C++: inside a list of records (not a single value); the file size and the bytes read so far (request progress).
	bool is_list() const { return mode == MODE_LIST; }
	int64_t get_byte_size() const { return byte_size; }
	int64_t get_byte_position() const { return window.get_position(); }
	int get_line() const { return window.line; }
	// C++ (the JSON row cursor): back to a place (get_byte_position() and get_line()) where a record of the list begins, also
	// after the end. False for another file or after an error.
	bool jump_record(int64_t p_position, int p_line);
	// C++ (the JSON row cursor): closes the file until the next read.
	void release_file() { window.release_file(path); }
	// C++: the line where the record of the last read_record() begins; get_line() is already at the next one.
	int get_record_line() const { return record_line; }
	Ref<DataResult> get_result() const;
	void close();

	// C++: the whole rest as plain values: the records as an Array, or the one value. False on an error.
	bool read_document(Variant &r_value);
	// C++: next entry of an open_entries() reader: 1 = key set, 0 = end, -1 = error.
	int read_entry_key(String &r_key) { return _next_entry(r_key); }
	// C++: copies the raw text of the next entry value into `p_sink` (null: skips it).
	bool copy_value(JSONByteSink *p_sink) { return _scan_raw(p_sink); }
	Error get_error() const { return error; }
	String get_error_message() const { return error_message; }
	PackedStringArray get_warnings() const { return warnings; }

	~JSONReader() override { close(); }
};
