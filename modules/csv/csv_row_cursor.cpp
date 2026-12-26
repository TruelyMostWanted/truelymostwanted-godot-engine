/**************************************************************************/
/*  csv_row_cursor.cpp                                                    */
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

#include "csv_row_cursor.h"

#include "csv_options.h"
#include "csv_reader.h"

#include "core/io/data_table.h"
#include "core/io/record_window.h"

namespace {
// Takes the rows a seek skips.
class SkippedRows : public DataTableRowSink {
public:
	virtual int add_column(const StringName &p_name, Variant::Type p_type) override { return 0; }
	virtual void add_row() override {}
	virtual void set_cell(int p_column, const Variant &p_value) override {}
};

// The rows of a CSV file one at a time. Every cell is text; the reader types it.
class CSVRowCursor : public DataTableRowCursor {
	String path;
	Ref<CSVReader> reader;
	PackedStringArray names;
	int64_t row = 0;
	bool ended = false; // A read found no further record.
	RecordFileStamp stamp;
	// Where every INDEX_ROWS-th row begins, noted while the rows are read (#919).
	static constexpr int64_t INDEX_ROWS = 64;
	struct Place {
		int64_t position = 0;
		int line = 0;
	};
	LocalVector<Place> places;

	void _note_place() {
		if (row % INDEX_ROWS == 0 && row / INDEX_ROWS == int64_t(places.size())) {
			places.push_back({ reader->get_byte_position(), reader->get_byte_line() });
		}
	}
	bool _resume(DataTableCodecContext &r_context) {
		if (stamp.resume(path)) {
			return true;
		}
		r_context.error = "The file changed since it was opened.";
		return false;
	}

	// CSVReader only reads forward: a row before the current one, or far behind it, starts at the last known place before it.
	Error _skip_to(int64_t p_row, DataTableCodecContext &r_context) {
		const int64_t place = MIN(p_row / INDEX_ROWS, int64_t(places.size()) - 1);
		if (place >= 0 && (p_row < row || place * INDEX_ROWS > row) && reader->jump_record(places[place].position, places[place].line)) {
			row = place * INDEX_ROWS;
			ended = false;
		} else if (p_row < row && open(path, r_context) != OK) {
			return ERR_CANT_OPEN;
		}
		SkippedRows skipped;
		while (row < p_row) {
			const Error err = read_row(skipped, r_context);
			if (err != OK) {
				return err;
			}
		}
		return OK;
	}

public:
	Error open(const String &p_path, DataTableCodecContext &r_context) {
		path = p_path;
		row = 0;
		ended = false;
		places.clear();
		stamp.take(p_path);
		reader = CSVReader::open(p_path);
		// The rows of a table go into classes and layouts, which take a column by its name in any case.
		if (reader.is_null() || !reader->refuse_similar_names() || !reader->is_open()) {
			r_context.error = reader.is_valid() && !reader->get_result()->is_ok() ? reader->get_result()->get_error_message() : vformat("Cannot open \"%s\".", p_path);
			return ERR_CANT_OPEN;
		}
		names = reader->get_column_names();
		return OK;
	}

	virtual int get_column_count() const override { return names.size(); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::NIL; }
	virtual int64_t get_row_count() const override { return is_eof() ? row : -1; }
	virtual int64_t get_byte_position() const override { return reader.is_null() ? -1 : reader->get_byte_position(); }
	virtual bool has_text_cells() const override { return true; }
	virtual bool is_eof() const override {
		return ended || reader.is_null() || reader->is_eof();
	}

	virtual void release_file() override {
		reader->release_file(path);
		stamp.release();
	}
	virtual bool is_file_changed() const override { return stamp.is_changed(path); }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (!_resume(r_context)) {
			return ERR_FILE_CORRUPT;
		}
		if (!ended) {
			_note_place();
		}
		const LocalVector<String> *cells = ended ? nullptr : reader->read_cells();
		if (cells == nullptr) {
			if (!ended && !reader->get_result()->is_ok()) {
				ended = true;
				const int line = reader->get_result()->get_error_line();
				const String message = reader->get_result()->get_error_message();
				r_context.error = line > 0 ? vformat("Line %d: %s", line, message) : message;
				return reader->get_result()->get_error();
			}
			ended = true;
			return ERR_FILE_EOF;
		}
		r_sink.add_row();
		for (uint32_t column = 0; column < cells->size(); column++) {
			// An empty cell is absent, as in every table file.
			if (!(*cells)[column].is_empty()) {
				r_sink.set_cell(column, (*cells)[column]);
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

DataTableRowCursor *open_csv_row_cursor(const String &p_path, DataTableCodecContext &r_context) {
	CSVRowCursor *cursor = memnew(CSVRowCursor);
	if (cursor->open(p_path, r_context) != OK) {
		memdelete(cursor);
		return nullptr;
	}
	return cursor;
}
} //namespace

void register_csv_row_cursor() {
	DataTable::register_row_cursor("csv,tsv", &open_csv_row_cursor);
}

void unregister_csv_row_cursor() {
	DataTable::unregister_row_cursor("csv,tsv");
}
