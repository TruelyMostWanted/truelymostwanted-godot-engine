/**************************************************************************/
/*  test_pck_package_server.cpp                                           */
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

TEST_FORCE_LINK(test_pck_package_server)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_pack.h"
#include "core/io/files_manifest_server.h"
#include "core/io/pck_mount_result.h"
#include "core/io/pck_package_server.h"
#include "core/io/pck_packer.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestPCKPackageServer {

static const String KEY_A = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
static const String KEY_B = "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100";

static PackedByteArray _bytes(const String &p_text) {
	return p_text.to_utf8_buffer();
}

static String _text(const PackedByteArray &p_data) {
	return String::utf8((const char *)p_data.ptr(), p_data.size());
}

// Writes a pack with PCKPacker. `p_files` maps target paths to text content.
static void _write_pack(const String &p_path, const Dictionary &p_files, const String &p_key = String(), bool p_encrypt = false) {
	PCKPacker packer;
	const String key = p_key.is_empty() ? String("0000000000000000000000000000000000000000000000000000000000000000") : p_key;
	REQUIRE(packer.pck_start(p_path, 32, key, p_encrypt) == OK);
	for (const KeyValue<Variant, Variant> &kv : p_files) {
		REQUIRE(packer.add_file_from_buffer(kv.key, _bytes(kv.value), p_encrypt) == OK);
	}
	REQUIRE(packer.flush() == OK);
}

TEST_CASE("[PCKPackageServer] Open, list, read and verify without mounting") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	REQUIRE(server);
	const String pack_path = TestUtils::get_temp_path("pck_package_open.pck");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["sub/b.txt"] = "Beta";
	_write_pack(pack_path, files);

	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());
	CHECK(package->get_pack_path() == pack_path);
	CHECK(package->get_format_version() == PACK_FORMAT_VERSION);
	CHECK_FALSE(package->get_engine_version().is_empty());
	CHECK(package->get_alignment() >= 32);
	CHECK_FALSE(package->is_encrypted_directory());
	CHECK(package->get_file_count() == 2);
	CHECK(package->get_file_paths() == PackedStringArray({ "res://a.txt", "res://sub/b.txt" }));
	CHECK(package->has_file("res://sub/b.txt"));
	CHECK(package->has_file("sub/b.txt"));

	const TypedArray<PCKPackageEntry> entries = package->get_entries();
	REQUIRE(entries.size() == 2);
	const Ref<PCKPackageEntry> first = entries[0];
	REQUIRE(first.is_valid());
	CHECK(first->get_destination_path() == "res://a.txt");
	CHECK(first->get_size() == 5);
	CHECK(first->get_md5() == String("Alpha").md5_text());
	CHECK_FALSE(first->is_encrypted());
	CHECK_FALSE(first->is_pending());
	CHECK(first->get_source_type() == PCKPackage::SOURCE_PACK);

	CHECK(_text(server->read_file(package, "res://a.txt")) == "Alpha");
	CHECK(_text(server->read_file(package, "sub/b.txt")) == "Beta");
	CHECK(server->verify(package) == OK);
	CHECK_FALSE(server->is_mounted(pack_path));
	CHECK_FALSE(FileAccess::exists("res://sub/b.txt"));

	ERR_PRINT_OFF;
	CHECK(server->read_file(package, "res://missing.txt").is_empty());
	CHECK(server->open(TestUtils::get_temp_path("pck_package_missing.pck")).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[PCKPackageServer] Edit in memory and build") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_package_edit.pck");
	const String built_path = TestUtils::get_temp_path("pck_package_edit_built.pck");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["sub/b.txt"] = "Beta";
	_write_pack(pack_path, files);

	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());
	CHECK(package->add_file_from_buffer("res://c.txt", _bytes("Gamma")) == OK);
	CHECK(package->remove_file("res://a.txt") == OK);
	CHECK(package->rename_file("res://sub/b.txt", "res://sub/b2.txt") == OK);
	CHECK(package->add_removal("res://old.txt") == OK);
	ERR_PRINT_OFF;
	CHECK(package->remove_file("res://a.txt") == ERR_DOES_NOT_EXIST);
	CHECK(package->rename_file("res://c.txt", "res://sub/b2.txt") == ERR_ALREADY_EXISTS);
	ERR_PRINT_ON;
	CHECK(_text(server->read_file(package, "res://c.txt")) == "Gamma");
	CHECK(package->get_file_paths() == PackedStringArray({ "res://c.txt", "res://sub/b2.txt" }));

	CHECK(server->build(package, built_path) == OK);
	Ref<PCKPackage> built = server->open(built_path);
	REQUIRE(built.is_valid());
	CHECK(built->get_file_paths() == PackedStringArray({ "res://c.txt", "res://sub/b2.txt" }));
	CHECK(built->get_file_count() == 3); // Including the removal entry.
	CHECK(_text(server->read_file(built, "res://sub/b2.txt")) == "Beta");
	CHECK(_text(server->read_file(built, "res://c.txt")) == "Gamma");
	CHECK(server->verify(built) == OK);

	// Building over the pack of the package replaces it and re-reads it.
	CHECK(built->add_file_from_buffer("res://d.txt", _bytes("Delta")) == OK);
	CHECK(server->build(built, built_path) == OK);
	CHECK(built->get_pack_path() == built_path);
	const Ref<PCKPackageEntry> rebuilt_first = built->get_entries()[0];
	REQUIRE(rebuilt_first.is_valid());
	CHECK_FALSE(rebuilt_first->is_pending());
	CHECK(_text(server->read_file(built, "res://d.txt")) == "Delta");
	CHECK(_text(server->read_file(built, "res://c.txt")) == "Gamma");

	// A new package is an empty pack.
	Ref<PCKPackage> empty;
	empty.instantiate();
	CHECK(empty->get_file_count() == 0);
	CHECK(empty->add_file_from_buffer("x.txt", _bytes("X")) == OK);
	CHECK(server->build(empty, TestUtils::get_temp_path("pck_package_new.pck")) == OK);
	CHECK(server->open(TestUtils::get_temp_path("pck_package_new.pck"))->get_file_count() == 1);
}

