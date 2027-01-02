/**************************************************************************/
/*  load_request_data.cpp                                                 */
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

#include "load_request_data.h"

#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/container_type_validate.h"

static constexpr uint64_t PUBLISH_USEC = 16000; // The worker reports its progress about once per frame.

static Ref<DataResult> _error(Error p_error, const String &p_message) {
	return DataResult::create(Variant(), p_error, p_message);
}

// The formats.

// Like `duplicate(true)`, which cuts everything below 100 levels off. False: too deep, or a list that holds itself.
static bool _copy_deep(const Variant &p_value, int p_depth, Variant &r_copy) {
	if (p_value.get_type() != Variant::ARRAY && p_value.get_type() != Variant::DICTIONARY) {
		r_copy = p_value.get_type() == Variant::OBJECT ? p_value : p_value.duplicate(); // An object stays shared.
		return true;
	}
	if (p_depth > Variant::MAX_RECURSION_DEPTH) {
		return false;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array source = p_value;
		Array copy;
		copy.set_typed(source.get_element_type());
		copy.resize(source.size());
		for (int idx = 0; idx < source.size(); idx++) {
			Variant element;
			if (!_copy_deep(source[idx], p_depth + 1, element)) {
				return false;
			}
			copy[idx] = element;
		}
		r_copy = copy;
		return true;
	}
	const Dictionary source = p_value;
	Dictionary copy;
	copy.set_typed(source.get_key_type(), source.get_value_type());
	copy.reserve(source.size());
	for (const KeyValue<Variant, Variant> &kv : source) {
		Variant key;
		Variant value;
		if (!_copy_deep(kv.key, p_depth + 1, key) || !_copy_deep(kv.value, p_depth + 1, value)) {
			return false;
		}
		copy[key] = value;
	}
	r_copy = copy;
	return true;
}

Ref<DataResult> DataFormat::copy_deep(const Variant &p_value, Variant &r_copy) {
	if (_copy_deep(p_value, 1, r_copy)) {
		return Ref<DataResult>();
	}
	return _error(ERR_INVALID_DATA, vformat("The value is nested deeper than %d levels.", int(Variant::MAX_RECURSION_DEPTH)));
}

Ref<DataResult> DataFormat::take_values(const Variant &p_values, bool p_needs_copy, Variant &r_values) {
	if (p_needs_copy) {
		return copy_deep(p_values, r_values);
	}
	r_values = p_values;
	return Ref<DataResult>();
}

// `assign()` gives no result, and the size says nothing when the target had as many values before: an empty container of the
// same type tells whether the values fit.
bool DataFormat::assign_list(Array p_target, const Array &p_values) {
	Array checked;
	checked.set_typed(p_target.get_element_type());
	checked.assign(p_values);
	if (checked.size() != p_values.size()) {
		return false;
	}
	p_target.assign(checked);
	return true;
}

bool DataFormat::assign_dictionary(Dictionary p_target, const Dictionary &p_values) {
	Dictionary checked;
	checked.set_typed(p_target.get_key_type(), p_target.get_value_type());
	checked.assign(p_values);
	if (checked.size() != p_values.size()) {
		return false;
	}
	p_target.assign(checked);
	return true;
}

Ref<DataResult> DataFormat::copy_values(DataJob &r_job, const Variant &p_value) {
	return copy_deep(p_value, r_job.values);
}

Ref<DataResult> DataFormat::read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) {
	return _error(ERR_UNAVAILABLE, "This format cannot be loaded in the background.");
}

Ref<DataResult> DataFormat::build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) {
	r_object = p_block.records[p_record];
	return Ref<DataResult>();
}

