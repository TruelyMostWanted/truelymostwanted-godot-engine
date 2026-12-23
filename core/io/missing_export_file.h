/**************************************************************************/
/*  missing_export_file.h                                                 */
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

#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"

class PackedData;

// Warns once per path when a script of an exported game reads a project file or folder the game does not have.
// Only the methods bound for scripts call it, the engine's own reads stay quiet.
class MissingExportFile {
public:
	// The paths that were reported already. Safe to use from several threads.
	class ReportedPaths {
		Mutex mutex;
		HashSet<String> paths;

	public:
		static constexpr int MAX_PATHS = 256;

		// True when `add()` would refuse the path: it is known, or the list is full.
		bool is_quiet(const String &p_path) const;
		// True only the first time a path is added, and never again once `MAX_PATHS` paths are known.
		bool add(const String &p_path);
	};

	// The `res://` path a script path ends up in (`uid://`, path prefixes), or an empty string for any other place.
	static String get_project_path(const String &p_path);
	// The warning for a `res://` path that is not in `p_packs`.
	static String get_message(const PackedData &p_packs, const String &p_path, bool p_folder);

	static void warn_file(const String &p_path);
	static void warn_folder(const String &p_path);

private:
	static void _warn(const String &p_path, bool p_folder);
};
