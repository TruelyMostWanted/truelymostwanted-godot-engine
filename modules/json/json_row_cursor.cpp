/**************************************************************************/
/*  json_row_cursor.cpp                                                   */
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

#include "json_row_cursor.h"

#include "json_reader.h"

#include "core/io/data_table.h"
#include "core/io/record_window.h"

namespace {
// The rows of a JSON file one at a time: the elements of the top list. A top object is read whole (up to
// JSONReader::MAX_RECORD_SIZE) and gives the elements of its only entry when that is a list, the entries of a dictionary of
// records (the keys become the key column), or one row. JSONReader only reads forward: a row before the current one starts at the
// last known place before it.
class JSONRowCursor : public DataTableRowCursor {
	String path;
	Ref<JSONReader> reader;
	// The rows of a top object (bounded by JSONReader::MAX_RECORD_SIZE); empty while the rows come from the reader.
	Array held_rows;
	bool held = false;
	LocalVector<StringName> names;
	HashMap<StringName, int> indices;
	int64_t row = 0;
	Variant pending;
	bool has_pending = false;
	// A row of a streamed list is read as entries, not as a Dictionary (JSONReader::read_row_entries()).
	LocalVector<JSONReader::RowEntry> pending_entries;
	LocalVector<char> pending_texts;
	bool pending_row = false;
	bool pending_end = false;
	RecordFileStamp stamp;
	// Where every INDEX_ROWS-th row of a streamed list begins, noted while the rows are read (#919).
	static constexpr int64_t INDEX_ROWS = 64;
	struct Place {
		int64_t position = 0;
		int line = 0;
	};
	LocalVector<Place> places;

	void _note_place() {
		if (!held && row % INDEX_ROWS == 0 && row / INDEX_ROWS == int64_t(places.size()) && !reader->is_eof()) {
			places.push_back({ reader->get_byte_position(), reader->get_line() });
		}
	}
	bool _resume(DataTableCodecContext &r_context) {
		if (stamp.resume(path)) {
			return true;
		}
		r_context.error = "The file changed since it was opened.";
		return false;
	}

	int _column(const StringName &p_name) {
		const int *found = indices.getptr(p_name);
		if (found) {
			return *found;
		}
		names.push_back(p_name);
		indices.insert(p_name, int(names.size()) - 1);
		return int(names.size()) - 1;
	}

	// True for a Dictionary whose values are all Dictionaries.
	static bool _is_dictionary_of_records(const Variant &p_value) {
		if (p_value.get_type() != Variant::DICTIONARY) {
			return false;
		}
		const Dictionary dictionary = p_value;
		if (dictionary.is_empty()) {
			return false;
		}
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			if (kv.value.get_type() != Variant::DICTIONARY) {
				return false;
			}
		}
		return true;
	}

	// Sets held_rows from the value of a top object.
	void _hold_rows(const Variant &p_top, DataTableCodecContext &r_context) {
		Variant source = p_top;
		if (p_top.get_type() == Variant::DICTIONARY && Dictionary(p_top).size() == 1) {
			const Variant only = Dictionary(p_top).get_value_at_index(0);
			if (only.get_type() == Variant::ARRAY || _is_dictionary_of_records(only)) {
				source = only; // The name of the table.
			}
		}
		if (source.get_type() == Variant::ARRAY) {
			held_rows = source;
		} else if (_is_dictionary_of_records(source)) {
			const Dictionary records = source;
			r_context.key_column = DataTableCodecContext::KEY_COLUMN;
			for (const KeyValue<Variant, Variant> &kv : records) {
				Dictionary keyed_row;
				keyed_row[DataTableCodecContext::KEY_COLUMN] = kv.key;
				keyed_row.merge(kv.value);
				held_rows.push_back(keyed_row);
			}
		} else {
			held_rows.push_back(p_top);
		}
	}

	// Reads the record that follows into `pending`.
	Error _fetch(DataTableCodecContext &r_context) {
		pending_row = false;
		if (held) {
			pending_end = row >= held_rows.size();
			pending = pending_end ? Variant() : held_rows[row];
		} else {
			_note_place();
			const int kind = reader->read_row_entries(pending_entries, pending, &pending_texts);
			pending_row = kind == 1;
			pending_end = kind == 0; // A null between the rows is no end: read_row() names its line.
			if (pending_end) {
				if (!reader->get_result()->is_ok()) {
					const int line = reader->get_result()->get_error_line();
					const String message = reader->get_result()->get_error_message();
					r_context.error = line > 0 ? vformat("Line %d: %s", line, message) : message;
					return reader->get_result()->get_error();
				}
			}
		}
		has_pending = true;
		return OK;
	}

