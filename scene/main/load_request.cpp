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

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_database.h"
#include "core/io/resource_importer.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "scene/main/load_request_data.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/scene_instantiation.h"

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
	// The queued load step event of this waiter, overwritten until the flush takes it (one event per file and flush).
	uint32_t step_event = 0;
	uint64_t step_generation = 0;
};

} // namespace

// The files of a step, collected on a worker task (with threads) or in the first slice (without threads).
struct LoadRequest::CollectJob {
	ObjectID request;
	Kind kind = KIND_RESOURCE;
	String source_path;
	String source_type_hint;
	Ref<FilesManifest> manifest;
	Ref<Preloads> preloads;
	bool by_size = false;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	// Results.
	LocalVector<File> files;
	LocalVector<Pair<String, String>> preload_keys;
	Error error = OK;
	int64_t total_bytes = 0;
};

namespace {

struct LoadRequestRegistry {
	// Shared with the load threads.
	Mutex mutex;
	HashMap<String, LocalVector<LoadRequestWaiter>> waiters; // Local path -> files waiting for it.
	LocalVector<LoadRequestEvent> events;
	LocalVector<LoadRequest::CollectJob *> collected;
	uint64_t generation = 1; // Incremented by each flush; step events of an older generation are taken.
	bool flush_queued = false;
	SafeNumeric<uint32_t> waiting; // Number of waiters; the load hooks return at once while it is 0.

	// Main thread only.
	HashMap<ObjectID, Ref<LoadRequest>> alive; // Requests whose files are collected or still load.
#ifdef THREADS_ENABLED
	LocalVector<WorkerThreadPool::TaskID> collect_tasks; // Not waited for yet.
#endif
	LocalVector<ObjectID> dirty;
#ifndef THREADS_ENABLED
	LocalVector<ObjectID> step_queue;
	bool step_scheduled = false;
#endif
	LocalVector<Ref<LoadRequest>> building; // Scene and spawn steps, built in slices in this order.
	bool build_scheduled = false;
	bool in_build = false;

	~LoadRequestRegistry() {
		for (LoadRequest::CollectJob *job : collected) {
			memdelete(job);
		}
	}
};

LoadRequestRegistry *registry = nullptr;

// Returns true if the caller has to queue a flush.
bool _queue_flush_locked(LoadRequestRegistry *p_registry) {
	const bool queue = !p_registry->flush_queued;
	p_registry->flush_queued = true;
	return queue;
}

void _push_flush() {
	// Load tasks run with a thread-local message queue: the flush goes to the main one.
	MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&LoadRequest::flush_events));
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
	return MAX(FileAccess::get_size(ResourceLoader::path_remap(path)), int64_t(0));
}

} // namespace

// Registry and events.

void LoadRequest::initialize() {
	registry = memnew(LoadRequestRegistry);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "application/run/load_request_frame_budget_msec", PROPERTY_HINT_RANGE, "0,100,1,or_greater,suffix:ms"), 8);
	ResourceLoader::set_load_task_notify_func(&LoadRequest::_load_task_notify);
}

void LoadRequest::finalize() {
	_release(false); // Without a scene tree (tools, tests) nothing was released at quit.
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
		LocalVector<LoadRequestWaiter> *found = reg->waiters.getptr(p_local_path);
		if (!found) {
			return;
		}
		for (LoadRequestWaiter &waiter : *found) {
			if (!p_finished && waiter.step_generation == reg->generation) {
				// A load step of this file is queued already: the newer one replaces it.
				LoadRequestEvent &queued = reg->events[waiter.step_event];
				queued.step = p_step;
				queued.steps = p_steps;
				continue;
			}
			LoadRequestEvent event;
			event.request = waiter.request;
			event.file = waiter.file;
			event.step = p_step;
			event.steps = p_steps;
			event.error = p_error;
			event.finished = p_finished;
			if (!p_finished) {
				waiter.step_event = reg->events.size();
				waiter.step_generation = reg->generation;
			}
			reg->events.push_back(event);
		}
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		_push_flush();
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
		_push_flush();
	}
}

// Any thread.
void LoadRequest::_queue_flush() {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	bool queue = false;
	{
		MutexLock lock(reg->mutex);
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		_push_flush();
	}
}

void LoadRequest::_mark_dirty() {
	LoadRequestRegistry *reg = registry;
	if (dirty || !reg) {
		return;
	}
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: change a request on the main thread (complete_unit() works on any thread).");
	dirty = true;
	reg->dirty.push_back(get_instance_id());
	_queue_flush();
}

// Main thread: applies the events, then updates every changed request and emits its signals once, steps first.
void LoadRequest::flush_events() {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	LocalVector<LoadRequestEvent> events;
	LocalVector<CollectJob *> jobs;
	{
		MutexLock lock(reg->mutex);
		events = reg->events;
		reg->events.clear();
		jobs = reg->collected;
		reg->collected.clear();
		reg->generation++;
		reg->flush_queued = false;
	}
	for (CollectJob *job : jobs) {
#ifdef THREADS_ENABLED
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task_id); // Done already: releases the task.
		reg->collect_tasks.erase(job->task_id);
#endif
		LoadRequest *request = ObjectDB::get_instance<LoadRequest>(job->request);
		if (request) {
			request->_apply_collected(job);
		}
		memdelete(job);
	}
	DataRequests::flush();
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
		request->ratio_floor = request->get_ratio(); // The bar does not go back while the request runs.
		request->emit_signal(SNAME("changed"));
		if (before != STATE_RUNNING) {
			continue;
		}
		if (request->state == STATE_FINISHED) {
			request->emit_signal(SNAME("finished"));
			LoadRequest *owner = request->parent;
			if (owner && !owner->keep_finished_steps) {
				owner->_retire_step(request);
			}
		} else if (request->state == STATE_FAILED) {
			request->_print_unheard_error();
			request->emit_signal(SNAME("failed"), request->error);
		}
	}
}

