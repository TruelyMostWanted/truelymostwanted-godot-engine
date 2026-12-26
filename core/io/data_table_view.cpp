/**************************************************************************/
/*  data_table_view.cpp                                                   */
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

#include "data_table_view.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"

// The number of elements of `p_values` (sorted) below `p_value`, or up to and including it with `p_include`.
static int _data_table_view_bound(const LocalVector<int32_t> &p_values, int32_t p_value, bool p_include) {
	int low = 0;
	int high = p_values.size();
	while (low < high) {
		const int middle = (low + high) / 2;
		if (p_values[middle] < p_value || (p_include && p_values[middle] == p_value)) {
			low = middle + 1;
		} else {
			high = middle;
		}
	}
	return low;
}

static void _data_table_view_assign(LocalVector<int32_t> &r_target, const LocalVector<int32_t> &p_source) {
	r_target.resize(p_source.size());
	if (p_source.size() > 0) {
		memcpy(r_target.ptr(), p_source.ptr(), size_t(p_source.size()) * sizeof(int32_t));
	}
}

int32_t DataTableRowRemap::translate(int32_t p_id) const {
	if (p_id < 0) {
		return -1;
	}
	if (p_id >= source_rows) {
		const int32_t *found = inserted.getptr(p_id);
		return found ? *found : -1;
	}
	const int below = _data_table_view_bound(removed, p_id, false);
	if (below < (int)removed.size() && removed[below] == p_id) {
		return -1;
	}
	return p_id - below + _data_table_view_bound(successors, p_id, true);
}

// The order of the sort keys: absent cells last in both orders, equal keys by row id (so the order is stable).
static bool _data_table_view_less(int64_t p_a, int64_t p_b) {
	return p_a < p_b;
}
static bool _data_table_view_less(double p_a, double p_b) {
	return p_a < p_b;
}
static bool _data_table_view_less(uint64_t p_a, uint64_t p_b) {
	return p_a < p_b;
}
// Values of different types order by their type; values of one type that cannot be compared tie (the order stays strict weak).
static bool _data_table_view_less(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() != p_b.get_type()) {
		return p_a.get_type() < p_b.get_type();
	}
	Variant result;
	bool valid = false;
	Variant::evaluate(Variant::OP_LESS, p_a, p_b, result, valid);
	return valid && result.booleanize();
}

template <typename K>
struct DataTableViewKeyOrder {
	const LocalVector<K> *keys = nullptr;
	const LocalVector<uint8_t> *present = nullptr;
	const LocalVector<int32_t> *ids = nullptr;
	bool descending = false;

	bool operator()(int32_t p_a, int32_t p_b) const {
		const bool has_a = (*present)[p_a] != 0;
		const bool has_b = (*present)[p_b] != 0;
		if (has_a != has_b) {
			return has_a;
		}
		if (has_a) {
			if (_data_table_view_less((*keys)[p_a], (*keys)[p_b])) {
				return !descending;
			}
			if (_data_table_view_less((*keys)[p_b], (*keys)[p_a])) {
				return descending;
			}
		}
		return (*ids)[p_a] < (*ids)[p_b];
	}
};

// The order of the rows of a run of equal text keys, by the next bytes of their texts (a slice per row, zero padded).
struct DataTableViewSliceOrder {
	struct Entry {
		int32_t index; // In `ids`.
		int32_t slot; // The slice.
	};
	const uint8_t *slices = nullptr;
	uint32_t step = 8;
	const LocalVector<int32_t> *ids = nullptr;
	bool descending = false;

	bool operator()(const Entry &p_a, const Entry &p_b) const {
		const int difference = memcmp(slices + size_t(p_a.slot) * step, slices + size_t(p_b.slot) * step, step);
		if (difference != 0) {
			return descending ? difference > 0 : difference < 0;
		}
		return (*ids)[p_a.index] < (*ids)[p_b.index];
	}
};

// The rows inserted since the last save that the view lists, in file order: (the row of the file each comes before, INT32_MAX
// for the end, and its id). Removed rows are left out. Only the rows with inserted neighbors are walked.
static void _data_table_view_inserted_order(int32_t p_source_rows, const DataTableChanges &p_changes, LocalVector<Vector2i> &r_out) {
	r_out.clear();
	if (p_changes.inserted.is_empty()) {
		return;
	}
	// Rows before a row, in creation order; -1: at the end.
	HashMap<int32_t, LocalVector<int32_t>> before_lists;
	for (const DataTableChanges::Inserted &inserted : p_changes.inserted) {
		before_lists[inserted.before].push_back(inserted.id);
	}
	struct Frame {
		int32_t id;
		uint32_t next;
	};
	LocalVector<Frame> stack;
	const auto emit = [&](int32_t p_root, int32_t p_at) {
		stack.push_back({ p_root, 0 });
		while (!stack.is_empty()) {
			Frame &top = stack[stack.size() - 1];
			const LocalVector<int32_t> *list = before_lists.getptr(top.id);
			if (list && top.next < list->size()) {
				const int32_t child = (*list)[top.next++];
				stack.push_back({ child, 0 });
				continue;
			}
			if (top.id >= p_source_rows && !p_changes.removed.has(top.id)) {
				r_out.push_back(Vector2i(p_at, top.id));
			}
			stack.remove_at(stack.size() - 1);
		}
	};
	LocalVector<int32_t> roots;
	for (const KeyValue<int32_t, LocalVector<int32_t>> &entry : before_lists) {
		if (entry.key >= 0 && entry.key < p_source_rows) {
			roots.push_back(entry.key);
		}
	}
	if (roots.size() > 1) {
		SortArray<int32_t> sorter;
		sorter.sort(roots.ptr(), roots.size());
	}
	for (const int32_t root : roots) {
		emit(root, root);
	}
	const LocalVector<int32_t> *end_list = before_lists.getptr(-1);
	if (end_list) {
		for (const int32_t id : *end_list) {
			emit(id, INT32_MAX);
		}
	}
}

// The first 8 bytes of the UTF-8 text, big-endian: their order is the code point order of String <.
static uint64_t _data_table_view_text_key(const String &p_text, bool &r_long) {
	const CharString utf8 = p_text.utf8();
	const int length = utf8.length();
	uint64_t key = 0;
	for (int i = 0; i < 8; i++) {
		key = (key << 8) | (i < length ? uint64_t((uint8_t)utf8[i]) : uint64_t(0));
	}
	r_long = length > 8;
	return key;
}

static bool _data_table_view_convert(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	if (p_type == Variant::NIL || p_value.get_type() == p_type) {
		r_value = p_value;
		return true;
	}
	return DataTable::convert_cell(p_type, p_value, r_value);
}

// The reader column of each column of the table, by name.
static void _data_table_view_map_columns(const Ref<DataTableReader> &p_reader, const LocalVector<StringName> &p_names, LocalVector<int> &r_map) {
	const TypedArray<DataLayoutColumn> reader_columns = p_reader->get_columns();
	r_map.resize(p_names.size());
	for (uint32_t i = 0; i < p_names.size(); i++) {
		r_map[i] = -1;
		for (int j = 0; j < reader_columns.size(); j++) {
			const Ref<DataLayoutColumn> column = reader_columns[j];
			if (column.is_valid() && column->get_name() == p_names[i]) {
				r_map[i] = j;
				break;
			}
		}
	}
}

// DataTableViewScan.

int DataTableViewScan::_reader_column(int p_column) {
	if (p_column < 0 || p_column >= (int)table_names.size()) {
		return -1;
	}
	if (mapped_columns != chunk.columns.size() || column_map.size() != table_names.size()) {
		mapped_columns = chunk.columns.size();
		_data_table_view_map_columns(reader, table_names, column_map);
	}
	return column_map[p_column];
}

bool DataTableViewScan::_cell(int32_t p_id, int p_column, int p_row, Variant &r_value) {
	const Variant::Type type = changes.columns.is_empty() ? Variant::NIL : Variant::Type(changes.columns[p_column].value_type);
	if (!changes.cells.is_empty()) {
		const HashMap<int, DataTableChanges::Cell> *row = changes.cells.getptr(p_id);
		const DataTableChanges::Cell *cell = row ? row->getptr(changes.get_column_id(p_column)) : nullptr;
		if (cell) {
			return cell->present && _data_table_view_convert(type, cell->value, r_value);
		}
	}
	if (p_row < 0 || p_id >= source_rows) {
		return false;
	}
	const int reader_column = _reader_column(p_column);
	if (reader_column < 0 || reader_column >= (int)chunk.columns.size()) {
		return false;
	}
	const DataTableChunk::Cells &cells = chunk.columns[reader_column];
	if (p_row >= (int)cells.present.size() || !cells.present[p_row]) {
		return false;
	}
	return _data_table_view_convert(type, cells.values[p_row], r_value);
}

bool DataTableViewScan::_matches(int32_t p_id, int p_row) {
	const int first = filter_column >= 0 ? filter_column : 0;
	const int last = filter_column >= 0 ? filter_column + 1 : column_count;
	Variant value;
	for (int column = first; column < last; column++) {
		if (!_cell(p_id, column, p_row, value)) {
			continue;
		}
		const String text = value;
		if (filter_case_sensitive ? text.contains(filter_text) : text.containsn(filter_text)) {
			return true;
		}
	}
	return false;
}

bool DataTableViewScan::_accepts(int32_t p_id, int p_row) {
	if (changes.removed.has(p_id)) {
		return false;
	}
	return filter_text.is_empty() || _matches(p_id, p_row);
}

