/**************************************************************************/
/*  file_data_table.h                                                     */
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

#include "core/io/data_layout.h"
#include "core/io/data_result.h"
#include "core/io/data_table_view.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

class EditorDataFormat;
struct FileDataTableJob;

// A table of a data file in the Tables dock (#526, #879): a DataTable the dock edits, read from the text of the file and written
// back as edits of that text. The text is read through the EditorDataFormat of the file (CSV, INI, JSON, YAML, TOML, RON, CFG, XML:
// get_tree_from_text() of the unsaved text) and every changed cell is one edit_text() of it, so the comments and formatting
// outside the edit stay. A CSV or INI cell is text as written (`007` stays `007`) until a DataLayout types its column.
// The table is a copy: the storage of DataTable is its own.
//
// A write-back is one flush(), run after an operation (the edits of the Tables dock) or before the resource is read. `origin`
// follows the rows through inserts and removals, so flush() knows which row of the text each table row was.
//
// A resource with to_data_table() and set_from_data_table() (a localization catalog, Achievements, Statistics, a script
// resource) has no text: the table is the one it returns, and a write-back gives the whole table back to it.
//
// The columns are the table's own: built from the file, typed by the file's values, and by the layout of the file when every
// cell of the column converts (the layout never changes the file's structure). Editor only (an internal class).
class FileDataTable : public RefCounted {
	GDCLASS(FileDataTable, RefCounted);

public:
	enum CellState {
		CELL_STATE_NONE,
		CELL_STATE_INVALID, // An issue of set_issues().
		CELL_STATE_MISSING, // A missing translation.
	};

	// Where a table is in a file: the `key` (path in the tree of the format, `/` between the segments), a `name` for table
	// pickers and the number of rows.
	struct Location {
		String key;
		String name;
		int row_count = 0;
		// A container that is a single node with plain values (DataTableRecords::is_single_record()) is one row, its keys
		// the columns; false: one row per value (`Key`, `value`), "As Record" of the Tree dock (#729).
		bool single_as_row = true;
	};

private:
	HashMap<int64_t, String> issue_messages; // (row << 32) | column -> messages of set_issues().
	HashSet<int64_t> missing_cells; // Gaps (missing translations), not errors.

	Ref<Resource> resource; // The file: a JSON or a TextFile whose text the table reads and writes.
	Location location;
	Ref<DataTable> table;
	Ref<DataLayout> layout; // The types, enums and paths of the columns; null: the types of the file.
	Ref<EditorDataFormat> format;
	Ref<Resource> format_options; // What the ending of the file needs (a tab for `.tsv`); null: the defaults of the format.
	PackedStringArray path; // The container in the tree (XML: the element).
	Variant tree; // The tree of the text of the last load or write.
	bool collecting = false; // _apply() only notes the edits; _apply_collected() makes them at once.
	Vector<Dictionary> collected;
	Variant group_name; // RON: the name a new row takes, also after the last row was removed. Null: no row was a group.
	String pending_text; // The text while a write-back builds its edits.
	String text_notice;
	// The row of the text (at the last load or write-back) that each table row is, -1 for a new row.
	LocalVector<int> origin;
	LocalVector<StringName> noted_names; // The columns at the last load or write-back, see _keep_spelling().
	LocalVector<Variant::Type> noted_types;
	Array baseline; // The records the rows had at the last load or write-back, by origin: only cells that differ are written.
	LocalVector<bool> plain; // Per row of the last load or write: the element was no record.
	// Per key of a Dictionary, kept over reloads: a removed row that undo puts back has a stale origin, its key still says
	// whether its value was plain (`title: Sample` stays a scalar, #729).
	HashMap<String, bool> plain_by_key;
	bool keyed = false; // The container is a Dictionary: its keys are the column `Key`.
	bool single_record = false; // The container is a single node with plain values (DataTableRecords::is_single_record()).
	bool single = false; // ... shown as one row (Location::single_as_row).
	bool xml = false; // The rows are the child elements of an XML element.
	bool ron = false; // Every edit keeps the text around it, rows too. The name of a group is the column `$struct`.
	bool text_cells = false; // CSV and INI: every cell of the text is text, an empty text is an absent cell.
	bool csv = false;
	bool csv_header = false; // The first line of the CSV names the columns.
	// A table resource: the rows and columns as it last took them. A refused write-back shows them again.
	TypedArray<Dictionary> taken_rows;
	Ref<DataLayout> taken_layout;
	bool refused = false;
	HashMap<String, String> plural_rules; // Locale -> plural rule of a text catalog: a removed locale that undo puts back keeps it.
	Array binary_records; // A binary file (BinaryRecordFile): the records, as the table last held them; the layout types the columns.
	mutable HashMap<String, String> ini_names; // The row of an INI table -> the name of its section.
	String ini_group; // An INI table of the sections `[<ini_group>.<row>]`: the container is built from them (#728).
	bool loading = false; // reload() runs: the table changes are no edits.
	bool writing = false; // The table writes to the file: its `changed` is no external change.
	bool dirty = false; // The table was edited: flush() writes it to the file.
	bool hidden = false; // See set_hidden().
	bool stale = false; // The file changed while hidden: the rows are old.
	Error last_error = OK; // The error of the last write-back, see take_last_error().
	String last_error_message;
	Ref<DataTableView> view; // The changes of a paged file, see use_view().
	bool text_view = false; // See is_text_view().
	uint64_t view_time = 0; // The file as the view read it: Save refuses another one.
	uint64_t view_size = 0;
	FileDataTableJob *job = nullptr;
	int64_t misfit_count = 0;
	bool reload_after_commit = false; // The file differs from the table after _commit(): flush() reloads.

