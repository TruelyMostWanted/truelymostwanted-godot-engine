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

#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/io/resource_tree_mapper.h"
#include "core/object/class_db.h"
#include "core/object/second_property_name.h"
#include "core/os/os.h"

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
		if (names[column] == StringName() && !unnamed_column) {
			unnamed_column = true;
			if (warnings_enabled) {
				warn_unnamed_column();
			}
		}
	}
}

void DataTableReader::warn_unnamed_column() const {
	WARN_PRINT(vformat("\"%s\" has values under an empty key or column name. They are left out: a column needs a name.", path));
}

Variant::Type DataTableReader::_get_column_type(int p_column) const {
	const int field = DataTable::find_layout_column(layout, names[p_column]);
	if (field != -1) {
		return Ref<DataLayoutColumn>(layout->get_columns()[field])->get_value_type();
	}
	return p_column < cursor->get_column_count() ? cursor->get_column_type(p_column) : Variant::NIL;
}

DataTableRowCursor *DataTableReader::_open_cursor() {
	context.error = String();
	const DataTableRowCursorOpen opener = DataTable::get_row_cursor_opener(path);
	if (opener == nullptr) {
		context.error = DataTable::get_removed_format_error(path);
		if (!context.error.is_empty()) {
			return nullptr;
		}
		context.error = "A DataTableReader reads SQLite, CSV, JSON and Parquet files. Read an INI, XML, YAML or TOML file with the reader of its module (INIReader, XMLReader, YAMLReader, TOMLReader).";
		return nullptr;
	}
	DataTableRowCursor *opened = opener(path, context);
	if (opened) {
		text_cells = opened->has_text_cells();
		float_numbers = opened->has_float_numbers();
	}
	return opened;
}

Error DataTableReader::open(const String &p_path, const Ref<DataLayout> &p_layout) {
	close();
	path = p_path;
	layout = p_layout;
	context = DataTableCodecContext();
	cursor = _open_cursor();
	ERR_FAIL_NULL_V_MSG(cursor, ERR_CANT_OPEN, vformat("Cannot open \"%s\" as a table: %s", p_path, context.error));
	_sync_columns();
	if (warnings_enabled && !context.warning.is_empty()) {
		WARN_PRINT(context.warning);
	}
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
	file_changed = false;
	unnamed_column = false;
}

void DataTableReader::release_file() {
	if (cursor) {
		cursor->release_file();
	}
}

bool DataTableReader::is_eof() const {
	return cursor == nullptr || cursor->is_eof();
}

TypedArray<DataLayoutColumn> DataTableReader::get_columns() const {
	TypedArray<DataLayoutColumn> columns;
	for (uint32_t i = 0; i < names.size(); i++) {
		const int field = DataTable::find_layout_column(layout, names[i]);
		Ref<DataLayoutColumn> column;
		if (field != -1) {
			column = Ref<DataLayoutColumn>(layout->get_columns()[field])->duplicate();
		} else {
			column.instantiate();
			column->set_name(names[i]);
			column->set_value_type(_get_column_type(i));
		}
		columns.push_back(column);
	}
	return columns;
}

int64_t DataTableReader::get_row_count() const {
	return cursor ? cursor->get_row_count() : 0;
}

Error DataTableReader::_read_cursor_row(DataTableRowSink &r_sink) {
	ERR_FAIL_NULL_V_MSG(cursor, ERR_UNCONFIGURED, "The DataTableReader is closed.");
	if (cursor->is_eof()) {
		return ERR_FILE_EOF;
	}
	const Error err = cursor->read_row(r_sink, context);
	if (err != OK) {
		const String message = vformat("Cannot read row %d of \"%s\": %s", row_index, path, context.error);
		// Only the cursor closes: the columns stay until the next open(), so the rows read before can still be
		// appended (read_rows(), the load task's last chunk).
		file_changed = cursor->is_file_changed();
		memdelete(cursor);
		cursor = nullptr;
		ERR_FAIL_V_MSG(err, message);
	}
	_sync_columns();
	row_index++;
	return OK;
}

