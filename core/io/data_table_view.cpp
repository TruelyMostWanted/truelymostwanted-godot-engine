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
static bool _data_table_view_less(const Variant &p_a, const Variant &p_b) {
	Variant result;
	bool valid = false;
	Variant::evaluate(Variant::OP_LESS, p_a, p_b, result, valid);
	return valid ? result.booleanize() : p_a.get_type() < p_b.get_type();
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

// The order of the rows of a run of equal text keys, by their whole text.
struct DataTableViewTextOrder {
	const LocalVector<int32_t> *ids = nullptr;
	const HashMap<int32_t, String> *texts = nullptr;
	bool descending = false;

	bool operator()(int32_t p_a, int32_t p_b) const {
		const String *text_a = texts->getptr((*ids)[p_a]);
		const String *text_b = texts->getptr((*ids)[p_b]);
		const String empty;
		if (!text_a) {
			text_a = &empty;
		}
		if (!text_b) {
			text_b = &empty;
		}
		if (*text_a < *text_b) {
			return !descending;
		}
		if (*text_b < *text_a) {
			return descending;
		}
		return (*ids)[p_a] < (*ids)[p_b];
	}
};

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
	const TypedArray<DataTableColumn> reader_columns = p_reader->get_columns();
	r_map.resize(p_names.size());
	for (uint32_t i = 0; i < p_names.size(); i++) {
		r_map[i] = -1;
		for (int j = 0; j < reader_columns.size(); j++) {
			const Ref<DataTableColumn> column = reader_columns[j];
			if (column.is_valid() && column->get_column_name() == p_names[i]) {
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
	if (!changes.cells.is_empty()) {
		const HashMap<int, DataTableChanges::Cell> *row = changes.cells.getptr(p_id);
		const DataTableChanges::Cell *cell = row ? row->getptr(p_column) : nullptr;
		if (cell) {
			if (cell->present) {
				r_value = cell->value;
			}
			return cell->present;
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
	r_value = cells.values[p_row];
	return true;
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

void DataTableViewScan::_add_row(int32_t p_id, int p_row) {
	if (changes.removed.has(p_id)) {
		return;
	}
	if (!filter_text.is_empty() && !_matches(p_id, p_row)) {
		return;
	}
	ids.push_back(p_id);
	if (sort_column < 0) {
		return;
	}
	Variant raw;
	Variant value;
	bool has = _cell(p_id, sort_column, p_row, raw) && _data_table_view_convert(sort_type, raw, value);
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

void DataTableViewScan::_process_chunk() {
	if (kind == KIND_VIEW) {
		for (int row = 0; row < chunk.rows; row++) {
			_add_row(int32_t(rows + row), row);
		}
	}
	rows += chunk.rows;
	rows_done.set(rows);
}

void DataTableViewScan::_process_texts() {
	Variant raw;
	Variant value;
	for (int row = 0; row < chunk.rows; row++) {
		const int32_t id = int32_t(rows + row);
		if (wanted.has(id) && _cell(id, sort_column, row, raw) && _data_table_view_convert(sort_type, raw, value)) {
			texts[id] = String(value);
		}
	}
	rows += chunk.rows;
	rows_done.set(rows);
}

void DataTableViewScan::_add_inserted_rows() {
	for (const DataTableChanges::Inserted &inserted : changes.inserted) {
		_add_row(inserted.id, -1);
	}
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
			// Rows with equal keys and a text over 8 bytes may differ later in the text: their whole texts decide.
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
					for (int k = i; k <= j; k++) {
						wanted.insert(ids[order[k]]);
					}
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

void DataTableViewScan::_resolve_texts() {
	Variant value;
	Variant converted;
	for (const int32_t id : wanted) {
		if (id >= source_rows && _cell(id, sort_column, -1, value) && _data_table_view_convert(sort_type, value, converted)) {
			texts[id] = String(converted);
		}
	}
	for (const Vector2i &run : runs) {
		SortArray<int32_t, DataTableViewTextOrder> sorter;
		sorter.compare = { &ids, &texts, descending };
		sorter.sort(order.ptr() + run.x, run.y - run.x + 1);
	}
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
		_resolve_texts();
		_build_result();
		finished.set();
		return;
	}
	if (kind == KIND_VIEW) {
		_add_inserted_rows();
		if (sort_column >= 0) {
			_sort();
			if (!wanted.is_empty()) {
				// A second pass reads the whole texts of the rows that tie.
				second_pass = true;
				opened = false;
				reader.unref();
				return;
			}
		}
		_build_result();
	}
	finished.set();
}

Error DataTableViewScan::_open_reader() {
	reader.instantiate();
	return reader->open(path, options, schema);
}

void DataTableViewScan::_work(uint64_t p_usec) {
	if (finished.is_set()) {
		return;
	}
	if (cancelled.is_set()) {
		error = ERR_SKIP;
		finished.set();
		return;
	}
	if (!opened) {
		if (kind == KIND_VIEW || second_pass) {
			error = _open_reader();
			if (error != OK) {
				finished.set();
				return;
			}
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
		error = ERR_SKIP;
		finished.set();
	} else if (err == ERR_FILE_EOF) {
		_finish_reading();
	} else if (err != OK) {
		error = err;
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
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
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
	const int megabytes = GLOBAL_GET("application/data_tables/memory_budget_mb");
	return int64_t(MAX(megabytes, 0)) * 1024 * 1024;
}

int64_t DataTableView::estimate_table_bytes(const String &p_path, const Ref<SerializerOptions> &p_options) {
	if (!FileAccess::exists(p_path)) {
		return -1;
	}
	const bool binary = DataTable::get_format_from_path(p_path) == DataTable::FORMAT_BINARY;
	return FileAccess::get_size(p_path) * (binary ? BINARY_MEMORY_FACTOR : TEXT_MEMORY_FACTOR);
}

bool DataTableView::is_pageable(const String &p_path, const Ref<SerializerOptions> &p_options) {
	switch (DataTable::get_format_from_path(p_path)) {
		case DataTable::FORMAT_CSV:
		case DataTable::FORMAT_JSON:
			return true;
		case DataTable::FORMAT_BINARY:
			// The columns layout stores a column after the other: no row can be read alone.
			return p_options.is_null() || p_options->get_binary_layout() != SerializerOptions::TABLE_LAYOUT_COLUMNS;
		default:
			return false;
	}
}

bool DataTableView::needs_view(const String &p_path, const Ref<SerializerOptions> &p_options) {
	const int64_t budget = get_memory_budget();
	return budget > 0 && is_pageable(p_path, p_options) && estimate_table_bytes(p_path, p_options) > budget;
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
	if (scan.is_valid()) {
		emit_signal(SNAME("progressed"), get_progress());
	}
}

void DataTableView::step(uint64_t p_usec) {
	if (scan.is_valid() && !scan->threaded) {
		scan->step(p_usec);
	}
}

float DataTableView::get_progress() const {
	return scan.is_valid() ? scan->get_progress() : 1.0f;
}

Error DataTableView::_open_reader() {
	reader.instantiate();
	const Error err = reader->open(path, options, schema);
	if (err != OK) {
		reader.unref();
	}
	return err;
}

Error DataTableView::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema) {
	close();
	if (!FileAccess::exists(p_path)) {
		return ERR_FILE_NOT_FOUND;
	}
	if (DataTable::get_format_from_path(p_path) == DataTable::FORMAT_MAX) {
		return ERR_FILE_UNRECOGNIZED;
	}
	if (!is_pageable(p_path, p_options)) {
		return ERR_UNAVAILABLE;
	}
	path = p_path;
	options = p_options;
	schema = p_schema;
	table.instantiate();
	scratch.instantiate();
	if (schema.is_valid()) {
		table->set_schema(schema);
		scratch->set_schema(schema);
	}
	Error err = _open_reader();
	if (err != OK) {
		close();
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
		_set_state(STATE_READY);
		return _fetch();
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
	options.unref();
	schema.unref();
	path = String();
	source_rows = 0;
	next_row_id = 0;
	identity = true;
	view_ids.clear();
	sort_column = -1;
	filter_text = String();
	filter_column = FILTER_ALL_COLUMNS;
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
		scan->cancel();
		scan.unref();
		_set_frame_connected(false);
		_set_state(STATE_READY);
	}
}

void DataTableView::_start_index() {
	scan.instantiate();
	scan->kind = DataTableViewScan::KIND_INDEX;
	scan->view_id = get_instance_id();
	scan->path = path;
	scan->reader = reader;
	scan->file_size = FileAccess::get_size(path);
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
	scan->options = options;
	scan->schema = schema;
	scan->file_size = FileAccess::get_size(path);
	scan->column_count = table->get_column_count();
	for (int i = 0; i < scan->column_count; i++) {
		scan->table_names.push_back(table->get_column_name(i));
	}
	scan->sort_column = sort_column;
	scan->descending = sort_order == DataTable::SORT_ORDER_DESCENDING;
	scan->sort_type = sort_column >= 0 ? table->get_column_type(sort_column) : Variant::NIL;
	scan->filter_text = filter_text;
	scan->filter_column = filter_column;
	scan->filter_case_sensitive = filter_case_sensitive;
	scan->changes = changes;
	scan->source_rows = source_rows;
	_set_state(STATE_SCANNING);
	scan->start(threaded);
	_set_frame_connected(true);
}

void DataTableView::_scan_finished(const Ref<DataTableViewScan> &p_scan) {
	if (p_scan != scan) {
		return; // Cancelled or replaced.
	}
	const Ref<DataTableViewScan> done = scan;
	scan.unref();
	_set_frame_connected(false);
	if (done->error != OK) {
		ERR_PRINT(vformat("Cannot read \"%s\": %s.", path, error_names[done->error]));
	}
	if (done->kind == DataTableViewScan::KIND_INDEX) {
		source_rows = int32_t(MIN(done->rows, int64_t(INT32_MAX)));
		next_row_id = source_rows;
	} else if (done->error == OK) {
		_data_table_view_assign(view_ids, done->result);
		identity = false;
	}
	page = CLAMP(page, 0, get_page_count() - 1);
	if (done->kind == DataTableViewScan::KIND_INDEX) {
		_sync_reader_columns();
	}
	_set_state(STATE_READY);
	_fetch();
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
	if (state == STATE_READY || state == STATE_SCANNING) {
		_fetch();
	}
}

void DataTableView::set_page(int p_page) {
	const int clamped = CLAMP(p_page, 0, get_page_count() - 1);
	if (clamped == page) {
		return;
	}
	page = clamped;
	if (state == STATE_READY || state == STATE_SCANNING) {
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
	const TypedArray<DataTableColumn> columns = reader->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataTableColumn> column = columns[i];
		if (column.is_valid() && table->find_column(column->get_column_name()) == -1) {
			table->add_column(column->get_column_name(), column->get_value_type());
		}
	}
}

void DataTableView::_sync_columns() {
	for (int i = 0; i < scratch->get_column_count(); i++) {
		const StringName name = scratch->get_column_name(i);
		const int column = table->find_column(name);
		if (column == -1) {
			table->add_column(name, scratch->get_column_type(i));
		} else if (table->get_column_type(column) != scratch->get_column_type(i) && scratch->get_column_type(i) != Variant::NIL && scratch->get_row_count() > 0) {
			table->set_column_type(column, scratch->get_column_type(i));
		}
	}
}

Error DataTableView::_fetch() {
	ERR_FAIL_COND_V(state == STATE_CLOSED || table.is_null(), ERR_UNCONFIGURED);
	table->clear_rows();
	scratch->clear_rows();
	const int rows = get_row_count();
	const int first = page * page_size;
	const int last = MIN(rows, first + page_size);
	if (first >= last) {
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
	if (result != OK) {
		ERR_PRINT(vformat("Cannot read the page of \"%s\": %s.", path, error_names[result]));
		// A read error of the file closes the reader (seeking after the end leaves it open): open it again, without the
		// sparse index, so the next page can be read (a file that changed on disk shows an empty page, not a dead view).
		if (reader.is_null() || reader->is_eof()) {
			_open_reader();
		}
		return result;
	}
	_sync_columns();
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
		const HashMap<int, DataTableChanges::Cell> *edits = changes.cells.getptr(id);
		if (edits) {
			for (const KeyValue<int, DataTableChanges::Cell> &edit : *edits) {
				if (edit.key < 0 || edit.key >= table->get_column_count()) {
					continue;
				}
				const StringName name = table->get_column_name(edit.key);
				if (edit.value.present) {
					values[name] = edit.value.value;
				} else {
					values.erase(name);
				}
			}
		}
		page_rows.push_back(values);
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
	// Rows before a row, in creation order; -1: at the end.
	HashMap<int32_t, LocalVector<int32_t>> before_lists;
	for (const DataTableChanges::Inserted &inserted : changes.inserted) {
		before_lists[inserted.before].push_back(inserted.id);
	}
	struct Frame {
		int32_t id;
		uint32_t next;
	};
	LocalVector<Frame> stack;
	const auto emit = [&](int32_t p_root) {
		stack.push_back({ p_root, 0 });
		while (!stack.is_empty()) {
			Frame &top = stack[stack.size() - 1];
			const LocalVector<int32_t> *list = before_lists.getptr(top.id);
			if (list && top.next < list->size()) {
				const int32_t child = (*list)[top.next++];
				stack.push_back({ child, 0 });
				continue;
			}
			if (!changes.removed.has(top.id)) {
				r_order.push_back(top.id);
			}
			stack.remove_at(stack.size() - 1);
		}
	};
	for (int32_t id = 0; id < source_rows; id++) {
		if (before_lists.is_empty() && changes.removed.is_empty()) {
			r_order.push_back(id);
		} else {
			emit(id);
		}
	}
	const LocalVector<int32_t> *end_list = before_lists.getptr(-1);
	if (end_list) {
		for (const int32_t id : *end_list) {
			emit(id);
		}
	}
}

void DataTableView::_rebuild_view() {
	if (scan.is_valid()) {
		scan->cancel();
		scan.unref();
		_set_frame_connected(false);
	}
	page = 0;
	if (sort_column < 0 && filter_text.is_empty()) {
		if (changes.is_empty()) {
			identity = true;
			view_ids.clear();
		} else {
			_file_order(view_ids);
			identity = false;
		}
		_set_state(STATE_READY);
		_fetch();
		return;
	}
	_start_view_scan();
}

Error DataTableView::sort(int p_column, DataTable::SortOrder p_order) {
	ERR_FAIL_COND_V(state == STATE_CLOSED, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_column < -1 || p_column >= table->get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	if (state == STATE_INDEXING) {
		return ERR_BUSY;
	}
	sort_column = p_column;
	sort_order = p_order;
	_rebuild_view();
	return OK;
}

Error DataTableView::filter(const String &p_text, int p_column, bool p_case_sensitive) {
	ERR_FAIL_COND_V(state == STATE_CLOSED, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_column < -1 || p_column >= table->get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	if (state == STATE_INDEXING) {
		return ERR_BUSY;
	}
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
	return state == STATE_READY ? OK : ERR_BUSY;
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
	changes.cells[p_row_id][p_column] = cell;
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
			cells[column] = cell;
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
	_materialize();
	for (int i = 0; i < p_row_ids.size(); i++) {
		changes.removed.erase(p_row_ids[i]);
		view_ids.insert(CLAMP(p_view_rows[i], 0, int(view_ids.size())), p_row_ids[i]);
	}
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

Dictionary DataTableView::_row_values(int32_t p_id, bool p_source_only) {
	Dictionary values;
	if (p_id < source_rows && reader.is_valid() && reader->seek_row(p_id) == OK) {
		values = reader->read_row();
	}
	const HashMap<int, DataTableChanges::Cell> *edits = p_source_only ? nullptr : changes.cells.getptr(p_id);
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

Dictionary DataTableView::get_row_values(int p_row_id) {
	ERR_FAIL_COND_V(state == STATE_INDEXING || state == STATE_CLOSED, Dictionary());
	ERR_FAIL_COND_V(p_row_id < 0 || p_row_id >= next_row_id, Dictionary());
	return _row_values(p_row_id, false);
}

// The rows of a save are written in file order; the source is read forward once.
class DataTableViewSaveSource : public DataTableRowSource {
	const DataTable &table;
	const DataTableChanges &changes;
	const LocalVector<int32_t> &order;
	String path;
	Ref<SerializerOptions> options;
	Ref<DataTableSchema> schema;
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
			if (reader->open(path, options, schema) != OK) {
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

	DataTableViewSaveSource(const DataTable &p_table, const DataTableChanges &p_changes, const LocalVector<int32_t> &p_order, const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema, int32_t p_source_rows) :
			table(p_table), changes(p_changes), order(p_order), path(p_path), options(p_options), schema(p_schema), source_rows(p_source_rows) {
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

Error DataTableView::save() {
	const Error check = _check_editable();
	if (check != OK) {
		return check;
	}
	if (changes.is_empty()) {
		return OK;
	}
	LocalVector<int32_t> order;
	_file_order(order);
	const String extension = path.get_extension();
	const String temp_path = path.get_basename() + ".view-save." + extension;
	Error err = OK;
	{
		DataTableViewSaveSource source(*table.ptr(), changes, order, path, options, schema, source_rows);
		err = table->save_rows(source, temp_path, options);
	}
	if (err != OK) {
		DirAccess::remove_absolute(temp_path);
		DirAccess::remove_absolute(temp_path + ".tmp");
		return err;
	}
	// Windows cannot replace a file that is open: the page reader closes first.
	reader.unref();
	DataTableRowRemap remap;
	_compute_remap(order, remap);
	err = DirAccess::rename_absolute(temp_path, path);
	if (err != OK) {
		DirAccess::remove_absolute(temp_path);
	}
	const Error reopen = _open_reader();
	if (reopen != OK) {
		close();
		return reopen;
	}
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot replace \"%s\" with the saved file; the edits stay.", path));
	remaps.push_back(remap);
	generation++;
	changes.clear();
	sort_column = -1;
	filter_text = String();
	identity = true;
	view_ids.clear();
	page = 0;
	source_rows = int32_t(MIN(int64_t(order.size()), int64_t(INT32_MAX)));
	next_row_id = source_rows;
	const int64_t count = reader->get_row_count();
	if (count >= 0) {
		source_rows = int32_t(count);
		next_row_id = source_rows;
		_set_state(STATE_READY);
		return _fetch();
	}
	_start_index();
	return OK;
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
	ClassDB::bind_static_method("DataTableView", D_METHOD("estimate_table_bytes", "path", "options"), &DataTableView::estimate_table_bytes, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("DataTableView", D_METHOD("is_pageable", "path", "options"), &DataTableView::is_pageable, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("DataTableView", D_METHOD("needs_view", "path", "options"), &DataTableView::needs_view, DEFVAL(Ref<SerializerOptions>()));

	ClassDB::bind_method(D_METHOD("open", "path", "options", "schema"), &DataTableView::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<DataTableSchema>()));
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

	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "Closed,Indexing,Ready,Scanning")));
	ADD_SIGNAL(MethodInfo("progressed", PropertyInfo(Variant::FLOAT, "progress")));

	BIND_ENUM_CONSTANT(STATE_CLOSED);
	BIND_ENUM_CONSTANT(STATE_INDEXING);
	BIND_ENUM_CONSTANT(STATE_READY);
	BIND_ENUM_CONSTANT(STATE_SCANNING);
	BIND_CONSTANT(FILTER_ALL_COLUMNS);
	BIND_CONSTANT(DEFAULT_PAGE_SIZE);
}
