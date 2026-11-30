/**************************************************************************/
/*  sqlite_table_file.h                                                   */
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

#include "editor/data/data_file_table.h"

// A table or view of an SQLite database (kind "sqlite", key: the table name), read into the DataTable (all rows;
// #526). Columns come from the table, typed by affinity (a column with values of other types, and NUMERIC: Variant);
// NULL is an absent cell; the primary key and views are read only. The database is read through an own connection
// that is closed right after, so the file stays unlocked. Edits stay in the table (shown as CELL_STATE_MODIFIED)
// until save_changes() writes them in one transaction, as the difference to the stored rows: the rows keep
// their `origin` (the stored row), new rows have none. Columns are added, renamed and removed with SQL, not here.
class SQLiteTableFile : public DataFileTable {
	GDCLASS(SQLiteTableFile, DataFileTable);

	String path;
	String sql_table;
	bool view = false;
	Vector<String> key_columns;
	LocalVector<String> sql_names; // The SQL name of each stored column.
	Array stored; // The stored rows: Array of [keys..., values...].
	uint64_t read_time = 0; // Modified time of the file when the table last read or wrote it.
	int failed_row = -1; // The row the last save_changes() failed on.
	String failed_message;

	static String _get_path(const Ref<Resource> &p_resource);
	static Ref<SQLiteDatabase> _open(const String &p_path, SQLiteDatabase::OpenMode p_mode);
	// The edits of the table as the difference to the stored rows, in the format of DatabaseEditor::apply_changes().
	void _get_changes(Dictionary &r_updates, PackedInt32Array &r_deleted, Array &r_inserts) const;

protected:
	virtual void _load() override;

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);

	bool has_changes() const;
	// Writes the pending edits in one transaction and reloads. On an error nothing is written, the failing row
	// shows as invalid and `r_message` is SQLite's message. With `p_connection` (in a transaction of the caller, to
	// save several tables at once), it only writes: after its commit, the caller calls discard_changes() to reload.
	Error save_changes(String &r_message, const Ref<SQLiteDatabase> &p_connection = Ref<SQLiteDatabase>());
	// Drops the pending edits and reloads.
	void discard_changes();
	// The rows with their origin: undo restores them (a deleted stored row comes back as it was, not as a new row).
	virtual Variant get_undo_snapshot() override;
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override;

	virtual bool is_outdated() const override;
	virtual bool is_column_read_only(int p_column) const override;
	virtual CellState get_cell_state(int p_row, int p_column) const override;
	virtual String get_cell_message(int p_row, int p_column) const override;

	SQLiteTableFile() { keep_origin = true; }
};
