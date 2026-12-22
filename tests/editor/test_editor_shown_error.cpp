/**************************************************************************/
/*  test_editor_shown_error.cpp                                           */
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

TEST_FORCE_LINK(test_editor_shown_error)

#ifdef TOOLS_ENABLED

#include "core/io/file_access.h"
#include "core/io/path_prefix_server.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "editor/editor_shown_error.h"

namespace TestEditorShownError {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static constexpr int LAST_NUMBER = 4095; // The highest number an `Error` can hold.

typedef Error (*GetShown)(Error p_error);

static Error get_shown_tres(Error p_error) {
	return get_shown_resource_error(p_error, "res://a.tres");
}

static Error get_shown_res(Error p_error) {
	return get_shown_resource_error(p_error, "res://a.res");
}

static Error get_shown_tres_load(Error p_error) {
	return get_shown_load_error(p_error, "res://a.tres");
}

static Error get_shown_res_load(Error p_error) {
	return get_shown_load_error(p_error, "res://a.res");
}

// Restores the safe save, also when a check stops the test case.
struct BackupSave {
	const bool before = FileAccess::is_backup_save_enabled();
	BackupSave(bool p_enabled) { FileAccess::set_backup_save(p_enabled); }
	~BackupSave() { FileAccess::set_backup_save(before); }
};

// The errors of a failed open and of a full disk.
static HashMap<int, Error> make_before(Error p_open, Error p_disk_full) {
	HashMap<int, Error> before;
	before[ERR_FILE_IS_DIRECTORY] = p_open;
	before[ERR_FILE_NO_PERMISSION] = p_open;
	before[ERR_FILE_ALREADY_IN_USE] = p_open;
	before[ERR_FILE_DISK_FULL] = p_disk_full;
	return before;
}

// Each listed error becomes the one before specific errors, every other number stays.
static void check_shown(const char *p_name, GetShown p_get_shown, const HashMap<int, Error> &p_before) {
	for (int i = 0; i <= LAST_NUMBER; i++) {
		const Error *before = p_before.getptr(i);
		const Error expected = before ? *before : Error(i);
		const Error shown = p_get_shown(Error(i));
		CHECK_MESSAGE(shown == expected, vformat("%s, error %d: shows %d instead of %d.", p_name, i, int(shown), int(expected)));
	}
}

TEST_CASE("[Editor][ShownError] A message names the error from before specific errors") {
	const SpecificErrors enabled(true);
	const BackupSave backup_save(false);

	check_shown("Save .tres", &get_shown_tres, make_before(ERR_CANT_OPEN, ERR_CANT_CREATE));
	check_shown("Save .res", &get_shown_res, make_before(ERR_FILE_CANT_OPEN, ERR_CANT_CREATE));
	check_shown("File", &get_shown_file_error, make_before(ERR_FILE_CANT_OPEN, ERR_FILE_CANT_WRITE));

	HashMap<int, Error> pack = make_before(ERR_CANT_CREATE, ERR_CANT_CREATE);
	pack[ERR_TOO_NEW] = ERR_FILE_UNRECOGNIZED;
	check_shown("Pack", &get_shown_pack_error, pack);

	HashMap<int, Error> text = make_before(ERR_CANT_OPEN, ERR_FILE_DISK_FULL);
	text[ERR_TOO_NEW] = ERR_FILE_UNRECOGNIZED;
	check_shown("Load .tres", &get_shown_tres_load, text);

	HashMap<int, Error> binary = make_before(ERR_FILE_CANT_OPEN, ERR_FILE_DISK_FULL);
	binary[ERR_TOO_NEW] = ERR_FILE_EOF;
	check_shown("Load .res", &get_shown_res_load, binary);

	HashMap<int, Error> port;
	port[ERR_PORT_IN_USE] = ERR_ALREADY_IN_USE;
	check_shown("Port", &get_shown_port_error, port);
}

TEST_CASE("[Editor][ShownError] The safe save of Windows names a protected folder as before") {
	const SpecificErrors enabled(true);
	const BackupSave backup_save(true);
#ifdef WINDOWS_ENABLED
	const Error protected_folder = FAILED;
#else
	const Error protected_folder = ERR_FILE_CANT_OPEN;
#endif
	CHECK(get_shown_file_error(ERR_FILE_NO_PERMISSION) == protected_folder);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.res") == protected_folder);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.gdtable") == protected_folder);

	// Only this cause, only a write, and no saver that always gave the same error.
	CHECK(get_shown_file_error(ERR_FILE_IS_DIRECTORY) == ERR_FILE_CANT_OPEN);
	CHECK(get_shown_resource_error(ERR_FILE_ALREADY_IN_USE, "res://a.res") == ERR_FILE_CANT_OPEN);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.tres") == ERR_CANT_OPEN);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.wav") == ERR_FILE_CANT_WRITE);
	CHECK(get_shown_load_error(ERR_FILE_NO_PERMISSION, "res://a.res") == ERR_FILE_CANT_OPEN);
}

