/**************************************************************************/
/*  test_global_class_scanner.cpp                                         */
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

TEST_FORCE_LINK(test_global_class_scanner)

#include "modules/modules_enabled.gen.h" // For gdscript.

#if defined(TOOLS_ENABLED) && defined(MODULE_GDSCRIPT_ENABLED)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/script_language.h"
#include "editor/file_system/global_class_scanner.h"
#include "tests/test_utils.h"

namespace TestGlobalClassScanner {

// A small project in a temporary folder. The classes known before the test come back at the end.
class TemporaryProject {
	struct KnownClass {
		StringName name;
		StringName base;
		StringName language;
		String path;
		bool is_abstract = false;
		bool is_tool = false;
	};
	LocalVector<KnownClass> known_classes;

	void remove_folder() {
		Ref<DirAccess> dir = DirAccess::open(root);
		if (dir.is_valid()) {
			dir->erase_contents_recursive();
			DirAccess::remove_absolute(root);
		}
	}

public:
	const String root = TestUtils::get_temp_path("global_class_scanner");

	void write(const String &p_file, const String &p_text) {
		const String path = root.path_join(p_file);
		DirAccess::make_dir_recursive_absolute(path.get_base_dir());
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	}

	// Returns the number of scripts.
	int scan(HashSet<String> &r_class_names, LocalVector<GlobalClassScanner::FoundClass> &r_found) {
		GlobalClassScanner::ScannedDirectory tree;
		tree.full_path = root;
		GlobalClassScanner::scan_directory(&tree, DirAccess::open(root), false);
		return GlobalClassScanner::register_classes(&tree, r_class_names, r_found);
	}

	TemporaryProject() {
		LocalVector<StringName> names;
		ScriptServer::get_global_class_list(names);
		for (const StringName &name : names) {
			known_classes.push_back({ name, ScriptServer::get_global_class_base(name), ScriptServer::get_global_class_language(name), ScriptServer::get_global_class_path(name), ScriptServer::is_global_class_abstract(name), ScriptServer::is_global_class_tool(name) });
		}
		ScriptServer::global_classes_clear();
		remove_folder();
		DirAccess::make_dir_recursive_absolute(root);
	}

	~TemporaryProject() {
		ScriptServer::global_classes_clear();
		for (const KnownClass &known : known_classes) {
			ScriptServer::add_global_class(known.name, known.base, known.language, known.path, known.is_abstract, known.is_tool);
		}
		remove_folder();
	}
};

TEST_CASE("[Editor][GlobalClassScanner] Classes of addons count, ignored folders do not (REQ-8)") {
	TemporaryProject project;
	project.write("player.gd", "class_name ScanPlayer\nextends Node\n");
	project.write("no_class.gd", "extends Node\n");
	project.write("notes.txt", "class_name ScanNotes\n");
	project.write("addons/tool/tool.gd", "@tool\nclass_name ScanAddon\nextends Resource\n");
	project.write("ignored/.gdignore", "");
	project.write("ignored/deep/ignored.gd", "class_name ScanIgnored\n");
	project.write("other_project/project.godot", "");
	project.write("other_project/other.gd", "class_name ScanOtherProject\n");
	project.write(".hidden/hidden.gd", "class_name ScanHidden\n");

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	CHECK(project.scan(names, found) == 3);

	CHECK(names.size() == 2);
	CHECK(names.has("ScanPlayer"));
	CHECK(names.has("ScanAddon"));
	CHECK(found.size() == 2);

	REQUIRE(ScriptServer::is_global_class("ScanAddon"));
	CHECK(ScriptServer::get_global_class_path("ScanAddon") == project.root.path_join("addons/tool/tool.gd"));
	CHECK(ScriptServer::get_global_class_base("ScanAddon") == StringName("Resource"));
	CHECK(ScriptServer::is_global_class_tool("ScanAddon"));
	CHECK_FALSE(ScriptServer::is_global_class("ScanIgnored"));
	CHECK_FALSE(ScriptServer::is_global_class("ScanOtherProject"));
	CHECK_FALSE(ScriptServer::is_global_class("ScanHidden"));
}

TEST_CASE("[Editor][GlobalClassScanner] Of two files with one class name, the same file wins as in the editor (REQ-9)") {
	TemporaryProject project;

	SUBCASE("In one folder, the last file name wins, upper and lower case do not matter") {
		project.write("B.gd", "class_name ScanDouble\nextends Node\n");
		project.write("a.gd", "class_name ScanDouble\nextends Node\n");
		HashSet<String> names;
		LocalVector<GlobalClassScanner::FoundClass> found;
		project.scan(names, found);
		CHECK(names.size() == 1);
		REQUIRE(ScriptServer::is_global_class("ScanDouble"));
		CHECK(ScriptServer::get_global_class_path("ScanDouble") == project.root.path_join("B.gd"));
	}

	SUBCASE("A file wins against one in a subfolder") {
		project.write("a.gd", "class_name ScanDouble\nextends Node\n");
		project.write("z/z.gd", "class_name ScanDouble\nextends Node\n");
		HashSet<String> names;
		LocalVector<GlobalClassScanner::FoundClass> found;
		project.scan(names, found);
		REQUIRE(ScriptServer::is_global_class("ScanDouble"));
		CHECK(ScriptServer::get_global_class_path("ScanDouble") == project.root.path_join("a.gd"));
	}

	SUBCASE("The last subfolder wins, and the list from before does not matter") {
		project.write("a/x.gd", "class_name ScanDouble\nextends Node\n");
		project.write("b/x.gd", "class_name ScanDouble\nextends Node\n");
		ScriptServer::add_global_class("ScanDouble", "Node", "GDScript", project.root.path_join("a/x.gd"), false, false);
		HashSet<String> names;
		LocalVector<GlobalClassScanner::FoundClass> found;
		project.scan(names, found);
		REQUIRE(ScriptServer::is_global_class("ScanDouble"));
		CHECK(ScriptServer::get_global_class_path("ScanDouble") == project.root.path_join("b/x.gd"));
	}
}

TEST_CASE("[Editor][GlobalClassScanner] Classes that were not found leave the list") {
	TemporaryProject project;
	project.write("new.gd", "class_name ScanNew\nextends Node\n");
	ScriptServer::add_global_class("ScanOld", "Node", "GDScript", project.root.path_join("old.gd"), false, false);

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	project.scan(names, found);
	CHECK(GlobalClassScanner::remove_missing_classes(names));
	CHECK(ScriptServer::is_global_class("ScanNew"));
	CHECK_FALSE(ScriptServer::is_global_class("ScanOld"));
	CHECK_FALSE(GlobalClassScanner::remove_missing_classes(names));
}

} // namespace TestGlobalClassScanner

#endif // TOOLS_ENABLED && MODULE_GDSCRIPT_ENABLED
