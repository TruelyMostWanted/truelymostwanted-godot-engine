/**************************************************************************/
/*  load_request.cpp                                                      */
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

#include "load_request.h"

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_database.h"
#include "core/io/resource_importer.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#ifndef THREADS_ENABLED
#include "scene/main/scene_tree.h"
#endif

namespace {

// A file finished or reported a load step, or custom units completed on another thread.
struct LoadRequestEvent {
	ObjectID request;
	uint32_t file = 0;
	int step = 0;
	int steps = 0;
	Error error = OK;
	bool finished = false;
	int units = 0;
};

struct LoadRequestWaiter {
	ObjectID request;
	uint32_t file = 0;
};

struct LoadRequestRegistry {
	// Shared with the load threads.
	Mutex mutex;
	HashMap<String, LocalVector<LoadRequestWaiter>> waiters; // Local path -> files waiting for it.
	LocalVector<LoadRequestEvent> events;
	bool flush_queued = false;
	SafeNumeric<uint32_t> waiting; // Number of waiters; the load hooks return at once while it is 0.

	// Main thread only.
	HashMap<ObjectID, Ref<LoadRequest>> alive; // Requests with files that still load.
	LocalVector<ObjectID> dirty;
#ifndef THREADS_ENABLED
	LocalVector<ObjectID> step_queue;
	bool step_scheduled = false;
#endif
};

LoadRequestRegistry *registry = nullptr;

// Returns true if the caller has to queue a flush.
bool _queue_flush_locked(LoadRequestRegistry *p_registry) {
	const bool queue = !p_registry->flush_queued;
	p_registry->flush_queued = true;
	return queue;
}

String _parse_dependency(const String &p_dependency) {
	// Dependencies may be "uid::type::path" or a plain path.
	if (!p_dependency.contains("::")) {
		return p_dependency;
	}
	const String path = p_dependency.get_slice("::", p_dependency.get_slice_count("::") - 1);
	return path.is_empty() ? p_dependency.get_slice("::", 0) : path;
}

// Bytes of the file the loader opens (the imported file for imported resources); 0 if unknown.
int64_t _get_file_size(const String &p_path) {
	String path = p_path;
	if (ResourceFormatImporter::get_singleton()) {
		const String imported = ResourceFormatImporter::get_singleton()->get_internal_resource_path(p_path);
		if (!imported.is_empty()) {
			path = imported;
		}
	}
	path = ResourceLoader::path_remap(path);
	return FileAccess::exists(path) ? MAX(FileAccess::get_size(path), int64_t(0)) : 0;
}

} // namespace

// Registry and events.

void LoadRequest::initialize() {
	registry = memnew(LoadRequestRegistry);
	ResourceLoader::set_load_task_notify_func(&LoadRequest::_load_task_notify);
}

void LoadRequest::finalize() {
	ResourceLoader::set_load_task_notify_func(nullptr);
	LoadRequestRegistry *old = registry;
	registry = nullptr;
	if (old) {
		memdelete(old); // Releases the requests that still wait for files.
	}
}

// Any thread. Never prints: it runs inside load tasks.
void LoadRequest::_load_task_notify(const String &p_local_path, int p_step, int p_steps, Error p_error, bool p_finished) {
	LoadRequestRegistry *reg = registry;
	if (!reg || reg->waiting.get() == 0) {
		return;
	}
	bool queue = false;
	{
		MutexLock lock(reg->mutex);
		const LocalVector<LoadRequestWaiter> *found = reg->waiters.getptr(p_local_path);
		if (!found) {
			return;
		}
		for (const LoadRequestWaiter &waiter : *found) {
			LoadRequestEvent event;
			event.request = waiter.request;
			event.file = waiter.file;
			event.step = p_step;
			event.steps = p_steps;
			event.error = p_error;
			event.finished = p_finished;
			reg->events.push_back(event);
		}
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		// Load tasks run with a thread-local message queue: the flush goes to the main one.
		MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&LoadRequest::_flush));
	}
}

void LoadRequest::_push_units(ObjectID p_request, int p_units) {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	bool queue = false;
	{
		MutexLock lock(reg->mutex);
		LoadRequestEvent event;
		event.request = p_request;
		event.units = p_units;
		reg->events.push_back(event);
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&LoadRequest::_flush));
	}
}

void LoadRequest::_mark_dirty() {
	LoadRequestRegistry *reg = registry;
	if (dirty || !reg) {
		return;
	}
	dirty = true;
	reg->dirty.push_back(get_instance_id());
	bool queue = false;
	{
		MutexLock lock(reg->mutex);
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&LoadRequest::_flush));
	}
}