TEST_CASE("[PCKPackageServer] A rebuild in place that fails keeps the old pack") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	TestFailedSaves::check_failed_save("pck_package_failed_base.pck", [&](const String &p_path) {
		Ref<PCKPackage> package;
		package.instantiate();
		package->set_base_pack(p_path);
		CHECK(package->add_file_from_buffer("res://new.txt", _bytes("New")) == OK);
		return server->build(package, p_path);
	});

	const String pack_path = TestUtils::get_temp_path("pck_package_failed.pck");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["sub/b.txt"] = "Beta";
	_write_pack(pack_path, files);
	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());
	CHECK(package->add_file_from_buffer("res://c.txt", _bytes("Gamma")) == OK);

#ifdef WINDOWS_ENABLED
	// Windows does not move a file that is open.
	const String temp = pack_path + ".tmp";
	TestFailedSaves::store_text(temp, "");
	{
		const Ref<FileAccess> holder = FileAccess::open(temp, FileAccess::READ);
		REQUIRE(holder.is_valid());
		ERR_PRINT_OFF;
		CHECK(server->build(package, pack_path) != OK);
		ERR_PRINT_ON;
	}
	if (FileAccess::exists(temp)) { // Nobody can delete it while it is held.
		DirAccess::remove_absolute(temp);
	}
	const Ref<PCKPackage> old = server->open(pack_path);
	REQUIRE(old.is_valid());
	CHECK(old->get_file_paths() == PackedStringArray({ "res://a.txt", "res://sub/b.txt" }));
	CHECK(_text(server->read_file(old, "res://a.txt")) == "Alpha");
	CHECK(server->verify(old) == OK);
	// The package keeps its edits and still reads the old file.
	CHECK(_text(server->read_file(package, "res://sub/b.txt")) == "Beta");
#endif

	CHECK(server->build(package, pack_path) == OK);
	CHECK_FALSE(FileAccess::exists(pack_path + ".tmp"));
	CHECK(package->get_file_paths() == PackedStringArray({ "res://a.txt", "res://sub/b.txt", "res://c.txt" }));
	CHECK(_text(server->read_file(package, "res://sub/b.txt")) == "Beta");
	CHECK(_text(server->read_file(package, "res://c.txt")) == "Gamma");
	DirAccess::remove_absolute(pack_path);
}

TEST_CASE("[PCKPackageServer] Encrypted packs") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_package_encrypted.pck");
	Dictionary files;
	files["secret.txt"] = "Hidden";
	_write_pack(pack_path, files, KEY_A, true);

	Ref<PCKPackage> package = server->open(pack_path, KEY_A);
	REQUIRE(package.is_valid());
	CHECK(package->is_encrypted_directory());
	const Ref<PCKPackageEntry> secret_entry = package->get_entries()[0];
	REQUIRE(secret_entry.is_valid());
	CHECK(secret_entry->is_encrypted());
	CHECK(_text(server->read_file(package, "res://secret.txt")) == "Hidden");
	CHECK(server->verify(package) == OK);

	ERR_PRINT_OFF;
	CHECK(server->open(pack_path, KEY_B).is_null());
	CHECK(server->open(pack_path, "not a key").is_null());
	ERR_PRINT_ON;

	// Rebuild with another key: the files stay encrypted.
	const String rekeyed_path = TestUtils::get_temp_path("pck_package_rekeyed.pck");
	CHECK(server->build(package, rekeyed_path, KEY_B) == OK);
	Ref<PCKPackage> rekeyed = server->open(rekeyed_path, KEY_B);
	REQUIRE(rekeyed.is_valid());
	CHECK(_text(server->read_file(rekeyed, "res://secret.txt")) == "Hidden");

	// Only the files encrypted, not the directory: the directory opens, the wrong key fails on read.
	const String files_only_path = TestUtils::get_temp_path("pck_package_files_only.pck");
	PCKPacker packer;
	REQUIRE(packer.pck_start(files_only_path, 32, KEY_A, false) == OK);
	REQUIRE(packer.add_file_from_buffer("secret.txt", _bytes("Hidden"), true) == OK);
	REQUIRE(packer.flush() == OK);
	Ref<PCKPackage> wrong = server->open(files_only_path, KEY_B);
	REQUIRE(wrong.is_valid());
	ERR_PRINT_OFF;
	CHECK(server->read_file(wrong, "res://secret.txt").is_empty());
	CHECK(server->verify(wrong) != OK);
	ERR_PRINT_ON;
}

