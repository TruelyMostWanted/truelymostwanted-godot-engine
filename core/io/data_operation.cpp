/**************************************************************************/
/*  data_operation.cpp                                                    */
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

#include "data_operation.h"

#include "core/io/data_table.h"
#include "core/object/class_db.h"

// Constructors.

Ref<DataOperation> DataOperation::set_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	PackedByteArray erased;
	for (const Variant &value : p_values) {
		erased.push_back(value.get_type() == Variant::NIL ? 1 : 0);
	}
	return write_cells(p_rows, p_columns, p_values, erased);
}

Ref<DataOperation> DataOperation::write_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const PackedByteArray &p_absent) {
	ERR_FAIL_COND_V_MSG(p_rows.size() != p_columns.size() || p_rows.size() != p_values.size() || p_rows.size() != p_absent.size(), Ref<DataOperation>(), "Rows, columns and values need one entry per cell.");
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_CELLS;
	operation->rows.resize(p_rows.size());
	operation->columns.resize(p_rows.size());
	operation->values.resize(p_rows.size());
	operation->absent.resize(p_rows.size());
	for (int i = 0; i < p_rows.size(); i++) {
		ERR_FAIL_COND_V_MSG(p_rows[i] < 0 || p_columns[i] < 0, Ref<DataOperation>(), vformat("Cell %d has a negative row or column.", i));
		operation->rows[i] = p_rows[i];
		operation->columns[i] = p_columns[i];
		operation->values[i] = p_values[i];
		operation->absent[i] = p_absent[i];
	}
	return operation;
}

Ref<DataOperation> DataOperation::insert_rows(int p_at, const TypedArray<Dictionary> &p_rows) {
	ERR_FAIL_COND_V_MSG(p_at < 0, Ref<DataOperation>(), "The row to insert at must not be negative.");
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_ROWS;
	operation->_extra().records = p_rows;
	for (int i = 0; i < p_rows.size(); i++) {
		operation->rows.push_back(p_at + i);
	}
	return operation;
}

Ref<DataOperation> DataOperation::remove_rows(const PackedInt32Array &p_rows) {
	PackedInt32Array sorted = p_rows;
	sorted.sort();
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_ROWS;
	operation->_extra().removal = true;
	for (int i = 0; i < sorted.size(); i++) {
		ERR_FAIL_COND_V_MSG(sorted[i] < 0, Ref<DataOperation>(), "A row to remove is negative.");
		if (i == 0 || sorted[i] != sorted[i - 1]) {
			operation->rows.push_back(sorted[i]);
		}
	}
	return operation;
}

Ref<DataOperation> DataOperation::order_rows(const PackedInt32Array &p_order) {
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_ORDER_ROWS;
	LocalVector<uint8_t> seen;
	seen.resize_initialized(p_order.size());
	for (int row : p_order) {
		ERR_FAIL_COND_V_MSG(row < 0 || row >= p_order.size() || seen[row], Ref<DataOperation>(), "The order must name each row once.");
		seen[row] = 1;
		operation->rows.push_back(row);
	}
	return operation;
}

Ref<DataOperation> DataOperation::insert_column(const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND_V_MSG(p_name == StringName(), Ref<DataOperation>(), "A column needs a name.");
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataOperation>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_INSERT_COLUMN;
	operation->_extra().name = p_name;
	operation->_extra().type = p_type;
	operation->_extra().column = p_at;
	return operation;
}

Ref<DataOperation> DataOperation::remove_column(int p_column) {
	ERR_FAIL_COND_V_MSG(p_column < 0, Ref<DataOperation>(), "The column must not be negative.");
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_REMOVE_COLUMN;
	operation->_extra().column = p_column;
	return operation;
}

Ref<DataOperation> DataOperation::move_column(int p_from, int p_to) {
	ERR_FAIL_COND_V_MSG(p_from < 0 || p_to < 0, Ref<DataOperation>(), "The columns must not be negative.");
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_MOVE_COLUMN;
	operation->_extra().column = p_from;
	operation->_extra().target = p_to;
	return operation;
}

Ref<DataOperation> DataOperation::rename_column(int p_column, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_column < 0, Ref<DataOperation>(), "The column must not be negative.");
	ERR_FAIL_COND_V_MSG(p_name == StringName(), Ref<DataOperation>(), "A column needs a name.");
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_RENAME_COLUMN;
	operation->_extra().column = p_column;
	operation->_extra().name = p_name;
	return operation;
}

