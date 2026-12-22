/**************************************************************************/
/*  save_request.cpp                                                      */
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

#include "save_request.h"

#include "core/config/project_settings.h"
#include "core/core_string_names.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_buffer.h"
#include "core/io/file_access_compressed.h"
#include "core/io/resource_error_capture.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"

BinaryMutex SaveRequest::mutex;
HashMap<String, SaveRequest::Slot> SaveRequest::slots;
LocalVector<WorkerThreadPool::TaskID> SaveRequest::yielders;

// Uncompressed files are written in chunks of this size; between chunks the worker updates `progress` and checks
// `cancel()`. Under FLAG_COMPRESS the block loop of FileAccessCompressed is the chunk loop.
static constexpr uint64_t SAVE_CHUNK_SIZE = 64 * 1024;

SaveRequest::ExternalWriteGuard::ExternalWriteGuard(const String &p_local_path) :
		local_path(p_local_path) {
	Vector<String> removed_temp_files;
	Ref<SaveRequest> superseded_request;
	{
		MutexLock lock(mutex);
		while (true) {
			Slot *slot = slots.getptr(local_path);
			if (!slot) {
				slot = &slots.insert(local_path, Slot())->value;
			}
			if (slot->running.is_valid() && slot->running->phase != PHASE_DONE) {
				const WorkerThreadPool::TaskID caller_task = WorkerThreadPool::get_singleton()->get_caller_task_id();
				if (caller_task != WorkerThreadPool::INVALID_TASK_ID) {
					// A pool thread cannot help the save it waits for: it always yields.
					yielders.push_back(caller_task);
					lock.temp_unlock();
					WorkerThreadPool::get_singleton()->yield();
					lock.temp_relock();
					yielders.erase(caller_task);
				} else {
					if (!slot->cond_var) {
						slot->cond_var = memnew(ConditionVariable);
					}
					slot->awaiters_count++;
					slot->cond_var->wait(lock);
					slot = slots.getptr(local_path);
					slot->awaiters_count--;
					if (slot->awaiters_count == 0) {
						memdelete(slot->cond_var);
						slot->cond_var = nullptr;
					}
				}
				continue; // The slot may have been posted a new running request meanwhile.
			}
			slot->external_writers++;
			superseded_request = _take_pending_locked(*slot);
			if (superseded_request.is_valid() && superseded_request->payload_kind == PAYLOAD_TEMP_FILE) {
				removed_temp_files.push_back(superseded_request->temp_path);
			}
			break;
		}
	}
	// No request writes `<path>.tmp` now: the running one is done and no new one starts while this writer runs.
	for (const String &temp : removed_temp_files) {
		DirAccess::remove_absolute(temp);
	}
	if (superseded_request.is_valid()) {
		_push_flush(superseded_request);
	}
}

SaveRequest::ExternalWriteGuard::~ExternalWriteGuard() {
	Ref<SaveRequest> waiting;
	bool missing_slot = false;
	{
		MutexLock lock(mutex);
		Slot *slot = slots.getptr(local_path);
		if (!slot) {
			missing_slot = true;
		} else if (--slot->external_writers > 0) {
			return;
		} else if (slot->pending.is_valid() && slot->running.is_null()) {
			// A request came in while this writer ran: a flush on the main thread starts it.
			waiting = slot->pending;
			if (waiting->flush_queued) {
				waiting.unref();
			} else {
				waiting->flush_queued = true;
			}
		} else if (slot->running.is_null() && slot->pending.is_null() && slot->awaiters_count == 0) {
			slots.erase(local_path);
		}
	}
	// Printed after the lock is released.
	ERR_FAIL_COND_MSG(missing_slot, vformat("No save slot for '%s' at the end of a write.", local_path));
	if (waiting.is_valid()) {
		_push_flush(waiting);
	}
}

// Under `mutex`. Removes the pending request of a slot and marks it superseded; its next flush ends it CANCELED.
Ref<SaveRequest> SaveRequest::_take_pending_locked(Slot &p_slot) {
	Ref<SaveRequest> old = p_slot.pending;
	if (old.is_null()) {
		return old;
	}
	p_slot.pending.unref();
	old->superseded = true;
	old->flush_queued = true;
	return old;
}