	struct ColumnKind {
		String word;
		bool own = false; // The word is one of the format, no type of Variant.
	};
	mutable HashMap<int, ColumnKind> column_kinds; // See get_column_kind(); forgotten when the table changes.
	const ColumnKind &_get_column_kind(int p_column) const;

	// The text of a value of `p_record` that the format shows as one cell, else empty.
	String _get_own_text(const Dictionary &p_record, const Variant &p_value) const;
	void _keep_own_values(Variant &r_data) const;
	void _keep_groups(Variant &r_data, const Array &p_old_rows);
	Error _fail(Error p_error, const String &p_message);
	bool _is_view_file_changed() const;
	void _note_view_file();
	Error _begin_job(bool p_write);
	bool _work_job(uint64_t p_usec);
	void _finish_save();
	void _file_changed();
	void _table_changed();
	void _rows_inserted(int p_row, int p_count);
	void _rows_removed(int p_row, int p_count);
	void _reload_keeping_edits();

	Variant _tree_of(const String &p_text) const;
	String _get_text() const;
	bool _set_text(const String &p_text);
	void _load();
	void _commit();
	void _load_resource();
	void _commit_resource();
	bool _is_waiting_row(const Ref<DataTable> &p_table, int p_row) const;
	Variant _get_row_identity(const Ref<DataTable> &p_table, int p_row) const;
	String _check_binary_records(const Array &p_records) const;
	Error _commit_rows(const Variant &p_data);
	Error _drop_empty_columns();
	Error _commit_single(const Variant &p_data);
	Error _commit_group(const Variant &p_data);
	bool _write_elements(const Array &p_records, const PackedInt32Array &p_origin);
	bool _append_row(const Variant &p_data, const PackedInt32Array &p_origin);
	bool _patch_rows(const Variant &p_data, const PackedInt32Array &p_origin);
	bool _patch_cells(const Variant &p_data, const PackedInt32Array &p_origin);
	bool _patch_record(const PackedStringArray &p_path, const Dictionary &p_before, const Dictionary &p_after);
	bool _apply(const String &p_action, const PackedStringArray &p_virtual_path, const String &p_virtual_key, const Variant &p_value, int p_index = -1);
	bool _apply_edit(const Dictionary &p_edit);
	bool _apply_collected();
	void _note_columns();
	void _keep_spelling(Variant &r_data) const;
	// The layout column of `p_name`: type, hint and required of a table column (null: no such column).
	Ref<DataLayoutColumn> _layout_column(const StringName &p_name) const;
	Ref<DataLayoutColumn> _make_field(const StringName &p_name, Variant::Type p_type) const;
	void _fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows);
	void _name_new_keys();