Ref<DataResult> DataFormat::fill_target(const DataJob &p_job) {
	const Array built = p_job.built;
	if (p_job.target.get_type() == Variant::ARRAY) {
		Array list = p_job.target;
		if (list.is_read_only()) {
			return _error(ERR_INVALID_PARAMETER, "The target list is read-only.");
		}
		return assign_list(list, built) ? Ref<DataResult>() : _error(ERR_INVALID_DATA, "A value does not fit the type of the target list.");
	}
	if (built.size() != 1) {
		return _error(ERR_INVALID_DATA, vformat("The target takes one value, the file has %d.", built.size()));
	}
	if (p_job.target.get_type() == Variant::DICTIONARY && built[0].get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_job.target;
		const Dictionary source = built[0];
		if (dictionary.is_read_only()) {
			return _error(ERR_INVALID_PARAMETER, "The target dictionary is read-only.");
		}
		return assign_dictionary(dictionary, source) ? Ref<DataResult>() : _error(ERR_INVALID_DATA, "A value does not fit the type of the target dictionary.");
	}
	return DataMapper::get_singleton()->try_from_values_into(built[0], p_job.target);
}

Ref<DataResult> DataFormat::write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) {
	return _error(ERR_UNAVAILABLE, "This format cannot be saved in the background.");
}

Ref<DataResult> DataFormat::commit_write(DataJob &r_job) {
	String replaced;
	for (FileEntry &file : r_job.files) {
		const Error err = FileAccess::replace_with_temp(file.temp_path, file.path);
		file.temp_path = String(); // Moved, removed, or kept as the last copy.
		if (err != OK) {
			const String message = vformat("Cannot replace \"%s\".", file.path);
			return _error(err, replaced.is_empty() ? message : message + vformat(" Already replaced: %s.", replaced));
		}
		replaced += (replaced.is_empty() ? "\"" : ", \"") + file.path + "\"";
	}
	return Ref<DataResult>();
}

void DataBuiltObjects::add(const Variant &p_value) {
	const Object *object = p_value.get_validated_object();
	if (object && !object->is_ref_counted()) {
		ids.push_back(object->get_instance_id());
	}
}

DataBuiltObjects::~DataBuiltObjects() {
	for (const ObjectID &id : ids) {
		if (Object *object = ObjectDB::get_instance(id)) {
			memdelete(object);
		}
	}
}

// The requests.

struct DataRequests::Run {
	enum Phase : uint8_t {
		QUEUED,
		WORKING,
		WRITTEN, // The temporary files are complete, a load still reads the old ones.
		REPLACING, // From here on `cancel()` does nothing.
		ENDED,
	};

	Ref<LoadRequest> request; // Keeps the request alive, also without a variable that holds it.
	DataJob *job = nullptr;
	DataFormat *format = nullptr;
	LocalVector<String> keys; // The files, one spelling per file.
	bool write = false;
	bool build_on_worker = false;
	SafeFlag canceled;

	// Under `mutex`.
	Phase phase = QUEUED;
	bool working = false; // A task runs.
	bool read_all = false;
	Ref<DataResult> result;
	PackedStringArray warnings;

	// Of the step that reads or writes.
	int64_t records = 0; // Read or written so far, shown to the main thread from time to time.
	uint64_t published_usec = 0;
	bool opened = false; // A save: its temporary files may exist.

	// Main thread.
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	int64_t reported = 0;
	int next_record = 0; // Of the first waiting block.
	bool queued = false; // Waits for its part of the frame.
	bool building = false;
};

// The list of the finished objects. With the type of the target every object is checked when it is built, and the target
// takes the whole list at once: a check of 100,000 objects in the last step is longer than a frame may be.
static Array _make_built(const Variant &p_target) {
	Array built;
	if (p_target.get_type() == Variant::ARRAY) {
		const ContainerType type = Array(p_target).get_element_type();
		// Nodes can be freed before the last step, only its check finds them. Values of other types are converted there.
		if (type.variant_type == Variant::OBJECT && ClassDB::is_parent_class(type.class_name, SNAME("RefCounted"))) {
			built.set_typed(type);
		}
	}
	return built;
}

static String _get_file_key(const String &p_path) {
	const String key = ProjectSettings::get_singleton()->globalize_path(p_path).simplify_path();
#ifdef WINDOWS_ENABLED
	return key.to_lower();
#else
	return key;
#endif
}

