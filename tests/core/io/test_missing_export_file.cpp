/**************************************************************************/
/*  test_missing_export_file.cpp                                          */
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

TEST_FORCE_LINK(test_missing_export_file)

#include "core/io/file_access_pack.h"
#include "core/io/missing_export_file.h"
#include "core/io/path_prefix_server.h"
#include "core/io/pck_packer.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "tests/test_utils.h"

namespace TestMissingExportFile {

// A made-up list of pack paths, removed again at the end. A test run has no main pack.
struct PackPaths {
	const Vector<String> paths;

	PackPaths(const Vector<String> &p_paths) :
			paths(p_paths) {
		const uint8_t md5[16] = {};
		for (const String &path : paths) {
			PackedData::get_singleton()->add_path("made_up.pck", path, 1, 1, md5, nullptr, false);
		}
	}
	~PackPaths() {
		for (const String &path : paths) {
			PackedData::get_singleton()->remove_path(path);
		}
	}
};

static String _file_message(const String &p_path) {
	return MissingExportFile::get_message(*PackedData::get_singleton(), p_path, false);
}

static String _folder_message(const String &p_path) {
	return MissingExportFile::get_message(*PackedData::get_singleton(), p_path, true);
}

TEST_CASE("[MissingExportFile] A file that was not exported names the export filter (REQ-2)") {
	REQUIRE(PackedData::get_singleton());
	const PackPaths pack({ "res://missing_export/other.txt" });

	CHECK(_file_message("res://missing_export/credits.txt") == "'res://missing_export/credits.txt' is not in this exported project or a loaded pack. Add it to the filters for non-resource files in Project > Export > Resources, for example \"*.txt\".");
	CHECK_MESSAGE(_file_message("res://missing_export/LICENSE").ends_with("for example \"LICENSE\"."), "A file without an extension is named itself.");
	CHECK(_folder_message("res://missing_export/data") == "The folder 'res://missing_export/data' is not in this exported project or a loaded pack. Check the filters in Project > Export > Resources.");
}

TEST_CASE("[MissingExportFile] A converted copy names the call that works (REQ-3)") {
	REQUIRE(PackedData::get_singleton());
	const PackPaths pack({ "res://missing_export/icon.png.import", "res://missing_export/main.tscn.remap" });

	CHECK(_file_message("res://missing_export/icon.png") == "'res://missing_export/icon.png' was converted for the export, its original is not included. Use load(), or choose \"Keep File (exported as is)\" in the Import dock.");
	CHECK_MESSAGE(_file_message("res://missing_export/main.tscn") == "'res://missing_export/main.tscn' was converted for the export, its original is not included. Use load().", "A scene has no Import dock.");
}

TEST_CASE("[MissingExportFile] A wrong upper or lower case letter shows the right spelling (REQ-4)") {
	REQUIRE(PackedData::get_singleton());
	const PackPaths pack({ "res://missing_export/docs/intro.txt", "res://missing_export/Thing.gd.remap" });

	CHECK(_file_message("res://missing_export/docs/Intro.txt") == "'res://missing_export/docs/Intro.txt' does not exist, but 'res://missing_export/docs/intro.txt' does. Upper and lower case must match in an export.");
	CHECK_MESSAGE(_file_message("res://missing_export/Docs/intro.txt").contains("but 'res://missing_export/docs/intro.txt' does."), "A folder of the path is spelled differently.");
	CHECK_MESSAGE(_file_message("res://missing_export/thing.gd").contains("but 'res://missing_export/Thing.gd' does."), "A converted file counts under the name of its original.");
	CHECK_MESSAGE(_folder_message("res://missing_export/Docs").contains("but 'res://missing_export/docs' does."), "A folder is spelled differently.");
	CHECK_FALSE(_file_message("res://missing_export/docs/intr.txt").contains("Upper and lower case"));
}

TEST_CASE("[MissingExportFile] Only paths inside the project count") {
	CHECK(MissingExportFile::get_project_path("res://docs/../credits.txt") == "res://credits.txt");
	CHECK(MissingExportFile::get_project_path("user://save.dat").is_empty());
	CHECK(MissingExportFile::get_project_path("credits.txt").is_empty());
}

TEST_CASE("[MissingExportFile] A path prefix counts when it ends up in the project") {
	PathPrefixServer *server = PathPrefixServer::get_singleton();
	REQUIRE(server);
	REQUIRE(server->register_prefix_folder("unittestmissing://", "res://missing_export") == OK);
	REQUIRE(server->register_prefix_folder("unittestmissinguser://", "user://missing_export") == OK);

	CHECK(MissingExportFile::get_project_path("unittestmissing://docs/../credits.txt") == "res://missing_export/credits.txt");
	CHECK(MissingExportFile::get_project_path("unittestmissinguser://save.dat").is_empty());
	CHECK_MESSAGE(MissingExportFile::get_project_path("unittestnotregistered://credits.txt").is_empty(), "The prefix is unknown.");

	CHECK(server->unregister_prefix("unittestmissing://") == OK);
	CHECK(server->unregister_prefix("unittestmissinguser://") == OK);
}

TEST_CASE("[MissingExportFile] A known UID counts as the path it stands for") {
	ResourceUID *uids = ResourceUID::get_singleton();
	REQUIRE(uids);
	const ResourceUID::ID id = uids->create_id();
	const String uid = uids->id_to_text(id);

	CHECK_MESSAGE(MissingExportFile::get_project_path(uid).is_empty(), "The UID is unknown.");
	uids->add_id(id, "res://missing_export/credits.txt");
	CHECK(MissingExportFile::get_project_path(uid) == "res://missing_export/credits.txt");
	uids->remove_id(id);
	CHECK_MESSAGE(MissingExportFile::get_project_path(uid).is_empty(), "The UID is removed again.");
}

TEST_CASE("[MissingExportFile] Each path is reported once, up to the limit (REQ-7)") {
	MissingExportFile::ReportedPaths reported;
	CHECK_FALSE(reported.is_quiet("res://credits.txt"));
	CHECK(reported.add("res://credits.txt"));
	CHECK_MESSAGE(reported.is_quiet("res://credits.txt"), "A reported path needs no second look at the disk.");
	CHECK_FALSE(reported.is_quiet("res://one_more.txt"));
	for (int i = 0; i < 100; i++) {
		CHECK_FALSE(reported.add("res://credits.txt"));
	}

	for (int i = 1; i < MissingExportFile::ReportedPaths::MAX_PATHS; i++) {
		CHECK(reported.add(vformat("res://%d.txt", i)));
	}
	CHECK_FALSE_MESSAGE(reported.add("res://one_more.txt"), "The list is full.");
	CHECK_MESSAGE(reported.is_quiet("res://one_more.txt"), "The list is full.");
}

struct ThreadedReports {
	MissingExportFile::ReportedPaths reported;
	SafeNumeric<int> count;

