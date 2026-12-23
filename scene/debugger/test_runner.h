/**************************************************************************/
/*  test_runner.h                                                         */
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

#ifdef DEBUG_ENABLED // A release export has no tests.

#include "core/debugger/test_info.h"
#include "core/error/error_macros.h"
#include "core/object/script_language.h"
#include "core/os/mutex.h"
#include "scene/main/node.h"

#include <cstdlib> // EXIT_FAILURE

// Finds the tests that the scripts of a project mark, runs them one after the other and quits.
// Exit code 0 means that at least one test ran and all passed. Add it to the root of the tree to start.
class TestRunner : public Node {
	GDCLASS(TestRunner, Node);

public:
	struct FoundTest {
		// Without a function: the script has errors. Then `name` is the text to show and `line` the place of the first error.
		TestInfo info;
		Ref<Script> script;
	};

private:
	Vector<String> filters;
	String folder;
	String list_path;
	double time_limit = 0.0;

	Vector<FoundTest> tests;
	Vector<TestResult> results;
	bool is_started = false;
	bool is_done = false;
	bool is_editor_stuck = false; // It does not read the messages of the run.
	int exit_code = EXIT_FAILURE;
	int passed_count = 0;
	int failed_count = 0;
	uint64_t total_usec = 0;

	// The current test.
	int current = -1;
	ObjectID object_id;
	Ref<RefCounted> object_ref; // Holds the object if it counts its references.
	Ref<RefCounted> waiting_state; // Without it, a waiting test never ends.
	uint64_t started_usec = 0;
	uint64_t last_frame_usec = 0;
	uint64_t last_break_usec = 0;
	uint64_t waited_usec = 0;

	// Errors and the end of a test may come from any thread.
	Mutex mutex;
	bool is_test_running = false;
	bool is_test_finished = false;
	uint64_t finished_usec = 0;
	Variant value;
	Vector<TestMessage> messages;

	ErrorHandlerList error_handler;

	static void _error_handler(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type);

	void _process_frame();
	void _start_run();
	void _finish_run();

	void _start_test(int p_index);
	Object *_create_object(const Ref<Script> &p_script);
	void _free_object();
	bool _has_finished();
	void _on_test_finished(const Variant &p_value, int p_index);
	void _fail_test(const String &p_text);
	void _finish_test();
	void _print_result(const TestResult &p_result) const;
	void _send_message(const String &p_message, const Array &p_data);

protected:
	void _notification(int p_what);

public:
	// All tests below a folder: scripts in the order of their path, tests in the order of the file.
	static Vector<FoundTest> find_tests(const String &p_folder);
	// One match is enough. Without a filter every test matches.
	static bool matches_filters(const TestInfo &p_test, const Vector<String> &p_filters);
	// Exact, unlike the filters: a place is one test ("res://player.gd::_test_armor") or a whole script ("res://player.gd::").
	static bool matches_places(const TestInfo &p_test, const Vector<String> &p_places);
	// "14 ms", from one second on "10.01 s".
	static String get_time_text(uint64_t p_usec);
	// "Waited longer than 10 seconds.", with decimals only if there are some.
	static String get_timeout_text(double p_seconds);
	static Dictionary result_to_dictionary(const TestResult &p_result);

	const Vector<TestResult> &get_results() const { return results; }
	bool has_finished_run() const { return is_done; }

	// The list is a file of the editor with one place per line. Then only these tests run.
	explicit TestRunner(const Vector<String> &p_filters = Vector<String>(), const String &p_folder = "res://", const String &p_list_path = String());
};

#endif // DEBUG_ENABLED
