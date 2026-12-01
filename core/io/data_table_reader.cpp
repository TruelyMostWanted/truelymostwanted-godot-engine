/**************************************************************************/
/*  data_table_reader.cpp                                                 */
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

#include "data_table_reader.h"

#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/object/class_db.h"

// The rows of a CSV file through CSVReader. CSVReader knows its end only after a read, so one row is read ahead.
class DataTableCSVCursor : public DataTableRowCursor {
	Ref<CSVReader> reader;
	LocalVector<StringName> names;
	// The row read ahead and its index.
	PackedStringArray next;
	int64_t row = 0;

	void _read_ahead() {
		next = reader->read_row();
		for (int i = names.size(); i < next.size(); i++) {
			names.push_back(vformat("column_%d", i + 1));
		}
	}

public:
	bool open(const String &p_path, DataTableCodecContext &r_context) {
		Ref<SerializerOptions> options = r_context.options;
		if (r_context.extension == "tsv" && options->get_csv_delimiter() == ",") {
			options = options->duplicate();
			options->set_csv_delimiter("\t");
		}
		reader = CSVReader::open(p_path, options);
		if (reader.is_null()) {
			r_context.error = "The CSV file cannot be read.";
			return false;
		}
		for (const String &name : reader->get_header()) {
			names.push_back(name.is_empty() ? StringName(vformat("column_%d", names.size() + 1)) : StringName(name));
		}
		_read_ahead();
		return true;
	}

	virtual int get_column_count() const override { return names.size(); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::NIL; }
	virtual int64_t get_row_count() const override { return -1; }
	// A row has one cell at least; no cells is the end (or a read error).
	virtual bool is_eof() const override { return next.is_empty(); }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (next.is_empty()) {
			return ERR_FILE_EOF;
		}
		r_sink.add_row();
		for (int i = 0; i < next.size(); i++) {
			r_sink.set_cell(i, next[i]);
		}
		row++;
		_read_ahead();
		return OK;
	}

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		const Error err = reader->seek_row(p_row);
		if (err == ERR_FILE_EOF && reader->seek_row(row) == OK) {
			// After the end: back to the row read ahead.
			r_context.error = vformat("Row %d is after the end of the file.", p_row);
			_read_ahead();
			return ERR_PARAMETER_RANGE_ERROR;
		}
		if (err != OK) {
			r_context.error = vformat("The CSV file cannot be read up to row %d.", p_row);
			return err == ERR_FILE_EOF ? ERR_FILE_CORRUPT : err;
		}
		row = p_row;
		_read_ahead();
		return OK;
	}

	virtual ~DataTableCSVCursor() override {
		if (reader.is_valid()) {
			reader->close();
		}
	}
};

// The formats without a cursor: the file is read once into a table, whose rows are then iterated.
class DataTableWholeCursor : public DataTableRowCursor {
	Ref<DataTable> table;
	int64_t row = 0;

public:
	explicit DataTableWholeCursor(const Ref<DataTable> &p_table) :
			table(p_table) {}

	virtual int get_column_count() const override { return table->get_column_count(); }
	virtual StringName get_column_name(int p_column) const override { return table->get_column_name(p_column); }
	virtual Variant::Type get_column_type(int p_column) const override { return table->get_column_type(p_column); }
	virtual int64_t get_row_count() const override { return table->get_row_count(); }
	virtual bool is_eof() const override { return row >= table->get_row_count(); }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (is_eof()) {
			return ERR_FILE_EOF;
		}
		r_sink.add_row();
		for (int column = 0; column < table->get_column_count(); column++) {
			if (table->has_cell(row, column)) {
				r_sink.set_cell(column, table->get_cell(row, column));
			}
		}
		row++;
		return OK;
	}

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		if (p_row < 0 || p_row > table->get_row_count()) {
			r_context.error = vformat("Row %d is outside the %d rows.", p_row, table->get_row_count());
			return ERR_PARAMETER_RANGE_ERROR;
		}
		row = p_row;
		return OK;
	}
};

int DataTableRowCapture::add_column(const StringName &p_name, Variant::Type p_type) {
	for (uint32_t i = 0; i < names.size(); i++) {
		if (names[i] == p_name) {
			return i;
		}
	}
	names.push_back(p_name);
	return names.size() - 1;
}

void DataTableRowCapture::add_row() {
	for (uint8_t &flag : present) {
		flag = 0;
	}
}

void DataTableRowCapture::reserve_columns(uint32_t p_count) {
	if (values.size() < p_count) {
		values.resize(p_count);
		present.resize_initialized(p_count);
	}
}

Variant &DataTableRowCapture::slot(int p_column) {
	reserve_columns(p_column + 1);
	present[p_column] = 1;
	return values[p_column];
}

void DataTableRowCapture::set_cell(int p_column, const Variant &p_value) {
	ERR_FAIL_COND(p_column < 0);
	slot(p_column) = p_value;
}

void DataTableRowCapture::set_int(int p_column, int64_t p_value) {
	ERR_FAIL_COND(p_column < 0);
	slot(p_column) = p_value;
}

