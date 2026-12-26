/**************************************************************************/
/*  data_table_view.h                                                     */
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
#include "core/io/data_table_reader.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"

class DataTableView;

// A column of a table whose columns were changed (#2227). `id` stays when the column moves or gets another name.
struct ChangedColumn {
	StringName name;
	int32_t id = 0; // Its number in the file; a new column counts on from there.
	uint8_t value_type = 0; // A Variant::Type.
};

// The edits of a DataTableView that are not saved yet (#557): cells by row id, removed row ids and inserted rows. Row ids
// are the rows of the file (0..N-1) and, for inserted rows, N, N+1, ... Internal, not bound.
struct DataTableChanges {
	struct Cell {
		Variant value;
		bool present = true; // False: the cell is erased (absent).
	};
	struct Inserted {
		int32_t id = 0;
		int32_t before = -1; // The row id the row is inserted before, -1: at the end of the file.
	};
	HashMap<int32_t, HashMap<int, Cell>> cells; // Row id -> column id -> cell; the cells of inserted rows are here too.
	HashSet<int32_t> removed;
	LocalVector<Inserted> inserted; // In creation order.
	LocalVector<ChangedColumn> columns; // All columns in their new order; empty: those of the file, the id is the index.

	bool is_empty() const { return cells.is_empty() && removed.is_empty() && inserted.is_empty() && columns.is_empty(); }
	void clear() {
		cells.clear();
		removed.clear();
		inserted.clear();
		columns.clear();
	}
	int get_column_id(int p_column) const { return columns.is_empty() ? p_column : columns[p_column].id; }
};

// How the row ids of one generation of a DataTableView map to the next after a save: the removed rows and the inserted
// rows of the save, O(changes) in size (#557).
struct DataTableRowRemap {
	int32_t source_rows = 0; // The rows of the file before the save: ids from here on are inserted rows.
	LocalVector<int32_t> removed; // Sorted source row ids that were removed.
	LocalVector<int32_t> successors; // Sorted: for each inserted row that was kept, the source row it comes before (source_rows: the end).
	HashMap<int32_t, int32_t> inserted; // Inserted row id -> its row in the saved file (removed ones have none).

	// The row id after the save, -1 if the row was removed.
	int32_t translate(int32_t p_id) const;
};

// The scan of a file on a worker thread (or in slices of a frame without threads): the indexing pass (counts the rows) and
// the pass for a sort and a filter. The scan reads into private buffers and touches no Object but its own reader; one
// deferred call hands the result to the view. While it runs, the view reads only the atomic values (`rows_done`). Internal.
class DataTableViewScan : public RefCounted {
	GDSOFTCLASS(DataTableViewScan, RefCounted);
	friend class DataTableView;

public:
	enum Kind {
		KIND_INDEX,
		KIND_VIEW,
	};
	static constexpr int CHUNK_ROWS = 4096;
	static constexpr uint64_t FRAME_BUDGET_USEC = 4000;

private:
	Kind kind = KIND_INDEX;
	ObjectID view_id;
	Ref<DataTableViewScan> self_ref; // Set while a worker task runs.
	int64_t task_id = -1; // The WorkerThreadPool task, -1: none.
	bool threaded = false;

	// The input (copied: the view may change while the scan runs).
	String path;
	Ref<DataLayout> layout;
	Ref<DataTableReader> reader; // Opened by the scan; the view takes over the one of a finished index pass.
	int column_count = 0;
	int sort_column = -1;
	bool descending = false;
	Variant::Type sort_type = Variant::NIL;
	String filter_text;
	int filter_column = -1;
	bool filter_case_sensitive = false;
	DataTableChanges changes;
	int32_t source_rows = 0; // View pass: the rows of the file.
	int64_t file_size = 0;