// Main thread: applies the events, then updates every changed request and emits its signals once, steps first.
void LoadRequest::_flush() {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	LocalVector<LoadRequestEvent> events;
	{
		MutexLock lock(reg->mutex);
		events = reg->events;
		reg->events.clear();
		reg->flush_queued = false;
	}
	for (const LoadRequestEvent &event : events) {
		LoadRequest *request = ObjectDB::get_instance<LoadRequest>(event.request);
		if (!request) {
			continue;
		}
		if (event.units > 0) {
			if (request->kind == KIND_CUSTOM) {
				request->completed_units = MIN(request->completed_units + event.units, request->total_units);
				request->_mark_dirty();
			}
			continue;
		}
		if (event.file >= request->files.size() || request->files[event.file].done) {
			continue;
		}
		if (event.finished) {
			request->_finish_file(event.file, event.error);
		} else if (event.steps > 0) {
			File &file = request->files[event.file];
			file.steps_total = event.steps;
			file.steps_done = MAX(file.steps_done, MIN(event.step, event.steps));
			request->_mark_dirty();
		}
	}

	// A request changes with its steps.
	LocalVector<Ref<LoadRequest>> changed;
	for (uint32_t idx = 0; idx < reg->dirty.size(); idx++) {
		LoadRequest *request = ObjectDB::get_instance<LoadRequest>(reg->dirty[idx]);
		if (!request) {
			continue;
		}
		if (request->parent && !request->parent->dirty) {
			request->parent->dirty = true;
			reg->dirty.push_back(request->parent->get_instance_id());
		}
		changed.push_back(Ref<LoadRequest>(request));
	}
	reg->dirty.clear();

	struct DeeperFirst {
		_FORCE_INLINE_ bool operator()(const Ref<LoadRequest> &p_a, const Ref<LoadRequest> &p_b) const {
			return p_a->_get_depth() > p_b->_get_depth();
		}
	};
	changed.sort_custom<DeeperFirst>();
	for (const Ref<LoadRequest> &request : changed) {
		request->dirty = false;
		const State before = request->state;
		request->_update_state();
		request->emit_signal(SNAME("changed"));
		if (before != STATE_RUNNING) {
			continue;
		}
		if (request->state == STATE_FINISHED) {
			request->emit_signal(SNAME("finished"));
			LoadRequest *owner = request->parent;
			if (owner && !owner->keep_finished_steps) {
				request->parent = nullptr;
				owner->steps.erase(request);
				owner->_mark_dirty();
			}
		} else if (request->state == STATE_FAILED) {
			request->emit_signal(SNAME("failed"), request->error);
		}
	}
}

int LoadRequest::_get_depth() const {
	int depth = 0;
	for (const LoadRequest *request = parent; request; request = request->parent) {
		depth++;
	}
	return depth;
}

// Steps.

StringName LoadRequest::_unique_name(const String &p_base) const {
	String candidate = p_base;
	for (int suffix = 2; get_step(candidate).is_valid(); suffix++) {
		candidate = vformat("%s_%d", p_base, suffix);
	}
	return candidate;
}

Ref<LoadRequest> LoadRequest::_add_step(const Ref<LoadRequest> &p_step, const StringName &p_name, const String &p_fallback_name) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), Ref<LoadRequest>(), "LoadRequest: steps can only be added on the main thread.");
	ERR_FAIL_COND_V_MSG(kind != KIND_GROUP, Ref<LoadRequest>(), "LoadRequest: only a group request (made with LoadRequest.new()) can have steps.");
	if (p_name != StringName()) {
		ERR_FAIL_COND_V_MSG(get_step(p_name).is_valid(), Ref<LoadRequest>(), vformat("LoadRequest: a step named \"%s\" already exists.", p_name));
		p_step->step_name = p_name;
	} else if (p_step->step_name == StringName() || get_step(p_step->step_name).is_valid()) {
		p_step->step_name = _unique_name(p_step->step_name == StringName() ? p_fallback_name : String(p_step->step_name));
	}
	p_step->parent = this;
	steps.push_back(p_step);
	if (state == STATE_RUNNING && p_step->state == STATE_IDLE) {
		p_step->_begin(); // Steps added to a running request start at once.
	}
	_mark_dirty();
	return p_step;
}

Ref<LoadRequest> LoadRequest::create_custom(const StringName &p_name, int p_total) {
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_CUSTOM;
	request->step_name = p_name;
	request->total_units = MAX(p_total, 0);
	return request;
}

Ref<LoadRequest> LoadRequest::add_resource(const String &p_path, const String &p_type_hint, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), Ref<LoadRequest>(), "LoadRequest: the path is empty.");
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_RESOURCE;
	request->source_path = p_path;
	request->source_type_hint = p_type_hint;
	return _add_step(request, p_name, p_path);
}