	Error _skip_to(int64_t p_row, DataTableCodecContext &r_context) {
		const int64_t place = MIN(p_row / INDEX_ROWS, int64_t(places.size()) - 1);
		if (place >= 0 && (p_row < row || place * INDEX_ROWS > row) && reader->jump_record(places[place].position, places[place].line)) {
			row = place * INDEX_ROWS;
			has_pending = false;
			pending = Variant();
			pending_row = false;
			pending_end = false;
		} else if (p_row < row && !held && open(path, r_context) != OK) {
			return ERR_CANT_OPEN;
		}
		if (held) {
			if (p_row > held_rows.size()) {
				return ERR_FILE_EOF;
			}
			row = p_row;
			has_pending = false;
			pending = Variant();
			return OK;
		}
		if (has_pending && row < p_row) {
			if (pending_end) {
				return ERR_FILE_EOF;
			}
			has_pending = false;
			pending = Variant();
			pending_row = false;
			row++;
		}
		while (row < p_row) {
			if (reader->is_eof()) {
				return ERR_FILE_EOF;
			}
			_note_place();
			if (!reader->skip_record()) {
				r_context.error = reader->get_result()->get_error_message();
				return reader->get_result()->is_ok() ? ERR_FILE_EOF : reader->get_result()->get_error();
			}
			row++;
		}
		return OK;
	}

public:
	Error open(const String &p_path, DataTableCodecContext &r_context) {
		path = p_path;
		row = 0;
		has_pending = false;
		held = false;
		held_rows = Array();
		places.clear();
		stamp.take(p_path);
		reader = JSONReader::open(p_path);
		if (reader.is_null() || !reader->is_open()) {
			r_context.error = reader.is_valid() && !reader->get_result()->is_ok() ? reader->get_result()->get_error_message() : vformat("Cannot open \"%s\".", p_path);
			return ERR_CANT_OPEN;
		}
		if (!reader->is_list()) {
			// A top object: one row, or the rows of its only entry when that is a list.
			const Variant top = reader->read_record();
			if (top.get_type() == Variant::NIL) {
				r_context.error = reader->get_result()->is_ok() ? String("The file has no rows.") : reader->get_result()->get_error_message();
				return reader->get_result()->is_ok() ? ERR_PARSE_ERROR : reader->get_result()->get_error();
			}
			held = true;
			_hold_rows(top, r_context);
		}
		return OK;
	}

	virtual int get_column_count() const override { return int(names.size()); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::NIL; }
	virtual int64_t get_row_count() const override { return is_eof() ? row : -1; }
	virtual int64_t get_byte_position() const override { return held || reader.is_null() ? -1 : reader->get_byte_position(); }
	virtual bool is_eof() const override {
		if (has_pending) {
			return pending_end;
		}
		return held ? row >= held_rows.size() : (reader.is_null() || reader->is_eof());
	}

	virtual void release_file() override {
		reader->release_file();
		stamp.release();
	}
	virtual bool is_file_changed() const override { return stamp.is_changed(path); }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (!_resume(r_context)) {
			return ERR_FILE_CORRUPT;
		}
		if (!has_pending) {
			const Error err = _fetch(r_context);
			if (err != OK) {
				return err;
			}
		}
		if (pending_end) {
			return ERR_FILE_EOF;
		}
		if (pending_row) {
			has_pending = false;
			pending_row = false;
			r_sink.add_row();
			for (const JSONReader::RowEntry &entry : pending_entries) {
				// A null is an absent cell, as in every table file.
				if (!entry.is_text && entry.value.get_type() == Variant::NIL) {
					continue;
				}
				if (*entry.column < 0) {
					*entry.column = _column(*entry.name);
				}
				if (entry.is_text) {
					r_sink.set_text(*entry.column, pending_texts.ptr() + entry.text_start, entry.text_length);
				} else {
					r_sink.set_cell(*entry.column, entry.value);
				}
			}
			row++;
			return OK;
		}
		const Variant record = pending;
		has_pending = false;
		pending = Variant();
		if (record.get_type() != Variant::DICTIONARY) {
			const String what = record.get_type() == Variant::NIL ? "is null, not an object." : "is not an object.";
			r_context.error = held ? vformat("Row %d %s", row + 1, what) : vformat("Line %d: row %d %s", reader->get_record_line(), row + 1, what);
			return ERR_INVALID_DATA;
		}
		r_sink.add_row();
		const Dictionary values = record;
		for (const KeyValue<Variant, Variant> &kv : values) {
			// A null is an absent cell, as in every table file.
			if (kv.value.get_type() != Variant::NIL) {
				r_sink.set_cell(_column(String(kv.key)), kv.value);
			}
		}
		row++;
		return OK;
	}

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		if (!_resume(r_context)) {
			return ERR_FILE_CORRUPT;
		}
		const int64_t saved = row;
		const Error err = _skip_to(p_row, r_context);
		if (err == ERR_FILE_EOF) {
			// After the end: the cursor stays at its row.
			r_context.error = vformat("Row %d is after the end of the file.", p_row);
			return _skip_to(saved, r_context) == OK ? ERR_PARAMETER_RANGE_ERROR : ERR_FILE_CORRUPT;
		}
		return err;
	}
};

DataTableRowCursor *open_json_row_cursor(const String &p_path, DataTableCodecContext &r_context) {
	JSONRowCursor *cursor = memnew(JSONRowCursor);
	if (cursor->open(p_path, r_context) != OK) {
		memdelete(cursor);
		return nullptr;
	}
	return cursor;
}
} //namespace

void register_json_row_cursor() {
	DataTable::register_row_cursor("json", &open_json_row_cursor);
}

void unregister_json_row_cursor() {
	DataTable::unregister_row_cursor("json");
}