	// The state.
	SafeFlag cancelled;
	SafeFlag finished;
	SafeNumeric<int64_t> bytes_read;
	SafeNumeric<int64_t> rows_done;
	int64_t rows_total = -1;
	DataTableChunk chunk;
	bool opened = false;
	bool second_pass = false; // Refining a text sort: reading the next bytes of the rows whose sort keys tie.
	Error error = OK;
	String error_message;
	int64_t rows = 0;
	// A text sort sorts by the first 8 bytes of the text; runs of rows that tie on them are refined in passes over the file:
	// each pass reads the next `slice_step` bytes of the rows of the runs (a slice, zero padded), sorts the runs by it and
	// leaves the runs that still tie. The slices of a pass take about `refine_budget` bytes, never the whole texts.
	int64_t refine_budget = 0;
	uint64_t prefix_offset = 0; // The bytes of the text the sorted order is correct for.
	uint32_t slice_step = 8;
	LocalVector<int32_t> wanted_ids; // The rows of the runs, ascending (rows of the file and inserted rows).
	uint32_t wanted_next = 0;
	uint32_t wanted_file_count = 0; // The wanted_ids that are rows of the file (the first ones).
	LocalVector<uint8_t> slices; // slice_step bytes per wanted id.
	LocalVector<uint8_t> slice_more; // The text goes on after the slice.

	// The result: the row ids in view order.
	LocalVector<int32_t> ids;
	LocalVector<uint8_t> present;
	LocalVector<int64_t> int_keys;
	LocalVector<double> float_keys;
	LocalVector<uint64_t> text_keys;
	LocalVector<uint8_t> text_long; // The text has more than 8 bytes.
	LocalVector<Variant> variant_keys;
	LocalVector<int32_t> order; // Positions in `ids`, sorted.
	LocalVector<int32_t> result;
	LocalVector<StringName> table_names; // The columns of the view's table, by their name in the file (empty: a new column).
	LocalVector<int> column_map; // Table column -> reader column (-1: none), rebuilt when the reader gets columns.
	uint32_t mapped_columns = 0;
	LocalVector<Vector2i> runs; // Sorted positions [first, last] whose text keys tie.

	int _reader_column(int p_column);
	bool _cell(int32_t p_id, int p_column, int p_row, Variant &r_value);
	bool _matches(int32_t p_id, int p_row);
	void _add_row(int32_t p_id, int p_row);
	void _process_chunk();
	void _process_texts();
	void _read_slice(uint32_t p_slot, int32_t p_id, int p_row);
	void _begin_pass();
	bool _accepts(int32_t p_id, int p_row);
	void _push_keys(int32_t p_id, int p_row);
	void _add_inserted_rows();
	void _sort();
	void _resolve_pass();
	void _start_pass();
	void _build_result();
	void _finish_reading();
	void _work(uint64_t p_usec);
	Error _open_reader();
	void _run();
	static void _run_task(void *p_userdata);
	static void _task_done(ObjectID p_scan);
	void _wait_task();
	void _deliver();

public:
	bool is_finished() const { return finished.is_set(); }
	void cancel() { cancelled.set(); }
	float get_progress() const;
	// The frame path: reads for up to `p_usec`; the end delivers the result.
	void step(uint64_t p_usec = FRAME_BUDGET_USEC);
	// Starts the scan (the view calls it); `p_threaded` false is the frame path.
	void start(bool p_threaded);

	~DataTableViewScan();
};

// A page of a table file that is larger than the memory budget (#557): the file is read page by page into one DataTable
// (`table`), sorted and filtered by scanning one column, and edited through DataTableChanges. Not a Resource; the file is
// the data. Row ids number the rows of the file and the rows inserted since the last save; one mapping from a view row to a
// row id serves the page, the scans, the edits and save().
class DataTableView : public RefCounted {
	GDCLASS(DataTableView, RefCounted);
	friend class DataTableViewScan;

public:
	enum State {
		STATE_CLOSED,
		STATE_INDEXING,
		STATE_READY,
		STATE_SCANNING,
		STATE_ERROR, // The indexing failed: the rows before the broken one can be paged; no sort, edit or save.
	};

