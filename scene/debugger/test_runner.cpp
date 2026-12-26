/**************************************************************************/
/*  test_runner.cpp                                                       */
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

#include "test_runner.h"

#ifdef DEBUG_ENABLED

#include "core/config/project_settings.h"
#include "core/core_constants.h"
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

// Short tests share a frame until this time is used up.
static constexpr uint64_t FRAME_BUDGET_USEC = 50000;
// The debugger of a C# IDE stops the whole process unseen. With a debugger, a longer frame counts only this much as waiting.
static constexpr uint64_t MAX_DEBUG_FRAME_USEC = 100000;

// The editor reads all the time. If it does not for this long, the run goes on without it.
static constexpr uint64_t MAX_SEND_WAIT_USEC = 5000000;

// Time at breakpoints so far. Known limit: a break on another thread lasts several frames, but only the last one is left out.
static uint64_t _get_break_usec() {
	return EngineDebugger::is_active() ? EngineDebugger::get_script_debugger()->get_break_usec() : 0;
}

static const char *TEXT_SCRIPT_HAS_ERRORS = "The script has errors, its tests cannot run.";

////////////////////////////////////////////////////////////////////////////////
// Find

struct ScriptErrorFinder {
	String path;
	int32_t line = 0;
};

static void _find_script_error(void *p_finder, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	ScriptErrorFinder *finder = static_cast<ScriptErrorFinder *>(p_finder);
	if (p_type == ERR_HANDLER_SCRIPT && finder->line == 0 && String::utf8(p_file) == finder->path) {
		finder->line = p_line;
	}
}

static void _find_scripts(const String &p_folder, const HashSet<String> &p_extensions, Vector<String> &r_paths) {
	if (FileAccess::exists(p_folder.path_join(".gdignore"))) {
		return;
	}
	for (const String &entry : ResourceLoader::list_directory(p_folder)) {
		if (entry.begins_with(".")) {
			continue; // Hidden, as in the FileSystem dock.
		}
		if (entry.ends_with("/")) {
			_find_scripts(p_folder.path_join(entry.trim_suffix("/")), p_extensions, r_paths);
		} else if (p_extensions.has(entry.get_extension())) {
			const String path = p_folder.path_join(entry);
			// The list also takes a name from a file beside it, such as the `.uid` a deleted script left.
			// An exported script may have only its `.remap` or `.gdc` file.
			if (FileAccess::exists(path) || FileAccess::exists(path + ".remap") || (entry.get_extension() == "gd" && FileAccess::exists(path.get_basename() + ".gdc"))) {
				r_paths.push_back(path);
			}
		}
	}
}

Vector<TestRunner::FoundTest> TestRunner::find_tests(const String &p_folder) {
	HashSet<String> extensions;
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		extensions.insert(ScriptServer::get_language(i)->get_extension());
	}

	Vector<String> paths;
	_find_scripts(p_folder, extensions, paths);
	paths.sort();

	Vector<FoundTest> found;
	for (const String &path : paths) {
		// Only GDScript can be searched for the mark. An exported C# file is empty, and the file of an exported GDScript is binary.
		const bool is_gdscript = path.get_extension() == "gd";
		if (is_gdscript && FileAccess::exists(path) && !FileAccess::get_file_as_string(path).contains("@test")) {
			continue;
		}

		ScriptErrorFinder finder;
		finder.path = path;
		ErrorHandlerList handler;
		handler.errfunc = _find_script_error;
		handler.userdata = &finder;
		add_error_handler(&handler);
		const Ref<Script> script = ResourceLoader::load(path, "Script");
		remove_error_handler(&handler);

		if (script.is_valid() && script->is_script_valid()) {
			Vector<TestInfo> script_tests;
			script->get_test_list(&script_tests);
			for (const TestInfo &info : script_tests) {
				found.push_back({ info, script });
			}
		} else if (is_gdscript) {
			// A C# file without a class of the last build is not in the list.
			FoundTest broken;
			broken.info.path = path;
			broken.info.name = TEXT_SCRIPT_HAS_ERRORS;
			broken.info.line = finder.line;
			found.push_back(broken);
		}
	}
	return found;
}

bool TestRunner::matches_filters(const TestInfo &p_test, const Vector<String> &p_filters) {
	if (p_filters.is_empty()) {
		return true;
	}
	const bool is_broken = p_test.function == StringName();
	const String place = p_test.path + "::" + String(p_test.function);
	for (const String &filter : p_filters) {
		if (is_broken) {
			// Its functions are unknown, so only the path can be compared.
			if (p_test.path.containsn(filter.get_slice("::", 0))) {
				return true;
			}
		} else if (p_test.name.containsn(filter) || place.containsn(filter)) {
			return true;
		}
	}
	return false;
}

