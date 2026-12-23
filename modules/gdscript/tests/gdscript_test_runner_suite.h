/**************************************************************************/
/*  gdscript_test_runner_suite.h                                          */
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

#include "../gdscript_cache.h"
#include "../gdscript_parser.h"
#include "gdscript_test_runner.h"

#include "core/debugger/test_info.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "core/os/os.h"
#endif

namespace GDScriptTests {

class TestGDScriptCacheAccessor {
public:
	static bool has_shallow(String p_path) {
		return GDScriptCache::singleton->shallow_gdscript_cache.has(p_path);
	}

	static bool has_full(String p_path) {
		return GDScriptCache::singleton->full_gdscript_cache.has(p_path);
	}
};

// TODO: Handle some cases failing on release builds. See: https://github.com/godotengine/godot/pull/88452
#ifdef TOOLS_ENABLED
TEST_SUITE("[Modules][GDScript]") {
	TEST_CASE("Script compilation and runtime") {
		bool print_filenames = OS::get_singleton()->get_cmdline_args().find("--print-filenames") != nullptr;
		bool use_binary_tokens = OS::get_singleton()->get_cmdline_args().find("--use-binary-tokens") != nullptr;
		GDScriptTestRunner runner("modules/gdscript/tests/scripts", print_filenames, use_binary_tokens);
		int fail_count = runner.run_tests();
		INFO("Make sure `*.out` files have expected results.");
		REQUIRE_MESSAGE(fail_count == 0, "All GDScript tests should pass.");
	}
}
#endif // TOOLS_ENABLED

TEST_CASE("[Modules][GDScript] Load source code dynamically and run it") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

func _init():
	set_meta("result", 42)
)");
	// A spurious `Condition "err" is true` message is printed (despite parsing being successful and returning `OK`).
	// Silence it.
	ERR_PRINT_OFF;
	const Error error = gdscript->reload();
	ERR_PRINT_ON;
	CHECK_MESSAGE(error == OK, "The script should parse successfully.");

	// Run the script by assigning it to a reference-counted object.
	Ref<RefCounted> ref_counted = memnew(RefCounted);
	ref_counted->set_script(gdscript);
	CHECK_MESSAGE(int(ref_counted->get_meta("result")) == 42, "The script should assign object metadata successfully.");
}

TEST_CASE("[Modules][GDScript] A part of a TimeSpan takes a constant float as it is") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

func _init():
	var left := TimeSpan(0, 1, 10, 0, 0)
	left.minutes = NAN
	set_meta("nan", left)
	left.minutes = 20.9
	set_meta("fraction", left)
	left.minutes = INF
	set_meta("inf", left)
	left = TimeSpan()
	left.hours = -INF
	set_meta("minus_inf", left)
)");
	ERR_PRINT_OFF; // See above, and the setter reports `NAN` and `INF`.
	const Error error = gdscript->reload();
	Ref<RefCounted> ref_counted = memnew(RefCounted);
	ref_counted->set_script(gdscript);
	ERR_PRINT_ON;
	CHECK(error == OK);
	CHECK(ref_counted->get_meta("nan", Variant()) == Variant(TimeSpan(0, 1, 10, 0, 0)));
	CHECK(ref_counted->get_meta("fraction", Variant()) == Variant(TimeSpan(0, 1, 20, 0, 0)));
	CHECK(ref_counted->get_meta("inf", Variant()) == Variant(TimeSpan::from_microseconds(INT64_MAX)));
	CHECK(ref_counted->get_meta("minus_inf", Variant()) == Variant(TimeSpan::from_microseconds(INT64_MIN)));
}

TEST_CASE("[Modules][GDScript] A part of a DateTime takes a constant float as it is") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

func _init():
	var event := DateTime(2026, 12, 24, 18, 30, 0)
	event.minute = NAN
	set_meta("nan", event)
	event.minute = INF
	set_meta("inf", event)
	event.minute = 20.9
	set_meta("fraction", event)
)");
	ERR_PRINT_OFF; // See above, and the setter reports `NAN` and `INF`.
	const Error error = gdscript->reload();
	Ref<RefCounted> ref_counted = memnew(RefCounted);
	ref_counted->set_script(gdscript);
	ERR_PRINT_ON;
	CHECK(error == OK);
	CHECK(ref_counted->get_meta("nan", Variant()) == Variant(DateTime::from_parts(2026, 12, 24, 18, 30)));
	CHECK(ref_counted->get_meta("inf", Variant()) == Variant(DateTime::from_parts(2026, 12, 24, 18, 30)));
	CHECK(ref_counted->get_meta("fraction", Variant()) == Variant(DateTime::from_parts(2026, 12, 24, 18, 20)));
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Modules][GDScript] The inspector gets the default value of a static call with constant arguments") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