Ref<LoadRequest> LoadRequest::add_manifest(const Ref<FilesManifest> &p_manifest, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_manifest.is_null(), Ref<LoadRequest>(), "LoadRequest: the manifest is null.");
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_MANIFEST;
	request->manifest = p_manifest;
	return _add_step(request, p_name, p_manifest->get_path().is_empty() ? String("manifest") : p_manifest->get_path());
}

Ref<LoadRequest> LoadRequest::add_preloads(const Ref<Preloads> &p_preloads, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_preloads.is_null(), Ref<LoadRequest>(), "LoadRequest: the preloads are null.");
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_PRELOADS;
	request->preloads = p_preloads;
	return _add_step(request, p_name, p_preloads->get_path().is_empty() ? String("preloads") : p_preloads->get_path());
}

Ref<LoadRequest> LoadRequest::add_custom(const StringName &p_name, int p_total) {
	ERR_FAIL_COND_V_MSG(p_name == StringName(), Ref<LoadRequest>(), "LoadRequest: a custom step needs a name.");
	return _add_step(create_custom(p_name, p_total), p_name, String());
}

Ref<LoadRequest> LoadRequest::add_request(const Ref<LoadRequest> &p_request, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_request.is_null(), Ref<LoadRequest>(), "LoadRequest: the request is null.");
	ERR_FAIL_COND_V_MSG(p_request->parent, Ref<LoadRequest>(), "LoadRequest: the request is already a step of another request.");
	for (const LoadRequest *request = this; request; request = request->parent) {
		ERR_FAIL_COND_V_MSG(request == p_request.ptr(), Ref<LoadRequest>(), "LoadRequest: a request cannot be a step of itself.");
	}
	return _add_step(p_request, p_name, "request");
}

// Running.

bool LoadRequest::_is_weighed_by_size() const {
	for (const LoadRequest *request = this; request; request = request->parent) {
		if (request->weigh_files_by_size) {
			return true;
		}
	}
	return false;
}

void LoadRequest::start() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: start() can only be called on the main thread.");
	if (state == STATE_RUNNING) {
		return;
	}
	if (kind != KIND_GROUP && state != STATE_IDLE) {
		return; // A file or custom step runs once.
	}
	_begin();
}

void LoadRequest::_begin() {
	const Ref<LoadRequest> keep(this); // A step may finish at once and leave its parent.
	state = STATE_RUNNING;
	error = OK;
	start_usec = OS::get_singleton()->get_ticks_usec();
	if (!timing_profile.is_empty() && weight_mode == WEIGHT_MODE_PROFILE) {
		_load_profile();
	}
	emit_signal(SNAME("started"));
	switch (kind) {
		case KIND_GROUP: {
			const LocalVector<Ref<LoadRequest>> current(steps);
			for (const Ref<LoadRequest> &step : current) {
				if (step->state == STATE_IDLE) {
					step->_begin();
				}
			}
		} break;
		case KIND_RESOURCE:
		case KIND_MANIFEST:
		case KIND_PRELOADS: {
			_collect_files();
			_request_files();
		} break;
		default:
			break;
	}
	_mark_dirty(); // `finished` follows in the flush, also when there is nothing to load.
}

void LoadRequest::_add_dependencies(const String &p_path, HashSet<String> &r_seen) {
	List<String> dependencies;
	ResourceLoader::get_dependencies(p_path, &dependencies);
	for (const String &dependency : dependencies) {
		const String path = ResourceLoader::_validate_local_path(_parse_dependency(dependency));
		if (path.is_empty() || r_seen.has(path) || ResourceCache::has(path)) {
			continue;
		}
		r_seen.insert(path);
		File file;
		file.path = path;
		file.dependency = true;
		files.push_back(file);
		_add_dependencies(path, r_seen);
	}
}

void LoadRequest::_collect_files() {
	files.clear();
	files_done = 0;
	collect_error = OK;
	if (kind == KIND_RESOURCE) {
		File file;
		file.path = ResourceLoader::_validate_local_path(source_path);
		file.type_hint = source_type_hint;
		files.push_back(file);
		// The header lists the external resources; each one that is not cached yet loads as its own task.
		HashSet<String> seen;
		seen.insert(file.path);
		_add_dependencies(file.path, seen);
	} else if (kind == KIND_MANIFEST) {
		// Script class names are not known to the loaders: those load without a hint.
		const StringName hint = manifest->get_type_hint();
		const String type_hint = (hint != StringName() && ClassDB::class_exists(hint)) ? String(hint) : String();
		const PackedStringArray paths = manifest->get_paths(&collect_error);
		for (const String &path : paths) {
			File file;
			file.path = ResourceLoader::_validate_local_path(path);
			file.type_hint = type_hint;
			files.push_back(file);
		}
	} else if (kind == KIND_PRELOADS && ResourceDatabase::get_singleton()) {
		// Stores the direct resources of the preloads and collects its files with their type hints.
		ResourceDatabase::PreloadSteps collected;
		ResourceDatabase::get_singleton()->begin_preload_steps(preloads, collected);
		collect_error = collected.error;
		preload_keys = collected.keys;
		for (const Pair<String, String> &path : collected.paths) {
			File file;
			file.path = ResourceLoader::_validate_local_path(path.first);
			file.type_hint = path.second;
			files.push_back(file);
		}
	}
	total_bytes = 0;
	if (_is_weighed_by_size()) {
		for (File &file : files) {
			file.size = _get_file_size(file.path);
			total_bytes += file.size;
		}
	}
}

