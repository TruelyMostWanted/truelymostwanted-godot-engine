/**************************************************************************/
/*  test_info.h                                                           */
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

#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// A test that a script marks. `path` and `function` together identify it.
struct TestInfo {
	String path;
	StringName function;
	String name; // The text of the mark, or the function name.
	int32_t line = 0;
	bool is_static = false;
	String file; // Only set if `line` is not in `path`: a C# class can have several files.

	const String &get_file() const { return file.is_empty() ? path : file; }
};

struct TestMessage {
	String text;
	String path;
	int32_t line = 0;
	bool fails_test = false;
};

struct TestResult {
	enum State : uint8_t {
		STATE_NOT_RUN = 0,
		STATE_RUNNING = 1,
		STATE_PASSED = 2,
		STATE_FAILED = 3,
	};

	String path;
	StringName function;
	uint64_t duration_usec = 0;
	Vector<TestMessage> messages;
	uint8_t state = STATE_NOT_RUN;
};
