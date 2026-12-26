/**************************************************************************/
/*  test_test_runner.cpp                                                  */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_test_runner)

#include "modules/modules_enabled.gen.h" // For gdscript.

// A release template has no tests, and in its scripts `assert` and `breakpoint` do nothing.
#if defined(MODULE_GDSCRIPT_ENABLED) && defined(DEBUG_ENABLED)

#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "scene/debugger/test_runner.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_utils.h"

#include "modules/gdscript/gdscript.h"

namespace TestTestRunner {

// Writes scripts into a folder of their own, runs their tests and keeps what the run printed.
class TestProject {
	static inline int project_count = 0; // Loaded scripts stay in the cache by path, so no path is used twice.

	TestRunner *runner = nullptr;
	PrintHandlerList print_handler;
	ErrorHandlerList error_handler;
	double previous_limit = 0.0;

	static void _print(void *p_self, const String &p_text, bool p_error, bool p_rich) {
		static_cast<TestProject *>(p_self)->output.push_back(p_text);
	}

	static void _print_error(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<TestProject *>(p_self)->errors.push_back(String::utf8(p_error));
	}

public:
	String folder;
	Vector<String> output;
	Vector<String> errors;

	void write(const String &p_file, const String &p_source) {
		const String path = folder.path_join(p_file);
		REQUIRE(DirAccess::make_dir_recursive_absolute(path.get_base_dir()) == OK);
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_source);
	}

	void set_time_limit(double p_seconds) {
		ProjectSettings::get_singleton()->set_setting("debug/tests/timeout", p_seconds);
	}

	void start(const Vector<String> &p_filters = Vector<String>(), const String &p_list_path = String()) {
		runner = memnew(TestRunner(p_filters, folder, p_list_path));
		SceneTree::get_singleton()->get_root()->add_child(runner);
	}

	void process_frame() {
		// Only the handlers get the text, the console stays clean.
		OS::get_singleton()->set_stdout_enabled(false);
		OS::get_singleton()->set_stderr_enabled(false);
		SceneTree::get_singleton()->process(0.001);
		OS::get_singleton()->set_stdout_enabled(true);
		OS::get_singleton()->set_stderr_enabled(true);
	}

	void end_early() {
		OS::get_singleton()->set_stdout_enabled(false);
		SceneTree::get_singleton()->get_root()->remove_child(runner);
		OS::get_singleton()->set_stdout_enabled(true);
	}

	void run(const Vector<String> &p_filters = Vector<String>(), const String &p_list_path = String()) {
		start(p_filters, p_list_path);
		const uint64_t begin = OS::get_singleton()->get_ticks_msec();
		while (!runner->has_finished_run() && OS::get_singleton()->get_ticks_msec() - begin < 5000) {
			process_frame();
			OS::get_singleton()->delay_usec(1000);
		}
		REQUIRE(runner->has_finished_run());
	}

	const Vector<TestResult> &get_results() const { return runner->get_results(); }

	// The only message of a test.
	String get_message(int p_test) const {
		const Vector<TestMessage> &messages = get_results()[p_test].messages;
		return messages.size() == 1 ? messages[0].text : vformat("%d messages", messages.size());
	}

	bool has_passed(int p_test) const { return get_results()[p_test].state == TestResult::STATE_PASSED; }
	int get_exit_code() const { return OS::get_singleton()->get_exit_code(); }

	TestProject() {
		GDScriptLanguage::get_singleton()->init();
		previous_limit = GLOBAL_GET("debug/tests/timeout");
		folder = TestUtils::get_temp_path(vformat("test_runner_%d", project_count++));
		REQUIRE(DirAccess::make_dir_recursive_absolute(folder) == OK);

		print_handler.printfunc = _print;
		print_handler.userdata = this;
		add_print_handler(&print_handler);
		error_handler.errfunc = _print_error;
		error_handler.userdata = this;
		add_error_handler(&error_handler);
	}

	~TestProject() {
		remove_error_handler(&error_handler);
		remove_print_handler(&print_handler);
		if (runner != nullptr) {
			memdelete(runner);
		}
		set_time_limit(previous_limit);
		OS::get_singleton()->set_exit_code(EXIT_SUCCESS); // Else the whole run of the engine tests fails.

		Ref<DirAccess> dir = DirAccess::open(folder);
		if (dir.is_valid()) {
			dir->erase_contents_recursive();
		}
		DirAccess::remove_absolute(folder);
	}
};