// A finished step leaves the group (`keep_finished_steps` off); its units, weight and duration stay with the group.
void LoadRequest::_retire_step(const Ref<LoadRequest> &p_step) {
	double step_done = 0.0;
	double step_total = 0.0;
	p_step->_get_units(step_done, step_total);
	retired_units += step_total;
	retired_completed += p_step->_get_group_count(false);
	retired_count += p_step->_get_group_count(true);
	retired_weight += double(p_step->weight);
	retired_durations[p_step->step_name] = p_step->duration_msec;
	p_step->parent = nullptr;
	steps.erase(p_step);
	_mark_dirty();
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

Ref<LoadRequest> LoadRequest::create_custom(const StringName &p_name, int p_total, int p_completed) {
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_CUSTOM;
	request->step_name = p_name;
	request->total_units = MAX(p_total, 0);
	request->completed_units = CLAMP(p_completed, 0, request->total_units);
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

Ref<LoadRequest> LoadRequest::add_scene(const String &p_path, Node *p_parent, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), Ref<LoadRequest>(), "LoadRequest: the path is empty.");
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_SCENE;
	request->source_path = p_path;
	request->source_type_hint = "PackedScene";
	request->target = p_parent ? p_parent->get_instance_id() : ObjectID();
	return _add_step(request, p_name, p_path);
}

Ref<LoadRequest> LoadRequest::add_spawn(const Ref<PackedScene> &p_scene, int p_count, Node *p_parent, const Callable &p_setup, const StringName &p_name) {
	ERR_FAIL_COND_V_MSG(p_scene.is_null(), Ref<LoadRequest>(), "LoadRequest: the scene is null.");
	ERR_FAIL_NULL_V_MSG(p_parent, Ref<LoadRequest>(), "LoadRequest: a spawn step needs a parent.");
	Ref<LoadRequest> request;
	request.instantiate();
	request->kind = KIND_SPAWN;
	request->scene = p_scene;
	request->build_total = MAX(p_count, 0);
	request->target = p_parent->get_instance_id();
	request->setup = p_setup;
	return _add_step(request, p_name, p_scene->get_path().is_empty() ? String("spawn") : p_scene->get_path());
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
	ratio_floor = 0.0f;
	// A new run (burst) starts its ratio from 0; the counts keep the steps that left in earlier runs.
	retired_units = 0.0;
	retired_weight = 0.0;
	retired_durations.clear();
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
		case KIND_PRELOADS:
		case KIND_SCENE: {
			_start_collect();
		} break;
		case KIND_SPAWN: {
			_start_build();
		} break;
		default:
			break;
	}
	_mark_dirty(); // `finished` follows in the flush, also when there is nothing to load.
}

// Main thread: hands the inputs of this step to a collect job, which runs off the main thread where possible.
void LoadRequest::_start_collect() {
	LoadRequestRegistry *reg = registry;
	ERR_FAIL_NULL(reg);
	CollectJob *job = memnew(CollectJob);
	job->request = get_instance_id();
	job->kind = kind == KIND_SCENE ? KIND_RESOURCE : kind; // A scene file loads like a resource.
	job->source_path = source_path;
	job->source_type_hint = source_type_hint;
	job->manifest = manifest;
	job->preloads = preloads;
	job->by_size = _is_weighed_by_size();
	collecting = true;
	reg->alive[get_instance_id()] = Ref<LoadRequest>(this);
	_watch_quit();
#ifdef THREADS_ENABLED
	job->task_id = WorkerThreadPool::get_singleton()->add_native_task(&LoadRequest::_collect_task, job, false, "LoadRequest collect files");
	reg->collect_tasks.push_back(job->task_id);
#else
	// Without threads the files are collected in the first slice of the step, on a later frame.
	pending_collect = job;
	reg->step_queue.push_back(get_instance_id());
	_schedule_step();
#endif
}

#ifdef THREADS_ENABLED
// Worker task: collects the files, then hands the job to the next flush.
void LoadRequest::_collect_task(void *p_userdata) {
	CollectJob *job = static_cast<CollectJob *>(p_userdata);
	_collect(job);
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return; // Shutting down: the task is not waited for any more.
	}
	bool queue = false;
	{
		MutexLock lock(reg->mutex);
		reg->collected.push_back(job);
		queue = _queue_flush_locked(reg);
	}
	if (queue) {
		_push_flush();
	}
}
#endif

