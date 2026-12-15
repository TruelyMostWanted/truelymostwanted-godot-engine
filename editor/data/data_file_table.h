/**************************************************************************/
/*  data_file_table.h                                                     */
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
#include "core/io/data_table_validation.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// A data file in the editor (#526): the dock-side owner of a plain DataTable. A source reads the table of a
// resource (a CSV, the records of a JSON, an INI section list, a database table) into the DataTable, and writes it
// back into the resource when the table was edited, so the resource always holds the edits (written to disk on Save).
// The table is a copy: the storage of DataTable is its own, no source overrides it.
//
// A write-back is one flush(), run after an operation (DataTableActions) or before the resource is read. `origin`
// follows the rows through inserts and removals, so a source knows which row of the resource each table row was.
//
// The columns are the table's own schema, built from the file. A source never takes a user schema as its own, so
// the file's structure never changes: set_hint_schema() copies type, hint and required of matching fields.
// Editor only (an internal class).
class DataFileTable : public RefCounted {
	GDCLASS(DataFileTable, RefCounted);

public:
	enum CellState {
		CELL_STATE_NONE,
		CELL_STATE_INVALID, // An issue of set_issues().
		CELL_STATE_MISSING, // A missing translation.
		CELL_STATE_MODIFIED, // A pending edit that is written on Save (SQLite).
	};

	// Where a table is in a resource: the source `kind`, the `key` the source finds it by (a top-level key, an
	// XML tag, an INI list, a database table), a `name` for table pickers and the number of rows.
	struct Location {
		StringName kind;
		Variant key;
		String name;
		int row_count = 0;
		// A document container that is a single node with plain values (DataTableRecords::is_single_record()) is one row,
		// its keys the columns; false: one row per value (`Key`, `value`), "As Record" of the Tree dock (#729).
		bool single_as_row = true;
	};

	typedef void (*FindFunc)(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	typedef Ref<DataFileTable> (*CreateFunc)();

	// The Project Setting with the largest file the docks read, in MiB (#823 decision of 2026-12-15); at least 1.
	static constexpr const char *SETTING_MAX_FILE_SIZE = "data_files/docks/max_file_size_mb";
	static constexpr int DEFAULT_MAX_FILE_SIZE_MB = 4;

private:
	struct Factory {
		const char *kind = nullptr;
		FindFunc find = nullptr; // Null: created by kind only.
		CreateFunc create = nullptr;
	};
	static inline LocalVector<Factory> factories;
	static void _register_builtin_sources();

	HashMap<int64_t, String> issue_messages; // (row << 32) | column -> messages of set_issues().
	HashSet<int64_t> missing_cells; // Keys of `issue_messages` that are gaps (missing translations), not errors.

	void _resource_changed();
	void _reload_keeping_edits();
	void _table_changed();
	void _rows_inserted(int p_row, int p_count);
	void _rows_removed(int p_row, int p_count);

protected:
	Ref<Resource> resource;
	Location location;
	Ref<DataTable> table;
	Ref<DataTableSchema> hint_schema;
	// The row of the resource (at the last load or write-back) that each table row is, -1 for a new row.
	LocalVector<int> origin;
	bool loading = false; // reload() runs: the table changes are no edits.
	bool writing = false; // The source writes to the resource: its `changed` is no external change.
	bool dirty = false; // The table was edited: flush() writes it to the resource.
	bool keep_origin = false; // flush() keeps origin: the rows stay related to the source rows (SQLite).
	Error last_error = OK; // The error of the last write-back, see take_last_error().
	String last_error_message; // The errors the resource printed when it refused the last write-back.
	bool reload_after_commit = false; // The resource differs from the table after _commit(): flush() reloads.

	// Reads the resource into `table` (with _fill()).
	virtual void _load() {}
	// Writes the table to the resource. Rows keep their `origin` until it returns.
	virtual void _commit() {}

	// A field for a column of the file, with hint and required of the matching field of the hint schema.
	Ref<DataTableColumn> _make_field(const StringName &p_name, Variant::Type p_type) const;
	// Replaces the columns and rows of the table: `p_rows` are records by column name, absent cells are missing keys. A
	// column takes the type of the hint schema when all its cells convert, else its file type from `p_types`. With
	// `p_text_cells`, an empty text is an absent cell in a column that is not text.
	void _fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows, bool p_text_cells = false);
	// New rows without a Key in the first column get one ("new_key", "new_key_2"), so a row can be added before its Key is typed.
	void _name_new_keys();
	// JSON.set_data() or TextDataFile.set_data() with the (edited) data of the file.
	void _commit_data(const Variant &p_data);
	// The text of a JSON or TextDataFile resource, and the resource parsed from such a text (then reloaded).
	String _get_text() const;
	bool _set_text(const String &p_text);

public:
	// The tables of a resource, of every registered source.
	static Vector<Location> find_tables(const Ref<Resource> &p_resource);
	// A table of the source `p_location.kind`, set up with the resource. Null for an unknown kind.
	static Ref<DataFileTable> create_for(const Ref<Resource> &p_resource, const Location &p_location);
	// For modules (SQLite); the editor's sources are built in. `p_kind` must be a static string.
	static void register_source(const char *p_kind, FindFunc p_find, CreateFunc p_create);
	// Opened with the file on double-click (#420): resources with to_data_table() and set_from_data_table() (not
	// subtitles, they have their own dock; at any size), CSVs, records with a shared key, at least two XML elements of
	// one tag; not INI, path CSVs (the Tree dock) or databases, not above get_max_file_size().
	static bool can_open_automatically(const Ref<Resource> &p_resource);
	// A text data file above get_max_file_size() (its kept text or its file on disk): the docks show a notice instead of
	// reading it into a table or a tree, which would block the editor (#873).
	static bool is_too_large(const Ref<Resource> &p_resource);
	// The largest file the docks read, in bytes: the Project Setting SETTING_MAX_FILE_SIZE (larger files open as text
	// only, #420).
	static int64_t get_max_file_size();