// An empty folder for extraction tests.
static String _clean_dir(const String &p_name) {
	const String dir = TestUtils::get_temp_path(p_name);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

TEST_CASE("[PCKPackageServer] Extract skips engine files and reports not editable files") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_extract_engine.pck");
	const String out = _clean_dir("pck_extract_engine_out");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["sub/b.txt"] = "Beta";
	files["art/icon.png"] = "PNG";
	files["art/icon.png.import"] = "[remap]\n";
	files["art/orphan.png.import"] = "[remap]\n";
	files[".godot/imported/icon.png-123.ctex"] = "CTEX";
	files["level.tscn.remap"] = "[remap]\npath=\"res://.godot/exported/level.scn\"\n";
	files["project.binary"] = "BIN";
	_write_pack(pack_path, files);
	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());

	Ref<PCKExtractResult> result = server->extract(package, out);
	REQUIRE(result.is_valid());
	CHECK(result->is_ok());
	CHECK(result->get_errors().is_empty());
	CHECK(result->get_written() == PackedStringArray({ out.path_join("a.txt"), out.path_join("sub/b.txt"), out.path_join("art/icon.png"), out.path_join("art/icon.png.import") }));
	CHECK(result->get_skipped() == PackedStringArray({ "res://art/orphan.png.import", "res://.godot/imported/icon.png-123.ctex" }));
	CHECK(result->get_not_editable() == PackedStringArray({ "res://level.tscn", "res://project.binary" }));
	CHECK(result->get_renamed().is_empty());
	CHECK(FileAccess::get_file_as_string(out.path_join("sub/b.txt")) == "Beta");
	CHECK_FALSE(FileAccess::exists(out.path_join("level.tscn.remap")));
	CHECK_FALSE(DirAccess::exists(out.path_join(".godot")));

	// Without the engine file rules, everything is written as it is.
	const String raw_out = _clean_dir("pck_extract_engine_raw_out");
	Ref<PCKExtractResult> raw = server->extract(package, raw_out, PackedStringArray(), PCKPackageServer::EXTRACT_SKIP, false);
	CHECK(raw->is_ok());
	CHECK(raw->get_written().size() == 8);
	CHECK(FileAccess::get_file_as_string(raw_out.path_join(".godot/imported/icon.png-123.ctex")) == "CTEX");

	ERR_PRINT_OFF;
	Ref<PCKPackage> null_package;
	CHECK(server->extract(null_package, out)->get_error() == ERR_INVALID_PARAMETER);
	CHECK(server->extract(package, "")->get_error() == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[PCKPackageServer] Extract progress signal") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_extract_progress.pck");
	const String out = _clean_dir("pck_extract_progress_out");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["b.txt"] = "Beta";
	_write_pack(pack_path, files);
	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());

	SIGNAL_WATCH(server, "extract_progress");
	CHECK(server->extract(package, out)->is_ok());
	SIGNAL_CHECK("extract_progress", Array({ Array({ "res://a.txt", 1, 2 }), Array({ "res://b.txt", 2, 2 }) }));
	SIGNAL_UNWATCH(server, "extract_progress");
}