void LoadRequest::_request_files() {
	LoadRequestRegistry *reg = registry;
	ERR_FAIL_NULL(reg);
	if (files.is_empty()) {
		if (kind == KIND_PRELOADS && ResourceDatabase::get_singleton()) {
			ResourceDatabase::get_singleton()->finish_preload(preloads, preload_keys, collect_error);
		}
		return;
	}
	const Ref<LoadRequest> keep(this);
	reg->alive[get_instance_id()] = keep;
	{
		// Registered before the requests, so that no finish event is missed.
		MutexLock lock(reg->mutex);
		for (uint32_t idx = 0; idx < files.size(); idx++) {
			LoadRequestWaiter waiter;
			waiter.request = get_instance_id();
			waiter.file = idx;
			reg->waiters[files[idx].path].push_back(waiter);
			reg->waiting.increment();
		}
	}
#ifdef THREADS_ENABLED
	for (uint32_t idx = 0; idx < files.size(); idx++) {
		if (files[idx].done || files[idx].dependency) {
			continue; // Dependencies load with their main file.
		}
		const Error err = ResourceLoader::load_threaded_request(files[idx].path, files[idx].type_hint);
		if (err != OK) {
			_finish_file(idx, err);
			continue;
		}
		files[idx].requested = true;
		// A cached resource, or a load that finished before this line, sends no event.
		if (ResourceLoader::load_threaded_get_status(files[idx].path) != ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
			_finish_file(idx, OK);
		}
	}
#else
	// Without threads one file loads per frame, so the progress moves while the screen is drawn.
	reg->step_queue.push_back(get_instance_id());
	_schedule_step();
#endif
}

#ifndef THREADS_ENABLED
void LoadRequest::_schedule_step() {
	LoadRequestRegistry *reg = registry;
	if (!reg || reg->step_scheduled || reg->step_queue.is_empty()) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree) {
		// No main loop (tools, tests): everything loads now.
		while (registry && !registry->step_queue.is_empty()) {
			_step_files();
		}
		return;
	}
	reg->step_scheduled = true;
	tree->connect(SNAME("process_frame"), callable_mp_static(&LoadRequest::_step_files), CONNECT_ONE_SHOT);
}

void LoadRequest::_step_files() {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	reg->step_scheduled = false;
	while (!reg->step_queue.is_empty()) {
		LoadRequest *request = ObjectDB::get_instance<LoadRequest>(reg->step_queue[0]);
		int next = -1;
		for (uint32_t idx = 0; request && idx < request->files.size(); idx++) {
			if (!request->files[idx].done && !request->files[idx].dependency) {
				next = int(idx);
				break;
			}
		}
		if (next < 0) {
			reg->step_queue.remove_at(0);
			continue;
		}
		const Ref<LoadRequest> keep(request);
		Error err = OK;
		const Ref<Resource> resource = ResourceLoader::load(request->files[next].path, request->files[next].type_hint, ResourceFormatLoader::CACHE_MODE_REUSE, &err);
		request->_finish_file(uint32_t(next), resource.is_valid() ? OK : (err != OK ? err : ERR_CANT_OPEN), resource);
		break; // One file per frame.
	}
	if (registry && !registry->step_queue.is_empty()) {
		_schedule_step();
	}
}
#endif

void LoadRequest::_unwait(uint32_t p_file) {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	MutexLock lock(reg->mutex);
	LocalVector<LoadRequestWaiter> *found = reg->waiters.getptr(files[p_file].path);
	if (!found) {
		return;
	}
	for (uint32_t idx = 0; idx < found->size(); idx++) {
		if ((*found)[idx].request == get_instance_id() && (*found)[idx].file == p_file) {
			found->remove_at_unordered(idx);
			reg->waiting.decrement();
			break;
		}
	}
	if (found->is_empty()) {
		reg->waiters.erase(files[p_file].path);
	}
}