	static constexpr int DEFAULT_PAGE_SIZE = 1000; // One of the sizes of the paging bar; a page reads from the index entry (every 1024 rows) before it.
	static constexpr int FILTER_ALL_COLUMNS = -1;
	// The memory a table of the file takes as a DataTable, by its size: text cells cost about this many times their text.
	static constexpr int TEXT_MEMORY_FACTOR = 8;
	static constexpr int BINARY_MEMORY_FACTOR = 3;

private:
	String path;
	Ref<DataLayout> layout;
	Ref<DataTableReader> reader; // The page reader, main thread only.
	uint64_t lost_time = 0; // The file when a read error closed it, or when it got another name.
	int64_t lost_size = -1;
	Ref<DataTable> table;
	Ref<DataTable> scratch; // The rows of a page in file order.
	State state = STATE_CLOSED;
	String error_message; // Why open(), a page or the indexing failed.
	bool read_only = false; // A CSV, JSON or Parquet file: paged, sorted, filtered and searched, never edited or saved.
	bool keep_changes = false; // A read-only file whose edits stay in memory: somebody else writes it (#2227).
	bool saving = false; // Between begin_save() and end_save().
	LocalVector<ChangedColumn> source_columns; // The columns of the file, once a column was changed.
	int32_t next_column_id = 0; // 0: no new column yet.
	int page_size = DEFAULT_PAGE_SIZE;
	int page = 0;
	int32_t source_rows = 0; // The rows of the file, those found so far in STATE_INDEXING and STATE_ERROR.
	int32_t next_row_id = 0; // The id of the next inserted row.
	bool identity = true; // The view is the rows of the file in order; else `view_ids` lists them.
	LocalVector<int32_t> view_ids;
	int sort_column = -1;
	DataTable::SortOrder sort_order = DataTable::SORT_ORDER_ASCENDING;
	String filter_text;
	int filter_column = FILTER_ALL_COLUMNS;
	bool filter_case_sensitive = false;
	// The sort and filter of the rows in `view_ids`: a cancelled or failed scan goes back to them.
	struct ViewSpec {
		int sort_column = -1;
		DataTable::SortOrder sort_order = DataTable::SORT_ORDER_ASCENDING;
		String filter_text;
		int filter_column = FILTER_ALL_COLUMNS;
		bool filter_case_sensitive = false;
	};
	ViewSpec committed;
	int64_t refine_budget = 0; // 0: a quarter of the memory budget.
	DataTableChanges changes;
	bool threaded = true;
	bool frame_connected = false;
	Ref<DataTableViewScan> scan;

	// Row id remaps, one per save: a row id of generation g is current after the remaps g, g + 1, ...
	int generation = 0;
	LocalVector<DataTableRowRemap> remaps;
	HashMap<uint64_t, uint64_t> aliases; // (generation << 32 | id) of a removed and saved row -> the same of its new row.

	void _set_state(State p_state);
	void _set_frame_connected(bool p_connected);
	void _frame();
	Error _open_reader();
	// Without a reader: opens the file again, if it is still the same one.
	Error _open_lost_reader();
	// After a read error, which closes the reader.
	void _replace_failed_reader();
	void _start_index();
	void _update_index();
	void _fill_page(bool p_last);
	void _start_view_scan();
	void _scan_finished(const Ref<DataTableViewScan> &p_scan);
	void _materialize();
	void _rebuild_view();
	void _commit_spec();
	void _restore_spec();
	Error _apply_view_after_index(bool p_keep_page = false);
	void _file_order(LocalVector<int32_t> &r_order) const;
	int32_t _get_id(int p_view_row) const;
	int _find_page_row(int32_t p_id) const;
	void _sync_reader_columns();
	void _sync_columns();
	void _sync_key_column();
	bool _has_scratch_columns() const;
	Error _fetch(bool p_keep_same = false);
	Error _check_editable() const;
	void _compute_remap(const LocalVector<int32_t> &p_order, DataTableRowRemap &r_remap) const;
	// The cells of a row of the file with the changes: other cells, other names and types of the columns.
	Dictionary _apply_changes(int32_t p_id, const Dictionary &p_source) const;
	Error _reopen_saved(const LocalVector<int32_t> &p_order);

protected:
	static void _bind_methods();

public:
	// The project setting filesystem/data_tables/memory_budget_mb in bytes (0: never page).
	static int64_t get_memory_budget();
	// What the file costs as a DataTable, by its size and format; -1 if the file does not exist.
	static int64_t estimate_table_bytes(const String &p_path);
	// Whether a file of this format is paged: CSV and the other text records, Parquet, and the binary rows layout.
	static bool is_pageable(const String &p_path);
	// True when the file is pageable and its estimate is above the budget (a budget of 0 never pages).
	static bool needs_view(const String &p_path);