bool TestRunner::matches_places(const TestInfo &p_test, const Vector<String> &p_places) {
	const String script = p_test.path + "::";
	if (p_places.has(script + String(p_test.function)) || p_places.has(script)) {
		return true;
	}
	if (p_test.function == StringName()) {
		// The script has errors, so its chosen tests are unknown.
		for (const String &place : p_places) {
			if (place.begins_with(script)) {
				return true;
			}
		}
	}
	return false;
}

////////////////////////////////////////////////////////////////////////////////
// Run

String TestRunner::get_time_text(uint64_t p_usec) {
	if (p_usec < 999500) {
		return vformat("%d ms", (p_usec + 500) / 1000);
	}
	return vformat("%.2f s", p_usec / 1000000.0);
}

String TestRunner::get_timeout_text(double p_seconds) {
	return vformat("Waited longer than %s seconds.", String::num(p_seconds).trim_suffix(".0"));
}

static String _get_error_name(int64_t p_error) {
	HashMap<StringName, int64_t> errors;
	CoreConstants::get_enum_values("Error", &errors);
	for (const KeyValue<StringName, int64_t> &E : errors) {
		if (E.value == p_error) {
			return E.key;
		}
	}
	return itos(p_error);
}

void TestRunner::_error_handler(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	// Nothing in here may print, that would never end.
	TestMessage message;
	message.text = String::utf8(p_message != nullptr && *p_message != 0 ? p_message : p_error);
	message.fails_test = p_type == ERR_HANDLER_SCRIPT;
	if (message.fails_test) {
		message.path = String::utf8(p_file);
		message.line = p_line;
	} else {
		// The file is one of the engine. Show the line of the script that led there.
		for (int i = 0; i < ScriptServer::get_language_count(); i++) {
			const Vector<ScriptLanguage::StackInfo> stack = ScriptServer::get_language(i)->debug_get_current_stack_info();
			if (!stack.is_empty()) {
				message.path = stack[0].file;
				message.line = stack[0].line;
				break;
			}
		}
	}

	TestRunner *self = static_cast<TestRunner *>(p_self);
	MutexLock lock(self->mutex);
	if (self->is_test_running) {
		self->messages.push_back(message);
	}
}

void TestRunner::_start_run() {
	is_started = true;
	// Zero means no limit, and a negative number counts as zero.
	time_limit = MAX(0.0, (double)GLOBAL_GET("debug/tests/timeout"));

	Vector<String> places;
	if (!list_path.is_empty()) {
		Error error;
		places = FileAccess::get_file_as_string(list_path, &error).split("\n", false);
		if (error != OK || places.is_empty()) {
			// Not all tests instead: nobody asked for these.
			is_done = true;
			_err_print_error_asap(vformat("Cannot read the list of tests \"%s\".", list_path));
			get_tree()->quit(exit_code);
			return;
		}
	}

	for (const FoundTest &test : find_tests(folder)) {
		if (matches_filters(test.info, filters) && (places.is_empty() || matches_places(test.info, places))) {
			tests.push_back(test);
		}
	}

	if (tests.is_empty()) {
		is_done = true;
		if (!places.is_empty()) {
			_err_print_error_asap("None of the chosen tests is in this project.");
		} else if (filters.is_empty()) {
			_err_print_error_asap("No tests in this project.");
		} else {
			_err_print_error_asap(vformat("No test matches \"%s\".", String("\", \"").join(filters)));
		}
		get_tree()->quit(exit_code);
		return;
	}

	error_handler.errfunc = _error_handler;
	error_handler.userdata = this;
	add_error_handler(&error_handler);
}

void TestRunner::_process_frame() {
	if (is_done) {
		return;
	}
	const uint64_t frame_usec = OS::get_singleton()->get_ticks_usec();

	if (!is_started) {
		_start_run();
		if (is_done) {
			return;
		}
	} else if (is_test_running) {
		uint64_t passed_usec = frame_usec - last_frame_usec;
		const uint64_t break_usec = _get_break_usec();
		passed_usec -= MIN(passed_usec, break_usec - last_break_usec);
		last_break_usec = break_usec;
		if (EngineDebugger::is_active()) {
			passed_usec = MIN(passed_usec, MAX_DEBUG_FRAME_USEC);
		}
		waited_usec += passed_usec;
		last_frame_usec = frame_usec;

		if (!_has_finished()) {
			if (time_limit == 0.0 || waited_usec <= time_limit * 1000000.0) {
				return;
			}
			_fail_test(get_timeout_text(time_limit));
		}
		_finish_test();
	}

	const uint64_t begin_usec = OS::get_singleton()->get_ticks_usec();
	while (current + 1 < tests.size()) {
		if (OS::get_singleton()->get_ticks_usec() - begin_usec > FRAME_BUDGET_USEC) {
			return;
		}
		_start_test(current + 1);
		if (!_has_finished()) {
			return;
		}
		_finish_test();
	}
	_finish_run();
}

