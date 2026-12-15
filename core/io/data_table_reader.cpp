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

#include "core/io/data_table.h"
#include "core/io/record_reader.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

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
		// A declared type is the column's type from the start; else the cells decide.
		running_types.push_back(types[column] != Variant::NIL ? types[column] : Variant::VARIANT_MAX);
		applied_types.push_back(Variant::VARIANT_MAX);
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
	if (const DataTableRowCursorOpen opener = DataTable::get_row_cursor_opener(path)) {
		DataTableRowCursor *opened = opener(path, context);
		if (opened) {
			text_cells = opened->has_text_cells();
			float_numbers = opened->has_float_numbers();
		}
		// A file the opener cannot read may still be a legacy file of a codec (a CSV with a key corner cell).
		const DataTable::Format legacy_format = DataTable::get_format_from_path(path);
		const DataTableCodec *legacy = legacy_format == DataTable::FORMAT_MAX ? nullptr : DataTable::get_codec(legacy_format);
		if (opened || legacy == nullptr || !legacy->create_reader) {
			return opened;
		}
		context.error = String();
	}
	const DataTable::Format format = DataTable::get_format_from_path(path);
	const DataTableCodec *codec = DataTable::get_codec(format);
	if (codec == nullptr) {
		context.error = "No DataTable format reads the file.";
		return nullptr;
	}
	text_cells = codec->text_cells;
	float_numbers = codec->float_numbers;
	if (codec->create_reader) {
		Ref<RecordReader> reader = codec->create_reader();
		reader->set_extension(path.get_extension().to_lower());
		if (reader->open_file(path, context.options, context.format) != OK) {
			context.error = reader->get_error_message();
			return nullptr;
		}
		if (reader->is_keyed()) {
			context.key_column = reader->get_key_name();
		}
		return memnew(RecordReaderCursor(reader));
	}
	const Ref<DataTable> table = DataTable::load_table(path, schema, context.options, context.format);
	if (table.is_null()) {
		context.error = "The file cannot be read as a table.";
		return nullptr;
	}
	context.key_column = table->get_key_column();
	// The table has typed its cells already.
	text_cells = false;
	float_numbers = false;
	return memnew(DataTableWholeCursor(table));
}

