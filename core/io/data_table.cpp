/**************************************************************************/
/*  data_table.cpp                                                        */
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

#include "data_table.h"

#include "core/core_string_names.h"
#include "core/io/data_operation.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/number_text.h"
#include "core/io/resource_format_binary.h"
#include "core/io/xml_writer.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"
#include "core/variant/variant_utility.h"

#include <thirdparty/grisu2/grisu2.h>

// Out of line: MinGW emits the TLS init function of an `inline thread_local String` in every unit (multiple definition).
thread_local String DataTable::last_load_error;

// Inserts `p_count` default values at `p_at`.
template <typename T>
static void _data_table_insert_cells(Vector<T> &r_data, int p_at, int p_count) {
	const int old_size = r_data.size();
	r_data.resize(old_size + p_count);
	T *w = r_data.ptrw();
	for (int i = old_size - 1; i >= p_at; i--) {
		w[i + p_count] = w[i];
	}
	for (int i = 0; i < p_count; i++) {
		w[p_at + i] = T();
	}
}

template <typename T>
static void _data_table_remove_cells(Vector<T> &r_data, int p_at, int p_count) {
	const int old_size = r_data.size();
	T *w = r_data.ptrw();
	for (int i = p_at + p_count; i < old_size; i++) {
		w[i - p_count] = w[i];
	}
	r_data.resize(old_size - p_count);
}

template <typename T>
static void _data_table_reset_cell(Vector<T> &r_data, int p_row) {
	r_data.write[p_row] = T();
}

template <typename T>
static void _data_table_resize(Vector<T> &r_data, int p_rows) {
	r_data.resize_initialized(p_rows);
}

static void _data_table_insert_cells(StringColumn &r_data, int p_at, int p_count) {
	r_data.insert_rows(p_at, p_count);
}

static void _data_table_remove_cells(StringColumn &r_data, int p_at, int p_count) {
	r_data.remove_rows(p_at, p_count);
}

static void _data_table_reset_cell(StringColumn &r_data, int p_row) {
	r_data.set(p_row, nullptr, 0);
}

static void _data_table_resize(StringColumn &r_data, int p_rows) {
	r_data.resize(p_rows);
}

// Absent cells of a column: one bit per row, allocated with the first absent cell (empty: every cell present),
// plus the number of set bits. Bits past the last row are always 0.
static bool _data_table_get_bit(const LocalVector<uint64_t> &p_bits, int p_row) {
	return (p_bits[p_row >> 6] >> (p_row & 63)) & 1;
}

static void _data_table_set_bit(LocalVector<uint64_t> &r_bits, int p_row, bool p_value) {
	const uint64_t mask = uint64_t(1) << (p_row & 63);
	if (p_value) {
		r_bits[p_row >> 6] |= mask;
	} else {
		r_bits[p_row >> 6] &= ~mask;
	}
}

// Grows the bitset to hold `p_rows` rows; new words are 0.
static void _data_table_reserve_bits(LocalVector<uint64_t> &r_bits, int p_rows) {
	const uint32_t words = uint32_t((p_rows + 63) / 64);
	if (r_bits.size() < words) {
		r_bits.resize_initialized(words);
	}
}

// Inserts `p_count` absent rows at `p_at` into a column of `p_old_rows` rows. O(p_count) when appending.
static void _data_table_insert_absent(LocalVector<uint64_t> &r_bits, int &r_absent_count, int p_at, int p_count, int p_old_rows) {
	_data_table_reserve_bits(r_bits, p_old_rows + p_count);
	if (r_absent_count > 0) {
		for (int row = p_old_rows - 1; row >= p_at; row--) {
			_data_table_set_bit(r_bits, row + p_count, _data_table_get_bit(r_bits, row));
		}
	}
	for (int row = p_at; row < p_at + p_count; row++) {
		_data_table_set_bit(r_bits, row, true);
	}
	r_absent_count += p_count;
}

static void _data_table_remove_absent(LocalVector<uint64_t> &r_bits, int &r_absent_count, int p_at, int p_count, int p_old_rows) {
	if (r_absent_count == 0) {
		return;
	}
	for (int row = p_at; row < p_at + p_count; row++) {
		if (_data_table_get_bit(r_bits, row)) {
			r_absent_count--;
		}
	}
	for (int row = p_at; row < p_old_rows - p_count; row++) {
		_data_table_set_bit(r_bits, row, _data_table_get_bit(r_bits, row + p_count));
	}
	for (int row = MAX(p_at, p_old_rows - p_count); row < p_old_rows; row++) {
		_data_table_set_bit(r_bits, row, false);
	}
}

// DataTableColumn.coerce(), and any data value as text in a String column.
static bool _data_table_convert(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	if (DataTable::coerce(p_type, p_value, r_value)) {
		return true;
	}
	if (p_type == Variant::STRING && DataTable::is_data_type(p_value.get_type())) {
		r_value = DataTable::value_to_text(p_value);
		return true;
	}
	return false;
}

static bool _data_field_is_array_type(Variant::Type p_type) {
	return p_type == Variant::ARRAY || (p_type >= Variant::PACKED_BYTE_ARRAY && p_type < Variant::VARIANT_MAX);
}

String DataTable::value_to_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::FLOAT: {
			// The shortest text that reads back as the same double.
			const double number = p_value;
			if (Math::is_nan(number)) {
				return "nan";
			}
			if (Math::is_inf(number)) {
				return number > 0 ? "inf" : "-inf";
			}
			return String::num_scientific(number);
		}
		case Variant::BOOL:
		case Variant::INT:
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return String(p_value);
		default:
			return VariantUtilityFunctions::var_to_str(p_value);
	}
}

bool DataTable::coerce(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	const Variant::Type value_type = p_value.get_type();
	if (p_type == Variant::NIL || value_type == p_type) {
		r_value = p_value;
		return true;
	}
	if (value_type == Variant::STRING || value_type == Variant::STRING_NAME) {
		return text_to_type(p_type, p_value, r_value);
	}
	if (p_type == Variant::INT && value_type == Variant::FLOAT) {
		const double number = p_value;
		if (Math::is_finite(number) && number == Math::floor(number)) {
			r_value = (int64_t)number;
			return true;
		}
		return false;
	}
	if (p_type == Variant::FLOAT && value_type == Variant::INT) {
		r_value = (double)(int64_t)p_value;
		return true;
	}
	if (_data_field_is_array_type(p_type) && _data_field_is_array_type(value_type)) {
		r_value = VariantUtilityFunctions::type_convert(p_value, p_type);
		return true;
	}
	return false;
}

bool DataTable::text_to_type(Variant::Type p_type, const String &p_text, Variant &r_value) {
	switch (p_type) {
		case Variant::NIL:
		case Variant::STRING:
			r_value = p_text;
			return true;
		case Variant::STRING_NAME:
			r_value = StringName(p_text);
			return true;
		case Variant::NODE_PATH:
			r_value = NodePath(p_text);
			return true;
		default:
			break;
	}
	const String text = p_text.strip_edges();
	switch (p_type) {
		case Variant::BOOL: {
			const String lower = text.to_lower();
			if (lower == "true" || lower == "1" || lower == "false" || lower == "0") {
				r_value = lower == "true" || lower == "1";
				return true;
			}
			return false;
		}
		case Variant::INT:
			if (text.is_valid_int()) {
				// to_int() clamps a number beyond 64 bits to a limit: only a limit needs the digit count.
				const int64_t number = NumberText::to_int(text);
				if ((number != INT64_MAX && number != INT64_MIN) || NumberText::int_fits(text)) {
					r_value = number;
					return true;
				}
			}
			return false;
		case Variant::FLOAT:
			if (text.is_valid_float()) {
				// Beyond double (`1e999`) the text does not convert (#721).
				double number = 0.0;
				if (!NumberText::to_float(text, number)) {
					return false;
				}
				r_value = number;
				return true;
			}
			if (text == "inf" || text == "-inf") {
				r_value = text == "inf" ? Math::INF : -Math::INF;
				return true;
			}
			if (text == "nan") {
				r_value = Math::NaN;
				return true;
			}
			return false;
		default: {
			// Other types in Godot syntax ("Vector2(1, 2)"), as written by value_to_text().
			const Variant parsed = VariantUtilityFunctions::str_to_var(text);
			if (parsed.get_type() == Variant::STRING || parsed.get_type() == Variant::STRING_NAME) {
				return false;
			}
			return coerce(p_type, parsed, r_value);
		}
	}
}

bool DataTable::is_data_type(Variant::Type p_type) {
	return p_type >= Variant::NIL && p_type < Variant::VARIANT_MAX && p_type != Variant::OBJECT && p_type != Variant::RID && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL;
}

bool DataTable::convert_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	return _data_table_convert(p_type, p_value, r_value);
}

// Orders values of one type by `<`, other values by type; used by sort_rows().
static bool _data_table_less(const Variant &p_a, const Variant &p_b) {
	Variant result;
	bool valid = false;
	Variant::evaluate(Variant::OP_LESS, p_a, p_b, result, valid);
	if (valid) {
		return result.booleanize();
	}
	return p_a.get_type() < p_b.get_type();
}

struct DataTableRowOrder {
	const LocalVector<Variant> *keys = nullptr;
	const LocalVector<uint8_t> *present = nullptr;
	bool descending = false;

	// Absent cells last in both orders; equal keys keep their row order (stable).
	bool operator()(int32_t p_a, int32_t p_b) const {
		const bool has_a = (*present)[p_a] != 0;
		const bool has_b = (*present)[p_b] != 0;
		if (has_a != has_b) {
			return has_a;
		}
		if (has_a) {
			const Variant &key_a = (*keys)[p_a];
			const Variant &key_b = (*keys)[p_b];
			if (_data_table_less(key_a, key_b)) {
				return !descending;
			}
			if (_data_table_less(key_b, key_a)) {
				return descending;
			}
		}
		return p_a < p_b;
	}
};

Variant DataTable::Column::get(int p_row) const {
	switch (type) {
		case Variant::INT:
			return ints[p_row];
		case Variant::FLOAT:
			return floats[p_row];
		case Variant::STRING:
			return texts.get(p_row);
		case Variant::STRING_NAME:
			return StringName(texts.get(p_row));
		case Variant::BOOL:
			return bools[p_row] != 0;
		default:
			return values[p_row];
	}
}

void DataTable::Column::set(int p_row, const Variant &p_value) {
	switch (type) {
		case Variant::INT:
			ints.write[p_row] = p_value.operator int64_t();
			break;
		case Variant::FLOAT:
			floats.write[p_row] = p_value.operator double();
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			texts.set(p_row, p_value.operator String());
			break;
		case Variant::BOOL:
			bools.write[p_row] = p_value.operator bool() ? 1 : 0;
			break;
		default:
			values.write[p_row] = p_value;
			break;
	}
}

Variant DataTable::Column::get_data() const {
	switch (type) {
		case Variant::INT:
			return ints;
		case Variant::FLOAT:
			return floats;
		case Variant::STRING: {
			PackedStringArray result;
			result.resize(texts.size());
			String *w = result.ptrw();
			for (uint32_t i = 0; i < texts.size(); i++) {
				w[i] = texts.get(i);
			}
			return result;
		}
		case Variant::STRING_NAME: {
			Array result;
			result.reserve(texts.size());
			for (uint32_t i = 0; i < texts.size(); i++) {
				result.push_back(StringName(texts.get(i)));
			}
			return result;
		}
		case Variant::BOOL:
			return bools;
		default: {
			Array result;
			result.resize(values.size());
			for (int i = 0; i < values.size(); i++) {
				result[i] = values[i];
			}
			return result;
		}
	}
}

// Storage.

int DataTable::_get_row_count() const {
	return row_count;
}

Variant DataTable::_get_cell(int p_row, int p_column) const {
	return columns[p_column].get(p_row);
}

bool DataTable::_has_cell(int p_row, int p_column) const {
	const Column &column = columns[p_column];
	return column.absent_count == 0 || !_data_table_get_bit(column.absent_bits, p_row);
}

void DataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.set(p_row, p_value);
	if (column.absent_count > 0 && _data_table_get_bit(column.absent_bits, p_row)) {
		_data_table_set_bit(column.absent_bits, p_row, false);
		column.absent_count--;
	}
}

void DataTable::_erase_cell(int p_row, int p_column) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.visit([&](auto &r_data) { _data_table_reset_cell(r_data, p_row); });
	_data_table_reserve_bits(column.absent_bits, row_count);
	if (!_data_table_get_bit(column.absent_bits, p_row)) {
		_data_table_set_bit(column.absent_bits, p_row, true);
		column.absent_count++;
	}
}

void DataTable::_insert_rows(int p_row, int p_count) {
	_key_rows_changed();
	for (Column &column : columns) {
		column.visit([&](auto &r_data) { _data_table_insert_cells(r_data, p_row, p_count); });
		_data_table_insert_absent(column.absent_bits, column.absent_count, p_row, p_count, row_count);
	}
	row_count += p_count;
}

void DataTable::_remove_rows(int p_row, int p_count) {
	_key_rows_changed();
	for (Column &column : columns) {
		column.visit([&](auto &r_data) { _data_table_remove_cells(r_data, p_row, p_count); });
		_data_table_remove_absent(column.absent_bits, column.absent_count, p_row, p_count, row_count);
	}
	row_count -= p_count;
}

void DataTable::_insert_column(int p_column) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.visit([&](auto &r_data) { _data_table_resize(r_data, row_count); });
	column.absent_bits.clear();
	_data_table_reserve_bits(column.absent_bits, row_count);
	for (int row = 0; row < row_count; row++) {
		_data_table_set_bit(column.absent_bits, row, true);
	}
	column.absent_count = row_count;
}

void DataTable::_remove_column(int p_column) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.ints.clear();
	column.floats.clear();
	column.texts.clear();
	column.bools.clear();
	column.values.clear();
	column.absent_bits.clear();
	column.absent_count = 0;
}

// Text columns written out of row order hold unused bytes and an end per row, appended ones spare capacity: back to
// one exact block.
void DataTable::_compact_texts() {
	for (Column &column : columns) {
		if (column.texts.needs_compaction()) {
			column.texts.compact();
		}
	}
}

// Columns.

void DataTable::_key_rows_changed() {
	if (key_rows_valid) {
		key_rows_valid = false;
		key_rows.clear();
	}
}

void DataTable::_schema_changed() {
	_key_rows_changed(); // The key column may have changed.
	if (updating_schema) {
		return;
	}
	const Ref<DataTableValidation> validation = _sync_columns();
	if (!validation->is_valid()) {
		WARN_PRINT(vformat("%d cells of the table do not convert to the new type of their column.", validation->get_issue_count()));
	}
}