TEST_CASE("[PCKPackageServer] Extract filters and conflict policies") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_extract_policy.pck");
	const String out = _clean_dir("pck_extract_policy_out");
	Dictionary files;
	files["a.txt"] = "Alpha";
	files["sub/b.txt"] = "Beta";
	files["sub/c.json"] = "{}";
	files["img.png"] = "PNG";
	files["img.png.import"] = "[remap]\n";
	_write_pack(pack_path, files);
	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());

	// Filters: folders, patterns and paths with or without `res://`.
	CHECK(server->extract(package, out, PackedStringArray({ "res://sub/" }))->get_written() == PackedStringArray({ out.path_join("sub/b.txt"), out.path_join("sub/c.json") }));
	CHECK(server->extract(package, out, PackedStringArray({ "*.txt" }), PCKPackageServer::EXTRACT_OVERWRITE)->get_written() == PackedStringArray({ out.path_join("a.txt"), out.path_join("sub/b.txt") }));
	CHECK(server->extract(package, out, PackedStringArray({ "img.png" }))->get_written() == PackedStringArray({ out.path_join("img.png"), out.path_join("img.png.import") }));

	// Skip: existing files stay, and sidecars follow their source.
	{
		Ref<FileAccess> f = FileAccess::open(out.path_join("a.txt"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("Edited");
	}
	Ref<PCKExtractResult> skipped = server->extract(package, out);
	CHECK(skipped->is_ok());
	CHECK(skipped->get_written().is_empty());
	CHECK(skipped->get_skipped().size() == 5);
	CHECK(FileAccess::get_file_as_string(out.path_join("a.txt")) == "Edited");

	// Overwrite.
	Ref<PCKExtractResult> overwritten = server->extract(package, out, PackedStringArray({ "a.txt" }), PCKPackageServer::EXTRACT_OVERWRITE);
	CHECK(overwritten->get_written() == PackedStringArray({ out.path_join("a.txt") }));
	CHECK(FileAccess::get_file_as_string(out.path_join("a.txt")) == "Alpha");

	// Rename: the sidecar gets the new name of its source.
	Ref<PCKExtractResult> renamed = server->extract(package, out, PackedStringArray({ "a.txt", "img.png" }), PCKPackageServer::EXTRACT_RENAME);
	CHECK(renamed->is_ok());
	CHECK(renamed->get_written() == PackedStringArray({ out.path_join("a_2.txt"), out.path_join("img_2.png"), out.path_join("img_2.png.import") }));
	const Dictionary renamed_map = renamed->get_renamed();
	CHECK(String(renamed_map["res://a.txt"]) == out.path_join("a_2.txt"));
	CHECK(String(renamed_map["res://img.png.import"]) == out.path_join("img_2.png.import"));
	CHECK(FileAccess::get_file_as_string(out.path_join("a_2.txt")) == "Alpha");

	// A second rename picks the next free name.
	CHECK(server->extract(package, out, PackedStringArray({ "a.txt" }), PCKPackageServer::EXTRACT_RENAME)->get_written() == PackedStringArray({ out.path_join("a_3.txt") }));
}

TEST_CASE("[PCKPackageServer] Extract keeps free UIDs and drops colliding ones") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	ResourceUID *uids = ResourceUID::get_singleton();
	REQUIRE(uids);
	const String pack_path = TestUtils::get_temp_path("pck_extract_uid.pck");
	const String out = _clean_dir("pck_extract_uid_out");

	const ResourceUID::ID taken_script = uids->create_id();
	const ResourceUID::ID taken_resource = uids->create_id();
	const ResourceUID::ID free_script = uids->create_id();
	uids->add_id(taken_script, "res://some/other_script.gd");
	uids->add_id(taken_resource, "res://some/other_resource.tres");
	const String taken_script_text = uids->id_to_text(taken_script);
	const String taken_resource_text = uids->id_to_text(taken_resource);
	const String free_script_text = uids->id_to_text(free_script);

	Dictionary files;
	files["taken.gd"] = "extends Node";
	files["taken.gd.uid"] = taken_script_text + "\n";
	files["free.gd"] = "extends Node";
	files["free.gd.uid"] = free_script_text + "\n";
	files["data.tres"] = "[gd_resource type=\"Resource\" format=3 uid=\"" + taken_resource_text + "\"]\n\n[resource]\n";
	_write_pack(pack_path, files);
	Ref<PCKPackage> package = server->open(pack_path);
	REQUIRE(package.is_valid());

	Ref<PCKExtractResult> result = server->extract(package, out);
	CHECK(result->is_ok());
	CHECK(result->get_dropped_uids() == PackedStringArray({ taken_script_text, taken_resource_text }));
	CHECK(FileAccess::exists(out.path_join("taken.gd")));
	CHECK_FALSE(FileAccess::exists(out.path_join("taken.gd.uid")));
	CHECK(result->get_skipped() == PackedStringArray({ "res://taken.gd.uid" }));
	CHECK(FileAccess::get_file_as_string(out.path_join("free.gd.uid")).strip_edges() == free_script_text);
	CHECK(FileAccess::get_file_as_string(out.path_join("data.tres")) == "[gd_resource type=\"Resource\" format=3]\n\n[resource]\n");

	// Kept UIDs are registered at once.
	CHECK(uids->has_id(free_script));
	CHECK(uids->get_id_path(free_script) == ProjectSettings::get_singleton()->localize_path(out.path_join("free.gd")));

	// Extracting again to the same place keeps the UID: it already belongs to that file.
	Ref<PCKExtractResult> again = server->extract(package, out, PackedStringArray({ "free.gd" }), PCKPackageServer::EXTRACT_OVERWRITE);
	CHECK(again->get_dropped_uids().is_empty());
	CHECK(again->get_written().has(out.path_join("free.gd.uid")));

	uids->remove_id(taken_script);
	uids->remove_id(taken_resource);
	uids->remove_id(free_script);
}

static String last_unmounted_path;
static Ref<PCKMountResult> last_unmounted;
static PackedStringArray last_reloaded;

static void _on_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	last_unmounted_path = p_path;
	last_unmounted = p_result;
}

static void _on_reloaded(const PackedStringArray &p_paths) {
	last_reloaded = p_paths;
}