class TestReadOnlyShownPrefix : public PathPrefix {
	GDSOFTCLASS(TestReadOnlyShownPrefix, PathPrefix);

public:
	virtual bool is_read_only() const override { return true; }
};

TEST_CASE("[Editor][ShownError] A read-only path prefix still shows that the permission is missing") {
	const SpecificErrors enabled(true);
	PathPrefixServer *server = PathPrefixServer::get_singleton();
	REQUIRE(server->register_prefix("unittestshown://", Ref<PathPrefix>(memnew(TestReadOnlyShownPrefix))) == OK);

	for (const bool safe_save : { false, true }) {
		const BackupSave backup_save(safe_save);
		for (const char *path : { "unittestshown://a.res", "unittestshown://a.json", "unittestshown://a.gdtable", "unittestshown://a.db" }) {
			INFO(path);
			CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, path) == ERR_FILE_NO_PERMISSION);
		}
		// Savers that always gave the same error, and another cause.
		CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "unittestshown://a.tres") == ERR_CANT_OPEN);
		CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "unittestshown://a.wav") == ERR_FILE_CANT_WRITE);
		CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "unittestshown://a.pck") == ERR_CANT_CREATE);
		CHECK(get_shown_resource_error(ERR_FILE_IS_DIRECTORY, "unittestshown://a.res") == ERR_FILE_CANT_OPEN);
	}

	CHECK(server->unregister_prefix("unittestshown://") == OK);
}

TEST_CASE("[Editor][ShownError] Every saver has its own errors from before") {
	const SpecificErrors enabled(true);
	const BackupSave backup_save(false);
	struct Saver {
		const char *path;
		Error open;
		Error disk_full;
	};
	const Saver savers[] = {
		{ "res://a.TRES", ERR_CANT_OPEN, ERR_CANT_CREATE },
		{ "res://a.tscn", ERR_CANT_OPEN, ERR_CANT_CREATE },
		{ "res://a.scn", ERR_FILE_CANT_OPEN, ERR_CANT_CREATE },
		{ "res://a.json", ERR_FILE_CANT_OPEN, ERR_CANT_CREATE },
		{ "res://a.gdtable", ERR_FILE_CANT_WRITE, ERR_FILE_CANT_WRITE },
		{ "res://a.srt", ERR_FILE_CANT_OPEN, ERR_FILE_CANT_WRITE },
		{ "res://a.db", ERR_FILE_CANT_OPEN, ERR_FILE_CANT_WRITE },
		{ "res://a.jpg", ERR_FILE_CANT_OPEN, FAILED },
		{ "res://a.wav", ERR_FILE_CANT_WRITE, ERR_CANT_CREATE },
		{ "res://a.exr", ERR_FILE_CANT_WRITE, ERR_CANT_CREATE },
		{ "res://a.dds", ERR_CANT_CREATE, ERR_CANT_CREATE },
		{ "res://a.pck", ERR_CANT_CREATE, ERR_CANT_CREATE },
		{ "res://a.crt", ERR_FILE_CANT_OPEN, ERR_CANT_CREATE },
		{ "res://a.glb", FAILED, ERR_CANT_CREATE },
	};
	for (const Saver &saver : savers) {
		INFO(saver.path);
		CHECK(get_shown_resource_error(ERR_FILE_IS_DIRECTORY, saver.path) == saver.open);
		CHECK(get_shown_resource_error(ERR_FILE_DISK_FULL, saver.path) == saver.disk_full);
	}
}

TEST_CASE("[Editor][ShownError] A newer scene shows the error of its format") {
	const SpecificErrors enabled(true);
	CHECK(get_shown_load_error(ERR_TOO_NEW, "res://a.scn") == ERR_FILE_EOF);
	CHECK(get_shown_load_error(ERR_TOO_NEW, "res://a.tscn") == ERR_FILE_UNRECOGNIZED);
	CHECK(get_shown_load_error(ERR_TOO_NEW, "res://a.pck") == ERR_FILE_UNRECOGNIZED);
}

TEST_CASE("[Editor][ShownError] Without specific errors every error stays") {
	const SpecificErrors disabled(false);
	const BackupSave backup_save(true);
	for (const GetShown get_shown : { &get_shown_tres, &get_shown_res, &get_shown_tres_load, &get_shown_res_load, &get_shown_pack_error, &get_shown_file_error, &get_shown_port_error }) {
		check_shown("Setting off", get_shown, HashMap<int, Error>());
	}
}

} // namespace TestEditorShownError

#endif // TOOLS_ENABLED
