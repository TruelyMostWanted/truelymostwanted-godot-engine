/**************************************************************************/
/*  test_os.cpp                                                           */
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

TEST_FORCE_LINK(test_os)

#include "core/config/project_settings.h"
#include "core/core_bind.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_utils.h"

namespace TestOS {

TEST_CASE("[OS] Environment variables") {
#ifdef WINDOWS_ENABLED
	CHECK_MESSAGE(
			OS::get_singleton()->has_environment("USERPROFILE"),
			"The USERPROFILE environment variable should be present.");
#else
	CHECK_MESSAGE(
			OS::get_singleton()->has_environment("HOME"),
			"The HOME environment variable should be present.");
#endif
}

TEST_CASE("[OS] UTF-8 environment variables") {
	String value = String::utf8("hell\xc3\xb6"); // "hellö", UTF-8 encoded

	OS::get_singleton()->set_environment("HELLO", value);
	String val = OS::get_singleton()->get_environment("HELLO");
	CHECK_MESSAGE(
			val == value,
			"The previously-set HELLO environment variable should return the expected value.");
	CHECK_MESSAGE(
			val.length() == 5,
			"The previously-set HELLO environment variable was decoded as UTF-8 and should have a length of 5.");
	OS::get_singleton()->unset_environment("HELLO");
}

TEST_CASE("[OS] Non-UTF-8 environment variables") {
	String value = String("\xff t\xf6rkylempij\xe4vongahdus"); // hex FF and a Finnish pangram, latin-1
	OS::get_singleton()->set_environment("HELLO", value);
	String val = OS::get_singleton()->get_environment("HELLO");
	CHECK_MESSAGE(
			val == value,
			"The previously-set HELLO environment variable should return the expected value.");
	CHECK_MESSAGE(
			val.length() == 23,
			"The previously-set HELLO environment variable was not decoded from Latin-1.");
	OS::get_singleton()->unset_environment("HELLO");
}

TEST_CASE("[OS] Command line arguments") {
	List<String> arguments = OS::get_singleton()->get_cmdline_args();
	bool found = false;
	for (const String &arg : arguments) {
		if (arg == "--test") {
			found = true;
			break;
		}
	}
	CHECK_MESSAGE(
			found,
			"The `--test` option must be present in the list of command line arguments.");
}

TEST_CASE("[OS] Executable and data paths") {
	CHECK_MESSAGE(
			OS::get_singleton()->get_executable_path().is_absolute_path(),
			"The executable path returned should be an absolute path.");
	CHECK_MESSAGE(
			OS::get_singleton()->get_data_path().is_absolute_path(),
			"The user data path returned should be an absolute path.");
	CHECK_MESSAGE(
			OS::get_singleton()->get_config_path().is_absolute_path(),
			"The user configuration path returned should be an absolute path.");
	CHECK_MESSAGE(
			OS::get_singleton()->get_cache_path().is_absolute_path(),
			"The cache path returned should be an absolute path.");
}

TEST_CASE("[OS] Ticks") {
	CHECK_MESSAGE(
			OS::get_singleton()->get_ticks_usec() > 1000,
			"The returned ticks (in microseconds) must be greater than 1,000.");
	CHECK_MESSAGE(
			OS::get_singleton()->get_ticks_msec() > 1,
			"The returned ticks (in milliseconds) must be greater than 1.");
}

TEST_CASE("[OS] Feature tags") {
#ifdef TOOLS_ENABLED
	CHECK_MESSAGE(
			OS::get_singleton()->has_feature("editor"),
			"The binary has the \"editor\" feature tag.");
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("template"),
			"The binary does not have the \"template\" feature tag.");
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("template_debug"),
			"The binary does not have the \"template_debug\" feature tag.");
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("template_release"),
			"The binary does not have the \"template_release\" feature tag.");
#else
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("editor"),
			"The binary does not have the \"editor\" feature tag.");
	CHECK_MESSAGE(
			OS::get_singleton()->has_feature("template"),
			"The binary has the \"template\" feature tag.");
#ifdef DEBUG_ENABLED
	CHECK_MESSAGE(
			OS::get_singleton()->has_feature("template_debug"),
			"The binary has the \"template_debug\" feature tag.");
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("template_release"),
			"The binary does not have the \"template_release\" feature tag.");
#else
	CHECK_MESSAGE(
			!OS::get_singleton()->has_feature("template_debug"),
			"The binary does not have the \"template_debug\" feature tag.");
	CHECK_MESSAGE(
			OS::get_singleton()->has_feature("template_release"),
			"The binary has the \"template_release\" feature tag.");