Error DataTableReader::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema, const Ref<Resource> &p_text_format) {
	close();
	path = p_path;
	schema = p_schema;
	context = DataTableCodecContext();
	context.options = p_options;
	context.format = p_text_format;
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
	running_types.clear();
	applied_types.clear();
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
		// Only the cursor closes: the columns stay until the next open(), so the rows read before can still be
		// appended (read_rows(), the load task's last chunk).
		memdelete(cursor);
		cursor = nullptr;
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
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		if (capture.present[i] && types[i] == Variant::NIL) {
			running_types[i] = widen_type(running_types[i], capture.values[i].get_type());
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

void DataTableChunk::clear() {
	for (Cells &cells : columns) {
		cells.values.clear();
		cells.present.clear();
	}
	rows = 0;
}

int64_t DataTableReader::get_byte_position() const {
	return cursor ? cursor->get_byte_position() : -1;
}

Variant::Type DataTableReader::widen_type(Variant::Type p_a, Variant::Type p_b) {
	if (p_a == Variant::VARIANT_MAX || p_a == p_b) {
		return p_b;
	}
	if (p_b == Variant::VARIANT_MAX) {
		return p_a;
	}
	const bool a_number = p_a == Variant::INT || p_a == Variant::FLOAT;
	const bool b_number = p_b == Variant::INT || p_b == Variant::FLOAT;
	if (a_number && b_number) {
		return Variant::FLOAT;
	}
	const bool a_scalar = a_number || p_a == Variant::BOOL;
	const bool b_scalar = b_number || p_b == Variant::BOOL;
	if ((p_a == Variant::STRING && b_scalar) || (p_b == Variant::STRING && a_scalar)) {
		return Variant::STRING;
	}
	return Variant::NIL;
}

Error DataTableReader::read_chunk(DataTableChunk &r_chunk, int p_max_rows, uint64_t p_max_usec, const SafeFlag *p_cancel) {
	ERR_FAIL_NULL_V_MSG(cursor, ERR_UNCONFIGURED, "The DataTableReader is closed.");
	r_chunk.clear();
	const uint64_t start = p_max_usec > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	while (r_chunk.rows < p_max_rows) {
		if ((r_chunk.rows & 255) == 255) {
			if (p_cancel && p_cancel->is_set()) {
				return OK;
			}
			if (p_max_usec > 0 && OS::get_singleton()->get_ticks_usec() - start >= p_max_usec) {
				return OK;
			}
		}
		const Error err = _read_next(true);
		if (err != OK) {
			return err;
		}
		if (r_chunk.columns.size() < names.size()) {
			r_chunk.columns.resize(names.size());
		}
		for (uint32_t i = 0; i < r_chunk.columns.size(); i++) {
			DataTableChunk::Cells &cells = r_chunk.columns[i];
			// A column that appeared in this chunk has no cells for its earlier rows.
			cells.values.resize(r_chunk.rows);
			cells.present.resize_initialized(r_chunk.rows);
			const bool present = i < capture.values.size() && capture.present[i];
			cells.values.push_back(present ? capture.values[i] : Variant());
			cells.present.push_back(present ? 1 : 0);
		}
		r_chunk.rows++;
	}
	return is_eof() ? ERR_FILE_EOF : OK;
}

void DataTableReader::append_chunk(const Ref<DataTable> &p_table, const DataTableChunk &p_chunk) {
	ERR_FAIL_COND(p_table.is_null());
	LocalVector<int> table_columns;
	table_columns.resize(p_chunk.columns.size());
	for (uint32_t i = 0; i < p_chunk.columns.size(); i++) {
		int column = p_table->find_column(names[i]);
		const Variant::Type type = running_types[i] == Variant::VARIANT_MAX ? Variant::NIL : running_types[i];
		if (column == -1) {
			p_table->add_column(names[i], type);
			column = p_table->get_column_count() - 1;
			applied_types[i] = running_types[i];
		} else if (applied_types[i] != running_types[i] && p_table->get_column_type(column) != type) {
			// The cells widened the column since the last chunk: retype it before the rows arrive.
			p_table->set_column_type(column, type);
			applied_types[i] = running_types[i];
		}
		table_columns[i] = column;
	}
	if (p_table->get_row_count() == 0 && p_table->get_key_column() == StringName() && context.key_column != StringName()) {
		p_table->set_key_column(context.key_column);
	}
	p_table->append_chunk(p_chunk, table_columns);
}

Error DataTableReader::read_rows(const Ref<DataTable> &p_table, int p_max_rows, int p_max_usec) {
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_max_rows <= 0, ERR_INVALID_PARAMETER);
	DataTableChunk chunk;
	const Error err = read_chunk(chunk, p_max_rows, uint64_t(MAX(p_max_usec, 0)));
	if (chunk.rows > 0) {
		append_chunk(p_table, chunk);
	}
	return err;
}

Error DataTableReader::read_object(Object *p_target) {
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

int64_t DataTableReader::read_each_into(Object *p_target, const Callable &p_callback, int64_t p_count) {
	ERR_FAIL_NULL_V(p_target, 0);
	ERR_FAIL_COND_V_MSG(!p_callback.is_valid(), 0, "The callback is not valid.");
	ERR_FAIL_COND_V(p_count < -1, 0);
	// An absent cell gets back the value its property had before the first row, not the one of the row before.
	LocalVector<Variant> initial;
	int64_t rows = 0;
	while (p_count < 0 || rows < p_count) {
		if (_read_next(true) != OK) {
			break;
		}
		for (uint32_t i = initial.size(); i < capture.values.size(); i++) {
			initial.push_back(p_target->get(names[i]));
		}
		for (uint32_t i = 0; i < capture.values.size(); i++) {
			p_target->set(names[i], capture.present[i] ? capture.values[i] : initial[i]);
		}
		rows++;
		const Variant target_arg(p_target);
		const Variant *args[1] = { &target_arg };
		Variant result;
		Callable::CallError call_error;
		p_callback.callp(args, 1, result, call_error);
		ERR_FAIL_COND_V_MSG(call_error.error != Callable::CallError::CALL_OK, rows, vformat("Cannot call the callback: %s.", Variant::get_callable_error_text(p_callback, args, 1, call_error)));
		if (result.get_type() == Variant::BOOL && bool(result)) {
			break;
		}
	}
	return rows;
}

Array DataTableReader::read_columns(int p_count) {
	ERR_FAIL_COND_V(p_count < 0, Array());
	struct Page {
		Variant::Type type = Variant::NIL;
		Vector<int64_t> ints;
		Vector<double> floats;
		Vector<uint8_t> bools;
		PackedStringArray texts;
		Array values;
		LocalVector<uint64_t> absent;
		int absent_count = 0;
	};
	LocalVector<Page> pages;
	int rows = 0;
	while (rows < p_count && !is_eof()) {
		if (_read_next(true) != OK) {
			break;
		}
		while (pages.size() < capture.values.size()) {
			// A column the cursor added in the middle of the page: the rows before have no cell.
			Page page;
			page.type = types[pages.size()];
			page.absent.resize_initialized((rows + 64) / 64);
			for (int row = 0; row < rows; row++) {
				page.absent[row >> 6] |= uint64_t(1) << (row & 63);
			}
			page.absent_count = rows;
			switch (page.type) {
				case Variant::INT:
					page.ints.resize(rows);
					break;
				case Variant::FLOAT:
					page.floats.resize(rows);
					break;
				case Variant::BOOL:
					page.bools.resize(rows);
					break;
				case Variant::STRING:
					page.texts.resize(rows);
					break;
				default:
					page.values.resize(rows);
					break;
			}
			pages.push_back(page);
		}
		for (uint32_t i = 0; i < pages.size(); i++) {
			Page &page = pages[i];
			const bool present = i < capture.values.size() && capture.present[i];
			if (!present) {
				if (page.absent.size() <= uint32_t(rows >> 6)) {
					page.absent.resize_initialized((rows >> 6) + 1); // Grows with the rows, not with `p_count`.
				}
				page.absent[rows >> 6] |= uint64_t(1) << (rows & 63);
				page.absent_count++;
			}
			const Variant &cell = present ? capture.values[i] : Variant();
			switch (page.type) {
				case Variant::INT:
					page.ints.push_back(present ? int64_t(cell) : 0);
					break;
				case Variant::FLOAT:
					page.floats.push_back(present ? double(cell) : 0.0);
					break;
				case Variant::BOOL:
					page.bools.push_back(present && bool(cell) ? 1 : 0);
					break;
				case Variant::STRING:
					page.texts.push_back(present ? String(cell) : String());
					break;
				case Variant::STRING_NAME:
					page.values.push_back(present ? StringName(cell) : StringName());
					break;
				default:
					page.values.push_back(cell);
					break;
			}
		}
		rows++;
	}
	Array result;
	page_absent.clear();
	for (uint32_t i = 0; i < pages.size(); i++) {
		Page &page = pages[i];
		switch (page.type) {
			case Variant::INT:
				result.push_back(page.ints);
				break;
			case Variant::FLOAT:
				result.push_back(page.floats);
				break;
			case Variant::BOOL:
				result.push_back(page.bools);
				break;
			case Variant::STRING:
				result.push_back(page.texts);
				break;
			default:
				result.push_back(page.values);
				break;
		}
		PackedInt64Array bits;
		if (page.absent_count > 0) {
			bits.resize((rows + 63) / 64);
			for (int w = 0; w < bits.size(); w++) {
				bits.write[w] = w < int(page.absent.size()) ? int64_t(page.absent[w]) : 0;
			}
		}
		page_absent.push_back(bits);
	}
	return result;
}

PackedInt64Array DataTableReader::get_absent_cells(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, page_absent.size(), PackedInt64Array());
	return page_absent[p_column];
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
	ClassDB::bind_method(D_METHOD("open", "path", "options", "schema", "text_format"), &DataTableReader::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<DataTableSchema>()), DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("close"), &DataTableReader::close);
	ClassDB::bind_method(D_METHOD("is_open"), &DataTableReader::is_open);
	ClassDB::bind_method(D_METHOD("is_eof"), &DataTableReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_columns"), &DataTableReader::get_columns);
	ClassDB::bind_method(D_METHOD("get_key_column"), &DataTableReader::get_key_column);
	ClassDB::bind_method(D_METHOD("get_row_count"), &DataTableReader::get_row_count);
	ClassDB::bind_method(D_METHOD("get_row_index"), &DataTableReader::get_row_index);
	ClassDB::bind_method(D_METHOD("read_row"), &DataTableReader::read_row);
	ClassDB::bind_method(D_METHOD("read_rows", "table", "max_rows", "max_usec"), &DataTableReader::read_rows, DEFVAL(4096), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("read_object", "target"), &DataTableReader::read_object);
	ClassDB::bind_method(D_METHOD("read_each_into", "target", "callback", "count"), &DataTableReader::read_each_into, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("read_columns", "count"), &DataTableReader::read_columns);
	ClassDB::bind_method(D_METHOD("get_absent_cells", "column"), &DataTableReader::get_absent_cells);
	ClassDB::bind_method(D_METHOD("seek_row", "row"), &DataTableReader::seek_row);
}