void TestRunner::_finish_run() {
	is_done = true;
	set_process_internal(false);
	remove_error_handler(&error_handler);

	const int not_run_count = tests.size() - passed_count - failed_count;
	PackedStringArray parts;
	if (failed_count > 0) {
		parts.push_back(vformat("%d failed", failed_count));
	}
	if (passed_count > 0) {
		parts.push_back(vformat("%d passed", passed_count));
	}
	if (not_run_count > 0) {
		parts.push_back(vformat("%d not run", not_run_count));
	}
	print_line("");
	print_line(vformat("%s in %s", String(", ").join(parts), get_time_text(total_usec)));

	exit_code = passed_count == tests.size() ? EXIT_SUCCESS : EXIT_FAILURE;
	get_tree()->quit(exit_code);
}

void TestRunner::_start_test(int p_index) {
	const FoundTest &test = tests[p_index];
	current = p_index;
	_send_message("tests:started", Array{ test.info.path, test.info.function }); // May wait, so before the time of the test.
	waited_usec = 0;
	started_usec = OS::get_singleton()->get_ticks_usec();
	{
		MutexLock lock(mutex);
		is_test_running = true;
		is_test_finished = false;
		finished_usec = 0;
		value = Variant();
		messages.clear();
	}

	if (test.script.is_null()) {
		_fail_test(test.info.name);
		return;
	}
	if (!test.info.is_static && !_create_object(test.script)) {
		return;
	}

	// The callable may be called before this returns.
	waiting_state = test.script->call_test(ObjectDB::get_instance(object_id), test.info.function, callable_mp(this, &TestRunner::_on_test_finished).bind(p_index));
	last_frame_usec = OS::get_singleton()->get_ticks_usec();
	last_break_usec = _get_break_usec();
}

// Null if the test fails, because there is no object.
Object *TestRunner::_create_object(const Ref<Script> &p_script) {
	const StringName native_class = p_script->get_instance_base_type();
	Object *object = nullptr;
	if (!p_script->is_abstract() && ClassDB::can_instantiate(native_class)) {
		object = ClassDB::instantiate(native_class);
	}
	if (object == nullptr) {
		_fail_test("Cannot create an object of this script: its class cannot be instantiated. Make the test static.");
		return nullptr;
	}

	object_id = object->get_instance_id();
	object_ref = Ref<RefCounted>(Object::cast_to<RefCounted>(object));
	object->set_script(p_script);
	if (object->get_script_instance() == nullptr) {
		_fail_test("Cannot create an object of this script: _init() needs values. Make the test static.");
		return nullptr;
	}

	Node *node = Object::cast_to<Node>(object);
	if (node != nullptr) {
		get_tree()->get_root()->add_child(node);
	}
	return object;
}

void TestRunner::_free_object() {
	// A test may have freed its object itself.
	Object *object = ObjectDB::get_instance(object_id);
	if (object != nullptr && object_ref.is_null()) {
		Node *node = Object::cast_to<Node>(object);
		if (node != nullptr && is_done) {
			node->queue_free(); // The run ended early, the tree is busy.
		} else {
			memdelete(object);
		}
	}
	object_ref.unref();
	object_id = ObjectID();
	waiting_state.unref();
}

bool TestRunner::_has_finished() {
	MutexLock lock(mutex);
	return is_test_finished;
}

void TestRunner::_on_test_finished(const Variant &p_value, int p_index) {
	// Only store it: the function of the test may still be on the stack, so its object has to stay.
	MutexLock lock(mutex);
	if (!is_test_running || is_test_finished || p_index != current) {
		return; // Too late, the time limit was reached.
	}
	is_test_finished = true;
	finished_usec = OS::get_singleton()->get_ticks_usec();
	value = p_value;
}

void TestRunner::_fail_test(const String &p_text) {
	const TestInfo &info = tests[current].info;
	MutexLock lock(mutex);
	messages.insert(0, { p_text, info.get_file(), info.line, true });
	is_test_finished = true;
	finished_usec = OS::get_singleton()->get_ticks_usec();
}