@export var wait_time := TimeSpan.from_hours(4)
@export var longer := TimeSpan.from_hours(4) + TimeSpan.from_minutes(30)
@export var waits: Array[TimeSpan] = [TimeSpan.from_text("00:05:00")]
@export var color := Color.from_hsv(0.0, 1.0, 1.0)
var minutes := 5
@export var not_constant := TimeSpan.from_minutes(minutes)
@export var opens_at := DateTime.from_parts(2026, 12, 24, 17, 30, 0, DateTime.UTC)
@export var closes_at := DateTime("2026-12-24T17:30:00Z") + TimeSpan.from_hours(2)
@export var started_at := DateTime.now()
)");
	ERR_PRINT_OFF; // See above.
	const Error error = gdscript->reload();
	ERR_PRINT_ON;
	REQUIRE(error == OK);
	gdscript->update_exports();

	const auto get_default = [&](const StringName &p_name) {
		Variant value;
		CHECK(gdscript->get_property_default_value(p_name, value));
		return value;
	};
	CHECK(get_default("wait_time") == Variant(TimeSpan(0, 4, 0, 0, 0)));
	CHECK(get_default("longer") == Variant(TimeSpan(0, 4, 30, 0, 0)));
	const Array waits = get_default("waits");
	REQUIRE(waits.size() == 1);
	CHECK(waits[0] == Variant(TimeSpan(0, 0, 5, 0, 0)));
	CHECK(get_default("color") == Variant(Color(1, 0, 0)));
	CHECK(get_default("not_constant") == Variant());
	CHECK(get_default("opens_at") == Variant(DateTime::from_parts(2026, 12, 24, 17, 30, 0, DateTime::UTC)));
	CHECK(get_default("closes_at") == Variant(DateTime::from_parts(2026, 12, 24, 19, 30, 0, DateTime::UTC)));
	CHECK(get_default("started_at") == Variant()); // Another value each time, so it is no default.

	// A constant takes only the constructor, as before.
	Ref<GDScript> constant = memnew(GDScript);
	constant->set_source_code("const WAIT = TimeSpan.from_hours(4)\n");
	ERR_PRINT_OFF;
	CHECK(constant->reload() != OK);
	ERR_PRINT_ON;
}
#endif // TOOLS_ENABLED

TEST_CASE("[Modules][GDScript] Loading keeps ResourceCache and GDScriptCache in sync") {
	GDScriptLanguage::get_singleton()->init();
	const String path = TestUtils::get_temp_path("gdscript_load_test.gd");

	{
		Ref<FileAccess> fa = FileAccess::open(path, FileAccess::ModeFlags::WRITE);
		fa->store_string("extends Node\n");
		fa->close();
	}

	CHECK(!ResourceCache::has(path));
	CHECK(!TestGDScriptCacheAccessor::has_shallow(path));
	CHECK(!TestGDScriptCacheAccessor::has_full(path));

	Ref<GDScript> loaded = ResourceLoader::load(path);

	CHECK(ResourceCache::has(path));
	CHECK(!TestGDScriptCacheAccessor::has_shallow(path));
	CHECK(TestGDScriptCacheAccessor::has_full(path));
}

static Error reload_quietly(const Ref<GDScript> &p_script, const String &p_source) {
	p_script->set_source_code(p_source);
	ERR_PRINT_OFF;
	const Error error = p_script->reload();
	ERR_PRINT_ON;
	return error;
}

static void write_script(const String &p_path, const String &p_source) {
	Ref<FileAccess> fa = FileAccess::open(p_path, FileAccess::ModeFlags::WRITE);
	REQUIRE(fa.is_valid());
	fa->store_string(p_source);
}

static Vector<Variant> finished_values;

static void record_finished(const Variant &p_value) {
	finished_values.push_back(p_value);
}