Ref<LoadRequest> DataRequests::_start(DataFormat *p_format, LoadRequest::Kind p_kind, const Vector<String> &p_paths, const Variant &p_value, const Ref<RefCounted> &p_options, const Ref<DataLayout> &p_layout, bool p_build_on_worker) {
	if (!Thread::is_main_thread()) {
		memdelete(p_format);
		ERR_FAIL_V_MSG(Ref<LoadRequest>(), "LoadRequest: a data file can only be requested on the main thread.");
	}
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = p_kind;
	request->data = memnew(DataJob);
	DataJob &job = *request->data;
	job.options = p_options;
	job.layout = p_layout;
	for (const String &path : p_paths) {
		job.files.push_back({ path, String() });
	}

	Run *run = memnew(Run);
	run->request = request;
	run->job = request->data;
	run->format = p_format;
	run->write = p_kind == LoadRequest::KIND_DATA_WRITE;
	run->build_on_worker = p_build_on_worker;
	if (run->write) {
		if (_check(run, p_format->copy_values(job, p_value)) && job.records_total == 0) {
			job.records_total = job.values.get_type() == Variant::ARRAY ? Array(job.values).size() : 1;
		}
		for (FileEntry &file : job.files) {
			file.temp_path = file.path + ".tmp";
		}
	} else {
		job.target = p_value;
		job.built = _make_built(p_value);
		_check_target(run);
	}
	for (const FileEntry &file : job.files) {
		run->keys.push_back(_get_file_key(file.path));
	}
	request->step_name = job.files.is_empty() ? String(run->write ? "serialize" : "deserialize") : job.files[0].path;

	int waiting = 0;
	{
		MutexLock lock(mutex);
		runs.push_back(run);
		for (const Run *other : runs) {
			waiting += run->write && other->phase == Run::QUEUED && _share_file(other, run) && _is_save_ahead_locked(other) ? 1 : 0;
		}
	}
	if (waiting == WAITING_SAVES_WARNING) {
		WARN_PRINT(vformat("LoadRequest: %d saves of \"%s\" wait for each other. The game saves faster than the file is written.", waiting, request->step_name));
	}
	request->_begin();
	LoadRequest::_watch_quit();
	flush();
	return request;
}

Ref<LoadRequest> DataRequests::start_read(DataFormat *p_format, const Vector<String> &p_paths, const Variant &p_target, const Ref<RefCounted> &p_options, const Ref<DataLayout> &p_layout, bool p_build_on_worker) {
	return _start(p_format, LoadRequest::KIND_DATA_READ, p_paths, p_target, p_options, p_layout, p_build_on_worker);
}

Ref<LoadRequest> DataRequests::start_write(DataFormat *p_format, const Vector<String> &p_paths, const Variant &p_value, const Ref<RefCounted> &p_options, const Ref<DataLayout> &p_layout) {
	return _start(p_format, LoadRequest::KIND_DATA_WRITE, p_paths, p_value, p_options, p_layout, false);
}

bool DataRequests::is_writing(const String &p_path) {
	const String key = _get_file_key(p_path);
	MutexLock lock(mutex);
	for (const Run *run : runs) {
		if (run->write && run->keys.has(key)) {
			return true;
		}
	}
	return false;
}

String DataRequests::get_busy_message(const String &p_path) {
	return vformat("Saving \"%s\" failed: a background save writes this file. Use request_serialize_to_file(), it waits.", p_path);
}

DataRequests::Run *DataRequests::_find(const LoadRequest *p_request) {
	for (Run *run : runs) {
		if (run->request.ptr() == p_request) {
			return run;
		}
	}
	return nullptr;
}

bool DataRequests::_share_file(const Run *p_a, const Run *p_b) {
	for (const String &key : p_a->keys) {
		if (p_b->keys.has(key)) {
			return true;
		}
	}
	return false;
}

bool DataRequests::_is_save_ahead_locked(const Run *p_run) {
	for (const Run *other : runs) {
		if (other == p_run) {
			return false;
		}
		if (other->write && _share_file(other, p_run)) {
			return true;
		}
	}
	return false;
}

bool DataRequests::_is_read_locked(const Run *p_run) {
	for (const Run *other : runs) {
		if (!other->write && other->phase != Run::QUEUED && !other->read_all && _share_file(other, p_run)) {
			return true;
		}
	}
	return false;
}

bool DataRequests::_is_replaced_locked(const Run *p_run) {
	for (const Run *other : runs) {
		if (other->write && other->phase == Run::REPLACING && _share_file(other, p_run)) {
			return true;
		}
	}
	return false;
}