Ref<DataOperation> DataOperation::set_column_type(int p_column, Variant::Type p_type) {
	ERR_FAIL_COND_V_MSG(p_column < 0, Ref<DataOperation>(), "The column must not be negative.");
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataOperation>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_SET_COLUMN_TYPE;
	operation->_extra().column = p_column;
	operation->_extra().type = p_type;
	return operation;
}

Ref<DataOperation> DataOperation::group(const TypedArray<DataOperation> &p_operations) {
	Ref<DataOperation> operation;
	operation.instantiate();
	operation->kind = KIND_GROUP;
	for (int i = 0; i < p_operations.size(); i++) {
		const Ref<DataOperation> part = p_operations[i];
		ERR_FAIL_COND_V_MSG(part.is_null(), Ref<DataOperation>(), "A group needs operations.");
		operation->_extra().operations.push_back(part);
	}
	return operation;
}

bool DataOperation::can_merge(const Ref<DataOperation> &p_next) const {
	return p_next.is_valid() && kind == KIND_CELLS && p_next->kind == KIND_CELLS && rows.size() == 1 && p_next->rows.size() == 1 && rows[0] == p_next->rows[0] && columns[0] == p_next->columns[0];
}

bool DataOperation::merge(const Ref<DataOperation> &p_next) {
	if (!can_merge(p_next)) {
		return false;
	}
	values[0] = p_next->values[0]; // The old value stays the first one.
	absent[0] = p_next->absent[0];
	return true;
}

int64_t DataOperation::_column_bytes(const DataTable::Column &p_column) {
	return int64_t(p_column.ints.size()) * sizeof(int64_t) + int64_t(p_column.floats.size()) * sizeof(double) + p_column.bools.size() + int64_t(p_column.values.size()) * sizeof(Variant) + int64_t(p_column.texts.get_memory_usage()) + int64_t(p_column.absent_bits.size()) * sizeof(uint64_t);
}

int64_t DataOperation::get_memory_usage() const {
	int64_t bytes = sizeof(DataOperation) + (rows.size() + columns.size()) * sizeof(int32_t) + values.size() * sizeof(Variant) + absent.size();
	if (!extra) {
		return bytes;
	}
	bytes += sizeof(Extra);
	if (extra->payload.is_valid()) {
		for (const DataTable::Column &column : extra->payload->columns) {
			bytes += _column_bytes(column);
		}
	}
	if (extra->kept) {
		bytes += _column_bytes(*extra->kept);
	}
	for (const Ref<DataOperation> &part : extra->operations) {
		bytes += part->get_memory_usage();
	}
	return bytes;
}

int64_t DataOperation::estimate_kept_bytes(const DataTable *p_table) const {
	ERR_FAIL_NULL_V(p_table, 0);
	if (applied) {
		return get_memory_usage();
	}
	switch (kind) {
		case KIND_ROWS: {
			if (!extra->removal || p_table->row_count == 0) {
				break;
			}
			// The removed rows at the average size of a row of each column.
			int64_t bytes = 0;
			for (const DataTable::Column &column : p_table->columns) {
				bytes += _column_bytes(column) * int64_t(rows.size()) / p_table->row_count;
			}
			return get_memory_usage() + bytes;
		}
		case KIND_REMOVE_COLUMN:
		case KIND_SET_COLUMN_TYPE:
			if (extra->column < (int)p_table->columns.size()) {
				return get_memory_usage() + _column_bytes(p_table->columns[extra->column]);
			}
			break;
		case KIND_GROUP: {
			int64_t bytes = sizeof(DataOperation) + sizeof(Extra);
			for (const Ref<DataOperation> &part : extra->operations) {
				bytes += part->estimate_kept_bytes(p_table);
			}
			return bytes;
		}
		default:
			break;
	}
	return get_memory_usage();
}

// Checks against the table, before anything changes.

// A refused operation reports its reason without printing: the editor shows it in a toast, apply() prints it.
#define DATA_OPERATION_REFUSE_IF(m_cond, m_err, m_msg) \
	if (unlikely(m_cond)) { \
		if (r_message) { \
			*r_message = m_msg; \
		} \
		return m_err; \
	}

