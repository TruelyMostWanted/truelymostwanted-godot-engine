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

enum Kind {
	KIND_TEXT_RESOURCE,
	KIND_RESOURCE,
	KIND_FILE,
	KIND_PORT,
	KIND_MAX,
};

static Error get_shown(Kind p_kind, Error p_error) {
	switch (p_kind) {
		case KIND_TEXT_RESOURCE:
			return get_shown_resource_error(p_error, "res://a.tres");
		case KIND_RESOURCE:
			return get_shown_resource_error(p_error, "res://a.res");
		case KIND_FILE:
			return get_shown_file_error(p_error);
		default:
			return get_shown_port_error(p_error);
	}
}

// Each listed error becomes the one before specific errors, every other number stays.
static void check_kind(Kind p_kind, const HashMap<int, Error> &p_before) {
	for (int i = 0; i <= LAST_NUMBER; i++) {
		const Error *before = p_before.getptr(i);
		const Error expected = before ? *before : Error(i);
		const Error shown = get_shown(p_kind, Error(i));
		CHECK_MESSAGE(shown == expected, vformat("Kind %d, error %d: shows %d instead of %d.", int(p_kind), i, int(shown), int(expected)));
	}
}

TEST_CASE("[Editor][ShownError] A message names the error from before specific errors") {
	const SpecificErrors enabled(true);

	HashMap<int, Error> text;
	text[ERR_FILE_IS_DIRECTORY] = ERR_CANT_OPEN;
	text[ERR_FILE_NO_PERMISSION] = ERR_CANT_OPEN;
	text[ERR_FILE_ALREADY_IN_USE] = ERR_CANT_OPEN;
	text[ERR_FILE_DISK_FULL] = ERR_CANT_CREATE;
	text[ERR_TOO_NEW] = ERR_FILE_UNRECOGNIZED;
	check_kind(KIND_TEXT_RESOURCE, text);

	HashMap<int, Error> resource;
	resource[ERR_FILE_IS_DIRECTORY] = ERR_FILE_CANT_OPEN;
	resource[ERR_FILE_NO_PERMISSION] = ERR_FILE_CANT_OPEN;
	resource[ERR_FILE_ALREADY_IN_USE] = ERR_FILE_CANT_OPEN;
	resource[ERR_FILE_DISK_FULL] = ERR_CANT_CREATE;
	resource[ERR_TOO_NEW] = ERR_FILE_UNRECOGNIZED;
	check_kind(KIND_RESOURCE, resource);

	HashMap<int, Error> file;
	file[ERR_FILE_IS_DIRECTORY] = ERR_FILE_CANT_OPEN;
	file[ERR_FILE_NO_PERMISSION] = ERR_FILE_CANT_OPEN;
	file[ERR_FILE_ALREADY_IN_USE] = ERR_FILE_CANT_OPEN;
	file[ERR_FILE_DISK_FULL] = ERR_FILE_CANT_WRITE;
	file[ERR_TOO_NEW] = ERR_FILE_UNRECOGNIZED;
	check_kind(KIND_FILE, file);

	HashMap<int, Error> port;
	port[ERR_PORT_IN_USE] = ERR_ALREADY_IN_USE;
	check_kind(KIND_PORT, port);
}

TEST_CASE("[Editor][ShownError] The path of a text resource counts in upper case and as a scene") {
	const SpecificErrors enabled(true);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.TRES") == ERR_CANT_OPEN);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.tscn") == ERR_CANT_OPEN);
	CHECK(get_shown_resource_error(ERR_FILE_NO_PERMISSION, "res://a.scn") == ERR_FILE_CANT_OPEN);
}

TEST_CASE("[Editor][ShownError] Without specific errors every error stays") {
	const SpecificErrors disabled(false);
	for (int kind = 0; kind < KIND_MAX; kind++) {
		check_kind(Kind(kind), HashMap<int, Error>());
	}
}

} // namespace TestEditorShownError

#endif // TOOLS_ENABLED
