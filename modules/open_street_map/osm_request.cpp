/**************************************************************************/
/*  osm_request.cpp                                                       */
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

#include "osm_request.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"

static constexpr int PROGRESS_UNITS = 1000;

bool OSMRequest::_step(uint64_t p_max_usec) {
	if (!job) {
		job = memnew(OSMDeserializer::Job(path, options));
	}
	const bool more = job->step(p_max_usec);
	// The last unit follows when the map is filled.
	const int reached = MIN(int(job->get_progress() * PROGRESS_UNITS), PROGRESS_UNITS - 1);
	if (reached > units) {
		request->complete_unit(reached - units);
		units = reached;
	}
	return more;
}

#ifdef THREADS_ENABLED
void OSMRequest::_run(void *p_request) {
	OSMRequest *self = static_cast<OSMRequest *>(p_request);
	while (!self->stopped.is_set() && self->_step(10000)) {
	}
	callable_mp(self, &OSMRequest::_finish).call_deferred();
}
#endif // THREADS_ENABLED

void OSMRequest::_wait_for_frame() {
	SceneTree::get_singleton()->connect(SNAME("process_frame"), callable_mp(this, &OSMRequest::_step_frame), CONNECT_ONE_SHOT);
}

void OSMRequest::_step_frame() {
	const uint64_t budget = MAX(int(GLOBAL_GET("application/run/load_request_frame_budget_msec")), 1);
	if (!stopped.is_set() && _step(budget * 1000)) {
		_wait_for_frame();
	} else {
		_finish();
	}
}

void OSMRequest::_request_changed() {
	if (!request->is_running()) {
		stopped.set();
	}
}

void OSMRequest::_quit() {
	stopped.set();
	if (task < 0) {
		memdelete(this);
	}
}

void OSMRequest::_finish() {
#ifdef THREADS_ENABLED
	if (task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task); // It is done, this only frees it.
	}
#endif // THREADS_ENABLED
	// A canceled request leaves the map as it is.
	if (request->is_running() && !stopped.is_set()) {
		Ref<DataResult> result = job->get_failure();
		if (result.is_null()) {
			result = job->finish(target);
		}
		if (request->is_running()) { // The map tells others that it changed, and they may cancel.
			request->finish(result->get_error(), result);
		}
	}
	memdelete(this);
}

Ref<LoadRequest> OSMRequest::start(const String &p_path, const Ref<OpenStreetMap> &p_target, const Ref<OSMOptions> &p_options, bool p_on_thread) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), Ref<LoadRequest>(), "OSMDeserializer.request_deserialize_from_file_into(): only possible on the main thread.");
	Ref<LoadRequest> request = LoadRequest::create_custom(p_path.get_file(), PROGRESS_UNITS);
	request->start();
	if (p_target.is_null()) {
		request->finish(ERR_INVALID_PARAMETER, DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("%s: The target is null, it has to be an OpenStreetMap.", p_path), 0, 0, "target"));
		return request;
	}

	OSMRequest *self = memnew(OSMRequest);
	self->request = request;
	self->target = p_target;
	self->path = p_path;
	if (p_options.is_valid()) {
		// A copy, so the options can change while a thread reads.
		self->options.instantiate();
		self->options->set_center_latitude(p_options->get_center_latitude());
		self->options->set_center_longitude(p_options->get_center_longitude());
		self->options->set_size(p_options->get_size());
		self->options->set_max_points(p_options->get_max_points());
	}
	request->connect(SNAME("changed"), callable_mp(self, &OSMRequest::_request_changed));
	SceneTree *tree = SceneTree::get_singleton();
	const bool has_frames = tree && tree->get_root();
	if (has_frames) {
		tree->get_root()->connect(SceneStringName(tree_exiting), callable_mp(self, &OSMRequest::_quit), CONNECT_ONE_SHOT);
	}
#ifdef THREADS_ENABLED
	if (p_on_thread) {
		self->task = WorkerThreadPool::get_singleton()->add_native_task(&_run, self, false, "OpenStreetMap request");
		return request;
	}
#endif // THREADS_ENABLED
	if (has_frames) {
		self->_wait_for_frame();
	} else {
		while (self->_step(UINT64_MAX)) {
		}
		self->_finish();
	}
	return request;
}

OSMRequest::~OSMRequest() {
	if (job) {
		memdelete(job);
	}
}