Error DataOperation::check(const DataTable *p_table, String *r_message) const {
	ERR_FAIL_NULL_V(p_table, ERR_INVALID_PARAMETER);
	const int row_count = p_table->get_row_count();
	const int column_count = p_table->get_column_count();
	switch (kind) {
		case KIND_CELLS:
			for (uint32_t i = 0; i < rows.size(); i++) {
				DATA_OPERATION_REFUSE_IF(rows[i] >= row_count || columns[i] >= column_count, ERR_PARAMETER_RANGE_ERROR, vformat("Cell (%d, %d) is out of range (%d rows, %d columns).", rows[i], columns[i], row_count, column_count));
				Variant typed;
				DATA_OPERATION_REFUSE_IF(!absent[i] && !DataTable::convert_cell(p_table->get_column_type(columns[i]), values[i], typed), ERR_INVALID_DATA, vformat("The value %s does not convert to the type of column \"%s\".", DataTable::value_to_text(values[i]), p_table->get_column_name(columns[i])));
			}
			break;
		case KIND_ROWS:
			if (extra->removal) {
				DATA_OPERATION_REFUSE_IF(!rows.is_empty() && rows[rows.size() - 1] >= row_count, ERR_PARAMETER_RANGE_ERROR, vformat("Row %d is out of range (%d rows).", rows[rows.size() - 1], row_count));
			} else {
				DATA_OPERATION_REFUSE_IF(!rows.is_empty() && rows[0] > row_count, ERR_PARAMETER_RANGE_ERROR, vformat("Row %d to insert at is out of range (%d rows).", rows[0], row_count));
				// Before the first apply builds the payload: every key names a column, so nothing changes on error.
				for (int i = 0; i < extra->records.size(); i++) {
					for (const Variant &key : Dictionary(extra->records[i]).keys()) {
						DATA_OPERATION_REFUSE_IF(p_table->find_column(key) == -1, ERR_INVALID_PARAMETER, vformat("Row %d has the key \"%s\", which is no column of the table.", i, key));
					}
				}
			}
			break;
		case KIND_ORDER_ROWS:
			DATA_OPERATION_REFUSE_IF((int)rows.size() != row_count, ERR_INVALID_DATA, vformat("The order has %d rows, the table %d.", rows.size(), row_count));
			break;
		case KIND_INSERT_COLUMN:
			DATA_OPERATION_REFUSE_IF(extra->column > column_count, ERR_PARAMETER_RANGE_ERROR, vformat("Column %d to insert at is out of range (%d columns).", extra->column, column_count));
			DATA_OPERATION_REFUSE_IF(p_table->find_column(extra->name) != -1, ERR_ALREADY_EXISTS, vformat("The table already has a column \"%s\".", extra->name));
			break;
		case KIND_MOVE_COLUMN:
		case KIND_REMOVE_COLUMN:
		case KIND_RENAME_COLUMN:
		case KIND_SET_COLUMN_TYPE:
			DATA_OPERATION_REFUSE_IF(extra->column >= column_count || (kind == KIND_MOVE_COLUMN && extra->target >= column_count), ERR_PARAMETER_RANGE_ERROR, vformat("Column %d is out of range (%d columns).", MAX(extra->column, extra->target), column_count));
			DATA_OPERATION_REFUSE_IF(kind == KIND_RENAME_COLUMN && p_table->find_column(extra->name) != -1, ERR_ALREADY_EXISTS, vformat("The table already has a column \"%s\".", extra->name));
			DATA_OPERATION_REFUSE_IF(kind != KIND_RENAME_COLUMN && kind != KIND_MOVE_COLUMN && kind != KIND_REMOVE_COLUMN && p_table->columns[extra->column].field.is_null(), ERR_UNAVAILABLE, "The column has no field in the schema.");
			break;
		case KIND_GROUP:
			break;
	}
	return OK;
}

#undef DATA_OPERATION_REFUSE_IF

// Cells and rows.

void DataOperation::_apply_cells(DataTable *p_table, bool p_revert) {
	if (rows.is_empty()) {
		return;
	}
	const uint32_t count = rows.size();
	if (!p_revert) {
		values.resize(count * 2);
		absent.resize(count * 2);
		for (uint32_t i = 0; i < count; i++) {
			const bool present = p_table->_has_cell(rows[i], columns[i]);
			values[count + i] = present ? p_table->_get_cell(rows[i], columns[i]) : Variant();
			absent[count + i] = present ? 0 : 1;
		}
	}
	const Variant *cells = values.ptr() + (p_revert ? count : 0);
	const uint8_t *erased = absent.ptr() + (p_revert ? count : 0);
	int first_row = rows[0];
	int last_row = rows[0];
	int first_column = columns[0];
	int last_column = columns[0];
	// Backwards on revert: a cell given twice gets its first old value back.
	for (uint32_t n = 0; n < rows.size(); n++) {
		const uint32_t i = p_revert ? rows.size() - 1 - n : n;
		if (erased[i]) {
			if (p_table->_has_cell(rows[i], columns[i])) {
				p_table->_erase_cell(rows[i], columns[i]);
			}
		} else {
			Variant typed;
			DataTable::convert_cell(p_table->columns[columns[i]].type, cells[i], typed);
			p_table->_set_cell(rows[i], columns[i], typed);
		}
		first_row = MIN(first_row, rows[i]);
		last_row = MAX(last_row, rows[i]);
		first_column = MIN(first_column, columns[i]);
		last_column = MAX(last_column, columns[i]);
	}
	// One signal for the box of the changed cells, not one per cell (a paste of 10,000 cells).
	p_table->emit_signal(SNAME("cells_changed"), first_row, first_column, last_row - first_row + 1, last_column - first_column + 1);
}

