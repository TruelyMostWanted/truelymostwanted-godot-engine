/**************************************************************************/
/*  data_operation.h                                                      */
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

#include "core/io/data_table.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

// One edit of a DataTable that can be applied, reverted and applied again (undo and redo): cells, rows or columns.
// It stores only what it changes, never a copy of the table: the first apply fills the part that reverts it (old
// values, removed rows, a removed or retyped column). Operations are valid in strict history order only (LIFO):
// revert_operation() refuses an operation whose table changed shape since it was applied.
class DataOperation : public RefCounted {
	GDCLASS(DataOperation, RefCounted);

public:
	enum Kind {
		KIND_CELLS,
		KIND_ROWS,
		KIND_ORDER_ROWS,
		KIND_INSERT_COLUMN,
		KIND_REMOVE_COLUMN,
		KIND_MOVE_COLUMN,
		KIND_RENAME_COLUMN,
		KIND_SET_COLUMN_TYPE,
		KIND_GROUP,
	};

private:
	Kind kind = KIND_CELLS;
	bool applied = false;
	// The row and column count after the last apply: revert() checks them (LIFO).
	int applied_rows = 0;
	int applied_columns = 0;

	// KIND_CELLS.
	LocalVector<int32_t> rows;
	LocalVector<int32_t> columns;
	// The new value of each cell, then, after the first apply, its old value: [0, n) new, [n, 2n) old.
	// One list instead of two keeps a cell edit 16 B smaller.
	LocalVector<Variant> values;
	// Beside each of `values`: 1 for an absent cell. A null that is a value of its own has 0.
	LocalVector<uint8_t> absent;

	// The state of the row, column and group kinds, allocated by their constructors: a cell edit stays small.
	struct Extra {
		// KIND_ROWS: `rows` ascending, the table rows inserted or removed; `payload` holds their cells (one row each,
		// in the order of `rows`). `records` are the rows of insert_rows() until the first apply builds the payload.
		bool removal = false;
		Ref<DataTable> payload;
		TypedArray<Dictionary> records;

		// Column kinds: `column` (insert: at, move: from), `target` (move: to), `name`, `type`; `kept` the removed or
		// retyped column (its storage moved out, packed arrays shared), `old_name`, `kept_key` (the removed key column).
		int column = 0;
		int target = 0;
		StringName name;
		StringName old_name;
		Variant::Type type = Variant::NIL;
		DataTable::Column *kept = nullptr;
		bool kept_key = false;

		// KIND_GROUP.
		LocalVector<Ref<DataOperation>> operations;
	};
	Extra *extra = nullptr;
	Extra &_extra() {
		if (!extra) {
			extra = memnew(Extra);
		}
		return *extra;
	}

	// KIND_ORDER_ROWS: `rows` is the new order (new row i = old row rows[i]).

	void _apply_cells(DataTable *p_table, bool p_revert);
	void _insert_payload(DataTable *p_table);
	void _remove_into_payload(DataTable *p_table);
	void _build_payload(DataTable *p_table);
	static void _order(DataTable *p_table, const LocalVector<int32_t> &p_order);
	void _take_column(DataTable *p_table, int p_column);
	void _put_column(DataTable *p_table, int p_column);
	static int64_t _column_bytes(const DataTable::Column &p_column);
	Error _apply(DataTable *p_table);
	Error _revert(DataTable *p_table);

protected:
	static void _bind_methods();

public:
	// A value of null erases the cell (absent). The three arrays have one entry per cell.
	static Ref<DataOperation> set_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	// The same, but `p_absent` (one byte per cell) says which cells are erased: null is a value like any other (C++).
	static Ref<DataOperation> write_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const PackedByteArray &p_absent);
	static Ref<DataOperation> insert_rows(int p_at, const TypedArray<Dictionary> &p_rows);
	static Ref<DataOperation> remove_rows(const PackedInt32Array &p_rows);
	// `p_order[i]` is the current row that becomes row i (a permutation of all rows).
	static Ref<DataOperation> order_rows(const PackedInt32Array &p_order);
	static Ref<DataOperation> insert_column(const StringName &p_name, Variant::Type p_type, int p_at = -1);
	static Ref<DataOperation> remove_column(int p_column);
	static Ref<DataOperation> move_column(int p_from, int p_to);
	static Ref<DataOperation> rename_column(int p_column, const StringName &p_name);
	static Ref<DataOperation> set_column_type(int p_column, Variant::Type p_type);
	// Applied in order, reverted backwards: one undo step.
	static Ref<DataOperation> group(const TypedArray<DataOperation> &p_operations);

	Kind get_kind() const { return kind; }
	bool is_applied() const { return applied; }
	bool is_removal() const { return extra && extra->removal; }
	// The table rows of KIND_CELLS and KIND_ROWS (C++).
	const LocalVector<int32_t> &get_rows() const { return rows; }
	// A one-cell KIND_CELLS of the same cell: keeps its first old value, takes the new value of `p_next`.
	bool merge(const Ref<DataOperation> &p_next);
	bool can_merge(const Ref<DataOperation> &p_next) const;
	// Bytes this operation keeps (values, removed rows and columns), for the undo cap of the editor.
	int64_t get_memory_usage() const;
	// The bytes the operation keeps once applied to `p_table` as it is now (removed rows, a removed or retyped column):
	// the editor asks before an edit that keeps more than filesystem/data_tables/undo_confirm_mb (C++).
	int64_t estimate_kept_bytes(const DataTable *p_table) const;

	// OK if apply() would accept the operation on `p_table` now; else the error and, in `r_message`, the reason. Prints
	// nothing: the editor checks a user's edit first and shows the reason (C++).
	Error check(const DataTable *p_table, String *r_message = nullptr) const;
	// DataTable.apply_operation() and revert_operation() (they check that no load runs).
	Error apply(DataTable *p_table);
	Error revert(DataTable *p_table);

	~DataOperation();
};

VARIANT_ENUM_CAST(DataOperation::Kind);
