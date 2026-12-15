/**************************************************************************/
/*  sqlite_database_dock_rows.h                                           */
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

#include "../sqlite_column.h"
#include "../sqlite_database.h"

#include "core/io/data_table.h"
#include "core/templates/local_vector.h"

// The rows of one table or view of the SQLite Database dock (#877), with their pending changes. All rows are read
// into a DataTable (NULL is an absent cell); edits stay in the table, marked as pending, until save() writes them in
// the transaction of the caller, as the difference to the stored rows. Every edit is one step of the undo history; a
// step is a cell, a row inserted or a row removed, so the history does not copy the table. The database is read and
// written through connections of their own that are closed right after.
class SQLiteDatabaseDockRows : public RefCounted {
	GDCLASS(SQLiteDatabaseDockRows, RefCounted);

	struct Step {
		enum Kind {
			KIND_CELL,
			KIND_INSERT,
			KIND_REMOVE,
		};
		Kind kind = KIND_CELL;
		int row = 0;
		int column = 0;
		Variant old_value;
		bool old_present = false;
		Variant new_value;
		bool new_present = false;
		Dictionary values; // Of an inserted or removed row.
		int origin = -1; // Of a removed row.
	};
	typedef Vector<Step> Action;

	String path;
	String sql_table;
	bool view = false;
	bool loaded = false;
	uint64_t change_mark = 0; // get_change_mark() of the file before the rows were read.
	Vector<String> key_columns; // The primary key, or the rowid name.
	LocalVector<String> sql_names; // The SQL name of each column of `table`.
	LocalVector<bool> read_only_columns;
	LocalVector<SQLiteColumn::Affinity> affinities; // The declared type of each column (#877: a value must fit it).
	String refused_message;
	Array stored; // The stored rows: Array of [keys..., values...].
	LocalVector<int> origin; // The stored row of each table row, -1 for a new row.
	Ref<DataTable> table;
	Vector<Action> undo_stack;
	Vector<Action> redo_stack;
	bool applying = false; // Undo, redo or a load runs: the table signals are no edits.
	int failed_row = -1;
	String failed_message;
	mutable int pending_count = -1;
	Callable changed_callback;

	void _rows_inserted(int p_row, int p_count);
	void _rows_removed(int p_row, int p_count);
	void _changed();
	void _write_cell(int p_row, int p_column, const Variant &p_value, bool p_present);
	void _apply_step(const Step &p_step, bool p_forward);
	void _do_action(const Action &p_action);
	bool _is_changed_cell(int p_row, int p_column) const;
	bool _is_changed_row(int p_row) const;

protected:
	static void _bind_methods();

public:
	static constexpr int MAX_UNDO_ACTIONS = 200;

	// The primary key columns of a table in key order, else the rowid name (empty when all three names are columns).
	static Vector<String> get_key_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table);
	static Ref<SQLiteDatabase> open_connection(const String &p_path, SQLiteDatabase::OpenMode p_mode);
	// Why the file cannot be read (not a database, locked) and why it cannot be written (write-protected, another
	// program writes to it); empty when it can. A missing file has neither: the dock lists nothing (#877 O8 to O10).
	struct Access {
		String read_error;
		String write_error;
	};
	static Access check_access(const String &p_path);

	// Reads the rows. Without the file or the table: ERR_CANT_OPEN, an empty table.
	Error load(const String &p_path, const String &p_table);
	void reload() { load(path, sql_table); }
	// A number that changes with each write to the database, also one of another program: the times and sizes of the file and its
	// `-wal`, and the change counter in the header of the file (two writes in one second have the same time). 0: no file.
	static uint64_t get_change_mark(const String &p_path);
	// True when the file was written after the rows were read and no edit is pending: reload() loses nothing.
	bool is_stale() const { return loaded && !has_pending() && change_mark != get_change_mark(path); }
	void set_changed_callback(const Callable &p_callback) { changed_callback = p_callback; }

	Ref<DataTable> get_table() const { return table; }
	String get_path() const { return path; }
	String get_table_name() const { return sql_table; }
	bool is_view() const { return view; }
	bool is_loaded() const { return loaded; }
	// A key column of a stored row, a view and a BLOB column cannot be edited; a new row can set its keys.
	bool is_cell_editable(int p_row, int p_column) const;
	bool is_column_editable(int p_column) const;
	bool is_key_column(int p_column) const;

	// Empty when p_value fits the declared type of the column, with the value to store in r_value (`42` into a TEXT
	// column is the text "42"); else why not (`abc` into an INTEGER column). NULL always fits.
	String convert_value(int p_column, const Variant &p_value, Variant &r_value) const;
	// Why the last set_cell() or set_cells() refused a value; empty when it took every value.
	String get_refused_message() const { return refused_message; }

	// Each is one step of the history; false when nothing changed or the value was refused (convert_value()).
	bool set_cell(int p_row, int p_column, const Variant &p_value, bool p_present = true);
	bool set_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	// Inserts an empty row at p_at; the cells take the column defaults when saved.
	int add_row(int p_at);
	void duplicate_rows(const PackedInt32Array &p_rows);
	void remove_rows(const PackedInt32Array &p_rows);
	void set_null(const PackedInt32Array &p_rows, int p_column);

	bool can_undo() const { return !undo_stack.is_empty(); }
	bool can_redo() const { return !redo_stack.is_empty(); }
	bool undo();
	bool redo();

	// Rows changed, inserted or removed since the last load or save.
	int get_pending_count() const;
	bool has_pending() const { return get_pending_count() > 0; }
	bool is_cell_pending(int p_row, int p_column) const;
	int get_failed_row() const { return failed_row; }
	String get_failed_message() const { return failed_message; }
	// True when the file changed since the rows were read: no edit is lost, the dock offers to reload.
	// Writes the pending changes with an open connection that is in a transaction of the caller (several tables are saved
	// together); the caller commits and then calls reload(). On an error r_message is SQLite's message.
	Error write(const Ref<SQLiteDatabase> &p_connection, String &r_message);
	// Drops the pending changes and the history, and reads the rows again.
	void discard();

	SQLiteDatabaseDockRows() {}
};