void SaveRequest::_set_result(State p_state, Error p_error, const String &p_message) {
	state = p_state;
	result = ResourceSaveResult::create(path, p_error, p_message);
	if (p_state == STATE_FINISHED) {
		progress = 1.0;
	}
}

void SaveRequest::_fail_at_call(Error p_error, const String &p_message) {
	_set_result(STATE_FAILED, p_error, p_message);
	MutexLock lock(mutex);
	phase = PHASE_DONE;
	signal_pending = true;
	flush_queued = true;
}

void SaveRequest::_push_flush(const Ref<SaveRequest> &p_request) {
	// The bound reference keeps the request alive until its signals are out, even when the game dropped it.
	MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&SaveRequest::_flush).bind(p_request));
}

Error SaveRequest::_serialize(const Ref<Resource> &p_resource) {
	Error err = ERR_FILE_UNRECOGNIZED;
	for (const Ref<ResourceFormatSaver> &format_saver : ResourceSaver::_get_savers()) {
		if (!format_saver->recognize(p_resource) || !format_saver->recognize_path(p_resource, path)) {
			continue;
		}

		const String old_path = p_resource->get_path();
		if (flags & ResourceSaver::FLAG_CHANGE_PATH) {
			p_resource->set_path(local_path);
		}

		Ref<FileAccessBuffer> buffer;
		buffer.instantiate();
		buffer->open_custom();
		String magic;
		err = format_saver->save_to_file(p_resource, path, flags, buffer, magic);
		buffer->close();
		if (err == OK) {
			payload_kind = PAYLOAD_BYTES;
			payload = buffer->get_data();
			compression_magic = magic;
			bytes_total = payload.size();
		} else if (err == ERR_UNAVAILABLE) {
			// This saver writes only by path: it writes `<path>.tmp` now, as any other writer on the path.
			buffer.unref();
			payload_kind = PAYLOAD_TEMP_FILE;
			ExternalWriteGuard guard(local_path);
			err = format_saver->save(p_resource, temp_path, flags);
			if (err != OK && FileAccess::exists(temp_path)) {
				DirAccess::remove_absolute(temp_path);
			}
		}

		if (flags & ResourceSaver::FLAG_CHANGE_PATH) {
			p_resource->set_path(old_path);
		}

		if (err == OK) {
#ifdef TOOLS_ENABLED
			// The bytes show the resource at this moment; a later edit marks it edited again.
			p_resource->set_edited(false);
#endif
			return OK;
		}
	}
	return err;
}

Ref<SaveRequest> SaveRequest::create(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<SaveRequest> request;
	request.instantiate();
	request->flags = p_flags;
	request->path = (p_path.is_empty() && p_resource.is_valid()) ? p_resource->get_path() : p_path;

	if (!Thread::is_main_thread()) {
		request->_fail_at_call(ERR_UNAVAILABLE, "ResourceSaver.save_threaded_request() runs only on the main thread.");
	} else if (p_resource.is_null()) {
		request->_fail_at_call(ERR_INVALID_PARAMETER, "The resource to save is null.");
	} else if (request->path.is_empty()) {
		request->_fail_at_call(ERR_INVALID_PARAMETER, "Can't save resource to empty path. Provide non-empty path or a Resource with non-empty resource_path.");
	}
	if (request->state != STATE_RUNNING) {
		_push_flush(request);
		return request;
	}

	request->local_path = ProjectSettings::get_singleton()->localize_path(request->path);
	request->temp_path = request->path + ".tmp";
	request->resource_id = p_resource->get_instance_id();

	Error err;
	String message;
	{
		ResourceErrorCapture error_capture;
		err = request->_serialize(p_resource);
		if (err != OK) {
			message = error_capture.get_message();
		}
	}
	if (err != OK) {
		request->_fail_at_call(err, message);
		_push_flush(request);
		return request;
	}

	LocalVector<EndAction> actions;
	Vector<String> removed_temp_files;
	Ref<SaveRequest> superseded_request;
	bool push_own_flush = false;
	{
		MutexLock lock(mutex);
		Slot *slot = slots.getptr(request->local_path);
		if (!slot) {
			slot = &slots.insert(request->local_path, Slot())->value;
		}
		if (slot->running.is_valid() || slot->external_writers > 0) {
			// One running, at most one pending: a newer request replaces the pending one.
			superseded_request = _take_pending_locked(*slot);
			if (superseded_request.is_valid() && superseded_request->payload_kind == PAYLOAD_TEMP_FILE) {
				removed_temp_files.push_back(superseded_request->temp_path);
			}
			slot->pending = request;
		} else {
			slot->running = request;
			_post_locked(lock, request);
			if (request->phase == PHASE_DONE) {
				// The pool ran the task inside add_native_task() (no threads, e.g. the web export).
				_end_locked(lock, request, actions);
				_start_next_locked(lock, request->local_path, actions);
			}
		}
		if (request->signal_pending && !request->flush_queued) {
			request->flush_queued = true;
			push_own_flush = true;
		}
	}
	// A pending request is never running, and the running one is done: nobody writes `<path>.tmp` now.
	for (const String &temp : removed_temp_files) {
		DirAccess::remove_absolute(temp);
	}
	if (superseded_request.is_valid()) {
		_push_flush(superseded_request);
	}
	if (push_own_flush) {
		_push_flush(request);
	}
	_run_end_actions(actions);
	return request;
}