// An empty table with the columns (names and types) of `p_table`: the cells of inserted or removed rows.
static Ref<DataTable> _data_operation_payload(const DataTable *p_table) {
	Ref<DataTable> payload;
	payload.instantiate();
	Dictionary types;
	for (int c = 0; c < p_table->get_column_count(); c++) {
		types[String(p_table->get_column_name(c))] = int(p_table->get_column_type(c));
	}
	payload->add_columns(types);
	return payload;
}

void DataOperation::_build_payload(DataTable *p_table) {
	extra->payload = _data_operation_payload(p_table);
	extra->payload->_insert_rows(0, extra->records.size());
	for (int i = 0; i < extra->records.size(); i++) {
		extra->payload->_write_row(i, extra->records[i], false); // check() found every key.
	}
	extra->records.clear();
}

void DataOperation::_insert_payload(DataTable *p_table) {
	const int column_count = p_table->get_column_count();
	uint32_t i = 0;
	// Ascending runs of rows: each run is inserted at once and announced with one rows_inserted.
	while (i < rows.size()) {
		uint32_t end = i;
		while (end + 1 < rows.size() && rows[end + 1] == rows[end] + 1) {
			end++;
		}
		p_table->_insert_rows(rows[i], end - i + 1);
		for (uint32_t j = i; j <= end; j++) {
			for (int c = 0; c < column_count; c++) {
				if (extra->payload->_has_cell(j, c)) {
					p_table->_set_cell(rows[j], c, extra->payload->_get_cell(j, c));
				}
			}
		}
		p_table->emit_signal(SNAME("rows_inserted"), rows[i], int(end - i + 1));
		i = end + 1;
	}
	extra->payload.unref(); // The table holds the cells again.
}

void DataOperation::_remove_into_payload(DataTable *p_table) {
	const int column_count = p_table->get_column_count();
	extra->payload = _data_operation_payload(p_table);
	extra->payload->_insert_rows(0, rows.size());
	for (uint32_t j = 0; j < rows.size(); j++) {
		for (int c = 0; c < column_count; c++) {
			if (p_table->_has_cell(rows[j], c)) {
				extra->payload->_set_cell(j, c, p_table->_get_cell(rows[j], c));
			}
		}
	}
	// Descending runs: the rows before a removed run keep their index.
	int i = int(rows.size()) - 1;
	while (i >= 0) {
		int start = i;
		while (start > 0 && rows[start - 1] == rows[start] - 1) {
			start--;
		}
		p_table->_remove_rows(rows[start], i - start + 1);
		p_table->emit_signal(SNAME("rows_removed"), rows[start], i - start + 1);
		i = start - 1;
	}
}

void DataOperation::_order(DataTable *p_table, const LocalVector<int32_t> &p_order) {
	const int row_count = p_table->get_row_count();
	const int column_count = p_table->get_column_count();
	// One column at a time: the memory of one column, not of the table.
	LocalVector<Variant> cells;
	LocalVector<uint8_t> present;
	cells.resize(row_count);
	present.resize(row_count);
	for (int c = 0; c < column_count; c++) {
		for (int row = 0; row < row_count; row++) {
			present[row] = p_table->_has_cell(row, c) ? 1 : 0;
			cells[row] = present[row] ? p_table->_get_cell(row, c) : Variant();
		}
		for (int row = 0; row < row_count; row++) {
			const int source = p_order[row];
			if (present[source]) {
				p_table->_set_cell(row, c, cells[source]);
			} else if (present[row]) {
				p_table->_erase_cell(row, c);
			}
		}
	}
	p_table->emit_signal(SNAME("cells_changed"), 0, 0, row_count, column_count);
}

