/**************************************************************************/
/*  global_class_scanner.cpp                                              */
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

#include "global_class_scanner.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/file_access_pack.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"

// Returns false only if the GDScript file surely has no class name. That is much faster than asking the loaders and the parser.
// `true` can be a false alarm, for example for a comment. A file that cannot be read here is also left to the parser.
static bool _may_have_class_name(const String &p_path) {
	PackedData *packed_data = PackedData::get_singleton();
	if (packed_data && !packed_data->is_disabled() && packed_data->has_path(p_path)) {
		return true; // The file of the pack counts, not the one on the disk.
	}

	// The absolute path skips the check for upper and lower case of `res://` paths on Windows, which asks the disk once
	// per folder. The path comes from the folder list, so its case is right.
	Ref<FileAccess> file = FileAccess::open(ProjectSettings::get_singleton()->globalize_path(p_path), FileAccess::READ);
	if (file.is_null()) {
		return true;
	}
	const Vector<uint8_t> source = file->get_buffer(file->get_length());

	// Search the rare `_`, then compare the word around it.
	constexpr char KEYWORD[] = "class_name";
	constexpr int64_t KEYWORD_LENGTH = sizeof(KEYWORD) - 1;
	constexpr int64_t UNDERSCORE = 5;
	const uint8_t *data = source.ptr();
	const int64_t last = source.size() - KEYWORD_LENGTH; // Last place where the word fits.
	int64_t from = 0;
	while (from <= last) {
		const uint8_t *found = (const uint8_t *)memchr(data + from + UNDERSCORE, '_', last - from + 1);
		if (!found) {
			return false;
		}
		const int64_t start = found - data - UNDERSCORE;
		if (memcmp(data + start, KEYWORD, KEYWORD_LENGTH) == 0) {
			return true;
		}
		from = start + 1;
	}
	return false;
}

GlobalClassScanner::ScannedDirectory::~ScannedDirectory() {
	for (ScannedDirectory *dir : subdirs) {
		memdelete(dir);
	}
}

bool GlobalClassScanner::should_skip_directory(const String &p_path, bool p_warn_nested_project) {
	String project_data_path = ProjectSettings::get_singleton()->get_project_data_path();
	if (p_path == project_data_path || p_path.begins_with(project_data_path + "/")) {
		return true;
	}

	if (FileAccess::exists(p_path.path_join("project.godot"))) {
		// Skip if another project inside this.
		if (p_warn_nested_project) {
			WARN_PRINT_ONCE(vformat("Detected another project.godot at %s. The folder will be ignored.", p_path));
		}
		return true;
	}

	if (FileAccess::exists(p_path.path_join(".gdignore"))) {
		// Skip if a `.gdignore` file is inside this.
		return true;
	}

	return false;
}

int GlobalClassScanner::scan_directory(ScannedDirectory *p_dir, const Ref<DirAccess> &p_dir_access, bool p_warn_nested_project) {
	List<String> dirs;
	List<String> files;

	String cd = p_dir_access->get_current_dir();

	p_dir_access->list_dir_begin();
	while (true) {
		String f = p_dir_access->get_next();
		if (f.is_empty()) {
			break;
		}

		if (p_dir_access->current_is_hidden()) {
			continue;
		}

		if (p_dir_access->current_is_dir()) {
			if (f.begins_with(".")) { // Ignore special and . / ..
				continue;
			}

			if (should_skip_directory(cd.path_join(f), p_warn_nested_project)) {
				continue;
			}

			dirs.push_back(f);

		} else {
			files.push_back(f);
		}
	}

	p_dir_access->list_dir_end();

	dirs.sort_custom<FileNoCaseComparator>();
	files.sort_custom<FileNoCaseComparator>();

	int nb_files_total_scan = 0;

	for (const String &dir : dirs) {
		if (p_dir_access->change_dir(dir) == OK) {
			String d = p_dir_access->get_current_dir();

			if (d == cd || !d.begins_with(cd)) {
				p_dir_access->change_dir(cd); // Avoid recursion.
			} else {
				ScannedDirectory *sd = memnew(ScannedDirectory);
				sd->name = dir;
				sd->full_path = p_dir->full_path.path_join(sd->name);

				nb_files_total_scan += scan_directory(sd, p_dir_access, p_warn_nested_project);

				p_dir->subdirs.push_back(sd);

				p_dir_access->change_dir("..");
			}
		} else {
			ERR_PRINT("Cannot go into subdir '" + dir + "'.");
		}
	}

	p_dir->files = files;
	nb_files_total_scan += files.size();

	return nb_files_total_scan;
}

GlobalClassScanner::ScriptClassInfo GlobalClassScanner::read_script_class(const String &p_type, const String &p_path) {
	ScriptClassInfo info;
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		if (ScriptServer::get_language(i)->handles_global_class_type(p_type)) {
			info.name = ScriptServer::get_language(i)->get_global_class_name(p_path, &info.extends, &info.icon_path, &info.is_abstract, &info.is_tool);
			break;
		}
	}
	return info;
}

