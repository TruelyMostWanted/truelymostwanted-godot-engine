/**************************************************************************/
/*  binary_record_request.h                                               */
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

#include "core/io/data_result.h"
#include "core/object/ref_counted.h"
#include "scene/main/load_request.h"

// The `request_` calls (#811, #859): one custom LoadRequest step with one unit. The worker part runs on a thread (a slice of the
// main thread without threads); the main part follows on the main thread, because objects and nodes are built there unless
// the options say `build_on_worker`. C++ only.
class BinaryRecordRequestWork {
public:
	// The outcome, set by run_worker() or run_main(); handed to LoadRequest.finish() on the main thread.
	Ref<DataResult> result;
	// True: run_main() follows on the main thread.
	virtual bool run_worker() = 0;
	virtual void run_main() {}
	virtual ~BinaryRecordRequestWork() {}
};

namespace BinaryRecordRequest {
// Takes ownership of `p_work`. `p_on_worker` false: everything runs on the main thread, deferred.
Ref<LoadRequest> start(const String &p_name, BinaryRecordRequestWork *p_work, bool p_on_worker);
} //namespace BinaryRecordRequest