	// Opens the file; the indexing runs in the background. While it does, the rows found so far can be paged and state_changed
	// reports every growth. ERR_UNAVAILABLE: the format is not pageable (read the table whole). Errors of the file are the
	// error code.
	Error open(const String &p_path, const Ref<DataLayout> &p_layout = Ref<DataLayout>());
	void close();
	String get_path() const { return path; }
	State get_state() const { return state; }
	// C++ only: why open(), the last page or the indexing failed (`Line 12: ...`); the Tables dock shows it.
	String get_error_message() const { return error_message; }
	// True for a CSV, JSON or Parquet file: its edit calls and save() answer ERR_UNAVAILABLE. A .gdtable view is editable.
	bool is_read_only() const { return read_only; }
	bool is_loading() const { return state == STATE_INDEXING || state == STATE_SCANNING; }
	float get_progress() const;
	// Stops a running scan (an indexing pass closes the view).
	void cancel();
	Ref<DataTable> get_table() const { return table; }
	// C++ only (tests): false reads on the frame path.
	void set_threaded(bool p_threaded) { threaded = p_threaded; }
	// C++ only (tests): the bytes of the texts a refining pass of a text sort holds (0: a quarter of the memory budget).
	void set_refine_budget(int64_t p_bytes) { refine_budget = p_bytes; }
	// What a frame does: takes over the rows the indexing found. Frame path: before that, reads for up to `p_usec` and delivers
	// a finished scan.
	void step(uint64_t p_usec = DataTableViewScan::FRAME_BUDGET_USEC);

	void set_page_size(int p_size);
	int get_page_size() const { return page_size; }
	// A page beyond the rows (found so far) is an error, the page stays.
	void set_page(int p_page);
	int get_page() const { return page; }
	int get_page_count() const;
	int get_row_count() const;
	// The row id of a row of the page, -1 outside it.
	int get_row_id(int p_page_row) const;

	// Sorts by one column (-1: the order of the file); a scan of the file. Starts over when a scan runs; ERR_BUSY while
	// indexing. The rows keep their order until the next scan: an edit does not sort again.
	Error sort(int p_column, DataTable::SortOrder p_order = DataTable::SORT_ORDER_ASCENDING);
	// Keeps the rows with a cell of the column (-1: any column) that contains the text; an empty text shows all rows.
	Error filter(const String &p_text, int p_column = FILTER_ALL_COLUMNS, bool p_case_sensitive = false);
	int get_sort_column() const { return sort_column; }
	DataTable::SortOrder get_sort_order() const { return sort_order; }
	String get_filter_text() const { return filter_text; }
	// C++ only: those of the rows that are shown, until a running scan ends.
	int get_shown_sort_column() const { return committed.sort_column; }
	DataTable::SortOrder get_shown_sort_order() const { return committed.sort_order; }
	String get_shown_filter_text() const { return committed.filter_text; }

