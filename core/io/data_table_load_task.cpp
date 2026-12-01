/**************************************************************************/
/*  data_table_load_task.cpp                                              */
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

#include "data_table_load_task.h"

#include "core/config/project_settings.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"

int64_t DataTableLoadTask::get_document_limit() {
	const int megabytes = GLOBAL_GET("application/data_tables/document_limit_mb");
	return int64_t(MAX(megabytes, 0)) * 1024 * 1024;
}

Error DataTableLoadTask::start(const Ref<DataTableReader> &p_reader, const Ref<DataTable> &p_table, const Callable &p_on_chunk, const Callable &p_on_end, bool p_threaded) {
	ERR_FAIL_COND_V_MSG(loading, ERR_BUSY, "The table is loading already.");
	ERR_FAIL_COND_V(p_reader.is_null() || !p_reader->is_open(), ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	reader = p_reader;
	table = p_table;
	on_chunk = p_on_chunk;
	on_end = p_on_end;
	cancelled.clear();
	bytes_read.set(0);
	rows_read.set(0);
	row_total = reader->get_row_count();
	file_size = 0;
	const String path = reader->get_path();
	if (!path.is_empty() && FileAccess::exists(path)) {
		file_size = FileAccess::get_size(path);
	}
#ifdef THREADS_ENABLED
	threaded = p_threaded;
#else
	threaded = false;
#endif
	loading = true;
	if (threaded) {
		_schedule();
	} else {
		_set_frame_connected(true);
	}
	return OK;
}

void DataTableLoadTask::_read_chunk_task(void *p_userdata) {
	DataTableLoadTask *task = static_cast<DataTableLoadTask *>(p_userdata);
	task->chunk_error = task->reader->read_chunk(task->chunk, CHUNK_ROWS, 0, &task->cancelled);
	task->bytes_read.set(task->reader->get_byte_position());
	// The task may be freed before the call runs: the call looks it up by its ObjectID.
	callable_mp_static(&DataTableLoadTask::_chunk_ready).call_deferred(task->get_instance_id());
}

void DataTableLoadTask::_chunk_ready(ObjectID p_task) {
	DataTableLoadTask *task = ObjectDB::get_instance<DataTableLoadTask>(p_task);
	if (task && task->loading && task->threaded) {
		task->_hand_over();
	}
}

void DataTableLoadTask::_wait_task() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
}

void DataTableLoadTask::_schedule() {
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&DataTableLoadTask::_read_chunk_task, this, false, "DataTableLoadTask");
}

void DataTableLoadTask::_hand_over() {
	_wait_task(); // The task has posted its chunk: this returns at once.
	if (cancelled.is_set()) {
		_finish(ERR_SKIP);
		return;
	}
	const Ref<DataTableLoadTask> keep = this; // on_chunk may drop the last reference.
	const int rows = chunk.rows;
	if (rows > 0) {
		reader->append_chunk(table, chunk);
		rows_read.add(rows);
		chunk.clear();
		if (on_chunk.is_valid()) {
			on_chunk.call(rows);
		}
	}
	if (!loading) {
		return; // Cancelled by on_chunk.
	}
	if (chunk_error != OK) {
		_finish(chunk_error == ERR_FILE_EOF ? OK : chunk_error);
	} else if (threaded) {
		_schedule(); // The frame path reads its next chunk in the next step().
	}
}

void DataTableLoadTask::step(uint64_t p_usec) {
	ERR_FAIL_COND_MSG(threaded, "step() is for the frame path only.");
	if (!loading) {
		return;
	}
	chunk_error = reader->read_chunk(chunk, CHUNK_ROWS, p_usec, &cancelled);
	bytes_read.set(reader->get_byte_position());
	_hand_over();
}

void DataTableLoadTask::_frame() {
	step(FRAME_BUDGET_USEC);
}