TEST_CASE("[Modules][GDScript] List the functions with `@test`") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	Vector<TestInfo> tests;

	SUBCASE("File order, names, lines and static") {
		// Not inside the macro, MSVC cannot turn raw strings into text there.
		const Error error = reload_quietly(gdscript, R"(extends RefCounted

@test("Zebra first")
func _zebra() -> bool:
	return true

func _not_a_test() -> bool:
	return true

@test
static func _monkey() -> Error:
	return OK

@test("")
func _ant() -> bool:
	return true
)");
		REQUIRE(error == OK);
		gdscript->get_test_list(&tests);
		REQUIRE(tests.size() == 3);

		CHECK(tests[0].function == StringName("_zebra"));
		CHECK(tests[0].name == "Zebra first");
		CHECK(tests[0].line == 4);
		CHECK_FALSE(tests[0].is_static);

		CHECK(tests[1].function == StringName("_monkey"));
		CHECK(tests[1].name == "_monkey");
		CHECK(tests[1].line == 11);
		CHECK(tests[1].is_static);

		CHECK(tests[2].function == StringName("_ant"));
		CHECK(tests[2].name == "_ant");
		CHECK(tests[2].line == 15);
		CHECK_FALSE(tests[2].is_static);
	}

	SUBCASE("A script without marks has no tests") {
		REQUIRE(reload_quietly(gdscript, "func _not_a_test() -> bool:\n\treturn true\n") == OK);
		gdscript->get_test_list(&tests);
		CHECK(tests.is_empty());
	}

	SUBCASE("A reload replaces the list") {
		REQUIRE(reload_quietly(gdscript, "@test\nfunc _a() -> bool:\n\treturn true\n\n@test\nfunc _b() -> bool:\n\treturn true\n") == OK);
		gdscript->get_test_list(&tests);
		CHECK(tests.size() == 2);

		tests.clear();
		REQUIRE(reload_quietly(gdscript, "@test\nfunc _b() -> bool:\n\treturn true\n") == OK);
		gdscript->get_test_list(&tests);
		REQUIRE(tests.size() == 1);
		CHECK(tests[0].function == StringName("_b"));

		tests.clear();
		REQUIRE(reload_quietly(gdscript, "@test\nfunc _b() -> int:\n\treturn 1\n") != OK);
		gdscript->get_test_list(&tests);
		CHECK_MESSAGE(tests.is_empty(), "A script with errors has no tests.");
	}

	SUBCASE("A child script lists only its own tests") {
		const String base_path = TestUtils::get_temp_path("gdscript_test_mark_base.gd");
		const String child_path = TestUtils::get_temp_path("gdscript_test_mark_child.gd");
		write_script(base_path, "extends RefCounted\n\n@test\nfunc _of_base() -> bool:\n\treturn true\n");
		write_script(child_path, vformat("extends \"%s\"\n\n@test\nfunc _of_child() -> bool:\n\treturn true\n", base_path));

		Ref<GDScript> child = ResourceLoader::load(child_path);
		REQUIRE(child.is_valid());
		child->get_test_list(&tests);
		REQUIRE(tests.size() == 1);
		CHECK(tests[0].function == StringName("_of_child"));
		CHECK(tests[0].path == child_path);

		tests.clear();
		Ref<GDScript> base = child->get_base();
		REQUIRE(base.is_valid());
		base->get_test_list(&tests);
		REQUIRE(tests.size() == 1);
		CHECK(tests[0].function == StringName("_of_base"));
		CHECK(tests[0].path == base_path);

		DirAccess::remove_absolute(child_path);
		DirAccess::remove_absolute(base_path);
	}
}

TEST_CASE("[Modules][GDScript] Call the functions with `@test`") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	const Error error = reload_quietly(gdscript, R"(extends RefCounted

signal first
signal second

@test
func _true() -> bool:
	return true

@test
func _false() -> bool:
	return false

@test
func _ok() -> Error:
	return OK

@test
func _not_found() -> Error:
	return ERR_FILE_NOT_FOUND

@test
static func _static() -> bool:
	return true

@test
func _one_await() -> bool:
	await first
	return true

@test
func _two_awaits() -> Error:
	await first
	await second
	return ERR_FILE_NOT_FOUND

func _wait_for_both() -> bool:
	await first
	await second
	return true

@test
func _await_in_called_function() -> bool:
	return await _wait_for_both()
)");
	REQUIRE(error == OK);

	Ref<RefCounted> object = memnew(RefCounted);
	object->set_script(gdscript);
	const Callable finished = callable_mp_static(&record_finished);
	finished_values.clear();

	SUBCASE("The value arrives at once") {
		CHECK(gdscript->call_test(object.ptr(), "_true", finished).is_null());
		CHECK(gdscript->call_test(object.ptr(), "_false", finished).is_null());
		CHECK(gdscript->call_test(object.ptr(), "_ok", finished).is_null());
		CHECK(gdscript->call_test(object.ptr(), "_not_found", finished).is_null());
		CHECK(gdscript->call_test(nullptr, "_static", finished).is_null());

		REQUIRE(finished_values.size() == 5);
		CHECK(finished_values[0] == Variant(true));
		CHECK(finished_values[1] == Variant(false));
		CHECK(finished_values[2] == Variant(OK));
		CHECK(finished_values[3] == Variant(ERR_FILE_NOT_FOUND));
		CHECK(finished_values[4] == Variant(true));
	}

	SUBCASE("A test that cannot be called hands over an empty value") {
		Ref<RefCounted> foreign_object = memnew(RefCounted);
		ERR_PRINT_OFF;
		CHECK(gdscript->call_test(object.ptr(), "_unknown", finished).is_null());
		CHECK(gdscript->call_test(nullptr, "_true", finished).is_null());
		CHECK(gdscript->call_test(foreign_object.ptr(), "_true", finished).is_null());
		ERR_PRINT_ON;

		REQUIRE(finished_values.size() == 3);
		for (const Variant &value : finished_values) {
			CHECK(value.get_type() == Variant::NIL);
		}
	}

	SUBCASE("One `await`") {
		Ref<RefCounted> state = gdscript->call_test(object.ptr(), "_one_await", finished);
		CHECK(state.is_valid());
		CHECK(finished_values.is_empty());

		object->emit_signal("first");
		REQUIRE(finished_values.size() == 1);
		CHECK(finished_values[0] == Variant(true));
	}

	SUBCASE("Two `await`s in a row") {
		Ref<RefCounted> state = gdscript->call_test(object.ptr(), "_two_awaits", finished);
		CHECK(state.is_valid());
		object->emit_signal("first");
		CHECK(finished_values.is_empty());

		object->emit_signal("second");
		REQUIRE(finished_values.size() == 1);
		CHECK(finished_values[0] == Variant(ERR_FILE_NOT_FOUND));
	}

	SUBCASE("`await` in a called function") {
		Ref<RefCounted> state = gdscript->call_test(object.ptr(), "_await_in_called_function", finished);
		CHECK(state.is_valid());
		object->emit_signal("first");
		CHECK(finished_values.is_empty());

		object->emit_signal("second");
		REQUIRE(finished_values.size() == 1);
		CHECK(finished_values[0] == Variant(true));
	}

	finished_values.clear();
}