TEST_CASE("[PCKPackageServer] Mount, pack of a file, unmount") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data);
	const String first_path = TestUtils::get_temp_path("pck_package_first.pck");
	const String second_path = TestUtils::get_temp_path("pck_package_second.pck");
	Dictionary first_files;
	first_files["pck_package_test/shared.txt"] = "First";
	first_files["pck_package_test/only_first.txt"] = "Only first";
	_write_pack(first_path, first_files);
	Dictionary second_files;
	second_files["pck_package_test/shared.txt"] = "Second";
	second_files["pck_package_test/only_second.txt"] = "Only second";
	_write_pack(second_path, second_files);

	// Mounted through PackedData directly: `mount()` goes through ProjectSettings, which switches
	// the default `res://` directory access for the whole test run.
	REQUIRE(packed_data->add_pack(first_path, true, 0) == OK);
	REQUIRE(packed_data->add_pack(second_path, true, 0) == OK);
	CHECK(server->is_mounted(first_path));
	CHECK(server->is_mounted(second_path));
	CHECK_FALSE(server->is_main_pack(second_path));
	CHECK(server->get_mounted_packs().has(first_path));
	CHECK(server->get_mounted_packs().has(second_path));
	CHECK(server->get_providing_pack("res://pck_package_test/shared.txt") == second_path);
	CHECK(server->get_providing_pack("res://pck_package_test/only_first.txt") == first_path);
	CHECK(server->get_providing_pack("res://pck_package_test/missing.txt").is_empty());
	CHECK(FileAccess::get_file_as_string("res://pck_package_test/shared.txt") == "Second");

	// A mounted pack can't be overwritten.
	Ref<PCKPackage> package = server->open(second_path);
	REQUIRE(package.is_valid());
	ERR_PRINT_OFF;
	CHECK(server->build(package, second_path) == ERR_BUSY);
	ERR_PRINT_ON;

	last_unmounted_path = String();
	last_unmounted = Ref<PCKMountResult>();
	server->connect("pack_unmounted", callable_mp_static(&_on_unmounted));
	CHECK(server->unmount(second_path) == OK);
	server->disconnect("pack_unmounted", callable_mp_static(&_on_unmounted));
	CHECK(last_unmounted_path == second_path);
	REQUIRE(last_unmounted.is_valid());
	CHECK(last_unmounted->get_path() == second_path);
	CHECK(last_unmounted->get_file_count() == 2);
	CHECK(last_unmounted->get_removed_files() == PackedStringArray({ "res://pck_package_test/only_second.txt" }));
	CHECK(last_unmounted->get_restored_files() == PackedStringArray({ "res://pck_package_test/shared.txt" }));
	last_unmounted = Ref<PCKMountResult>();

	CHECK_FALSE(server->is_mounted(second_path));
	CHECK(server->is_mounted(first_path));
	CHECK_FALSE(FileAccess::exists("res://pck_package_test/only_second.txt"));
	CHECK(FileAccess::exists("res://pck_package_test/only_first.txt"));
	CHECK(server->get_providing_pack("res://pck_package_test/shared.txt") == first_path);
	CHECK(FileAccess::get_file_as_string("res://pck_package_test/shared.txt") == "First");

	ERR_PRINT_OFF;
	CHECK(server->unmount(second_path) == ERR_DOES_NOT_EXIST);
	CHECK(server->unmount("res://") == ERR_DOES_NOT_EXIST);
	ERR_PRINT_ON;

	// Main packs stay.
	packed_data->mark_main_pack(first_path);
	CHECK(server->is_main_pack(first_path));
	ERR_PRINT_OFF;
	CHECK(server->unmount(first_path) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;

	CHECK(packed_data->remove_pack(first_path) == OK);
	CHECK_FALSE(server->is_mounted(first_path));
	CHECK_FALSE(FileAccess::exists("res://pck_package_test/only_first.txt"));
}

TEST_CASE("[PCKMountResult] add_pack and remove_pack list added, replaced, removed and restored files") {
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data);
	const String first_path = TestUtils::get_temp_path("pck_mount_first.pck");
	const String second_path = TestUtils::get_temp_path("pck_mount_second.pck");
	const String third_path = TestUtils::get_temp_path("pck_mount_third.pck");
	Dictionary first_files;
	first_files["pck_mount_test/shared.txt"] = "First";
	first_files["pck_mount_test/only_first.txt"] = "Only first";
	_write_pack(first_path, first_files);
	Dictionary second_files;
	second_files["pck_mount_test/shared.txt"] = "Second";
	second_files["pck_mount_test/only_second.txt"] = "Only second";
	_write_pack(second_path, second_files);
	Dictionary third_files;
	third_files["pck_mount_test/shared.txt"] = "Third";
	_write_pack(third_path, third_files);

	PackChanges first;
	REQUIRE(packed_data->add_pack(first_path, true, 0, Vector<uint8_t>(), &first) == OK);
	CHECK(first.file_count == 2);
	CHECK(first.added.size() == 2);
	CHECK(first.replaced.is_empty());
	CHECK(first.added.has("res://pck_mount_test/shared.txt"));
	CHECK(first.added.has("res://pck_mount_test/only_first.txt"));

	PackChanges second;
	REQUIRE(packed_data->add_pack(second_path, true, 0, Vector<uint8_t>(), &second) == OK);
	CHECK(second.file_count == 2);
	CHECK(second.added == Vector<String>({ "res://pck_mount_test/only_second.txt" }));
	CHECK(second.replaced == Vector<String>({ "res://pck_mount_test/shared.txt" }));

	// Without `replace_files` the pack lists the file but does not replace it.
	PackChanges third;
	REQUIRE(packed_data->add_pack(third_path, false, 0, Vector<uint8_t>(), &third) == OK);
	CHECK(third.file_count == 1);
	CHECK(third.added.is_empty());
	CHECK(third.replaced.is_empty());

	PackChanges unmount_second;
	REQUIRE(packed_data->remove_pack(second_path, &unmount_second) == OK);
	CHECK(unmount_second.file_count == 2);
	CHECK(unmount_second.removed == Vector<String>({ "res://pck_mount_test/only_second.txt" }));
	CHECK(unmount_second.restored == Vector<String>({ "res://pck_mount_test/shared.txt" }));
	CHECK(packed_data->get_pack_of("res://pck_mount_test/shared.txt") == first_path);

	CHECK(packed_data->remove_pack(third_path) == OK);
	CHECK(packed_data->remove_pack(first_path) == OK);
}

