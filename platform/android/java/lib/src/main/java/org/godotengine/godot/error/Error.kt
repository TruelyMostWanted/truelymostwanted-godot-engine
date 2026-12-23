/**************************************************************************/
/*  Error.kt                                                              */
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

package org.godotengine.godot.error

/**
 * Godot error list.
 *
 * This enum MUST match its native counterpart in 'core/error/error_list.h'
 */
enum class Error(private val nativeValue: Int, private val description: String) {
	OK(0, "OK"),
	FAILED(1, "Failed"), ///< Generic fail error
	ERR_UNAVAILABLE(2, "Unavailable"), ///< What is requested is unsupported/unavailable
	ERR_UNCONFIGURED(3, "Unconfigured"), ///< The object being used hasn't been properly set up yet
	ERR_UNAUTHORIZED(4, "Unauthorized"), ///< Missing credentials for requested resource
	ERR_PARAMETER_RANGE_ERROR(5, "Parameter out of range"), ///< Parameter given out of range
	ERR_OUT_OF_MEMORY(6, "Out of memory"), ///< Out of memory
	ERR_FILE_NOT_FOUND(7, "File not found"),
	ERR_FILE_BAD_DRIVE(8, "File: Bad drive"),
	ERR_FILE_BAD_PATH(9, "File: Bad path"),
	ERR_FILE_NO_PERMISSION(10, "File: Permission denied"),
	ERR_FILE_ALREADY_IN_USE(11, "File already in use"),
	ERR_FILE_CANT_OPEN(12, "Can't open file"),
	ERR_FILE_CANT_WRITE(13, "Can't write file"),
	ERR_FILE_CANT_READ(14, "Can't read file"),
	ERR_FILE_UNRECOGNIZED(15, "File unrecognized"),
	ERR_FILE_CORRUPT(16, "File corrupt"),
	ERR_FILE_MISSING_DEPENDENCIES(17, "Missing dependencies for file"),
	ERR_FILE_EOF(18, "End of file"),
	ERR_CANT_OPEN(19, "Can't open"), ///< Can't open a resource/socket/file
	ERR_CANT_CREATE(20, "Can't create"),
	ERR_QUERY_FAILED(21, "Query failed"),
	ERR_ALREADY_IN_USE(22, "Already in use"),
	ERR_LOCKED(23, "Locked"), ///< resource is locked
	ERR_TIMEOUT(24, "Timeout"),
	ERR_CANT_CONNECT(25, "Can't connect"),
	ERR_CANT_RESOLVE(26, "Can't resolve"),
	ERR_CONNECTION_ERROR(27, "Connection error"),
	ERR_CANT_ACQUIRE_RESOURCE(28, "Can't acquire resource"),
	ERR_CANT_FORK(29, "Can't fork"),
	ERR_INVALID_DATA(30, "Invalid data"), ///< Data passed is invalid
	ERR_INVALID_PARAMETER(31, "Invalid parameter"), ///< Parameter passed is invalid
	ERR_ALREADY_EXISTS(32, "Already exists"), ///< When adding, item already exists
	ERR_DOES_NOT_EXIST(33, "Does not exist"), ///< When retrieving/erasing, if item does not exist
	ERR_DATABASE_CANT_READ(34, "Can't read database"), ///< database is full
	ERR_DATABASE_CANT_WRITE(35, "Can't write database"), ///< database is full
	ERR_COMPILATION_FAILED(36, "Compilation failed"),
	ERR_METHOD_NOT_FOUND(37, "Method not found"),
	ERR_LINK_FAILED(38, "Link failed"),
	ERR_SCRIPT_FAILED(39, "Script failed"),
	ERR_CYCLIC_LINK(40, "Cyclic link detected"),
	ERR_INVALID_DECLARATION(41, "Invalid declaration"),
	ERR_DUPLICATE_SYMBOL(42, "Duplicate symbol"),
	ERR_PARSE_ERROR(43, "Parse error"),
	ERR_BUSY(44, "Busy"),
	ERR_SKIP(45, "Skip"),
	ERR_HELP(46, "Help"), ///< user requested help!!
	ERR_BUG(47, "Bug"), ///< a bug in the software certainly happened, due to a double check failing or unexpected behavior.
	ERR_PRINTER_ON_FIRE(48, "Printer on fire"), /// the parallel port printer is engulfed in flames

	// Specific errors: number of the general error + 256 * n.
	ERR_NOT_READY(258, "Not ready"),
	ERR_NOT_STARTED(514, "Not started"),
	ERR_ALREADY_RUNNING(300, "Already running"),
	ERR_ALREADY_DONE(513, "Already done"),
	ERR_INVALID_STATE(769, "Invalid state"),
	ERR_DISABLED(770, "Disabled"),
	ERR_CLOSED(1026, "Closed"),
	ERR_CANCELED(301, "Canceled"),
	ERR_INTERRUPTED(1025, "Interrupted"),
	ERR_REJECTED(1281, "Rejected"),
	ERR_CONFLICT(1537, "Conflict"),
	ERR_INCOMPLETE(286, "Incomplete"),
	ERR_BROKEN(1793, "Broken"),
	ERR_EMPTY(2049, "Empty"),
	ERR_MISSING(289, "Missing"),
	ERR_EXPIRED(1282, "Expired"),
	ERR_OUTDATED(2305, "Outdated"),
	ERR_TOO_NEW(2561, "Too new"),
	ERR_DUPLICATE(288, "Duplicate"),
	ERR_FULL(2817, "Full"),
	ERR_LIMIT_REACHED(3073, "Limit reached"),
	ERR_NOT_ENOUGH(3329, "Not enough"),
	ERR_TOO_SMALL(261, "Too small"),
	ERR_TOO_LARGE(517, "Too large"),
	ERR_FORBIDDEN(260, "Forbidden"),
	ERR_READ_ONLY(279, "Read-only"),
	ERR_NOT_SUPPORTED(1538, "Not supported"),
	ERR_NOT_IMPLEMENTED(1794, "Not implemented"),
	ERR_INCOMPATIBLE(3585, "Incompatible"),
	ERR_WRONG_TYPE(287, "Wrong type"),
	ERR_WRONG_FORMAT(543, "Wrong format"),
	ERR_DIRECTORY_NOT_EMPTY(257, "Directory not empty"),
	ERR_FILE_IS_DIRECTORY(268, "File: Is a directory"),
	ERR_FILE_DISK_FULL(269, "File: Disk full"),
	ERR_PORT_IN_USE(278, "Port already in use");

	companion object {
		internal fun fromNativeValue(nativeValue: Int): Error? {
			return entries.firstOrNull { it.nativeValue == nativeValue }
		}
	}

	fun toNativeValue(): Int = nativeValue

	override fun toString(): String {
		return description
	}
}