void DataTableViewScan::_push_keys(int32_t p_id, int p_row) {
	ids.push_back(p_id);
	if (sort_column < 0) {
		return;
	}
	Variant raw;
	Variant value;
	bool has = _cell(p_id, sort_column, p_row, raw) && _data_table_view_convert(sort_type, raw, value);
	if (has && value.get_type() == Variant::FLOAT && Math::is_nan(double(value))) {
		has = false; // NaN has no place in an order: it is absent, last in both orders.
	}
	present.push_back(has ? 1 : 0);
	switch (sort_type) {
		case Variant::INT:
			int_keys.push_back(has ? int64_t(value) : 0);
			break;
		case Variant::BOOL:
			int_keys.push_back(has && bool(value) ? 1 : 0);
			break;
		case Variant::FLOAT:
			float_keys.push_back(has ? double(value) : 0.0);
			break;
		case Variant::STRING:
		case Variant::STRING_NAME: {
			bool is_long = false;
			text_keys.push_back(has ? _data_table_view_text_key(String(value), is_long) : 0);
			text_long.push_back(is_long ? 1 : 0);
		} break;
		default:
			variant_keys.push_back(has ? value : Variant());
			break;
	}
}

void DataTableViewScan::_add_row(int32_t p_id, int p_row) {
	if (_accepts(p_id, p_row)) {
		_push_keys(p_id, p_row);
	}
}

void DataTableViewScan::_process_chunk() {
	if (kind == KIND_VIEW) {
		for (int row = 0; row < chunk.rows; row++) {
			const int64_t id = rows + row;
			if (id >= source_rows) {
				break; // The file grew after the indexing: its new rows would collide with the ids of inserted rows.
			}
			_add_row(int32_t(id), row);
		}
	}
	rows += chunk.rows;
	rows_done.set(rows);
}

// The slice of a row of a refining pass: the bytes of its text from `prefix_offset` on.
void DataTableViewScan::_read_slice(uint32_t p_slot, int32_t p_id, int p_row) {
	Variant raw;
	Variant value;
	if (!_cell(p_id, sort_column, p_row, raw) || !_data_table_view_convert(sort_type, raw, value)) {
		return;
	}
	const CharString utf8 = String(value).utf8();
	const uint64_t length = uint64_t(utf8.length());
	if (length > prefix_offset) {
		memcpy(slices.ptr() + size_t(p_slot) * slice_step, utf8.get_data() + prefix_offset, size_t(MIN(length - prefix_offset, uint64_t(slice_step))));
	}
	slice_more[p_slot] = length > prefix_offset + slice_step ? 1 : 0;
}

void DataTableViewScan::_process_texts() {
	const int64_t end = rows + chunk.rows;
	while (wanted_next < wanted_file_count && wanted_ids[wanted_next] < end) {
		const int32_t id = wanted_ids[wanted_next];
		if (id >= rows) {
			_read_slice(wanted_next, id, int(id - rows));
		}
		wanted_next++;
	}
	rows = end;
	rows_done.set(rows);
}

void DataTableViewScan::_add_inserted_rows() {
	if (changes.inserted.is_empty()) {
		return;
	}
	LocalVector<Vector2i> placed; // (the row of the file the row comes before, its id), in file order.
	_data_table_view_inserted_order(source_rows, changes, placed);
	if (sort_column >= 0) {
		for (const Vector2i &entry : placed) {
			_add_row(entry.y, -1);
		}
		return;
	}
	// Unsorted: each inserted row stands before the row it was inserted before, as in the saved file.
	LocalVector<int32_t> merged;
	uint32_t next = 0;
	for (const int32_t id : ids) {
		while (next < placed.size() && placed[next].x <= id) {
			if (_accepts(placed[next].y, -1)) {
				merged.push_back(placed[next].y);
			}
			next++;
		}
		merged.push_back(id);
	}
	for (; next < placed.size(); next++) {
		if (_accepts(placed[next].y, -1)) {
			merged.push_back(placed[next].y);
		}
	}
	_data_table_view_assign(ids, merged);
}

void DataTableViewScan::_sort() {
	const int count = ids.size();
	order.resize(count);
	for (int i = 0; i < count; i++) {
		order[i] = i;
	}
	if (count < 2) {
		return;
	}
	switch (sort_type) {
		case Variant::INT:
		case Variant::BOOL: {
			SortArray<int32_t, DataTableViewKeyOrder<int64_t>> sorter;
			sorter.compare = { &int_keys, &present, &ids, descending };
			sorter.sort(order.ptr(), count);
		} break;
		case Variant::FLOAT: {
			SortArray<int32_t, DataTableViewKeyOrder<double>> sorter;
			sorter.compare = { &float_keys, &present, &ids, descending };
			sorter.sort(order.ptr(), count);
		} break;
		case Variant::STRING:
		case Variant::STRING_NAME: {
			SortArray<int32_t, DataTableViewKeyOrder<uint64_t>> sorter;
			sorter.compare = { &text_keys, &present, &ids, descending };
			sorter.sort(order.ptr(), count);
			// Rows with equal keys and a text over 8 bytes may differ later in the text: the refining passes decide.
			int i = 0;
			while (i < count) {
				const int32_t first = order[i];
				if (!present[first]) {
					break;
				}
				int j = i;
				bool has_long = text_long[first] != 0;
				while (j + 1 < count && present[order[j + 1]] && text_keys[order[j + 1]] == text_keys[first]) {
					j++;
					has_long = has_long || text_long[order[j]] != 0;
				}
				if (j > i && has_long) {
					runs.push_back(Vector2i(i, j));
				}
				i = j + 1;
			}
		} break;
		default: {
			SortArray<int32_t, DataTableViewKeyOrder<Variant>> sorter;
			sorter.compare = { &variant_keys, &present, &ids, descending };
			sorter.sort(order.ptr(), count);
		} break;
	}
}

// Prepares a refining pass: the rows of the runs, the size of a slice and the slices of the inserted rows.
void DataTableViewScan::_begin_pass() {
	wanted_ids.clear();
	for (const Vector2i &run : runs) {
		for (int k = run.x; k <= run.y; k++) {
			wanted_ids.push_back(ids[order[k]]);
		}
	}
	if (wanted_ids.size() > 1) {
		SortArray<int32_t> sorter;
		sorter.sort(wanted_ids.ptr(), wanted_ids.size());
	}
	wanted_file_count = _data_table_view_bound(wanted_ids, source_rows, false);
	wanted_next = 0;
	const int64_t per_row = refine_budget / MAX(int64_t(wanted_ids.size()), int64_t(1));
	slice_step = uint32_t(CLAMP(per_row, int64_t(8), int64_t(4096))) / 8 * 8;
	slices.resize(size_t(wanted_ids.size()) * slice_step);
	if (!slices.is_empty()) {
		memset(slices.ptr(), 0, slices.size());
	}
	slice_more.resize(wanted_ids.size());
	if (!slice_more.is_empty()) {
		memset(slice_more.ptr(), 0, slice_more.size());
	}
	for (uint32_t slot = wanted_file_count; slot < wanted_ids.size(); slot++) {
		_read_slice(slot, wanted_ids[slot], -1);
	}
}

// Sorts every run by the slices of the pass; the runs that still tie and go on are the runs of the next pass.
void DataTableViewScan::_resolve_pass() {
	LocalVector<Vector2i> next_runs;
	for (const Vector2i &run : runs) {
		const int count = run.y - run.x + 1;
		LocalVector<DataTableViewSliceOrder::Entry> entries;
		entries.resize(count);
		for (int k = 0; k < count; k++) {
			const int32_t index = order[run.x + k];
			entries[k] = { index, int32_t(_data_table_view_bound(wanted_ids, ids[index], false)) };
		}
		SortArray<DataTableViewSliceOrder::Entry, DataTableViewSliceOrder> sorter;
		sorter.compare = { slices.ptr(), slice_step, &ids, descending };
		sorter.sort(entries.ptr(), count);
		for (int k = 0; k < count; k++) {
			order[run.x + k] = entries[k].index;
		}
		int i = 0;
		while (i < count) {
			int j = i;
			bool more = slice_more[entries[i].slot] != 0;
			const uint8_t *first = slices.ptr() + size_t(entries[i].slot) * slice_step;
			while (j + 1 < count && memcmp(first, slices.ptr() + size_t(entries[j + 1].slot) * slice_step, slice_step) == 0) {
				j++;
				more = more || slice_more[entries[j].slot] != 0;
			}
			if (j > i && more) {
				next_runs.push_back(Vector2i(run.x + i, run.x + j));
			}
			i = j + 1;
		}
	}
	runs = next_runs;
	if (runs.is_empty()) {
		_build_result();
		finished.set();
		return;
	}
	prefix_offset += slice_step;
	_start_pass();
}

void DataTableViewScan::_start_pass() {
	_begin_pass();
	if (wanted_file_count == 0) {
		_resolve_pass(); // Only inserted rows tie: no file to read.
		return;
	}
	opened = false;
	reader.unref();
}

void DataTableViewScan::_build_result() {
	if (sort_column < 0) {
		result.resize(ids.size());
		for (uint32_t i = 0; i < ids.size(); i++) {
			result[i] = ids[i];
		}
		return;
	}
	result.resize(order.size());
	for (uint32_t i = 0; i < order.size(); i++) {
		result[i] = ids[order[i]];
	}
}