TEST_CASE("[PCKPackageServer] Cached resources follow the file of an unmounted pack") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	PackedData *packed_data = PackedData::get_singleton();
	ProjectSettings *settings = ProjectSettings::get_singleton();
	REQUIRE(packed_data);
	const String first_path = TestUtils::get_temp_path("pck_reload_first.pck");
	const String second_path = TestUtils::get_temp_path("pck_reload_second.pck");
	const String file = "res://pck_reload_test/value.tres";
	Dictionary first_files;
	first_files["pck_reload_test/value.tres"] = "[gd_resource type=\"Resource\" format=3]\n\n[resource]\nresource_name = \"One\"\n";
	_write_pack(first_path, first_files);
	Dictionary second_files;
	second_files["pck_reload_test/value.tres"] = "[gd_resource type=\"Resource\" format=3]\n\n[resource]\nresource_name = \"Two\"\n";
	_write_pack(second_path, second_files);
	server->connect("resources_reloaded", callable_mp_static(&_on_reloaded));

	// `Reload` (default): the cached resource gets the content of the restored file in place.
	CHECK(int(settings->get_setting("application/packs/replaced_resources")) == PCKPackageServer::REPLACED_RELOAD);
	REQUIRE(packed_data->add_pack(first_path, true, 0) == OK);
	REQUIRE(packed_data->add_pack(second_path, true, 0) == OK);
	Ref<Resource> resource = ResourceLoader::load(file);
	REQUIRE(resource.is_valid());
	CHECK(resource->get_name() == "Two");
	last_reloaded = PackedStringArray();
	CHECK(server->unmount(second_path) == OK);
	CHECK(last_reloaded == PackedStringArray({ file }));
	CHECK(resource->get_name() == "One");
	CHECK(ResourceLoader::load(file) == resource);

	// `Keep`: the cached resource stays as it is.
	REQUIRE(packed_data->add_pack(second_path, true, 0) == OK);
	resource->set_name("Cached");
	settings->set_setting("application/packs/replaced_resources", PCKPackageServer::REPLACED_KEEP);
	last_reloaded = PackedStringArray();
	CHECK(server->unmount(second_path) == OK);
	CHECK(last_reloaded.is_empty());
	CHECK(resource->get_name() == "Cached");

	// `Evict`: the next load reads the file again.
	REQUIRE(packed_data->add_pack(second_path, true, 0) == OK);
	settings->set_setting("application/packs/replaced_resources", PCKPackageServer::REPLACED_EVICT);
	last_reloaded = PackedStringArray({ "unchanged" });
	CHECK(server->unmount(second_path) == OK);
	// Evicted resources are not reloaded: no `resources_reloaded` signal.
	CHECK(last_reloaded == PackedStringArray({ "unchanged" }));
	CHECK(resource->get_path().is_empty());
	Ref<Resource> fresh = ResourceLoader::load(file);
	REQUIRE(fresh.is_valid());
	CHECK(fresh != resource);
	CHECK(fresh->get_name() == "One");

	settings->set_setting("application/packs/replaced_resources", PCKPackageServer::REPLACED_RELOAD);
	server->disconnect("resources_reloaded", callable_mp_static(&_on_reloaded));
	CHECK(packed_data->remove_pack(first_path) == OK);
}

TEST_CASE("[PCKMountResult] remove_pack lists a file once, as removed or restored") {
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data);
	const String first_path = TestUtils::get_temp_path("pck_dedupe_first.pck");
	const String second_path = TestUtils::get_temp_path("pck_dedupe_second.pck");
	Dictionary files;
	files["pck_dedupe_test/shared.txt"] = "One";
	_write_pack(first_path, files);
	files["pck_dedupe_test/shared.txt"] = "Two";
	_write_pack(second_path, files);
	REQUIRE(packed_data->add_pack(first_path, true, 0) == OK);
	REQUIRE(packed_data->add_pack(second_path, true, 0) == OK);

	// Both packs go in one change list: the file is restored by the first removal and gone after the second.
	PackChanges changes;
	REQUIRE(packed_data->remove_pack(second_path, &changes) == OK);
	CHECK(changes.restored == Vector<String>({ "res://pck_dedupe_test/shared.txt" }));
	REQUIRE(packed_data->remove_pack(first_path, &changes) == OK);
	CHECK(changes.removed == Vector<String>({ "res://pck_dedupe_test/shared.txt" }));
	CHECK(changes.restored.is_empty());
}

static Ref<PCKMountResult> last_mounted;

static void _on_mounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	last_mounted = p_result;
}

static void _mount_in_thread(void *p_path) {
	PCKPackageServer::get_singleton()->mount(*static_cast<String *>(p_path));
}

TEST_CASE("[PCKPackageServer] Empty packs and mounts on other threads report to the signal") {
	TestPackMountGuard pack_mount_guard; // mount() must not switch `res://` directory access for later tests.
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data);
	const String empty_path = TestUtils::get_temp_path("pck_signal_empty.pck");
	_write_pack(empty_path, Dictionary());

	PackChanges changes;
	REQUIRE(packed_data->add_pack(empty_path, true, 0, Vector<uint8_t>(), &changes) == OK);
	CHECK(changes.file_count == 0);
	CHECK(changes.added.is_empty());
	CHECK(changes.replaced.is_empty());
	CHECK(changes.removed.is_empty());

	// Unmounting an empty pack still sends the signal, with empty lists.
	last_unmounted = Ref<PCKMountResult>();
	server->connect("pack_unmounted", callable_mp_static(&_on_unmounted));
	CHECK(server->unmount(empty_path) == OK);
	REQUIRE(last_unmounted.is_valid());
	CHECK(last_unmounted->get_file_count() == 0);
	CHECK(last_unmounted->get_removed_files().is_empty());
	CHECK(last_unmounted->get_restored_files().is_empty());
	last_unmounted = Ref<PCKMountResult>();
	server->disconnect("pack_unmounted", callable_mp_static(&_on_unmounted));

	// Mounted on another thread, the signal waits for the main thread.
	last_mounted = Ref<PCKMountResult>();
	server->connect("pack_mounted", callable_mp_static(&_on_mounted));
	String path = empty_path;
	Thread thread;
	thread.start(&_mount_in_thread, &path);
	thread.wait_to_finish();
	CHECK(server->is_mounted(empty_path));
	CHECK(last_mounted.is_null());
	MessageQueue::get_singleton()->flush();
	REQUIRE(last_mounted.is_valid());
	CHECK(last_mounted->get_path() == empty_path);
	CHECK(last_mounted->get_file_count() == 0);
	server->disconnect("pack_mounted", callable_mp_static(&_on_mounted));
	last_mounted = Ref<PCKMountResult>();
	CHECK(server->unmount(empty_path) == OK);
}

