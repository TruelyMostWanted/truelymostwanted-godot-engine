/**************************************************************************/
/*  test_pck_package_editor_plugin.cpp                                    */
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

TEST_FORCE_LINK(test_pck_package_editor_plugin)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/pck_package.h"
#include "editor/export/pck_package_dock.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/inspector/pck_package_editor_plugin.h"
#include "tests/test_utils.h"

namespace TestPCKPackageEditorPlugin {

using Helper = PCKPackageEditorHelper;

static void write_file(const String &p_path, const String &p_content) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_content);
}

static Dictionary file_entry(const String &p_path, const String &p_source, bool p_encrypt = false) {
	Dictionary entry;
	entry["destination_path"] = p_path;
	entry["source"] = p_source;
	if (p_encrypt) {
		entry["encrypt"] = true;
	}
	return entry;
}

static String path_at(const Array &p_files, int p_index) {
	const Dictionary entry = p_files[p_index];
	return entry.get("destination_path", String());
}

TEST_CASE("[PCKPackageEditorHelper] to_destination_path") {
	CHECK(Helper::to_destination_path("res://icon.png") == "icon.png");
	CHECK(Helper::to_destination_path("res://levels/a/../b/level.tscn") == "levels/b/level.tscn");
	CHECK(Helper::to_destination_path("levels\\level.tscn") == "levels/level.tscn");
	CHECK(Helper::to_destination_path("/levels/level.tscn") == "levels/level.tscn");
	CHECK(Helper::to_destination_path("C:/project/assets/x.txt", "C:/project") == "assets/x.txt");
	CHECK(Helper::to_destination_path("C:/project/assets/x.txt", "C:/project/") == "assets/x.txt");
	// The root must match whole folders.
	CHECK(Helper::to_destination_path("C:/project2/x.txt", "C:/project") == "");

	CHECK(Helper::to_destination_path("") == "");
	CHECK(Helper::to_destination_path("res://") == "");
	CHECK(Helper::to_destination_path("res://levels/") == "");
	CHECK(Helper::to_destination_path("../outside.txt") == "");
	CHECK(Helper::to_destination_path("user://save.dat") == "");
	CHECK(Helper::to_destination_path("D:/other/x.txt") == "");
}

TEST_CASE("[PCKPackageEditorHelper] is_packable") {
	CHECK(Helper::is_packable("icon.png"));
	CHECK(Helper::is_packable("levels/level.tscn"));
	CHECK_FALSE(Helper::is_packable(""));
	CHECK_FALSE(Helper::is_packable("icon.png.import"));
	CHECK_FALSE(Helper::is_packable("player.gd.uid"));
	CHECK_FALSE(Helper::is_packable(".godot/imported/icon.png-123.ctex"));
	CHECK_FALSE(Helper::is_packable("levels/.hidden/x.txt"));
	CHECK_FALSE(Helper::is_packable(".gitignore"));
}

TEST_CASE("[PCKPackageEditorHelper] add_sources adds files and folders with relative target paths") {
	const String root = TestUtils::get_temp_path("pck_package_editor_add");
	if (DirAccess::dir_exists_absolute(root)) {
		Ref<DirAccess> da = DirAccess::open(root);
		REQUIRE(da.is_valid());
		da->erase_contents_recursive();
	}
	write_file(root.path_join("single.txt"), "single");
	write_file(root.path_join("assets/b.txt"), "b");
	write_file(root.path_join("assets/a.txt"), "a");
	write_file(root.path_join("assets/a.txt.import"), "[remap]");
	write_file(root.path_join("assets/a.txt.uid"), "uid://abc");
	write_file(root.path_join("assets/sub/c.txt"), "c");
	write_file(root.path_join("assets/.hidden/d.txt"), "d");

	const PackedStringArray collected = Helper::collect_files(root.path_join("assets"));
	CHECK(collected.size() == 5);

	int added = 0;
	Array files = Helper::add_sources(Array(), PackedStringArray({ root.path_join("single.txt"), root.path_join("assets") + "/" }), root, false, &added);
	CHECK(added == 4);
	REQUIRE(files.size() == 4);
	CHECK(path_at(files, 0) == "single.txt");
	// The files of a folder come first, by name, then its subfolders.
	CHECK(path_at(files, 1) == "assets/a.txt");
	CHECK(path_at(files, 2) == "assets/b.txt");
	CHECK(path_at(files, 3) == "assets/sub/c.txt");
	const Dictionary first = files[0];
	CHECK(String(first["source"]) == root.path_join("single.txt"));
	CHECK_FALSE(first.has("encrypt"));

	// Adding a target again replaces the entry in place.
	files = Helper::add_sources(files, PackedStringArray({ root.path_join("assets/b.txt") }), root, true, &added);
	CHECK(added == 1);
	REQUIRE(files.size() == 4);
	const Dictionary replaced = files[2];
	CHECK(String(replaced["destination_path"]) == "assets/b.txt");
	CHECK(bool(replaced["encrypt"]));

	// Only sidecars: nothing is added.
	Helper::add_sources(files, PackedStringArray({ root.path_join("assets/a.txt.import") }), root, false, &added);
	CHECK(added == 0);

	// The package accepts the result as its `files`.
	Ref<PCKPackage> package;
	package.instantiate();
	package->set("files", files);
	CHECK(package->get_file_count() == 4);
	CHECK(package->has_file("res://assets/sub/c.txt"));

	Ref<DirAccess> da = DirAccess::open(root);
	REQUIRE(da.is_valid());
	da->erase_contents_recursive();
}