public:
	static constexpr int MAX_FIND_DEPTH = 8;
	static constexpr const char *GROUP_COLUMN = "$struct"; // RON: the name of the group that a row is.
	static constexpr int64_t MAX_PATCH_WORK = 16 * 1024 * 1024; // Edits times characters of the text, see _patch_rows().
	static constexpr int MAX_COMPARED_ROWS = 100000; // To find the moved ones.

	// The tables of a file (the containers of its tree that are lists of records).
	static Vector<Location> find(const Ref<Resource> &p_resource);
	// A table of `p_location` in the file, typed by `p_layout` (may be null).
	static Ref<FileDataTable> create(const Ref<Resource> &p_resource, const Location &p_location, const Ref<DataLayout> &p_layout = Ref<DataLayout>());
	// The table of a binary file (BinaryRecordFile): `p_records` are its records read with its layout, one column per field. An
	// edit is checked with the layout (the writer's rules) and refused with take_last_error(); Save writes get_binary_records().
	static Ref<FileDataTable> create_binary(const Ref<Resource> &p_file, const Array &p_records);
	const Array &get_binary_records() const { return binary_records; }
	// The layout types the columns from now on; reloads.
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const { return layout; }
	// Rebuilds the columns and rows from the file.
	void reload();
	// A table that nobody shows reads a changed file not at once, but when it is shown again or its next step runs (flush()).
	void set_hidden(bool p_hidden);
	bool is_stale() const { return stale; }
	// Writes the edits of the table to the file.
	void flush();
	// The table of this one becomes a table that something else fills and owns, the page of a DataTableView (#557): no
	// row of it is tracked, flush() has nothing to write.
	void use_table(const Ref<DataTable> &p_table);
	// The table becomes the page of `p_view`, a Parquet, CSV or JSON file (#2227, #919). OK: cells, rows and columns can be changed, and the view
	// keeps the changes of all pages until start_save(). Else the file can only be looked at; get_last_error_message() says why.
	Error use_view(const Ref<DataTableView> &p_view);
	Ref<DataTableView> get_view() const { return view; }
	// A CSV or JSON file in pages: cells and rows change, columns do not.
	bool is_text_view() const { return text_view; }
	// The file of the view was renamed or moved. A running job ends without a result, the changes stay.
	void move_view_file(const String &p_path);
	// Why a page of a Parquet file cannot be read, as the end of a sentence; empty: it can. Reads up to `p_count` records.
	static String get_view_file_error(const String &p_path, int64_t p_first, int p_count);
	// A column of a Parquet file holds whole numbers, floats, yes or no, text or bytes.
	static bool is_view_column_type(Variant::Type p_type);
	Error insert_column(int p_at, const StringName &p_name, Variant::Type p_type);
	Error rename_column(int p_column, const StringName &p_name);
	// `p_to`: the place of the column afterwards.
	Error move_column(int p_column, int p_to);
	Error remove_column(int p_column);
	// Values that do not fit are empty afterwards: start_count() tells how many.
	Error change_column_type(int p_column, Variant::Type p_type);
	// The columns as a value for the undo history: `[[name, id, type], ...]`.
	Array get_column_state() const;
	Error set_column_state(const Array &p_state);
	// Counts the values of the whole file, with the changes, that do not fit `p_type`.
	Error start_count(int p_column, Variant::Type p_type);
	int64_t get_misfit_count() const { return misfit_count; }
	// Writes the file with all changes group by group to `<path>.tmp`, then replaces the file. A failed or cancelled save leaves
	// the file and the changes as they were.
	Error start_save();
	// One of the two runs: work_job() goes on for up to `p_usec` and is true when it ended, get_last_error() says how.
	bool work_job(uint64_t p_usec);
	bool is_job_running() const { return job != nullptr; }
	float get_job_progress() const;
	void cancel_job();
	Ref<DataTable> get_table() const { return table; }
	Ref<Resource> get_resource() const { return resource; }
	// The text of the file as patched by the edits. The Tables dock keeps the text change of each edit, so undo gives the file
	// its exact text back.
	String get_kept_text() const;
	bool set_kept_text(const String &p_text) { return _set_text(p_text); }
	const Location &get_location() const { return location; }
	// The notice of the text edits of this table: an edit could not keep the comments and formatting of the file (#581).
	// Empty when nothing was lost. clear_text_notice() after a save or when the text is back.
	String get_text_notice() const { return text_notice; }
	void clear_text_notice() { text_notice = String(); }
	// The error of the last write-back (a Key that is taken: ERR_ALREADY_EXISTS), then OK again.
	Error get_last_error() const { return last_error; }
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

	// True when the table is a single node with plain values (see Location::single_as_row), in either view.
	bool is_single_record() const { return single_record; }
	// A CSV: the table is the whole text, every cell is text as written.
	bool is_csv() const { return csv; }
	// The table of a resource, not of a text: see EditorDataDocument::is_table_resource().
	bool is_resource_table() const;
	// The columns and rows of a resource table as one number (0 for other files). An undo step runs only on the shape it was made
	// on: the resource can change elsewhere, and the step would then meet another row.
	uint32_t get_shape_hash() const;
	bool is_column_read_only(int p_column) const { return false; }
	// A nested container in a cell is no value of the row: it is a table of its own, opened from the tree.
	bool is_cell_read_only(int p_row, int p_column) const;
	// The data tree path of the container in a cell (a cell with an Array or Dictionary), else empty.
	PackedStringArray get_cell_path(int p_row, int p_column) const;
	// The text of a cell with a value of the format (EditorDataFormat.get_cell_text()); empty: shown as every other. Such a cell is no
	// nested container: it takes what parse_cell_text() reads. Its column has no type, so it can hold all of them.
	String get_cell_text(int p_row, int p_column) const;
	Ref<DataResult> parse_cell_text(const String &p_text) const;
	// The word for the values of a column with such cells, when all have the same; null and nested containers do not count. Else empty.
	String get_column_kind(int p_column) const { return _get_column_kind(p_column).word; }
	// Whether the format reads what is typed or pasted: a cell with such a value, or an empty one in a column with a word of the format.
	bool takes_cell_text(int p_row, int p_column) const;
	CellState get_cell_state(int p_row, int p_column) const;
	String get_cell_message(int p_row, int p_column) const;
	// A cell that does not fit its column, shown as an invalid cell with its message.
	struct CellIssue {
		int row = 0;
		int column = 0;
		String message;
		bool missing = false; // A gap, in the warning color; it needs no message.
	};
	void set_issues(const Vector<CellIssue> &p_issues);

	FileDataTable();
	~FileDataTable();
};