static Vector<String> manifest_added;
static Vector<String> manifest_removed;

static void _on_manifest_added(const String &p_name, const String &p_path) {
	manifest_added.push_back(p_path);
}

static void _on_manifest_removed(const String &p_name, const String &p_path) {
	manifest_removed.push_back(p_path);
}

TEST_CASE("[PCKPackageServer] Watched file manifests report the files of an unmounted pack") {
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	FilesManifestServer *manifests = FilesManifestServer::get_singleton();
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(manifests);
	REQUIRE(packed_data);
	const String pack_path = TestUtils::get_temp_path("pck_manifest.pck");
	const String file = "res://pck_manifest_test/only_pack.tres";
	Dictionary files;
	files["pck_manifest_test/only_pack.tres"] = "[gd_resource type=\"Resource\" format=3]\n\n[resource]\n";
	_write_pack(pack_path, files);

	REQUIRE(packed_data->add_pack(pack_path, true, 0) == OK);
	Ref<FilesManifest> manifest;
	manifest.instantiate();
	REQUIRE(manifests->register_manifest("pck_manifest_test", manifest) == OK);
	REQUIRE(manifests->add_file("pck_manifest_test", file) == OK);
	CHECK(manifests->set_watching("pck_manifest_test", true) == OK);
	CHECK(manifests->get_file_paths("pck_manifest_test") == PackedStringArray({ file }));

	manifest_added = Vector<String>();
	manifest_removed = Vector<String>();
	manifests->connect("file_added", callable_mp_static(&_on_manifest_added));
	manifests->connect("file_removed", callable_mp_static(&_on_manifest_removed));
	ERR_PRINT_OFF;
	// The signal arrives from `unmount()`, without waiting for the poll.
	CHECK(server->unmount(pack_path) == OK);
	ERR_PRINT_ON;
	CHECK(manifest_removed == Vector<String>({ file }));
	CHECK(manifest_added.is_empty());
	manifests->disconnect("file_added", callable_mp_static(&_on_manifest_added));
	manifests->disconnect("file_removed", callable_mp_static(&_on_manifest_removed));
	CHECK(manifests->unregister_manifest("pck_manifest_test") == OK);
}

TEST_CASE("[PCKMountResult][.measure] Extra time of the file lists when mounting 1,000 files") {
	PackedData *packed_data = PackedData::get_singleton();
	const String pack_path = TestUtils::get_temp_path("pck_mount_measure.pck");
	Dictionary files;
	for (int i = 0; i < 1000; i++) {
		files[vformat("pck_mount_measure/dir_%d/file_%d.txt", i % 20, i)] = "x";
	}
	_write_pack(pack_path, files);
	const int runs = 50;
	uint64_t plain = 0;
	uint64_t listed = 0;
	for (int run = 0; run < runs; run++) {
		uint64_t start = OS::get_singleton()->get_ticks_usec();
		REQUIRE(packed_data->add_pack(pack_path, true, 0) == OK);
		plain += OS::get_singleton()->get_ticks_usec() - start;
		REQUIRE(packed_data->remove_pack(pack_path) == OK);
		PackChanges changes;
		start = OS::get_singleton()->get_ticks_usec();
		REQUIRE(packed_data->add_pack(pack_path, true, 0, Vector<uint8_t>(), &changes) == OK);
		listed += OS::get_singleton()->get_ticks_usec() - start;
		CHECK(changes.added.size() == 1000);
		REQUIRE(packed_data->remove_pack(pack_path) == OK);
	}
	MESSAGE(vformat("add_pack of 1,000 files, average of %d runs: without lists %d us, with lists %d us, extra %d us", runs, int(plain / runs), int(listed / runs), int((listed > plain ? listed - plain : 0) / runs)));
}

TEST_CASE("[PCKPackage] to_data_table lists the files in pack order") {
	Ref<PCKPackage> package;
	package.instantiate();
	const String source = TestUtils::get_temp_path("pck_package_table_source.txt");
	{
		Ref<FileAccess> f = FileAccess::open(source, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("12345");
	}
	CHECK(package->add_file("res://b/second.txt", source, true) == OK);
	CHECK(package->add_file_from_buffer("a/first.bin", _bytes("abc")) == OK);
	CHECK(package->add_removal("old.txt") == OK);

	const Ref<DataTable> table = package->to_data_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_column_count() == 4);
	CHECK(table->find_column("source_path") == 0);
	CHECK(table->find_column("size") == 1);
	CHECK(table->find_column("destination_path") == 2);
	CHECK(table->find_column("encrypted") == 3);
	// The removal entry is not a row.
	REQUIRE(table->get_row_count() == 2);
	CHECK(String(table->get_cell(0, 0)) == source);
	CHECK(int(table->get_cell(0, 1)) == 5);
	CHECK(String(table->get_cell(0, 2)) == "res://b/second.txt");
	CHECK(bool(table->get_cell(0, 3)));
	// Data in memory has no source.
	CHECK_FALSE(table->has_cell(1, 0));
	CHECK(int(table->get_cell(1, 1)) == 3);
	CHECK(String(table->get_cell(1, 2)) == "res://a/first.bin");
	CHECK_FALSE(bool(table->get_cell(1, 3)));
	DirAccess::remove_absolute(source);
}