void DataTableLoadTask::_set_frame_connected(bool p_connected) {
	MainLoop *main_loop = OS::get_singleton()->get_main_loop();
	if (main_loop == nullptr || !main_loop->has_signal(SNAME("process_frame"))) {
		frame_connected = false;
		return; // No SceneTree (unit tests): the caller steps.
	}
	const Callable frame = callable_mp(this, &DataTableLoadTask::_frame);
	if (p_connected && !frame_connected) {
		main_loop->connect(SNAME("process_frame"), frame);
	} else if (!p_connected && frame_connected) {
		main_loop->disconnect(SNAME("process_frame"), frame);
	}
	frame_connected = p_connected;
}

void DataTableLoadTask::_finish(Error p_error) {
	if (!loading) {
		return;
	}
	loading = false;
	_set_frame_connected(false);
	reader->close();
	const Callable end = on_end;
	on_chunk = Callable();
	on_end = Callable();
	if (end.is_valid()) {
		end.call(p_error);
	}
}

void DataTableLoadTask::cancel() {
	if (!loading) {
		return;
	}
	cancelled.set();
	_wait_task();
	_finish(ERR_SKIP);
}

float DataTableLoadTask::get_progress() const {
	if (!loading) {
		return 1.0f;
	}
	const int64_t bytes = bytes_read.get();
	if (bytes >= 0 && file_size > 0) {
		return CLAMP(float(double(bytes) / double(file_size)), 0.0f, 1.0f);
	}
	if (row_total > 0) {
		return CLAMP(float(double(rows_read.get()) / double(row_total)), 0.0f, 1.0f);
	}
	return 0.0f;
}

int64_t DataTableLoadTask::estimate_memory(int64_t p_rows, const LocalVector<Variant::Type> &p_types, int64_t p_text_bytes) {
	int64_t per_row = 0;
	int text_columns = 0;
	for (const Variant::Type type : p_types) {
		switch (type) {
			case Variant::INT:
			case Variant::FLOAT:
				per_row += 8;
				break;
			case Variant::BOOL:
				per_row += 1;
				break;
			case Variant::STRING:
			case Variant::STRING_NAME:
				per_row += 16;
				text_columns++;
				break;
			default:
				per_row += 24;
				break;
		}
	}
	const int64_t absent_bits = (p_rows * int64_t(p_types.size()) + 7) / 8;
	return p_rows * per_row + 4 * MAX(p_text_bytes, int64_t(0)) + absent_bits;
}

int64_t DataTableLoadTask::estimate_file(const String &p_path, const Ref<SerializerOptions> &p_options) {
	if (!FileAccess::exists(p_path)) {
		return -1;
	}
	const int64_t size = FileAccess::get_size(p_path);
	Ref<DataTableReader> sample;
	sample.instantiate();
	if (sample->open(p_path, p_options) != OK) {
		return -1;
	}
	// The rows of about the first 64 KiB.
	Ref<DataTable> table;
	table.instantiate();
	while (sample->read_rows(table, 256) == OK && sample->get_byte_position() >= 0 && sample->get_byte_position() < 65536) {
	}
	const int64_t read_bytes = sample->is_open() && !sample->is_eof() ? sample->get_byte_position() : -1;
	const int64_t position = read_bytes > 0 ? read_bytes : size;
	const int64_t rows = table->get_row_count();
	LocalVector<Variant::Type> types;
	int64_t text_bytes = 0;
	for (int column = 0; column < table->get_column_count(); column++) {
		types.push_back(table->get_column_type(column));
		if (types[column] == Variant::STRING) {
			for (int row = 0; row < rows; row++) {
				text_bytes += String(table->get_cell(row, column)).length();
			}
		}
	}
	const double scale = position > 0 && size > position ? double(size) / double(position) : 1.0;
	return int64_t(double(estimate_memory(rows, types, text_bytes)) * scale);
}

DataTableLoadTask::~DataTableLoadTask() {
	// The chunk task still uses this object: stop it first (its deferred call finds no object then).
	cancelled.set();
	_wait_task();
	if (frame_connected) {
		_set_frame_connected(false);
	}
}