// A field edited directly (in the Inspector, or through DataTableSchema.get_column()) retypes or renames its column.
void DataTable::_field_changed() {
	if (updating_schema) {
		return;
	}
	for (const Column &column : columns) {
		if (column.field.is_valid() && column.field->get_value_type() != column.type) {
			_schema_changed();
			return;
		}
	}
	_emit_columns_changed();
}

void DataTable::_watch_field(const Ref<DataTableColumn> &p_field, bool p_watch) {
	if (p_field.is_null()) {
		return;
	}
	const Callable callable = callable_mp(this, &DataTable::_field_changed);
	const bool connected = p_field->is_connected(CoreStringName(changed), callable);
	if (p_watch && !connected) {
		p_field->connect_changed(callable);
	} else if (!p_watch && connected) {
		p_field->disconnect_changed(callable);
	}
}

void DataTable::_emit_columns_changed() {
	_key_rows_changed();
	emit_signal(SNAME("columns_changed"));
	emit_changed();
}

void DataTable::_insert_field(int p_column, const Ref<DataTableColumn> &p_field) {
	if (schema.is_null()) {
		// The table's own schema, created with the first column (the property default stays null).
		Ref<DataTableSchema> own;
		own.instantiate();
		updating_schema = true;
		set_schema(own);
		updating_schema = false;
	}
	TypedArray<DataTableColumn> fields = schema->get_columns();
	fields.insert(p_column, p_field);
	updating_schema = true;
	schema->set_columns(fields);
	updating_schema = false;
	Column column;
	column.field = p_field;
	column.type = p_field->get_value_type();
	columns.insert(p_column, column);
	_insert_column(p_column);
	_watch_field(p_field, true);
}

DataTable::ColumnCells DataTable::_take_cells(int p_column) const {
	ColumnCells cells;
	cells.field = columns[p_column].field;
	cells.name = get_column_name(p_column);
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		if (_has_cell(row, p_column)) {
			cells.rows.push_back(row);
			cells.values.push_back(_get_cell(row, p_column));
		}
	}
	return cells;
}

void DataTable::_restore_cells(int p_column, const ColumnCells &p_cells, DataTableValidation *r_validation) {
	const Variant::Type column_type = columns[p_column].type;
	for (uint32_t i = 0; i < p_cells.rows.size(); i++) {
		Variant typed;
		if (_data_table_convert(column_type, p_cells.values[i], typed)) {
			_set_cell(p_cells.rows[i], p_column, typed);
		} else {
			r_validation->add_issue(DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, vformat("The value %s does not convert to %s.", DataTable::value_to_text(p_cells.values[i]), Variant::get_type_name(column_type)), p_cells.name, String(), p_cells.rows[i], p_column);
		}
	}
}

// Brings the columns in line with the schema's fields: retypes columns whose field type changed, and rebuilds
// all columns if fields were added, removed or moved (cells follow their field, or a field of the same name).
Ref<DataTableValidation> DataTable::_sync_columns() {
	Ref<DataTableValidation> validation;
	validation.instantiate();
	const TypedArray<DataTableColumn> fields = schema.is_valid() ? schema->get_columns() : TypedArray<DataTableColumn>();
	bool same_fields = (int)columns.size() == fields.size();
	for (int i = 0; same_fields && i < fields.size(); i++) {
		same_fields = columns[i].field == Ref<DataTableColumn>(fields[i]);
	}
	if (same_fields) {
		bool retyped = false;
		for (int i = 0; i < get_column_count(); i++) {
			const Ref<DataTableColumn> &field = columns[i].field;
			const Variant::Type field_type = field.is_valid() ? field->get_value_type() : Variant::NIL;
			if (field_type == columns[i].type) {
				continue;
			}
			const ColumnCells cells = _take_cells(i);
			_remove_column(i);
			columns[i].type = field_type;
			_insert_column(i);
			_restore_cells(i, cells, validation.ptr());
			retyped = true;
		}
		if (retyped) {
			_emit_columns_changed();
		}
		return validation;
	}

	LocalVector<ColumnCells> old_cells;
	for (int i = 0; i < get_column_count(); i++) {
		old_cells.push_back(_take_cells(i));
	}
	while (!columns.is_empty()) {
		const int last = get_column_count() - 1;
		_remove_column(last);
		_watch_field(columns[last].field, false);
		columns.remove_at(last);
	}
	for (int i = 0; i < fields.size(); i++) {
		Column column;
		column.field = fields[i];
		column.type = column.field.is_valid() ? column.field->get_value_type() : Variant::NIL;
		columns.push_back(column);
		_insert_column(i);
		_watch_field(column.field, true);
		ColumnCells *source = nullptr;
		for (ColumnCells &cells : old_cells) {
			if (!cells.restored && cells.field == column.field) {
				source = &cells;
				break;
			}
		}
		for (ColumnCells &cells : old_cells) {
			if (source == nullptr && column.field.is_valid() && !cells.restored && cells.name == column.field->get_column_name()) {
				source = &cells;
			}
		}
		if (source) {
			source->restored = true;
			_restore_cells(i, *source, validation.ptr());
		}
	}
	_emit_columns_changed();
	return validation;
}

void DataTable::set_schema(const Ref<DataTableSchema> &p_schema) {
	if (p_schema == schema) {
		return;
	}
	if (schema.is_valid()) {
		schema->disconnect_changed(callable_mp(this, &DataTable::_schema_changed));
	}
	schema = p_schema;
	if (schema.is_valid()) {
		schema->connect_changed(callable_mp(this, &DataTable::_schema_changed));
	}
	_schema_changed();
}

void DataTable::set_table_name(const StringName &p_name) {
	table_name = p_name;
	emit_changed();
}

void DataTable::set_row_name(const StringName &p_name) {
	row_name = p_name;
	emit_changed();
}

void DataTable::set_columns(const TypedArray<DataTableColumn> &p_columns) {
	HashSet<StringName> names;
	for (int i = 0; i < p_columns.size(); i++) {
		const Ref<DataTableColumn> column = p_columns[i];
		ERR_FAIL_COND_MSG(column.is_null(), vformat("The column %d is null.", i));
		ERR_FAIL_COND_MSG(names.has(column->get_column_name()), vformat("The column name \"%s\" is used twice.", column->get_column_name()));
		names.insert(column->get_column_name());
	}
	if (schema.is_null()) {
		Ref<DataTableSchema> own;
		own.instantiate();
		updating_schema = true;
		set_schema(own);
		updating_schema = false;
	}
	schema->set_columns(p_columns.duplicate());
}

TypedArray<DataTableColumn> DataTable::get_columns() const {
	return schema.is_valid() ? TypedArray<DataTableColumn>(schema->get_columns().duplicate()) : TypedArray<DataTableColumn>();
}

StringName DataTable::get_column_name(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), StringName());
	const Ref<DataTableColumn> &field = columns[p_column].field;
	return field.is_valid() ? field->get_column_name() : StringName();
}

Variant::Type DataTable::get_column_type(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant::NIL);
	return columns[p_column].type;
}

int DataTable::find_column(const StringName &p_name) const {
	for (int i = 0; i < get_column_count(); i++) {
		if (get_column_name(i) == p_name) {
			return i;
		}
	}
	return -1;
}

void DataTable::add_column(const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND_MSG(p_name == StringName(), "A column needs a name.");
	ERR_FAIL_COND_MSG(find_column(p_name) != -1, vformat("The table already has a column \"%s\".", p_name));
	ERR_FAIL_COND_MSG(!DataTable::is_data_type(p_type), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	const int at = p_at < 0 ? get_column_count() : p_at;
	ERR_FAIL_INDEX(at, get_column_count() + 1);
	Ref<DataTableColumn> field;
	field.instantiate();
	field->set_column_name(p_name);
	field->set_value_type(p_type);
	_insert_field(at, field);
	_emit_columns_changed();
}

void DataTable::add_columns(const Dictionary &p_columns) {
	HashSet<StringName> names;
	for (const KeyValue<Variant, Variant> &entry : p_columns) {
		ERR_FAIL_COND_MSG(entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME, "The keys of the dictionary must be column names (String).");
		const StringName column_name = entry.key;
		ERR_FAIL_COND_MSG(column_name == StringName(), "A column needs a name.");
		ERR_FAIL_COND_MSG(find_column(column_name) != -1 || names.has(column_name), vformat("The table already has a column \"%s\".", column_name));
		ERR_FAIL_COND_MSG(entry.value.get_type() != Variant::INT || !DataTable::is_data_type(Variant::Type(int(entry.value))), vformat("The type of column \"%s\" must be a data type of Variant.Type.", column_name));
		names.insert(column_name);
	}
	if (p_columns.is_empty()) {
		return;
	}
	for (const KeyValue<Variant, Variant> &entry : p_columns) {
		Ref<DataTableColumn> column;
		column.instantiate();
		column->set_column_name(entry.key);
		column->set_value_type(Variant::Type(int(entry.value)));
		_insert_field(get_column_count(), column);
	}
	_emit_columns_changed();
}

Dictionary DataTable::get_column_types() const {
	Dictionary types;
	for (int column = 0; column < get_column_count(); column++) {
		types[String(get_column_name(column))] = int(columns[column].type);
	}
	return types;
}

void DataTable::remove_column(int p_column) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	_remove_column(p_column);
	_watch_field(columns[p_column].field, false);
	columns.remove_at(p_column);
	updating_schema = true;
	schema->remove_column(p_column);
	updating_schema = false;
	_emit_columns_changed();
}

void DataTable::rename_column(int p_column, const StringName &p_name) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	ERR_FAIL_COND_MSG(p_name == StringName(), "A column needs a name.");
	ERR_FAIL_COND_MSG(columns[p_column].field.is_null(), "The column has no field in the schema.");
	const int existing = find_column(p_name);
	ERR_FAIL_COND_MSG(existing != -1 && existing != p_column, vformat("The table already has a column \"%s\".", p_name));
	if (existing == p_column) {
		return;
	}
	_key_rows_changed();
	const bool key = get_key_column() == get_column_name(p_column);
	if (schema.is_valid() && !schema->is_built_in()) {
		_own_schema(); // A shared schema keeps its column names.
	}
	updating_schema = true;
	columns[p_column].field->set_column_name(p_name);
	if (key) {
		schema->set_key_column(p_name);
	}
	updating_schema = false;
	_emit_columns_changed();
}

Ref<DataTableValidation> DataTable::set_column_type(int p_column, Variant::Type p_type) {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Ref<DataTableValidation>());
	ERR_FAIL_COND_V_MSG(columns[p_column].field.is_null(), Ref<DataTableValidation>(), "The column has no field in the schema.");
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataTableValidation>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	updating_schema = true;
	columns[p_column].field->set_value_type(p_type);
	updating_schema = false;
	return _sync_columns();
}

// Rows.

int DataTable::get_row_count() const {
	return _get_row_count();
}

// Sets the cells of the row that `p_values` has (keys are column names); the others are erased if
// `p_erase_missing` is set. Returns false if a key is not a column (ignored; the callers report it once).
bool DataTable::_write_row(int p_row, const Dictionary &p_values, bool p_erase_missing) {
	int matched = 0;
	for (int column = 0; column < get_column_count(); column++) {
		const Variant *value = p_values.getptr(String(get_column_name(column)));
		Variant typed;
		if (value != nullptr) {
			matched++;
			if (_data_table_convert(columns[column].type, *value, typed)) {
				_set_cell(p_row, column, typed);
				continue;
			}
			ERR_PRINT(vformat("The value %s does not convert to the type %s of column \"%s\".", DataTable::value_to_text(*value), Variant::get_type_name(columns[column].type), get_column_name(column)));
		}
		if (p_erase_missing && _has_cell(p_row, column)) {
			_erase_cell(p_row, column);
		}
	}
	return matched == p_values.size();
}

void DataTable::add_row(const Dictionary &p_values) {
	insert_row(get_row_count(), p_values);
}

void DataTable::add_rows(const TypedArray<Dictionary> &p_rows) {
	insert_rows(get_row_count(), p_rows);
}

void DataTable::insert_rows(int p_at, const TypedArray<Dictionary> &p_rows) {
	ERR_FAIL_INDEX(p_at, get_row_count() + 1);
	const int count = p_rows.size();
	if (count == 0) {
		return;
	}
	const int rows = get_row_count();
	_insert_rows(p_at, count);
	if (get_row_count() != rows + count) {
		return; // The source refused the rows (it printed why).
	}
	for (Column &column : columns) {
		if (rows > 0) {
			column.texts.reserve_bytes((uint32_t)MIN(uint64_t(column.texts.get_byte_count()) / rows * count, uint64_t(INT32_MAX)));
		}
	}
	int unknown_keys = 0;
	for (int i = 0; i < count; i++) {
		unknown_keys += _write_row(p_at + i, p_rows[i], false) ? 0 : 1;
	}
	if (count * 2 >= rows) {
		_compact_texts(); // Amortized: only for a batch at least half the size of the table.
	}
	if (unknown_keys > 0) {
		ERR_PRINT(vformat("%d rows have keys that are not columns of the table; they were ignored.", unknown_keys));
	}
	emit_signal(SNAME("rows_inserted"), p_at, count);
	emit_changed();
}

void DataTable::append_chunk(const DataTableChunk &p_chunk, const LocalVector<int> &p_columns) {
	ERR_FAIL_COND(p_columns.size() != p_chunk.columns.size());
	if (p_chunk.rows == 0) {
		return;
	}
	const int at = get_row_count();
	_insert_rows(at, p_chunk.rows);
	if (get_row_count() != at + p_chunk.rows) {
		return; // The source refused the rows (it printed why).
	}
	Variant typed;
	for (uint32_t i = 0; i < p_columns.size(); i++) {
		const int column = p_columns[i];
		ERR_CONTINUE(column < 0 || column >= get_column_count());
		const DataTableChunk::Cells &cells = p_chunk.columns[i];
		const Variant::Type type = columns[column].type;
		for (int row = 0; row < p_chunk.rows; row++) {
			if (row < (int)cells.present.size() && cells.present[row] && _data_table_convert(type, cells.values[row], typed)) {
				_set_cell(at + row, column, typed);
			}
		}
	}
	if (p_chunk.rows * 2 >= at) {
		_compact_texts();
	}
	emit_signal(SNAME("rows_inserted"), at, p_chunk.rows);
	emit_changed();
}