// Under `mutex`; releases it around the pool call, as a plain BinaryMutex does not simulate recursion.
void SaveRequest::_post_locked(MutexLock<BinaryMutex> &p_lock, const Ref<SaveRequest> &p_request) {
	p_lock.temp_unlock();
	const WorkerThreadPool::TaskID tid = WorkerThreadPool::get_singleton()->add_native_task(&SaveRequest::_run_task, p_request.ptr(), false, "Save " + p_request->path);
	p_lock.temp_relock();
	p_request->task_id = tid;
}

bool SaveRequest::_on_chunk(void *p_userdata, uint64_t p_done) {
	SaveRequest *request = static_cast<SaveRequest *>(p_userdata);
	bool push = false;
	{
		MutexLock lock(mutex);
		if (request->phase == PHASE_CANCELING) {
			return false;
		}
		request->bytes_done = p_done;
		if (!request->flush_queued) {
			request->flush_queued = true;
			push = true;
		}
	}
	if (push) {
		_push_flush(Ref<SaveRequest>(request));
	}
	return true;
}

Error SaveRequest::_write_temp(String &r_message, bool &r_opened) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(temp_path, FileAccess::WRITE, &err);
	r_opened = f.is_valid();
	if (f.is_null()) {
		r_message = vformat("Cannot create file '%s'.", temp_path);
		return err != OK ? err : ERR_CANT_CREATE;
	}

	const uint8_t *data = payload.ptr();
	const uint64_t size = payload.size();
	if (!compression_magic.is_empty()) {
		err = FileAccessCompressed::write_compressed(f, compression_magic, FileAccessCompressed::DEFAULT_MODE, FileAccessCompressed::DEFAULT_BLOCK_SIZE, data, size, &SaveRequest::_on_chunk, this);
	} else {
		for (uint64_t offset = 0; offset < size; offset += SAVE_CHUNK_SIZE) {
			const uint64_t length = MIN(SAVE_CHUNK_SIZE, size - offset);
			if (!f->store_buffer(data + offset, length)) {
				err = ERR_FILE_CANT_WRITE;
				break;
			}
			if (!_on_chunk(this, offset + length)) {
				err = ERR_SKIP;
				break;
			}
		}
	}
	if (err == OK) {
		f->flush(); // The last bytes are still in memory; close() does not tell whether they were written.
	}
	const Error file_error = f->get_error();
	if (err != ERR_SKIP && file_error == ERR_FILE_DISK_FULL) {
		err = ERR_FILE_DISK_FULL; // Only with `application/run/specific_errors`.
	} else if (err == OK && file_error != OK && file_error != ERR_FILE_EOF) {
		err = ERR_FILE_CANT_WRITE;
	}
	f->close();
	if (err != OK && err != ERR_SKIP) {
		r_message = vformat("Cannot write file '%s'.", temp_path);
	}
	return err;
}