TEST_CASE("[PCKPackageEditorHelper] Edits do not change their input") {
	Array files;
	files.push_back(file_entry("a.txt", "res://a.txt"));
	const Array result = Helper::set_encrypt(files, "a.txt", true);
	const Dictionary original = files[0];
	CHECK_FALSE(original.has("encrypt"));
	const Dictionary changed = result[0];
	CHECK(bool(changed["encrypt"]));
}

TEST_CASE("[PCKPackageEditorHelper] remove, rename and encrypt") {
	Array files;
	files.push_back(file_entry("a.txt", "res://a.txt"));
	files.push_back(file_entry("b.txt", "res://b.txt", true));
	files.push_back(file_entry("c.txt", "res://c.txt"));

	CHECK(Helper::find_file(files, "b.txt") == 1);
	CHECK(Helper::find_file(files, "missing.txt") == -1);

	const Array removed = Helper::remove_files(files, PackedStringArray({ "res://a.txt", "c.txt" }));
	REQUIRE(removed.size() == 1);
	CHECK(path_at(removed, 0) == "b.txt");
	CHECK(files.size() == 3);

	Error err = FAILED;
	Array renamed = Helper::rename_file(files, "b.txt", "res://data/b2.txt", &err);
	CHECK(err == OK);
	CHECK(path_at(renamed, 1) == "data/b2.txt");
	CHECK(path_at(files, 1) == "b.txt");
	const Dictionary renamed_entry = renamed[1];
	CHECK(bool(renamed_entry["encrypt"]));

	Helper::rename_file(files, "b.txt", "c.txt", &err);
	CHECK(err == ERR_ALREADY_EXISTS);
	Helper::rename_file(files, "missing.txt", "x.txt", &err);
	CHECK(err == ERR_DOES_NOT_EXIST);
	Helper::rename_file(files, "b.txt", "folder/", &err);
	CHECK(err == ERR_INVALID_PARAMETER);
	renamed = Helper::rename_file(files, "b.txt", "b.txt", &err);
	CHECK(err == OK);
	CHECK(path_at(renamed, 1) == "b.txt");

	const Array decrypted = Helper::set_encrypt(files, "b.txt", false);
	const Dictionary decrypted_entry = decrypted[1];
	CHECK_FALSE(decrypted_entry.has("encrypt"));
}

TEST_CASE("[PCKPackageEditorHelper] move_sources follows moved files") {
	Array files;
	files.push_back(file_entry("a.txt", "res://a.txt"));
	files.push_back(file_entry("b.txt", "res://b.txt"));
	Dictionary moves;
	moves["res://a.txt"] = "res://moved/a.txt";
	moves["res://other.txt"] = "res://x.txt";
	int moved = 0;
	const Array result = Helper::move_sources(files, moves, &moved);
	CHECK(moved == 1);
	const Dictionary first = result[0];
	const Dictionary second = result[1];
	CHECK(String(first["source"]) == "res://moved/a.txt");
	CHECK(String(first["destination_path"]) == "a.txt");
	CHECK(String(second["source"]) == "res://b.txt");
	const Dictionary original = files[0];
	CHECK(String(original["source"]) == "res://a.txt");
}

TEST_CASE("[PCKPackageEditorHelper] removals") {
	PackedStringArray removals = Helper::add_removals(PackedStringArray(), PackedStringArray({ "res://old/a.txt", "old/a.txt", "res://old/b.txt", "res://" }));
	REQUIRE(removals.size() == 2);
	CHECK(removals[0] == "old/a.txt");
	CHECK(removals[1] == "old/b.txt");

	removals = Helper::remove_removals(removals, PackedStringArray({ "res://old/a.txt" }));
	REQUIRE(removals.size() == 1);
	CHECK(removals[0] == "old/b.txt");

	Ref<PCKPackage> package;
	package.instantiate();
	package->set("removals", removals);
	const PackedStringArray stored = package->get("removals");
	CHECK(stored == removals);
}

