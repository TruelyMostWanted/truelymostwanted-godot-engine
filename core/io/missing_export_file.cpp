/**************************************************************************/
/*  missing_export_file.cpp                                               */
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

#include "missing_export_file.h"

#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_pack.h"
#include "core/io/path_prefix_server.h"
#include "core/io/resource_uid.h"
#include "core/variant/variant.h"

static MissingExportFile::ReportedPaths reported_paths;

bool MissingExportFile::ReportedPaths::is_quiet(const String &p_path) const {
	MutexLock lock(mutex);
	return paths.size() >= MAX_PATHS || paths.has(p_path);
}

bool MissingExportFile::ReportedPaths::add(const String &p_path) {
	MutexLock lock(mutex);
	if (paths.size() >= MAX_PATHS || paths.has(p_path)) {
		return false;
	}
	paths.insert(p_path);
	return true;
}

String MissingExportFile::get_project_path(const String &p_path) {
	String path = PathPrefixServer::get_singleton() ? PathPrefixServer::get_singleton()->resolve_engine_path(p_path) : p_path;
	path = ResourceUID::ensure_path_nocheck(path);
	return path.begins_with("res://") ? path.simplify_path() : String();
}

String MissingExportFile::get_message(const PackedData &p_packs, const String &p_path, bool p_folder) {
	const String other_spelling = p_packs.find_other_spelling(p_path, p_folder);
	if (!other_spelling.is_empty()) {
		String message = vformat("'%s' does not exist, but '%s' does. Upper and lower case must match in an export.", p_path, other_spelling);
		// The other spelling alone does not open either: the pack holds only its converted copy.
		if (!p_folder && p_packs.get_converted_type(other_spelling) != PackedData::CONVERTED_NONE) {
			message += " It was converted for the export, its original is not included. Use load().";
		}
		return message;
	}
	if (p_folder) {
		return vformat("The folder '%s' is not in this exported project or a loaded pack. Check the filters in Project > Export > Resources.", p_path);
	}

	switch (p_packs.get_converted_type(p_path)) {
		case PackedData::CONVERTED_IMPORT:
			return vformat("'%s' was converted for the export, its original is not included. Use load(), or choose \"Keep File (exported as is)\" in the Import dock.", p_path);
		case PackedData::CONVERTED_REMAP:
			// Scripts and scenes have no Import dock.
			return vformat("'%s' was converted for the export, its original is not included. Use load().", p_path);
		case PackedData::CONVERTED_NONE:
			break;
	}

	const String extension = p_path.get_extension();
	const String filter = extension.is_empty() ? p_path.get_file() : "*." + extension;
	return vformat("'%s' is not in this exported project or a loaded pack. Add it to the filters for non-resource files in Project > Export > Resources, for example \"%s\".", p_path, filter);
}

void MissingExportFile::warn_file(const String &p_path) {
	_warn(p_path, false);
}

void MissingExportFile::warn_folder(const String &p_path) {
	_warn(p_path, true);
}

void MissingExportFile::_warn(const String &p_path, bool p_folder) {
	const PackedData *packs = PackedData::get_singleton();
	if (!packs || packs->is_disabled() || !packs->has_main_pack()) {
		return; // Not an exported game: the whole project folder is readable.
	}
	const String path = get_project_path(p_path);
	// The list first: a file that is read every frame must not be looked for on the disk each time.
	if (path.is_empty() || reported_paths.is_quiet(path)) {
		return;
	}
	// A file that is there but can't be read (wrong key, broken data) is not missing.
	if (p_folder ? DirAccess::dir_exists_absolute(path) : FileAccess::exists(path)) {
		return;
	}
	if (!reported_paths.add(path)) {
		return;
	}
	WARN_PRINT(get_message(*packs, path, p_folder));
}
