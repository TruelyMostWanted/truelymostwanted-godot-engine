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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_pack.h"
#include "core/io/pck_packer.h"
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

TEST_CASE("[Editor][GlobalClassScanner] A script with errors in its code still counts") {
	TemporaryProject project;
	project.write("broken.gd", "class_name ScanBroken\nextends Node2D\n\nfunc attack() -> void:\n\tvar damage: int = = 5\n\tif (\n");

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	CHECK(project.scan(names, found) == 1);
	CHECK(names.has("ScanBroken"));
	REQUIRE(ScriptServer::is_global_class("ScanBroken"));
	CHECK(ScriptServer::get_global_class_path("ScanBroken") == project.root.path_join("broken.gd"));
	CHECK(ScriptServer::get_global_class_base("ScanBroken") == StringName("Node2D"));
}

TEST_CASE("[Editor][GlobalClassScanner] Only a real class_name line gives a class") {
	TemporaryProject project;
	project.write("comment.gd", "# class_name ScanComment\nextends Node\n");
	project.write("text.gd", "extends Node\n\nvar text: String = \"class_name ScanText\"\n");
	project.write("multiline_text.gd", "extends Node\n\nvar text: String = \"\"\"\nclass_name ScanMultiline\n\"\"\"\n");
	project.write("similar.gd", "extends Node\n\nvar my_class_names: int = 1\nvar class_nam: int = 2\n");
	project.write("empty.gd", "");
	project.write("only_keyword.gd", "class_name");

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	CHECK(project.scan(names, found) == 6);
	CHECK(names.is_empty());
	CHECK(found.is_empty());
	LocalVector<StringName> known;
	ScriptServer::get_global_class_list(known);
	CHECK(known.is_empty());
}

TEST_CASE("[Editor][GlobalClassScanner] A class_name line is found wherever it may stand") {
	TemporaryProject project;
	project.write("no_newline.gd", "class_name ScanNoNewline");
	project.write("after_extends.gd", "extends Node\nclass_name ScanAfterExtends\n");
	project.write("windows_lines.gd", "@tool\r\nclass_name ScanWindowsLines\r\nextends Node\r\n");
	project.write("long_comment.gd", String("# A_long_comment before the class.\n").repeat(1000) + "class_name ScanLongComment\nextends Node\n");

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	CHECK(project.scan(names, found) == 4);
	CHECK(names.size() == 4);
	CHECK(found.size() == 4);
	CHECK(ScriptServer::is_global_class("ScanNoNewline"));
	CHECK(ScriptServer::is_global_class("ScanAfterExtends"));
	CHECK(ScriptServer::is_global_class("ScanWindowsLines"));
	CHECK(ScriptServer::is_global_class("ScanLongComment"));
}

TEST_CASE("[Editor][GlobalClassScanner] A script that lost its class_name line loses its class") {
	TemporaryProject project;
	project.write("lost.gd", "extends Node\n");
	ScriptServer::add_global_class("ScanLost", "Node", "GDScript", project.root.path_join("lost.gd"), false, false);

	HashSet<String> names;
	LocalVector<GlobalClassScanner::FoundClass> found;
	CHECK(project.scan(names, found) == 1);
	CHECK(names.is_empty());
	CHECK_FALSE(ScriptServer::is_global_class("ScanLost"));
}

// `res://` is the temporary project while this lives.
class TemporaryRun : public TemporaryProject {
	const String old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
	const String old_data_dir_name = TestProjectSettingsInternalsAccessor::project_data_dir_name();
	const Array old_class_list = ProjectSettings::get_singleton()->get_global_class_list();

public:
	const String cache_file = ".godot/global_script_class_cache.cfg";

	// Makes the classes of the cache file the known ones, as at the start of a run.
	void load_cache_file() {
		ProjectSettings::get_singleton()->set_global_class_list(Array());
		ProjectSettings::get_singleton()->refresh_global_class_list();
	}

	Dictionary find(const String &p_class) {
		const Array classes = ProjectSettings::get_singleton()->get_global_class_list();
		for (const Dictionary known : classes) {
			// A `Variant` with a StringName never equals one with a String.
			if (known["class"].to<StringName>() == StringName(p_class)) {
				return known;
			}
		}
		return Dictionary();
	}

	static String entry(const String &p_class, const String &p_language, const String &p_path, const String &p_icon = "") {
		return vformat("{\"base\": &\"Node\", \"class\": &\"%s\", \"icon\": \"%s\", \"is_abstract\": false, \"is_tool\": false, \"language\": &\"%s\", \"path\": \"%s\"}", p_class, p_icon, p_language, p_path);
	}