void DataTable::insert_row(int p_row, const Dictionary &p_values) {
	ERR_FAIL_INDEX(p_row, get_row_count() + 1);
	const int rows = get_row_count();
	_insert_rows(p_row, 1);
	if (get_row_count() != rows + 1) {
		return; // The source refused the row (it printed why), for example a row that is not at its end.
	}
	if (!_write_row(p_row, p_values, false)) {
		ERR_PRINT("Some keys of the row are not columns of the table; they were ignored.");
	}
	emit_signal(SNAME("rows_inserted"), p_row, 1);
	emit_changed();
}

void DataTable::remove_rows(int p_row, int p_count) {
	ERR_FAIL_COND(p_count < 0);
	ERR_FAIL_COND_MSG(p_row < 0 || p_row + p_count > get_row_count(), vformat("Rows %d to %d are out of range (%d rows).", p_row, p_row + p_count - 1, get_row_count()));
	if (p_count == 0) {
		return;
	}
	_remove_rows(p_row, p_count);
	emit_signal(SNAME("rows_removed"), p_row, p_count);
	emit_changed();
}

void DataTable::clear_rows() {
	remove_rows(0, get_row_count());
}

Dictionary DataTable::get_row(int p_row) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), Dictionary());
	Dictionary row;
	for (int column = 0; column < get_column_count(); column++) {
		if (_has_cell(p_row, column)) {
			row[String(get_column_name(column))] = _get_cell(p_row, column);
		}
	}
	return row;
}

void DataTable::set_row(int p_row, const Dictionary &p_values) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	if (!_write_row(p_row, p_values, true)) {
		ERR_PRINT("Some keys of the row are not columns of the table; they were ignored.");
	}
	emit_signal(SNAME("cells_changed"), p_row, 0, 1, get_column_count());
	emit_changed();
}

void DataTable::set_rows(const TypedArray<Dictionary> &p_rows) {
	clear_rows();
	add_rows(p_rows);
}

TypedArray<Dictionary> DataTable::get_rows() const {
	TypedArray<Dictionary> records;
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		records.push_back(get_row(row));
	}
	return records;
}

// Cells.

Variant DataTable::get_cell(int p_row, int p_column) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), Variant());
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant());
	if (!_has_cell(p_row, p_column)) {
		return Variant();
	}
	return _get_cell(p_row, p_column);
}

void DataTable::set_cell(int p_row, int p_column, const Variant &p_value) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	ERR_FAIL_INDEX(p_column, get_column_count());
	Variant typed;
	ERR_FAIL_COND_MSG(!_data_table_convert(columns[p_column].type, p_value, typed), vformat("The value %s does not convert to the type %s of column \"%s\".", DataTable::value_to_text(p_value), Variant::get_type_name(columns[p_column].type), get_column_name(p_column)));
	_set_cell(p_row, p_column, typed);
	emit_signal(SNAME("cells_changed"), p_row, p_column, 1, 1);
	emit_changed();
}

bool DataTable::has_cell(int p_row, int p_column) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), false);
	ERR_FAIL_INDEX_V(p_column, get_column_count(), false);
	return _has_cell(p_row, p_column);
}

void DataTable::erase_cell(int p_row, int p_column) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	ERR_FAIL_INDEX(p_column, get_column_count());
	if (!_has_cell(p_row, p_column)) {
		return;
	}
	_erase_cell(p_row, p_column);
	emit_signal(SNAME("cells_changed"), p_row, p_column, 1, 1);
	emit_changed();
}

Variant DataTable::get_column_values(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant());
	return columns[p_column].get_data();
}

PackedInt64Array DataTable::get_absent_cells(int p_column) const {
	PackedInt64Array bits;
	ERR_FAIL_INDEX_V(p_column, get_column_count(), bits);
	const Column &column = columns[p_column];
	if (column.absent_count > 0) {
		bits.resize((row_count + 63) / 64);
		for (int word = 0; word < bits.size(); word++) {
			bits.write[word] = int64_t(column.absent_bits[word]);
		}
	}
	return bits;
}

Error DataTable::set_column_values(int p_column, const Variant &p_values, const PackedInt64Array &p_absent) {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), ERR_INVALID_PARAMETER);
	Column &column = columns[p_column];
	Variant::Type expected = Variant::ARRAY;
	switch (column.type) {
		case Variant::INT:
			expected = Variant::PACKED_INT64_ARRAY;
			break;
		case Variant::FLOAT:
			expected = Variant::PACKED_FLOAT64_ARRAY;
			break;
		case Variant::BOOL:
			expected = Variant::PACKED_BYTE_ARRAY;
			break;
		case Variant::STRING:
			expected = Variant::PACKED_STRING_ARRAY;
			break;
		default:
			break;
	}
	ERR_FAIL_COND_V_MSG(p_values.get_type() != expected, ERR_INVALID_PARAMETER, vformat("Column \"%s\" has the type %s: its values are a %s, not a %s.", get_column_name(p_column), Variant::get_type_name(column.type), Variant::get_type_name(expected), Variant::get_type_name(p_values.get_type())));
	int count = 0;
	switch (column.type) {
		case Variant::INT:
			count = PackedInt64Array(p_values).size();
			break;
		case Variant::FLOAT:
			count = PackedFloat64Array(p_values).size();
			break;
		case Variant::BOOL:
			count = PackedByteArray(p_values).size();
			break;
		case Variant::STRING:
			count = PackedStringArray(p_values).size();
			break;
		default:
			count = Array(p_values).size();
			break;
	}
	ERR_FAIL_COND_V_MSG(row_count != 0 && count != row_count, ERR_PARAMETER_RANGE_ERROR, vformat("The table has %d rows, the values of column \"%s\" are %d.", row_count, get_column_name(p_column), count));
	ERR_FAIL_COND_V_MSG(p_absent.size() != 0 && p_absent.size() < (count + 63) / 64, ERR_PARAMETER_RANGE_ERROR, vformat("The absent cells of %d rows need %d words, not %d.", count, (count + 63) / 64, p_absent.size()));
	const int old_rows = row_count;
	if (old_rows == 0 && count > 0) {
		_insert_rows(0, count);
		ERR_FAIL_COND_V(row_count != count, ERR_UNAVAILABLE);
	}
	_key_rows_changed();
	switch (column.type) {
		case Variant::INT:
			column.ints = PackedInt64Array(p_values);
			break;
		case Variant::FLOAT:
			column.floats = PackedFloat64Array(p_values);
			break;
		case Variant::BOOL:
			column.bools = PackedByteArray(p_values);
			break;
		case Variant::STRING: {
			const PackedStringArray texts = p_values;
			column.texts.clear();
			for (int row = 0; row < count; row++) {
				column.texts.append(texts[row]);
			}
			break;
		}
		case Variant::STRING_NAME: {
			const Array names = p_values;
			column.texts.clear();
			for (int row = 0; row < count; row++) {
				column.texts.append(String(names[row]));
			}
			break;
		}
		default: {
			const Array cells = p_values;
			column.values.resize(count);
			for (int row = 0; row < count; row++) {
				column.values.write[row] = cells[row];
			}
			break;
		}
	}
	column.absent_bits.clear();
	column.absent_count = 0;
	if (p_absent.size() > 0) {
		_data_table_reserve_bits(column.absent_bits, count);
		for (int row = 0; row < count; row++) {
			if ((uint64_t(p_absent[row >> 6]) >> (row & 63)) & 1) {
				column.visit([&](auto &r_data) { _data_table_reset_cell(r_data, row); });
				_data_table_set_bit(column.absent_bits, row, true);
				column.absent_count++;
			}
		}
	}
	if (old_rows == 0 && count > 0) {
		emit_signal(SNAME("rows_inserted"), 0, count);
	}
	emit_signal(SNAME("cells_changed"), 0, p_column, count, 1);
	emit_changed();
	return OK;
}

PackedInt32Array DataTable::find_rows(int p_column, const Variant &p_value) const {
	PackedInt32Array result;
	ERR_FAIL_INDEX_V(p_column, get_column_count(), result);
	Variant typed;
	if (!_data_table_convert(columns[p_column].type, p_value, typed)) {
		return result;
	}
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		if (_has_cell(row, p_column) && _get_cell(row, p_column) == typed) {
			result.push_back(row);
		}
	}
	return result;
}

int DataTable::find_row(const Variant &p_key) const {
	const StringName key_name = schema.is_valid() ? schema->get_key_column() : StringName();
	ERR_FAIL_COND_V_MSG(key_name == StringName(), -1, "The schema has no key_column.");
	const int key_column = find_column(key_name);
	ERR_FAIL_COND_V_MSG(key_column == -1, -1, vformat("The key column \"%s\" is not a column of the table.", key_name));
	Variant typed;
	if (!_data_table_convert(columns[key_column].type, p_key, typed)) {
		return -1;
	}
	if (!key_rows_valid) {
		const int rows = get_row_count();
		for (int row = rows - 1; row >= 0; row--) {
			if (_has_cell(row, key_column)) {
				key_rows[_get_cell(row, key_column)] = row; // Backwards: the first row of a repeated key wins.
			}
		}
		key_rows_valid = true;
	}
	const int *row = key_rows.getptr(typed);
	return row ? *row : -1;
}

void DataTable::_own_schema() {
	if (schema.is_null()) {
		Ref<DataTableSchema> own;
		own.instantiate();
		updating_schema = true;
		set_schema(own);
		updating_schema = false;
	} else if (!schema->is_built_in()) {
		set_schema(schema->duplicate(true));
	}
}

void DataTable::set_key_column(const StringName &p_column) {
	if (p_column != StringName()) {
		const int column = find_column(p_column);
		ERR_FAIL_COND_MSG(column == -1, vformat("The table has no column \"%s\".", p_column));
		ERR_FAIL_COND_MSG(!is_key_type(columns[column].type), vformat("The column \"%s\" is %s; a key column is String or int.", p_column, Variant::get_type_name(columns[column].type)));
	}
	if (get_key_column() == p_column) {
		return;
	}
	_own_schema();
	updating_schema = true;
	schema->set_key_column(p_column);
	updating_schema = false;
	_emit_columns_changed(); // Views show the key column as the row header.
}

StringName DataTable::get_key_column() const {
	return schema.is_valid() ? schema->get_key_column() : StringName();
}

Variant DataTable::get_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_default) const {
	const int row = find_row(p_row_key);
	const int column = find_column(p_column);
	if (row == -1 || column == -1 || !_has_cell(row, column)) {
		return p_default;
	}
	return _get_cell(row, column);
}

bool DataTable::has_value(const Variant &p_row_key, const StringName &p_column) const {
	const int row = find_row(p_row_key);
	const int column = find_column(p_column);
	return row != -1 && column != -1 && _has_cell(row, column);
}

void DataTable::set_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_value) {
	const StringName key_name = get_key_column();
	ERR_FAIL_COND_MSG(key_name == StringName(), "The table has no key_column.");
	const int key_column = find_column(key_name);
	ERR_FAIL_COND_MSG(key_column == -1, vformat("The key column \"%s\" is not a column of the table.", key_name));
	int column = find_column(p_column);
	if (column == -1) {
		const Ref<DataTableColumn> extra = schema->get_extra_columns() == DataTableSchema::EXTRA_COLUMN_POLICY_MATCH_TEMPLATE ? schema->get_extra_column_template() : Ref<DataTableColumn>();
		ERR_FAIL_COND_MSG(extra.is_null(), vformat("The table has no column \"%s\".", p_column));
		add_column(p_column, extra->get_value_type());
		column = find_column(p_column);
		ERR_FAIL_COND(column == -1);
	}
	int row = find_row(p_row_key);
	if (row == -1) {
		Variant key;
		ERR_FAIL_COND_MSG(!_data_table_convert(columns[key_column].type, p_row_key, key), vformat("The key \"%s\" does not convert to the type of the key column.", String(p_row_key)));
		Dictionary record;
		record[key_name] = key;
		add_row(record);
		row = get_row_count() - 1;
	}
	set_cell(row, column, p_value);
}

Ref<DataTable> DataTable::create_matrix(const Array &p_row_keys, const PackedStringArray &p_column_keys, Variant::Type p_type, const Variant &p_default, const StringName &p_key_column, Variant::Type p_key_type) {
	const StringName key_name = p_key_column == StringName() ? StringName(DataTableCodecContext::KEY_COLUMN) : p_key_column;
	ERR_FAIL_COND_V_MSG(!is_key_type(p_key_type) || p_key_type == Variant::NIL, Ref<DataTable>(), vformat("%s cannot be a key type; a key column is String or int.", Variant::get_type_name(p_key_type)));
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataTable>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	ERR_FAIL_COND_V_MSG(p_column_keys.has(key_name), Ref<DataTable>(), vformat("The column key \"%s\" is the name of the key column.", key_name));
	TypedArray<DataTableColumn> fields;
	Ref<DataTableColumn> key_field;
	key_field.instantiate();
	key_field->set_column_name(key_name);
	key_field->set_value_type(p_key_type);
	fields.push_back(key_field);
	for (const String &name : p_column_keys) {
		Ref<DataTableColumn> field;
		field.instantiate();
		field->set_column_name(name);
		field->set_value_type(p_type);
		fields.push_back(field);
	}
	Ref<DataTableColumn> extra;
	extra.instantiate();
	extra->set_value_type(p_type);
	Ref<DataTableSchema> own;
	own.instantiate();
	own->set_columns(fields);
	own->set_extra_columns(DataTableSchema::EXTRA_COLUMN_POLICY_MATCH_TEMPLATE);
	own->set_extra_column_template(extra);
	own->set_key_column(key_name);
	Ref<DataTable> table;
	table.instantiate();
	table->set_schema(own);
	TypedArray<Dictionary> records;
	for (const Variant &row_key : p_row_keys) {
		Dictionary record;
		record[key_name] = row_key;
		if (p_default.get_type() != Variant::NIL) {
			for (const String &name : p_column_keys) {
				record[name] = p_default;
			}
		}
		records.push_back(record);
	}
	table->add_rows(records);
	return table;
}

PackedInt32Array DataTable::get_sorted_rows(int p_column, SortOrder p_order) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), PackedInt32Array());
	ERR_FAIL_INDEX_V(int(p_order), SORT_ORDER_DESCENDING + 1, PackedInt32Array());
	const int rows = get_row_count();
	LocalVector<Variant> keys;
	LocalVector<uint8_t> key_present;
	keys.resize(rows);
	key_present.resize(rows);
	for (int row = 0; row < rows; row++) {
		key_present[row] = _has_cell(row, p_column) ? 1 : 0;
		if (key_present[row]) {
			keys[row] = _get_cell(row, p_column);
		}
	}
	PackedInt32Array order;
	order.resize(rows);
	int32_t *order_ptr = order.ptrw();
	for (int row = 0; row < rows; row++) {
		order_ptr[row] = row;
	}
	SortArray<int32_t, DataTableRowOrder> sorter;
	sorter.compare.keys = &keys;
	sorter.compare.present = &key_present;
	sorter.compare.descending = p_order == SORT_ORDER_DESCENDING;
	sorter.sort(order_ptr, rows);
	return order;
}

