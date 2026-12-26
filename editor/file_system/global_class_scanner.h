/**************************************************************************/
/*  global_class_scanner.h                                                */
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

#include "core/io/dir_access.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// Finds the `class_name` of every script of a project and hands them to `ScriptServer`.
// It needs no `EditorFileSystem` and no `EditorNode`, so runs without the editor can use it too.
class GlobalClassScanner {
public:
	struct ScannedDirectory {
		String name;
		String full_path;
		Vector<ScannedDirectory *> subdirs;
		List<String> files;

		ScannedDirectory() = default;
		ScannedDirectory(const ScannedDirectory &) = delete;
		ScannedDirectory &operator=(const ScannedDirectory &) = delete;
		~ScannedDirectory();
	};

	struct ScriptClassInfo {
		String name;
		String extends;
		String icon_path;
		bool is_abstract = false;
		bool is_tool = false;
	};

	struct FoundClass {
		String path;
		ScriptClassInfo info;
	};

	// `p_warn_nested_project`: print a warning for a folder that is left out because it is a project of its own.
	static bool should_skip_directory(const String &p_path, bool p_warn_nested_project);
	// Reads the tree of folders and files below the current directory of `p_dir_access`. Returns the number of files.
	static int scan_directory(ScannedDirectory *p_dir, const Ref<DirAccess> &p_dir_access, bool p_warn_nested_project);

	static ScriptClassInfo read_script_class(const String &p_type, const String &p_path);
	// Replaces the class of the script at `p_search_path`. Returns false if the script has no class now.
	static bool register_class(const String &p_search_path, const String &p_target_path, const String &p_type, const ScriptClassInfo &p_info);
	// Registers the classes of all scripts of the tree, subfolders first: of two equal names, the last one wins.
	// Returns the number of scripts.
	static int register_classes(const ScannedDirectory *p_dir, HashSet<String> &r_class_names, LocalVector<FoundClass> &r_found);
	// Returns true if a class was removed.
	static bool remove_missing_classes(const HashSet<String> &p_existing_class_names);

	// For a run without the editor: replaces the classes of the cache file with those that the scripts of `res://` have now.
	// Only in memory, no file is written. `p_keep_csharp_classes`: the C# project is not built and cannot name its classes,
	// so those of the cache file stay as long as their files exist.
	static void update_classes_for_run(bool p_keep_csharp_classes);
};
