/**************************************************************************/
/*  test_error_list.cpp                                                   */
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

TEST_FORCE_LINK(test_error_list)

#include "core/config/project_settings.h"
#include "core/core_constants.h"
#include "core/error/error_list.h"
#include "core/string/ustring.h"

namespace TestErrorList {

struct Expected {
	Error error;
	int number;
	int general;
	const char *text;
};

// Numbers and texts of the data model.
static const Expected specific[] = {
	{ ERR_NOT_READY, 258, 2, "Not ready" },
	{ ERR_NOT_STARTED, 514, 2, "Not started" },
	{ ERR_ALREADY_RUNNING, 300, 44, "Already running" },
	{ ERR_ALREADY_DONE, 513, 1, "Already done" },
	{ ERR_INVALID_STATE, 769, 1, "Invalid state" },
	{ ERR_DISABLED, 770, 2, "Disabled" },
	{ ERR_CLOSED, 1026, 2, "Closed" },
	{ ERR_CANCELED, 301, 45, "Canceled" },
	{ ERR_INTERRUPTED, 1025, 1, "Interrupted" },
	{ ERR_REJECTED, 1281, 1, "Rejected" },
	{ ERR_CONFLICT, 1537, 1, "Conflict" },
	{ ERR_INCOMPLETE, 286, 30, "Incomplete" },
	{ ERR_BROKEN, 1793, 1, "Broken" },
	{ ERR_EMPTY, 2049, 1, "Empty" },
	{ ERR_MISSING, 289, 33, "Missing" },
	{ ERR_EXPIRED, 1282, 2, "Expired" },
	{ ERR_OUTDATED, 2305, 1, "Outdated" },
	{ ERR_TOO_NEW, 2561, 1, "Too new" },
	{ ERR_DUPLICATE, 288, 32, "Duplicate" },
	{ ERR_FULL, 2817, 1, "Full" },
	{ ERR_LIMIT_REACHED, 3073, 1, "Limit reached" },
	{ ERR_NOT_ENOUGH, 3329, 1, "Not enough" },
	{ ERR_TOO_SMALL, 261, 5, "Too small" },
	{ ERR_TOO_LARGE, 517, 5, "Too large" },
	{ ERR_FORBIDDEN, 260, 4, "Forbidden" },
	{ ERR_READ_ONLY, 279, 23, "Read-only" },
	{ ERR_NOT_SUPPORTED, 1538, 2, "Not supported" },
	{ ERR_NOT_IMPLEMENTED, 1794, 2, "Not implemented" },
	{ ERR_INCOMPATIBLE, 3585, 1, "Incompatible" },
	{ ERR_WRONG_TYPE, 287, 31, "Wrong type" },
	{ ERR_WRONG_FORMAT, 543, 31, "Wrong format" },
	{ ERR_DIRECTORY_NOT_EMPTY, 257, 1, "Directory not empty" },
	{ ERR_FILE_IS_DIRECTORY, 268, 12, "File: Is a directory" },
	{ ERR_FILE_DISK_FULL, 269, 13, "File: Disk full" },
	{ ERR_PORT_IN_USE, 278, 22, "Port already in use" },
};

TEST_CASE("[ErrorList] Specific errors have their numbers, general errors and texts") {
	CHECK(std_size(specific) == 35);
	for (const Expected &expected : specific) {
		INFO(expected.text);
		CHECK(int(expected.error) == expected.number);
		CHECK((expected.number & 255) == expected.general);
		CHECK(int(error_base(expected.error)) == expected.general);
		CHECK(String(error_names[expected.error]) == expected.text);
	}
}

TEST_CASE("[ErrorList] Old errors keep numbers and texts") {
	static const char *old_texts[] = { "OK", "Failed", "Unavailable", "Unconfigured", "Unauthorized", "Parameter out of range",
		"Out of memory", "File not found", "File: Bad drive", "File: Bad path", "File: Permission denied", "File already in use",
		"Can't open file", "Can't write file", "Can't read file", "File unrecognized", "File corrupt", "Missing dependencies for file",
		"End of file", "Can't open", "Can't create", "Query failed", "Already in use", "Locked", "Timeout", "Can't connect",
		"Can't resolve", "Connection error", "Can't acquire resource", "Can't fork", "Invalid data", "Invalid parameter",
		"Already exists", "Does not exist", "Can't read database", "Can't write database", "Compilation failed", "Method not found",
		"Link failed", "Script failed", "Cyclic link detected", "Invalid declaration", "Duplicate symbol", "Parse error", "Busy",
		"Skip", "Help", "Bug", "Printer on fire" };
	CHECK(int(ERR_MAX) == 49);
	CHECK(std_size(old_texts) == 49);
	CHECK(int(ERR_FILE_CANT_WRITE) == 13);
	CHECK(int(ERR_SKIP) == 45);
	CHECK(int(ERR_PRINTER_ON_FIRE) == 48);
	for (int i = 0; i < 49; i++) {
		CHECK(String(error_names[i]) == old_texts[i]);
		CHECK(int(error_base(i)) == i);
	}
}

TEST_CASE("[ErrorList] A number that is no error gives a text") {
	const int wrong[] = { -1, 49, 255, 256, 271, 305, 100000 };
	for (int number : wrong) {
		CHECK(String(error_names[number]) == "(invalid error code)");
	}
}

TEST_CASE("[ErrorList] Every specific error is a global constant of Error") {
	for (const Expected &expected : specific) {
		bool found = false;
		for (int i = 0; i < CoreConstants::get_global_constant_count(); i++) {
			if (CoreConstants::get_global_constant_value(i) == expected.number && CoreConstants::get_global_constant_enum(i) == StringName("Error")) {
				found = true;
				break;
			}
		}
		CHECK_MESSAGE(found, expected.text);
	}
}

TEST_CASE("[ErrorList] pick_specific_error follows the switch") {
	const bool enabled_before = is_specific_errors_enabled();

	set_specific_errors_enabled(false);
	CHECK_FALSE(is_specific_errors_enabled());
	CHECK(pick_specific_error(ERR_FILE_DISK_FULL, ERR_FILE_CANT_WRITE) == ERR_FILE_CANT_WRITE);

	set_specific_errors_enabled(true);
	CHECK(is_specific_errors_enabled());
	CHECK(pick_specific_error(ERR_FILE_DISK_FULL, ERR_FILE_CANT_WRITE) == ERR_FILE_DISK_FULL);

	set_specific_errors_enabled(enabled_before);
}

TEST_CASE("[ErrorList] pick_file_error only passes the causes of files") {
	const bool enabled_before = is_specific_errors_enabled();
	for (const bool enabled : { true, false }) {
		set_specific_errors_enabled(enabled);
		for (const Error cause : { ERR_FILE_IS_DIRECTORY, ERR_FILE_NO_PERMISSION, ERR_FILE_ALREADY_IN_USE, ERR_FILE_DISK_FULL }) {
			CHECK(pick_file_error(cause, ERR_CANT_CREATE) == (enabled ? cause : ERR_CANT_CREATE));
		}
		for (const Error other : { OK, FAILED, ERR_FILE_NOT_FOUND, ERR_FILE_CANT_WRITE, ERR_TOO_NEW }) {
			CHECK(pick_file_error(other, ERR_CANT_CREATE) == ERR_CANT_CREATE);
		}
	}
	set_specific_errors_enabled(enabled_before);
}

TEST_CASE("[ErrorList] The project setting is off when a project does not have it") {
	CHECK_FALSE(bool(GLOBAL_GET("application/run/specific_errors")));
}

} // namespace TestErrorList
