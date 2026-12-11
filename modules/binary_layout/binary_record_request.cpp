/**************************************************************************/
/*  binary_record_request.cpp                                             */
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

#include "binary_record_request.h"

#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"

namespace {
struct Job {
	Ref<LoadRequest> request;
	BinaryRecordRequestWork *work = nullptr;
};
} //namespace

static void _finish(uint64_t p_job) {
	Job *job = (Job *)(uintptr_t)p_job;
	const Ref<DataResult> &result = job->work->result;
	if (result.is_valid()) {
		job->request->finish(result->get_error(), result);
	} else {
		job->request->complete_unit();
	}
	memdelete(job->work);
	memdelete(job);
}

static void _main_phase(uint64_t p_job) {
	Job *job = (Job *)(uintptr_t)p_job;
	job->work->run_main();
	_finish(p_job);
}

static void _main_all(uint64_t p_job) {
	Job *job = (Job *)(uintptr_t)p_job;
	if (job->work->run_worker()) {
		job->work->run_main();
	}
	_finish(p_job);
}

#ifdef THREADS_ENABLED
static void _worker_task(void *p_job) {
	Job *job = (Job *)p_job;
	const bool main_follows = job->work->run_worker();
	const uint64_t id = (uint64_t)(uintptr_t)job;
	if (main_follows) {
		callable_mp_static(&_main_phase).bind(id).call_deferred();
	} else {
		callable_mp_static(&_finish).bind(id).call_deferred();
	}
}
#endif // THREADS_ENABLED

Ref<LoadRequest> BinaryRecordRequest::start(const String &p_name, BinaryRecordRequestWork *p_work, bool p_on_worker) {
	Job *job = memnew(Job);
	job->request = LoadRequest::create_custom(p_name, 1);
	job->work = p_work;
	Ref<LoadRequest> request = job->request;
	request->start();
	const uint64_t id = (uint64_t)(uintptr_t)job;
#ifdef THREADS_ENABLED
	if (p_on_worker) {
		WorkerThreadPool::get_singleton()->add_native_task(&_worker_task, job, false, "Binary layout request");
		return request;
	}
#endif // THREADS_ENABLED
	callable_mp_static(&_main_all).bind(id).call_deferred();
	return request;
}