void DataTable::sort_rows(int p_column, SortOrder p_order) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	ERR_FAIL_INDEX(int(p_order), SORT_ORDER_DESCENDING + 1);
	const int rows = get_row_count();
	const int column_count = get_column_count();
	if (rows < 2) {
		return;
	}
	const PackedInt32Array order = get_sorted_rows(p_column, p_order);
	// Snapshot of all cells, row by row.
	LocalVector<Variant> cells;
	LocalVector<uint8_t> present;
	cells.resize(rows * column_count);
	present.resize(rows * column_count);
	for (int row = 0; row < rows; row++) {
		for (int column = 0; column < column_count; column++) {
			const int index = row * column_count + column;
			present[index] = _has_cell(row, column) ? 1 : 0;
			if (present[index]) {
				cells[index] = _get_cell(row, column);
			}
		}
	}

	// Rewrite in place through _set_cell() and _erase_cell(), so sources keep their rows (no remove and insert).
	for (int row = 0; row < rows; row++) {
		const int source = order[row] * column_count;
		for (int column = 0; column < column_count; column++) {
			if (present[source + column]) {
				_set_cell(row, column, cells[source + column]);
			} else if (present[row * column_count + column]) {
				_erase_cell(row, column);
			}
		}
	}
	emit_signal(SNAME("cells_changed"), 0, 0, rows, column_count);
	emit_changed();
}

Ref<DataTable> DataTable::create_snapshot() const {
	Ref<DataTable> copy;
	copy.instantiate();
	Ref<DataTableSchema> own;
	own.instantiate();
	TypedArray<DataTableColumn> fields;
	for (const Column &column : columns) {
		copy->columns.push_back(Column(column));
		Column &copied = copy->columns[copy->columns.size() - 1];
		if (copied.field.is_valid()) {
			copied.field = copied.field->duplicate();
		}
		fields.push_back(copied.field);
	}
	own->set_columns(fields);
	own->set_key_column(get_key_column());
	copy->schema = own;
	copy->table_name = table_name;
	copy->row_name = row_name;
	copy->row_count = row_count;
	return copy;
}

Error DataTable::apply_operation(const Ref<DataOperation> &p_operation) {
	ERR_FAIL_COND_V(p_operation.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(load_running, ERR_BUSY, "The table is loading: operations can be applied when the load ends.");
	return p_operation->apply(this);
}

Error DataTable::revert_operation(const Ref<DataOperation> &p_operation) {
	ERR_FAIL_COND_V(p_operation.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(load_running, ERR_BUSY, "The table is loading: operations can be reverted when the load ends.");
	return p_operation->revert(this);
}

Ref<DataTableValidation> DataTable::validate(const Ref<DataTableValidationOptions> &p_options) const {
	if (schema.is_null()) {
		Ref<DataTableValidation> result;
		result.instantiate();
		return result;
	}
	Ref<DataTableValidation> result = schema->validate(get_rows(), p_options);
	// The key column: every row has a key and the keys are unique (also when the column is not marked unique).
	const int key_column = find_column(schema->get_key_column());
	if (result.is_valid() && key_column != -1) {
		const StringName key_name = get_column_name(key_column);
		const Ref<DataTableColumn> key_field = schema->get_column(key_name);
		const bool checked_unique = key_field.is_valid() && key_field->is_unique();
		HashMap<Variant, int> first_rows;
		for (int row = 0; row < get_row_count(); row++) {
			if (!_has_cell(row, key_column)) {
				result->add_issue(DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED, vformat("\"%s\": the key column needs a value in every row.", key_name), key_name, String(), row, key_column);
				continue;
			}
			const Variant key = _get_cell(row, key_column);
			const int *first = first_rows.getptr(key);
			if (first == nullptr) {
				first_rows.insert(key, row);
			} else if (!checked_unique) {
				result->add_issue(DataTableValidation::ISSUE_KIND_DUPLICATE_KEY, vformat("\"%s\": the key \"%s\" is already used by row %d.", key_name, String(key), *first), key_name, String(), row, key_column);
			}
		}
	}
	return result;
}

// Conversion.

Ref<DataTable> DataTable::create_from_records(const Array &p_records) {
	Ref<DataTable> table;
	table.instantiate();
	// Columns: the union of the keys in first-seen order. A column has the type of its values if all agree,
	// else it holds any Variant (so int and float values keep their type in a round trip).
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	HashMap<StringName, uint32_t> indices;
	for (const Variant &record : p_records) {
		ERR_CONTINUE_MSG(record.get_type() != Variant::DICTIONARY, "Every record must be a Dictionary.");
		const Dictionary values = record;
		for (const KeyValue<Variant, Variant> &entry : values) {
			const StringName key = String(entry.key);
			Variant::Type value_type = entry.value.get_type();
			if (!DataTable::is_data_type(value_type)) {
				value_type = Variant::NIL;
			}
			const uint32_t *index = indices.getptr(key);
			if (index == nullptr) {
				indices.insert(key, names.size());
				names.push_back(key);
				types.push_back(value_type);
				continue;
			}
			Variant::Type &column_type = types[*index];
			if (column_type == value_type) {
				continue;
			}
			column_type = Variant::NIL;
		}
	}
	for (uint32_t i = 0; i < names.size(); i++) {
		table->add_column(names[i], types[i]);
	}
	for (const Variant &record : p_records) {
		if (record.get_type() != Variant::DICTIONARY) {
			continue;
		}
		// Keys as String, the column names (YAML and TOML records can have int keys).
		Dictionary row;
		for (const KeyValue<Variant, Variant> &entry : record.operator Dictionary()) {
			row[String(entry.key)] = entry.value;
		}
		table->add_row(row);
	}
	return table;
}

// Formats.

// The rows of a table, as a codec writes them.
class DataTable::RowSource : public DataTableRowSource {
	const DataTable &table;

public:
	virtual int get_column_count() const override { return table.get_column_count(); }
	virtual StringName get_column_name(int p_column) const override { return table.get_column_name(p_column); }
	virtual Variant::Type get_column_type(int p_column) const override { return table.columns[p_column].type; }
	virtual int get_row_count() const override { return table.get_row_count(); }
	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		if (!table._has_cell(p_row, p_column)) {
			return false;
		}
		r_value = table._get_cell(p_row, p_column);
		return true;
	}

	explicit RowSource(const DataTable &p_table) :
			table(p_table) {}
};

// The rows a codec reads: the present cells per column, typed into the table by _take_rows() once all are read (the
// column types of untyped formats come from all of their cells). A column of a declared type that the codec fills with
// the typed setters (binary) is kept dense and typed from the start: no Variant per cell, and the storage is handed to the
// table as it is.
static bool _data_table_to_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value);
static Variant::Type _data_table_literal_type(const String &p_text);

// The text of a number in a column that inferred FLOAT when the column turns to text: whole numbers as integers, the rest
// as DataTable::value_to_text() writes them. A cell whose own text differs keeps it (RowSink::Cells::float_texts).
static String _data_table_float_text(double p_number) {
	if (p_number == Math::floor(p_number) && Math::abs(p_number) < 1e15) {
		return String::num_int64((int64_t)p_number);
	}
	return DataTable::value_to_text(p_number);
}