void DataTableViewScan::_finish_reading() {
	if (second_pass) {
		_resolve_pass();
		return;
	}
	if (kind == KIND_VIEW) {
		_add_inserted_rows();
		if (sort_column >= 0) {
			_sort();
			if (!runs.is_empty()) {
				second_pass = true;
				prefix_offset = 8;
				_start_pass();
				return;
			}
		}
		_build_result();
	}
	finished.set();
}

Error DataTableViewScan::_open_reader() {
	reader.instantiate();
	reader->set_warnings_enabled(false); // The view has printed them.
	return reader->open(path, layout);
}

void DataTableViewScan::_work(uint64_t p_usec) {
	if (finished.is_set()) {
		return;
	}
	if (cancelled.is_set()) {
		error = pick_specific_error(ERR_CANCELED, ERR_SKIP);
		finished.set();
		return;
	}
	if (!opened) {
		error = _open_reader();
		if (error != OK) {
			error_message = reader->get_error_message();
			finished.set();
			return;
		}
		opened = true;
		rows = 0;
		mapped_columns = UINT32_MAX;
		rows_total = reader->get_row_count();
	}
	const Error err = reader->read_chunk(chunk, CHUNK_ROWS, p_usec, &cancelled);
	bytes_read.set(reader->get_byte_position());
	if (second_pass) {
		_process_texts();
	} else {
		_process_chunk();
	}
	if (cancelled.is_set()) {
		error = pick_specific_error(ERR_CANCELED, ERR_SKIP);
		finished.set();
	} else if (err == ERR_FILE_EOF || (second_pass && wanted_next >= wanted_file_count)) {
		_finish_reading(); // A refining pass ends with the last row it needs.
	} else if (err != OK) {
		error = err;
		error_message = reader->get_error_message();
		finished.set();
	}
}

void DataTableViewScan::_run() {
	while (!finished.is_set()) {
		_work(0);
	}
}

void DataTableViewScan::_run_task(void *p_userdata) {
	DataTableViewScan *scan = static_cast<DataTableViewScan *>(p_userdata);
	scan->_run();
	// The task keeps the scan alive (self_ref) until this call runs on the main thread.
	callable_mp_static(&DataTableViewScan::_task_done).call_deferred(scan->get_instance_id());
}

void DataTableViewScan::_task_done(ObjectID p_scan) {
	DataTableViewScan *scan = ObjectDB::get_instance<DataTableViewScan>(p_scan);
	if (scan == nullptr) {
		return;
	}
	const Ref<DataTableViewScan> keep = scan->self_ref; // Released when this returns.
	scan->self_ref.unref();
	scan->_wait_task();
	scan->_deliver();
}

void DataTableViewScan::_wait_task() {
	if (task_id != int64_t(WorkerThreadPool::INVALID_TASK_ID)) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = int64_t(WorkerThreadPool::INVALID_TASK_ID);
	}
}

void DataTableViewScan::_deliver() {
	DataTableView *view = ObjectDB::get_instance<DataTableView>(view_id);
	if (view) {
		view->_scan_finished(Ref<DataTableViewScan>(this));
	}
}

float DataTableViewScan::get_progress() const {
	if (finished.is_set()) {
		return 1.0f;
	}
	const int64_t bytes = bytes_read.get();
	if (bytes >= 0 && file_size > 0) {
		return CLAMP(float(double(bytes) / double(file_size)), 0.0f, 1.0f);
	}
	if (rows_total > 0) {
		return CLAMP(float(double(rows_done.get()) / double(rows_total)), 0.0f, 1.0f);
	}
	return 0.0f;
}

void DataTableViewScan::step(uint64_t p_usec) {
	ERR_FAIL_COND_MSG(threaded, "step() is for the frame path only.");
	const Ref<DataTableViewScan> keep = this; // The delivery may drop the last reference.
	_work(p_usec);
	if (finished.is_set()) {
		_deliver();
	}
}

void DataTableViewScan::start(bool p_threaded) {
#ifdef THREADS_ENABLED
	threaded = p_threaded;
#else
	threaded = false;
#endif
	if (threaded) {
		self_ref = Ref<DataTableViewScan>(this);
		task_id = WorkerThreadPool::get_singleton()->add_native_task(&DataTableViewScan::_run_task, this, false, "DataTableViewScan");
	}
}

DataTableViewScan::~DataTableViewScan() {
	cancelled.set();
	_wait_task();
}

// DataTableView.

int64_t DataTableView::get_memory_budget() {
	const int megabytes = GLOBAL_GET("filesystem/data_tables/memory_budget_mb");
	return int64_t(MAX(megabytes, 0)) * 1024 * 1024;
}

int64_t DataTableView::estimate_table_bytes(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return -1;
	}
	const bool binary = DataTable::get_format_from_path(p_path) == DataTable::FORMAT_BINARY;
	return FileAccess::get_size(p_path) * (binary ? BINARY_MEMORY_FACTOR : TEXT_MEMORY_FACTOR);
}

bool DataTableView::is_pageable(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	if (extension == "csv" || extension == "tsv" || extension == "json" || extension == "parquet") {
		return DataTable::get_row_cursor_opener(p_path) != nullptr;
	}
	if (DataTable::get_format_from_path(p_path) == DataTable::FORMAT_BINARY) {
		return true;
	}
	return false;
}

bool DataTableView::needs_view(const String &p_path) {
	const int64_t budget = get_memory_budget();
	return budget > 0 && is_pageable(p_path) && estimate_table_bytes(p_path) > budget;
}

void DataTableView::_set_state(State p_state) {
	if (state == p_state) {
		return;
	}
	state = p_state;
	emit_signal(SNAME("state_changed"), int(state));
}

void DataTableView::_set_frame_connected(bool p_connected) {
	MainLoop *main_loop = OS::get_singleton()->get_main_loop();
	if (main_loop == nullptr || !main_loop->has_signal(SNAME("process_frame"))) {
		frame_connected = false;
		return; // No SceneTree (unit tests): the caller steps.
	}
	const Callable frame = callable_mp(this, &DataTableView::_frame);
	if (p_connected && !frame_connected) {
		main_loop->connect(SNAME("process_frame"), frame);
	} else if (!p_connected && frame_connected) {
		main_loop->disconnect(SNAME("process_frame"), frame);
	}
	frame_connected = p_connected;
}

void DataTableView::_frame() {
	if (scan.is_null()) {
		return;
	}
	if (!scan->threaded) {
		scan->step();
	}
	_update_index();
	if (scan.is_valid()) {
		emit_signal(SNAME("progressed"), get_progress());
	}
}

void DataTableView::step(uint64_t p_usec) {
	if (scan.is_valid() && !scan->threaded) {
		scan->step(p_usec);
	}
	_update_index();
}

// Takes over the rows the indexing pass has found since the last call.
void DataTableView::_update_index() {
	if (state != STATE_INDEXING || scan.is_null()) {
		return;
	}
	const int32_t found = int32_t(MIN(scan->rows_done.get(), int64_t(INT32_MAX)));
	if (found <= source_rows) {
		return;
	}
	source_rows = found;
	next_row_id = found;
	_fill_page(false);
	emit_signal(SNAME("state_changed"), int(state));
}

// Reads the page while rows of it are missing in the table. A page that is still growing is read when its first rows are
// found and when it is complete, not for every row in between; with `p_last` no more rows follow.
void DataTableView::_fill_page(bool p_last) {
	const int found = MIN(source_rows - page * page_size, page_size);
	const int shown = table->get_row_count();
	if (found > shown && (shown == 0 || found == page_size || p_last)) {
		_fetch();
	}
}

float DataTableView::get_progress() const {
	return scan.is_valid() ? scan->get_progress() : 1.0f;
}

Error DataTableView::_open_reader() {
	reader.instantiate();
	reader->set_warnings_enabled(state == STATE_CLOSED);
	const Error err = reader->open(path, layout);
	if (err != OK) {
		error_message = reader->get_error_message();
		reader.unref();
	} else {
		reader->release_file();
	}
	return err;
}

Error DataTableView::_open_lost_reader() {
	if (reader.is_valid()) {
		return OK;
	}
	const bool is_same = FileAccess::exists(path) && FileAccess::get_modified_time(path) == lost_time && FileAccess::get_size(path) == lost_size;
	return is_same && _open_reader() == OK ? OK : ERR_FILE_CANT_OPEN;
}

void DataTableView::_replace_failed_reader() {
	// A read error of the file closes the reader (seeking after the end leaves it open): open it again, without the
	// sparse index, so the next page can be read (a file that changed on disk shows an empty page, not a dead view).
	// A file that is closed between two reads (Parquet) and is another one now is not opened again: its rows would stand in the
	// places of the old ones.
	if (!reader->is_file_changed() && reader->is_eof() && FileAccess::exists(path)) {
		lost_time = FileAccess::get_modified_time(path);
		lost_size = FileAccess::get_size(path);
		_open_reader();
	}
}

void DataTableView::move_file(const String &p_path, uint64_t p_time, int64_t p_size) {
	ERR_FAIL_COND(state != STATE_READY && state != STATE_SCANNING);
	path = p_path;
	reader.unref();
	lost_time = p_time;
	lost_size = p_size;
	_open_lost_reader();
	if (state == STATE_SCANNING) {
		_start_view_scan(); // The running one reads the old path.
	}
}

