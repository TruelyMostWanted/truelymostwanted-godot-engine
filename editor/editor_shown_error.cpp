/**************************************************************************/
/*  editor_shown_error.cpp                                                */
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

#include "editor_shown_error.h"

#include "core/string/ustring.h"

Error get_shown_resource_error(Error p_error, const String &p_path) {
	if (!is_specific_errors_enabled()) {
		return p_error; // A read-only path prefix returns ERR_FILE_NO_PERMISSION without them, too.
	}
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE: {
			// The text format turns a failed open into ERR_CANT_OPEN, the other formats pass it on.
			const String extension = p_path.get_extension().to_lower();
			return extension == "tres" || extension == "tscn" ? ERR_CANT_OPEN : ERR_FILE_CANT_OPEN;
		}
		case ERR_FILE_DISK_FULL: {
			return ERR_CANT_CREATE;
		}
		case ERR_TOO_NEW: {
			return ERR_FILE_UNRECOGNIZED;
		}
		default: {
			return p_error;
		}
	}
}

Error get_shown_file_error(Error p_error) {
	if (!is_specific_errors_enabled()) {
		return p_error;
	}
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE: {
			return ERR_FILE_CANT_OPEN;
		}
		case ERR_FILE_DISK_FULL: {
			return ERR_FILE_CANT_WRITE;
		}
		case ERR_TOO_NEW: {
			return ERR_FILE_UNRECOGNIZED;
		}
		default: {
			return p_error;
		}
	}
}

Error get_shown_port_error(Error p_error) {
	return is_specific_errors_enabled() && p_error == ERR_PORT_IN_USE ? ERR_ALREADY_IN_USE : p_error;
}