	TemporaryRun() {
		TestProjectSettingsInternalsAccessor::resource_path() = root;
		// Only set when a project is loaded, so it is empty in the unit tests and the cache file would not be found.
		TestProjectSettingsInternalsAccessor::project_data_dir_name() = ".godot";
		write("project.godot", "");
	}

	~TemporaryRun() {
		TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
		TestProjectSettingsInternalsAccessor::project_data_dir_name() = old_data_dir_name;
		ProjectSettings::get_singleton()->set_global_class_list(old_class_list);
	}
};

TEST_CASE("[Editor][GlobalClassScanner] A run replaces the list in memory and writes no file (REQ-3, REQ-4, REQ-5, REQ-11)") {
	TemporaryRun run;
	const String cache = "list=[" + run.entry("ScanMoved", "GDScript", "res://old_place.gd", "res://moved.svg") + ", " + run.entry("ScanOldName", "GDScript", "res://renamed.gd") + ", " + run.entry("ScanDeleted", "GDScript", "res://deleted.gd") + "]\n";
	run.write(run.cache_file, cache);
	run.write("units/new_place.gd", "class_name ScanMoved\nextends Node\n");
	run.write("renamed.gd", "class_name ScanNewName\nextends Node\n");
	run.load_cache_file();
	REQUIRE(ScriptServer::is_global_class("ScanDeleted"));

	GlobalClassScanner::update_classes_for_run(true);

	CHECK(ProjectSettings::get_singleton()->get_global_class_list().size() == 2);
	CHECK(run.find("ScanMoved")["path"] == "res://units/new_place.gd");
	CHECK(ScriptServer::get_global_class_path("ScanMoved") == "res://units/new_place.gd");
	CHECK(run.find("ScanNewName")["path"] == "res://renamed.gd");
	CHECK_FALSE(ScriptServer::is_global_class("ScanOldName"));
	CHECK_FALSE(ScriptServer::is_global_class("ScanDeleted"));

	// The icon is the one of the cache file, and empty for a class that the file does not know.
	CHECK(run.find("ScanMoved")["icon"] == "res://moved.svg");
	CHECK(run.find("ScanNewName")["icon"] == "");

	CHECK(FileAccess::get_file_as_string(run.root.path_join(run.cache_file)) == cache);
}

TEST_CASE("[Editor][GlobalClassScanner] A pack mounted during a run does not bring the old cache file back (REQ-3, REQ-4, REQ-10)") {
	TemporaryRun run;
	run.write(run.cache_file, "list=[" + run.entry("ScanMoved", "GDScript", "res://old_place.gd") + ", " + run.entry("ScanOldName", "GDScript", "res://renamed.gd") + "]\n");
	run.write("units/new_place.gd", "class_name ScanMoved\nextends Node\n");
	run.write("renamed.gd", "class_name ScanNewName\nextends Node\n");
	run.load_cache_file();
	GlobalClassScanner::update_classes_for_run(true);
	REQUIRE(run.find("ScanMoved")["path"] == "res://units/new_place.gd");

	// Added to `PackedData` directly: the settings of the unit tests are not a loaded project, so mounting would not refresh the list.
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data);
	const String plain_pack = TestUtils::get_temp_path("global_class_scanner_plain.pck");
	const String class_pack = TestUtils::get_temp_path("global_class_scanner_classes.pck");
	{
		PCKPacker packer;
		REQUIRE(packer.pck_start(plain_pack) == OK);
		REQUIRE(packer.add_file_from_buffer("res://extra.txt", String("Extra").to_utf8_buffer()) == OK);
		REQUIRE(packer.flush() == OK);
	}
	{
		const String cache = "list=[" + run.entry("ScanMoved", "GDScript", "res://extra/moved.gd") + ", " + run.entry("ScanExtra", "GDScript", "res://extra/extra.gd") + "]\n";
		PCKPacker packer;
		REQUIRE(packer.pck_start(class_pack) == OK);
		REQUIRE(packer.add_file_from_buffer("res://" + run.cache_file, cache.to_utf8_buffer()) == OK);
		REQUIRE(packer.flush() == OK);
	}

	// The first pack that a run mounts also adds the project folder, as the pack "res://".
	packed_data->add_pack_source(memnew(PackedSourceDirectory));
	CHECK(packed_data->add_pack("res://", false, 0) == OK);
	CHECK(packed_data->get_pack_of("res://project.godot") == "res://");
	CHECK(packed_data->get_pack_of("res://units/new_place.gd") == "res://");
	CHECK(packed_data->get_pack_of("res://" + run.cache_file) == "res://");

	// A pack without a cache file changes nothing.
	CHECK(packed_data->add_pack(plain_pack, true, 0) == OK);
	ProjectSettings::get_singleton()->refresh_global_class_list();
	CHECK(ProjectSettings::get_singleton()->get_global_class_list().size() == 2);
	CHECK(run.find("ScanMoved")["path"] == "res://units/new_place.gd");
	CHECK(ScriptServer::get_global_class_path("ScanMoved") == "res://units/new_place.gd");
	CHECK_FALSE(ScriptServer::is_global_class("ScanOldName"));

	// The cache file of a pack is merged as before.
	CHECK(packed_data->add_pack(class_pack, true, 0) == OK);
	ERR_PRINT_OFF; // The pack moves a class.
	ProjectSettings::get_singleton()->refresh_global_class_list();
	ERR_PRINT_ON;
	CHECK(run.find("ScanExtra")["path"] == "res://extra/extra.gd");
	CHECK(run.find("ScanMoved")["path"] == "res://extra/moved.gd");
	CHECK_FALSE(ScriptServer::is_global_class("ScanOldName"));

	// Without the pack, the class is at the place that the run has read, not at that of the last import.
	CHECK(packed_data->remove_pack(class_pack) == OK);
	ERR_PRINT_OFF;
	ProjectSettings::get_singleton()->refresh_global_class_list();
	ERR_PRINT_ON;
	CHECK(run.find("ScanMoved")["path"] == "res://units/new_place.gd");
	CHECK(ScriptServer::get_global_class_path("ScanMoved") == "res://units/new_place.gd");
	CHECK_FALSE(ScriptServer::is_global_class("ScanOldName"));

	CHECK(packed_data->remove_pack(plain_pack) == OK);
	CHECK(packed_data->remove_pack("res://") == OK);
	DirAccess::remove_absolute(plain_pack);
	DirAccess::remove_absolute(class_pack);
}