	// Edits by page row (ERR_BUSY while a scan runs).
	Error set_cell(int p_page_row, int p_column, const Variant &p_value);
	Error erase_cell(int p_page_row, int p_column);
	// Inserts a row before a page row (the page's row count: at its end); returns its row id, -1 on an error.
	int insert_row(int p_page_row, const Dictionary &p_values = Dictionary());
	// Removes rows of the page; returns their row ids.
	PackedInt32Array remove_rows(const PackedInt32Array &p_page_rows);
	// Removes rows by row id, on a page or not (C++: the undo history of the Tables dock); returns the ids removed.
	PackedInt32Array remove_row_ids(const PackedInt32Array &p_row_ids);
	// The same by row id (the operations of an undo history): any row of the view, on a page or not.
	Error set_row_cell(int p_row_id, int p_column, const Variant &p_value, bool p_present = true);
	// Gives removed rows back at these view rows (ascending), as before remove_rows().
	Error restore_rows(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_view_rows);
	// The cells of a row as a Dictionary (the edits applied); empty for an unknown row.
	Dictionary get_row_values(int p_row_id);
	// C++ only: the same with the error, when the file cannot be read.
	Error read_row_values(int p_row_id, Dictionary &r_values);
	// The view row of a row id, -1 if the row is not in the view.
	int find_view_row(int p_row_id) const;
	// The same for many ids in one pass over the view (C++: the undo history); -1 for a row that is not in the view.
	PackedInt32Array find_view_rows(const PackedInt32Array &p_row_ids) const;
	// Inserts a row with the cells of `p_values` at a view row; returns its id. A removed and saved row comes back this way.
	int insert_row_at(int p_view_row, const Dictionary &p_values);
	bool is_modified() const { return !changes.is_empty(); }
	// True for a row of this generation that was removed and not saved yet (C++: an undo step gives it back).
	bool is_row_removed(int p_row_id) const { return changes.removed.has(p_row_id); }

	// Writes the file with the edits (state STATE_READY needed) to `.<name>.view-save.<ext>` (hidden from the editor file scan), then
	// the file is replaced, reopened and indexed again. The edits are gone, the row ids are renumbered (generation + 1); the sort and
	// the filter stay and are applied to the saved file (state SCANNING after the indexing).
	Error save();

	// C++ only (#2227): a file without a writer of its own (Parquet) whose edits stay in memory until the caller writes it. For
	// a view without a layout: then the columns are those of the file. save() still answers ERR_UNAVAILABLE.
	Error set_keep_changes(bool p_enable);
	const DataTableChanges &get_changes() const { return changes; }
	int32_t get_source_row_count() const { return source_rows; }
	// The columns in their order, also while none was changed.
	LocalVector<ChangedColumn> get_changed_columns() const;
	// Every change of the columns, also a step of the undo history: `p_columns` are all columns in their new order. Cells stay
	// with the id of their column. A value that does not fit the type is absent; it is back when the old type is.
	Error set_changed_columns(const LocalVector<ChangedColumn> &p_columns);
	// The columns of the file; empty until a column is changed.
	const LocalVector<ChangedColumn> &get_source_columns() const { return source_columns; }
	// The change of each cell for the undo history: null as in the file, `[]` erased, `[value]` another value.
	Array get_cell_changes(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_column_ids) const;
	// Sets them, all or none (ERR_INVALID_DATA: a value does not fit its column).
	Error set_cell_changes(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_column_ids, const Array &p_changes);
	// The id of a new column. Never given twice: the cells of a column that was undone keep theirs.
	int32_t make_column_id();
	// Between these two calls the view shows its pages, but takes no edit, sort or filter. `r_order`: the row ids to write.
	Error begin_save(LocalVector<int32_t> &r_order);
	// Closes the file of the view: Windows does not replace an open file.
	void release_file() { reader.unref(); }
	// The file has another name or folder now; the changes and the row ids stay. It is read only while it still has this time and size.
	void move_file(const String &p_path, uint64_t p_time, int64_t p_size);
	// `p_saved`: the file holds the rows of `p_order` now, the changes are gone. Else they stay.
	Error end_save(bool p_saved, const LocalVector<int32_t> &p_order);
	bool is_saving() const { return saving; }
	int get_generation() const { return generation; }
	// The id a row id of an older generation has now, -1 if the row is not in the file (removed and saved).
	int translate_row_id(int p_row_id, int p_generation) const;
	// An undone removal gives a row of an older generation the id `p_new_id` of this generation.
	void register_row_alias(int p_row_id, int p_generation, int p_new_id);
	// Forgets the remaps (the undo history is gone).
	void clear_history();

	~DataTableView();
};

VARIANT_ENUM_CAST(DataTableView::State);
