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

#include "core/io/file_access.h"
#include "core/io/path_prefix_server.h"
#include "core/object/class_db.h"

// Error of an open for writing that the function passed on.
static Error get_write_open_error(Error p_error) {
#ifdef WINDOWS_ENABLED
	if (p_error == ERR_FILE_NO_PERMISSION && FileAccess::is_backup_save_enabled()) {
		return FAILED; // The temporary file of the safe save could not be created.
	}
#endif
	return ERR_FILE_CANT_OPEN;
}

// Writes through a read-only prefix gave ERR_FILE_NO_PERMISSION before specific errors, too.
static bool has_read_only_prefix(const String &p_path) {
	const PathPrefixServer *server = PathPrefixServer::get_singleton();
	String prefix;
	String rest;
	return server && !PathPrefixServer::is_engine_fast_path(p_path) && PathPrefixServer::split_prefix(p_path, prefix, rest) && server->is_prefix_read_only(prefix);
}

// Error of a failed open in the saver of the extension. Many savers gave the same one for every cause.
static Error get_saver_open_error(Error p_error, const String &p_path, const String &p_extension) {
	if (p_extension == "tres" || p_extension == "tscn") {
		return ERR_CANT_OPEN;
	}
	if (p_extension == "wav" || p_extension == "exr") {
		return ERR_FILE_CANT_WRITE;
	}
	if (p_extension == "dds") {
		return ERR_CANT_CREATE;
	}
	if (p_extension == "gltf" || p_extension == "glb") {
		return FAILED;
	}
	if (p_extension == "crt" || p_extension == "key" || p_extension == "pub") {
		return ERR_FILE_CANT_OPEN;
	}
	if (p_extension == "gdtable" && p_error != ERR_FILE_NO_PERMISSION) {
		return ERR_FILE_CANT_WRITE; // Writes a temporary file, then the rename fails.
	}
	if (p_error == ERR_FILE_NO_PERMISSION && has_read_only_prefix(p_path)) {
		return p_error;
	}
	return get_write_open_error(p_error);
}

static Error get_saver_write_error(const String &p_extension) {
	static const char *cant_write[] = { "db", "db3", "sqlite", "sqlite3", "gdtable", "srt", "vtt", "ttml", "dfxp", "ass", "ssa", "sbv" };
	for (const char *extension : cant_write) {
		if (p_extension == extension) {
			return ERR_FILE_CANT_WRITE;
		}
	}
	return p_extension == "jpg" || p_extension == "jpeg" ? FAILED : ERR_CANT_CREATE;
}

static bool is_binary_resource(const String &p_extension) {
	List<String> extensions;
	ClassDB::get_resource_base_extensions(&extensions);
	return extensions.find(p_extension) != nullptr;
}

Error get_shown_resource_error(Error p_error, const String &p_path) {
	if (!is_specific_errors_enabled()) {
		return p_error; // A read-only path prefix returns ERR_FILE_NO_PERMISSION without them, too.
	}
	const String extension = p_path.get_extension().to_lower();
	if (extension == "pck") {
		return get_shown_pack_error(p_error);
	}
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE: {
			return get_saver_open_error(p_error, p_path, extension);
		}
		case ERR_FILE_DISK_FULL: {
			return get_saver_write_error(extension);
		}
		default: {
			return p_error;
		}
	}
}

Error get_shown_load_error(Error p_error, const String &p_path) {
	if (!is_specific_errors_enabled()) {
		return p_error;
	}
	const String extension = p_path.get_extension().to_lower();
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE: {
			return extension == "tres" || extension == "tscn" ? ERR_CANT_OPEN : ERR_FILE_CANT_OPEN;
		}
		case ERR_TOO_NEW: {
			return is_binary_resource(extension) ? ERR_FILE_EOF : ERR_FILE_UNRECOGNIZED;
		}
		default: {
			return p_error;
		}
	}
}

Error get_shown_pack_error(Error p_error) {
	if (!is_specific_errors_enabled()) {
		return p_error;
	}
	switch (p_error) {
		case ERR_FILE_IS_DIRECTORY:
		case ERR_FILE_NO_PERMISSION:
		case ERR_FILE_ALREADY_IN_USE:
		case ERR_FILE_DISK_FULL: {
			return ERR_CANT_CREATE;
		}
		case ERR_TOO_NEW: {
			return ERR_FILE_UNRECOGNIZED; // The base pack.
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
			return get_write_open_error(p_error);
		}
		case ERR_FILE_DISK_FULL: {
			return ERR_FILE_CANT_WRITE;
		}
		default: {
			return p_error;
		}
	}
}

Error get_shown_port_error(Error p_error) {
	return is_specific_errors_enabled() && p_error == ERR_PORT_IN_USE ? ERR_ALREADY_IN_USE : p_error;
}
