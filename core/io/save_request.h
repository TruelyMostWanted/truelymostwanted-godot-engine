/**************************************************************************/
/*  save_request.h                                                        */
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

#include "core/core_bind.h"
#include "core/io/resource_result.h"
#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/condition_variable.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// One threaded save of a resource (#690, #692). Only ResourceSaver::save_threaded_request() creates it, already
// started. Serializing runs at the call; a worker of the WorkerThreadPool writes `<path>.tmp` and replaces the target.
// `state`, `progress`, `result` and the signals belong to the main thread; everything else is guarded by `mutex`.
class SaveRequest : public RefCounted {
	GDCLASS(SaveRequest, RefCounted);

public:
	enum State {
		STATE_RUNNING,
		STATE_FINISHED,
		STATE_FAILED,
		STATE_CANCELED,
	};

	// Blocks while a threaded save to p_path runs, then marks the path as written by the caller until the guard ends.
	// Used by ResourceSaver::save() and by savers that write only by path.
	class ExternalWriteGuard {
		String local_path;

	public:
		explicit ExternalWriteGuard(const String &p_local_path);
		~ExternalWriteGuard();
	};

private:
	enum Phase : uint8_t {
		PHASE_QUEUED,
		PHASE_WRITING,
		PHASE_CANCELING,
		PHASE_REPLACING,
		PHASE_DONE,
	};

	enum PayloadKind : uint8_t {
		PAYLOAD_BYTES, // The worker writes `payload` to `temp_path`.
		PAYLOAD_TEMP_FILE, // A saver that writes only by path already wrote `temp_path` at the call.
	};

	struct Slot {
		Ref<SaveRequest> running;
		Ref<SaveRequest> pending;
		int external_writers = 0;
		ConditionVariable *cond_var = nullptr;
		uint32_t awaiters_count = 0;
	};

	// What the main thread does after the lock is released, for a request that ended.
	struct EndAction {
		ObjectID resource_id;
		String path;
		State state = STATE_RUNNING;
	};

	static BinaryMutex mutex;
	static HashMap<String, Slot> slots;
	static LocalVector<WorkerThreadPool::TaskID> yielders;

	// Main thread only.
	String path;
	uint32_t flags = 0;
	State state = STATE_RUNNING;
	float progress = 0.0;
	Ref<ResourceSaveResult> result;

	// Under `mutex`, except `payload` and `compression_magic`, which the worker reads while it owns the request.
	String local_path;
	String temp_path;
	Phase phase = PHASE_QUEUED;
	PayloadKind payload_kind = PAYLOAD_BYTES;
	Vector<uint8_t> payload;
	String compression_magic;
	uint64_t bytes_total = 0;
	uint64_t bytes_done = 0;
	Error outcome_error = OK;
	String outcome_message;
	bool temp_kept = false;
	bool superseded = false;
	bool flush_queued = false;
	bool signal_pending = false;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	ObjectID resource_id;

	Error _serialize(const Ref<Resource> &p_resource);
	void _fail_at_call(Error p_error, const String &p_message);

	static void _run_task(void *p_userdata);
	static bool _on_chunk(void *p_userdata, uint64_t p_done);
	Error _write_temp(String &r_message, bool &r_opened);
	bool _end_task_locked(Error p_error, const String &p_message, bool p_temp_kept);

	static void _push_flush(const Ref<SaveRequest> &p_request);
	static void _flush(const Ref<SaveRequest> &p_request);
	static void _post_locked(MutexLock<BinaryMutex> &p_lock, const Ref<SaveRequest> &p_request);
	static void _end_locked(MutexLock<BinaryMutex> &p_lock, const Ref<SaveRequest> &p_request, LocalVector<EndAction> &r_actions);
	static void _start_next_locked(MutexLock<BinaryMutex> &p_lock, const String &p_local_path, LocalVector<EndAction> &r_actions);
	static Ref<SaveRequest> _take_pending_locked(Slot &p_slot);
	static void _run_end_actions(const LocalVector<EndAction> &p_actions);
	void _set_result(State p_state, Error p_error, const String &p_message);

protected:
	static void _bind_methods();

public:
	static Ref<SaveRequest> create(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags);
	// Waits for running and pending saves at quit and writes the pending ones in call order.
	static void clear_tasks();

	String get_path() const { return path; }
	BitField<CoreBind::ResourceSaver::SaverFlags> get_flags() const { return flags; }
	State get_state() const { return state; }
	float get_progress() const { return progress; }
	Ref<ResourceSaveResult> get_result() const { return result; }
	void cancel();
};

VARIANT_ENUM_CAST(SaveRequest::State);