void LoadRequest::_add_dependencies(const String &p_path, HashSet<String> &r_seen, LocalVector<File> &r_files) {
	// Iterative: deep dependency chains do not grow the stack.
	LocalVector<String> pending;
	pending.push_back(p_path);
	while (!pending.is_empty()) {
		const String current = pending[pending.size() - 1];
		pending.resize(pending.size() - 1);
		List<String> dependencies;
		ResourceLoader::get_dependencies(current, &dependencies);
		for (const String &dependency : dependencies) {
			const String path = ResourceLoader::_validate_local_path(_parse_dependency(dependency));
			if (path.is_empty() || r_seen.has(path) || ResourceCache::has(path)) {
				continue;
			}
			r_seen.insert(path);
			File file;
			file.path = path;
			file.dependency = true;
			r_files.push_back(file);
			pending.push_back(path);
		}
	}
}

// Any thread: reads file headers and the file system only.
void LoadRequest::_collect(CollectJob *p_job) {
	if (p_job->kind == KIND_RESOURCE) {
		File file;
		file.path = ResourceLoader::_validate_local_path(p_job->source_path);
		file.type_hint = p_job->source_type_hint;
		p_job->files.push_back(file);
		// The header lists the external resources; each one that is not cached yet loads as its own task.
		HashSet<String> seen;
		seen.insert(file.path);
		_add_dependencies(file.path, seen, p_job->files);
	} else if (p_job->kind == KIND_MANIFEST) {
		// Script class names are not known to the loaders: those load without a hint.
		const StringName hint = p_job->manifest->get_type_hint();
		const String type_hint = (hint != StringName() && ClassDB::class_exists(hint)) ? String(hint) : String();
		const PackedStringArray paths = p_job->manifest->get_paths(&p_job->error);
		for (const String &path : paths) {
			File file;
			file.path = ResourceLoader::_validate_local_path(path);
			file.type_hint = type_hint;
			p_job->files.push_back(file);
		}
	} else if (p_job->kind == KIND_PRELOADS && ResourceDatabase::get_singleton()) {
		// Stores the direct resources of the preloads and collects its files with their type hints.
		ResourceDatabase::PreloadSteps collected;
		ResourceDatabase::get_singleton()->begin_preload_steps(p_job->preloads, collected);
		p_job->error = collected.error;
		p_job->preload_keys = collected.keys;
		for (const Pair<String, String> &path : collected.paths) {
			File file;
			file.path = ResourceLoader::_validate_local_path(path.first);
			file.type_hint = path.second;
			p_job->files.push_back(file);
		}
	}
	if (p_job->by_size) {
		for (File &file : p_job->files) {
			file.size = _get_file_size(file.path);
			p_job->total_bytes += file.size;
		}
	}
}

// Main thread: the files are known; register and request them.
void LoadRequest::_apply_collected(CollectJob *p_job) {
	if (!collecting) {
		return;
	}
	const Ref<LoadRequest> keep(this);
	collecting = false;
	files = p_job->files;
	files_done = 0;
	preload_keys = p_job->preload_keys;
	collect_error = p_job->error;
	total_bytes = p_job->total_bytes;
	if (state == STATE_CANCELED) {
		files.clear(); // Nothing is requested any more.
	}
	_request_files();
	_mark_dirty();
}

void LoadRequest::_request_files() {
	LoadRequestRegistry *reg = registry;
	ERR_FAIL_NULL(reg);
	if (files.is_empty()) {
		if (kind == KIND_PRELOADS && state != STATE_CANCELED && ResourceDatabase::get_singleton()) {
			ResourceDatabase::get_singleton()->finish_preload(preloads, preload_keys, collect_error);
		}
		reg->alive.erase(get_instance_id()); // The caller holds a reference.
		return;
	}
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
#endif
	// Without threads the request stays in the step queue: one file loads per frame.
}

#ifndef THREADS_ENABLED
void LoadRequest::_schedule_step() {
	LoadRequestRegistry *reg = registry;
	if (!reg || reg->step_scheduled || reg->step_queue.is_empty()) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree) {
		// No main loop (tools, tests): everything loads now, in a loop.
		while (_step_one()) {
		}
		return;
	}
	reg->step_scheduled = true;
	tree->connect(SNAME("process_frame"), callable_mp_static(&LoadRequest::_step_files), CONNECT_ONE_SHOT);
}

void LoadRequest::_step_files() {
	if (registry) {
		registry->step_scheduled = false;
	}
	_step_one();
	_schedule_step();
}

// One slice: collects the files of the first queued request, or loads its next file. Returns true while work remains.
bool LoadRequest::_step_one() {
	LoadRequestRegistry *reg = registry;
	while (reg && !reg->step_queue.is_empty()) {
		LoadRequest *request = ObjectDB::get_instance<LoadRequest>(reg->step_queue[0]);
		if (request && request->pending_collect) {
			CollectJob *job = request->pending_collect;
			request->pending_collect = nullptr;
			_collect(job);
			request->_apply_collected(job);
			memdelete(job);
			return !reg->step_queue.is_empty();
		}
		int next = -1;
		for (uint32_t idx = 0; request && request->state != STATE_CANCELED && idx < request->files.size(); idx++) {
			if (!request->files[idx].done && !request->files[idx].dependency) {
				next = int(idx);
				break;
			}
		}
		if (next < 0) {
			reg->step_queue.remove_at(0);
			if (request && request->state == STATE_CANCELED) {
				// Canceled: its files are not loaded; it stops waiting and leaves `alive`.
				for (uint32_t idx = 0; idx < request->files.size(); idx++) {
					if (!request->files[idx].done) {
						request->_unwait(idx);
					}
				}
				reg->alive.erase(request->get_instance_id());
			}
			continue;
		}
		const Ref<LoadRequest> keep(request);
		Error err = OK;
		const Ref<Resource> resource = ResourceLoader::load(request->files[next].path, request->files[next].type_hint, ResourceFormatLoader::CACHE_MODE_REUSE, &err);
		request->_finish_file(uint32_t(next), resource.is_valid() ? OK : (err != OK ? err : ERR_CANT_OPEN), resource);
		return !reg->step_queue.is_empty();
	}
	return false;
}
#endif