TEST_CASE("[PCKPackage] set_from_data_table round trip, edits and errors") {
	Ref<PCKPackage> package;
	package.instantiate();
	CHECK(package->add_file("a.txt", "res://src/a.txt") == OK);
	CHECK(package->add_file_from_buffer("data.bin", _bytes("xyz")) == OK);
	CHECK(package->add_removal("gone.txt") == OK);

	SUBCASE("The unchanged table keeps data and removals") {
		CHECK(package->set_from_data_table(package->to_data_table()) == OK);
		CHECK(package->get_file_paths() == PackedStringArray({ "res://a.txt", "res://data.bin" }));
		CHECK(package->has_file("gone.txt"));
		const Ref<PCKPackageEntry> data_entry = package->get_entries()[1];
		CHECK(data_entry->get_source_type() == PCKPackage::SOURCE_DATA);
		CHECK(data_entry->get_size() == 3);
		const Ref<PCKPackageEntry> removal = package->get_entries()[2];
		CHECK(removal->is_removal());
	}

	SUBCASE("Order, destination path, source and encryption follow the table") {
		const Ref<DataTable> table = package->to_data_table();
		const Dictionary moved = table->get_row(1);
		table->remove_rows(1, 1);
		table->insert_row(0, moved);
		table->set_cell(1, 2, "res://dlc/a.txt");
		table->set_cell(1, 0, "res://src/other.txt");
		table->set_cell(1, 3, true);
		CHECK(package->set_from_data_table(table) == OK);
		const TypedArray<PCKPackageEntry> entries = package->get_entries();
		REQUIRE(entries.size() == 3);
		const Ref<PCKPackageEntry> first = entries[0];
		CHECK(first->get_destination_path() == "res://data.bin");
		CHECK(first->get_source_type() == PCKPackage::SOURCE_DATA);
		const Ref<PCKPackageEntry> second = entries[1];
		CHECK(second->get_destination_path() == "res://dlc/a.txt");
		CHECK(second->get_source() == "res://src/other.txt");
		CHECK(second->get_source_type() == PCKPackage::SOURCE_FILE);
		CHECK(second->is_encrypted());
		CHECK(package->has_file("gone.txt"));
	}

	SUBCASE("Renamed data in memory keeps its data") {
		const Ref<DataTable> table = package->to_data_table();
		table->set_cell(1, 2, "res://renamed.bin");
		CHECK(package->set_from_data_table(table) == OK);
		CHECK_FALSE(package->has_file("data.bin"));
		const Ref<PCKPackageEntry> renamed = package->get_entries()[1];
		CHECK(renamed->get_destination_path() == "res://renamed.bin");
		CHECK(renamed->get_source_type() == PCKPackage::SOURCE_DATA);
		CHECK(renamed->get_size() == 3);
	}

	SUBCASE("A file of the base pack keeps its source under a new destination path") {
		Ref<PCKPackage> description;
		description.instantiate();
		Dictionary file;
		file["destination_path"] = "old/b.txt";
		file["from_pack"] = "old/b.txt";
		Array files;
		files.push_back(file);
		description->set("files", files);
		const Ref<DataTable> table = description->to_data_table();
		REQUIRE(table->get_row_count() == 1);
		CHECK(String(table->get_cell(0, 0)) == "res://old/b.txt");
		table->set_cell(0, 2, "res://new/b.txt");
		CHECK(description->set_from_data_table(table) == OK);
		const Ref<PCKPackageEntry> entry = description->get_entries()[0];
		CHECK(entry->get_destination_path() == "res://new/b.txt");
		CHECK(entry->get_source_type() == PCKPackage::SOURCE_PACK);
		CHECK(entry->get_source() == "res://old/b.txt");
	}

	SUBCASE("Invalid tables change nothing") {
		ERR_PRINT_OFF;
		CHECK(package->set_from_data_table(Ref<DataTable>()) == ERR_INVALID_PARAMETER);
		Ref<DataTable> no_column;
		no_column.instantiate();
		no_column->add_column("source_path", Variant::STRING);
		CHECK(package->set_from_data_table(no_column) == ERR_INVALID_DATA);
		const Ref<DataTable> twice = package->to_data_table();
		twice->set_cell(1, 2, twice->get_cell(0, 2));
		CHECK(package->set_from_data_table(twice) == ERR_INVALID_DATA);
		ERR_PRINT_ON;
		CHECK(package->get_file_count() == 3);
	}

	SUBCASE("A new row needs a source") {
		const Ref<DataTable> table = package->to_data_table();
		Dictionary row;
		row["destination_path"] = "res://added.txt";
		row["source_path"] = "res://src/added.txt";
		table->add_row(row);
		Dictionary no_source;
		no_source["destination_path"] = "res://no_source.txt";
		table->add_row(no_source);
		ERR_PRINT_OFF;
		CHECK(package->set_from_data_table(table) == OK);
		ERR_PRINT_ON;
		CHECK(package->has_file("added.txt"));
		CHECK_FALSE(package->has_file("no_source.txt"));
	}
}

} // namespace TestPCKPackageServer