Error DataTableView::open(const String &p_path, const Ref<DataLayout> &p_layout) {
	close();
	if (!FileAccess::exists(p_path)) {
		return ERR_FILE_NOT_FOUND;
	}
	if (DataTable::get_row_cursor_opener(p_path) == nullptr) {
		return ERR_FILE_UNRECOGNIZED;
	}
	if (!is_pageable(p_path)) {
		return ERR_UNAVAILABLE;
	}
	path = p_path;
	read_only = DataTable::get_format_from_path(p_path) != DataTable::FORMAT_BINARY; // Only .gdtable has a writer.
	layout = p_layout;
	table.instantiate();
	scratch.instantiate();
	if (layout.is_valid()) {
		table->set_layout(layout);
		scratch->set_layout(layout);
	}
	Error err = _open_reader();
	if (err != OK) {
		const String why = error_message;
		close();
		error_message = why;
		return err;
	}
	_sync_reader_columns();
	const int64_t count = reader->get_row_count();
	if (count > INT32_MAX) {
		close();
		ERR_FAIL_V_MSG(ERR_FILE_CORRUPT, vformat("\"%s\" has more than 2^31 rows.", p_path));
	}
	if (count >= 0) {
		source_rows = int32_t(count);
		next_row_id = source_rows;
		const Error fetched = _fetch();
		_set_state(STATE_READY);
		return fetched;
	}
	_start_index();
	return OK;
}

void DataTableView::close() {
	if (scan.is_valid()) {
		scan->cancel();
		scan.unref();
	}
	_set_frame_connected(false);
	reader.unref();
	scratch.unref();
	if (table.is_valid()) {
		table->clear_rows();
	}
	table.unref();
	layout.unref();
	path = String();
	error_message = String();
	read_only = false;
	keep_changes = false;
	saving = false;
	source_columns.clear();
	next_column_id = 0;
	source_rows = 0;
	next_row_id = 0;
	identity = true;
	view_ids.clear();
	sort_column = -1;
	filter_text = String();
	filter_column = FILTER_ALL_COLUMNS;
	filter_case_sensitive = false;
	committed = ViewSpec();
	changes.clear();
	page = 0;
	generation = 0;
	remaps.clear();
	aliases.clear();
	_set_state(STATE_CLOSED);
}

void DataTableView::cancel() {
	if (state == STATE_INDEXING) {
		close();
	} else if (state == STATE_SCANNING) {
		if (scan.is_valid()) {
			scan->cancel();
			scan.unref();
		}
		_set_frame_connected(false);
		// The rows are those of the sort and filter before the scan.
		_restore_spec();
		page = CLAMP(page, 0, get_page_count() - 1);
		_fetch();
		_set_state(STATE_READY);
	}
}

void DataTableView::_commit_spec() {
	committed.sort_column = sort_column;
	committed.sort_order = sort_order;
	committed.filter_text = filter_text;
	committed.filter_column = filter_column;
	committed.filter_case_sensitive = filter_case_sensitive;
}

void DataTableView::_restore_spec() {
	sort_column = committed.sort_column;
	sort_order = committed.sort_order;
	filter_text = committed.filter_text;
	filter_column = committed.filter_column;
	filter_case_sensitive = committed.filter_case_sensitive;
}

void DataTableView::_start_index() {
	scan.instantiate();
	scan->kind = DataTableViewScan::KIND_INDEX;
	scan->view_id = get_instance_id();
	scan->path = path;
	if (layout.is_valid()) {
		// A copy: the pages read meanwhile add columns and types to the layout of the table.
		scan->layout = layout->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
	}
	scan->file_size = FileAccess::get_size(path);
	source_rows = 0;
	next_row_id = 0;
	identity = true;
	view_ids.clear();
	page = 0;
	_set_state(STATE_INDEXING);
	scan->start(threaded);
	_set_frame_connected(true);
}

void DataTableView::_start_view_scan() {
	if (scan.is_valid()) {
		scan->cancel();
		scan.unref();
	}
	scan.instantiate();
	scan->kind = DataTableViewScan::KIND_VIEW;
	scan->view_id = get_instance_id();
	scan->path = path;
	if (layout.is_valid()) {
		// A copy: a page shown meanwhile adds columns and types to the layout of the table.
		scan->layout = layout->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
	}
	scan->file_size = FileAccess::get_size(path);
	scan->column_count = table->get_column_count();
	for (int i = 0; i < scan->column_count; i++) {
		const int id = changes.get_column_id(i);
		const bool in_file = changes.columns.is_empty() || id < (int)source_columns.size();
		scan->table_names.push_back(!in_file ? StringName() : (changes.columns.is_empty() ? table->get_column_name(i) : source_columns[id].name));
	}
	scan->sort_column = sort_column;
	scan->descending = sort_order == DataTable::SORT_ORDER_DESCENDING;
	scan->sort_type = sort_column >= 0 ? table->get_column_type(sort_column) : Variant::NIL;
	scan->filter_text = filter_text;
	scan->filter_column = filter_column;
	scan->filter_case_sensitive = filter_case_sensitive;
	scan->changes = changes;
	scan->source_rows = source_rows;
	scan->refine_budget = refine_budget > 0 ? refine_budget : MAX(get_memory_budget() / 4, int64_t(8) * 1024 * 1024);
	_set_state(STATE_SCANNING);
	scan->start(threaded);
	_set_frame_connected(true);
}

void DataTableView::_scan_finished(const Ref<DataTableViewScan> &p_scan) {
	if (p_scan != scan) {
		return; // Cancelled or replaced.
	}
	const Ref<DataTableViewScan> done = scan;
	if (done->error == OK && reader.is_valid() && reader->is_file_changed()) {
		done->error = ERR_FILE_CORRUPT; // The scan may have read another file than the pages.
	}
	scan.unref();
	_set_frame_connected(false);
	if (done->error != OK) {
		ERR_PRINT(vformat("Cannot read \"%s\": %s.", path, error_names[done->error]));
	}
	if (done->kind == DataTableViewScan::KIND_INDEX) {
		source_rows = int32_t(MIN(done->rows, int64_t(INT32_MAX)));
		next_row_id = source_rows;
		if (done->error != OK) {
			error_message = done->error_message;
			// The rows before the broken one stay and can be paged; nothing is sorted, edited or saved from them.
			_fill_page(true);
			_set_state(STATE_ERROR);
			return;
		}
		// This reader has seen every column and the types of all cells.
		if (done->reader->has_unnamed_column() && (reader.is_null() || !reader->has_unnamed_column())) {
			done->reader->warn_unnamed_column(); // The page reader has not come to these rows, so it has not warned.
		}
		reader = done->reader;
		reader->release_file();
		_sync_reader_columns();
		_apply_view_after_index(true);
		return;
	}
	if (done->error == OK) {
		_data_table_view_assign(view_ids, done->result);
		identity = false;
		_commit_spec();
		page = 0;
	} else {
		_restore_spec(); // The rows stay those of the sort and filter before the scan.
	}
	page = CLAMP(page, 0, get_page_count() - 1);
	_fetch();
	_set_state(STATE_READY);
}

// The file is indexed (after open() or save()): the unsorted file, then the scan of the sort and filter that are set.
// `p_keep_page`: the page was read while the file was indexed, it is only filled again when that changes something.
Error DataTableView::_apply_view_after_index(bool p_keep_page) {
	identity = true;
	view_ids.clear();
	if (!p_keep_page) {
		page = 0;
	}
	committed = ViewSpec();
	const Error err = _fetch(p_keep_page);
	if (sort_column >= 0 || !filter_text.is_empty()) {
		_start_view_scan();
	} else {
		_set_state(STATE_READY);
	}
	return err;
}

int DataTableView::get_row_count() const {
	return identity ? source_rows : int(view_ids.size());
}

int DataTableView::get_page_count() const {
	return MAX(1, (get_row_count() + page_size - 1) / page_size);
}

void DataTableView::set_page_size(int p_size) {
	ERR_FAIL_COND(p_size < 1);
	if (p_size == page_size) {
		return;
	}
	// The page that shows the same first row.
	const int first_row = page * page_size;
	page_size = p_size;
	page = CLAMP(first_row / page_size, 0, get_page_count() - 1);
	if (state != STATE_CLOSED) {
		_fetch();
	}
}

void DataTableView::set_page(int p_page) {
	ERR_FAIL_COND_MSG(p_page < 0 || p_page >= get_page_count(), vformat("The page %d does not exist, the view has %d pages.", p_page, get_page_count()));
	if (p_page == page) {
		return;
	}
	page = p_page;
	if (state != STATE_CLOSED) {
		_fetch();
	}
}

int32_t DataTableView::_get_id(int p_view_row) const {
	return identity ? p_view_row : view_ids[p_view_row];
}

int DataTableView::get_row_id(int p_page_row) const {
	const int row = page * page_size + p_page_row;
	if (p_page_row < 0 || p_page_row >= page_size || row >= get_row_count()) {
		return -1;
	}
	return _get_id(row);
}

int DataTableView::_find_page_row(int32_t p_id) const {
	const int first = page * page_size;
	const int last = MIN(get_row_count(), first + page_size);
	for (int row = first; row < last; row++) {
		if (_get_id(row) == p_id) {
			return row - first;
		}
	}
	return -1;
}

// The columns the reader knows: at once for a CSV header or a binary file, for JSON records only once rows were read (the
// indexing pass has read them all). Columns that appear later are added by _sync_columns() from the rows of a page.
void DataTableView::_sync_reader_columns() {
	if (reader.is_null() || table.is_null()) {
		return;
	}
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_valid() && column->get_name() != StringName() && table->find_column(column->get_name()) == -1) {
			table->add_column(column->get_name(), column->get_value_type());
		}
	}
	_sync_key_column();
}