// Building: scene and spawn steps build their nodes on the main thread, in slices of the frame budget.

void LoadRequest::_start_build() {
	LoadRequestRegistry *reg = registry;
	ERR_FAIL_NULL(reg);
	if (kind == KIND_SCENE) {
		scene = files[0].resource;
		instantiation = memnew(SceneInstantiation);
		if (scene.is_null() || !instantiation->start(scene)) {
			_end_build(ERR_INVALID_DATA);
			return;
		}
		build_total = instantiation->get_node_count();
	} else if (build_total == 0) {
		_end_build(OK); // Nothing to spawn.
		return;
	}
	reg->building.push_back(Ref<LoadRequest>(this));
	_schedule_build();
}

void LoadRequest::_queue_build(const Ref<LoadRequest> &p_request) {
	if (registry) {
		registry->building.push_back(p_request);
		_schedule_build();
	}
}

void LoadRequest::_schedule_build() {
	LoadRequestRegistry *reg = registry;
	if (!reg || reg->build_scheduled || reg->in_build || reg->building.is_empty()) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !tree->get_root()) {
		// No main loop (tools, tests): everything builds now.
		while (_build_slice()) {
		}
		return;
	}
	// The connection exists only while something is built.
	reg->build_scheduled = true;
	tree->connect(SNAME("process_frame"), callable_mp_static(&LoadRequest::_build_frame), CONNECT_ONE_SHOT);
	_watch_quit();
}

// The game quits when the root leaves the tree: everything still held is released then, while the script languages
// and extensions still exist (partly built nodes, setup callables, threaded loads).
void LoadRequest::_watch_quit() {
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !tree->get_root()) {
		return;
	}
	const Callable release = callable_mp_static(&LoadRequest::_release_all);
	if (!tree->get_root()->is_connected(SceneStringName(tree_exiting), release)) {
		tree->get_root()->connect(SceneStringName(tree_exiting), release, CONNECT_ONE_SHOT);
	}
}

// Main thread. Cancels what still runs, waits for the collect tasks and gets every threaded load request, so that no
// request, load token or task is left in the registry, `ResourceLoader` or the `WorkerThreadPool`. Quitting waits for
// the loads that still run (as long as the slowest one takes).
void LoadRequest::_release_all() {
	_release(true);
}

// With `p_get` false (`finalize()`, after `ResourceLoader::clear_thread_load_tasks()`) the loads are gone already:
// the requests are only canceled, nothing is waited for.
void LoadRequest::_release(bool p_get) {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	DataRequests::finish_all();
	_drop_builds();
#ifdef THREADS_ENABLED
	for (const WorkerThreadPool::TaskID task : reg->collect_tasks) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
	}
	reg->collect_tasks.clear();
	LocalVector<CollectJob *> jobs;
	{
		MutexLock lock(reg->mutex);
		SWAP(jobs, reg->collected);
	}
	for (CollectJob *job : jobs) {
		memdelete(job); // Its request is canceled below: nothing is requested.
	}
#else
	reg->step_queue.clear();
#endif
	HashMap<ObjectID, Ref<LoadRequest>> held;
	SWAP(held, reg->alive);
	for (const KeyValue<ObjectID, Ref<LoadRequest>> &E : held) {
		LoadRequest *request = E.value.ptr();
		request->cancel();
		request->collecting = false;
		for (uint32_t idx = 0; idx < request->files.size(); idx++) {
			if (request->files[idx].done) {
				continue;
			}
			File &file = request->files[idx];
			file.done = true; // Events still queued for it are ignored.
			request->files_done++;
			request->_unwait(idx);
			if (file.requested) {
				file.requested = false;
				if (p_get) {
					ResourceLoader::load_threaded_get(file.path); // Waits for a running load, frees its token.
				}
			}
		}
	}
}

void LoadRequest::_build_frame() {
	if (registry) {
		registry->build_scheduled = false;
	}
	_build_slice();
	_schedule_build();
}

void LoadRequest::_drop_builds() {
	LoadRequestRegistry *reg = registry;
	if (!reg) {
		return;
	}
	LocalVector<Ref<LoadRequest>> pending;
	SWAP(pending, reg->building);
	for (const Ref<LoadRequest> &request : pending) {
		if (!request->built) {
			request->_end_build(ERR_UNAVAILABLE);
		}
	}
}