// Under `mutex`. Stores the outcome, wakes the waiting writers and marks a flush. Returns true when the caller must
// push the flush after unlocking.
bool SaveRequest::_end_task_locked(Error p_error, const String &p_message, bool p_temp_kept) {
	outcome_error = p_error;
	outcome_message = p_message;
	temp_kept = p_temp_kept;
	phase = PHASE_DONE;
	Slot *slot = slots.getptr(local_path);
	if (slot && slot->cond_var) {
		slot->cond_var->notify_all();
	}
	for (WorkerThreadPool::TaskID tid : yielders) {
		WorkerThreadPool::get_singleton()->notify_yield_over(tid);
	}
	if (flush_queued) {
		return false;
	}
	flush_queued = true;
	return true;
}

// Error of a failed replace: `p_before` if it names a cause, else the cause that opening the target names, as in
// ResourceSaver.save().
static Error get_replace_failure(const String &p_target, Error p_before) {
	if (!is_specific_errors_enabled() || (p_before != ERR_FILE_CANT_WRITE && p_before != FAILED)) {
		return p_before;
	}
	if (!FileAccess::exists(p_target) && !DirAccess::dir_exists_absolute(p_target)) {
		return p_before; // On Android, READ_WRITE can create a missing file.
	}
	Error open_error = OK;
	FileAccess::open(p_target, FileAccess::READ_WRITE, &open_error); // Does not empty the file.
	if (open_error == ERR_FILE_IS_DIRECTORY || open_error == ERR_FILE_NO_PERMISSION || open_error == ERR_FILE_ALREADY_IN_USE) {
		return open_error;
	}
	return p_before;
}

void SaveRequest::_run_task(void *p_userdata) {
	SaveRequest *request = static_cast<SaveRequest *>(p_userdata);
	Error err = OK;
	String message;
	bool temp_kept = false;
	bool remove_temp = false;

	bool canceled = false;
	{
		MutexLock lock(mutex);
		if (request->phase == PHASE_CANCELING) {
			canceled = true;
		} else {
			request->phase = PHASE_WRITING;
		}
	}
	if (canceled) {
		// A BYTES request has not touched `<path>.tmp` yet; a TEMP_FILE request wrote it at the call.
		remove_temp = request->payload_kind == PAYLOAD_TEMP_FILE;
		err = ERR_SKIP;
	} else {
		if (request->payload_kind == PAYLOAD_BYTES) {
			bool opened = false;
			err = request->_write_temp(message, opened);
			request->payload.clear();
			// A failed open (for example `<path>.tmp` is a folder) does not delete what is there.
			remove_temp = err != OK && opened;
		}
		if (err == OK) {
			MutexLock lock(mutex);
			if (request->phase == PHASE_CANCELING) {
				err = ERR_SKIP;
				remove_temp = true;
			} else {
				request->phase = PHASE_REPLACING; // From here on cancel() does nothing.
			}
		}
	}
	if (remove_temp) {
		DirAccess::remove_absolute(request->temp_path);
	}

	if (err == OK) {
		Ref<DirAccess> da = DirAccess::create_for_path(request->path);
		err = da.is_valid() ? da->replace_file(request->temp_path, request->path) : ERR_CANT_CREATE;
		if (err != OK) {
			err = get_replace_failure(request->path, err);
			temp_kept = true;
			message = vformat("Cannot replace '%s'. The saved data is kept in '%s'.", request->path, request->temp_path);
		}
	}

	bool push = false;
	{
		MutexLock lock(mutex);
		push = request->_end_task_locked(err, message, temp_kept);
	}
	if (push) {
		_push_flush(Ref<SaveRequest>(request));
	}
}

