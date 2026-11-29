/**************************************************************************/
/*  sqlite_data_table.h                                                   */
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

#include "../sqlite_database.h"

#include "editor/data/editor_data_table.h"

// A table or view of an SQLite database (kind "sqlite", key: the table name). Columns come from the table, typed
// by affinity (NUMERIC: Variant); NULL is an absent cell; the primary key and views are read only. Rows are read
// in blocks of BLOCK_ROWS in key order through an own connection that is closed right after, so the file stays
// unlocked. Edits stay pending (shown as CELL_STATE_MODIFIED) until save_changes() writes them in one transaction;
// new rows are added at the end only and follow the stored rows until then. Columns are added, renamed and removed
// with SQL, not here: a column added to the table stays empty and takes no values.
class SQLiteDataTable : public EditorDataTable {
	GDCLASS(SQLiteDataTable, EditorDataTable);

	static constexpr int BLOCK_ROWS = 500;
	static constexpr int MAX_BLOCKS = 8;

	String path;
	String table;
	bool view = false;
	Vector<String> key_columns;
	LocalVector<String> sql_names; // The SQL name of each column.
	LocalVector<int> stored_columns; // Index of each column in a stored row after the keys; -1: not in the table.
	int stored_rows = 0;
	uint64_t read_time = 0; // Modified time of the file when the table last read or wrote it.

	mutable HashMap<int, Array> blocks; // Block index -> rows: Array of [keys..., values...].
	mutable LocalVector<int> block_order;

	// Pending edits in the format of DatabaseEditor::apply_changes().
	Dictionary updates; // Key Array -> Dictionary of SQL column name -> value.
	LocalVector<int> deleted; // Stored row offsets, ascending.
	Array inserts; // Dictionary of SQL column name -> value per new row.
	Variant failed_row; // Key Array or insert index of the row the last save_changes() failed on.
	String failed_message;

	static String _get_path(const Ref<Resource> &p_resource);
	static Ref<SQLiteDatabase> _open(const String &p_path, SQLiteDatabase::OpenMode p_mode);
	// The stored row offset of a visible row, -1 for a new row.
	int _get_offset(int p_row) const;
	Array _get_stored_row(int p_offset) const;
	Array _get_key(int p_offset) const;
	bool _get_value(int p_row, int p_column, Variant &r_value) const;
	void _set_value(int p_row, int p_column, const Variant &p_value);
	void _clear_changes();
	LocalVector<int> _get_visible_rows() const;

protected:
	virtual void _load() override;
	virtual int _get_source_row_count() const override { return stored_rows - (int)deleted.size() + inserts.size(); }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override { _set_value(p_row, p_column, p_value); }
	virtual void _erase_cell(int p_row, int p_column) override { _set_value(p_row, p_column, Variant()); }
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override { return true; } // SQLite has dynamic types.
	virtual PackedInt32Array _get_sorted_rows(int p_column, SortOrder p_order) const override;

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);

	bool has_changes() const { return !updates.is_empty() || !deleted.is_empty() || !inserts.is_empty(); }
	// Writes the pending edits in one transaction and reloads. On an error nothing is written, the failing row
	// shows as invalid and `r_message` is SQLite's message. With `p_connection` (in a transaction of the caller, to
	// save several tables at once), it only writes: after its commit, the caller calls discard_changes() to reload.
	Error save_changes(String &r_message, const Ref<SQLiteDatabase> &p_connection = Ref<SQLiteDatabase>());
	// Drops the pending edits and reloads.
	void discard_changes();
	// The pending edits: undo restores them (a deleted stored row comes back as it was, not as a new row).
	virtual Variant get_undo_snapshot() const override;
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override;

	virtual bool is_outdated() const override;
	virtual bool find_rows(const String &p_text, int p_column, PackedInt32Array &r_rows) const override;
	virtual bool is_column_read_only(int p_column) const override;
	virtual CellState get_cell_state(int p_row, int p_column) const override;
	virtual String get_cell_message(int p_row, int p_column) const override;
};