void DataTableRowCapture::set_float(int p_column, double p_value) {
	ERR_FAIL_COND(p_column < 0);
	slot(p_column) = p_value;
}

void DataTableRowCapture::set_bool(int p_column, bool p_value) {
	ERR_FAIL_COND(p_column < 0);
	slot(p_column) = p_value;
}

void DataTableRowCapture::set_text(int p_column, const char *p_utf8, uint32_t p_length) {
	ERR_FAIL_COND(p_column < 0);
	slot(p_column) = String::utf8(p_utf8, p_length);
}

void DataTableReader::_sync_columns() {
	for (int column = names.size(); column < cursor->get_column_count(); column++) {
		names.push_back(cursor->get_column_name(column));
	}
	for (uint32_t column = keys.size(); column < names.size(); column++) {
		keys.push_back(String(names[column]));
		types.push_back(_get_column_type(column));
	}
}

Variant::Type DataTableReader::_get_column_type(int p_column) const {
	const int field = schema.is_valid() ? schema->find_column(names[p_column]) : -1;
	if (field != -1) {
		return Ref<DataTableColumn>(schema->get_columns()[field])->get_value_type();
	}
	return p_column < cursor->get_column_count() ? cursor->get_column_type(p_column) : Variant::NIL;
}

DataTableRowCursor *DataTableReader::_open_cursor() {
	context.error = String();
	const DataTable::Format format = DataTable::get_format_from_path(path);
	const DataTableCodec *codec = DataTable::get_codec(format);
	if (codec == nullptr) {
		context.error = "No DataTable format reads the file.";
		return nullptr;
	}
	text_cells = codec->text_cells;
	float_numbers = codec->float_numbers;
	if (codec->open_cursor) {
		return codec->open_cursor(path, context);
	}
	if (format == DataTable::FORMAT_CSV) {
		DataTableCSVCursor *csv = memnew(DataTableCSVCursor);
		if (!csv->open(path, context)) {
			memdelete(csv);
			return nullptr;
		}
		return csv;
	}
	const Ref<DataTable> table = DataTable::load_table(path, schema, context.options);
	if (table.is_null()) {
		context.error = "The file cannot be read as a table.";
		return nullptr;
	}
	// The table has typed its cells already.
	text_cells = false;
	float_numbers = false;
	return memnew(DataTableWholeCursor(table));
}

Error DataTableReader::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema) {
	close();
	path = p_path;
	schema = p_schema;
	context = DataTableCodecContext();
	context.options = p_options;
	if (context.options.is_null()) {
		context.options.instantiate();
	}
	context.extension = p_path.get_extension().to_lower();
	if (schema.is_valid()) {
		for (const Variant &field : schema->get_columns()) {
			const Ref<DataTableColumn> column = field;
			if (column.is_valid()) {
				context.expected_columns[String(column->get_column_name())] = int(column->get_value_type());
			}
		}
	}
	cursor = _open_cursor();
	ERR_FAIL_NULL_V_MSG(cursor, ERR_CANT_OPEN, vformat("Cannot open \"%s\" as a table: %s", p_path, context.error));
	_sync_columns();
	return OK;
}

void DataTableReader::close() {
	if (cursor) {
		memdelete(cursor);
		cursor = nullptr;
	}
	names.clear();
	keys.clear();
	types.clear();
	capture.values.clear();
	capture.present.clear();
	row_index = 0;
}

bool DataTableReader::is_eof() const {
	return cursor == nullptr || cursor->is_eof();
}

TypedArray<DataTableColumn> DataTableReader::get_columns() const {
	TypedArray<DataTableColumn> columns;
	for (uint32_t i = 0; i < names.size(); i++) {
		const int field = schema.is_valid() ? schema->find_column(names[i]) : -1;
		Ref<DataTableColumn> column;
		if (field != -1) {
			column = Ref<DataTableColumn>(schema->get_columns()[field])->duplicate();
		} else {
			column.instantiate();
			column->set_column_name(names[i]);
			column->set_value_type(_get_column_type(i));
		}
		columns.push_back(column);
	}
	return columns;
}

int64_t DataTableReader::get_row_count() const {
	return cursor ? cursor->get_row_count() : 0;
}

Error DataTableReader::_read_next(bool p_convert) {
	ERR_FAIL_NULL_V_MSG(cursor, ERR_UNCONFIGURED, "The DataTableReader is closed.");
	if (cursor->is_eof()) {
		return ERR_FILE_EOF;
	}
	const Error err = cursor->read_row(capture, context);
	if (err != OK) {
		const String message = vformat("Cannot read row %d of \"%s\": %s", row_index, path, context.error);
		close();
		ERR_FAIL_V_MSG(err, message);
	}
	_sync_columns();
	capture.reserve_columns(names.size());
	row_index++;
	if (!p_convert) {
		return OK;
	}
	const bool infer = context.options->is_infer_types();
	const bool as_is = !text_cells && !float_numbers;
	Variant value;
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		if (!capture.present[i]) {
			continue;
		}
		const Variant::Type type = types[i];
		Variant &cell = capture.values[i];
		if (as_is && (type == Variant::NIL || type == cell.get_type())) {
			continue; // The cell has the type of its column (binary): nothing to convert.
		}
		if (float_numbers && type == Variant::NIL && cell.get_type() == Variant::FLOAT && double(cell) == Math::floor(double(cell)) && Math::abs(double(cell)) < 9007199254740992.0) {
			cell = int64_t(double(cell));
		} else if (DataTable::convert_read_cell(type, cell, text_cells, infer, value)) {
			cell = value;
		} else {
			// Like DataTable.load(): a cell that does not convert to its column type is absent.
			capture.present[i] = 0;
		}
	}
	return OK;
}