// The type of a cell text as _data_table_literal_type() decides it, without a String for the plain forms (digits with a
// sign and one point, `true`, `false`, texts with another character); the rest goes through the exact function.
static Variant::Type _data_table_literal_utf8(const char *p_utf8, uint32_t p_length, int64_t &r_int, double &r_float) {
	if (p_length == 4 && memcmp(p_utf8, "true", 4) == 0) {
		r_int = 1;
		return Variant::BOOL;
	}
	if (p_length == 5 && memcmp(p_utf8, "false", 5) == 0) {
		r_int = 0;
		return Variant::BOOL;
	}
	if (p_length == 0) {
		return Variant::STRING;
	}
	for (uint32_t k = 0; k < p_length; k++) {
		const char c = p_utf8[k];
		if (!((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E')) {
			return Variant::STRING;
		}
	}
	const uint32_t start = p_utf8[0] == '-' ? 1 : 0;
	uint32_t k = start;
	while (k < p_length && p_utf8[k] >= '0' && p_utf8[k] <= '9') {
		k++;
	}
	const uint32_t int_digits = k - start;
	if (int_digits > 0 && !(int_digits > 1 && p_utf8[start] == '0')) {
		if (k == p_length && int_digits <= 18) {
			if (start == 1 && p_utf8[start] == '0') {
				return Variant::STRING; // "-0" does not write back unchanged.
			}
			int64_t number = 0;
			for (uint32_t i = start; i < p_length; i++) {
				number = number * 10 + (p_utf8[i] - '0');
			}
			r_int = start == 1 ? -number : number;
			return Variant::INT;
		}
		if (k < p_length && p_utf8[k] == '.' && k + 1 < p_length && p_length < 24) {
			uint32_t f = k + 1;
			while (f < p_length && p_utf8[f] >= '0' && p_utf8[f] <= '9') {
				f++;
			}
			if (f == p_length) {
				char buffer[24];
				memcpy(buffer, p_utf8, p_length);
				buffer[p_length] = 0;
				r_float = String::to_float(buffer);
				return Variant::FLOAT;
			}
		}
	}
	const String text = String::utf8(p_utf8, p_length);
	const Variant::Type type = _data_table_literal_type(text);
	if (type == Variant::INT) {
		r_int = text.to_int();
	} else if (type == Variant::FLOAT) {
		r_float = text.to_float();
	}
	return type;
}

class DataTable::RowSink : public DataTableRowSink {
public:
	struct Cells {
		StringName name;
		Variant::Type type = Variant::NIL;
		// The schema types the column (INT, FLOAT, BOOL or STRING): the cells are converted when they arrive, so the
		// column stays dense and no Variant is kept per cell.
		bool hinted = false;
		LocalVector<int32_t> rows;
		LocalVector<Variant> values;
		// Dense cells: one slot per row up to `filled` (the array of `type`), `absent_bits` marks the rows without a cell.
		bool dense = false;
		int filled = 0;
		LocalVector<int64_t> ints;
		LocalVector<double> floats;
		LocalVector<uint8_t> bools;
		StringColumn texts;
		LocalVector<uint64_t> absent_bits;
		int absent_count = 0;
		// No schema types the column: `type` is the type of the cells so far (NIL before the first), see RowSink::set_rules().
		bool autotype = false;
		// The cells are texts (the codec passes cell text): the column keeps text-compatible storage, see cell_text().
		bool from_text = false;
		// Every FLOAT cell is a whole number (the codec passes all numbers as floats): the column ends as INT.
		bool integral = true;
		// FLOAT column of texts: the rows whose text is not what _data_table_float_text() gives, with that text.
		LocalVector<int32_t> float_rows;
		StringColumn float_texts;
	};
	LocalVector<Cells> cells;
	HashMap<StringName, int> indices;
	int row_count = 0;
	int reserved_rows = 0;
	// The schema the table has (null: the column types come from the cells) and the cells that do not convert to it.
	Ref<DataTableSchema> hint;
	int failures = 0;
	// The rules of the codec: a column that no schema types takes its cells typed as well (`infer_cells`), its type is
	// inferred from the cells as they arrive and widened when a later cell does not fit (INT to FLOAT, anything to text,
	// like _data_table_infer_type() over all cells). Without it every cell is kept as a Variant until the end.
	bool infer_cells = false;
	bool text_cells = false;
	bool float_numbers = false;
	bool infer = true;

	void set_rules(const DataTableCodec &p_codec, const Ref<SerializerOptions> &p_options) {
		infer_cells = true;
		text_cells = p_codec.text_cells;
		float_numbers = p_codec.float_numbers;
		infer = p_options.is_null() || p_options->is_infer_types();
	}

	virtual int add_column(const StringName &p_name, Variant::Type p_type) override {
		const int *index = indices.getptr(p_name);
		if (index != nullptr) {
			return *index;
		}
		const int column = cells.size();
		cells.resize(column + 1);
		cells[column].name = p_name;
		cells[column].type = p_type;
		const int hint_column = p_type == Variant::NIL && hint.is_valid() ? hint->find_column(p_name) : -1;
		if (p_type == Variant::NIL && infer_cells && hint_column == -1) {
			cells[column].autotype = true;
			cells[column].from_text = text_cells;
		}
		if (p_type == Variant::NIL && hint.is_valid()) {
			if (hint_column != -1) {
				const Variant::Type hint_type = Ref<DataTableColumn>(hint->get_columns()[hint_column])->get_value_type();
				if (hint_type == Variant::INT || hint_type == Variant::FLOAT || hint_type == Variant::BOOL || hint_type == Variant::STRING) {
					cells[column].type = hint_type;
					cells[column].hinted = true;
				}
			}
		}
		indices.insert(p_name, column);
		return column;
	}

	virtual void add_row() override {
		row_count++;
	}

	virtual void reserve_rows(int64_t p_rows) override {
		reserved_rows = int(CLAMP(p_rows, int64_t(0), int64_t(INT32_MAX)));
	}

	// A cell of a column that the schema types: converted as _take_rows() would, but now. False if the column is not dense.
	bool set_hinted(int p_column, const Variant &p_value) {
		const Variant::Type type = cells[p_column].type;
		if (dense_column(p_column, type) == nullptr) {
			return false;
		}
		Variant converted;
		if (!_data_table_to_cell(type, p_value, converted)) {
			failures++;
			return true;
		}
		switch (type) {
			case Variant::INT:
				set_int(p_column, (int64_t)converted);
				break;
			case Variant::FLOAT:
				set_float(p_column, (double)converted);
				break;
			case Variant::BOOL:
				set_bool(p_column, (bool)converted);
				break;
			default: {
				const CharString utf8 = String(converted).utf8();
				set_text(p_column, utf8.get_data(), utf8.length());
				break;
			}
		}
		return true;
	}

	// The text of a cell in an INT, FLOAT or BOOL column that the schema types. False if the column is not dense.
	bool set_hinted_text(int p_column, const char *p_utf8, uint32_t p_length) {
		const Variant::Type type = cells[p_column].type;
		if (dense_column(p_column, type) == nullptr) {
			return false;
		}
		// The plain forms are parsed here; everything else (spaces, signs, exponents, "True") by the generic conversion.
		if (type == Variant::INT && p_length > 0 && p_length <= 18) {
			uint32_t i = p_utf8[0] == '-' ? 1 : 0;
			int64_t number = 0;
			for (uint32_t k = i; k < p_length && p_utf8[k] >= '0' && p_utf8[k] <= '9'; k++) {
				number = number * 10 + (p_utf8[k] - '0');
				i = k + 1;
			}
			if (i == p_length && (p_utf8[0] != '-' || p_length > 1)) {
				set_int(p_column, p_utf8[0] == '-' ? -number : number);
				return true;
			}
		} else if (type == Variant::FLOAT && p_length > 0 && p_length < 24) {
			char buffer[24];
			uint32_t digits = 0;
			uint32_t dots = 0;
			uint32_t k = p_utf8[0] == '-' ? 1 : 0;
			const uint32_t start = k;
			for (; k < p_length; k++) {
				const char c = p_utf8[k];
				if (c == '.' && dots == 0 && k > start && k + 1 < p_length) {
					dots++;
				} else if (c >= '0' && c <= '9') {
					digits++;
				} else {
					break;
				}
			}
			if (k == p_length && digits > 0) {
				memcpy(buffer, p_utf8, p_length);
				buffer[p_length] = 0;
				set_float(p_column, String::to_float(buffer));
				return true;
			}
		} else if (type == Variant::BOOL) {
			if (p_length == 1 && (p_utf8[0] == '0' || p_utf8[0] == '1')) {
				set_bool(p_column, p_utf8[0] == '1');
				return true;
			}
			if (p_length == 4 && memcmp(p_utf8, "true", 4) == 0) {
				set_bool(p_column, true);
				return true;
			}
			if (p_length == 5 && memcmp(p_utf8, "false", 5) == 0) {
				set_bool(p_column, false);
				return true;
			}
		}
		Variant value;
		if (!DataTable::text_to_type(type, String::utf8(p_utf8, p_length), value)) {
			failures++;
			return true;
		}
		switch (type) {
			case Variant::INT:
				set_int(p_column, (int64_t)value);
				break;
			case Variant::FLOAT:
				set_float(p_column, (double)value);
				break;
			default:
				set_bool(p_column, (bool)value);
				break;
		}
		return true;
	}

	virtual void set_cell(int p_column, const Variant &p_value) override {
		ERR_FAIL_INDEX(p_column, (int)cells.size());
		ERR_FAIL_COND(row_count == 0);
		Cells &column = cells[p_column];
		if (column.hinted && set_hinted(p_column, p_value)) {
			return;
		}
		if (column.autotype && set_inferred(p_column, p_value)) {
			return;
		}
		if (column.dense) {
			undense(column);
		}
		const int32_t row = row_count - 1;
		if (!column.rows.is_empty() && column.rows[column.rows.size() - 1] == row) {
			column.values[column.values.size() - 1] = p_value;
			return;
		}
		column.rows.push_back(row);
		column.values.push_back(p_value);
	}

	virtual void set_int(int p_column, int64_t p_value) override {
		if (p_column >= 0 && p_column < (int)cells.size() && cells[p_column].autotype && set_inferred_number(p_column, Variant::INT, p_value, 0.0)) {
			return;
		}
		Cells *column = dense_column(p_column, Variant::INT);
		if (column == nullptr) {
			set_cell(p_column, p_value);
		} else if (row_count - 1 < column->filled) {
			column->ints[row_count - 1] = p_value;
		} else {
			fill_gap(*column);
			column->ints.push_back(p_value);
			column->filled++;
		}
	}

	virtual void set_float(int p_column, double p_value) override {
		if (p_column >= 0 && p_column < (int)cells.size() && cells[p_column].autotype && set_inferred_number(p_column, Variant::FLOAT, 0, p_value)) {
			return;
		}
		Cells *column = dense_column(p_column, Variant::FLOAT);
		if (column == nullptr) {
			set_cell(p_column, p_value);
		} else if (row_count - 1 < column->filled) {
			column->floats[row_count - 1] = p_value;
		} else {
			fill_gap(*column);
			column->floats.push_back(p_value);
			column->filled++;
		}
	}

	virtual void set_bool(int p_column, bool p_value) override {
		if (p_column >= 0 && p_column < (int)cells.size() && cells[p_column].autotype && set_inferred_number(p_column, Variant::BOOL, p_value ? 1 : 0, 0.0)) {
			return;
		}
		Cells *column = dense_column(p_column, Variant::BOOL);
		if (column == nullptr) {
			set_cell(p_column, p_value);
		} else if (row_count - 1 < column->filled) {
			column->bools[row_count - 1] = p_value ? 1 : 0;
		} else {
			fill_gap(*column);
			column->bools.push_back(p_value ? 1 : 0);
			column->filled++;
		}
	}

	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override {
		ERR_FAIL_INDEX(p_column, (int)cells.size());
		const Cells &typed = cells[p_column];
		if (typed.hinted && typed.type != Variant::STRING && set_hinted_text(p_column, p_utf8, p_length)) {
			return;
		}
		if (typed.autotype && set_inferred_text(p_column, p_utf8, p_length)) {
			return;
		}
		Cells *column = dense_column(p_column, Variant::STRING);
		if (column == nullptr) {
			set_cell(p_column, String::utf8(p_utf8, p_length));
		} else if (row_count - 1 < column->filled) {
			column->texts.set(row_count - 1, p_utf8, p_length);
		} else {
			fill_gap(*column);
			if (!column->texts.append(p_utf8, p_length)) {
				column->texts.append(nullptr, 0); // Over 4 GiB of text in one column.
			}
			column->filled++;
		}
	}

	// The text a cell of a column of texts was read as: numbers and bools as the text that gives them back (a FLOAT whose text
	// differs has it in `float_texts`). `r_exception` walks `float_rows` for rows in ascending order.
	static String cell_text(const Cells &p_column, int p_row, uint32_t &r_exception) {
		switch (p_column.type) {
			case Variant::INT:
				return String::num_int64(p_column.ints[p_row]);
			case Variant::BOOL:
				return p_column.bools[p_row] ? "true" : "false";
			case Variant::FLOAT:
				if (r_exception < p_column.float_rows.size() && p_column.float_rows[r_exception] == p_row) {
					return p_column.float_texts.get(r_exception++);
				}
				return _data_table_float_text(p_column.floats[p_row]);
			default:
				return p_column.texts.get(p_row);
		}
	}

	// The column keeps its cells as Variants from here (the cells so far, as they were read, are moved there): the result is
	// what the Variant path gives, whatever the cells are.
	static void give_up(Cells &r_column) {
		if (r_column.dense) {
			undense(r_column);
		}
		r_column.autotype = false;
		r_column.type = Variant::NIL;
		r_column.integral = true;
		r_column.float_rows.reset();
		r_column.float_texts = StringColumn();
	}

	// INT column of texts to FLOAT (a FLOAT cell arrived). A number too big for a double keeps its text.
	static void widen_ints(Cells &r_column) {
		const uint32_t count = r_column.ints.size();
		r_column.floats.resize(count);
		for (uint32_t row = 0; row < count; row++) {
			const int64_t number = r_column.ints[row];
			double value = (double)number;
			if (number > 999999999999999 || number < -999999999999999) {
				const String text = String::num_int64(number);
				value = text.to_float();
				if (_data_table_float_text(value) != text) {
					r_column.float_rows.push_back(row);
					r_column.float_texts.append(text);
				}
			}
			r_column.floats[row] = value;
		}
		r_column.ints.reset();
		r_column.type = Variant::FLOAT;
	}

	// INT, FLOAT or BOOL column of texts to STRING (a cell arrived that is none of them): the texts that were read.
	static void to_text_column(Cells &r_column) {
		if (r_column.type == Variant::STRING) {
			return;
		}
		StringColumn texts;
		uint32_t exception = 0;
		for (int row = 0; row < r_column.filled; row++) {
			if (r_column.absent_count > 0 && _data_table_get_bit(r_column.absent_bits, row)) {
				texts.append(nullptr, 0);
			} else if (!texts.append(cell_text(r_column, row, exception))) {
				texts.append(nullptr, 0);
			}
		}
		r_column.ints.reset();
		r_column.floats.reset();
		r_column.bools.reset();
		r_column.float_rows.reset();
		r_column.float_texts = StringColumn();
		r_column.texts = std::move(texts);
		r_column.type = Variant::STRING;
	}

	// A cell of a column that no schema types may be stored typed only if it is a new cell of the current row.
	bool inferred_ready(Cells &r_column) {
		if (row_count == 0 || row_count - 1 < r_column.filled) {
			give_up(r_column);
			return false;
		}
		return true;
	}

	// Folds the type of a new cell into the type of an inferred column, converting what the column holds so far when it has to
	// widen (the rules of _data_table_infer_type()): INT and FLOAT make FLOAT, anything else that differs makes STRING; a
	// codec that passes no text keeps the first type and gives the column up for another. False: the column went to Variants.
	bool fold_type(Cells &r_column, Variant::Type p_type) {
		if (r_column.type == Variant::NIL) {
			r_column.type = p_type;
		} else if (r_column.type != p_type) {
			if (!text_cells) {
				give_up(r_column);
				return false;
			}
			const bool numbers = (r_column.type == Variant::INT || r_column.type == Variant::FLOAT) && (p_type == Variant::INT || p_type == Variant::FLOAT);
			if (!numbers) {
				to_text_column(r_column);
			} else if (r_column.type == Variant::INT) {
				widen_ints(r_column);
			}
		}
		return true;
	}

	// The row of the current cell keeps `p_text` when the column turns to text.
	void keep_float_text(Cells &r_column, double p_value, const String &p_text) {
		if (_data_table_float_text(p_value) != p_text) {
			r_column.float_rows.push_back(row_count - 1);
			r_column.float_texts.append(p_text);
		}
	}

	// The same for the UTF-8 text of a cell: it is compared with the text of the number in a buffer, a String is made only
	// when the cell has to keep its text.
	void keep_float_text(Cells &r_column, double p_value, const char *p_utf8, uint32_t p_length) {
		char buffer[256];
		uint32_t length = 0;
		if (Math::is_nan(p_value) || Math::is_inf(p_value)) {
			keep_float_text(r_column, p_value, String::utf8(p_utf8, p_length));
			return;
		}
		if (p_value == Math::floor(p_value) && Math::abs(p_value) < 1e15) {
			char digits[24];
			int64_t number = (int64_t)p_value;
			const bool negative = number < 0;
			uint32_t count = 0;
			do {
				digits[count++] = char('0' + (negative ? -(number % 10) : number % 10));
				number /= 10;
			} while (number != 0);
			if (negative) {
				buffer[length++] = '-';
			}
			while (count > 0) {
				buffer[length++] = digits[--count];
			}
		} else {
			length = uint32_t(grisu2::to_chars(buffer, p_value) - buffer);
		}
		if (length != p_length || memcmp(buffer, p_utf8, length) != 0) {
			r_column.float_rows.push_back(row_count - 1);
			r_column.float_texts.append(String::utf8(p_utf8, p_length));
		}
	}

	// A cell text of an inferred column. False: the column went to Variants, the caller stores the cell there.
	bool set_inferred_text(int p_column, const char *p_utf8, uint32_t p_length) {
		Cells &column = cells[p_column];
		if (!inferred_ready(column)) {
			return false;
		}
		int64_t number = 0;
		double real = 0;
		Variant::Type type = Variant::STRING;
		if (text_cells && infer) {
			type = _data_table_literal_utf8(p_utf8, p_length, number, real);
		}
		if (!fold_type(column, type) || dense_column(p_column, column.type) == nullptr) {
			give_up(column);
			return false;
		}
		fill_gap(column);
		switch (column.type) {
			case Variant::INT:
				column.ints.push_back(number);
				break;
			case Variant::BOOL:
				column.bools.push_back(number != 0 ? 1 : 0);
				break;
			case Variant::FLOAT:
				if (type == Variant::INT) {
					// A whole number up to 15 digits is exact and writes back as it is.
					if (p_length <= 15) {
						real = (double)number;
					} else {
						real = String::utf8(p_utf8, p_length).to_float();
						keep_float_text(column, real, p_utf8, p_length);
					}
				} else {
					keep_float_text(column, real, p_utf8, p_length);
				}
				column.floats.push_back(real);
				break;
			default:
				if (!column.texts.append(p_utf8, p_length)) {
					column.texts.append(nullptr, 0); // Over 4 GiB of text in one column.
				}
				break;
		}
		column.filled++;
		return true;
	}

	// An INT, FLOAT or BOOL cell of an inferred column (a codec that passes typed values). Without cell text the type of the
	// column is the type of its first cell and another type makes it a Variant column; with it the rules of the texts apply.
	bool set_inferred_number(int p_column, Variant::Type p_type, int64_t p_int, double p_float) {
		Cells &column = cells[p_column];
		if (!inferred_ready(column)) {
			return false;
		}
		if (!fold_type(column, p_type) || dense_column(p_column, column.type) == nullptr) {
			give_up(column);
			return false;
		}
		fill_gap(column);
		switch (column.type) {
			case Variant::INT:
				column.ints.push_back(p_int);
				break;
			case Variant::BOOL:
				column.bools.push_back(p_int != 0 ? 1 : 0);
				break;
			case Variant::FLOAT: {
				double value = p_float;
				if (p_type == Variant::INT) {
					value = (double)p_int;
					if (p_int > 999999999999999 || p_int < -999999999999999) {
						keep_float_text(column, value, String::num_int64(p_int));
					}
				} else {
					if (float_numbers && column.integral) {
						column.integral = Math::is_finite(value) && value == Math::floor(value) && Math::abs(value) < 9007199254740992.0;
					}
					if (text_cells && value == Math::floor(value) && Math::abs(value) < 1e15) {
						keep_float_text(column, value, DataTable::value_to_text(value));
					}
				}
				column.floats.push_back(value);
				break;
			}
			default: {
				// The column is text: the number as DataTable::value_to_text() writes it.
				const CharString utf8 = (p_type == Variant::INT ? String::num_int64(p_int) : (p_type == Variant::BOOL ? String(p_int != 0 ? "true" : "false") : DataTable::value_to_text(p_float))).utf8();
				if (!column.texts.append(utf8.get_data(), utf8.length())) {
					column.texts.append(nullptr, 0);
				}
				break;
			}
		}
		column.filled++;
		return true;
	}

	bool set_inferred(int p_column, const Variant &p_value) {
		switch (p_value.get_type()) {
			case Variant::STRING: {
				const CharString utf8 = String(p_value).utf8();
				return set_inferred_text(p_column, utf8.get_data(), utf8.length());
			}
			case Variant::INT:
				return set_inferred_number(p_column, Variant::INT, p_value, 0.0);
			case Variant::FLOAT:
				return set_inferred_number(p_column, Variant::FLOAT, 0, p_value);
			case Variant::BOOL:
				return set_inferred_number(p_column, Variant::BOOL, (bool)p_value ? 1 : 0, 0.0);
			default:
				give_up(cells[p_column]);
				return false;
		}
	}

	// Before the columns are typed into the table: a column of whole numbers that the codec passed as floats is INT.
	void finish_inferred() {
		for (Cells &column : cells) {
			column.float_rows.reset();
			column.float_texts = StringColumn();
			if (column.autotype && column.dense && column.type == Variant::FLOAT && float_numbers && column.integral) {
				column.ints.resize(column.floats.size());
				for (uint32_t row = 0; row < column.floats.size(); row++) {
					column.ints[row] = (int64_t)column.floats[row];
				}
				column.floats.reset();
				column.type = Variant::INT;
			}
		}
	}

	// The column as dense cells of `p_type`, or null if it keeps its cells as Variants.
	Cells *dense_column(int p_column, Variant::Type p_type) {
		ERR_FAIL_INDEX_V(p_column, (int)cells.size(), nullptr);
		ERR_FAIL_COND_V(row_count == 0, nullptr);
		Cells &column = cells[p_column];
		if (column.type != p_type || (!column.dense && !column.rows.is_empty())) {
			return nullptr;
		}
		if (!column.dense) {
			column.dense = true;
			switch (p_type) {
				case Variant::INT:
					column.ints.reserve(reserved_rows);
					break;
				case Variant::FLOAT:
					column.floats.reserve(reserved_rows);
					break;
				case Variant::BOOL:
					column.bools.reserve(reserved_rows);
					break;
				default:
					break;
			}
		}
		return &column;
	}

	// An absent slot at the end of a dense column.
	static void add_absent_slot(Cells &r_column) {
		switch (r_column.type) {
			case Variant::INT:
				r_column.ints.push_back(0);
				break;
			case Variant::FLOAT:
				r_column.floats.push_back(0);
				break;
			case Variant::BOOL:
				r_column.bools.push_back(0);
				break;
			default:
				r_column.texts.append(nullptr, 0);
				break;
		}
		_data_table_reserve_bits(r_column.absent_bits, r_column.filled + 1);
		_data_table_set_bit(r_column.absent_bits, r_column.filled, true);
		r_column.absent_count++;
		r_column.filled++;
	}

	// The rows between the last cell of a dense column and the current row have none.
	void fill_gap(Cells &r_column) const {
		while (r_column.filled < row_count - 1) {
			add_absent_slot(r_column);
		}
	}

	// The dense cells as the Variant cells of the other path.
	static void undense(Cells &r_column) {
		const bool as_text = r_column.autotype && r_column.from_text;
		uint32_t exception = 0;
		for (int row = 0; row < r_column.filled; row++) {
			if (r_column.absent_count > 0 && _data_table_get_bit(r_column.absent_bits, row)) {
				continue;
			}
			r_column.rows.push_back(row);
			if (as_text) {
				r_column.values.push_back(cell_text(r_column, row, exception));
				continue;
			}
			switch (r_column.type) {
				case Variant::INT:
					r_column.values.push_back(r_column.ints[row]);
					break;
				case Variant::FLOAT:
					r_column.values.push_back(r_column.floats[row]);
					break;
				case Variant::BOOL:
					r_column.values.push_back(r_column.bools[row] != 0);
					break;
				default:
					r_column.values.push_back(r_column.texts.get(row));
					break;
			}
		}
		r_column.dense = false;
		r_column.filled = 0;
		r_column.ints.reset();
		r_column.floats.reset();
		r_column.bools.reset();
		r_column.texts = StringColumn();
		r_column.absent_bits.reset();
		r_column.absent_count = 0;
	}
};

// The type of a cell text: only a text that writes back unchanged is a number or a bool (`007`, `+5`, `-0`, `TRUE` and
// texts with spaces stay STRING).
static Variant::Type _data_table_literal_type(const String &p_text) {
	if (p_text == "true" || p_text == "false") {
		return Variant::BOOL;
	}
	if (p_text.is_empty() || p_text != p_text.strip_edges() || p_text[0] == '+') {
		return Variant::STRING;
	}
	const int digits = p_text[0] == '-' ? 1 : 0;
	if (p_text.length() > digits + 1 && p_text[digits] == '0' && is_digit(p_text[digits + 1])) {
		return Variant::STRING;
	}
	if (p_text.is_valid_int()) {
		return NumberText::int_fits(p_text) && String::num_int64(p_text.to_int()) == p_text ? Variant::INT : Variant::STRING;
	}
	// `1e999` reads as inf and writes back as `inf`: text (#721).
	double number = 0.0;
	return p_text.is_valid_float() && NumberText::to_float(p_text, number) ? Variant::FLOAT : Variant::STRING;
}

// The type of a column from its cells: one type, or FLOAT for INT and FLOAT. Text cells count as the type of their literal
// (`infer_types`), mixed ones as STRING; other mixed cells make a Variant column (NIL), so each keeps its type.
static Variant::Type _data_table_infer_type(const LocalVector<Variant> &p_values, bool p_text, bool p_float_numbers, bool p_infer) {
	Variant::Type result = Variant::NIL;
	bool integral = true;
	for (uint32_t i = 0; i < p_values.size(); i++) {
		const Variant &value = p_values[i];
		Variant::Type type = value.get_type();
		if (p_text && type == Variant::STRING) {
			type = p_infer ? _data_table_literal_type(value) : Variant::STRING;
		}
		if (p_float_numbers && type == Variant::FLOAT && integral) {
			const double number = value;
			integral = Math::is_finite(number) && number == Math::floor(number) && Math::abs(number) < 9007199254740992.0;
		}
		if (!DataTable::is_data_type(type)) {
			return Variant::NIL;
		}
		if (i == 0 || result == type) {
			result = type;
			continue;
		}
		const bool numbers = (result == Variant::INT || result == Variant::FLOAT) && (type == Variant::INT || type == Variant::FLOAT);
		if (numbers && p_text) {
			result = Variant::FLOAT;
			continue;
		}
		return p_text ? Variant::STRING : Variant::NIL;
	}
	if (p_float_numbers && result == Variant::FLOAT && integral) {
		return Variant::INT;
	}
	return result;
}

static bool _data_table_to_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	const Variant::Type value_type = p_value.get_type();
	if ((p_type == Variant::STRING || p_type == Variant::STRING_NAME) && value_type != Variant::STRING && value_type != Variant::STRING_NAME) {
		return DataTable::coerce(p_type, DataTable::value_to_text(p_value), r_value);
	}
	return DataTable::coerce(p_type, p_value, r_value);
}

DataTableCodecContext DataTable::_make_context(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	DataTableCodecContext context;
	context.format = p_text_format;
	context.options = p_options;
	if (context.options.is_null()) {
		context.options.instantiate();
	}
	return context;
}

// The dense cells a sink read into a column of the same type: the storage moves into the column, the rows without a cell
// are absent.
void DataTable::_take_dense_cells(int p_column, RowSink &p_sink, int p_rows) {
	Column &column = columns[p_column];
	RowSink::Cells &cells = p_sink.cells[p_column];
	while (cells.filled < p_rows) {
		RowSink::add_absent_slot(cells);
	}
	switch (column.type) {
		case Variant::INT:
			column.ints.resize(p_rows);
			if (p_rows > 0) {
				memcpy(column.ints.ptrw(), cells.ints.ptr(), sizeof(int64_t) * p_rows);
			}
			cells.ints.reset();
			break;
		case Variant::FLOAT:
			column.floats.resize(p_rows);
			if (p_rows > 0) {
				memcpy(column.floats.ptrw(), cells.floats.ptr(), sizeof(double) * p_rows);
			}
			cells.floats.reset();
			break;
		case Variant::BOOL:
			column.bools.resize(p_rows);
			if (p_rows > 0) {
				memcpy(column.bools.ptrw(), cells.bools.ptr(), p_rows);
			}
			cells.bools.reset();
			break;
		default:
			column.texts = std::move(cells.texts);
			break;
	}
	column.absent_count = cells.absent_count;
	column.absent_bits = std::move(cells.absent_bits);
	if (column.absent_count > 0) {
		_data_table_reserve_bits(column.absent_bits, p_rows);
	} else {
		column.absent_bits.reset();
	}
}

void DataTable::_take_rows(RowSink &p_sink, const DataTableCodec &p_codec, const Ref<DataTableSchema> &p_hint, const DataTableCodecContext &p_context) {
	p_sink.finish_inferred();
	const bool infer = p_context.options->is_infer_types();
	_key_rows_changed();
	for (const Column &column : columns) {
		_watch_field(column.field, false);
	}
	columns.clear();
	row_count = 0;
	updating_schema = true;
	set_schema(Ref<DataTableSchema>());
	updating_schema = false;
	table_name = p_context.table_name;
	row_name = p_context.row_name;

	// A dictionary of records names its keys `Key`: the hint schema gives the real name of the key column.
	const StringName hint_key = p_hint.is_valid() ? p_hint->get_key_column() : StringName();
	StringName read_key = p_context.key_column;
	if (hint_key != StringName() && read_key != StringName() && read_key != hint_key && p_sink.indices.has(read_key) && !p_sink.indices.has(hint_key)) {
		p_sink.cells[p_sink.indices[read_key]].name = hint_key;
		read_key = hint_key;
	}
	// The hint schema sets the order of its columns: they swap places among the slots they occupy, the other columns stay.
	if (p_hint.is_valid()) {
		LocalVector<uint32_t> slots;
		LocalVector<StringName> wanted;
		for (const Variant &hint_field : p_hint->get_columns()) {
			const Ref<DataTableColumn> field = hint_field;
			if (field.is_null()) {
				continue;
			}
			for (const RowSink::Cells &cells : p_sink.cells) {
				if (cells.name == field->get_column_name()) {
					wanted.push_back(cells.name);
					break;
				}
			}
		}
		for (uint32_t k = 0; k < p_sink.cells.size(); k++) {
			if (wanted.has(p_sink.cells[k].name)) {
				slots.push_back(k);
			}
		}
		for (uint32_t t = 0; t < slots.size() && t < wanted.size(); t++) {
			for (uint32_t k = t; k < slots.size(); k++) {
				if (p_sink.cells[slots[k]].name == wanted[t]) {
					if (k != t) {
						SWAP(p_sink.cells[slots[t]], p_sink.cells[slots[k]]);
					}
					break;
				}
			}
		}
	}
	for (uint32_t i = 0; i < p_sink.cells.size(); i++) {
		const RowSink::Cells &cells = p_sink.cells[i];
		const int hint_column = p_hint.is_valid() ? p_hint->find_column(cells.name) : -1;
		Ref<DataTableColumn> field;
		if (hint_column != -1) {
			field = Ref<DataTableColumn>(p_hint->get_columns()[hint_column])->duplicate();
		} else {
			field.instantiate();
			field->set_column_name(cells.name);
			field->set_value_type(cells.type != Variant::NIL ? cells.type : _data_table_infer_type(cells.values, p_codec.text_cells, p_codec.float_numbers, infer));
		}
		_insert_field(i, field);
	}
	const int rows = p_sink.row_count;
	row_count = rows;
	int failures = p_sink.failures;
	for (uint32_t i = 0; i < p_sink.cells.size(); i++) {
		RowSink::Cells &cells = p_sink.cells[i];
		Column &column = columns[i];
		if (cells.dense && cells.type == column.type) {
			_take_dense_cells(i, p_sink, rows);
			continue;
		}
		if (cells.dense) {
			RowSink::undense(cells);
		}
		if (rows > 0) {
			column.visit([&](auto &r_data) { _data_table_insert_cells(r_data, 0, rows); });
			_data_table_insert_absent(column.absent_bits, column.absent_count, 0, rows, 0);
		}
		const Variant::Type type = column.type;
		Variant value;
		for (uint32_t k = 0; k < cells.rows.size(); k++) {
			if (_data_table_to_cell(type, cells.values[k], value)) {
				_set_cell(cells.rows[k], i, value);
			} else {
				failures++;
			}
		}
	}
	_compact_texts();

	const StringName key = hint_key != StringName() ? hint_key : read_key;
	const int key_column = key != StringName() ? find_column(key) : -1;
	if (key_column != -1 && schema.is_valid() && is_key_type(columns[key_column].type)) {
		// Keys read as text without a type of the schema or the file are int when every key is an int literal (`7`, not `007`).
		const bool typed = (hint_key != StringName() && p_hint->find_column(key) != -1) || (p_sink.cells[key_column].type != Variant::NIL && !p_sink.cells[key_column].autotype);
		if (!typed && infer && columns[key_column].type == Variant::STRING && row_count > 0) {
			bool ints = true;
			for (int row = 0; row < row_count && ints; row++) {
				ints = _has_cell(row, key_column) && _data_table_literal_type(_get_cell(row, key_column)) == Variant::INT;
			}
			if (ints) {
				set_column_type(key_column, Variant::INT);
			}
		}
		updating_schema = true;
		schema->set_key_column(key);
		updating_schema = false;
	}
	if (failures > 0) {
		WARN_PRINT(vformat("%d cells do not convert to the type of their column; they are absent in the table.", failures));
	}
	if (!p_context.warning.is_empty()) {
		WARN_PRINT(p_context.warning);
	}
	_emit_columns_changed();
}

bool DataTable::convert_read_cell(Variant::Type p_type, const Variant &p_value, bool p_text, bool p_infer, Variant &r_value) {
	if (p_type == Variant::NIL) {
		const Variant::Type literal = p_text && p_infer && p_value.get_type() == Variant::STRING ? _data_table_literal_type(p_value) : Variant::NIL;
		if (literal == Variant::NIL || literal == Variant::STRING) {
			r_value = p_value;
			return true;
		}
		return _data_table_to_cell(literal, p_value, r_value);
	}
	return _data_table_to_cell(p_type, p_value, r_value);
}

Variant::Type DataTable::infer_text_type(const LocalVector<Variant> &p_texts) {
	return _data_table_infer_type(p_texts, true, false, true);
}

// The columns of a schema as the expected columns of a codec (binary RAW).
static void _data_table_expect(DataTableCodecContext &r_context, const Ref<DataTableSchema> &p_schema) {
	if (p_schema.is_null()) {
		return;
	}
	for (const Variant &field : p_schema->get_columns()) {
		const Ref<DataTableColumn> column = field;
		if (column.is_valid()) {
			r_context.expected_columns[String(column->get_column_name())] = int(column->get_value_type());
		}
	}
}

Ref<DataTable> DataTable::_create_from(const Variant &p_input, Format p_format, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format, const StringName &p_table_name) {
	const DataTableCodec *codec = get_codec(p_format);
	ERR_FAIL_NULL_V_MSG(codec, Ref<DataTable>(), vformat("The format %s has no codec in this build.", get_format_name(p_format)));
	DataTableCodecContext context = _make_context(p_options, p_text_format);
	context.table_name = p_table_name;
	_data_table_expect(context, p_schema);
	RowSink sink;
	sink.hint = p_schema;
	sink.set_rules(*codec, context.options);
	Error err = ERR_UNAVAILABLE;
	if (codec->create_reader) {
		const PackedByteArray bytes = p_input.get_type() == Variant::PACKED_BYTE_ARRAY ? PackedByteArray(p_input) : String(p_input).to_utf8_buffer();
		err = DataTableRecordIO::read_with(*codec, String(), &bytes, context, sink);
	} else if (p_input.get_type() == Variant::PACKED_BYTE_ARRAY && codec->read_bytes) {
		err = codec->read_bytes(p_input, context, sink);
	} else if (codec->read_text) {
		if (p_input.get_type() == Variant::PACKED_BYTE_ARRAY) {
			const PackedByteArray bytes = p_input;
			err = codec->read_text(String::utf8((const char *)bytes.ptr(), bytes.size()), context, sink);
		} else {
			err = codec->read_text(p_input, context, sink);
		}
	} else {
		context.error = "The format reads no text.";
	}
	ERR_FAIL_COND_V_MSG(err != OK, Ref<DataTable>(), vformat("Cannot read the %s table: %s", get_format_name(p_format), context.error));
	Ref<DataTable> table;
	table.instantiate();
	table->_take_rows(sink, *codec, p_schema, context);
	return table;
}

static DataTableCodecContext _data_table_write_context(const DataTable &p_table, DataTableCodecContext p_context) {
	p_context.table_name = p_table.get_table_name();
	p_context.row_name = p_table.get_row_name();
	p_context.key_column = p_table.get_schema().is_valid() ? p_table.get_schema()->get_key_column() : StringName();
	return p_context;
}

String DataTable::to_text(Format p_format, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	const DataTableCodec *codec = get_codec(p_format);
	ERR_FAIL_NULL_V_MSG(codec, String(), vformat("The format %s has no codec in this build.", get_format_name(p_format)));
	ERR_FAIL_COND_V_MSG(!codec->write_text && !codec->create_writer, String(), vformat("%s is no text format.", get_format_name(p_format)));
	DataTableCodecContext context = _data_table_write_context(*this, _make_context(p_options, p_text_format));
	String text;
	Error err = OK;
	if (codec->create_writer) {
		Ref<RecordWriter> writer = codec->create_writer();
		err = writer->open_bytes(context.options, context.format);
		if (err == OK) {
			err = DataTableRecordIO::write(*writer.ptr(), RowSource(*this), context, codec->keyed);
		}
		if (err == OK) {
			text = writer->get_text();
		} else if (context.error.is_empty()) {
			context.error = writer->get_error_message();
		}
	} else {
		err = codec->write_text(RowSource(*this), context, text);
	}
	ERR_FAIL_COND_V_MSG(err != OK, String(), vformat("Cannot write the table as %s: %s", get_format_name(p_format), context.error));
	return text;
}

PackedByteArray DataTable::to_bytes(Format p_format, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	const DataTableCodec *codec = get_codec(p_format);
	ERR_FAIL_NULL_V_MSG(codec, PackedByteArray(), vformat("The format %s has no codec in this build.", get_format_name(p_format)));
	if (!codec->write_bytes && codec->create_writer) {
		DataTableCodecContext context = _data_table_write_context(*this, _make_context(p_options, p_text_format));
		Ref<RecordWriter> writer = codec->create_writer();
		Error err = writer->open_bytes(context.options, context.format);
		if (err == OK) {
			err = DataTableRecordIO::write(*writer.ptr(), RowSource(*this), context, codec->keyed);
		}
		ERR_FAIL_COND_V_MSG(err != OK, PackedByteArray(), vformat("Cannot write the table as %s: %s", get_format_name(p_format), context.error));
		return writer->get_buffer();
	}
	if (!codec->write_bytes) {
		return to_text(p_format, p_options, p_text_format).to_utf8_buffer();
	}
	DataTableCodecContext context = _data_table_write_context(*this, _make_context(p_options, p_text_format));
	PackedByteArray bytes;
	const Error err = codec->write_bytes(RowSource(*this), context, bytes);
	ERR_FAIL_COND_V_MSG(err != OK, PackedByteArray(), vformat("Cannot write the table as %s: %s", get_format_name(p_format), context.error));
	return bytes;
}

Ref<DataTable> DataTable::create_from_text(const String &p_text, Format p_format, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	return _create_from(p_text, p_format, p_schema, p_options, p_text_format);
}

Ref<DataTable> DataTable::create_from_bytes(const PackedByteArray &p_bytes, Format p_format, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	return _create_from(p_bytes, p_format, p_schema, p_options, p_text_format);
}

Error DataTable::_read_file(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink, const DataTableCodec *&r_codec) {
	const Format format = get_format_from_path(p_path);
	ERR_FAIL_COND_V_MSG(format == FORMAT_MAX, ERR_FILE_UNRECOGNIZED, vformat("No DataTable format reads \"%s\".", p_path));
	const DataTableCodec &codec = codecs[format];
	r_codec = &codec;
	r_context.extension = p_path.get_extension().to_lower();
	Error err = OK;
	if (codec.create_reader) {
		err = DataTableRecordIO::read_with(codec, p_path, nullptr, r_context, r_sink);
	} else if (codec.read_file) {
		err = codec.read_file(p_path, r_context, r_sink);
	} else if (codec.read_text) {
		const String text = FileAccess::get_file_as_string(p_path, &err);
		if (err == OK) {
			err = codec.read_text(text, r_context, r_sink);
		}
	} else {
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path, &err);
		if (err == OK) {
			err = codec.read_bytes(bytes, r_context, r_sink);
		}
	}
	last_load_error = err == OK ? String() : r_context.error;
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot load \"%s\" as a table: %s", p_path, r_context.error));
	return OK;
}

