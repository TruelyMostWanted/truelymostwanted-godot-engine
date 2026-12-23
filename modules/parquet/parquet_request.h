/**************************************************************************/
/*  parquet_request.h                                                     */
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

// The `request_` calls (#2223): one custom LoadRequest step whose work is cut into pieces, one group of records each. Every
// piece is one task on a worker; without threads it is one piece per frame. Between two pieces the main thread sets the
// progress and looks for cancel(), so the work and the main thread never use the same data at once. C++ only.
class ParquetRequestWork {
public:
	// The outcome; handed to LoadRequest.finish() on the main thread. Null at the end: success without a value.
	Ref<DataResult> result;
	int total_pieces = 1;
	int done_pieces = 0;

	// One piece. False after the last one or when `result` has an error.
	virtual bool run_piece() = 0;
	// The end on the main thread, after the last piece and not after cancel(): objects and nodes are built here.
	virtual void run_main() {}
	virtual ~ParquetRequestWork() {}
};

namespace ParquetRequest {
// Main thread. Takes ownership of `p_work`; freeing it must take back what is not finished. Two requests for the same file run one
// after the other.
Ref<LoadRequest> start(const String &p_path, ParquetRequestWork *p_work);
// A request that failed before its first piece.
Ref<LoadRequest> fail(const String &p_path, const Ref<DataResult> &p_result);
// Whether a request still works on the file. Any thread.
bool is_busy(const String &p_path);
// Ends all requests, before the module is gone. What is not finished is taken back.
void finish_all();
} //namespace ParquetRequest