void LoadRequest::_finish_file(uint32_t p_file, Error p_error, const Ref<Resource> &p_resource) {
	if (files[p_file].done) {
		return;
	}
	const Ref<LoadRequest> keep(this); // Leaving `alive` below may release the last other reference.
	File &file = files[p_file];
	file.done = true;
	files_done++;
	_unwait(p_file);
	Error err = p_error;
	file.resource = p_resource;
	if (file.requested) {
		// Finished, so this does not wait; it releases the request in `ResourceLoader`.
		Error fetch_error = OK;
		file.resource = ResourceLoader::load_threaded_get(file.path, &fetch_error);
		file.requested = false;
		if (file.resource.is_null() && err == OK) {
			err = fetch_error != OK ? fetch_error : ERR_CANT_OPEN;
		}
	}
	file.error = err;
	if (kind == KIND_PRELOADS && file.resource.is_valid() && ResourceDatabase::get_singleton()) {
		ResourceDatabase::get_singleton()->store_preloaded(file.path, file.resource);
	}
	if (kind == KIND_RESOURCE && p_file == 0) {
		// The main file is loaded, so are its dependencies (also those someone else loaded meanwhile).
		for (uint32_t idx = 1; idx < files.size(); idx++) {
			_finish_file(idx, OK);
		}
	}
	_mark_dirty();
	if (files_done == files.size() && registry && registry->alive.has(get_instance_id())) {
		if (kind == KIND_PRELOADS && ResourceDatabase::get_singleton()) {
			Error first_error = collect_error;
			for (const File &each : files) {
				if (first_error == OK) {
					first_error = each.error;
				}
			}
			ResourceDatabase::get_singleton()->finish_preload(preloads, preload_keys, first_error);
		}
		registry->alive.erase(get_instance_id());
	}
}

void LoadRequest::cancel() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: cancel() can only be called on the main thread.");
	for (const Ref<LoadRequest> &step : steps) {
		step->cancel();
	}
	if (state == STATE_IDLE || state == STATE_RUNNING) {
		// Files that already load finish in the background and are released then.
		state = STATE_CANCELED;
		_mark_dirty();
	}
}

void LoadRequest::complete_unit(int p_count) {
	ERR_FAIL_COND_MSG(kind != KIND_CUSTOM, "LoadRequest: complete_unit() is only for custom steps (add_custom()).");
	ERR_FAIL_COND(p_count <= 0);
	if (!Thread::is_main_thread()) {
		_push_units(get_instance_id(), p_count);
		return;
	}
	completed_units = MIN(completed_units + p_count, total_units);
	_mark_dirty();
}

bool LoadRequest::_is_done() const {
	return state == STATE_FINISHED || state == STATE_FAILED || state == STATE_CANCELED;
}