TEST_CASE("[PCKPackageEditorHelper] set_source and add_sources below a folder") {
	Array files;
	files.push_back(file_entry("a.txt", "res://a.txt"));
	Dictionary data_entry;
	data_entry["destination_path"] = "data.bin";
	data_entry["data"] = Vector<uint8_t>();
	files.push_back(data_entry);

	const Array changed = Helper::set_source(files, "res://data.bin", "res://new.bin");
	const Dictionary replaced = changed[1];
	CHECK(String(replaced["source"]) == "res://new.bin");
	CHECK_FALSE(replaced.has("data"));
	CHECK(Helper::set_source(files, "res://missing.bin", "x").size() == 2);

	// A dropped file keeps its name and a dropped folder its name, below the folder.
	const String root = TestUtils::get_temp_path("pck_package_editor_prefix");
	write_file(root + "/dir/sub/one.txt", "1");
	write_file(root + "/single.txt", "2");
	int added = 0;
	Array result = Helper::add_sources(Array(), PackedStringArray({ root + "/dir" }), root + "/", false, &added, "dlc/");
	CHECK(added == 1);
	CHECK(path_at(result, 0) == "dlc/dir/sub/one.txt");
	result = Helper::add_sources(result, PackedStringArray({ root + "/single.txt" }), root + "/", false, &added, "dlc/");
	CHECK(path_at(result, 1) == "dlc/single.txt");
	DirAccess::remove_absolute(root + "/dir/sub/one.txt");
	DirAccess::remove_absolute(root + "/single.txt");
}

TEST_CASE("[PCKPackageEditorHelper] move_folder") {
	Array files;
	files.push_back(file_entry("maps/a.tscn", "res://a.tscn"));
	files.push_back(file_entry("maps/props/b.tscn", "res://b.tscn"));
	files.push_back(file_entry("audio/c.ogg", "res://c.ogg"));
	Error err = OK;

	Array moved = Helper::move_folder(files, "res://maps/", "levels/maps/", &err);
	CHECK(err == OK);
	CHECK(path_at(moved, 0) == "levels/maps/a.tscn");
	CHECK(path_at(moved, 1) == "levels/maps/props/b.tscn");
	CHECK(path_at(moved, 2) == "audio/c.ogg");

	// Into itself, and onto an existing file: unchanged.
	moved = Helper::move_folder(files, "maps/", "maps/props/maps/", &err);
	CHECK(err == ERR_INVALID_PARAMETER);
	CHECK(path_at(moved, 0) == "maps/a.tscn");
	Array clash = files.duplicate(true);
	clash.push_back(file_entry("audio/maps/a.tscn", "res://x.tscn"));
	moved = Helper::move_folder(clash, "maps/", "audio/maps/", &err);
	CHECK(err == ERR_ALREADY_EXISTS);
	CHECK(path_at(moved, 0) == "maps/a.tscn");
}

TEST_CASE("[SceneTree][PCKPackageTableGrid] shows the files of a folder, with or without subfolders") {
	PCKPackageTableGrid *grid = memnew(PCKPackageTableGrid);
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("destination_path", Variant::STRING);
	for (const char *path : { "res://a/one.txt", "res://a/b/two.txt", "res://c/three.txt" }) {
		Dictionary row;
		row["destination_path"] = path;
		table->add_row(row);
	}
	grid->set_table(table);
	CHECK(grid->get_shown_row_count() == 3);
	grid->set_folder("res://a/", true);
	CHECK(grid->get_shown_row_count() == 2);
	grid->set_folder("res://a/", false);
	CHECK(grid->get_shown_row_count() == 1);
	grid->set_filter_text("one");
	CHECK(grid->get_shown_row_count() == 1);
	grid->set_filter_text("two");
	CHECK(grid->get_shown_row_count() == 0);
	grid->set_filter_text("");
	grid->set_folder("", true);
	CHECK(grid->get_shown_row_count() == 3);
	memdelete(grid);
}

// Exposes the drawn column title.
class TitledPCKPackageTableGrid : public PCKPackageTableGrid {
public:
	using PCKPackageTableGrid::_get_column_title;
};

TEST_CASE("[SceneTree][PCKPackageTableGrid] column titles are the Inspector names of the columns") {
	EditorPropertyNameProcessor *names = EditorPropertyNameProcessor::get_singleton() ? nullptr : memnew(EditorPropertyNameProcessor);
	TitledPCKPackageTableGrid *grid = memnew(TitledPCKPackageTableGrid);
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("source_path", Variant::STRING);
	table->add_column("destination_path", Variant::STRING);
	table->add_column("encrypted", Variant::BOOL);
	grid->set_table(table);
	CHECK(grid->_get_column_title(0) == "Source Path");
	CHECK(grid->_get_column_title(1) == "Destination Path");
	CHECK(grid->_get_column_title(2) == "Encrypted");
	CHECK(table->get_column_name(0) == StringName("source_path"));
	memdelete(grid);
	if (names) {
		memdelete(names);
	}
}

} // namespace TestPCKPackageEditorPlugin

#endif // TOOLS_ENABLED