void DataRequests::_end(Run *p_run, const Ref<DataResult> &p_result) {
	MutexLock lock(mutex);
	if (p_run->phase != Run::ENDED) { // The first error counts: the main thread builds while the worker reads.
		p_run->result = p_result;
		p_run->phase = Run::ENDED;
	}
}

bool DataRequests::_check(Run *p_run, const Ref<DataResult> &p_result) {
	if (p_result.is_null()) {
		return true;
	}
	if (!p_result->is_ok()) {
		_end(p_run, p_result);
		return false;
	}
	MutexLock lock(mutex);
	p_run->warnings.append_array(p_result->get_warnings());
	return true;
}

// The steps: on the worker, without threads in the frame.

void DataRequests::_run_task(void *p_run) {
	Run *run = static_cast<Run *>(p_run);
	do {
		_step(run);
	} while (run->write && !run->canceled.is_set() && (run->phase == Run::WORKING || run->phase == Run::REPLACING));
	{
		MutexLock lock(mutex);
		run->working = false;
	}
	LoadRequest::_queue_flush();
}

void DataRequests::_post(Run *p_run) {
	if (!use_worker.is_set() && !draining) {
		if (!p_run->queued) {
			p_run->queued = true;
			LoadRequest::_queue_build(p_run->request);
		}
		return;
	}
	{
		MutexLock lock(mutex);
		p_run->working = true;
	}
	if (use_worker.is_set()) {
		p_run->task_id = WorkerThreadPool::get_singleton()->add_native_task(&DataRequests::_run_task, p_run, false, "LoadRequest data file");
	} else {
		_run_task(p_run);
	}
}

void DataRequests::_step(Run *p_run) {
	if (p_run->write) {
		_write_step(p_run);
	} else {
		_read_step(p_run);
	}
}

void DataRequests::_write_step(Run *p_run) {
	DataJob &job = *p_run->job;
	if (p_run->phase == Run::REPLACING) {
		if (_check(p_run, p_run->format->commit_write(job))) {
			_end(p_run, DataResult::create(Variant(), OK, String(), 0, 0, String(), p_run->warnings));
		}
		return;
	}
	if (!p_run->opened) {
		// Before the first byte: from here on every temporary file is one of this save.
		for (const FileEntry &file : job.files) {
			const Error err = FileAccess::restore_temp(file.temp_path, file.path);
			if (err != OK) {
				_end(p_run, _error(err, vformat("Cannot write \"%s\".", file.path)));
				return;
			}
		}
		p_run->opened = true;
	}
	bool last = false;
	if (!_check(p_run, p_run->format->write_step(job, p_run->records, last))) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (!last && now - p_run->published_usec < PUBLISH_USEC) {
		return;
	}
	p_run->published_usec = now;
	{
		MutexLock lock(mutex);
		job.records_done = p_run->records;
		if (last && !p_run->canceled.is_set()) {
			// A load that reads the old file ends first: Windows cannot replace an open file.
			p_run->phase = _is_read_locked(p_run) ? Run::WRITTEN : Run::REPLACING;
		}
	}
	LoadRequest::_queue_flush();
}

void DataRequests::_read_step(Run *p_run) {
	DataJob &job = *p_run->job;
	if (!p_run->opened) {
		p_run->opened = true;
		// Without the file `get_size()` prints an error; the format reports it to the game.
		const int64_t size = job.files.is_empty() || !FileAccess::exists(job.files[0].path) ? 0 : MAX(FileAccess::get_size(job.files[0].path), int64_t(0));
		MutexLock lock(mutex);
		job.byte_size = size;
	}
	DataBlock block;
	bool last = false;
	if (!_check(p_run, p_run->format->read_block(job, use_worker.is_set() ? BLOCK_SIZE : BLOCK_SIZE_NO_THREADS, block, last))) {
		return;
	}
	if (p_run->build_on_worker) {
		Array objects;
		for (int idx = 0; idx < block.records.size(); idx++) {
			Variant object;
			if (p_run->canceled.is_set() || !_check(p_run, p_run->format->build_record(job, block, idx, object))) {
				return;
			}
			objects.push_back(object);
		}
		block.records = objects;
	}
	p_run->records += block.records.size();
	MutexLock lock(mutex);
	if (!block.records.is_empty()) {
		job.waiting.push_back(block);
	}
	if (last) {
		p_run->read_all = true;
		job.records_total = p_run->records;
	}
}