// Under `mutex`, main thread. The flush body: waits for the task once, sets the public end state and lets the slot go.
void SaveRequest::_end_locked(MutexLock<BinaryMutex> &p_lock, const Ref<SaveRequest> &p_request, LocalVector<EndAction> &r_actions) {
	if (p_request->task_id != WorkerThreadPool::INVALID_TASK_ID) {
		const WorkerThreadPool::TaskID tid = p_request->task_id;
		p_request->task_id = WorkerThreadPool::INVALID_TASK_ID;
		p_lock.temp_unlock();
		WorkerThreadPool::get_singleton()->wait_for_task_completion(tid);
		p_lock.temp_relock();
	}
	if (p_request->state != STATE_RUNNING) {
		return;
	}

	if (p_request->outcome_error == OK) {
		p_request->_set_result(STATE_FINISHED, OK, String());
	} else if (p_request->outcome_error == ERR_SKIP) {
		p_request->_set_result(STATE_CANCELED, pick_specific_error(ERR_CANCELED, ERR_SKIP), "The save was canceled.");
	} else {
		p_request->_set_result(STATE_FAILED, p_request->outcome_error, p_request->outcome_message);
	}
	p_request->payload.clear();
	p_request->signal_pending = p_request->state != STATE_CANCELED;
	r_actions.push_back({ p_request->resource_id, p_request->path, p_request->state });

	Slot *slot = slots.getptr(p_request->local_path);
	if (slot && slot->running == p_request) {
		slot->running.unref();
	}
}

// Under `mutex`, main thread. Starts the pending request of a free path; ends at once a request the pool ran inline,
// so pending saves end in call order. Erases an empty slot.
void SaveRequest::_start_next_locked(MutexLock<BinaryMutex> &p_lock, const String &p_local_path, LocalVector<EndAction> &r_actions) {
	while (true) {
		Slot *slot = slots.getptr(p_local_path);
		if (!slot || slot->running.is_valid() || slot->external_writers > 0) {
			return;
		}
		if (slot->pending.is_null()) {
			if (slot->awaiters_count == 0) {
				slots.erase(p_local_path);
			}
			return;
		}
		Ref<SaveRequest> next = slot->pending;
		slot->pending.unref();
		slot->running = next;
		_post_locked(p_lock, next);
		if (next->phase != PHASE_DONE) {
			return;
		}
		_end_locked(p_lock, next, r_actions);
		if (next->signal_pending && !next->flush_queued) {
			next->flush_queued = true;
			p_lock.temp_unlock();
			_push_flush(next);
			p_lock.temp_relock();
		}
	}
}

void SaveRequest::_run_end_actions(const LocalVector<EndAction> &p_actions) {
	for (const EndAction &action : p_actions) {
		Resource *resource = ObjectDB::get_instance<Resource>(action.resource_id);
		if (!resource) {
			continue; // A save never keeps the game's resource alive.
		}
		if (action.state != STATE_FINISHED) {
#ifdef TOOLS_ENABLED
			resource->set_edited(true);
#endif
			continue;
		}
#ifdef TOOLS_ENABLED
		if (ResourceSaver::timestamp_on_save) {
			resource->set_last_modified_time(FileAccess::get_modified_time(action.path));
		}
#endif
		if (ResourceSaver::save_callback && action.path.begins_with("res://")) {
			ResourceSaver::save_callback(Ref<Resource>(resource), action.path);
		}
	}
}

void SaveRequest::_flush(const Ref<SaveRequest> &p_request) {
	LocalVector<EndAction> actions;
	bool emit_end = false;
	bool emit_changed = false;
	{
		MutexLock lock(mutex);
		p_request->flush_queued = false;
		if (p_request->state == STATE_RUNNING) {
			if (p_request->superseded) {
				p_request->_set_result(STATE_CANCELED, pick_specific_error(ERR_CANCELED, ERR_SKIP), "A newer save to the same path replaced this one.");
				p_request->payload.clear();
				// No edited mark: the newer save that superseded it already wrote or writes the resource.
			} else if (p_request->phase == PHASE_DONE) {
				_end_locked(lock, p_request, actions);
				_start_next_locked(lock, p_request->local_path, actions);
			} else if (p_request->task_id == WorkerThreadPool::INVALID_TASK_ID) {
				// A pending request whose path became free while another writer ran.
				_start_next_locked(lock, p_request->local_path, actions);
			}
		}
		if (p_request->state == STATE_RUNNING && p_request->bytes_total > 0) {
			const float new_progress = float(double(p_request->bytes_done) / double(p_request->bytes_total));
			if (new_progress != p_request->progress) {
				p_request->progress = new_progress;
				emit_changed = true;
			}
		}
		emit_end = p_request->signal_pending;
		p_request->signal_pending = false;
	}
	_run_end_actions(actions);

	if (emit_end) {
		if (p_request->state == STATE_FINISHED) {
			p_request->emit_signal(SNAME("finished"));
		} else if (p_request->state == STATE_FAILED) {
			p_request->emit_signal(SNAME("failed"), p_request->result->get_error());
		}
	} else if (emit_changed) {
		p_request->emit_signal(CoreStringName(changed));
	}
}