TEST_CASE("[Editor][GlobalClassScanner] Two classes that swap their inheritance are no error in a run") {
	TemporaryRun run;
	run.write("a.gd", "class_name ScanA\nextends ScanB\n");
	run.write("b.gd", "class_name ScanB\nextends Node\n");
	ScriptServer::add_global_class("ScanA", "Node", "GDScript", "res://a.gd", false, false);
	ScriptServer::add_global_class("ScanB", "ScanA", "GDScript", "res://b.gd", false, false);

	GlobalClassScanner::update_classes_for_run(true);

	REQUIRE(ScriptServer::is_global_class("ScanA"));
	CHECK(ScriptServer::get_global_class_base("ScanA") == StringName("ScanB"));
	CHECK(ScriptServer::get_global_class_base("ScanB") == StringName("Node"));
}

TEST_CASE("[Editor][GlobalClassScanner] A damaged cache file does not stop a run (REQ-13)") {
	TemporaryRun run;
	const String cache = "list=[{\"base\": &\"Node\", \"cla";
	run.write(run.cache_file, cache);
	run.write("player.gd", "class_name ScanPlayer\nextends Node\n");
	ERR_PRINT_OFF;
	run.load_cache_file();
	ERR_PRINT_ON;

	GlobalClassScanner::update_classes_for_run(true);

	CHECK(ProjectSettings::get_singleton()->get_global_class_list().size() == 1);
	CHECK(run.find("ScanPlayer")["path"] == "res://player.gd");
	CHECK(FileAccess::get_file_as_string(run.root.path_join(run.cache_file)) == cache);
}

TEST_CASE("[Editor][GlobalClassScanner] The classes of a C# project that is not built stay as long as their files exist (REQ-14)") {
	TemporaryRun run;
	run.write(run.cache_file, "list=[" + run.entry("ScanTank", "C#", "res://ScanTank.cs") + ", " + run.entry("ScanGone", "C#", "res://ScanGone.cs") + "]\n");
	run.write("ScanTank.cs", "// Not built.\n");
	run.load_cache_file();

	SUBCASE("Not built") {
		GlobalClassScanner::update_classes_for_run(true);
		CHECK(run.find("ScanTank")["path"] == "res://ScanTank.cs");
		CHECK(run.find("ScanTank")["language"].to<StringName>() == StringName("C#"));
		CHECK_FALSE(ScriptServer::is_global_class("ScanGone"));
	}

	SUBCASE("Built, and the build does not know the class") {
		GlobalClassScanner::update_classes_for_run(false);
		CHECK(ProjectSettings::get_singleton()->get_global_class_list().is_empty());
	}
}

} // namespace TestGlobalClassScanner

#endif // TOOLS_ENABLED && MODULE_GDSCRIPT_ENABLED