void LoadRequest::_update_state() {
	if (state != STATE_RUNNING) {
		return;
	}
	bool done = true;
	Error first_error = OK;
	switch (kind) {
		case KIND_GROUP: {
			for (const Ref<LoadRequest> &step : steps) {
				if (step->state == STATE_FAILED && first_error == OK) {
					first_error = step->error;
				}
				done = done && step->_is_done();
			}
		} break;
		case KIND_CUSTOM: {
			done = total_units > 0 && completed_units >= total_units;
		} break;
		default: {
			first_error = collect_error;
			for (const File &file : files) {
				if (first_error == OK) {
					first_error = file.error;
				}
			}
			done = files_done == files.size();
		} break;
	}
	if (first_error != OK) {
		error = first_error;
		state = STATE_FAILED; // Other steps keep loading; the request reports the first error once.
	} else if (done) {
		state = STATE_FINISHED;
		duration_msec = double(OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0;
		if (!timing_profile.is_empty() && kind == KIND_GROUP) {
			_save_profile();
		}
	}
}

// Timing profile: the duration of each step of the last run, in a ConfigFile.

void LoadRequest::_load_profile() {
	profile.clear();
	Ref<ConfigFile> config;
	config.instantiate();
	if (!FileAccess::exists(timing_profile) || config->load(timing_profile) != OK || !config->has_section("durations")) {
		return; // No profile yet: the counts decide.
	}
	const Vector<String> keys = config->get_section_keys("durations");
	for (const String &key : keys) {
		profile[key] = double(config->get_value("durations", key, 0.0));
	}
}

void LoadRequest::_save_profile() const {
	Ref<ConfigFile> config;
	config.instantiate();
	for (const Ref<LoadRequest> &step : steps) {
		config->set_value("durations", step->step_name, step->duration_msec);
	}
	const String dir = timing_profile.get_base_dir();
	if (!dir.is_empty() && !DirAccess::exists(dir)) {
		DirAccess::make_dir_recursive_absolute(dir);
	}
	const Error err = config->save(timing_profile);
	ERR_FAIL_COND_MSG(err != OK, vformat("LoadRequest: Can't save the timing profile \"%s\" (error %d).", timing_profile, int(err)));
}

// Counts and ratio.

void LoadRequest::_get_units(double &r_done, double &r_total) const {
	r_done = 0.0;
	r_total = 0.0;
	switch (kind) {
		case KIND_GROUP: {
			for (const Ref<LoadRequest> &step : steps) {
				double step_done = 0.0;
				double step_total = 0.0;
				step->_get_units(step_done, step_total);
				r_done += step_done;
				r_total += step_total;
			}
			if (weight_mode != WEIGHT_MODE_COUNT) {
				r_done = double(get_ratio()) * r_total; // A weighted group keeps its unit count for its parent.
			}
		} break;
		case KIND_CUSTOM: {
			r_total = total_units;
			r_done = MIN(completed_units, total_units);
		} break;
		default: {
			r_total = files.size();
			for (const File &file : files) {
				const double fill = file.done ? 1.0 : (file.steps_total > 0 ? double(file.steps_done) / double(file.steps_total) : 0.0);
				const double share = total_bytes > 0 ? r_total * double(file.size) / double(total_bytes) : 1.0;
				r_done += fill * share;
			}
		} break;
	}
}

float LoadRequest::get_ratio() const {
	if (kind == KIND_GROUP && weight_mode != WEIGHT_MODE_COUNT && !steps.is_empty()) {
		double sum = 0.0;
		double weighted = 0.0;
		bool complete = true; // Every step has a measured duration.
		for (const Ref<LoadRequest> &step : steps) {
			double share = 0.0;
			if (weight_mode == WEIGHT_MODE_CUSTOM) {
				share = double(step->weight);
			} else {
				const double *measured = profile.getptr(step->step_name);
				complete = complete && measured && *measured > 0.0;
				share = measured ? *measured : 0.0;
			}
			sum += share;
			weighted += share * double(step->get_ratio());
		}
		if (complete && sum > 0.0) {
			return float(CLAMP(weighted / sum, 0.0, 1.0));
		}
		// No profile yet, or every weight is 0: the counts decide.
	}
	double done = 0.0;
	double total = 0.0;
	if (kind == KIND_GROUP) {
		for (const Ref<LoadRequest> &step : steps) {
			double step_done = 0.0;
			double step_total = 0.0;
			step->_get_units(step_done, step_total);
			done += step_done;
			total += step_total;
		}
	} else {
		_get_units(done, total);
	}
	if (total <= 0.0) {
		return state == STATE_FINISHED ? 1.0f : 0.0f;
	}
	return float(CLAMP(done / total, 0.0, 1.0));
}

int LoadRequest::get_completed_count() const {
	switch (kind) {
		case KIND_GROUP: {
			int count = 0;
			for (const Ref<LoadRequest> &step : steps) {
				count += step->get_completed_count();
			}
			return count;
		}
		case KIND_CUSTOM:
			return completed_units;
		default:
			return int(files_done);
	}
}

int LoadRequest::get_total_count() const {
	switch (kind) {
		case KIND_GROUP: {
			int count = 0;
			for (const Ref<LoadRequest> &step : steps) {
				count += step->get_total_count();
			}
			return count;
		}
		case KIND_CUSTOM:
			return total_units;
		default:
			return int(files.size());
	}
}

void LoadRequest::set_completed_count(int p_count) {
	ERR_FAIL_COND_MSG(kind != KIND_CUSTOM, "LoadRequest: only the counts of custom steps can be set.");
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: set the counts on the main thread, or use complete_unit().");
	completed_units = CLAMP(p_count, 0, total_units);
	_mark_dirty();
}

void LoadRequest::set_total_count(int p_count) {
	ERR_FAIL_COND_MSG(kind != KIND_CUSTOM, "LoadRequest: only the counts of custom steps can be set.");
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: set the counts on the main thread.");
	total_units = MAX(p_count, 0);
	completed_units = MIN(completed_units, total_units);
	_mark_dirty();
}

// Queries.

StringName LoadRequest::get_name() const {
	return step_name;
}

LoadRequest::Kind LoadRequest::get_kind() const {
	return kind;
}

LoadRequest::State LoadRequest::get_state() const {
	return state;
}

Error LoadRequest::get_error() const {
	return error;
}

bool LoadRequest::is_finished() const {
	return state == STATE_FINISHED;
}

bool LoadRequest::is_running() const {
	return state == STATE_RUNNING;
}

Ref<LoadRequest> LoadRequest::get_step(const StringName &p_name) const {
	for (const Ref<LoadRequest> &step : steps) {
		if (step->step_name == p_name) {
			return step;
		}
	}
	return Ref<LoadRequest>();
}

TypedArray<LoadRequest> LoadRequest::get_steps() const {
	TypedArray<LoadRequest> result;
	for (const Ref<LoadRequest> &step : steps) {
		result.push_back(step);
	}
	return result;
}

Ref<LoadRequest> LoadRequest::get_current_step() const {
	for (const Ref<LoadRequest> &step : steps) {
		if (!step->_is_done()) {
			return step;
		}
	}
	return Ref<LoadRequest>();
}

String LoadRequest::get_current_status_text() const {
	const Ref<LoadRequest> current = get_current_step();
	if (current.is_valid()) {
		const String text = current->get_current_status_text();
		if (!text.is_empty()) {
			return text;
		}
	}
	return status_text;
}

Ref<Resource> LoadRequest::get_resource(const String &p_path) const {
	const String path = ResourceLoader::_validate_local_path(p_path);
	for (const File &file : files) {
		if (!file.dependency && file.path == path) {
			return file.resource;
		}
	}
	for (const Ref<LoadRequest> &step : steps) {
		const Ref<Resource> resource = step->get_resource(p_path);
		if (resource.is_valid()) {
			return resource;
		}
	}
	return Ref<Resource>();
}

Dictionary LoadRequest::get_resources() const {
	Dictionary result;
	for (const File &file : files) {
		if (!file.dependency && file.resource.is_valid()) {
			result[file.path] = file.resource;
		}
	}
	for (const Ref<LoadRequest> &step : steps) {
		result.merge(step->get_resources());
	}
	return result;
}

// Properties.

void LoadRequest::set_status_text(const String &p_text) {
	if (status_text == p_text) {
		return;
	}
	status_text = p_text;
	_mark_dirty();
}

String LoadRequest::get_status_text() const {
	return status_text;
}

void LoadRequest::set_indeterminate(bool p_indeterminate) {
	if (indeterminate == p_indeterminate) {
		return;
	}
	indeterminate = p_indeterminate;
	_mark_dirty();
}

bool LoadRequest::is_indeterminate() const {
	return indeterminate;
}

void LoadRequest::set_weight(float p_weight) {
	weight = MAX(p_weight, 0.0f);
	if (parent) {
		parent->_mark_dirty();
	}
}

float LoadRequest::get_weight() const {
	return weight;
}

void LoadRequest::set_weight_mode(WeightMode p_mode) {
	ERR_FAIL_INDEX(int(p_mode), int(WEIGHT_MODE_MAX));
	weight_mode = p_mode;
	if (weight_mode == WEIGHT_MODE_PROFILE && !timing_profile.is_empty() && state == STATE_RUNNING) {
		_load_profile();
	}
	_mark_dirty();
}

LoadRequest::WeightMode LoadRequest::get_weight_mode() const {
	return weight_mode;
}

void LoadRequest::set_weigh_files_by_size(bool p_enabled) {
	weigh_files_by_size = p_enabled;
}

bool LoadRequest::is_weigh_files_by_size() const {
	return weigh_files_by_size;
}

void LoadRequest::set_keep_finished_steps(bool p_keep) {
	keep_finished_steps = p_keep;
}

bool LoadRequest::is_keep_finished_steps() const {
	return keep_finished_steps;
}

void LoadRequest::set_timing_profile(const String &p_path) {
	timing_profile = p_path;
}

String LoadRequest::get_timing_profile() const {
	return timing_profile;
}

LoadRequest::~LoadRequest() {
	for (const Ref<LoadRequest> &step : steps) {
		step->parent = nullptr;
	}
}

void LoadRequest::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_resource", "path", "type_hint", "name"), &LoadRequest::add_resource, DEFVAL(String()), DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_manifest", "manifest", "name"), &LoadRequest::add_manifest, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_preloads", "preloads", "name"), &LoadRequest::add_preloads, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_custom", "name", "total"), &LoadRequest::add_custom, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("add_request", "request", "name"), &LoadRequest::add_request, DEFVAL(StringName()));

	ClassDB::bind_method(D_METHOD("start"), &LoadRequest::start);
	ClassDB::bind_method(D_METHOD("cancel"), &LoadRequest::cancel);
	ClassDB::bind_method(D_METHOD("complete_unit", "count"), &LoadRequest::complete_unit, DEFVAL(1));

	ClassDB::bind_method(D_METHOD("get_name"), &LoadRequest::get_name);
	ClassDB::bind_method(D_METHOD("get_kind"), &LoadRequest::get_kind);
	ClassDB::bind_method(D_METHOD("get_state"), &LoadRequest::get_state);
	ClassDB::bind_method(D_METHOD("get_error"), &LoadRequest::get_error);
	ClassDB::bind_method(D_METHOD("is_finished"), &LoadRequest::is_finished);
	ClassDB::bind_method(D_METHOD("is_running"), &LoadRequest::is_running);
	ClassDB::bind_method(D_METHOD("get_ratio"), &LoadRequest::get_ratio);

	ClassDB::bind_method(D_METHOD("set_status_text", "text"), &LoadRequest::set_status_text);
	ClassDB::bind_method(D_METHOD("get_status_text"), &LoadRequest::get_status_text);
	ClassDB::bind_method(D_METHOD("set_indeterminate", "indeterminate"), &LoadRequest::set_indeterminate);
	ClassDB::bind_method(D_METHOD("is_indeterminate"), &LoadRequest::is_indeterminate);
	ClassDB::bind_method(D_METHOD("set_weight", "weight"), &LoadRequest::set_weight);
	ClassDB::bind_method(D_METHOD("get_weight"), &LoadRequest::get_weight);
	ClassDB::bind_method(D_METHOD("set_weight_mode", "mode"), &LoadRequest::set_weight_mode);
	ClassDB::bind_method(D_METHOD("get_weight_mode"), &LoadRequest::get_weight_mode);
	ClassDB::bind_method(D_METHOD("set_weigh_files_by_size", "enabled"), &LoadRequest::set_weigh_files_by_size);
	ClassDB::bind_method(D_METHOD("is_weigh_files_by_size"), &LoadRequest::is_weigh_files_by_size);
	ClassDB::bind_method(D_METHOD("set_keep_finished_steps", "keep"), &LoadRequest::set_keep_finished_steps);
	ClassDB::bind_method(D_METHOD("is_keep_finished_steps"), &LoadRequest::is_keep_finished_steps);
	ClassDB::bind_method(D_METHOD("set_timing_profile", "path"), &LoadRequest::set_timing_profile);
	ClassDB::bind_method(D_METHOD("get_timing_profile"), &LoadRequest::get_timing_profile);
	ClassDB::bind_method(D_METHOD("set_completed_count", "count"), &LoadRequest::set_completed_count);
	ClassDB::bind_method(D_METHOD("get_completed_count"), &LoadRequest::get_completed_count);
	ClassDB::bind_method(D_METHOD("set_total_count", "count"), &LoadRequest::set_total_count);
	ClassDB::bind_method(D_METHOD("get_total_count"), &LoadRequest::get_total_count);

	ClassDB::bind_method(D_METHOD("get_step", "name"), &LoadRequest::get_step);
	ClassDB::bind_method(D_METHOD("get_steps"), &LoadRequest::get_steps);
	ClassDB::bind_method(D_METHOD("get_current_step"), &LoadRequest::get_current_step);
	ClassDB::bind_method(D_METHOD("get_current_status_text"), &LoadRequest::get_current_status_text);
	ClassDB::bind_method(D_METHOD("get_resource", "path"), &LoadRequest::get_resource);
	ClassDB::bind_method(D_METHOD("get_resources"), &LoadRequest::get_resources);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "status_text"), "set_status_text", "get_status_text");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "indeterminate"), "set_indeterminate", "is_indeterminate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater"), "set_weight", "get_weight");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "weight_mode", PROPERTY_HINT_ENUM, "Count,Profile,Custom"), "set_weight_mode", "get_weight_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "weigh_files_by_size"), "set_weigh_files_by_size", "is_weigh_files_by_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "keep_finished_steps"), "set_keep_finished_steps", "is_keep_finished_steps");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "timing_profile", PROPERTY_HINT_SAVE_FILE, "*.cfg"), "set_timing_profile", "get_timing_profile");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "completed_count"), "set_completed_count", "get_completed_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "total_count"), "set_total_count", "get_total_count");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("changed"));
	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error")));

	BIND_ENUM_CONSTANT(KIND_GROUP);
	BIND_ENUM_CONSTANT(KIND_RESOURCE);
	BIND_ENUM_CONSTANT(KIND_MANIFEST);
	BIND_ENUM_CONSTANT(KIND_PRELOADS);
	BIND_ENUM_CONSTANT(KIND_CUSTOM);
	BIND_ENUM_CONSTANT(KIND_MAX);

	BIND_ENUM_CONSTANT(STATE_IDLE);
	BIND_ENUM_CONSTANT(STATE_RUNNING);
	BIND_ENUM_CONSTANT(STATE_FINISHED);
	BIND_ENUM_CONSTANT(STATE_FAILED);
	BIND_ENUM_CONSTANT(STATE_CANCELED);
	BIND_ENUM_CONSTANT(STATE_MAX);

	BIND_ENUM_CONSTANT(WEIGHT_MODE_COUNT);
	BIND_ENUM_CONSTANT(WEIGHT_MODE_PROFILE);
	BIND_ENUM_CONSTANT(WEIGHT_MODE_CUSTOM);
	BIND_ENUM_CONSTANT(WEIGHT_MODE_MAX);
}