void SaveRequest::cancel() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "SaveRequest.cancel() runs only on the main thread.");
	if (state != STATE_RUNNING) {
		return;
	}
	Ref<SaveRequest> self(this);
	String removed_temp;
	{
		MutexLock lock(mutex);
		Slot *slot = slots.getptr(local_path);
		if (slot && slot->pending == self) {
			// A pending request was never posted: it ends at once.
			slot->pending.unref();
			if (payload_kind == PAYLOAD_TEMP_FILE) {
				removed_temp = temp_path;
			}
			// An external writer may have released this request already (running is null): nothing else ends the slot.
			if (slot->running.is_null() && slot->external_writers == 0 && slot->awaiters_count == 0) {
				slots.erase(local_path);
			}
		} else if (superseded) {
			return; // Its queued flush ends it CANCELED.
		} else {
			if (phase == PHASE_QUEUED || phase == PHASE_WRITING) {
				phase = PHASE_CANCELING; // The worker stops; the flush after it shows CANCELED.
			}
			return;
		}
	}
	_set_result(STATE_CANCELED, pick_specific_error(ERR_CANCELED, ERR_SKIP), "The save was canceled.");
	payload.clear();
	if (!removed_temp.is_empty()) {
		DirAccess::remove_absolute(removed_temp);
	}
	LocalVector<EndAction> actions;
	actions.push_back({ resource_id, path, STATE_CANCELED });
	_run_end_actions(actions);
}

void SaveRequest::clear_tasks() {
	MutexLock lock(mutex);
	while (true) {
		for (WorkerThreadPool::TaskID tid : yielders) {
			WorkerThreadPool::get_singleton()->notify_yield_over(tid);
		}
		if (slots.is_empty()) {
			break;
		}
		for (KeyValue<String, Slot> &E : slots) {
			if (E.value.cond_var) {
				E.value.cond_var->notify_all();
			}
		}

		lock.temp_unlock();
		if (MessageQueue::get_singleton()) {
			MessageQueue::get_singleton()->flush();
		}
		OS::get_singleton()->delay_usec(1000);
		lock.temp_relock();
	}
}

void SaveRequest::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_path"), &SaveRequest::get_path);
	ClassDB::bind_method(D_METHOD("get_flags"), &SaveRequest::get_flags);
	ClassDB::bind_method(D_METHOD("get_state"), &SaveRequest::get_state);
	ClassDB::bind_method(D_METHOD("get_progress"), &SaveRequest::get_progress);
	ClassDB::bind_method(D_METHOD("get_result"), &SaveRequest::get_result);
	ClassDB::bind_method(D_METHOD("cancel"), &SaveRequest::cancel);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "path"), "", "get_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flags", PROPERTY_HINT_FLAGS, "Relative Paths,Bundle Resources,Change Path,Omit Editor Properties,Save Big Endian,Compress,Replace Subresource Paths"), "", "get_flags");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "Running,Finished,Failed,Canceled"), "", "get_state");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "progress", PROPERTY_HINT_RANGE, "0,1,0.001"), "", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "result", PROPERTY_HINT_RESOURCE_TYPE, "ResourceSaveResult"), "", "get_result");

	ADD_SIGNAL(MethodInfo("changed"));
	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error")));

	BIND_ENUM_CONSTANT(STATE_RUNNING);
	BIND_ENUM_CONSTANT(STATE_FINISHED);
	BIND_ENUM_CONSTANT(STATE_FAILED);
	BIND_ENUM_CONSTANT(STATE_CANCELED);
}