// One slice: builds units of the queued steps in order until the frame budget is used up (at least one unit).
// Returns true while work remains.
bool LoadRequest::_build_slice() {
	LoadRequestRegistry *reg = registry;
	if (!reg || reg->in_build) {
		return false;
	}
	int budget_msec = 0; // Requests that build in the same frame share the largest of their budgets.
	for (const Ref<LoadRequest> &request : reg->building) {
		budget_msec = MAX(budget_msec, request->_get_budget_msec());
	}
	const uint64_t budget_usec = uint64_t(budget_msec) * 1000;
	const uint64_t slice_start = OS::get_singleton()->get_ticks_usec();
	uint64_t used_usec = 0;
	bool first = true;
	reg->in_build = true; // Steps started by user code in this slice wait for the next one.
	while (!reg->building.is_empty() && (first || used_usec < budget_usec)) {
		const Ref<LoadRequest> request = reg->building[0];
		const BuildResult result = request->_build_units(budget_usec > used_usec ? budget_usec - used_usec : 0, first);
		if (result == BUILD_NEXT_SLICE) {
			break;
		}
		if (result == BUILD_DONE) {
			reg->building.remove_at(0); // Steps queued meanwhile are appended: the index stays valid.
		}
		used_usec = OS::get_singleton()->get_ticks_usec() - slice_start;
		first = false;
	}
	reg->in_build = false;
	return !reg->building.is_empty();
}

// Builds as many units as fit into `p_left_usec` by the average time of the units so far (at least one): the next
// nodes of a scene, or the next instances of a spawn. The time is checked between batches, not per node.
LoadRequest::BuildResult LoadRequest::_build_units(uint64_t p_left_usec, bool p_first) {
	if (_is_data()) {
		return DataRequests::build(this, p_left_usec) ? BUILD_MORE : BUILD_DONE;
	}
	if (built) {
		return BUILD_DONE;
	}
	if (state != STATE_RUNNING) {
		_end_build(OK); // Canceled (or failed): a partly built scene is freed.
		return BUILD_DONE;
	}
	if (target.is_valid() && !ObjectDB::get_instance<Node>(target)) {
		ERR_PRINT(vformat("LoadRequest: the parent of step \"%s\" was freed before the nodes were added.", step_name));
		_end_build(ERR_DOES_NOT_EXIST);
		return BUILD_DONE;
	}
	if (kind == KIND_SCENE && instantiation->is_built()) {
		// The last unit: connections, node paths and, with a parent, `_enter_tree()` and `_ready()` of every node. It
		// costs about as much as building the nodes did, so it waits for a fresh slice unless that fits.
		if (!p_first && build_usec > p_left_usec) {
			return BUILD_NEXT_SLICE;
		}
		Node *root = instantiation->finish();
		if (!root) {
			_end_build(ERR_CANT_CREATE);
			return BUILD_DONE;
		}
		built_root = root->get_instance_id();
		if (_add_built(root)) {
			_end_build(OK);
		}
		return BUILD_DONE;
	}
	const uint64_t batch_start_usec = OS::get_singleton()->get_ticks_usec();
	int units = 1;
	if (built_count > 0 && p_left_usec > 0) {
		// Half of what fits by the average, so that a slower unit does not overshoot much; at most 256 between two checks.
		const uint64_t unit_usec = MAX(build_usec / uint64_t(built_count), uint64_t(1));
		units = int(CLAMP(p_left_usec / unit_usec / 2, uint64_t(1), uint64_t(256)));
	}
	if (kind == KIND_SCENE) {
		if (!instantiation->step(units)) {
			_end_build(ERR_CANT_CREATE);
			return BUILD_DONE;
		}
		built_count = instantiation->get_built_count();
	} else {
		for (int unit = 0; unit < units && built_count < build_total && state == STATE_RUNNING; unit++) {
			Node *node = scene->instantiate();
			if (!node) {
				_end_build(ERR_CANT_CREATE);
				return BUILD_DONE;
			}
			if (setup.is_valid()) {
				// Before `add_child()`: the node can be placed before `_ready()`.
				const ObjectID node_id = node->get_instance_id();
				const Variant node_arg = node;
				const Variant index_arg = built_count;
				const Variant *args[2] = { &node_arg, &index_arg };
				Variant ret;
				Callable::CallError ce;
				setup.callp(args, 2, ret, ce);
				if (ce.error != Callable::CallError::CALL_OK) {
					ERR_PRINT(vformat("LoadRequest: the setup of step \"%s\" failed: %s.", step_name, Variant::get_callable_error_text(setup, args, 2, ce)));
					if (ObjectDB::get_instance(node_id)) {
						memdelete(node);
					}
					_end_build(ERR_INVALID_PARAMETER);
					return BUILD_DONE;
				}
				if (!ObjectDB::get_instance(node_id)) {
					built_count++; // Freed by the setup: counted, nothing to add.
					continue;
				}
			}
			if (!_add_built(node)) {
				return BUILD_DONE;
			}
			built_count++;
		}
	}
	build_usec += OS::get_singleton()->get_ticks_usec() - batch_start_usec;
	_mark_dirty();
	if (kind == KIND_SPAWN && (built_count >= build_total || state != STATE_RUNNING)) {
		_end_build(OK);
		return BUILD_DONE;
	}
	return BUILD_MORE;
}