// Main thread.

bool DataRequests::_check_target(Run *p_run) {
	const Variant &target = p_run->job->target;
	bool freed = false;
	const bool valid = target.get_type() == Variant::ARRAY || target.get_type() == Variant::DICTIONARY || target.get_validated_object_with_check(freed) != nullptr;
	if (freed) {
		_end(p_run, _error(ERR_DOES_NOT_EXIST, "The target was freed."));
	} else if (!valid) {
		_end(p_run, _error(ERR_INVALID_PARAMETER, "The target is no list, dictionary or object."));
	}
	return valid && !freed;
}

// Builds objects until the time is over, at least one. The formats may run code of the game: it can cancel the request.
bool DataRequests::_build_records(Run *p_run, uint64_t p_left_usec) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	DataJob &job = *p_run->job;
	Array built = job.built;
	do {
		if (!_check_target(p_run)) {
			return false;
		}
		DataBlock block;
		bool found = false;
		bool read_all = false;
		{
			MutexLock lock(mutex);
			found = !job.waiting.is_empty();
			if (found) {
				block = job.waiting[0];
			}
			read_all = p_run->read_all;
		}
		if (!found && read_all) {
			{
				MutexLock lock(mutex);
				p_run->phase = Run::REPLACING;
			}
			if (_check(p_run, p_run->format->fill_target(job))) {
				_end(p_run, DataResult::create(job.target, OK, String(), 0, 0, String(), p_run->warnings));
			}
			return false;
		}
		if (!found) {
			if (use_worker.is_set()) {
				return false; // The flush after the next block goes on.
			}
			_step(p_run);
			if (p_run->phase == Run::ENDED) {
				return false;
			}
			continue;
		}
		Variant object = block.records[p_run->next_record];
		if (!p_run->build_on_worker && !_check(p_run, p_run->format->build_record(job, block, p_run->next_record, object))) {
			return false;
		}
		if (p_run->canceled.is_set()) {
			return false;
		}
		const int count = built.size();
		built.push_back(object);
		if (built.size() == count) { // Does not fit the type: the last step reports it.
			Array untyped;
			untyped.assign(built);
			untyped.push_back(object);
			built = untyped;
			job.built = built;
		}
		block.records[p_run->next_record] = Variant(); // Freed one by one: a whole block takes longer than a frame may.
		p_run->next_record++;
		MutexLock lock(mutex);
		job.records_done++;
		job.byte_done = block.byte_start + (block.byte_end - block.byte_start) * p_run->next_record / block.records.size();
		if (p_run->next_record == block.records.size()) {
			job.waiting.remove_at(0);
			p_run->next_record = 0;
		}
	} while (OS::get_singleton()->get_ticks_usec() - start < p_left_usec);
	return true;
}

bool DataRequests::build(LoadRequest *p_request, uint64_t p_left_usec) {
	Run *run = _find(p_request);
	if (!run) {
		return false;
	}
	bool more = false;
	run->building = true;
	bool ended = false;
	{
		MutexLock lock(mutex);
		ended = run->phase == Run::ENDED;
	}
	if (p_request->state == LoadRequest::STATE_RUNNING && !ended) {
		if (run->write) {
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			do {
				_step(run);
				more = run->phase == Run::WORKING || run->phase == Run::REPLACING;
			} while (more && OS::get_singleton()->get_ticks_usec() - start < p_left_usec);
		} else {
			more = _build_records(run, p_left_usec);
		}
	}
	run->building = false;
	run->queued = more;
	if (p_request->state == LoadRequest::STATE_RUNNING) {
		p_request->_mark_dirty(); // The flush shows the progress, reads the next block or ends the request.
	}
	return more;
}