Error DataTable::_write_file(const String &p_path, DataTableCodecContext &r_context, const DataTableRowSource &p_source) {
	const Format format = get_format_from_path(p_path);
	ERR_FAIL_COND_V_MSG(format == FORMAT_MAX, ERR_FILE_UNRECOGNIZED, vformat("No DataTable format writes \"%s\".", p_path));
	const DataTableCodec &codec = codecs[format];
	r_context.extension = p_path.get_extension().to_lower();
	Error err = OK;
	if (codec.create_writer) {
		Ref<RecordWriter> writer = codec.create_writer();
		err = writer->open_file(p_path, r_context.options, r_context.extension, r_context.format);
		if (err == OK) {
			err = DataTableRecordIO::write(*writer.ptr(), p_source, r_context, codec.keyed);
		} else {
			r_context.error = writer->get_error_message();
		}
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save the table to \"%s\": %s", p_path, r_context.error));
		return OK;
	}
	if (codec.write_file) {
		err = codec.write_file(p_source, r_context, p_path);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save the table to \"%s\": %s", p_path, r_context.error));
		return OK;
	}
	PackedByteArray bytes;
	String text;
	err = codec.write_bytes ? codec.write_bytes(p_source, r_context, bytes) : codec.write_text(p_source, r_context, text);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save the table to \"%s\": %s", p_path, r_context.error));
	// Written to <path>.tmp and renamed, like the record writers: a failed write leaves the old file as it was.
	const String temp_path = p_path + ".tmp";
	Ref<FileAccess> file = FileAccess::open(temp_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(file.is_null(), err, vformat("Cannot open \"%s\" for writing.", temp_path));
	if (codec.write_bytes) {
		file->store_buffer(bytes);
	} else {
		file->store_string(text);
	}
	file->flush();
	const Error file_error = file->get_error();
	file.unref();
	if (file_error != OK && file_error != ERR_FILE_EOF) {
		DirAccess::remove_absolute(temp_path);
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}
	Ref<DirAccess> dir = DirAccess::create_for_path(p_path);
	if (dir->rename(temp_path, p_path) != OK) {
		DirAccess::remove_absolute(temp_path);
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("Cannot rename \"%s\" to \"%s\".", temp_path, p_path));
	}
	return OK;
}

