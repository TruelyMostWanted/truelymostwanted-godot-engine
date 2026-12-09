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

Error DataTableLoadTask::check_path(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return ERR_FILE_NOT_FOUND;
	}
	return DataTable::get_format_from_path(p_path) == DataTable::FORMAT_MAX ? ERR_FILE_UNRECOGNIZED : OK;
}

Error DataTableLoadTask::start(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema, const Ref<DataTable> &p_table, const Callable &p_on_chunk, const Callable &p_on_end, bool p_threaded, const Ref<Resource> &p_text_format) {
	// A cancelled task may still read: a new load needs a new task.
	ERR_FAIL_COND_V_MSG(loading || task_id != WorkerThreadPool::INVALID_TASK_ID, ERR_BUSY, "The table is loading already.");
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	const Error err = check_path(p_path);
	if (err != OK) {
		return err;
	}
	path = p_path;
	options = p_options;
	text_format = p_text_format;
	schema = p_schema;
	reader.instantiate();
	table = p_table;
	on_chunk = p_on_chunk;
	on_end = p_on_end;
	cancelled.clear();
	opened.clear();
	bytes_read.set(0);
	rows_read = 0;
	row_total = -1;
	file_size = FileAccess::get_size(path);
#ifdef THREADS_ENABLED
	threaded = p_threaded;
#else
	threaded = false;
#endif
	loading = true;
	table->set_load_running(true);
	if (threaded) {
		_schedule();
	} else {
		_set_frame_connected(true);
	}
	return OK;
}

void DataTableLoadTask::_read(uint64_t p_usec) {
	if (!opened.is_set()) {
		// The first step opens the file. Whole-file formats (JSON, YAML, TOML, INI, XML) parse here, on a worker thread
		// on the worker path.
		chunk.clear();
		chunk_error = reader->open(path, options, schema, text_format);
		if (chunk_error != OK) {
			return;
		}
		opened.set();
	}
	chunk_error = reader->read_chunk(chunk, CHUNK_ROWS, p_usec, &cancelled);
	bytes_read.set(reader->get_byte_position());
}

void DataTableLoadTask::_read_chunk_task(void *p_userdata) {
	DataTableLoadTask *task = static_cast<DataTableLoadTask *>(p_userdata);
	task->_read(0);
	// The task keeps itself alive (self_ref) until this call runs on the main thread.
	callable_mp_static(&DataTableLoadTask::_chunk_ready).call_deferred(task->get_instance_id());
}

void DataTableLoadTask::_chunk_ready(ObjectID p_task) {
	DataTableLoadTask *task = ObjectDB::get_instance<DataTableLoadTask>(p_task);
	if (task == nullptr) {
		return;
	}
	const Ref<DataTableLoadTask> keep = task->self_ref; // Released when this returns.
	task->self_ref.unref();
	task->_wait_task(); // The task has posted its chunk: this returns at once.
	if (task->loading) {
		task->_hand_over();
	} else {
		task->reader->close(); // Cancelled while the task ran: its rows are dropped.
	}
}

void DataTableLoadTask::_wait_task() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
}

void DataTableLoadTask::_schedule() {
	self_ref = Ref<DataTableLoadTask>(this);
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&DataTableLoadTask::_read_chunk_task, this, false, "DataTableLoadTask");
}

void DataTableLoadTask::_hand_over() {
	const Ref<DataTableLoadTask> keep = this; // on_chunk may drop the last reference.
	if (opened.is_set() && row_total < 0) {
		row_total = reader->get_row_count();
	}
	const int rows = chunk.rows;
	if (rows > 0) {
		reader->append_chunk(table, chunk);
		rows_read += rows;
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
	_read(p_usec);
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
	if (table.is_valid()) {
		table->set_load_running(false);
	}
	_set_frame_connected(false);
	if (task_id == WorkerThreadPool::INVALID_TASK_ID) {
		reader->close(); // Else the running task still reads: _chunk_ready() closes the reader.
	}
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
	cancelled.set(); // A running task stops at its next 256-row check; nothing waits for it.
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
		return CLAMP(float(double(rows_read) / double(row_total)), 0.0f, 1.0f);
	}
	return 0.0f;
}

DataTableLoadTask::~DataTableLoadTask() {
	// A running task holds self_ref, so this runs without one (or at exit).
	cancelled.set();
	_wait_task();
	if (frame_connected) {
		_set_frame_connected(false);
	}
}
