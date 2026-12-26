/**************************************************************************/
/*  parquet_row_cursor.cpp                                                */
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

#include "parquet_row_cursor.h"

#include "parquet_reader.h"

#include "core/io/data_table.h"
#include "core/templates/hash_set.h"

namespace {
// The rows of a Parquet file one at a time, with one page per column in memory. A column that cannot be read stays as a column
// without a type and without cells, a warning names it.
class ParquetRowCursor : public DataTableRowCursor {
	struct Column {
		StringName name;
		Variant::Type type = Variant::NIL;
		uint32_t source = 0; // The column in the file.
	};

	Ref<ParquetReader> reader;
	LocalVector<Column> columns;
	LocalVector<Variant> cells; // Reused by every row, one per column of the file.

public:
	Error open(const String &p_path, DataTableCodecContext &r_context) {
		reader = ParquetReader::open(p_path);
		if (!reader->is_open()) {
			r_context.error = reader->get_result()->get_error_message();
			return reader->get_result()->get_error();
		}
		reader->leave_out_unreadable_columns();
		const TypedArray<DataLayoutColumn> file_columns = reader->get_columns();
		HashSet<StringName> names;
		PackedStringArray issues;
		for (int i = 0; i < file_columns.size(); i++) {
			const Ref<DataLayoutColumn> file_column = file_columns[i];
			const String issue = reader->get_column_issue(i);
			if (!issue.is_empty()) {
				issues.push_back(issue);
			}
			// A table has each name once: the second column of a name cannot be read anyway.
			if (!names.has(file_column->get_name())) {
				names.insert(file_column->get_name());
				Column column;
				column.name = file_column->get_name();
				column.type = file_column->get_value_type();
				column.source = uint32_t(i);
				columns.push_back(column);
			}
		}
		if (!issues.is_empty()) {
			r_context.warning = vformat("Reading \"%s\" without the values of %d columns: %s", p_path, issues.size(), String(" ").join(issues));
		}
		return OK;
	}

	virtual int get_column_count() const override { return int(columns.size()); }
	virtual StringName get_column_name(int p_column) const override { return columns[p_column].name; }
	virtual Variant::Type get_column_type(int p_column) const override { return columns[p_column].type; }
	virtual int64_t get_row_count() const override { return reader->get_record_count(); }
	virtual bool is_eof() const override { return reader->is_eof(); }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (!reader->read_cells(cells)) {
			const Ref<DataResult> result = reader->get_result();
			r_context.error = result->get_error_message();
			return result->is_ok() ? ERR_FILE_EOF : result->get_error();
		}
		r_sink.add_row();
		for (uint32_t i = 0; i < columns.size(); i++) {
			const Variant &cell = cells[columns[i].source];
			if (cell.get_type() != Variant::NIL) {
				r_sink.set_cell(int(i), cell);
			}
		}
		return OK;
	}

	virtual void release_file() override { reader->release_file(); }
	virtual bool is_file_changed() const override { return reader->is_file_changed(); }

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		const Error seek_error = reader->seek_record(p_row);
		if (seek_error != OK) {
			r_context.error = vformat("Row %d is after the end of the file.", p_row);
		}
		return seek_error;
	}
};

DataTableRowCursor *open_parquet_row_cursor(const String &p_path, DataTableCodecContext &r_context) {
	ParquetRowCursor *cursor = memnew(ParquetRowCursor);
	if (cursor->open(p_path, r_context) != OK) {
		memdelete(cursor);
		return nullptr;
	}
	return cursor;
}
} //namespace

void register_parquet_row_cursor() {
	DataTable::register_row_cursor("parquet", &open_parquet_row_cursor);
}

void unregister_parquet_row_cursor() {
	DataTable::unregister_row_cursor("parquet");
}
