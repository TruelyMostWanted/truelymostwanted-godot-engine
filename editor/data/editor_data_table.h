/**************************************************************************/
/*  editor_data_table.h                                                   */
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
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// A table of a data file in the editor (#480): the subclasses read and write the file's own data through the
// storage virtuals of DataTable, so nothing is copied and every edit lands in the format resource right away
// (written to disk on Save). Each source rebuilds itself after its resource emits `changed`. Edits of one
// operation (a cell, a sort, a row) are committed to the resource once, when the table emits `changed`.
//
// The columns are the table's own schema, built from the file. A source never takes a user schema as its own,
// so the file's structure never changes: set_hint_schema() copies type, hint and required of matching fields.
// Editor only, not bound (registered as an internal class for its signals).
class EditorDataTable : public DataTable {
	GDCLASS(EditorDataTable, DataTable);

public:
	enum CellState {
		CELL_STATE_NONE,
		CELL_STATE_INVALID, // An issue of set_issues(), or a value that does not convert to the column type.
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
	};

	typedef void (*FindFunc)(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	typedef Ref<EditorDataTable> (*CreateFunc)();

	// Larger files open as text only on double-click (#420).
	static constexpr int64_t AUTO_OPEN_SIZE = 4 * 1024 * 1024;

private:
	struct Factory {
		const char *kind = nullptr;
		FindFunc find = nullptr; // Null: created by kind only (CSVReader).
		CreateFunc create = nullptr;
	};
	static inline LocalVector<Factory> factories;
	static void _register_builtin_sources();

	HashMap<int64_t, String> issue_messages; // (row << 32) | column -> messages of set_issues().
	HashSet<int64_t> missing_cells; // Keys of `issue_messages` that are gaps (missing translations), not errors.

	void _resource_changed();
	void _flush();

protected:
	Ref<Resource> resource;
	Location location;
	Ref<DataTableSchema> hint_schema;
	bool loading = false; // reload() runs: the storage virtuals must not touch the data.
	bool writing = false; // The table writes to the resource: its `changed` is no external change.
	bool dirty = false; // The storage virtuals changed the data: _commit() runs when the table emits `changed`.

	// The data of a JSON or TextDataFormat resource.
	static Variant _get_resource_data(const Ref<Resource> &p_resource);

	// Reads the resource and calls _set_columns(). get_row_count() is 0 until it returns.
	virtual void _load() {}
	// Writes the edits marked `dirty` to the resource.
	virtual void _commit() {}
	// The number of rows of the source (_get_row_count() is 0 while loading).
	virtual int _get_source_row_count() const { return 0; }
	virtual int _get_row_count() const override final { return loading ? 0 : _get_source_row_count(); }

	// A field for a column of the file, with type, hint and required of the matching field of the hint schema.
	Ref<DataTableColumn> _make_field(const StringName &p_name, Variant::Type p_type) const;
	// Makes `p_fields` the columns (during _load()).
	void _set_columns(const TypedArray<DataTableColumn> &p_fields);
	// JSON.set_data() or TextDataFormat.set_data() with the (edited) data of the file.
	void _commit_data(const Variant &p_data);
	// The text of a JSON or TextDataFormat resource, and the resource parsed from such a text (then reloaded).
	String _get_text() const;
	bool _set_text(const String &p_text);

public:
	// The tables of a resource, of every registered source.
	static Vector<Location> find_tables(const Ref<Resource> &p_resource);
	// A table of the source `p_location.kind`, set up with the resource. Null for an unknown kind.
	static Ref<EditorDataTable> create_for(const Ref<Resource> &p_resource, const Location &p_location);
	// For modules (SQLite); the editor's sources are built in. `p_kind` must be a static string.
	static void register_source(const char *p_kind, FindFunc p_find, CreateFunc p_create);
	// Opened with the file on double-click (#420): catalogs, CSVs, records with a shared key, at least two XML
	// elements of one tag; not INI, path CSVs (the Data Tree) or databases, not above AUTO_OPEN_SIZE (catalogs at any size).
	static bool can_open_automatically(const Ref<Resource> &p_resource);

	void setup(const Ref<Resource> &p_resource, const Location &p_location);
	// Rebuilds the columns and rows from the resource.
	void reload();
	Ref<Resource> get_resource() const { return resource; }
	const Location &get_location() const { return location; }
	// True when the file changed on disk since the source read it (catalogs, SQLite); the dock then reloads.
	virtual bool is_outdated() const { return false; }

	// Type, hint and required of the columns whose names match a field; reloads.
	void set_hint_schema(const Ref<DataTableSchema> &p_schema);
	Ref<DataTableSchema> get_hint_schema() const { return hint_schema; }

	virtual bool is_column_read_only(int p_column) const { return false; }
	// By default is_column_read_only(); a source can lock single cells (a catalog row without a key).
	virtual bool is_cell_read_only(int p_row, int p_column) const { return is_column_read_only(p_column); }
	// The search of EditorDataTableGrid: the rows (ascending) with a cell of `p_column` (-1: any column) that contains
	// `p_text`, case-insensitive. False when the source has no own search: the grid then reads the cells. SQLite
	// answers with a LIKE query instead of reading every row.
	virtual bool find_rows(const String &p_text, int p_column, PackedInt32Array &r_rows) const { return false; }
	virtual CellState get_cell_state(int p_row, int p_column) const;
	virtual String get_cell_message(int p_row, int p_column) const;
	// The issues of a validation of the file, shown as invalid cells (by row and column, or by field name).
	// With `p_empty_as_missing`, empty required cells are missing translations (CELL_STATE_MISSING) instead.
	void set_issues(const Ref<DataTableValidation> &p_issues, bool p_empty_as_missing = false);

	// Text sources (records, INI, XML) return the file text and restore it, SQLite its pending edits; the
	// others return null and are undone with inverse operations.
	virtual Variant get_undo_snapshot() const { return Variant(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) { return false; }
};