	void setup(const Ref<Resource> &p_resource, const Location &p_location);
	// Rebuilds the columns and rows from the resource.
	void reload();
	// Writes the edits of the table to the resource.
	void flush();
	// The table of this one becomes a table that something else fills and owns, the page of a DataTableView (#557): no
	// row of it is tracked, flush() has nothing to write.
	void use_table(const Ref<DataTable> &p_table);
	Ref<DataTable> get_table() const { return table; }
	Ref<Resource> get_resource() const { return resource; }
	// The text a JSON or text format resource keeps (its parsed text, as patched by the edits), empty otherwise.
	// DataTableActions keeps the text change of each edit, so undo gives the file its exact text back.
	String get_kept_text() const;
	bool set_kept_text(const String &p_text) { return _set_text(p_text); }
	const Location &get_location() const { return location; }
	// True when the file changed on disk since the source read it (SQLite); the dock then reloads.
	virtual bool is_outdated() const { return false; }
	// True while edits wait for a Save of their own (SQLite); the other sources write to the resource at once.
	virtual bool has_pending_changes() const { return false; }
	// The notice of the text edits of this source: an edit could not keep the comments and formatting of the file
	// (#581). Empty when nothing was lost. clear_text_notice() after a save or when the text is back.
	virtual String get_text_notice() const { return String(); }
	virtual void clear_text_notice() {}
	// The error of the last write-back (a Key that is taken: ERR_ALREADY_EXISTS), then OK again.
	Error get_last_error() const { return last_error; }
	// Why a resource refused the last write-back (the errors it printed, one per line); empty for the other sources.
	String get_last_error_message() const { return last_error_message; }
	Error take_last_error() {
		const Error err = last_error;
		last_error = OK;
		last_error_message = String();
		return err;
	}

	int get_row_count() const { return table->get_row_count(); }
	int get_column_count() const { return table->get_column_count(); }
	StringName get_column_name(int p_column) const { return table->get_column_name(p_column); }
	Variant::Type get_column_type(int p_column) const { return table->get_column_type(p_column); }
	int find_column(const StringName &p_name) const { return table->find_column(p_name); }
	bool has_cell(int p_row, int p_column) const { return table->has_cell(p_row, p_column); }
	Variant get_cell(int p_row, int p_column) const { return table->get_cell(p_row, p_column); }

	// Type, hint and required of the columns whose names match a field; reloads.
	void set_hint_schema(const Ref<DataTableSchema> &p_schema);
	Ref<DataTableSchema> get_hint_schema() const { return hint_schema; }
	// A new schema with one column (name and type) per column of the table and the path of the file as its file
	// pattern, so the schema is found for the file once it is listed in `filesystem/data_tables/schema_files`.
	Ref<DataTableSchema> create_schema(const String &p_file_path) const;

	// True when the table is a single node with plain values (see Location::single_as_row), in either view.
	virtual bool is_single_record() const { return false; }
	virtual bool is_column_read_only(int p_column) const { return false; }
	// By default is_column_read_only(); a source can lock single cells.
	virtual bool is_cell_read_only(int p_row, int p_column) const { return is_column_read_only(p_column); }
	// The data tree path of the container in a cell (a "document" cell with an Array or Dictionary), else empty. The
	// cell is read-only: a nested container is edited as a table of its own.
	virtual PackedStringArray get_cell_path(int p_row, int p_column) const { return PackedStringArray(); }
	virtual CellState get_cell_state(int p_row, int p_column) const;
	virtual String get_cell_message(int p_row, int p_column) const;
	// The issues of a validation of the file, shown as invalid cells (by row and column, or by field name).
	// With `p_empty_as_missing`, empty required cells are missing translations (CELL_STATE_MISSING) instead.
	void set_issues(const Ref<DataTableValidation> &p_issues, bool p_empty_as_missing = false);

	// The row of the resource a table row was (-1: a new row). Undo of a row removal gives the rows their origin back
	// (SQLite: a stored row comes back as stored, no INSERT); sources without keep_origin ignore it.
	int get_row_origin(int p_row) const { return p_row >= 0 && p_row < (int)origin.size() ? origin[p_row] : -1; }
	void set_row_origin(int p_row, int p_origin) {
		if (keep_origin && p_row >= 0 && p_row < (int)origin.size()) {
			origin[p_row] = p_origin;
		}
	}

	// Snapshots for whole-file actions only (DataTableActions::run(): a container edit of the Tree dock, SQLite
	// Revert Edits); cell, row and column edits are DataOperations. Documents return the file text and restore it,
	// SQLite its pending edits, the others null. Both flush first.
	virtual Variant get_undo_snapshot() { return Variant(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) { return false; }

	DataFileTable();
};