	void add(uint32_t p_index, void *p_userdata) {
		if (reported.add(vformat("res://%d.txt", p_index % 10))) {
			count.increment();
		}
	}
};

TEST_CASE("[MissingExportFile] Each path is reported once from several threads (REQ-7)") {
	ThreadedReports reports;
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_template_group_task(&reports, &ThreadedReports::add, (void *)nullptr, 1000);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	CHECK(reports.count.get() == 10);
}

#ifndef DISABLE_DEPRECATED
// Collects the warnings printed while it is alive.
struct WarningCollector {
	ErrorHandlerList handler;
	Vector<String> warnings;

	static void _collect(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_WARNING) {
			static_cast<WarningCollector *>(p_self)->warnings.push_back(String::utf8(p_error));
		}
	}

	WarningCollector() {
		handler.errfunc = _collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~WarningCollector() {
		remove_error_handler(&handler);
	}
};

TEST_CASE("[MissingExportFile] The old binding of open_encrypted() warns like the new one (REQ-5, REQ-14)") {
	// A C# call with three values uses this binding.
	const Vector<uint32_t> hashes = ClassDB::get_method_compatibility_hashes("FileAccess", "open_encrypted");
	REQUIRE(hashes.size() == 1);
	const MethodBind *method = ClassDB::get_method_with_compatibility("FileAccess", "open_encrypted", hashes[0]);
	REQUIRE(method);

	// Only a game with a main pack warns.
	const String pack_path = TestUtils::get_temp_path("missing_export_main.pck");
	PCKPacker packer;
	REQUIRE(packer.pck_start(pack_path) == OK);
	REQUIRE(packer.add_file_from_buffer("missing_export/other.txt", String("Other").to_utf8_buffer()) == OK);
	REQUIRE(packer.flush() == OK);
	PackedData *packs = PackedData::get_singleton();
	REQUIRE(packs);
	REQUIRE(packs->add_pack(pack_path, false, 0) == OK);
	packs->mark_main_pack(pack_path);

	const String path = "res://missing_export/old_open_encrypted.txt";
	Vector<uint8_t> key;
	key.resize_initialized(32);
	Vector<String> engine_warnings;
	Vector<String> script_warnings;
	Variant result;
	Callable::CallError call_error;
	ERR_PRINT_OFF;
	{
		WarningCollector collector;
		FileAccess::open_encrypted(path, FileAccess::READ, key);
		engine_warnings = collector.warnings;
	}
	const Error engine_error = FileAccess::get_open_error();
	{
		WarningCollector collector;
		const Variant path_arg = path;
		const Variant mode_arg = FileAccess::READ;
		const Variant key_arg = key;
		const Variant *args[3] = { &path_arg, &mode_arg, &key_arg };
		result = method->call(nullptr, args, 3, call_error);
		script_warnings = collector.warnings;
	}
	ERR_PRINT_ON;
	const Error open_error = FileAccess::get_open_error();
	CHECK(packs->remove_pack(pack_path) == OK);

	CHECK(call_error.error == Callable::CallError::CALL_OK);
	CHECK_MESSAGE(Ref<FileAccess>(result).is_null(), "The value stays the same (REQ-8).");
	CHECK_MESSAGE(open_error == engine_error, "The error code stays the same (REQ-8).");
	CHECK_MESSAGE(engine_warnings.is_empty(), "The engine's own reads stay quiet (REQ-12).");
	REQUIRE(script_warnings.size() == 1);
	CHECK(script_warnings[0].begins_with("'res://missing_export/old_open_encrypted.txt' is not in this exported project or a loaded pack."));
}
#endif // DISABLE_DEPRECATED

} // namespace TestMissingExportFile