Error DataTableReader::read_row_cells(const LocalVector<Variant> *&r_cells, const LocalVector<uint8_t> *&r_present) {
	const Error err = _read_next(true);
	r_cells = &capture.values;
	r_present = &capture.present;
	return err;
}

Dictionary DataTableReader::_get_row() const {
	Dictionary row;
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		if (capture.present[i]) {
			row[keys[i]] = capture.values[i];
		}
	}
	return row;
}

Dictionary DataTableReader::read_row() {
	return _read_next(true) == OK ? _get_row() : Dictionary();
}

TypedArray<Dictionary> DataTableReader::read_rows(int p_count) {
	ERR_FAIL_COND_V(p_count < 0, TypedArray<Dictionary>());
	TypedArray<Dictionary> rows;
	for (int i = 0; i < p_count && !is_eof(); i++) {
		if (_read_next(true) != OK) {
			break;
		}
		rows.push_back(_get_row());
	}
	return rows;
}

Error DataTableReader::read_into(Object *p_target) {
	ERR_FAIL_NULL_V(p_target, ERR_INVALID_PARAMETER);
	const Error err = _read_next(true);
	if (err != OK) {
		return err;
	}
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		if (capture.present[i]) {
			p_target->set(names[i], capture.values[i]);
		}
	}
	return OK;
}

Error DataTableReader::_skip_to(int64_t p_row) {
	if (cursor) {
		memdelete(cursor);
	}
	cursor = _open_cursor();
	row_index = 0;
	ERR_FAIL_NULL_V_MSG(cursor, ERR_CANT_OPEN, vformat("Cannot open \"%s\" again: %s", path, context.error));
	while (row_index < p_row) {
		const Error err = _read_next(false);
		if (err != OK) {
			return err == ERR_FILE_EOF ? ERR_PARAMETER_RANGE_ERROR : err;
		}
	}
	return OK;
}

Error DataTableReader::seek_row(int64_t p_row) {
	ERR_FAIL_NULL_V_MSG(cursor, ERR_UNCONFIGURED, "The DataTableReader is closed.");
	ERR_FAIL_COND_V_MSG(p_row < 0, ERR_PARAMETER_RANGE_ERROR, "The row must not be negative.");
	const int64_t previous = row_index;
	Error err = cursor->seek_row(p_row, context);
	if (err == ERR_UNAVAILABLE) {
		// The cursor cannot seek: open it again and skip the rows before; past the end, back to the previous row.
		err = _skip_to(p_row);
		if (err == ERR_PARAMETER_RANGE_ERROR && _skip_to(previous) != OK) {
			close();
		}
	}
	if (err == OK) {
		row_index = p_row;
		return OK;
	}
	if (err == ERR_PARAMETER_RANGE_ERROR) {
		// The reader stays at its row.
		ERR_FAIL_V_MSG(err, vformat("Cannot seek row %d of \"%s\": it is after the end.", p_row, path));
	}
	// An error of the file leaves the cursor in the middle of a row: the reader closes.
	const String message = vformat("Cannot seek row %d of \"%s\": %s", p_row, path, context.error);
	close();
	ERR_FAIL_V_MSG(err, message);
}

DataTableReader::~DataTableReader() {
	close();
}

void DataTableReader::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open", "path", "options", "schema"), &DataTableReader::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<DataTableSchema>()));
	ClassDB::bind_method(D_METHOD("close"), &DataTableReader::close);
	ClassDB::bind_method(D_METHOD("is_open"), &DataTableReader::is_open);
	ClassDB::bind_method(D_METHOD("is_eof"), &DataTableReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_columns"), &DataTableReader::get_columns);
	ClassDB::bind_method(D_METHOD("get_row_count"), &DataTableReader::get_row_count);
	ClassDB::bind_method(D_METHOD("get_row_index"), &DataTableReader::get_row_index);
	ClassDB::bind_method(D_METHOD("read_row"), &DataTableReader::read_row);
	ClassDB::bind_method(D_METHOD("read_rows", "count"), &DataTableReader::read_rows);
	ClassDB::bind_method(D_METHOD("read_into", "target"), &DataTableReader::read_into);
	ClassDB::bind_method(D_METHOD("seek_row", "row"), &DataTableReader::seek_row);
}