// Adds a built node to the parent, fetched again: user code (`_init()`, setters, the setup) may have freed it.
// Without a parent the node stays with the caller. Returns false (and frees the node) if the parent is gone.
bool LoadRequest::_add_built(Node *p_node) {
	if (target.is_null()) {
		return true;
	}
	Node *target_node = ObjectDB::get_instance<Node>(target);
	if (!target_node) {
		ERR_PRINT(vformat("LoadRequest: the parent of step \"%s\" was freed before the nodes were added.", step_name));
		built_root = ObjectID();
		memdelete(p_node);
		_end_build(ERR_DOES_NOT_EXIST);
		return false;
	}
	target_node->add_child(p_node);
	return true;
}

void LoadRequest::_end_build(Error p_error) {
	if (instantiation) {
		memdelete(instantiation); // Frees the nodes unless the scene was finished.
		instantiation = nullptr;
	}
	scene.unref(); // `files[0]` still holds a loaded scene for `get_resource()`.
	setup = Callable();
	built = true;
	build_error = p_error;
	_mark_dirty();
}

// The end of a data request; the flush sends the signal.
void LoadRequest::_end_data(const Ref<DataResult> &p_result) {
	custom_result = p_result;
	build_error = p_result->get_error();
	built = true;
	_mark_dirty();
}

void LoadRequest::_print_unheard_error() const {
	if (!_is_data()) {
		return;
	}
	for (const LoadRequest *request = this; request; request = request->parent) {
		if (request->has_connections(SNAME("failed"))) {
			return;
		}
	}
	const int line = custom_result->get_error_line();
	String reason = custom_result->get_error_message().trim_suffix(".");
	if (reason.length() > 1 && !is_unicode_upper_case(reason[1])) { // Not `XML ...`.
		reason = reason.left(1).to_lower() + reason.substr(1);
	}
	const bool loads = kind == KIND_DATA_READ;
	String text = vformat("%s \"%s\" failed%s: %s.", loads ? "Loading" : "Saving", step_name, line > 0 ? vformat(" in line %d", line) : String(), reason);
	if (loads && custom_result->get_error() != ERR_DOES_NOT_EXIST) { // That one: the target was freed.
		text += " The target was not changed.";
	}
	ERR_PRINT(text);
}

int LoadRequest::_get_budget_msec() const {
	for (const LoadRequest *request = this; request; request = request->parent) {
		if (request->frame_budget_msec > 0) {
			return request->frame_budget_msec;
		}
	}
	return MAX(int(GLOBAL_GET("application/run/load_request_frame_budget_msec")), 0);
}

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
	// Dependencies carry progress only: whether the main file fails is its own load's decision, the same on every platform.
	file.error = file.dependency ? OK : err;
	if (kind == KIND_PRELOADS && file.resource.is_valid() && ResourceDatabase::get_singleton()) {
		ResourceDatabase::get_singleton()->store_preloaded(file.path, file.resource);
	}
	if ((kind == KIND_RESOURCE || kind == KIND_SCENE) && p_file == 0) {
		// The main file is loaded, so are its dependencies (also those someone else loaded meanwhile).
		for (uint32_t idx = 1; idx < files.size(); idx++) {
			_finish_file(idx, OK);
		}
		if (kind == KIND_SCENE && state == STATE_RUNNING && files[0].error == OK) {
			_start_build();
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
	if (state == STATE_RUNNING && _is_data() && (built || !DataRequests::cancel(this))) {
		return; // The file or the target is set already.
	}
	if (state == STATE_IDLE || state == STATE_RUNNING) {
		// Files that already load finish in the background and are released then.
		const bool was_running = state == STATE_RUNNING;
		state = STATE_CANCELED;
		_mark_dirty();
		// A queued build frees its nodes now; the one being built (cancel() from its setup) stops after this unit.
		LoadRequestRegistry *reg = registry;
		if (was_running && (kind == KIND_SCENE || kind == KIND_SPAWN) && !built && reg && !(reg->in_build && !reg->building.is_empty() && reg->building[0] == this)) {
			_end_build(OK);
		}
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

void LoadRequest::finish(Error p_error, const Ref<DataResult> &p_result) {
	ERR_FAIL_COND_MSG(kind != KIND_CUSTOM, "LoadRequest: finish() is only for custom steps (add_custom()).");
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "LoadRequest: call finish() on the main thread.");
	ERR_FAIL_COND_MSG(_is_done(), "LoadRequest: the step is already done.");
	custom_error = p_error;
	custom_result = p_result;
	if (p_error == OK) {
		total_units = MAX(total_units, 1);
		completed_units = total_units;
	}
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
			first_error = custom_error;
			done = total_units > 0 && completed_units >= total_units;
		} break;
		case KIND_SPAWN:
		case KIND_DATA_READ:
		case KIND_DATA_WRITE: {
			first_error = build_error;
			done = built;
		} break;
		default: {
			first_error = collect_error;
			for (const File &file : files) {
				if (first_error == OK) {
					first_error = file.error;
				}
			}
			if (first_error == OK) {
				first_error = build_error;
			}
			done = !collecting && files_done == files.size() && (kind != KIND_SCENE || built);
		} break;
	}
	if (first_error != OK) {
		error = first_error;
		state = STATE_FAILED; // Other steps keep loading; the request reports the first error once.
	} else if (done) {
		state = STATE_FINISHED;
		duration_msec = double(OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0;
		if (kind == KIND_GROUP) {
			_save_profile();
		}
	}
}

// Timing profile: the duration of each step of the last run, in a ConfigFile.

void LoadRequest::_load_profile() {
	profile.clear();
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(timing_profile) != OK || !config->has_section("durations")) {
		return; // No profile yet: the counts decide.
	}
	const Vector<String> keys = config->get_section_keys("durations");
	for (const String &key : keys) {
		profile[key] = double(config->get_value("durations", key, 0.0));
	}
}