TEST_CASE("[Modules][GDScript] Validate built-in API") {
	GDScriptLanguage *lang = GDScriptLanguage::get_singleton();

	// Validate methods.
	List<MethodInfo> builtin_methods;
	lang->get_public_functions(&builtin_methods);

	SUBCASE("[Modules][GDScript] Validate built-in methods") {
		for (const MethodInfo &mi : builtin_methods) {
			for (int64_t i = 0; i < mi.arguments.size(); ++i) {
				TEST_COND((mi.arguments[i].name.is_empty() || mi.arguments[i].name.begins_with("_unnamed_arg")),
						vformat("Unnamed argument in position %d of built-in method '%s'.", i, mi.name));
			}
		}
	}

	// Validate annotations.
	List<MethodInfo> builtin_annotations;
	lang->get_public_annotations(&builtin_annotations);

	SUBCASE("[Modules][GDScript] Validate built-in annotations") {
		for (const MethodInfo &ai : builtin_annotations) {
			for (int64_t i = 0; i < ai.arguments.size(); ++i) {
				TEST_COND((ai.arguments[i].name.is_empty() || ai.arguments[i].name.begins_with("_unnamed_arg")),
						vformat("Unnamed argument in position %d of built-in annotation '%s'.", i, ai.name));
			}
		}
	}
}

static void check_single_multiline_string_error(const String &p_string, int p_start_line, int p_start_column, int p_end_line, int p_end_column, const String &p_message) {
	const String source = String("var s = \"\"\"\n") + p_string + "\n\"\"\"\n";

	GDScriptParser parser;
	parser.parse(source, "", false);
	const List<GDScriptParser::ParserError> &errors = parser.get_errors();

	REQUIRE_MESSAGE(errors.size() == 1, vformat("Expected exactly one error, got %d.", errors.size()));

	const GDScriptParser::ParserError &error = errors.front()->get();

	CHECK(error.start_line == p_start_line);
	CHECK(error.start_column == p_start_column);
	CHECK(error.end_line == p_end_line);
	CHECK(error.end_column == p_end_column);
	CHECK(error.message == p_message);
}

// These can't be part of the regular parser tests because they cannot test the position information of errors.
TEST_CASE("[Modules][GDScript] Validate multi-line string error positions") {
	check_single_multiline_string_error(String::chr(0x200E), 2, 1, 2, 2, "Invisible text direction control character present in the string, escape it (\"\\u200e\") to avoid confusion.");
	check_single_multiline_string_error("\\Uzzzzzz", 2, 3, 2, 4, "Invalid hexadecimal digit in unicode escape sequence.");
	check_single_multiline_string_error("\\p", 2, 1, 2, 3, "Invalid escape in string.");
	check_single_multiline_string_error("abc\ndef\nghi\\p", 4, 4, 4, 6, "Invalid escape in string.");
	check_single_multiline_string_error("\\uD800\\uD800", 2, 11, 2, 13, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uDC00", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired trail surrogate.");
	check_single_multiline_string_error("\\uD800\\u0041", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uD800\"abc", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800x", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800\\\n\\u0041", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uD800\\", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800\\\nx", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
}

} // namespace GDScriptTests