void TestRunner::_finish_test() {
	const TestInfo &info = tests[current].info;
	_free_object(); // A script error in here still belongs to the test.

	TestResult result;
	result.path = info.path;
	result.function = info.function;
	Variant returned;
	{
		MutexLock lock(mutex);
		is_test_running = false;
		result.duration_usec = finished_usec - started_usec;
		result.messages = messages;
		returned = value;
	}

	bool failed = false;
	for (TestMessage &message : result.messages) {
		failed = failed || message.fails_test;
		if (!message.path.is_empty() && !message.path.contains("://")) {
			// C# knows the path on the disk.
			message.path = ProjectSettings::get_singleton()->localize_path(message.path.simplify_path());
		}
	}
	const bool is_error = returned.get_type() == Variant::INT;
	const bool passed = is_error ? (int64_t)returned == OK : returned.get_type() == Variant::BOOL && (bool)returned;
	if (!failed && !passed) {
		failed = true;
		const String text = is_error ? _get_error_name(returned) : returned.stringify();
		result.messages.push_back({ vformat("Returned %s.", text), info.get_file(), info.line, true });
	}

	result.state = failed ? TestResult::STATE_FAILED : TestResult::STATE_PASSED;
	if (failed) {
		failed_count++;
	} else {
		passed_count++;
	}
	total_usec += result.duration_usec;
	_print_result(result);
	results.push_back(result);

	_send_message("tests:finished", Array{ result_to_dictionary(result) });
}

void TestRunner::_send_message(const String &p_message, const Array &p_data) {
	if (!EngineDebugger::is_active()) {
		return;
	}
	// A full queue drops the message, and the editor would show a wrong result. So wait until there is room.
	EngineDebugger *debugger = EngineDebugger::get_singleton();
	const uint64_t begin_usec = OS::get_singleton()->get_ticks_usec();
	bool can_send = debugger->can_send_message();
	while (!can_send && !is_editor_stuck) {
		if (OS::get_singleton()->get_ticks_usec() - begin_usec > MAX_SEND_WAIT_USEC) {
			is_editor_stuck = true;
			WARN_PRINT("The editor does not read the results of the tests, some will be missing there.");
			break;
		}
		OS::get_singleton()->delay_usec(1000);
		can_send = debugger->can_send_message();
	}
	if (can_send) {
		is_editor_stuck = false;
	}
	debugger->send_message(p_message, p_data);
}

void TestRunner::_print_result(const TestResult &p_result) const {
	const TestInfo &info = tests[current].info;
	if (results.is_empty() || results[results.size() - 1].path != p_result.path) {
		print_line(p_result.path);
	}

	const String indent = "        ";
	const bool passed = p_result.state == TestResult::STATE_PASSED;
	const String mark = passed ? "[color=green]PASS[/color]" : "[color=red]FAIL[/color]";
	const bool is_broken = info.function == StringName();
	if (is_broken) {
		// Its only message is the name already.
		print_line_rich(vformat("  %s  %s", mark, info.name));
	} else {
		print_line_rich(vformat("  %s  %s (%s)", mark, info.name, get_time_text(p_result.duration_usec)));
	}

	for (const TestMessage &message : p_result.messages) {
		if (!is_broken) {
			print_line(indent + message.text.replace("\n", "\n" + indent));
		}
		if (!message.path.is_empty()) {
			print_line(vformat("%sat: %s:%d", indent, message.path, message.line));
		}
	}
}

Dictionary TestRunner::result_to_dictionary(const TestResult &p_result) {
	Array message_list;
	for (const TestMessage &message : p_result.messages) {
		Dictionary entry;
		entry["text"] = message.text;
		entry["path"] = message.path;
		entry["line"] = message.line;
		entry["fails_test"] = message.fails_test;
		message_list.push_back(entry);
	}

	Dictionary dictionary;
	dictionary["path"] = p_result.path;
	dictionary["function"] = p_result.function;
	dictionary["state"] = p_result.state;
	dictionary["duration_usec"] = p_result.duration_usec;
	dictionary["messages"] = message_list;
	return dictionary;
}

void TestRunner::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			// Runs after the signal `process_frame`, so a test that waited for this frame is already done.
			_process_frame();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (is_done) {
				get_tree()->quit(exit_code); // A deferred `quit()` of the game may have changed it.
				break;
			}
			// Somebody called `quit()`.
			is_done = true;
			if (!is_started) {
				get_tree()->quit(exit_code);
				break;
			}
			if (is_test_running) {
				if (!_has_finished()) {
					_fail_test("The run ended during this test.");
				}
				_finish_test();
			}
			_finish_run();
		} break;
	}
}

TestRunner::TestRunner(const Vector<String> &p_filters, const String &p_folder, const String &p_list_path) {
	filters = p_filters;
	folder = p_folder;
	list_path = p_list_path;
	set_name("TestRunner");
	set_process_mode(PROCESS_MODE_ALWAYS); // A test may pause the tree.
	set_process_internal(true);
}

#endif // DEBUG_ENABLED