void LoadRequest::_save_profile() const {
	// Only `user://` is writable on every platform (a shipped `res://` profile is read-only in an export).
	if (!timing_profile.begins_with("user://")) {
		return;
	}
	Ref<ConfigFile> config;
	config.instantiate();
	for (const KeyValue<StringName, double> &retired : retired_durations) {
		config->set_value("durations", retired.key, retired.value);
	}
	for (const Ref<LoadRequest> &step : steps) {
		config->set_value("durations", step->step_name, step->duration_msec);
	}
	const String dir = timing_profile.get_base_dir();
	if (!DirAccess::exists(dir)) {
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
			r_done += retired_units;
			r_total += retired_units;
			if (weight_mode != WEIGHT_MODE_COUNT || state == STATE_FINISHED) {
				r_done = double(get_ratio()) * r_total; // A weighted group keeps its unit count for its parent.
			}
		} break;
		case KIND_CUSTOM: {
			r_total = total_units;
			r_done = MIN(completed_units, total_units);
		} break;
		case KIND_SPAWN: {
			r_total = build_total;
			r_done = built_count;
		} break;
		case KIND_DATA_READ:
		case KIND_DATA_WRITE: {
			// One unit, like a file.
			r_total = 1.0;
			r_done = state == STATE_FINISHED ? 1.0 : MIN(DataRequests::get_progress(*data, kind == KIND_DATA_WRITE), 0.9999);
		} break;
		default: {
			r_total = files.size();
			for (const File &file : files) {
				// The finish event is the last unit of a file: its load steps fill it up to just below 1.
				const double fill = file.done ? 1.0 : double(file.steps_done) / double(file.steps_total + 1);
				const double share = total_bytes > 0 ? r_total * double(file.size) / double(total_bytes) : 1.0;
				r_done += fill * share;
			}
			if (kind == KIND_SCENE) {
				// Building is one more unit (one instantiation), filled by its nodes. The node count is only known
				// once the file is loaded: counting each node would grow the total late and stall the bar.
				r_total += 1.0;
				r_done += built ? 1.0 : (build_total > 0 ? double(built_count) / double(build_total) : 0.0);
			}
		} break;
	}
	if (state == STATE_CANCELED) {
		r_done = r_total; // A canceled step no longer holds its group back.
	}
}

float LoadRequest::_compute_ratio() const {
	if (kind == KIND_GROUP && weight_mode != WEIGHT_MODE_COUNT && !(steps.is_empty() && retired_durations.is_empty())) {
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
			weighted += share * double(step->_get_uncapped_ratio()); // The cap below 1.0 applies to the whole bar only.
		}
		// Steps that left the group are complete.
		if (weight_mode == WEIGHT_MODE_CUSTOM) {
			sum += retired_weight;
			weighted += retired_weight;
		} else {
			for (const KeyValue<StringName, double> &retired : retired_durations) {
				const double *measured = profile.getptr(retired.key);
				complete = complete && measured && *measured > 0.0;
				sum += measured ? *measured : 0.0;
				weighted += measured ? *measured : 0.0;
			}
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
		done += retired_units;
		total += retired_units;
	} else {
		_get_units(done, total);
	}
	if (total <= 0.0) {
		return 0.0f;
	}
	return float(CLAMP(done / total, 0.0, 1.0));
}

float LoadRequest::_get_uncapped_ratio() const {
	if (state == STATE_FINISHED) {
		return 1.0f;
	}
	const float ratio = _compute_ratio();
	return state == STATE_RUNNING ? MAX(ratio, ratio_floor) : ratio;
}

float LoadRequest::get_ratio() const {
	if (state == STATE_FINISHED) {
		return 1.0f; // Exactly 1 only when finished.
	}
	return MIN(_get_uncapped_ratio(), 0.9999f);
}

int LoadRequest::_get_group_count(bool p_total) const {
	if (_is_data()) {
		return p_total || state == STATE_FINISHED ? 1 : 0; // One unit, like a file.
	}
	return p_total ? get_total_count() : get_completed_count();
}

int LoadRequest::get_completed_count() const {
	switch (kind) {
		case KIND_GROUP: {
			int count = retired_completed;
			for (const Ref<LoadRequest> &step : steps) {
				count += step->_get_group_count(false);
			}
			return count;
		}
		case KIND_CUSTOM:
			return completed_units;
		case KIND_SPAWN:
			return built_count;
		case KIND_DATA_READ:
		case KIND_DATA_WRITE:
			return int(MIN(DataRequests::get_count(*data, false), int64_t(INT32_MAX)));
		default:
			return int(files_done) + built_count; // A scene: its files and its built nodes.
	}
}