// Columns: a removed or moved column keeps its storage and field.

void DataOperation::_take_column(DataTable *p_table, int p_column) {
	extra->kept_key = p_table->get_key_column() == p_table->get_column_name(p_column);
	extra->kept = memnew(DataTable::Column(std::move(p_table->columns[p_column])));
	p_table->_key_rows_changed();
	p_table->_watch_field(extra->kept->field, false);
	p_table->columns.remove_at(p_column);
	p_table->updating_layout = true;
	TypedArray<DataLayoutColumn> remaining = p_table->layout->get_columns();
	remaining.remove_at(p_column);
	p_table->layout->set_columns(remaining);
	p_table->updating_layout = false;
}

void DataOperation::_put_column(DataTable *p_table, int p_column) {
	const Ref<DataLayoutColumn> field = extra->kept->field;
	TypedArray<DataLayoutColumn> fields = p_table->layout->get_columns();
	fields.insert(p_column, field);
	p_table->updating_layout = true;
	p_table->layout->set_columns(fields);
	if (extra->kept_key) {
		p_table->layout->set_key_column(field->get_name());
	}
	p_table->updating_layout = false;
	p_table->columns.insert(p_column, std::move(*extra->kept));
	memdelete(extra->kept);
	extra->kept = nullptr;
	p_table->_key_rows_changed();
	p_table->_watch_field(field, true);
}

// Apply and revert.

Error DataOperation::_apply(DataTable *p_table) {
	switch (kind) {
		case KIND_CELLS:
			_apply_cells(p_table, false);
			break;
		case KIND_ROWS:
			if (extra->removal) {
				_remove_into_payload(p_table);
			} else {
				if (extra->payload.is_null()) {
					_build_payload(p_table);
				}
				_insert_payload(p_table);
			}
			break;
		case KIND_ORDER_ROWS:
			_order(p_table, rows);
			break;
		case KIND_INSERT_COLUMN:
			extra->target = extra->column < 0 ? p_table->get_column_count() : extra->column;
			p_table->add_column(extra->name, extra->type, extra->target); // Emits columns_changed and changed.
			return OK;
		case KIND_REMOVE_COLUMN:
			_take_column(p_table, extra->column);
			p_table->_emit_columns_changed();
			return OK;
		case KIND_MOVE_COLUMN:
			_take_column(p_table, extra->column);
			_put_column(p_table, extra->target);
			p_table->_emit_columns_changed();
			return OK;
		case KIND_SET_COLUMN_TYPE:
			// The old column is kept as it is: its packed arrays are shared until one side writes.
			extra->kept = memnew(DataTable::Column(p_table->columns[extra->column]));
			p_table->set_column_type(extra->column, extra->type);
			return OK;
		case KIND_RENAME_COLUMN:
			extra->old_name = p_table->get_column_name(extra->column);
			p_table->rename_column(extra->column, extra->name);
			return OK;
		case KIND_GROUP:
			for (uint32_t i = 0; i < extra->operations.size(); i++) {
				const Error err = extra->operations[i]->apply(p_table);
				if (err != OK) {
					for (int j = int(i) - 1; j >= 0; j--) {
						extra->operations[j]->revert(p_table);
					}
					return err;
				}
			}
			return OK;
	}
	p_table->emit_changed();
	return OK;
}

Error DataOperation::_revert(DataTable *p_table) {
	switch (kind) {
		case KIND_CELLS:
			_apply_cells(p_table, true);
			break;
		case KIND_ROWS:
			if (extra->removal) {
				_insert_payload(p_table);
			} else {
				_remove_into_payload(p_table);
			}
			break;
		case KIND_ORDER_ROWS: {
			LocalVector<int32_t> inverse;
			inverse.resize(rows.size());
			for (uint32_t i = 0; i < rows.size(); i++) {
				inverse[rows[i]] = i;
			}
			_order(p_table, inverse);
		} break;
		case KIND_INSERT_COLUMN:
			p_table->remove_column(extra->target);
			return OK;
		case KIND_REMOVE_COLUMN:
			_put_column(p_table, extra->column);
			p_table->_emit_columns_changed();
			return OK;
		case KIND_MOVE_COLUMN:
			_take_column(p_table, extra->target);
			_put_column(p_table, extra->column);
			p_table->_emit_columns_changed();
			return OK;
		case KIND_SET_COLUMN_TYPE:
			// The old column comes back as it was, also the cells that did not convert to the new type.
			p_table->updating_layout = true;
			extra->kept->field->set_value_type(extra->kept->type);
			p_table->updating_layout = false;
			p_table->columns[extra->column] = std::move(*extra->kept);
			memdelete(extra->kept);
			extra->kept = nullptr;
			p_table->_emit_columns_changed();
			return OK;
		case KIND_RENAME_COLUMN:
			p_table->rename_column(extra->column, extra->old_name);
			return OK;
		case KIND_GROUP:
			for (int i = int(extra->operations.size()) - 1; i >= 0; i--) {
				const Error err = extra->operations[i]->revert(p_table);
				ERR_FAIL_COND_V(err != OK, err);
			}
			return OK;
	}
	p_table->emit_changed();
	return OK;
}