Error DataTable::load(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	DataTableCodecContext context = _make_context(p_options, p_text_format);
	context.table_name = table_name;
	_data_table_expect(context, schema);
	RowSink sink;
	sink.hint = schema;
	const Format format = get_format_from_path(p_path);
	if (format != FORMAT_MAX) {
		sink.set_rules(codecs[format], context.options);
	}
	const DataTableCodec *codec = nullptr;
	const Error err = _read_file(p_path, context, sink, codec);
	if (err != OK) {
		return err;
	}
	const Ref<DataTableSchema> hint = schema;
	_take_rows(sink, *codec, hint, context);
	return OK;
}

Error DataTable::save(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	DataTableCodecContext context = _data_table_write_context(*this, _make_context(p_options, p_text_format));
	return _write_file(p_path, context, RowSource(*this));
}

Error DataTable::save_rows(const DataTableRowSource &p_source, const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	DataTableCodecContext context = _data_table_write_context(*this, _make_context(p_options, p_text_format));
	return _write_file(p_path, context, p_source);
}

Ref<DataTable> DataTable::load_table(const String &p_path, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) {
	Ref<DataTable> table;
	table.instantiate();
	if (p_schema.is_valid()) {
		table->set_schema(p_schema);
	}
	if (table->load(p_path, p_options, p_text_format) != OK) {
		return Ref<DataTable>();
	}
	return table;
}

Ref<DataTable> DataTable::create_from_text_table(const String &p_text, Format p_format, const StringName &p_table_name, const Ref<Resource> &p_text_format) {
	return _create_from(p_text, p_format, Ref<DataTableSchema>(), Ref<SerializerOptions>(), p_text_format, p_table_name);
}

PackedStringArray DataTable::get_file_table_names(const String &p_path) {
	const Format format = get_format_from_path(p_path);
	ERR_FAIL_COND_V_MSG(format == FORMAT_MAX, PackedStringArray(), vformat("No DataTable format reads \"%s\".", p_path));
	const DataTableCodec &codec = codecs[format];
	PackedStringArray names;
	if (codec.get_table_names == nullptr) {
		return names;
	}
	DataTableCodecContext context = _make_context(Ref<SerializerOptions>());
	context.extension = p_path.get_extension().to_lower();
	const Error err = codec.get_table_names(p_path, context, names);
	ERR_FAIL_COND_V_MSG(err != OK, PackedStringArray(), vformat("Cannot read the tables of \"%s\": %s", p_path, context.error));
	return names;
}

String DataTable::get_format_issue(Format p_format) const {
	const DataTableCodec *codec = get_codec(p_format);
	if (codec == nullptr) {
		return vformat("%s has no codec in this build.", get_format_name(p_format));
	}
	if (codec->keyed) {
		const String issue = DataTableRecords::get_key_issue(RowSource(*this), _data_table_write_context(*this, _make_context(Ref<SerializerOptions>())));
		if (!issue.is_empty()) {
			return issue;
		}
	}
	if (!codec->flat) {
		return String();
	}
	const int rows = get_row_count();
	for (int column = 0; column < get_column_count(); column++) {
		const Variant::Type type = columns[column].type;
		bool nested = type == Variant::ARRAY || type == Variant::DICTIONARY || type >= Variant::PACKED_BYTE_ARRAY;
		for (int row = 0; type == Variant::NIL && !nested && row < rows; row++) {
			if (_has_cell(row, column)) {
				const Variant::Type cell_type = _get_cell(row, column).get_type();
				nested = cell_type == Variant::ARRAY || cell_type == Variant::DICTIONARY || cell_type >= Variant::PACKED_BYTE_ARRAY;
			}
		}
		if (nested) {
			return vformat("column '%s' is nested, %s is flat", get_column_name(column), get_format_name(p_format));
		}
		if (p_format == FORMAT_XML && !XMLRecordWriter::is_valid_name(get_column_name(column))) {
			return vformat("column '%s' is no XML name, its invalid characters are written as _xHHHH_", get_column_name(column));
		}
	}
	return String();
}

void DataTable::register_codec(Format p_format, const DataTableCodec &p_codec) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	codecs[p_format] = p_codec;
}

void DataTable::unregister_codec(Format p_format) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	codecs[p_format] = DataTableCodec();
}

const DataTableCodec *DataTable::get_codec(Format p_format) {
	ERR_FAIL_INDEX_V(p_format, FORMAT_MAX, nullptr);
	const DataTableCodec &codec = codecs[p_format];
	return codec.extensions != nullptr ? &codec : nullptr;
}

void DataTable::register_row_cursor(const String &p_endings, DataTableRowCursorOpen p_open) {
	for (const String &ending : p_endings.to_lower().split(",", false)) {
		row_cursors[ending] = p_open;
	}
}

void DataTable::unregister_row_cursor(const String &p_endings) {
	for (const String &ending : p_endings.to_lower().split(",", false)) {
		row_cursors.erase(ending);
	}
}

DataTableRowCursorOpen DataTable::get_row_cursor_opener(const String &p_path) {
	const DataTableRowCursorOpen *found = row_cursors.getptr(p_path.get_extension().to_lower());
	return found ? *found : nullptr;
}

DataTable::Format DataTable::get_format_from_path(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	if (extension.is_empty()) {
		return FORMAT_MAX;
	}
	for (int format = 0; format < FORMAT_MAX; format++) {
		if (codecs[format].extensions != nullptr && String(codecs[format].extensions).split(",").has(extension)) {
			return Format(format);
		}
	}
	return FORMAT_MAX;
}

String DataTable::get_format_name(Format p_format) {
	static const char *names[FORMAT_MAX] = { "JSON", "CSV", "INI", "XML", "YAML", "TOML", "BINARY", "SQLite" };
	ERR_FAIL_INDEX_V(p_format, FORMAT_MAX, String());
	return names[p_format];
}

