/**************************************************************************/
/*  error_list.cpp                                                        */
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

#include "error_list.h"

#include "core/string/ustring.h"
#include "core/typedefs.h"

#include <atomic>

static const char *general_error_names[] = {
	TTRC("OK"), // OK
	TTRC("Failed"), // FAILED
	TTRC("Unavailable"), // ERR_UNAVAILABLE
	TTRC("Unconfigured"), // ERR_UNCONFIGURED
	TTRC("Unauthorized"), // ERR_UNAUTHORIZED
	TTRC("Parameter out of range"), // ERR_PARAMETER_RANGE_ERROR
	TTRC("Out of memory"), // ERR_OUT_OF_MEMORY
	TTRC("File not found"), // ERR_FILE_NOT_FOUND
	TTRC("File: Bad drive"), // ERR_FILE_BAD_DRIVE
	TTRC("File: Bad path"), // ERR_FILE_BAD_PATH
	TTRC("File: Permission denied"), // ERR_FILE_NO_PERMISSION
	TTRC("File already in use"), // ERR_FILE_ALREADY_IN_USE
	TTRC("Can't open file"), // ERR_FILE_CANT_OPEN
	TTRC("Can't write file"), // ERR_FILE_CANT_WRITE
	TTRC("Can't read file"), // ERR_FILE_CANT_READ
	TTRC("File unrecognized"), // ERR_FILE_UNRECOGNIZED
	TTRC("File corrupt"), // ERR_FILE_CORRUPT
	TTRC("Missing dependencies for file"), // ERR_FILE_MISSING_DEPENDENCIES
	TTRC("End of file"), // ERR_FILE_EOF
	TTRC("Can't open"), // ERR_CANT_OPEN
	TTRC("Can't create"), // ERR_CANT_CREATE
	TTRC("Query failed"), // ERR_QUERY_FAILED
	TTRC("Already in use"), // ERR_ALREADY_IN_USE
	TTRC("Locked"), // ERR_LOCKED
	TTRC("Timeout"), // ERR_TIMEOUT
	TTRC("Can't connect"), // ERR_CANT_CONNECT
	TTRC("Can't resolve"), // ERR_CANT_RESOLVE
	TTRC("Connection error"), // ERR_CONNECTION_ERROR
	TTRC("Can't acquire resource"), // ERR_CANT_ACQUIRE_RESOURCE
	TTRC("Can't fork"), // ERR_CANT_FORK
	TTRC("Invalid data"), // ERR_INVALID_DATA
	TTRC("Invalid parameter"), // ERR_INVALID_PARAMETER
	TTRC("Already exists"), // ERR_ALREADY_EXISTS
	TTRC("Does not exist"), // ERR_DOES_NOT_EXIST
	TTRC("Can't read database"), // ERR_DATABASE_CANT_READ
	TTRC("Can't write database"), // ERR_DATABASE_CANT_WRITE
	TTRC("Compilation failed"), // ERR_COMPILATION_FAILED
	TTRC("Method not found"), // ERR_METHOD_NOT_FOUND
	TTRC("Link failed"), // ERR_LINK_FAILED
	TTRC("Script failed"), // ERR_SCRIPT_FAILED
	TTRC("Cyclic link detected"), // ERR_CYCLIC_LINK
	TTRC("Invalid declaration"), // ERR_INVALID_DECLARATION
	TTRC("Duplicate symbol"), // ERR_DUPLICATE_SYMBOL
	TTRC("Parse error"), // ERR_PARSE_ERROR
	TTRC("Busy"), // ERR_BUSY
	TTRC("Skip"), // ERR_SKIP
	TTRC("Help"), // ERR_HELP
	TTRC("Bug"), // ERR_BUG
	TTRC("Printer on fire"), // ERR_PRINTER_ON_FIRE
};

static_assert(std_size(general_error_names) == ERR_MAX);

struct SpecificError {
	int32_t value;
	const char *text;
};

