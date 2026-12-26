/**************************************************************************/
/*  parquet_request.cpp                                                   */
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

#include "parquet_request.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#ifndef THREADS_ENABLED
#include "scene/main/scene_tree.h"
#endif

namespace {
struct Job {
	Ref<LoadRequest> request;
	ParquetRequestWork *work = nullptr;
	String path; // Absolute.
	bool more = true;
	bool active = false; // False while an older request works on the same file.
#ifdef THREADS_ENABLED
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
#endif
};
} //namespace

// Main thread only, in the order they were started.
static LocalVector<Job *> jobs;
static Mutex busy_mutex;
static HashMap<String, int> busy_paths;

static String _to_absolute(const String &p_path) {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	return settings ? settings->globalize_path(p_path).simplify_path() : p_path.simplify_path();
}

static void _set_busy(const String &p_path, bool p_busy) {
	MutexLock lock(busy_mutex);
	if (p_busy) {
		busy_paths[p_path]++;
	} else if (--busy_paths[p_path] <= 0) {
		busy_paths.erase(p_path);
	}
}

static void _start_next();

// Frees the work first: a file that is not finished is taken back before the next request opens it.
static void _end_job(Job *p_job) {
	jobs.erase(p_job);
	memdelete(p_job->work);
	_set_busy(p_job->path, false);
	memdelete(p_job);
}

// Main thread, between two pieces: the end, or true for the next piece.
static bool _check_job(Job *p_job) {
	ParquetRequestWork *work = p_job->work;
	if (p_job->request->get_state() == LoadRequest::STATE_CANCELED) {
		_end_job(p_job);
		return false;
	}
	const bool failed = work->result.is_valid() && !work->result->is_ok();
	if (p_job->more && !failed) {
		p_job->request->set_total_count(MAX(work->total_pieces, 1));
		p_job->request->set_completed_count(work->done_pieces);
		return true;
	}
	if (!failed) {
		work->run_main();
	}
	const Ref<DataResult> result = work->result.is_valid() ? work->result : DataResult::create(Variant(), OK);
	const Ref<LoadRequest> request = p_job->request;
	_end_job(p_job);
	// run_main() may run a script that cancels.
	if (request->get_state() == LoadRequest::STATE_RUNNING) {
		request->finish(result->get_error(), result);
	}
	return false;
}

#ifdef THREADS_ENABLED
static void _piece_done(uint64_t p_job);

static void _run_piece(void *p_job) {
	Job *job = (Job *)p_job;
	job->more = job->work->run_piece();
	MessageQueue::get_main_singleton()->push_callable(callable_mp_static(&_piece_done).bind((uint64_t)(uintptr_t)job));
}

static void _queue_piece(Job *p_job) {
	p_job->task = WorkerThreadPool::get_singleton()->add_native_task(&_run_piece, p_job, false, "Parquet request");
}

static void _piece_done(uint64_t p_job) {
	Job *job = (Job *)(uintptr_t)p_job;
	if (!jobs.has(job)) {
		return; // finish_all() was faster.
	}
	WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task); // Done already: releases the task.
	job->task = WorkerThreadPool::INVALID_TASK_ID;
	if (_check_job(job)) {
		_queue_piece(job);
	} else {
		_start_next();
	}
}
#else
static bool frame_connected = false;

// One piece of every active job.
static void _run_frame() {
	frame_connected = false;
	const LocalVector<Job *> current(jobs);
	for (Job *job : current) {
		if (!job->active || !jobs.has(job)) {
			continue;
		}
		if (job->request->get_state() != LoadRequest::STATE_CANCELED) {
			job->more = job->work->run_piece();
		}
		_check_job(job);
	}
	_start_next();
}

static void _queue_piece(Job *p_job) {
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree) {
		// No frames (tools, tests): everything runs now.
		do {
			p_job->more = p_job->work->run_piece();
		} while (_check_job(p_job));
		return;
	}
	if (!frame_connected) {
		frame_connected = true;
		tree->connect(SNAME("process_frame"), callable_mp_static(&_run_frame), Object::CONNECT_ONE_SHOT);
	}
}
#endif // THREADS_ENABLED

// Starts what waited for a file, and keeps the frames coming without threads.
static void _start_next() {
	const LocalVector<Job *> current(jobs);
	for (uint32_t i = 0; i < current.size(); i++) {
		Job *job = current[i];
		if (job->active) {
#ifndef THREADS_ENABLED
			_queue_piece(job);
#endif
			continue;
		}
		bool is_free = true;
		for (uint32_t j = 0; j < i && is_free; j++) {
			is_free = current[j]->path != job->path;
		}
		if (is_free) {
			job->active = true;
			_queue_piece(job);
		}
	}
}

Ref<LoadRequest> ParquetRequest::start(const String &p_path, ParquetRequestWork *p_work) {
	if (!Thread::is_main_thread()) {
		memdelete(p_work);
		ERR_FAIL_V_MSG(Ref<LoadRequest>(), "A Parquet request can only be started on the main thread.");
	}
	Job *job = memnew(Job);
	job->request = LoadRequest::create_custom(p_path, MAX(p_work->total_pieces, 1));
	job->work = p_work;
	job->path = _to_absolute(p_path);
	const Ref<LoadRequest> request = job->request;
	request->start();
	bool is_free = true;
	for (const Job *other : jobs) {
		is_free = is_free && other->path != job->path;
	}
	jobs.push_back(job);
	_set_busy(job->path, true);
	if (is_free) {
		job->active = true;
		_queue_piece(job);
	}
	return request;
}

Ref<LoadRequest> ParquetRequest::fail(const String &p_path, const Ref<DataResult> &p_result) {
	const Ref<LoadRequest> request = LoadRequest::create_custom(p_path, 1);
	request->start();
	request->finish(p_result->get_error(), p_result); // The signal comes later, the caller can still connect it.
	return request;
}

bool ParquetRequest::is_busy(const String &p_path) {
	MutexLock lock(busy_mutex);
	return !busy_paths.is_empty() && busy_paths.has(_to_absolute(p_path));
}

void ParquetRequest::finish_all() {
	while (!jobs.is_empty()) {
		Job *job = jobs[jobs.size() - 1];
#ifdef THREADS_ENABLED
		if (job->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		}
#endif
		_end_job(job);
	}
	jobs.reset();
	MutexLock lock(busy_mutex);
	busy_paths.clear();
}