Error DataOperation::apply(DataTable *p_table) {
	ERR_FAIL_NULL_V(p_table, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(applied, ERR_ALREADY_IN_USE, "The operation is applied already: revert it first.");
	String message;
	Error err = check(p_table, &message);
	ERR_FAIL_COND_V_MSG(err != OK, err, message);
	err = _apply(p_table);
	if (err != OK) {
		return err;
	}
	applied = true;
	applied_rows = p_table->get_row_count();
	applied_columns = p_table->get_column_count();
	return OK;
}

Error DataOperation::revert(DataTable *p_table) {
	ERR_FAIL_NULL_V(p_table, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(!applied, ERR_DOES_NOT_EXIST, "The operation is not applied.");
	ERR_FAIL_COND_V_MSG(p_table->get_row_count() != applied_rows || p_table->get_column_count() != applied_columns, ERR_INVALID_DATA, "The table changed shape since the operation was applied: operations are reverted in reverse order (LIFO) only.");
	const Error err = _revert(p_table);
	if (err == OK) {
		applied = false;
	}
	return err;
}

DataOperation::~DataOperation() {
	if (extra) {
		if (extra->kept) {
			memdelete(extra->kept);
		}
		memdelete(extra);
	}
}

void DataOperation::_bind_methods() {
	ClassDB::bind_static_method("DataOperation", D_METHOD("set_cells", "rows", "columns", "values"), &DataOperation::set_cells);
	ClassDB::bind_static_method("DataOperation", D_METHOD("insert_rows", "at", "rows"), &DataOperation::insert_rows);
	ClassDB::bind_static_method("DataOperation", D_METHOD("remove_rows", "rows"), &DataOperation::remove_rows);
	ClassDB::bind_static_method("DataOperation", D_METHOD("order_rows", "order"), &DataOperation::order_rows);
	ClassDB::bind_static_method("DataOperation", D_METHOD("insert_column", "name", "type", "at"), &DataOperation::insert_column, DEFVAL(-1));
	ClassDB::bind_static_method("DataOperation", D_METHOD("remove_column", "column"), &DataOperation::remove_column);
	ClassDB::bind_static_method("DataOperation", D_METHOD("move_column", "from", "to"), &DataOperation::move_column);
	ClassDB::bind_static_method("DataOperation", D_METHOD("rename_column", "column", "name"), &DataOperation::rename_column);
	ClassDB::bind_static_method("DataOperation", D_METHOD("set_column_type", "column", "type"), &DataOperation::set_column_type);
	ClassDB::bind_static_method("DataOperation", D_METHOD("group", "operations"), &DataOperation::group);

	ClassDB::bind_method(D_METHOD("get_kind"), &DataOperation::get_kind);
	ClassDB::bind_method(D_METHOD("is_applied"), &DataOperation::is_applied);
	ClassDB::bind_method(D_METHOD("is_removal"), &DataOperation::is_removal);
	ClassDB::bind_method(D_METHOD("merge", "next"), &DataOperation::merge);
	ClassDB::bind_method(D_METHOD("get_memory_usage"), &DataOperation::get_memory_usage);

	BIND_ENUM_CONSTANT(KIND_CELLS);
	BIND_ENUM_CONSTANT(KIND_ROWS);
	BIND_ENUM_CONSTANT(KIND_ORDER_ROWS);
	BIND_ENUM_CONSTANT(KIND_INSERT_COLUMN);
	BIND_ENUM_CONSTANT(KIND_REMOVE_COLUMN);
	BIND_ENUM_CONSTANT(KIND_MOVE_COLUMN);
	BIND_ENUM_CONSTANT(KIND_RENAME_COLUMN);
	BIND_ENUM_CONSTANT(KIND_SET_COLUMN_TYPE);
	BIND_ENUM_CONSTANT(KIND_GROUP);
}