// Moves one request on. False when it is over.
bool DataRequests::_advance(Run *p_run) {
	if (p_run->building) {
		return true;
	}
	LoadRequest *request = p_run->request.ptr();
	DataJob &job = *p_run->job;
	bool working = false;
	int64_t written = 0;
	{
		MutexLock lock(mutex);
		working = p_run->working;
		written = p_run->write ? job.records_done : 0;
	}
	if (written != p_run->reported && request->state == LoadRequest::STATE_RUNNING) {
		p_run->reported = written;
		request->_mark_dirty();
	}
	if (working) {
		return true;
	}
	if (p_run->task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_run->task_id); // Done already: releases the task.
		p_run->task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
	if (request->state != LoadRequest::STATE_RUNNING) {
		return false; // Canceled.
	}
	if (p_run->phase == Run::ENDED) {
		request->_end_data(p_run->result);
		return false;
	}
	bool post = p_run->write;
	bool build_now = false;
	{
		MutexLock lock(mutex);
		if (p_run->phase == Run::QUEUED) {
			if (p_run->write ? _is_save_ahead_locked(p_run) : _is_replaced_locked(p_run)) {
				return true;
			}
			p_run->phase = Run::WORKING;
		} else if (p_run->phase == Run::WRITTEN) {
			if (_is_read_locked(p_run)) {
				return true;
			}
			p_run->phase = Run::REPLACING;
		}
		if (!p_run->write) {
			post = use_worker.is_set() && !p_run->read_all && job.waiting.size() < 2;
			build_now = !use_worker.is_set() || p_run->read_all || !job.waiting.is_empty();
		}
	}
	if (build_now && !p_run->queued) {
		p_run->queued = true;
		LoadRequest::_queue_build(p_run->request);
	}
	if (post) {
		_post(p_run);
	}
	return true;
}

void DataRequests::_close_files(Run *p_run) {
	memdelete(p_run->format); // Closes its files.
	DataJob &job = *p_run->job;
	if (p_run->write && p_run->opened) {
		for (const FileEntry &file : job.files) {
			FileAccess::remove_temp(file.temp_path);
		}
	}
	job.target = Variant();
	job.values = Variant();
	job.built = Variant();
	job.waiting.clear();
}

void DataRequests::flush() {
	if (in_flush) {
		LoadRequest::_queue_flush(); // Asked for by code of the game that ran in this one.
		return;
	}
	in_flush = true;
	bool again = true;
	while (again) {
		again = false;
		for (uint32_t idx = 0; idx < runs.size();) {
			Run *run = runs[idx];
			if (_advance(run)) {
				idx++;
				continue;
			}
			// Closed before the next save of the file starts, both use the same temporary file.
			_close_files(run);
			{
				MutexLock lock(mutex);
				runs.remove_at(idx);
			}
			memdelete(run);
			again = true;
		}
	}
	in_flush = false;
}

bool DataRequests::cancel(LoadRequest *p_request) {
	Run *run = _find(p_request);
	if (!run) {
		return true;
	}
	MutexLock lock(mutex);
	if (run->phase == Run::REPLACING || run->phase == Run::ENDED) {
		return false;
	}
	run->canceled.set();
	return true;
}

double DataRequests::get_progress(const DataJob &p_job, bool p_write) {
	MutexLock lock(mutex);
	if (!p_write && p_job.byte_size > 0) {
		return CLAMP(double(p_job.byte_done) / double(p_job.byte_size), 0.0, 1.0);
	}
	return p_job.records_total > 0 ? CLAMP(double(p_job.records_done) / double(p_job.records_total), 0.0, 1.0) : 0.0;
}

int64_t DataRequests::get_count(const DataJob &p_job, bool p_total) {
	MutexLock lock(mutex);
	return p_total ? p_job.records_total : p_job.records_done;
}

void DataRequests::finish_all() {
	for (const Run *run : runs) {
		if (run->building) {
			return; // Called by code of the game inside a request.
		}
	}
	draining = true;
	while (!runs.is_empty() && !in_flush) {
		for (Run *run : runs) {
			if (!run->write) {
				run->request->cancel();
			}
		}
		flush();
		for (Run *run : runs) {
			if (run->task_id != WorkerThreadPool::INVALID_TASK_ID) {
				WorkerThreadPool::get_singleton()->wait_for_task_completion(run->task_id);
				run->task_id = WorkerThreadPool::INVALID_TASK_ID;
				break;
			}
		}
	}
	draining = false;
}