// The key column a file of a dictionary of records declares: the saved file stays a dictionary of records.
void DataTableView::_sync_key_column() {
	if (reader.is_null() || table.is_null() || table->get_key_column() != StringName()) {
		return;
	}
	const StringName key = reader->get_key_column();
	const int column = key != StringName() ? table->find_column(key) : -1;
	if (column != -1 && DataTable::is_key_type(table->get_column_type(column))) {
		table->set_key_column(key);
	}
}

void DataTableView::_sync_columns() {
	for (int i = 0; i < scratch->get_column_count(); i++) {
		const StringName name = scratch->get_column_name(i);
		const int column = table->find_column(name);
		if (column == -1) {
			table->add_column(name, scratch->get_column_type(i));
		} else if (table->get_column_type(column) != scratch->get_column_type(i) && scratch->get_row_count() > 0) {
			// Also back to any type (NIL): the first rows can have one type and a later one another.
			table->set_column_type(column, scratch->get_column_type(i));
		}
	}
	_sync_key_column();
}

// Whether the table has the columns of `scratch` with the same types.
bool DataTableView::_has_scratch_columns() const {
	for (int i = 0; i < scratch->get_column_count(); i++) {
		const int column = table->find_column(scratch->get_column_name(i));
		if (column == -1 || table->get_column_type(column) != scratch->get_column_type(i)) {
			return false;
		}
	}
	return true;
}

// Reads the rows of the page into the table. `p_keep_same`: the table holds rows of this page already and stays untouched
// (the selection of a grid too) when the page has no more rows and no other types. A layout is shared by both tables: their
// types cannot be compared then.
Error DataTableView::_fetch(bool p_keep_same) {
	ERR_FAIL_COND_V(table.is_null(), ERR_UNCONFIGURED);
	if (!p_keep_same) {
		table->clear_rows();
	}
	scratch->clear_rows();
	const Error lost = _open_lost_reader(); // Another program had the file for a moment.
	if (lost != OK) {
		table->clear_rows();
		return lost;
	}
	const int rows = get_row_count();
	const int first = page * page_size;
	const int last = MIN(rows, first + page_size);
	if (first >= last) {
		table->clear_rows();
		return OK;
	}
	LocalVector<int32_t> page_ids;
	LocalVector<int32_t> sources; // The ids of the file, ascending: read forward in runs.
	for (int row = first; row < last; row++) {
		const int32_t id = _get_id(row);
		page_ids.push_back(id);
		if (id < source_rows) {
			sources.push_back(id);
		}
	}
	if (sources.size() > 1) {
		SortArray<int32_t> sorter;
		sorter.sort(sources.ptr(), sources.size());
	}
	Error result = OK;
	uint32_t i = 0;
	while (i < sources.size() && result == OK) {
		uint32_t j = i;
		while (j + 1 < sources.size() && sources[j + 1] == sources[j] + 1) {
			j++;
		}
		result = reader->seek_row(sources[i]);
		if (result == OK) {
			const int count = int(j - i + 1);
			const int before = scratch->get_row_count();
			result = reader->read_rows(scratch, count);
			if (result == ERR_FILE_EOF && scratch->get_row_count() - before == count) {
				result = OK;
			}
			ERR_BREAK_MSG(scratch->get_row_count() - before != count, "The file ended before the page.");
		}
		i = j + 1;
	}
	reader->release_file();
	if (result == OK && p_keep_same && layout.is_null() && table->get_row_count() == last - first && _has_scratch_columns()) {
		return OK;
	}
	table->clear_rows();
	if (result != OK) {
		error_message = reader->get_error_message();
		ERR_PRINT(vformat("Cannot read the page of \"%s\": %s.", path, error_names[result]));
		_replace_failed_reader();
		return result;
	}
	if (changes.columns.is_empty()) {
		_sync_columns();
	}
	TypedArray<Dictionary> page_rows;
	for (const int32_t id : page_ids) {
		Dictionary values;
		if (id < source_rows) {
			// The rows of `scratch` are the sorted ids.
			int low = 0;
			int high = sources.size() - 1;
			while (low < high) {
				const int middle = (low + high) / 2;
				if (sources[middle] < id) {
					low = middle + 1;
				} else {
					high = middle;
				}
			}
			values = scratch->get_row(low);
		}
		page_rows.push_back(_apply_changes(id, values));
	}
	table->add_rows(page_rows);
	return OK;
}

void DataTableView::_materialize() {
	if (!identity) {
		return;
	}
	view_ids.resize(source_rows);
	for (int32_t i = 0; i < source_rows; i++) {
		view_ids[i] = i;
	}
	identity = false;
}

void DataTableView::_file_order(LocalVector<int32_t> &r_order) const {
	r_order.clear();
	LocalVector<Vector2i> placed;
	_data_table_view_inserted_order(source_rows, changes, placed);
	uint32_t next = 0;
	for (int32_t id = 0; id < source_rows; id++) {
		while (next < placed.size() && placed[next].x <= id) {
			r_order.push_back(placed[next++].y);
		}
		if (!changes.removed.has(id)) {
			r_order.push_back(id);
		}
	}
	for (; next < placed.size(); next++) {
		r_order.push_back(placed[next].y);
	}
}

void DataTableView::_rebuild_view() {
	if (scan.is_valid()) {
		scan->cancel();
		scan.unref();
		_set_frame_connected(false);
	}
	if (sort_column < 0 && filter_text.is_empty()) {
		if (changes.is_empty()) {
			identity = true;
			view_ids.clear();
		} else {
			_file_order(view_ids);
			identity = false;
		}
		page = 0;
		_commit_spec();
		_fetch();
		_set_state(STATE_READY);
		return;
	}
	// The page and the rows stay those of the last finished scan until this one ends or is cancelled.
	_start_view_scan();
}