#endif // DEBUG_ENABLED
#endif // TOOLS_ENABLED
}

TEST_CASE("[OS] Process ID") {
	CHECK_MESSAGE(
			OS::get_singleton()->get_process_id() >= 1,
			"The returned process ID should be greater than zero.");
}

TEST_CASE("[OS] Processor count and memory information") {
	CHECK_MESSAGE(
			OS::get_singleton()->get_processor_count() >= 1,
			"The returned processor count should be greater than zero.");
#ifdef DEBUG_ENABLED
	CHECK_MESSAGE(
			OS::get_singleton()->get_static_memory_usage() >= 1,
			"The returned static memory usage should be greater than zero.");
	CHECK_MESSAGE(
			OS::get_singleton()->get_static_memory_peak_usage() >= 1,
			"The returned static memory peak usage should be greater than zero.");
#endif // DEBUG_ENABLED
}

TEST_CASE("[OS] Process memory") {
	const Dictionary info = OS::get_singleton()->get_process_memory_info();
	CHECK(info.has("resident"));
	CHECK(info.has("private"));
	CHECK(info.has("peak"));
	CHECK(info.has("heap"));
	CHECK_EQ(info.size(), 4);
	for (const Variant &key : info.keys()) {
		const int64_t value = info[key];
		CHECK_MESSAGE(value >= -1, "Each process memory entry should be -1 (unknown) or a byte count.");
	}

#if defined(WINDOWS_ENABLED) || defined(LINUXBSD_ENABLED) || defined(MACOS_ENABLED)
	const uint64_t usage = OS::get_singleton()->get_process_memory_usage();
	CHECK_MESSAGE(usage > 0, "The process memory usage should be known on desktop platforms.");

	const int64_t resident = info["resident"];
	const int64_t peak = info["peak"];
	CHECK_MESSAGE(resident > 0, "The resident memory should be known on desktop platforms.");
	CHECK_MESSAGE(peak >= resident, "The peak resident memory should not be lower than the resident memory.");
#endif
}

TEST_CASE("[OS] Execute") {
#ifdef WINDOWS_ENABLED
	List<String> arguments;
	arguments.push_back("/C");
	arguments.push_back("dir > NUL");
	int exit_code;
	const Error err = OS::get_singleton()->execute("cmd", arguments, nullptr, &exit_code);
	CHECK_MESSAGE(
			err == OK,
			"(Running the command `cmd /C \"dir > NUL\"` returns the expected Godot error code (OK).");
	CHECK_MESSAGE(
			exit_code == 0,
			"Running the command `cmd /C \"dir > NUL\"` returns a zero (successful) exit code.");
#else
	List<String> arguments;
	arguments.push_back("-c");
	arguments.push_back("ls > /dev/null");
	int exit_code;
	const Error err = OS::get_singleton()->execute("sh", arguments, nullptr, &exit_code);
	CHECK_MESSAGE(
			err == OK,
			"(Running the command `sh -c \"ls > /dev/null\"` returns the expected Godot error code (OK).");
	CHECK_MESSAGE(
			exit_code == 0,
			"Running the command `sh -c \"ls > /dev/null\"` returns a zero (successful) exit code.");
#endif
}

// Empty folder for one test, removed again at the end.
struct UserDirFixture {
	String temp = TestUtils::get_temp_path("user_dir");
	String full_path;
	String error;

	void clear() {
		Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		if (da->change_dir(temp) == OK) {
			da->erase_contents_recursive();
			da->remove(temp);
		}
	}

	String create_file() {
		const String path = temp.path_join("file.txt");
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("save");
		return path;
	}

	UserDirFixture() {
		clear();
		DirAccess::make_dir_recursive_absolute(temp);
	}