bool GlobalClassScanner::register_class(const String &p_search_path, const String &p_target_path, const String &p_type, const ScriptClassInfo &p_info) {
	ScriptServer::remove_global_class_by_path(p_search_path); // First remove, just in case it changed

	if (p_info.name.is_empty()) {
		return false;
	}

	String lang;
	for (int j = 0; j < ScriptServer::get_language_count(); j++) {
		if (ScriptServer::get_language(j)->handles_global_class_type(p_type)) {
			lang = ScriptServer::get_language(j)->get_name();
			break;
		}
	}
	if (lang.is_empty()) {
		return false; // No lang found that can handle this global class
	}

	ScriptServer::add_global_class(p_info.name, p_info.extends, lang, p_target_path, p_info.is_abstract, p_info.is_tool);
	return true;
}

int GlobalClassScanner::register_classes(const ScannedDirectory *p_dir, HashSet<String> &r_class_names, LocalVector<FoundClass> &r_found) {
	int script_count = 0;
	for (const ScannedDirectory *sub_dir : p_dir->subdirs) {
		script_count += register_classes(sub_dir, r_class_names, r_found);
	}

	for (const String &file : p_dir->files) {
		// Optimization to skip the ResourceLoader::get_resource_type for files
		// that are not scripts. Some loader get_resource_type methods read the file
		// which can be very slow on large projects.
		const String ext = file.get_extension().to_lower();
		bool is_script = false;
		for (int i = 0; i < ScriptServer::get_language_count(); i++) {
			if (ScriptServer::get_language(i)->get_extension() == ext) {
				is_script = true;
				break;
			}
		}
		if (!is_script) {
			continue;
		}

		const String path = p_dir->full_path.path_join(file);
		if (ext == "gd" && !_may_have_class_name(path)) {
			// `get_resource_type()` looks for an `.import` file next to each script. Together with the parser, that takes
			// most of the time in a project with many scripts.
			script_count++;
			ScriptServer::remove_global_class_by_path(path);
			continue;
		}

		const String type = ResourceLoader::get_resource_type(path);
		if (!ClassDB::is_parent_class(type, SNAME("Script"))) {
			continue;
		}

		script_count++;
		const ScriptClassInfo info = read_script_class(type, path);
		if (register_class(path, path, type, info)) {
			r_found.push_back({ path, info });
		}
		if (!info.name.is_empty()) {
			r_class_names.insert(info.name);
		}
	}
	return script_count;
}

bool GlobalClassScanner::remove_missing_classes(const HashSet<String> &p_existing_class_names) {
	LocalVector<StringName> global_classes;
	bool removed = false;
	ScriptServer::get_global_class_list(global_classes);
	for (const StringName &class_name : global_classes) {
		if (!p_existing_class_names.has(class_name)) {
			ScriptServer::remove_global_class(class_name);
			removed = true;
		}
	}
	return removed;
}

void GlobalClassScanner::update_classes_for_run(bool p_keep_csharp_classes) {
	const uint64_t start = OS::get_singleton()->get_ticks_msec();

	struct CSharpClass {
		StringName name;
		StringName base;
		String path;
		bool is_abstract = false;
		bool is_tool = false;
	};
	LocalVector<CSharpClass> csharp_classes;
	const StringName csharp = "C#";
	if (p_keep_csharp_classes) {
		LocalVector<StringName> known_classes;
		ScriptServer::get_global_class_list(known_classes);
		for (const StringName &name : known_classes) {
			const String path = ScriptServer::get_global_class_path(name);
			if (ScriptServer::get_global_class_language(name) == csharp && FileAccess::exists(path)) {
				csharp_classes.push_back({ name, ScriptServer::get_global_class_base(name), path, ScriptServer::is_global_class_abstract(name), ScriptServer::is_global_class_tool(name) });
			}
		}
	}

	// Start with an empty list: an old entry could look like cyclic inheritance next to a new one.
	ScriptServer::global_classes_clear();

	ScannedDirectory root;
	root.full_path = "res://";
	scan_directory(&root, DirAccess::create(DirAccess::ACCESS_RESOURCES), false);

	HashSet<String> class_names;
	LocalVector<FoundClass> found;
	const int script_count = register_classes(&root, class_names, found);

	int class_count = class_names.size();
	for (const CSharpClass &known : csharp_classes) {
		if (!ScriptServer::is_global_class(known.name)) {
			ScriptServer::add_global_class(known.name, known.base, csharp, known.path, known.is_abstract, known.is_tool);
			class_count++;
		}
	}

	ScriptServer::publish_global_classes();

	print_verbose(vformat("Global classes: %d in %d scripts, read in %d ms.", class_count, script_count, OS::get_singleton()->get_ticks_msec() - start));
}
