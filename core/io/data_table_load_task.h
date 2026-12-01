/**************************************************************************/
/*  data_table_load_task.h                                                */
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

#include "core/io/data_table_reader.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/safe_refcount.h"

// Loads a table file into a DataTable without freezing the main thread (#554). Internal, not bound: used by
// DataTableContainer.load_table() and the editor's data file model.
// - Worker path (THREADS_ENABLED): one WorkerThreadPool task per chunk of CHUNK_ROWS rows. The task owns the reader while it
//   runs and fills a private DataTableChunk; a deferred call, checked against the task's ObjectID, hands the chunk to the main
//   thread, which appends it and schedules the next task. No pool slot is held between chunks.
// - Frame path (no threads, Web): step() reads for a time budget per frame on the main thread.
// The DataTable, its signals and every Object are touched on the main thread only.
class DataTableLoadTask : public RefCounted {
	GDSOFTCLASS(DataTableLoadTask, RefCounted);

public:
	static constexpr int CHUNK_ROWS = 4096;
	static constexpr uint64_t FRAME_BUDGET_USEC = 4000;

private:
	Ref<DataTableReader> reader;
	Ref<DataTable> table;
	Callable on_chunk; // (rows_added: int), main thread, after the rows were appended.
	Callable on_end; // (error: Error), main thread, once.
	DataTableChunk chunk;
	Error chunk_error = OK;
	int64_t file_size = 0;
	SafeFlag cancelled;
	SafeNumeric<int64_t> bytes_read;
	SafeNumeric<int64_t> rows_read;
	int64_t row_total = -1;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	bool threaded = false;
	bool loading = false;
	bool frame_connected = false;

	static void _read_chunk_task(void *p_userdata);
	static void _chunk_ready(ObjectID p_task);
	void _wait_task();
	void _schedule();
	void _hand_over();
	void _finish(Error p_error);
	void _frame();
	void _set_frame_connected(bool p_connected);

public:
	// The project setting application/data_tables/document_limit_mb in bytes: files above it open as a streamed table.
	static int64_t get_document_limit();

	// Main thread. Reads the rows of the open `p_reader` into `p_table`. `p_threaded` false forces the frame path (tests);
	// without THREADS_ENABLED the frame path is always used. The frame path steps itself from SceneTree::process_frame when a
	// SceneTree runs, else the caller calls step().
	Error start(const Ref<DataTableReader> &p_reader, const Ref<DataTable> &p_table, const Callable &p_on_chunk, const Callable &p_on_end, bool p_threaded = true);
	bool is_threaded() const { return threaded; }
	bool is_loading() const { return loading; }
	// Frame path only: reads for up to `p_usec` and appends the rows.
	void step(uint64_t p_usec = FRAME_BUDGET_USEC);
	// Stops reading (checked every 256 rows) and waits for the running chunk task; on_end gets ERR_SKIP. The rows already
	// appended stay in the table.
	void cancel();
	// 0..1 by the bytes read, else by rows when the row count is known; a format parsed at once jumps from 0 to 1.
	float get_progress() const;
	int64_t get_rows_read() const { return rows_read.get(); }
	Ref<DataTable> get_table() const { return table; }

	// Bytes a table of `p_rows` rows takes: per cell int/float 8, bool 1, text 16 + 4 per character (`p_text_bytes` over all
	// text cells), other 24 + payload, plus one absent bit.
	static int64_t estimate_memory(int64_t p_rows, const LocalVector<Variant::Type> &p_types, int64_t p_text_bytes);
	// Reads the first 64 KiB of the file and scales the estimate by its size; -1 if the file cannot be read.
	static int64_t estimate_file(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());

	~DataTableLoadTask();
};