Error DataTableView::sort(int p_column, DataTable::SortOrder p_order) {
	ERR_FAIL_COND_V(state == STATE_CLOSED, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(state == STATE_ERROR, ERR_UNAVAILABLE);
	if (state == STATE_INDEXING || saving) {
		return ERR_BUSY; // Before the column: not all of them may be known yet.
	}
	ERR_FAIL_COND_V(p_column < -1 || p_column >= table->get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	sort_column = p_column;
	sort_order = p_order;
	_rebuild_view();
	return OK;
}

Error DataTableView::filter(const String &p_text, int p_column, bool p_case_sensitive) {
	ERR_FAIL_COND_V(state == STATE_CLOSED, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(state == STATE_ERROR, ERR_UNAVAILABLE);
	if (state == STATE_INDEXING || saving) {
		return ERR_BUSY; // Before the column: not all of them may be known yet.
	}
	ERR_FAIL_COND_V(p_column < -1 || p_column >= table->get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	filter_text = p_text;
	filter_column = p_column;
	filter_case_sensitive = p_case_sensitive;
	_rebuild_view();
	return OK;
}

Error DataTableView::_check_editable() const {
	if (state == STATE_CLOSED) {
		return ERR_UNCONFIGURED;
	}
	if (state == STATE_ERROR) {
		return ERR_UNAVAILABLE;
	}
	if (read_only && !keep_changes) {
		ERR_PRINT(vformat("\"%s\" is a text file opened in pages: it is read-only, because no writer keeps its text. Raise filesystem/data_tables/memory_budget_mb to edit it, or read it with its Deserializer and write it with its Serializer.", path));
		return ERR_UNAVAILABLE;
	}
	return state == STATE_READY && !saving ? OK : ERR_BUSY;
}

Error DataTableView::set_row_cell(int p_row_id, int p_column, const Variant &p_value, bool p_present) {
	const Error err = _check_editable();
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V(p_row_id < 0 || p_row_id >= next_row_id, ERR_PARAMETER_RANGE_ERROR);
	ERR_FAIL_INDEX_V(p_column, table->get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	DataTableChanges::Cell cell;
	cell.value = p_value;
	cell.present = p_present;
	if (keep_changes && p_present && !_data_table_view_convert(table->get_column_type(p_column), p_value, cell.value)) {
		return ERR_INVALID_DATA; // The caller writes the file later: a value that does not fit would be gone without a word.
	}
	changes.cells[p_row_id][changes.get_column_id(p_column)] = cell;
	const int page_row = _find_page_row(p_row_id);
	if (page_row >= 0) {
		if (p_present) {
			table->set_cell(page_row, p_column, p_value);
		} else {
			table->erase_cell(page_row, p_column);
		}
	}
	return OK;
}

Error DataTableView::set_cell(int p_page_row, int p_column, const Variant &p_value) {
	const int id = get_row_id(p_page_row);
	ERR_FAIL_COND_V(id < 0, ERR_PARAMETER_RANGE_ERROR);
	return set_row_cell(id, p_column, p_value, true);
}

Error DataTableView::erase_cell(int p_page_row, int p_column) {
	const int id = get_row_id(p_page_row);
	ERR_FAIL_COND_V(id < 0, ERR_PARAMETER_RANGE_ERROR);
	return set_row_cell(id, p_column, Variant(), false);
}

int DataTableView::insert_row_at(int p_view_row, const Dictionary &p_values) {
	if (_check_editable() != OK) {
		return -1;
	}
	ERR_FAIL_COND_V_MSG(next_row_id == INT32_MAX, -1, "Too many rows.");
	const int rows = get_row_count();
	const int view_row = CLAMP(p_view_row, 0, rows);
	_materialize();
	DataTableChanges::Inserted inserted;
	inserted.id = next_row_id++;
	inserted.before = view_row < rows ? view_ids[view_row] : -1;
	changes.inserted.push_back(inserted);
	HashMap<int, DataTableChanges::Cell> &cells = changes.cells[inserted.id];
	for (const KeyValue<Variant, Variant> &entry : p_values) {
		const int column = table->find_column(StringName(entry.key));
		if (column != -1) {
			DataTableChanges::Cell cell;
			cell.value = entry.value;
			cells[changes.get_column_id(column)] = cell;
		}
	}
	view_ids.insert(view_row, inserted.id);
	page = CLAMP(view_row / page_size, 0, get_page_count() - 1);
	_fetch();
	return inserted.id;
}

int DataTableView::insert_row(int p_page_row, const Dictionary &p_values) {
	ERR_FAIL_COND_V(p_page_row < 0 || p_page_row > page_size, -1);
	return insert_row_at(page * page_size + p_page_row, p_values);
}

PackedInt32Array DataTableView::remove_rows(const PackedInt32Array &p_page_rows) {
	PackedInt32Array ids;
	for (const int page_row : p_page_rows) {
		ids.push_back(get_row_id(page_row));
	}
	return remove_row_ids(ids);
}

PackedInt32Array DataTableView::remove_row_ids(const PackedInt32Array &p_row_ids) {
	PackedInt32Array removed_ids;
	if (_check_editable() != OK) {
		return removed_ids;
	}
	HashSet<int32_t> gone;
	for (const int id : p_row_ids) {
		if (id >= 0 && id < next_row_id && !changes.removed.has(id) && !gone.has(id)) {
			gone.insert(id);
			removed_ids.push_back(id);
		}
	}
	if (gone.is_empty()) {
		return removed_ids;
	}
	_materialize();
	uint32_t kept = 0;
	for (uint32_t i = 0; i < view_ids.size(); i++) {
		if (!gone.has(view_ids[i])) {
			view_ids[kept++] = view_ids[i];
		}
	}
	view_ids.resize(kept);
	for (const int32_t id : gone) {
		changes.removed.insert(id);
	}
	page = CLAMP(page, 0, get_page_count() - 1);
	_fetch();
	return removed_ids;
}

Error DataTableView::restore_rows(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_view_rows) {
	const Error err = _check_editable();
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V(p_row_ids.size() != p_view_rows.size(), ERR_INVALID_PARAMETER);
	// Only rows that are removed come back, each once.
	LocalVector<int32_t> back_ids;
	LocalVector<int32_t> back_rows;
	for (int i = 0; i < p_row_ids.size(); i++) {
		if (changes.removed.has(p_row_ids[i])) {
			changes.removed.erase(p_row_ids[i]);
			back_ids.push_back(p_row_ids[i]);
			back_rows.push_back(p_view_rows[i]);
		}
	}
	if (back_ids.is_empty()) {
		return OK;
	}
	_materialize();
	// One merge pass: the row ids go to strictly rising view rows (as if inserted one after the other, top to bottom).
	const uint32_t old_count = view_ids.size();
	const uint32_t total = old_count + back_ids.size();
	LocalVector<int64_t> targets;
	for (uint32_t k = 0; k < back_ids.size(); k++) {
		const int64_t wanted_row = CLAMP(int64_t(back_rows[k]), int64_t(0), int64_t(old_count + k));
		targets.push_back(k == 0 ? wanted_row : MAX(wanted_row, targets[k - 1] + 1));
	}
	LocalVector<int32_t> merged;
	merged.resize(total);
	uint32_t next = 0;
	uint32_t from = 0;
	for (uint32_t position = 0; position < total; position++) {
		if (next < back_ids.size() && int64_t(position) == targets[next]) {
			merged[position] = back_ids[next++];
		} else {
			merged[position] = view_ids[from++];
		}
	}
	_data_table_view_assign(view_ids, merged);
	_fetch();
	return OK;
}

int DataTableView::find_view_row(int p_row_id) const {
	if (identity) {
		return p_row_id >= 0 && p_row_id < source_rows ? p_row_id : -1;
	}
	for (uint32_t i = 0; i < view_ids.size(); i++) {
		if (view_ids[i] == p_row_id) {
			return int(i);
		}
	}
	return -1;
}

PackedInt32Array DataTableView::find_view_rows(const PackedInt32Array &p_row_ids) const {
	PackedInt32Array rows;
	rows.resize(p_row_ids.size());
	rows.fill(-1);
	if (identity) {
		for (int i = 0; i < p_row_ids.size(); i++) {
			rows.write[i] = p_row_ids[i] >= 0 && p_row_ids[i] < source_rows ? p_row_ids[i] : -1;
		}
		return rows;
	}
	HashMap<int32_t, int> wanted;
	for (int i = 0; i < p_row_ids.size(); i++) {
		wanted[p_row_ids[i]] = i;
	}
	for (uint32_t i = 0; i < view_ids.size() && !wanted.is_empty(); i++) {
		const HashMap<int32_t, int>::Iterator found = wanted.find(view_ids[i]);
		if (found) {
			rows.write[found->value] = int(i);
			wanted.remove(found);
		}
	}
	return rows;
}

Dictionary DataTableView::_apply_changes(int32_t p_id, const Dictionary &p_source) const {
	const HashMap<int, DataTableChanges::Cell> *edits = changes.cells.getptr(p_id);
	if (!changes.columns.is_empty()) {
		Dictionary row;
		for (const ChangedColumn &column : changes.columns) {
			const DataTableChanges::Cell *edit = edits ? edits->getptr(column.id) : nullptr;
			Variant raw;
			if (edit) {
				if (!edit->present) {
					continue;
				}
				raw = edit->value;
			} else if (column.id < (int32_t)source_columns.size() && p_source.has(source_columns[column.id].name)) {
				raw = p_source[source_columns[column.id].name];
			} else {
				continue;
			}
			Variant value;
			if (_data_table_view_convert(Variant::Type(column.value_type), raw, value)) {
				row[column.name] = value;
			}
		}
		return row;
	}
	Dictionary values = p_source;
	if (edits) {
		for (const KeyValue<int, DataTableChanges::Cell> &edit : *edits) {
			if (edit.key >= 0 && edit.key < table->get_column_count()) {
				if (edit.value.present) {
					values[table->get_column_name(edit.key)] = edit.value.value;
				} else {
					values.erase(table->get_column_name(edit.key));
				}
			}
		}
	}
	return values;
}

Error DataTableView::read_row_values(int p_row_id, Dictionary &r_values) {
	r_values = Dictionary();
	ERR_FAIL_COND_V(state == STATE_INDEXING || state == STATE_CLOSED || state == STATE_ERROR, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_row_id < 0 || p_row_id >= next_row_id, ERR_PARAMETER_RANGE_ERROR);
	Dictionary source;
	if (p_row_id < source_rows) {
		Error err = _open_lost_reader();
		if (err != OK) {
			return err;
		}
		err = reader->seek_row(p_row_id);
		if (err == OK) {
			source = reader->read_row();
			// A row without a cell is empty too: only a row that was read moves the reader on.
			err = reader->get_row_index() == p_row_id + 1 ? OK : ERR_FILE_CANT_READ;
		}
		reader->release_file();
		if (err != OK) {
			_replace_failed_reader();
			return err;
		}
	}
	r_values = _apply_changes(p_row_id, source);
	return OK;
}

Dictionary DataTableView::get_row_values(int p_row_id) {
	Dictionary values;
	read_row_values(p_row_id, values);
	return values;
}

// The rows of a save are written in file order; the source is read forward once.
class DataTableViewSaveSource : public DataTableRowSource {
	const DataTable &table;
	const DataTableChanges &changes;
	const LocalVector<int32_t> &order;
	String path;
	Ref<DataLayout> layout;
	int32_t source_rows = 0;
	LocalVector<StringName> names;
	// Read forward as the writer asks for the rows (get_cell() is const).
	mutable Ref<DataTableReader> reader;
	mutable LocalVector<int> column_map;
	mutable uint32_t mapped_columns = 0; // The reader columns column_map was made for (the cursor adds them while it reads).
	mutable int64_t next_row = 0; // The row the reader reads next.
	mutable int32_t current_id = -1;
	mutable const LocalVector<Variant> *cells = nullptr;
	mutable const LocalVector<uint8_t> *present = nullptr;

	void _load_source(int32_t p_id) const {
		if (current_id == p_id && cells != nullptr) {
			return;
		}
		cells = nullptr;
		current_id = -1;
		if (reader.is_null() || p_id < next_row) {
			reader.instantiate();
			reader->set_warnings_enabled(false);
			if (reader->open(path, layout) != OK) {
				reader.unref();
				return;
			}
			column_map.clear();
			mapped_columns = 0;
			next_row = 0;
		}
		if (p_id - next_row > 64) {
			if (reader->seek_row(p_id) != OK) {
				return;
			}
			next_row = p_id;
		}
		while (next_row <= p_id) {
			if (reader->read_row_cells(cells, present) != OK) {
				cells = nullptr;
				return;
			}
			next_row++;
		}
		if (cells->size() != mapped_columns) {
			mapped_columns = cells->size();
			_data_table_view_map_columns(reader, names, column_map);
		}
		current_id = p_id;
	}

public:
	virtual int get_column_count() const override { return table.get_column_count(); }
	virtual StringName get_column_name(int p_column) const override { return table.get_column_name(p_column); }
	virtual Variant::Type get_column_type(int p_column) const override { return table.get_column_type(p_column); }
	virtual int get_row_count() const override { return order.size(); }
	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		const int32_t id = order[p_row];
		const HashMap<int, DataTableChanges::Cell> *row = changes.cells.getptr(id);
		const DataTableChanges::Cell *edit = row ? row->getptr(p_column) : nullptr;
		if (edit) {
			if (edit->present) {
				r_value = edit->value;
			}
			return edit->present;
		}
		if (id >= source_rows) {
			return false;
		}
		_load_source(id);
		const int reader_column = p_column < (int)column_map.size() ? column_map[p_column] : -1;
		if (cells == nullptr || reader_column < 0 || reader_column >= (int)cells->size() || !(*present)[reader_column]) {
			return false;
		}
		return _data_table_view_convert(table.get_column_type(p_column), (*cells)[reader_column], r_value);
	}

	DataTableViewSaveSource(const DataTable &p_table, const DataTableChanges &p_changes, const LocalVector<int32_t> &p_order, const String &p_path, int32_t p_source_rows) :
			table(p_table), changes(p_changes), order(p_order), path(p_path), source_rows(p_source_rows) {
		for (int i = 0; i < p_table.get_column_count(); i++) {
			names.push_back(p_table.get_column_name(i));
		}
	}
};

void DataTableView::_compute_remap(const LocalVector<int32_t> &p_order, DataTableRowRemap &r_remap) const {
	r_remap.source_rows = source_rows;
	for (const int32_t id : changes.removed) {
		if (id < source_rows) {
			r_remap.removed.push_back(id);
		}
	}
	if (r_remap.removed.size() > 1) {
		SortArray<int32_t> sorter;
		sorter.sort(r_remap.removed.ptr(), r_remap.removed.size());
	}
	HashMap<int32_t, int32_t> before_of;
	for (const DataTableChanges::Inserted &inserted : changes.inserted) {
		before_of[inserted.id] = inserted.before;
	}
	for (const DataTableChanges::Inserted &inserted : changes.inserted) {
		if (changes.removed.has(inserted.id)) {
			continue;
		}
		// The source row the inserted row ends up before.
		int32_t successor = inserted.before;
		while (successor >= source_rows) {
			successor = before_of[successor];
		}
		r_remap.successors.push_back(successor < 0 ? source_rows : successor);
	}
	if (r_remap.successors.size() > 1) {
		SortArray<int32_t> sorter;
		sorter.sort(r_remap.successors.ptr(), r_remap.successors.size());
	}
	for (uint32_t i = 0; i < p_order.size(); i++) {
		if (p_order[i] >= source_rows) {
			r_remap.inserted[p_order[i]] = int32_t(i);
		}
	}
}

// Puts the saved file in place of the file: the old file is moved aside first and moved back when the new one cannot be moved,
// so a failure never loses it (the rename of Windows removes an existing target before it moves).
static Error _data_table_view_replace(const String &p_path, const String &p_temp) {
	const String backup = p_temp + ".bak";
	DirAccess::remove_absolute(backup);
	if (DirAccess::rename_absolute(p_path, backup) != OK) {
		return ERR_FILE_CANT_WRITE;
	}
	if (DirAccess::rename_absolute(p_temp, p_path) != OK) {
		DirAccess::rename_absolute(backup, p_path);
		return ERR_FILE_CANT_WRITE;
	}
	DirAccess::remove_absolute(backup);
	return OK;
}

Error DataTableView::save() {
	const Error check = _check_editable();
	if (check != OK) {
		return check;
	}
	if (read_only) {
		return ERR_UNAVAILABLE; // The one who keeps the changes writes the file.
	}
	if (changes.is_empty()) {
		return OK;
	}
	LocalVector<int32_t> order;
	_file_order(order);
	// Next to the file, hidden from the file system scan of the editor (a name with a leading dot).
	const String temp_path = path.get_base_dir().path_join("." + path.get_file().get_basename() + ".view-save." + path.get_extension());
	Error err = OK;
	{
		DataTableViewSaveSource source(*table.ptr(), changes, order, path, source_rows);
		err = table->save_rows(source, temp_path);
	}
	if (err != OK) {
		DirAccess::remove_absolute(temp_path);
		DirAccess::remove_absolute(temp_path + ".tmp");
		return err;
	}
	// Windows cannot replace a file that is open: the page reader closes first.
	reader.unref();
	err = _data_table_view_replace(path, temp_path);
	if (err != OK) {
		DirAccess::remove_absolute(temp_path);
	}
	const Error reopen = _open_reader();
	if (reopen != OK) {
		close();
		return reopen;
	}
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot replace \"%s\" with the saved file; the edits stay.", path));
	return _reopen_saved(order);
}

// The reader is open on the saved file: the row ids are renumbered, the edits are gone.
Error DataTableView::_reopen_saved(const LocalVector<int32_t> &p_order) {
	DataTableRowRemap remap;
	_compute_remap(p_order, remap);
	remaps.push_back(remap);
	generation++;
	changes.clear();
	source_columns.clear();
	next_column_id = 0;
	source_rows = int32_t(MIN(int64_t(p_order.size()), int64_t(INT32_MAX)));
	next_row_id = source_rows;
	_sync_reader_columns();
	const int64_t count = reader->get_row_count();
	if (count >= 0) {
		source_rows = int32_t(count);
		next_row_id = source_rows;
		return _apply_view_after_index(); // The sort and the filter stay: they are applied to the saved file.
	}
	table->clear_rows(); // The rows of the old page: the first page of the saved file is read again.
	_start_index();
	return OK;
}

Error DataTableView::set_keep_changes(bool p_enable) {
	ERR_FAIL_COND_V(state == STATE_CLOSED, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_enable && (!read_only || layout.is_valid()), ERR_UNAVAILABLE);
	ERR_FAIL_COND_V(!p_enable && is_modified(), ERR_BUSY);
	keep_changes = p_enable;
	return OK;
}

LocalVector<ChangedColumn> DataTableView::get_changed_columns() const {
	LocalVector<ChangedColumn> list;
	if (!changes.columns.is_empty()) {
		list = changes.columns;
		return list;
	}
	for (int i = 0; table.is_valid() && i < table->get_column_count(); i++) {
		list.push_back({ table->get_column_name(i), i, uint8_t(table->get_column_type(i)) });
	}
	return list;
}

int32_t DataTableView::make_column_id() {
	ERR_FAIL_COND_V(table.is_null(), -1);
	if (next_column_id == 0) {
		next_column_id = source_columns.is_empty() ? table->get_column_count() : int32_t(source_columns.size());
	}
	return next_column_id++;
}

Error DataTableView::set_changed_columns(const LocalVector<ChangedColumn> &p_columns) {
	const Error err = _check_editable();
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V(!keep_changes, ERR_UNAVAILABLE);
	HashSet<StringName> names;
	HashMap<int32_t, int> places;
	for (uint32_t i = 0; i < p_columns.size(); i++) {
		const ChangedColumn &column = p_columns[i];
		if (column.name == StringName() || column.id < 0 || !DataTable::is_data_type(Variant::Type(column.value_type))) {
			return ERR_INVALID_PARAMETER;
		}
		if (names.has(column.name) || places.has(column.id)) {
			return ERR_ALREADY_EXISTS;
		}
		names.insert(column.name);
		places[column.id] = int(i);
	}
	const LocalVector<ChangedColumn> before = get_changed_columns();
	if (source_columns.is_empty()) {
		source_columns = before;
	}
	bool as_in_file = p_columns.size() == source_columns.size();
	for (uint32_t i = 0; as_in_file && i < p_columns.size(); i++) {
		as_in_file = p_columns[i].id == int32_t(i) && p_columns[i].name == source_columns[i].name && p_columns[i].value_type == source_columns[i].value_type;
	}
	changes.columns.clear();
	if (!as_in_file) {
		changes.columns = p_columns;
	}

	table->clear_rows();
	TypedArray<DataLayoutColumn> fields;
	for (const ChangedColumn &column : p_columns) {
		Ref<DataLayoutColumn> field;
		field.instantiate();
		field->set_name(column.name);
		field->set_value_type(Variant::Type(column.value_type));
		fields.push_back(field);
	}
	table->set_columns(fields);

	// The sort and the filter move with their column. Without it the rows are chosen again.
	const auto new_place = [&](int p_column) {
		const int *place = p_column >= 0 && p_column < (int)before.size() ? places.getptr(before[p_column].id) : nullptr;
		return place ? *place : -1;
	};
	const int new_sort = new_place(sort_column);
	const int new_filter = new_place(filter_column);
	const bool lost = (sort_column >= 0 && new_sort < 0) || (filter_column >= 0 && new_filter < 0);
	if (filter_column >= 0 && new_filter < 0) {
		filter_text = String();
	}
	sort_column = new_sort;
	filter_column = new_filter;
	_commit_spec();
	if (lost) {
		_rebuild_view();
		return OK;
	}
	return _fetch();
}

Array DataTableView::get_cell_changes(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_column_ids) const {
	ERR_FAIL_COND_V(p_row_ids.size() != p_column_ids.size(), Array());
	Array result;
	for (int i = 0; i < p_row_ids.size(); i++) {
		const HashMap<int, DataTableChanges::Cell> *cells = changes.cells.getptr(p_row_ids[i]);
		const DataTableChanges::Cell *cell = cells ? cells->getptr(p_column_ids[i]) : nullptr;
		Variant change;
		if (cell) {
			Array values;
			if (cell->present) {
				values.push_back(cell->value);
			}
			change = values;
		}
		result.push_back(change);
	}
	return result;
}

Error DataTableView::set_cell_changes(const PackedInt32Array &p_row_ids, const PackedInt32Array &p_column_ids, const Array &p_changes) {
	const Error err = _check_editable();
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V(p_row_ids.size() != p_column_ids.size() || p_row_ids.size() != p_changes.size(), ERR_INVALID_PARAMETER);
	HashMap<int32_t, int> places;
	const LocalVector<ChangedColumn> columns = get_changed_columns();
	for (uint32_t i = 0; i < columns.size(); i++) {
		places[columns[i].id] = int(i);
	}
	LocalVector<Variant> values;
	for (int i = 0; i < p_changes.size(); i++) {
		const int *place = places.getptr(p_column_ids[i]);
		ERR_FAIL_COND_V(p_row_ids[i] < 0 || p_row_ids[i] >= next_row_id || !place, ERR_PARAMETER_RANGE_ERROR);
		Variant value;
		if (p_changes[i].get_type() == Variant::ARRAY) {
			const Array change = p_changes[i];
			if (!change.is_empty() && !_data_table_view_convert(table->get_column_type(*place), change[0], value)) {
				return ERR_INVALID_DATA;
			}
		}
		values.push_back(value);
	}
	bool reads_file = false; // A cell gets the value of the file back.
	for (int i = 0; i < p_changes.size(); i++) {
		const int32_t id = p_row_ids[i];
		if (p_changes[i].get_type() != Variant::ARRAY) {
			HashMap<int, DataTableChanges::Cell> *cells = changes.cells.getptr(id);
			if (cells) {
				cells->erase(p_column_ids[i]);
				if (cells->is_empty()) {
					changes.cells.erase(id);
				}
			}
			reads_file = true;
			continue;
		}
		DataTableChanges::Cell cell;
		cell.value = values[i];
		cell.present = !Array(p_changes[i]).is_empty();
		changes.cells[id][p_column_ids[i]] = cell;
		const int page_row = _find_page_row(id);
		if (page_row >= 0 && cell.present) {
			table->set_cell(page_row, places[p_column_ids[i]], cell.value);
		} else if (page_row >= 0) {
			table->erase_cell(page_row, places[p_column_ids[i]]);
		}
	}
	return reads_file ? _fetch() : OK;
}

Error DataTableView::begin_save(LocalVector<int32_t> &r_order) {
	const Error err = _check_editable();
	if (err != OK) {
		return err;
	}
	ERR_FAIL_COND_V(!keep_changes, ERR_UNAVAILABLE);
	_file_order(r_order);
	saving = true;
	return OK;
}

Error DataTableView::end_save(bool p_saved, const LocalVector<int32_t> &p_order) {
	ERR_FAIL_COND_V(!saving, ERR_UNCONFIGURED);
	saving = false;
	if (reader.is_null() || p_saved) {
		const Error err = _open_reader();
		if (err != OK) {
			if (p_saved) {
				close(); // As save(): the rows of the old file are gone.
			}
			return err;
		}
	}
	if (!p_saved) {
		return OK;
	}
	// The columns of the saved file, with the types it stores.
	table->clear_rows();
	table->set_columns(TypedArray<DataLayoutColumn>());
	scratch.instantiate();
	return _reopen_saved(p_order);
}

int DataTableView::translate_row_id(int p_row_id, int p_generation) const {
	int32_t current = p_row_id;
	int g = p_generation;
	const int base = generation - int(remaps.size());
	while (g < generation) {
		const uint64_t *alias = aliases.getptr((uint64_t(g) << 32) | uint32_t(current));
		if (alias && int(*alias >> 32) > g) {
			g = int(*alias >> 32);
			current = int32_t(*alias & 0xffffffff);
			continue;
		}
		if (g < base) {
			return -1;
		}
		current = remaps[g - base].translate(current);
		if (current < 0) {
			return -1;
		}
		g++;
	}
	return current;
}

void DataTableView::register_row_alias(int p_row_id, int p_generation, int p_new_id) {
	aliases[(uint64_t(p_generation) << 32) | uint32_t(p_row_id)] = (uint64_t(generation) << 32) | uint32_t(p_new_id);
}

void DataTableView::clear_history() {
	remaps.clear();
	aliases.clear();
}

DataTableView::~DataTableView() {
	close();
}

void DataTableView::_bind_methods() {
	ClassDB::bind_static_method("DataTableView", D_METHOD("get_memory_budget"), &DataTableView::get_memory_budget);
	ClassDB::bind_static_method("DataTableView", D_METHOD("estimate_table_bytes", "path"), &DataTableView::estimate_table_bytes);
	ClassDB::bind_static_method("DataTableView", D_METHOD("is_pageable", "path"), &DataTableView::is_pageable);
	ClassDB::bind_static_method("DataTableView", D_METHOD("needs_view", "path"), &DataTableView::needs_view);

	ClassDB::bind_method(D_METHOD("is_read_only"), &DataTableView::is_read_only);
	ClassDB::bind_method(D_METHOD("open", "path", "layout"), &DataTableView::open, DEFVAL(Ref<DataLayout>()));
	ClassDB::bind_method(D_METHOD("close"), &DataTableView::close);
	ClassDB::bind_method(D_METHOD("get_path"), &DataTableView::get_path);
	ClassDB::bind_method(D_METHOD("get_state"), &DataTableView::get_state);
	ClassDB::bind_method(D_METHOD("is_loading"), &DataTableView::is_loading);
	ClassDB::bind_method(D_METHOD("get_progress"), &DataTableView::get_progress);
	ClassDB::bind_method(D_METHOD("cancel"), &DataTableView::cancel);
	ClassDB::bind_method(D_METHOD("get_table"), &DataTableView::get_table);

	ClassDB::bind_method(D_METHOD("set_page_size", "size"), &DataTableView::set_page_size);
	ClassDB::bind_method(D_METHOD("get_page_size"), &DataTableView::get_page_size);
	ClassDB::bind_method(D_METHOD("set_page", "page"), &DataTableView::set_page);
	ClassDB::bind_method(D_METHOD("get_page"), &DataTableView::get_page);
	ClassDB::bind_method(D_METHOD("get_page_count"), &DataTableView::get_page_count);
	ClassDB::bind_method(D_METHOD("get_row_count"), &DataTableView::get_row_count);
	ClassDB::bind_method(D_METHOD("get_row_id", "page_row"), &DataTableView::get_row_id);

	ClassDB::bind_method(D_METHOD("sort", "column", "order"), &DataTableView::sort, DEFVAL(DataTable::SORT_ORDER_ASCENDING));
	ClassDB::bind_method(D_METHOD("filter", "text", "column", "case_sensitive"), &DataTableView::filter, DEFVAL(FILTER_ALL_COLUMNS), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_sort_column"), &DataTableView::get_sort_column);
	ClassDB::bind_method(D_METHOD("get_sort_order"), &DataTableView::get_sort_order);
	ClassDB::bind_method(D_METHOD("get_filter_text"), &DataTableView::get_filter_text);

	ClassDB::bind_method(D_METHOD("set_cell", "page_row", "column", "value"), &DataTableView::set_cell);
	ClassDB::bind_method(D_METHOD("erase_cell", "page_row", "column"), &DataTableView::erase_cell);
	ClassDB::bind_method(D_METHOD("insert_row", "page_row", "values"), &DataTableView::insert_row, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("remove_rows", "page_rows"), &DataTableView::remove_rows);
	ClassDB::bind_method(D_METHOD("set_row_cell", "row_id", "column", "value", "present"), &DataTableView::set_row_cell, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("restore_rows", "row_ids", "view_rows"), &DataTableView::restore_rows);
	ClassDB::bind_method(D_METHOD("get_row_values", "row_id"), &DataTableView::get_row_values);
	ClassDB::bind_method(D_METHOD("find_view_row", "row_id"), &DataTableView::find_view_row);
	ClassDB::bind_method(D_METHOD("insert_row_at", "view_row", "values"), &DataTableView::insert_row_at);
	ClassDB::bind_method(D_METHOD("is_modified"), &DataTableView::is_modified);

	ClassDB::bind_method(D_METHOD("save"), &DataTableView::save);
	ClassDB::bind_method(D_METHOD("get_generation"), &DataTableView::get_generation);
	ClassDB::bind_method(D_METHOD("translate_row_id", "row_id", "generation"), &DataTableView::translate_row_id);
	ClassDB::bind_method(D_METHOD("register_row_alias", "row_id", "generation", "new_id"), &DataTableView::register_row_alias);
	ClassDB::bind_method(D_METHOD("clear_history"), &DataTableView::clear_history);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "page_size", PROPERTY_HINT_RANGE, "1,65536,1,or_greater"), "set_page_size", "get_page_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "page", PROPERTY_HINT_RANGE, "0,65536,1,or_greater"), "set_page", "get_page");

	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "Closed,Indexing,Ready,Scanning,Error")));
	ADD_SIGNAL(MethodInfo("progressed", PropertyInfo(Variant::FLOAT, "progress")));

	BIND_ENUM_CONSTANT(STATE_CLOSED);
	BIND_ENUM_CONSTANT(STATE_INDEXING);
	BIND_ENUM_CONSTANT(STATE_READY);
	BIND_ENUM_CONSTANT(STATE_SCANNING);
	BIND_ENUM_CONSTANT(STATE_ERROR);
	BIND_CONSTANT(FILTER_ALL_COLUMNS);
	BIND_CONSTANT(DEFAULT_PAGE_SIZE);
}