static const SpecificError specific_errors[] = {
	{ ERR_NOT_READY, TTRC("Not ready") },
	{ ERR_NOT_STARTED, TTRC("Not started") },
	{ ERR_ALREADY_RUNNING, TTRC("Already running") },
	{ ERR_ALREADY_DONE, TTRC("Already done") },
	{ ERR_INVALID_STATE, TTRC("Invalid state") },
	{ ERR_DISABLED, TTRC("Disabled") },
	{ ERR_CLOSED, TTRC("Closed") },
	{ ERR_CANCELED, TTRC("Canceled") },
	{ ERR_INTERRUPTED, TTRC("Interrupted") },
	{ ERR_REJECTED, TTRC("Rejected") },
	{ ERR_CONFLICT, TTRC("Conflict") },
	{ ERR_INCOMPLETE, TTRC("Incomplete") },
	{ ERR_BROKEN, TTRC("Broken") },
	{ ERR_EMPTY, TTRC("Empty") },
	{ ERR_MISSING, TTRC("Missing") },
	{ ERR_EXPIRED, TTRC("Expired") },
	{ ERR_OUTDATED, TTRC("Outdated") },
	{ ERR_TOO_NEW, TTRC("Too new") },
	{ ERR_DUPLICATE, TTRC("Duplicate") },
	{ ERR_FULL, TTRC("Full") },
	{ ERR_LIMIT_REACHED, TTRC("Limit reached") },
	{ ERR_NOT_ENOUGH, TTRC("Not enough") },
	{ ERR_TOO_SMALL, TTRC("Too small") },
	{ ERR_TOO_LARGE, TTRC("Too large") },
	{ ERR_FORBIDDEN, TTRC("Forbidden") },
	{ ERR_READ_ONLY, TTRC("Read-only") },
	{ ERR_NOT_SUPPORTED, TTRC("Not supported") },
	{ ERR_NOT_IMPLEMENTED, TTRC("Not implemented") },
	{ ERR_INCOMPATIBLE, TTRC("Incompatible") },
	{ ERR_WRONG_TYPE, TTRC("Wrong type") },
	{ ERR_WRONG_FORMAT, TTRC("Wrong format") },
	{ ERR_DIRECTORY_NOT_EMPTY, TTRC("Directory not empty") },
	{ ERR_FILE_IS_DIRECTORY, TTRC("File: Is a directory") },
	{ ERR_FILE_DISK_FULL, TTRC("File: Disk full") },
	{ ERR_PORT_IN_USE, TTRC("Port already in use") },
};

static_assert(std_size(specific_errors) == 35);

// Read by every thread that opens or writes files.
static std::atomic<bool> specific_errors_enabled = false;

const char *ErrorNames::operator[](int p_error) const {
	if (p_error >= 0 && p_error < ERR_MAX) {
		return general_error_names[p_error];
	}
	for (const SpecificError &specific : specific_errors) {
		if (specific.value == p_error) {
			return specific.text;
		}
	}
	return "(invalid error code)";
}

Error error_base(int64_t p_error) {
	if (p_error >= 0 && p_error < ERR_MAX) {
		return Error(p_error);
	}
	// Also for specific errors this engine does not know yet.
	const int64_t general = p_error & 255;
	if (p_error > 255 && p_error <= INT32_MAX && general > OK && general < ERR_MAX) {
		return Error(general);
	}
	return FAILED;
}

void set_specific_errors_enabled(bool p_enabled) {
	specific_errors_enabled.store(p_enabled, std::memory_order_relaxed);
}

bool is_specific_errors_enabled() {
	return specific_errors_enabled.load(std::memory_order_relaxed);
}

Error pick_specific_error(Error p_specific, Error p_before) {
	return is_specific_errors_enabled() ? p_specific : p_before;
}

Error pick_file_error(Error p_error, Error p_before) {
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE:
		case ERR_FILE_DISK_FULL: {
			return pick_specific_error(p_error, p_before);
		}
		default: {
			return p_before;
		}
	}
}