// Saved as [row count, then per column: name, cells, absent rows]. The cells of a String or StringName column are
// [UTF-8 bytes (PackedByteArray), offsets (PackedInt32Array, rows + 1)] (#534): no UTF-32 String per cell. Absent cells
// have length 0. This compact form is only for the binary format (.res): ResourceFormatSaverBinary::is_saving() is true
// on this thread while a binary save reads the properties (a per-thread counter, not a flag on the resource). A text
// format (.tres) keeps the readable form, one PackedStringArray or Array of the column type per column. Like every other
// column, absent cells hold the default. _set_data() loads both forms from both kinds of file. The UTF-8 is not
// validated on load; invalid bytes give replacement characters when a cell is read.
Array DataTable::_get_data() const {
	Array data;
	const int rows = get_row_count();
	data.push_back(rows);
	const bool binary = ResourceFormatSaverBinary::is_saving();
	for (int column = 0; column < get_column_count(); column++) {
		PackedInt32Array absent;
		for (int row = 0; row < rows; row++) {
			if (!_has_cell(row, column)) {
				absent.push_back(row);
			}
		}
		const Column &source = columns[column];
		Variant cells;
		if (binary && (source.type == Variant::STRING || source.type == Variant::STRING_NAME)) {
			const StringColumn &texts = source.texts;
			// Without absent rows and unused bytes the column's own buffer is the saved one: one copy.
			const bool direct = absent.is_empty() && texts.is_compact() && texts.get_waste() == 0;
			uint64_t total = 0;
			if (direct) {
				total = texts.get_byte_count();
			} else {
				for (int row = 0; row < rows; row++) {
					total += _has_cell(row, column) ? texts.get_length(row) : 0;
				}
			}
			PackedByteArray bytes;
			PackedInt32Array offsets;
			if (total > INT32_MAX) {
				ERR_PRINT(vformat("The text of column \"%s\" is over 2 GiB; it is not saved.", get_column_name(column)));
				offsets.resize(rows + 1); // Empty cells, the column keeps its place in the data.
			} else {
				bytes.resize(total);
				offsets.resize(rows + 1);
				uint8_t *bytes_w = bytes.ptrw();
				int32_t *offsets_w = offsets.ptrw();
				if (direct && total > 0) {
					memcpy(bytes_w, texts.get_ptr(0), total);
				}
				uint32_t at = 0;
				for (int row = 0; row < rows; row++) {
					offsets_w[row] = at;
					if (_has_cell(row, column)) {
						const uint32_t length = texts.get_length(row);
						if (length > 0) {
							if (!direct) {
								memcpy(bytes_w + at, texts.get_ptr(row), length);
							}
							at += length;
						}
					}
				}
				offsets_w[rows] = at;
			}
			Array pair;
			pair.push_back(bytes);
			pair.push_back(offsets);
			cells = pair;
		} else {
			cells = get_column_values(column);
		}
		data.push_back(get_column_name(column));
		data.push_back(cells);
		data.push_back(absent);
	}
	return data;
}

void DataTable::_set_data(const Array &p_data) {
	ERR_FAIL_COND_MSG(p_data.is_empty() || (p_data.size() - 1) % 3 != 0, "Invalid DataTable data.");
	const int rows = p_data[0];
	ERR_FAIL_COND(rows < 0);
	_key_rows_changed();
	if (get_row_count() > 0) {
		_remove_rows(0, get_row_count());
	}
	_insert_rows(0, rows);
	for (int i = 1; i < p_data.size(); i += 3) {
		const StringName column_name = p_data[i];
		const int column = find_column(column_name);
		ERR_CONTINUE_MSG(column == -1, vformat("The saved column \"%s\" is not in the schema; its cells are dropped.", column_name));
		const Variant::Type column_type = columns[column].type;
		const PackedInt32Array absent = p_data[i + 2];
		if ((column_type == Variant::STRING || column_type == Variant::STRING_NAME) && p_data[i + 1].get_type() == Variant::ARRAY) {
			const Array cells = p_data[i + 1];
			if (cells.size() == 2 && cells[0].get_type() == Variant::PACKED_BYTE_ARRAY && cells[1].get_type() == Variant::PACKED_INT32_ARRAY) {
				// UTF-8 bytes and offsets.
				const PackedByteArray bytes = cells[0];
				const PackedInt32Array offsets = cells[1];
				ERR_CONTINUE_MSG(offsets.size() != rows + 1 || bytes.size() > INT32_MAX, vformat("The saved text of column \"%s\" does not fit its rows; it is dropped.", column_name));
				LocalVector<uint32_t> new_offsets;
				new_offsets.resize(offsets.size());
				bool valid = true;
				for (int row = 0; row < offsets.size(); row++) {
					valid = valid && offsets[row] >= 0;
					new_offsets[row] = MAX(offsets[row], 0);
				}
				LocalVector<char> new_bytes;
				new_bytes.resize(bytes.size());
				if (!bytes.is_empty()) {
					memcpy(new_bytes.ptr(), bytes.ptr(), bytes.size());
				}
				Column &target = columns[column];
				if (!valid || !target.texts.set_compact_data(std::move(new_offsets), std::move(new_bytes))) {
					target.texts.resize(rows); // Empty cells; the rows stay absent.
					ERR_PRINT(vformat("The saved text offsets of column \"%s\" are not valid; it is dropped.", column_name));
					continue;
				}
				// Present rows lose their absent bit (inserted rows are absent).
				int absent_index = 0;
				for (int row = 0; row < rows; row++) {
					if (absent_index < absent.size() && absent[absent_index] == row) {
						absent_index++;
						continue;
					}
					if (target.absent_count > 0 && _data_table_get_bit(target.absent_bits, row)) {
						_data_table_set_bit(target.absent_bits, row, false);
						target.absent_count--;
					}
				}
				continue;
			}
		}
		// Older files: the cells as a PackedStringArray or an Array of the column type.
		const Array values = p_data[i + 1];
		ERR_CONTINUE(values.size() != rows);
		int absent_index = 0;
		for (int row = 0; row < rows; row++) {
			if (absent_index < absent.size() && absent[absent_index] == row) {
				absent_index++;
				continue;
			}
			// A bool column is saved as a PackedByteArray of 0 and 1.
			const Variant &value = values[row];
			Variant typed;
			if (column_type == Variant::BOOL && value.get_type() == Variant::INT) {
				_set_cell(row, column, (int64_t)value != 0);
			} else if (_data_table_convert(column_type, value, typed)) {
				_set_cell(row, column, typed);
			} else {
				ERR_PRINT(vformat("Saved cell %d of column \"%s\" does not convert to %s; it is absent.", row, column_name, Variant::get_type_name(column_type)));
			}
		}
	}
	_compact_texts();
}

// The table's own schema (built-in) is copied with its fields, also by a shallow duplicate(): changing the columns
// of a copy must not change the original. A schema saved in a file stays shared.
Ref<Resource> DataTable::_duplicate(const DuplicateParams &p_params) const {
	Ref<DataTable> copy = Resource::_duplicate(p_params);
	if (copy.is_valid() && schema.is_valid() && copy->schema == schema && schema->is_built_in()) {
		copy->set_schema(schema->duplicate(true));
	}
	return copy;
}

void DataTable::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_schema", "schema"), &DataTable::set_schema);
	ClassDB::bind_method(D_METHOD("get_schema"), &DataTable::get_schema);
	ClassDB::bind_method(D_METHOD("set_table_name", "name"), &DataTable::set_table_name);
	ClassDB::bind_method(D_METHOD("get_table_name"), &DataTable::get_table_name);
	ClassDB::bind_method(D_METHOD("set_row_name", "name"), &DataTable::set_row_name);
	ClassDB::bind_method(D_METHOD("get_row_name"), &DataTable::get_row_name);

	ClassDB::bind_method(D_METHOD("set_columns", "columns"), &DataTable::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &DataTable::get_columns);
	ClassDB::bind_method(D_METHOD("get_column_count"), &DataTable::get_column_count);
	ClassDB::bind_method(D_METHOD("get_column_name", "column"), &DataTable::get_column_name);
	ClassDB::bind_method(D_METHOD("get_column_type", "column"), &DataTable::get_column_type);
	ClassDB::bind_method(D_METHOD("find_column", "name"), &DataTable::find_column);
	ClassDB::bind_method(D_METHOD("add_column", "name", "type", "at"), &DataTable::add_column, DEFVAL(Variant::NIL), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_columns", "columns"), &DataTable::add_columns);
	ClassDB::bind_method(D_METHOD("get_column_types"), &DataTable::get_column_types);
	ClassDB::bind_method(D_METHOD("remove_column", "column"), &DataTable::remove_column);
	ClassDB::bind_method(D_METHOD("rename_column", "column", "name"), &DataTable::rename_column);
	ClassDB::bind_method(D_METHOD("set_column_type", "column", "type"), &DataTable::set_column_type);

	ClassDB::bind_method(D_METHOD("get_row_count"), &DataTable::get_row_count);
	ClassDB::bind_method(D_METHOD("add_row", "values"), &DataTable::add_row, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("add_rows", "rows"), &DataTable::add_rows);
	ClassDB::bind_method(D_METHOD("insert_row", "at", "values"), &DataTable::insert_row, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("insert_rows", "at", "rows"), &DataTable::insert_rows);
	ClassDB::bind_method(D_METHOD("remove_rows", "at", "count"), &DataTable::remove_rows, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("clear_rows"), &DataTable::clear_rows);
	ClassDB::bind_method(D_METHOD("get_row", "row"), &DataTable::get_row);
	ClassDB::bind_method(D_METHOD("set_row", "row", "values"), &DataTable::set_row);
	ClassDB::bind_method(D_METHOD("set_rows", "rows"), &DataTable::set_rows);
	ClassDB::bind_method(D_METHOD("get_rows"), &DataTable::get_rows);

	ClassDB::bind_method(D_METHOD("get_cell", "row", "column"), &DataTable::get_cell);
	ClassDB::bind_method(D_METHOD("set_cell", "row", "column", "value"), &DataTable::set_cell);
	ClassDB::bind_method(D_METHOD("has_cell", "row", "column"), &DataTable::has_cell);
	ClassDB::bind_method(D_METHOD("erase_cell", "row", "column"), &DataTable::erase_cell);
	ClassDB::bind_method(D_METHOD("get_column_values", "column"), &DataTable::get_column_values);

	ClassDB::bind_method(D_METHOD("get_absent_cells", "column"), &DataTable::get_absent_cells);
	ClassDB::bind_method(D_METHOD("set_column_values", "column", "values", "absent"), &DataTable::set_column_values, DEFVAL(PackedInt64Array()));

	ClassDB::bind_method(D_METHOD("find_rows", "column", "value"), &DataTable::find_rows);
	ClassDB::bind_method(D_METHOD("find_row", "key"), &DataTable::find_row);
	ClassDB::bind_method(D_METHOD("set_key_column", "column"), &DataTable::set_key_column);
	ClassDB::bind_method(D_METHOD("get_key_column"), &DataTable::get_key_column);
	ClassDB::bind_method(D_METHOD("get_value", "row_key", "column", "default"), &DataTable::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("set_value", "row_key", "column", "value"), &DataTable::set_value);
	ClassDB::bind_method(D_METHOD("has_value", "row_key", "column"), &DataTable::has_value);
	ClassDB::bind_static_method("DataTable", D_METHOD("create_matrix", "row_keys", "column_keys", "type", "default", "key_column", "key_type"), &DataTable::create_matrix, DEFVAL(Variant()), DEFVAL(StringName()), DEFVAL(Variant::STRING));
	ClassDB::bind_method(D_METHOD("sort_rows", "column", "order"), &DataTable::sort_rows, DEFVAL(SORT_ORDER_ASCENDING));
	ClassDB::bind_method(D_METHOD("get_sorted_rows", "column", "order"), &DataTable::get_sorted_rows, DEFVAL(SORT_ORDER_ASCENDING));
	ClassDB::bind_method(D_METHOD("validate", "options"), &DataTable::validate, DEFVAL(Ref<DataTableValidationOptions>()));

	ClassDB::bind_static_method("DataTable", D_METHOD("create_from_records", "records"), &DataTable::create_from_records);
	ClassDB::bind_static_method("DataTable", D_METHOD("create_from_array", "array", "schema", "options"), &DataTable::create_from_array, DEFVAL(Ref<DataTableSchema>()), DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_method(D_METHOD("fill_array", "target"), &DataTable::fill_array);

	ClassDB::bind_method(D_METHOD("_set_data", "data"), &DataTable::_set_data);
	ClassDB::bind_method(D_METHOD("_get_data"), &DataTable::_get_data);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "table_name"), "set_table_name", "get_table_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "row_name"), "set_row_name", "get_row_name");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "columns", PROPERTY_HINT_ARRAY_TYPE, "DataTableColumn", PROPERTY_USAGE_EDITOR), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rows", PROPERTY_HINT_ARRAY_TYPE, "Dictionary", PROPERTY_USAGE_NONE), "set_rows", "get_rows");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "schema", PROPERTY_HINT_RESOURCE_TYPE, "DataTableSchema"), "set_schema", "get_schema");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "key_column", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_key_column", "get_key_column");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_INTERNAL), "_set_data", "_get_data");

	ClassDB::bind_method(D_METHOD("apply_operation", "operation"), &DataTable::apply_operation);
	ClassDB::bind_method(D_METHOD("revert_operation", "operation"), &DataTable::revert_operation);

	ADD_SIGNAL(MethodInfo("cells_changed", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::INT, "row_count"), PropertyInfo(Variant::INT, "column_count")));
	ADD_SIGNAL(MethodInfo("rows_inserted", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("rows_removed", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("columns_changed"));

	BIND_ENUM_CONSTANT(SORT_ORDER_ASCENDING);
	BIND_ENUM_CONSTANT(SORT_ORDER_DESCENDING);

	BIND_ENUM_CONSTANT(FORMAT_JSON);
	BIND_ENUM_CONSTANT(FORMAT_CSV);
	BIND_ENUM_CONSTANT(FORMAT_INI);
	BIND_ENUM_CONSTANT(FORMAT_XML);
	BIND_ENUM_CONSTANT(FORMAT_YAML);
	BIND_ENUM_CONSTANT(FORMAT_TOML);
	BIND_ENUM_CONSTANT(FORMAT_BINARY);
	BIND_ENUM_CONSTANT(FORMAT_SQLITE);
	BIND_ENUM_CONSTANT(FORMAT_MAX);

	_register_core_codecs();
	_register_binary_codec();
}

DataTable::DataTable() {
	// Every change of rows, cells or columns announces itself through these signals.
	const Callable changed = callable_mp(this, &DataTable::_key_rows_changed);
	connect(SNAME("cells_changed"), changed.unbind(4));
	connect(SNAME("rows_inserted"), changed.unbind(2));
	connect(SNAME("rows_removed"), changed.unbind(2));
	connect(SNAME("columns_changed"), changed);
}