	~UserDirFixture() {
		OS::get_singleton()->set_user_dir_override(String());
		clear();
	}
};

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a missing folder is created with the folders above it") {
	const String folder = temp.path_join("a/b");
	CHECK(OS::check_user_dir(folder, String(), full_path, error) == OK);
	CHECK(full_path == folder);
	CHECK(error.is_empty());
	CHECK(DirAccess::dir_exists_absolute(folder));
	CHECK_MESSAGE(DirAccess::get_files_at(folder).is_empty(), "The small test file is removed again.");

	OS::get_singleton()->set_user_dir_override(full_path);
	CHECK(OS::get_singleton()->get_user_dir_override() == folder);
	CHECK(OS::get_singleton()->get_user_data_dir() == folder);
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a relative path starts in the base folder") {
	CHECK(OS::check_user_dir("run 1/", temp, full_path, error) == OK);
	CHECK(full_path == temp.path_join("run 1"));
	CHECK(DirAccess::dir_exists_absolute(temp.path_join("run 1")));
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a file is refused") {
	const String file = create_file();
	CHECK(OS::check_user_dir(file, String(), full_path, error) != OK);
	CHECK(full_path.is_empty());
	CHECK(error == "Can't use " + file + " as the user:// folder: it is a file.");
	CHECK(FileAccess::get_file_as_string(file) == "save");
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a folder below a file cannot be created") {
	const String folder = create_file().path_join("sub");
	ERR_PRINT_OFF;
	CHECK(OS::check_user_dir(folder, String(), full_path, error) != OK);
	ERR_PRINT_ON;
	CHECK(full_path.is_empty());
	CHECK(error == "Can't use " + folder + " as the user:// folder: it cannot be created.");
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a path with a prefix is refused") {
	CHECK(OS::check_user_dir("user://test", temp, full_path, error) != OK);
	CHECK(error == "Can't use user://test as the user:// folder: not a path of the system.");
	CHECK(OS::check_user_dir("res://test", temp, full_path, error) != OK);
	CHECK(error == "Can't use res://test as the user:// folder: not a path of the system.");
	CHECK(full_path.is_empty());
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: an empty path is refused") {
	CHECK(OS::check_user_dir(String(), temp, full_path, error) != OK);
	CHECK(full_path.is_empty());
	CHECK(error == "Missing folder after --user-dir.");
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: without a choice nothing changes") {
	const String before = OS::get_singleton()->get_user_data_dir();
	CHECK(OS::get_singleton()->get_user_dir_override().is_empty());
	OS::get_singleton()->set_user_dir_override(temp);
	CHECK(OS::get_singleton()->get_user_data_dir() == temp);
	OS::get_singleton()->set_user_dir_override(String());
	CHECK(OS::get_singleton()->get_user_data_dir() == before);
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: the data and config folders do not move") {
	OS *os = OS::get_singleton();
	const String default_dir = os->get_user_data_dir();
	const String data_path = os->get_data_path();
	const String config_path = os->get_config_path();
	CHECK(os->get_default_user_data_dir() == default_dir);

	os->set_user_dir_override(temp);
	CHECK(os->get_user_data_dir() == temp);
	// Android builds its data and config folders from this one.
	CHECK(os->get_default_user_data_dir() == default_dir);
	CHECK(os->get_data_path() == data_path);
	CHECK(os->get_config_path() == config_path);
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: the choice wins over the project settings") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_name = settings->get_setting("application/config/name");
	const Variant old_use = settings->get_setting("application/config/use_custom_user_dir");
	const Variant old_custom = settings->get_setting("application/config/custom_user_dir_name");
	settings->set_setting("application/config/name", "user_dir_test");
	settings->set_setting("application/config/use_custom_user_dir", true);
	settings->set_setting("application/config/custom_user_dir_name", "user_dir_custom");

	CHECK(OS::get_singleton()->get_user_data_dir().get_file() == "user_dir_custom");
	OS::get_singleton()->set_user_dir_override(temp);
	CHECK(OS::get_singleton()->get_user_data_dir() == temp);

	settings->set_setting("application/config/name", old_name);
	settings->set_setting("application/config/use_custom_user_dir", old_use);
	settings->set_setting("application/config/custom_user_dir_name", old_custom);
}

TEST_CASE_FIXTURE(UserDirFixture, "[OS] User dir: a restart keeps the folder") {
	CoreBind::OS *os = CoreBind::OS::get_singleton();
	os->set_restart_on_exit(true, { "--quiet" });
	CHECK(os->get_restart_on_exit_arguments() == Vector<String>({ "--quiet" }));

	OS::get_singleton()->set_user_dir_override(temp);
	os->set_restart_on_exit(true, { "--quiet" });
	CHECK(os->get_restart_on_exit_arguments() == Vector<String>({ "--user-dir", temp, "--quiet" }));
	os->set_restart_on_exit(true, { "--user-dir", "other" });
	CHECK(os->get_restart_on_exit_arguments() == Vector<String>({ "--user-dir", "other" }));
	os->set_restart_on_exit(true, { "--", "--user-dir", "other" });
	CHECK(os->get_restart_on_exit_arguments() == Vector<String>({ "--user-dir", temp, "--", "--user-dir", "other" }));

	// The test run itself must not restart.
	OS::get_singleton()->set_restart_on_exit(false, List<String>());
}

} // namespace TestOS
