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
// - Worker path (THREADS_ENABLED): one WorkerThreadPool task per chunk of CHUNK_ROWS rows; the first task also opens the
//   file (whole-file formats parse there). The task owns the reader while it runs and fills a private DataTableChunk; a
//   deferred call hands the chunk to the main thread, which appends it and schedules the next task. No pool slot is held
//   between chunks. A running task keeps the object alive (self_ref), so cancel() and the owner never wait for it.
// - Frame path (no threads, Web): step() opens the file, then reads for a time budget per frame on the main thread.
// The DataTable, its signals and every Object are touched on the main thread only.
class DataTableLoadTask : public RefCounted {
	GDSOFTCLASS(DataTableLoadTask, RefCounted);

public:
	static constexpr int CHUNK_ROWS = 4096;
	static constexpr uint64_t FRAME_BUDGET_USEC = 4000;

private:
	String path;
	Ref<SerializerOptions> options;
	Ref<Resource> text_format;
	Ref<DataTableSchema> schema;
	Ref<DataTableReader> reader;
	Ref<DataTable> table;
	Ref<DataTableLoadTask> self_ref; // Set while a chunk task runs.
	Callable on_chunk; // (rows_added: int), main thread, after the rows were appended.
	Callable on_end; // (error: Error), main thread, once.
	DataTableChunk chunk;
	Error chunk_error = OK;
	int64_t file_size = 0;
	SafeFlag cancelled;
	SafeFlag opened;
	SafeNumeric<int64_t> bytes_read;
	int64_t rows_read = 0;
	int64_t row_total = -1;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	bool threaded = false;
	bool loading = false;
	bool frame_connected = false;

	void _read(uint64_t p_usec);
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
	// ERR_FILE_NOT_FOUND, ERR_FILE_UNRECOGNIZED (no DataTable format for the extension) or OK. Does not read the file.
	static Error check_path(const String &p_path);

	// Main thread. Reads the rows of the file into `p_table`; errors of the file (also of opening it) arrive in on_end.
	// Returns the check_path() errors and ERR_BUSY at once. `p_threaded` false forces the frame path (tests); without
	// THREADS_ENABLED the frame path is always used. The frame path steps itself from SceneTree::process_frame when a
	// SceneTree runs, else the caller calls step().
	Error start(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<DataTableSchema> &p_schema, const Ref<DataTable> &p_table, const Callable &p_on_chunk, const Callable &p_on_end, bool p_threaded = true, const Ref<Resource> &p_text_format = Ref<Resource>());
	bool is_threaded() const { return threaded; }
	bool is_loading() const { return loading; }
	// True while loading until the file is open (whole-file formats: parsed); the progress stays 0 until then.
	bool is_reading_file() const { return loading && !opened.is_set(); }
	// Frame path only: reads for up to `p_usec` and appends the rows.
	void step(uint64_t p_usec = FRAME_BUDGET_USEC);
	// Stops loading at once; on_end gets ERR_SKIP. The rows already appended stay in the table; a running chunk task stops
	// at its next 256-row check (or after the parse of a whole-file format) and its rows are dropped.
	void cancel();
	// 0..1 by the bytes read, else by rows when the row count is known; a format parsed at once jumps from 0 to 1.
	float get_progress() const;
	Ref<DataTable> get_table() const { return table; }

	~DataTableLoadTask();
};