// Keeps the messages instead of sending them to an editor.
class TestDebugger : public EngineDebugger {
public:
	Vector<String> names;
	Vector<Array> data;
	uint32_t break_usec = 0;
	bool is_error_break = false;
	int full_checks = 0; // So often the queue is still full, after every message.
	int full_checks_left = 0;
	int dropped_count = 0;

	virtual bool can_send_message() override {
		return full_checks_left == 0 || --full_checks_left == 0;
	}
	virtual void send_message(const String &p_message, const Array &p_data) override {
		if (full_checks_left > 0) {
			dropped_count += p_message.begins_with("tests:");
			return;
		}
		names.push_back(p_message);
		data.push_back(p_data);
		full_checks_left = full_checks;
	}
	virtual void send_error(const String &p_func, const String &p_file, int p_line, const String &p_err, const String &p_descr, bool p_editor_notify, ErrorHandlerType p_type) override {}
	virtual void debug(bool p_can_continue, bool p_is_error_breakpoint) override {
		is_error_break = p_is_error_breakpoint;
		OS::get_singleton()->delay_usec(break_usec);
	}

	TestDebugger() {
		singleton = this;
		script_debugger = memnew(ScriptDebugger);
	}
};

TEST_CASE("[SceneTree][TestRunner] A list of places runs exactly these tests (REQ-13)") {
	TestProject project;
	const String source = R"(extends RefCounted

@test
func _test_armor() -> bool:
	return true

@test
func _test_armor_big() -> bool:
	return true
)";
	project.write("a.gd", source);
	project.write("b.gd", source);
	project.write("broken.gd", "extends RefCounted\n\n@test\nfunc _x() -> bool:\n\treturn unknown_name\n");
	const String a = project.folder.path_join("a.gd");
	const String b = project.folder.path_join("b.gd");
	const String list_path = project.folder.path_join("list.txt");

	SUBCASE("One test, although its name is a part of another one") {
		project.write("list.txt", a + "::_test_armor");
		project.run(Vector<String>(), list_path);
		REQUIRE(project.get_results().size() == 1);
		CHECK(project.get_results()[0].path == a);
		CHECK(project.get_results()[0].function == StringName("_test_armor"));
		CHECK(project.get_exit_code() == EXIT_SUCCESS);
	}
	SUBCASE("A whole script and one test") {
		project.write("list.txt", a + "::_test_armor_big\n" + b + "::");
		project.run(Vector<String>(), list_path);
		REQUIRE(project.get_results().size() == 3);
		CHECK(project.get_results()[0].path == a);
		CHECK(project.get_results()[0].function == StringName("_test_armor_big"));
		CHECK(project.get_results()[1].path == b);
		CHECK(project.get_results()[2].path == b);
	}
	SUBCASE("A chosen test whose script has errors now fails") {
		project.write("list.txt", project.folder.path_join("broken.gd") + "::_x");
		project.run(Vector<String>(), list_path);
		REQUIRE(project.get_results().size() == 1);
		CHECK_FALSE(project.has_passed(0));
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
	SUBCASE("More tests than a command line can name") {
		Vector<String> places;
		for (int i = 0; i < 1000; i++) {
			places.push_back(a + vformat("::_a_test_that_does_not_exist_%d", i));
		}
		places.push_back(b + "::_test_armor");
		project.write("list.txt", String("\n").join(places));
		project.run(Vector<String>(), list_path);
		REQUIRE(project.get_results().size() == 1);
		CHECK(project.get_results()[0].path == b);
	}
	SUBCASE("A missing list does not start all tests") {
		project.run(Vector<String>(), list_path);
		CHECK(project.get_results().is_empty());
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
	SUBCASE("No chosen test is left") {
		project.write("list.txt", a + "::_gone");
		project.run(Vector<String>(), list_path);
		CHECK(project.get_results().is_empty());
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
}

TEST_CASE("[SceneTree][TestRunner] The returned value decides (REQ-3)") {
	TestProject project;
	project.write("values.gd", R"(extends RefCounted

@test
func _true() -> bool:
	return true

@test
func _ok() -> Error:
	return OK

@test
func _false() -> bool:
	return false

@test
func _error() -> Error:
	return ERR_FILE_NOT_FOUND
)");
	project.run();

	REQUIRE(project.get_results().size() == 4);
	CHECK(project.has_passed(0));
	CHECK(project.get_results()[0].messages.is_empty());
	CHECK(project.has_passed(1));
	CHECK(project.get_results()[1].messages.is_empty());

	CHECK_FALSE(project.has_passed(2));
	CHECK(project.get_message(2) == "Returned false.");
	CHECK(project.get_results()[2].messages[0].path == project.folder.path_join("values.gd"));
	CHECK(project.get_results()[2].messages[0].line == 12);
	CHECK(project.get_results()[2].messages[0].fails_test);

	CHECK_FALSE(project.has_passed(3));
	CHECK(project.get_message(3) == "Returned ERR_FILE_NOT_FOUND.");
}

TEST_CASE("[SceneTree][TestRunner] A script error fails a test, push_error() does not (REQ-4)") {
	TestProject project;
	project.write("messages.gd", R"(extends RefCounted

func _broken() -> void:
	var nothing = null
	nothing.call_me()

@test
func _assert() -> bool:
	assert(1 == 2, "One is not two.")
	return true

@test
func _error_in_called_function() -> Error:
	_broken()
	return OK

@test
func _push_error() -> bool:
	push_error("Slot 99 does not exist.")
	return true

@test
func _push_warning() -> bool:
	push_warning("Slot 98 is old.")
	return true
)");
	project.run();

	const String path = project.folder.path_join("messages.gd");
	REQUIRE(project.get_results().size() == 4);

	CHECK_FALSE(project.has_passed(0));
	CHECK(project.get_message(0) == "Assertion failed: One is not two.");
	CHECK(project.get_results()[0].messages[0].path == path);
	CHECK(project.get_results()[0].messages[0].line == 9);
	CHECK(project.get_results()[0].messages[0].fails_test);

	CHECK_FALSE_MESSAGE(project.has_passed(1), "An error wins over the value OK.");
	REQUIRE(project.get_results()[1].messages.size() == 1);
	CHECK(project.get_results()[1].messages[0].path == path);
	CHECK(project.get_results()[1].messages[0].line == 5);

	CHECK(project.has_passed(2));
	CHECK(project.get_message(2) == "Slot 99 does not exist.");
	CHECK(project.get_results()[2].messages[0].path == path);
	CHECK(project.get_results()[2].messages[0].line == 19);
	CHECK_FALSE(project.get_results()[2].messages[0].fails_test);

	CHECK(project.has_passed(3));
	CHECK(project.get_message(3) == "Slot 98 is old.");
}

TEST_CASE("[SceneTree][TestRunner] A test waits for frames, signals and timers (REQ-5)") {
	TestProject project;
	project.write("waiting.gd", R"(extends Node

signal opened

var has_shield := true

func _break_shield() -> void:
	has_shield = false
	for i in 5:
		await get_tree().process_frame
	has_shield = true

@test("Shield is back after 5 frames")
func _frames() -> bool:
	await _break_shield()
	return has_shield

@test
func _signal() -> bool:
	opened.emit.call_deferred()
	await opened
	return true

@test
func _timer() -> bool:
	await get_tree().create_timer(0.005).timeout
	return true

@test
func _false_after_waiting() -> bool:
	await get_tree().process_frame
	await get_tree().process_frame
	return false

@test
func _error_after_waiting() -> bool:
	await get_tree().process_frame
	assert(false, "Too late.")
	return true
)");
	project.run();

	REQUIRE(project.get_results().size() == 5);
	CHECK(project.has_passed(0));
	CHECK(project.has_passed(1));
	CHECK(project.has_passed(2));
	CHECK_FALSE(project.has_passed(3));
	CHECK(project.get_message(3) == "Returned false.");
	CHECK_FALSE(project.has_passed(4));
	CHECK(project.get_message(4) == "Assertion failed: Too late.");
}

TEST_CASE("[SceneTree][TestRunner] The time limit ends a waiting test (REQ-6)") {
	TestProject project;

	SUBCASE("The default is 10 seconds") {
		CHECK((double)GLOBAL_GET("debug/tests/timeout") == 10.0);
	}

	SUBCASE("The text shows decimals only if there are some") {
		CHECK(TestRunner::get_timeout_text(10.0) == "Waited longer than 10 seconds.");
		CHECK(TestRunner::get_timeout_text(100.0) == "Waited longer than 100 seconds.");
		CHECK(TestRunner::get_timeout_text(1.5) == "Waited longer than 1.5 seconds.");
		CHECK(TestRunner::get_timeout_text(10.05) == "Waited longer than 10.05 seconds.");
	}

	SUBCASE("The test fails and the next one starts") {
		project.set_time_limit(0.05);
		project.write("slow.gd", R"(extends Node

signal never

@test
func _never() -> bool:
	await never
	return true

@test
func _every_frame() -> bool:
	while true:
		await get_tree().process_frame
	return true

@test
func _next() -> bool:
	await get_tree().process_frame
	return true
)");
		project.run();

		REQUIRE(project.get_results().size() == 3);
		CHECK_FALSE(project.has_passed(0));
		CHECK(project.get_message(0) == "Waited longer than 0.05 seconds.");
		CHECK(project.get_results()[0].messages[0].fails_test);
		CHECK(project.get_results()[0].duration_usec >= 50000);
		CHECK_FALSE(project.has_passed(1));
		CHECK(project.get_message(1) == "Waited longer than 0.05 seconds.");
		CHECK(project.has_passed(2));
		CHECK_MESSAGE(project.get_results()[2].messages.is_empty(), "The stopped tests do not disturb the next one.");
	}

	SUBCASE("A test that comes back after its limit changes nothing") {
		project.set_time_limit(0.05);
		project.write("late.gd", R"(extends RefCounted

@test
static func _late() -> bool:
	var tree := Engine.get_main_loop()
	tree.add_user_signal("late")
	await Signal(tree, "late")
	return true

@test
static func _next() -> bool:
	var tree := Engine.get_main_loop()
	tree.emit_signal("late")
	return false
)");
		project.run();

		REQUIRE(project.get_results().size() == 2);
		CHECK_FALSE(project.has_passed(0));
		CHECK(project.get_message(0) == "Waited longer than 0.05 seconds.");
		CHECK_FALSE(project.has_passed(1));
		CHECK(project.get_message(1) == "Returned false.");
	}

	SUBCASE("Time at a breakpoint does not count") {
		TestDebugger debugger;
		debugger.break_usec = 150000;
		project.set_time_limit(0.1);
		project.write("stopped.gd", R"(extends Node

@test
func _stopped() -> bool:
	for i in 2:
		await get_tree().process_frame
		breakpoint
	await get_tree().process_frame
	return true
)");
		project.run();

		REQUIRE(project.get_results().size() == 1);
		CHECK(EngineDebugger::get_script_debugger()->get_break_usec() >= 300000);
		CHECK(project.has_passed(0));
	}

	SUBCASE("A negative number means no limit") {
		project.set_time_limit(-1.0);
		project.write("patient.gd", R"(extends Node

@test
func _wait() -> bool:
	for i in 10:
		await get_tree().process_frame
	return true
)");
		project.run();

		REQUIRE(project.get_results().size() == 1);
		CHECK(project.has_passed(0));
	}
}

TEST_CASE("[SceneTree][TestRunner] Every test gets a new object (REQ-7)") {
	TestProject project;
	// The IDs are kept in the tree: a static variable would keep its script in memory until the end of the engine.
	const String source = R"(extends %s

var count := 0

static func _get_ids() -> Array:
	return Engine.get_main_loop().get_meta("ids")

@test
func _first() -> bool:
	Engine.get_main_loop().set_meta("ids", [get_instance_id()])
	count += 1
	return count == 1

@test
func _second() -> bool:
	var ids := _get_ids()
	ids.push_back(get_instance_id())
	count += 1
	return count == 1 and not is_instance_id_valid(ids[0])

@test
static func _third() -> bool:
	var ids := _get_ids()
	return not is_instance_id_valid(ids[0]) and not is_instance_id_valid(ids[1])
)";
	project.write("a_node.gd", source.replace("%s", "Node"));
	project.write("b_object.gd", source.replace("%s", "Object"));
	project.write("c_ref_counted.gd", source.replace("%s", "RefCounted"));
	project.write("d_tree.gd", R"(extends Node

var was_ready := false

func _ready() -> void:
	was_ready = true

@test
func _is_ready() -> bool:
	return was_ready and is_inside_tree()

@test
func _frees_itself() -> bool:
	queue_free()
	return true
)");
	const int child_count = SceneTree::get_singleton()->get_root()->get_child_count();
	project.run();
	SceneTree::get_singleton()->remove_meta("ids");

	REQUIRE(project.get_results().size() == 11);
	for (const TestResult &result : project.get_results()) {
		CHECK_MESSAGE(result.state == TestResult::STATE_PASSED, vformat("%s::%s", result.path, result.function));
	}
	CHECK_MESSAGE(SceneTree::get_singleton()->get_root()->get_child_count() == child_count + 1, "Only the runner is left.");
}

TEST_CASE("[SceneTree][TestRunner] Nothing is left out silently (REQ-10)") {
	TestProject project;

	SUBCASE("A script with errors counts as failed") {
		project.write("chest.gd", "extends RefCounted\n\n@test\nfunc _open() -> bool:\n\treturn unknown_name\n");
		project.write("no_tests.gd", "extends RefCounted\n\nfunc _open() -> bool:\n\treturn unknown_name\n");
		project.write("door.gd", "extends RefCounted\n\n@test\nfunc _open() -> bool:\n\treturn true\n");
		project.run();

		REQUIRE(project.get_results().size() == 2);
		CHECK(project.get_results()[0].path == project.folder.path_join("chest.gd"));
		CHECK_FALSE(project.has_passed(0));
		CHECK(project.get_message(0) == "The script has errors, its tests cannot run.");
		CHECK(project.get_results()[0].messages[0].line == 5);
		CHECK(project.has_passed(1));
		CHECK(project.get_exit_code() == EXIT_FAILURE);

		REQUIRE(project.output.size() >= 3);
		CHECK(project.output[0] == project.folder.path_join("chest.gd"));
		CHECK(project.output[1] == "  [color=red]FAIL[/color]  The script has errors, its tests cannot run.");
		CHECK(project.output[2] == vformat("        at: %s:5", project.folder.path_join("chest.gd")));
	}

	SUBCASE("A test without an object fails, a static one runs") {
		project.write("key.gd", R"(extends RefCounted

func _init(_name: String) -> void:
	pass

@test
func _object() -> bool:
	return true

@test
static func _static() -> bool:
	return true
)");
		project.write("lock.gd", "@abstract\nextends RefCounted\n\n@test\nfunc _object() -> bool:\n\treturn true\n");
		project.run();

		REQUIRE(project.get_results().size() == 3);
		CHECK_FALSE(project.has_passed(0));
		REQUIRE_FALSE(project.get_results()[0].messages.is_empty());
		CHECK(project.get_results()[0].messages[0].text == "Cannot create an object of this script: _init() needs values. Make the test static.");
		CHECK(project.get_results()[0].messages[0].line == 7);
		CHECK(project.has_passed(1));
		CHECK_FALSE(project.has_passed(2));
		CHECK(project.get_message(2).begins_with("Cannot create an object of this script"));
	}

	SUBCASE("The run ends during a test") {
		project.write("maze.gd", R"(extends Node

signal never

@test
func _exit() -> bool:
	return true

@test
func _loop() -> bool:
	await never
	return true

@test
func _size() -> bool:
	return true
)");
		project.start();
		for (int i = 0; i < 100 && project.get_results().is_empty(); i++) {
			project.process_frame();
		}
		project.process_frame(); // Starts the second test, if it did not fit into the frame of the first one.
		project.end_early();

		REQUIRE(project.get_results().size() == 2);
		CHECK(project.has_passed(0));
		CHECK_FALSE(project.has_passed(1));
		CHECK(project.get_message(1) == "The run ended during this test.");
		CHECK(project.output[project.output.size() - 1].begins_with("1 failed, 1 passed, 1 not run in "));
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
}

TEST_CASE("[SceneTree][TestRunner] A deleted script is not listed (REQ-12)") {
	TestProject project;
	const String source = "extends RefCounted\n\n@test\nfunc _open() -> bool:\n\treturn true\n";
	project.write("door.gd", source);
	project.write("hang.gd", source);
	const String hang = project.folder.path_join("hang.gd");
	const Ref<Resource> cached = ResourceLoader::load(hang); // The editor still holds a script it has read.
	REQUIRE(DirAccess::remove_absolute(hang) == OK);
	project.write("hang.gd.uid", "uid://b4x1c7\n");
	project.write("trap.gd.uid", "uid://c8n2d5\n"); // Never read, as in a new process.
	project.run();

	REQUIRE(project.get_results().size() == 1);
	CHECK(project.get_results()[0].path == project.folder.path_join("door.gd"));
	CHECK(project.get_exit_code() == EXIT_SUCCESS);
	CHECK(project.errors.is_empty());
}

TEST_CASE("[SceneTree][TestRunner] The debugger gets every start and every result (REQ-14)") {
	TestDebugger *debugger = memnew(TestDebugger);
	{
		TestProject project;
		project.write("bag.gd", R"(extends RefCounted

@test("The bag is empty")
func _empty() -> bool:
	return true

@test
func _full() -> bool:
	return false
)");
		project.run();

		const String path = project.folder.path_join("bag.gd");
		Vector<String> names;
		Vector<Array> data;
		for (int i = 0; i < debugger->names.size(); i++) {
			if (debugger->names[i].begins_with("tests:")) {
				names.push_back(debugger->names[i]);
				data.push_back(debugger->data[i]);
			}
		}

		REQUIRE(names.size() == 4);
		CHECK(names[0] == "tests:started");
		REQUIRE(data[0].size() == 2);
		CHECK(data[0][0] == Variant(path));
		CHECK(data[0][1] == Variant(StringName("_empty")));

		CHECK(names[1] == "tests:finished");
		REQUIRE(data[1].size() == 1);
		const Dictionary passed = data[1][0];
		CHECK(passed["path"] == Variant(path));
		CHECK(passed["function"] == Variant(StringName("_empty")));
		CHECK((int)passed["state"] == TestResult::STATE_PASSED);
		CHECK(passed.has("duration_usec"));
		const Array passed_messages = passed["messages"];
		CHECK(passed_messages.is_empty());

		CHECK(names[2] == "tests:started");
		CHECK(names[3] == "tests:finished");
		const Dictionary failed = data[3][0];
		CHECK((int)failed["state"] == TestResult::STATE_FAILED);
		const Array messages = failed["messages"];
		REQUIRE(messages.size() == 1);
		const Dictionary message = messages[0];
		CHECK(message["text"] == Variant("Returned false."));
		CHECK(message["path"] == Variant(path));
		CHECK((int)message["line"] == 8);
		CHECK((bool)message["fails_test"]);
	}
	memdelete(debugger);
}

TEST_CASE("[SceneTree][TestRunner] A full queue of the debugger loses no result (REQ-14)") {
	TestDebugger *debugger = memnew(TestDebugger);
	debugger->full_checks = 3;
	{
		TestProject project;
		project.write("bag.gd", "extends RefCounted\n\n@test\nfunc _a() -> bool:\n\treturn true\n\n@test\nfunc _b() -> bool:\n\treturn true\n");
		project.run();

		CHECK(debugger->dropped_count == 0);
		CHECK(debugger->names.count("tests:started") == 2);
		CHECK(debugger->names.count("tests:finished") == 2);
	}
	memdelete(debugger);
}

TEST_CASE("[TestRunner] Only a test run stops at `breakpoint` when error breaks are ignored (REQ-17)") {
	TestDebugger *debugger = memnew(TestDebugger);
	GDScriptLanguage *language = GDScriptLanguage::get_singleton();

	// As in Godot: a normal game counts the keyword as an error break, so it can be ignored.
	language->debug_break("Breakpoint Statement", true);
	CHECK(debugger->is_error_break);
	language->debug_break("Breakpoint", true);
	CHECK_FALSE(debugger->is_error_break);

	EngineDebugger::get_script_debugger()->set_test_run(true);
	language->debug_break("Breakpoint Statement", true);
	CHECK_FALSE(debugger->is_error_break);
	language->debug_break("Invalid call.", true);
	CHECK(debugger->is_error_break);
	memdelete(debugger);
}

TEST_CASE("[SceneTree][TestRunner] A filter runs a part of the tests (REQ-18)") {
	TestProject project;
	project.write("player.gd", R"(extends RefCounted

@test("Armor halves the damage")
func _test_armor() -> bool:
	return true

@test
func _test_health() -> bool:
	return true
)");
	project.write("tests/inventory_test.gd", "extends RefCounted\n\n@test(\"A full bag\")\nfunc _full_bag() -> bool:\n\treturn true\n");
	project.write(".hidden/secret.gd", "extends RefCounted\n\n@test\nfunc _secret() -> bool:\n\treturn true\n");
	project.write("ignored/.gdignore", "");
	project.write("ignored/old.gd", "extends RefCounted\n\n@test\nfunc _old() -> bool:\n\treturn true\n");

	Vector<String> expected;
	SUBCASE("No filter: all, scripts by path, tests as in the file") {
		project.run();
		expected = { "_test_armor", "_test_health", "_full_bag" };
	}
	SUBCASE("Part of the name, upper and lower case do not matter") {
		project.run({ "ARMOR HALVES" });
		expected = { "_test_armor" };
	}
	SUBCASE("The script") {
		project.run({ "player.gd" });
		expected = { "_test_armor", "_test_health" };
	}
	SUBCASE("Script and function") {
		project.run({ "Player.gd::_test_health" });
		expected = { "_test_health" };
	}
	SUBCASE("One match of several filters is enough") {
		project.run({ "nothing", "full bag", "_test_armor" });
		expected = { "_test_armor", "_full_bag" };
	}

	Vector<String> functions;
	for (const TestResult &result : project.get_results()) {
		functions.push_back(result.function);
	}
	CHECK(functions == expected);
	CHECK(project.get_exit_code() == EXIT_SUCCESS);
}

TEST_CASE("[SceneTree][TestRunner] Console lines (REQ-18)") {
	TestProject project;
	project.write("inventory.gd", R"(extends RefCounted

@test("A full bag takes no more items")
func _full_bag() -> bool:
	assert(21 == 20, "The bag has 21 items, not 20.")
	return true

@test("Save and load keep the order")
func _order() -> bool:
	return true
)");
	project.run();

	const String path = project.folder.path_join("inventory.gd");
	REQUIRE(project.output.size() == 7);
	CHECK(project.output[0] == path);
	CHECK(project.output[1].begins_with("  [color=red]FAIL[/color]  A full bag takes no more items ("));
	CHECK(project.output[1].ends_with(" ms)"));
	CHECK(project.output[2] == "        Assertion failed: The bag has 21 items, not 20.");
	CHECK(project.output[3] == vformat("        at: %s:5", path));
	CHECK(project.output[4].begins_with("  [color=green]PASS[/color]  Save and load keep the order ("));
	CHECK(project.output[5] == "");
	CHECK(project.output[6].begins_with("1 failed, 1 passed in "));
}

TEST_CASE("[SceneTree][TestRunner] The exit code is 0 only if a test ran and all passed (REQ-19)") {
	TestProject project;
	project.write("player.gd", "extends RefCounted\n\n@test\nfunc _good() -> bool:\n\treturn true\n\n@test\nfunc _bad() -> bool:\n\treturn false\n");

	SUBCASE("All passed") {
		project.run({ "_good" });
		CHECK(project.get_exit_code() == EXIT_SUCCESS);
		CHECK(project.output[project.output.size() - 1].begins_with("1 passed in "));
	}
	SUBCASE("One failed") {
		project.run();
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
	SUBCASE("The filter matches nothing") {
		project.run({ "plaier.gd" });
		CHECK(project.get_exit_code() == EXIT_FAILURE);
		CHECK(project.output.is_empty());
		REQUIRE(project.errors.size() == 1);
		CHECK(project.errors[0] == "No test matches \"plaier.gd\".");
	}
	SUBCASE("The project has no tests") {
		project.write("player.gd", "extends RefCounted\n");
		project.run();
		CHECK(project.get_exit_code() == EXIT_FAILURE);
		REQUIRE(project.errors.size() == 1);
		CHECK(project.errors[0] == "No tests in this project.");
	}
	SUBCASE("A quit() that comes later does not hide a failure") {
		project.run({ "_bad" });
		SceneTree::get_singleton()->quit(EXIT_SUCCESS);
		project.end_early();
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
	SUBCASE("The run ends before the first test") {
		project.start();
		project.end_early();
		CHECK(project.get_exit_code() == EXIT_FAILURE);
	}
}

} // namespace TestTestRunner

#endif // MODULE_GDSCRIPT_ENABLED && DEBUG_ENABLED
