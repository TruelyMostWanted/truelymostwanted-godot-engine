/**************************************************************************/
/*  load_request_data.h                                                   */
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
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/main/load_request.h"

// The data requests of `LoadRequest` (`KIND_DATA_READ`, `KIND_DATA_WRITE`, #919): one load or save of a data file in the background.

// One file of a data request. A save writes `temp_path`, which replaces `path` at the end.
struct FileEntry {
	String path;
	String temp_path;
};

// A part of a file as plain values, read on the worker and built on the main thread.
struct DataBlock {
	Array records;
	int64_t byte_start = 0;
	int64_t byte_end = 0;
	int32_t first_line = 0; // Line of the first record, for errors.
};

struct DataJob {
	Vector<FileEntry> files; // Empty for a database.
	Variant target; // Load: set in the last step.
	Ref<RefCounted> options;
	Ref<DataLayout> layout;
	Variant values; // Save: copied when it starts.
	Variant built; // Load: an array of the finished objects.
	LocalVector<DataBlock> waiting;
	int64_t byte_size = 0; // 0: the progress is unknown.
	int64_t byte_done = 0;
	int64_t records_done = 0;
	int64_t records_total = 0; // 0: unknown until the file is read.
};

// What a format gives a data request. A null result is OK without warnings. Only one call runs at a time, except that
// `build_record()` runs on the main thread while `read_block()` reads the next block on the worker.
// The destructor (main thread) closes every open file: it also runs after a cancel or an error.
class DataFormat {
protected:
	// For `copy_values()`: a full copy at every depth, or an error. `Variant::duplicate()` would cut deep values off.
	static Ref<DataResult> copy_deep(const Variant &p_value, Variant &r_copy);
	// For `copy_values()`: the values of `DataMapper::to_values_for_save()`, copied only when the game may hold a part of them.
	static Ref<DataResult> take_values(const Variant &p_values, bool p_needs_copy, Variant &r_values);

public:
	// Fills a typed list or dictionary at once. False: a value does not fit its type, the target stays as it was.
	static bool assign_list(Array p_target, const Array &p_values);
	static bool assign_dictionary(Dictionary p_target, const Dictionary &p_values);

	// Save, inside the call: copies the value to `r_job.values`. May fill `files` and `records_total`.
	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value);
	// Load, worker: the next plain values, about `p_max_bytes` of the file. Closes the file with the last block.
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last);
	// Load, main thread (worker with `build_on_worker`): one finished object of a block. The default keeps the plain value.
	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object);
	// Load, main thread, the last step: sets the target from `built`. The default fills lists, dictionaries and objects.
	virtual Ref<DataResult> fill_target(const DataJob &p_job);
	// Save, worker: writes the next record into the temporary files. Closes them after the last one: `close_temp()` of the
	// writer of the format, or `FileAccess::close_temp()`. Never `close()` of a writer, it replaces the target.
	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last);
	// Save, worker, the last step, not canceled any more. The default replaces the files, a database commits.
	virtual Ref<DataResult> commit_write(const DataJob &p_job);
	virtual ~DataFormat() {}
};

// The objects without a reference count (nodes) that a load has built. They are freed with it, unless the target took them.
class DataBuiltObjects {
	LocalVector<ObjectID> ids;

public:
	void add(const Variant &p_value); // Values without such an object are ignored.
	void keep() { ids.clear(); }
	~DataBuiltObjects();
};

// Runs the data requests: the worker tasks, the order of the requests on one file, the end at quit.
class DataRequests {
	friend class LoadRequest;

	struct Run;

	static inline Mutex mutex; // Guards `runs` and what the worker shares with the main thread.
	static inline LocalVector<Run *> runs; // In the order of the calls.
#ifdef THREADS_ENABLED
	static inline SafeFlag use_worker = SafeFlag(true);
#else
	static inline SafeFlag use_worker = SafeFlag(false);
#endif
	static inline bool in_flush = false;
	static inline bool draining = false;

	static Ref<LoadRequest> _start(DataFormat *p_format, LoadRequest::Kind p_kind, const Vector<String> &p_paths, const Variant &p_value, const Ref<RefCounted> &p_options, const Ref<DataLayout> &p_layout, bool p_build_on_worker);
	static Run *_find(const LoadRequest *p_request);
	static bool _share_file(const Run *p_a, const Run *p_b);
	static bool _is_save_ahead_locked(const Run *p_run);
	static bool _is_read_locked(const Run *p_run);
	static bool _is_replaced_locked(const Run *p_run);
	static void _end(Run *p_run, const Ref<DataResult> &p_result);
	static bool _check(Run *p_run, const Ref<DataResult> &p_result); // Ends the run on an error.
	static void _run_task(void *p_run);
	static void _post(Run *p_run);
	static void _step(Run *p_run);
	static void _write_step(Run *p_run);
	static void _read_step(Run *p_run);
	static bool _build_records(Run *p_run, uint64_t p_left_usec);
	static bool _check_target(Run *p_run);
	static bool _advance(Run *p_run);
	static void _close_files(Run *p_run);

	// For `LoadRequest`, main thread.
	static void flush();
	static bool build(LoadRequest *p_request, uint64_t p_left_usec); // True while there is more to do now.
	static bool cancel(LoadRequest *p_request); // False when it is too late.
	static double get_progress(const DataJob &p_job, bool p_write);
	static int64_t get_count(const DataJob &p_job, bool p_total);
	static void finish_all(); // Loads stop, saves are written.

public:
	static constexpr uint64_t BLOCK_SIZE = 1024 * 1024;
	static constexpr uint64_t BLOCK_SIZE_NO_THREADS = 64 * 1024; // Read inside a frame.
	static constexpr int WAITING_SAVES_WARNING = 8;

	// Main thread. The request takes the format and is running when it returns.
	static Ref<LoadRequest> start_read(DataFormat *p_format, const Vector<String> &p_paths, const Variant &p_target, const Ref<RefCounted> &p_options = Ref<RefCounted>(), const Ref<DataLayout> &p_layout = Ref<DataLayout>(), bool p_build_on_worker = false);
	static Ref<LoadRequest> start_write(DataFormat *p_format, const Vector<String> &p_paths, const Variant &p_value, const Ref<RefCounted> &p_options = Ref<RefCounted>(), const Ref<DataLayout> &p_layout = Ref<DataLayout>());
	// Any thread: true while a save to this file waits or runs. A direct save returns `ERR_BUSY` then.
	static bool is_writing(const String &p_path);
	// The error of that direct save.
	static String get_busy_message(const String &p_path);

	// For tests only, off: the steps of a build without threads. Not behind TESTS_ENABLED, that define is not set for the tests themselves.
	static void set_use_worker(bool p_enabled) { use_worker.set_to(p_enabled); }
};