int LoadRequest::get_total_count() const {
	switch (kind) {
		case KIND_GROUP: {
			int count = retired_count;
			for (const Ref<LoadRequest> &step : steps) {
				count += step->_get_group_count(true);
			}
			return count;
		}
		case KIND_CUSTOM:
			return total_units;
		case KIND_SPAWN:
			return build_total;
		case KIND_DATA_READ:
		case KIND_DATA_WRITE:
			return int(MIN(DataRequests::get_count(*data, true), int64_t(INT32_MAX)));
		default:
			return int(files.size()) + build_total;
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

Ref<DataResult> LoadRequest::get_result() const {
	return _is_data() && state != STATE_FINISHED && state != STATE_FAILED ? Ref<DataResult>() : custom_result;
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

Node *LoadRequest::get_node() const {
	return built_root.is_valid() ? ObjectDB::get_instance<Node>(built_root) : nullptr;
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
		parent->ratio_floor = 0.0f; // New weights may lower the bar.
		parent->_mark_dirty();
	}
}

float LoadRequest::get_weight() const {
	return weight;
}

void LoadRequest::set_weight_mode(WeightMode p_mode) {
	ERR_FAIL_INDEX(int(p_mode), int(WEIGHT_MODE_MAX));
	weight_mode = p_mode;
	ratio_floor = 0.0f; // Another mode may lower the bar.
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

void LoadRequest::set_frame_budget_msec(int p_msec) {
	ERR_FAIL_COND_MSG(p_msec < 0, vformat("frame_budget_msec cannot be negative (%d).", p_msec));
	frame_budget_msec = p_msec;
}

int LoadRequest::get_frame_budget_msec() const {
	return frame_budget_msec;
}

LoadRequest::~LoadRequest() {
	if (data) {
		memdelete(data);
	}
	if (pending_collect) {
		memdelete(pending_collect);
	}
	if (instantiation) {
		memdelete(instantiation);
	}
	for (const Ref<LoadRequest> &step : steps) {
		step->parent = nullptr;
	}
}

void LoadRequest::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_resource", "path", "type_hint", "name"), &LoadRequest::add_resource, DEFVAL(String()), DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_manifest", "manifest", "name"), &LoadRequest::add_manifest, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_preloads", "preloads", "name"), &LoadRequest::add_preloads, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_scene", "path", "parent", "name"), &LoadRequest::add_scene, DEFVAL(Variant()), DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_spawn", "scene", "count", "parent", "setup", "name"), &LoadRequest::add_spawn, DEFVAL(Callable()), DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("add_custom", "name", "total"), &LoadRequest::add_custom, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("add_request", "request", "name"), &LoadRequest::add_request, DEFVAL(StringName()));

	ClassDB::bind_method(D_METHOD("start"), &LoadRequest::start);
	ClassDB::bind_method(D_METHOD("cancel"), &LoadRequest::cancel);
	ClassDB::bind_method(D_METHOD("complete_unit", "count"), &LoadRequest::complete_unit, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("finish", "error", "result"), &LoadRequest::finish, DEFVAL(OK), DEFVAL(Variant()));

	ClassDB::bind_method(D_METHOD("get_name"), &LoadRequest::get_name);
	ClassDB::bind_method(D_METHOD("get_kind"), &LoadRequest::get_kind);
	ClassDB::bind_method(D_METHOD("get_state"), &LoadRequest::get_state);
	ClassDB::bind_method(D_METHOD("get_error"), &LoadRequest::get_error);
	ClassDB::bind_method(D_METHOD("get_result"), &LoadRequest::get_result);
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
	ClassDB::bind_method(D_METHOD("set_frame_budget_msec", "msec"), &LoadRequest::set_frame_budget_msec);
	ClassDB::bind_method(D_METHOD("get_frame_budget_msec"), &LoadRequest::get_frame_budget_msec);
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
	ClassDB::bind_method(D_METHOD("get_node"), &LoadRequest::get_node);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "status_text"), "set_status_text", "get_status_text");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "indeterminate"), "set_indeterminate", "is_indeterminate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater"), "set_weight", "get_weight");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "weight_mode", PROPERTY_HINT_ENUM, "Count,Profile,Custom"), "set_weight_mode", "get_weight_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "weigh_files_by_size"), "set_weigh_files_by_size", "is_weigh_files_by_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "keep_finished_steps"), "set_keep_finished_steps", "is_keep_finished_steps");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "timing_profile", PROPERTY_HINT_SAVE_FILE, "*.cfg"), "set_timing_profile", "get_timing_profile");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "frame_budget_msec", PROPERTY_HINT_RANGE, "0,100,1,or_greater,suffix:ms"), "set_frame_budget_msec", "get_frame_budget_msec");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("changed"));
	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error")));

	BIND_ENUM_CONSTANT(KIND_GROUP);
	BIND_ENUM_CONSTANT(KIND_RESOURCE);
	BIND_ENUM_CONSTANT(KIND_MANIFEST);
	BIND_ENUM_CONSTANT(KIND_PRELOADS);
	BIND_ENUM_CONSTANT(KIND_CUSTOM);
	BIND_ENUM_CONSTANT(KIND_SCENE);
	BIND_ENUM_CONSTANT(KIND_SPAWN);
	BIND_ENUM_CONSTANT(KIND_DATA_READ);
	BIND_ENUM_CONSTANT(KIND_DATA_WRITE);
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