bool DataTableReader::_convert_cell(int p_column, Variant &r_cell) const {
	const Variant::Type type = types[p_column];
	if (!text_cells && !float_numbers && (type == Variant::NIL || type == r_cell.get_type())) {
		return true; // The cell has the type of its column: nothing to convert.
	}
	if (float_numbers && type == Variant::NIL && r_cell.get_type() == Variant::FLOAT && double(r_cell) == Math::floor(double(r_cell)) && Math::abs(double(r_cell)) < 9007199254740992.0) {
		r_cell = int64_t(double(r_cell));
		return true;
	}
	Variant value;
	if (!DataTable::convert_read_cell(type, r_cell, text_cells, true, value)) {
		return false;
	}
	r_cell = value;
	return true;
}

Error DataTableReader::_read_next(bool p_convert) {
	const Error err = _read_cursor_row(capture);
	if (err != OK) {
		return err;
	}
	capture.reserve_columns(names.size());
	for (uint32_t i = 0; unnamed_column && i < names.size(); i++) {
		if (_is_left_out(i)) {
			capture.present[i] = 0;
		}
	}
	if (!p_convert) {
		return OK;
	}
	refused_texts.clear();
	refused_texts.resize_initialized(names.size());
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		if (capture.present[i] && !_convert_cell(i, capture.values[i])) {
			// A cell that does not convert to its column type is absent.
			capture.present[i] = 0;
			refused_texts[i] = capture.values[i].is_string();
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

void DataTableReader::_prepare_columns(const Ref<DataTable> &p_table, uint32_t p_count, LocalVector<int> &r_columns) {
	r_columns.resize(p_count);
	for (uint32_t i = 0; i < p_count; i++) {
		if (_is_left_out(i)) {
			r_columns[i] = -1;
			continue;
		}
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
		r_columns[i] = column;
	}
	if (p_table->get_row_count() == 0 && p_table->get_key_column() == StringName() && context.key_column != StringName()) {
		p_table->set_key_column(context.key_column);
	}
}

void DataTableReader::append_chunk(const Ref<DataTable> &p_table, const DataTableChunk &p_chunk) {
	ERR_FAIL_COND(p_table.is_null());
	LocalVector<int> table_columns;
	_prepare_columns(p_table, p_chunk.columns.size(), table_columns);
	p_table->append_chunk(p_chunk, table_columns);
}

Variant DataTableRowBatch::Cells::get(uint32_t p_row) const {
	switch (type) {
		case Variant::INT:
			return ints[p_row];
		case Variant::FLOAT:
			return floats[p_row];
		case Variant::BOOL:
			return bools[p_row] != 0;
		case Variant::STRING:
			return texts.get(p_row);
		case Variant::NIL:
			return values[p_row];
		default:
			return Variant();
	}
}

void DataTableRowBatch::Cells::_resize_cells(uint32_t p_rows) {
	switch (type) {
		case Variant::INT:
			ints.resize_initialized(p_rows);
			break;
		case Variant::FLOAT:
			floats.resize_initialized(p_rows);
			break;
		case Variant::BOOL:
			bools.resize_initialized(p_rows);
			break;
		case Variant::STRING:
			texts.resize(p_rows);
			break;
		case Variant::NIL:
			values.resize(p_rows);
			break;
		default:
			break;
	}
}

void DataTableRowBatch::Cells::resize(uint32_t p_rows) {
	if (present.size() != p_rows) {
		_resize_cells(p_rows);
		present.resize_initialized(p_rows);
	}
}

bool DataTableRowBatch::Cells::_start(uint32_t p_row, Variant::Type p_type) {
	resize(p_row); // The rows between have no cell; a cell that is set again is replaced.
	if (type == p_type) {
		return type != Variant::NIL;
	}
	if (type == Variant::VARIANT_MAX) {
		type = p_type;
		_resize_cells(p_row);
		return type != Variant::NIL;
	}
	if (type != Variant::NIL) {
		// A cell of another type: every cell keeps its own type from here.
		values.reserve(p_row + 1);
		for (uint32_t row = 0; row < p_row; row++) {
			values.push_back(present[row] ? get(row) : Variant());
		}
		type = Variant::NIL;
		ints.reset();
		floats.reset();
		bools.reset();
		texts.clear();
	}
	return false;
}

void DataTableRowBatch::Cells::set(uint32_t p_row, const Variant &p_value) {
	const Variant::Type value_type = p_value.get_type();
	const bool scalar = value_type == Variant::INT || value_type == Variant::FLOAT || value_type == Variant::BOOL || value_type == Variant::STRING;
	if (!_start(p_row, scalar ? value_type : Variant::NIL)) {
		values.push_back(p_value);
	} else if (value_type == Variant::INT) {
		ints.push_back(p_value.operator int64_t());
	} else if (value_type == Variant::FLOAT) {
		floats.push_back(p_value.operator double());
	} else if (value_type == Variant::BOOL) {
		bools.push_back(p_value.operator bool() ? 1 : 0);
	} else if (!texts.append(p_value.operator String())) {
		texts.append(nullptr, 0); // Over 4 GiB of text in one column.
	}
	present.push_back(1);
}

void DataTableRowBatch::Cells::set_text(uint32_t p_row, const char *p_utf8, uint32_t p_length) {
	if (!_start(p_row, Variant::STRING)) {
		values.push_back(String::utf8(p_utf8, p_length));
	} else if (!texts.append(p_utf8, p_length)) {
		texts.append(nullptr, 0); // Over 4 GiB of text in one column.
	}
	present.push_back(1);
}

class DataTableReader::BatchSink : public DataTableRowSink {
	DataTableReader &reader;
	DataTableRowBatch &batch;

	// A cursor may add a column with its first cell.
	bool _has_column(int p_column) {
		if (p_column >= int(batch.columns.size())) {
			reader._sync_columns();
			batch.columns.resize(reader.names.size());
		}
		return p_column >= 0 && p_column < int(batch.columns.size());
	}

public:
	virtual int add_column(const StringName &p_name, Variant::Type p_type) override { return reader.capture.add_column(p_name, p_type); }
	virtual void add_row() override {}

	virtual void set_cell(int p_column, const Variant &p_value) override {
		ERR_FAIL_COND(!_has_column(p_column));
		if (reader._is_left_out(p_column)) {
			return;
		}
		DataTableRowBatch::Cells &cells = batch.columns[p_column];
		Variant cell = p_value;
		if (reader._convert_cell(p_column, cell)) {
			cells.set(batch.rows, cell);
		} else {
			cells.resize(batch.rows); // A cell that does not convert to its column type is absent.
		}
	}

	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override {
		ERR_FAIL_COND(!_has_column(p_column));
		if (reader._is_left_out(p_column)) {
			return;
		}
		const Variant::Type type = reader.types[p_column];
		bool plain = type == Variant::STRING || (type == Variant::NIL && !reader.text_cells);
		for (uint32_t i = 0; i < p_length && plain; i++) {
			plain = uint8_t(p_utf8[i]) - 1u < 0x7F; // ASCII without NUL: the bytes are the text. String reads the rest, with its checks.
		}
		if (plain) {
			batch.columns[p_column].set_text(batch.rows, p_utf8, p_length);
		} else {
			set_cell(p_column, String::utf8(p_utf8, p_length));
		}
	}

	BatchSink(DataTableReader &p_reader, DataTableRowBatch &r_batch) :
			reader(p_reader), batch(r_batch) {}
};

Error DataTableReader::_read_batch(DataTableRowBatch &r_batch, int p_max_rows, uint64_t p_max_usec) {
	const uint64_t start = p_max_usec > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	BatchSink sink(*this, r_batch);
	Error err = OK;
	while (r_batch.rows < p_max_rows) {
		if (p_max_usec > 0 && (r_batch.rows & 255) == 255 && OS::get_singleton()->get_ticks_usec() - start >= p_max_usec) {
			break;
		}
		err = _read_cursor_row(sink);
		if (err != OK) {
			break;
		}
		r_batch.rows++;
	}
	if (r_batch.rows == 0) {
		return err;
	}
	r_batch.columns.resize(names.size());
	for (uint32_t i = 0; i < r_batch.columns.size(); i++) {
		DataTableRowBatch::Cells &cells = r_batch.columns[i];
		cells.resize(r_batch.rows); // Also drops the cells of a row that failed.
		if (types[i] != Variant::NIL) {
			continue;
		}
		for (int row = 0; row < r_batch.rows; row++) {
			if (cells.present[row]) {
				running_types[i] = widen_type(running_types[i], cells.is_typed() ? cells.type : cells.values[row].get_type());
				if (cells.is_typed()) {
					break; // The others have the same type.
				}
			}
		}
	}
	return err == OK && is_eof() && r_batch.rows >= p_max_rows ? ERR_FILE_EOF : err;
}

Error DataTableReader::read_rows(const Ref<DataTable> &p_table, int p_max_rows, int p_max_usec) {
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_max_rows <= 0, ERR_INVALID_PARAMETER);
	ERR_FAIL_NULL_V_MSG(cursor, ERR_UNCONFIGURED, "The DataTableReader is closed.");
	DataTableRowBatch batch;
	const Error err = _read_batch(batch, p_max_rows, uint64_t(MAX(p_max_usec, 0)));
	if (batch.rows > 0) {
		LocalVector<int> table_columns;
		_prepare_columns(p_table, batch.columns.size(), table_columns);
		p_table->append_batch(batch, table_columns);
	}
	return err;
}

void DataTableReader::_find_target_properties(Object *p_target) {
	const StringName class_name = p_target->get_class_name();
	const Variant script = p_target->get_script();
	const ObjectID script_id = script.get_type() == Variant::OBJECT && script.operator Object *() != nullptr ? script.operator Object *()->get_instance_id() : ObjectID();
	if (class_name != target_class || script_id != target_script) {
		target_class = class_name;
		target_script = script_id;
		target_columns.clear();
		target_properties.clear();
		target_enums.clear();
	}
	LocalVector<PropertyInfo> properties;
	for (uint32_t i = 0; i < names.size(); i++) {
		if (i == target_columns.size()) {
			target_columns.push_back(StringName());
			target_properties.push_back(StringName());
			target_enums.push_back(Dictionary());
		}
		if (target_columns[i] != names[i]) {
			target_columns[i] = names[i];
			target_properties[i] = DataMapper::find_variable(p_target, names[i]);
			target_enums[i] = Dictionary();
			if (properties.is_empty()) {
				DataMapper::get_stored_properties(p_target, properties);
			}
			for (const PropertyInfo &info : properties) {
				if (info.name == target_properties[i]) {
					target_enums[i] = ResourceTreeMapper::get_enum_cell_values(info);
					break;
				}
			}
			_leave_out_second_name(p_target, i);
		}
	}
}

// Both names of one value are columns: the stored one counts, the other one gets no target.
void DataTableReader::_leave_out_second_name(const Object *p_target, uint32_t p_column) {
	const StringName property = target_properties[p_column];
	if (SecondPropertyName::get_shown(p_target->get_class_name(), property) == property) {
		return;
	}
	const bool is_stored = String(names[p_column]).to_snake_case() == property;
	for (uint32_t i = 0; i < p_column; i++) {
		if (target_properties[i] == property && (String(names[i]).to_snake_case() == property) != is_stored) {
			const uint32_t left_out = is_stored ? i : p_column;
			WARN_PRINT(SecondPropertyName::get_twice_message(names[left_out], property));
			target_properties[left_out] = StringName();
		}
	}
}

bool DataTableReader::_set_target(Object *p_target, uint32_t p_column) const {
	if (target_properties[p_column] == StringName()) {
		return true;
	}
	const Variant &cell = capture.values[p_column];
	if ((capture.present[p_column] || refused_texts[p_column]) && cell.is_string() && !target_enums[p_column].is_empty()) {
		const Variant *value = target_enums[p_column].getptr(ResourceTreeMapper::get_enum_key(cell));
		if (value) {
			p_target->set(target_properties[p_column], *value);
			return true;
		}
	}
	if (!capture.present[p_column]) {
		return false;
	}
	p_target->set(target_properties[p_column], cell);
	return true;
}

Error DataTableReader::read_object(Object *p_target) {
	ERR_FAIL_NULL_V(p_target, ERR_INVALID_PARAMETER);
	const Error err = _read_next(true);
	if (err != OK) {
		return err;
	}
	_find_target_properties(p_target);
	for (uint32_t i = 0; i < capture.values.size(); i++) {
		_set_target(p_target, i);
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
		if (initial.size() < capture.values.size()) {
			_find_target_properties(p_target);
		}
		for (uint32_t i = initial.size(); i < capture.values.size(); i++) {
			initial.push_back(p_target->get(target_properties[i]));
		}
		for (uint32_t i = 0; i < capture.values.size(); i++) {
			if (!_set_target(p_target, i)) {
				p_target->set(target_properties[i], initial[i]);
			}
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
	const bool changed = cursor->is_file_changed();
	close();
	file_changed = changed;
	ERR_FAIL_V_MSG(err, message);
}

DataTableReader::~DataTableReader() {
	close();
}

void DataTableReader::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open", "path", "layout"), &DataTableReader::open, DEFVAL(Ref<DataLayout>()));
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
