/**************************************************************************/
/*  test_save_request.cpp                                                 */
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

TEST_FORCE_LINK(test_save_request)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/save_request.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestSaveRequest {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static String make_root(const String &p_name) {
	const String root = TestUtils::get_temp_path(p_name);
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->dir_exists(root)) {
		da->change_dir(root);
		da->erase_contents_recursive();
	}
	REQUIRE(da->make_dir_recursive(root) == OK);
	return root;
}

static void remove_root(const String &p_root) {
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->change_dir(p_root) == OK) {
		da->erase_contents_recursive();
		da->change_dir("..");
		da->remove(p_root);
	}
}

// A plain resource; the value (and an optional blob of p_blob_bytes) travel as metadata.
static Ref<Resource> make_resource(int p_value, int p_blob_bytes = 0, bool p_random = false) {
	Ref<Resource> res;
	res.instantiate();
	res->set_meta("value", p_value);
	if (p_blob_bytes > 0) {
		Vector<uint8_t> blob;
		blob.resize(p_blob_bytes);
		uint32_t x = 12345u + p_value;
		for (int i = 0; i < p_blob_bytes; i++) {
			x = x * 1664525u + 1013904223u;
			blob.write[i] = p_random ? uint8_t(x >> 24) : uint8_t(i & 0x3f);
		}
		res->set_meta("blob", blob);
	}
	return res;
}

static int loaded_value(const String &p_path) {
	Ref<Resource> res = ResourceLoader::load(p_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	if (res.is_null()) {
		return -1;
	}
	return res->get_meta("value", -1);
}

static void wait_not_running(const Ref<SaveRequest> &p_request) {
	for (int i = 0; i < 10000 && p_request->get_state() == SaveRequest::STATE_RUNNING; i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(1000);
	}
	MessageQueue::get_singleton()->flush();
}

static bool wait_file(const String &p_path) {
	for (int i = 0; i < 10000; i++) {
		if (FileAccess::exists(p_path)) {
			return true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	return false;
}

static Vector<uint8_t> read_bytes(const String &p_path) {
	return FileAccess::get_file_as_bytes(p_path);
}

static void check_identical_to_save(const String &p_path, uint32_t p_flags) {
	Ref<Resource> res = make_resource(7, 200000, false);
	REQUIRE(ResourceSaver::save(res, p_path, p_flags) == OK);
	const Vector<uint8_t> expected = read_bytes(p_path);
	CHECK(expected.size() > 0);
	DirAccess::remove_absolute(p_path);

	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(res, p_path, p_flags);
	REQUIRE(request.is_valid());
	SIGNAL_WATCH(*request, "finished");
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	CHECK(request->get_progress() == 1.0f);
	CHECK(read_bytes(p_path) == expected);
	CHECK_FALSE(FileAccess::exists(p_path + ".tmp"));
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("finished", emissions);
	SIGNAL_UNWATCH(*request, "finished");
}

TEST_CASE("[SaveRequest] .res is byte-identical to save()") {
	const String root = make_root("save_request_res");
	check_identical_to_save(root.path_join("a.res"), ResourceSaver::FLAG_NONE);
	remove_root(root);
}

TEST_CASE("[SaveRequest] .res with FLAG_COMPRESS is byte-identical to save()") {
	const String root = make_root("save_request_res_compress");
	check_identical_to_save(root.path_join("a.res"), ResourceSaver::FLAG_COMPRESS);
	remove_root(root);
}

TEST_CASE("[SaveRequest] .tres is byte-identical to save()") {
	const String root = make_root("save_request_tres");
	check_identical_to_save(root.path_join("a.tres"), ResourceSaver::FLAG_NONE);
	remove_root(root);
}

TEST_CASE("[SaveRequest] The saved file loads back") {
	const String root = make_root("save_request_load");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(42), path);
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(request->get_path() == path);
	CHECK(loaded_value(path) == 42);
	remove_root(root);
}

TEST_CASE("[SaveRequest] Empty path uses the resource path") {
	const String root = make_root("save_request_resource_path");
	const String path = root.path_join("a.res");
	Ref<Resource> res = make_resource(5);
	res->set_path_cache(path);
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(res);
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(request->get_path() == path);
	CHECK(loaded_value(path) == 5);
	remove_root(root);
}

TEST_CASE("[SaveRequest] Saver error: unknown extension fails at the call") {
	const String root = make_root("save_request_saver_error");
	const String path = root.path_join("a.xyz");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(1), path);
	REQUIRE(request.is_valid());
	CHECK(request->get_state() == SaveRequest::STATE_FAILED);
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->get_error() == ERR_FILE_UNRECOGNIZED);
	CHECK_FALSE(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	SIGNAL_WATCH(*request, "failed");
	MessageQueue::get_singleton()->flush();
	Array args;
	args.push_back(int(ERR_FILE_UNRECOGNIZED));
	Array emissions;
	emissions.push_back(args);
	SIGNAL_CHECK("failed", emissions);
	SIGNAL_UNWATCH(*request, "failed");
	remove_root(root);
}

TEST_CASE("[SaveRequest] Null resource and empty path fail") {
	Ref<SaveRequest> null_request = ResourceSaver::save_threaded_request(Ref<Resource>(), "user://x.res");
	REQUIRE(null_request.is_valid());
	CHECK(null_request->get_state() == SaveRequest::STATE_FAILED);
	CHECK(null_request->get_result()->get_error() == ERR_INVALID_PARAMETER);

	Ref<SaveRequest> empty_request = ResourceSaver::save_threaded_request(make_resource(1), "");
	REQUIRE(empty_request.is_valid());
	CHECK(empty_request->get_state() == SaveRequest::STATE_FAILED);
	CHECK(empty_request->get_result()->get_error() == ERR_INVALID_PARAMETER);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SaveRequest] Write error: <path>.tmp is a folder") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_write_error");
	const String path = root.path_join("a.res");
	REQUIRE(DirAccess::make_dir_recursive_absolute(path + ".tmp") == OK);
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(1), path);
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FAILED);
	CHECK(request->get_result()->get_error() == (enabled ? ERR_FILE_IS_DIRECTORY : ERR_FILE_CANT_OPEN));
	CHECK_FALSE(request->get_result()->get_error_message().is_empty());
	CHECK_FALSE(FileAccess::exists(path));
	CHECK(DirAccess::dir_exists_absolute(path + ".tmp"));
	remove_root(root);
}

// Needs a folder on a volume with less than 4 MiB of free space in the environment variable GODOT_TEST_FULL_DISK.
TEST_CASE("[SaveRequest] A full disk names the cause") {
	const String folder = OS::get_singleton()->get_environment("GODOT_TEST_FULL_DISK");
	if (folder.is_empty()) {
		MESSAGE("Skipped: GODOT_TEST_FULL_DISK is not set.");
		return;
	}
	const String path = folder.path_join("full_disk_request.res");
	const Ref<Resource> resource = make_resource(1, 8 * 1024 * 1024, true); // Random bytes stay large when compressed.
	for (const uint32_t flags : { uint32_t(ResourceSaver::FLAG_NONE), uint32_t(ResourceSaver::FLAG_COMPRESS) }) {
		for (const bool enabled : { true, false }) {
			SpecificErrors specific_errors(enabled);
			Ref<SaveRequest> request = ResourceSaver::save_threaded_request(resource, path, flags);
			wait_not_running(request);
			CHECK(request->get_state() == SaveRequest::STATE_FAILED);
			CHECK(request->get_result()->get_error() == (enabled ? ERR_FILE_DISK_FULL : ERR_FILE_CANT_WRITE));
			CHECK_FALSE(request->get_result()->get_error_message().is_empty());
			CHECK_FALSE(FileAccess::exists(path));
			CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		}
	}
}

#ifdef WINDOWS_ENABLED
static constexpr Error REPLACE_ERROR = ERR_FILE_CANT_WRITE;
#else
static constexpr Error REPLACE_ERROR = FAILED;
#endif

TEST_CASE("[SaveRequest] Failed replace keeps the temp file and names it") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_replace_fail");
	const String path = root.path_join("a.res");
	REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(1), path);
	SIGNAL_WATCH(*request, "failed");
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FAILED);
	CHECK(request->get_result()->get_error() == (enabled ? ERR_FILE_IS_DIRECTORY : REPLACE_ERROR));
	CHECK(request->get_result()->get_error_message().contains(path + ".tmp"));
	CHECK(FileAccess::exists(path + ".tmp"));
	CHECK(DirAccess::dir_exists_absolute(path));
	SIGNAL_UNWATCH(*request, "failed");
	remove_root(root);
}

#ifdef WINDOWS_ENABLED
// Elsewhere rename() replaces a protected or open file.
static void check_blocked_replace(const String &p_path, Error p_expected) {
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(2), p_path);
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FAILED);
	CHECK(request->get_result()->get_error() == p_expected);
	CHECK(request->get_result()->get_error_message().contains(p_path + ".tmp"));
	CHECK(FileAccess::exists(p_path + ".tmp"));
}

TEST_CASE("[SaveRequest] A protected target names the cause and stays as it was") {
	const String root = make_root("save_request_replace_protected");
	const String path = root.path_join("a.res");
	REQUIRE(ResourceSaver::save(make_resource(1), path) == OK);
	REQUIRE(FileAccess::set_read_only_attribute(path, true) == OK);
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		check_blocked_replace(path, enabled ? ERR_FILE_NO_PERMISSION : REPLACE_ERROR);
	}
	FileAccess::set_read_only_attribute(path, false);
	CHECK(loaded_value(path) == 1);
	remove_root(root);
}

TEST_CASE("[SaveRequest] A target in use names the cause") {
	bool alone = false;
	SUBCASE("Opened for one handle alone") {
		alone = true;
	}
	// The file can still be opened, only the replace fails.
	SUBCASE("Opened for reading and writing by others too") {}
	const String root = make_root("save_request_replace_in_use");
	const String path = root.path_join("a.res");
	REQUIRE(ResourceSaver::save(make_resource(1), path) == OK);
	{
		const bool backup_save = FileAccess::is_backup_save_enabled();
		FileAccess::set_backup_save(alone);
		Ref<FileAccess> holder = FileAccess::open(path, FileAccess::READ_WRITE);
		FileAccess::set_backup_save(backup_save);
		REQUIRE(holder.is_valid());
		for (const bool enabled : { true, false }) {
			SpecificErrors specific_errors(enabled);
			check_blocked_replace(path, enabled ? ERR_FILE_ALREADY_IN_USE : REPLACE_ERROR);
		}
		if (!alone) {
			SpecificErrors specific_errors(true);
			CHECK(loaded_value(path) == 1);
			CHECK(ResourceSaver::save(make_resource(3), path) == OK); // Writes into the file, without a replace.
		}
	}
	CHECK(loaded_value(path) == (alone ? 1 : 3));
	remove_root(root);
}

TEST_CASE("[SaveRequest] A failed replace does not create a missing target") {
	const String root = make_root("save_request_replace_missing");
	const String path = root.path_join("a.res");
	{
		// An open temp file can be written, but not moved.
		Ref<FileAccess> holder = FileAccess::open(path + ".tmp", FileAccess::WRITE);
		REQUIRE(holder.is_valid());
		for (const bool enabled : { true, false }) {
			SpecificErrors specific_errors(enabled);
			check_blocked_replace(path, enabled ? ERR_FILE_ALREADY_IN_USE : REPLACE_ERROR);
			CHECK_FALSE(FileAccess::exists(path));
		}
	}
	remove_root(root);
}
#endif // WINDOWS_ENABLED

TEST_CASE("[SaveRequest] Cancel before the write: a pending request ends CANCELED at once") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_cancel_pending");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> first = ResourceSaver::save_threaded_request(make_resource(1), path);
	// The first one holds the path until the main thread flushes, so the second one waits unposted.
	Ref<SaveRequest> second = ResourceSaver::save_threaded_request(make_resource(2), path);
	REQUIRE(second->get_state() == SaveRequest::STATE_RUNNING);
	SIGNAL_WATCH(*second, "finished");
	SIGNAL_WATCH(*second, "failed");
	second->cancel();
	CHECK(second->get_state() == SaveRequest::STATE_CANCELED);
	CHECK(second->get_result()->get_error() == (enabled ? ERR_CANCELED : ERR_SKIP));
	wait_not_running(first);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_CHECK_FALSE("failed");
	SIGNAL_UNWATCH(*second, "finished");
	SIGNAL_UNWATCH(*second, "failed");
	CHECK(first->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(path) == 1);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	remove_root(root);
}

TEST_CASE("[SaveRequest] Cancel right after the call: CANCELED or already FINISHED, never half-written") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_cancel_early");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(3, 4 * 1024 * 1024, true), path);
	SIGNAL_WATCH(*request, "finished");
	SIGNAL_WATCH(*request, "failed");
	request->cancel();
	wait_not_running(request);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	if (request->get_state() == SaveRequest::STATE_CANCELED) {
		CHECK(request->get_result()->get_error() == (enabled ? ERR_CANCELED : ERR_SKIP));
		CHECK_FALSE(FileAccess::exists(path));
		SIGNAL_CHECK_FALSE("finished");
		SIGNAL_CHECK_FALSE("failed");
	} else {
		CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
		CHECK(loaded_value(path) == 3);
	}
	SIGNAL_UNWATCH(*request, "finished");
	SIGNAL_UNWATCH(*request, "failed");
	remove_root(root);
}

TEST_CASE("[SaveRequest] Cancel between chunks leaves no temp file and no target") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_cancel_chunks");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(4, 48 * 1024 * 1024, true), path);
	SIGNAL_WATCH(*request, "finished");
	// Cancel at the first progress report.
	for (int i = 0; i < 10000 && request->get_state() == SaveRequest::STATE_RUNNING && request->get_progress() <= 0.0f; i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(200);
	}
	request->cancel();
	wait_not_running(request);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	if (request->get_state() == SaveRequest::STATE_CANCELED) {
		CHECK(request->get_result()->get_error() == (enabled ? ERR_CANCELED : ERR_SKIP));
		CHECK_FALSE(FileAccess::exists(path));
		SIGNAL_CHECK_FALSE("finished");
	} else {
		// The write was faster than the main thread: a finished save is complete.
		CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
		CHECK(loaded_value(path) == 4);
	}
	SIGNAL_UNWATCH(*request, "finished");
	remove_root(root);
}

TEST_CASE("[SaveRequest] Cancel after the replace began does nothing") {
	const String root = make_root("save_request_cancel_late");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(6), path);
	SIGNAL_WATCH(*request, "finished");
	// The target exists, so the worker passed the point of no return; the main thread has not flushed yet.
	REQUIRE(wait_file(path));
	request->cancel();
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(path) == 6);
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("finished", emissions);
	SIGNAL_UNWATCH(*request, "finished");

	// Cancel on an ended request is a no-op, too.
	request->cancel();
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	remove_root(root);
}

TEST_CASE("[SaveRequest] Two saves to one path: the newer pending one wins, in order") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	const String root = make_root("save_request_two_saves");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1), path);
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), path);
	Ref<SaveRequest> r3 = ResourceSaver::save_threaded_request(make_resource(3), path);
	SIGNAL_WATCH(*r2, "finished");
	wait_not_running(r3);
	wait_not_running(r1);
	CHECK(r1->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(r2->get_state() == SaveRequest::STATE_CANCELED);
	CHECK(r2->get_result()->get_error() == (enabled ? ERR_CANCELED : ERR_SKIP));
	CHECK(r3->get_state() == SaveRequest::STATE_FINISHED);
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(*r2, "finished");
	CHECK(loaded_value(path) == 3);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	remove_root(root);
}

TEST_CASE("[SaveRequest] Different paths run independently") {
	const String root = make_root("save_request_two_paths");
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1), root.path_join("a.res"));
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), root.path_join("b.res"));
	wait_not_running(r1);
	wait_not_running(r2);
	CHECK(r1->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(r2->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(root.path_join("a.res")) == 1);
	CHECK(loaded_value(root.path_join("b.res")) == 2);
	remove_root(root);
}

TEST_CASE("[SaveRequest] save() waits for a running save and supersedes the pending one") {
	const String root = make_root("save_request_waiting_save");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1, 2 * 1024 * 1024, true), path);
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), path);
	CHECK(ResourceSaver::save(make_resource(9), path) == OK);
	wait_not_running(r1);
	wait_not_running(r2);
	CHECK(r1->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(r2->get_state() == SaveRequest::STATE_CANCELED);
	// save() ran after the running save, so its bytes are the last ones.
	CHECK(loaded_value(path) == 9);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	// A request after the blocking save works as usual.
	Ref<SaveRequest> r3 = ResourceSaver::save_threaded_request(make_resource(10), path);
	wait_not_running(r3);
	CHECK(r3->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(path) == 10);
	remove_root(root);
}

TEST_CASE("[SaveRequest] Quit waits for running and pending saves and writes them in call order") {
	const String root = make_root("save_request_quit");
	const String path = root.path_join("a.res");
	const String other = root.path_join("b.res");
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1, 1024 * 1024, true), path);
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), path);
	Ref<SaveRequest> r3 = ResourceSaver::save_threaded_request(make_resource(3), other);
	ResourceSaver::clear_threaded_save_tasks();
	CHECK(r1->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(r2->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(r3->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(path) == 2);
	CHECK(loaded_value(other) == 3);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK_FALSE(FileAccess::exists(other + ".tmp"));
	remove_root(root);
}

TEST_CASE("[SaveRequest] Clearing with nothing running returns") {
	ResourceSaver::clear_threaded_save_tasks();
	ResourceSaver::clear_threaded_save_tasks();
}

TEST_CASE("[SaveRequest] A request dropped by the game still finishes the file") {
	const String root = make_root("save_request_dropped");
	const String path = root.path_join("a.res");
	{
		Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(8), path);
	}
	ResourceSaver::clear_threaded_save_tasks();
	CHECK(loaded_value(path) == 8);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	remove_root(root);
}

TEST_CASE("[SaveRequest] The changed signal reports progress for a big file") {
	const String root = make_root("save_request_progress");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(1, 8 * 1024 * 1024, true), path);
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(request->get_progress() == 1.0f);
	remove_root(root);
}

// A saver that writes only by path (no save_to_file()): the value as text, into the path it gets.
class ByPathTestSaver : public ResourceFormatSaver {
public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
		if (f.is_null()) {
			return ERR_CANT_CREATE;
		}
		f->store_string(itos(int(p_resource->get_meta("value", -1))));
		return OK;
	}
	virtual bool recognize(const Ref<Resource> &p_resource) const override {
		return true;
	}
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override {
		p_extensions->push_back("bypath");
	}
	virtual bool recognize_path(const Ref<Resource> &p_resource, const String &p_path) const override {
		return p_path.has_extension("bypath");
	}
};

static Ref<ByPathTestSaver> add_by_path_saver() {
	Ref<ByPathTestSaver> saver;
	saver.instantiate();
	ResourceSaver::add_resource_format_saver(saver, true);
	return saver;
}

static String read_text(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

TEST_CASE("[SaveRequest] By-path saver: writes <path>.tmp at the call, then finishes") {
	const String root = make_root("save_request_by_path");
	const String path = root.path_join("a.bypath");
	Ref<ByPathTestSaver> saver = add_by_path_saver();
	Ref<SaveRequest> request = ResourceSaver::save_threaded_request(make_resource(4), path);
	SIGNAL_WATCH(*request, "finished");
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("finished", emissions);
	SIGNAL_UNWATCH(*request, "finished");
	CHECK(read_text(path) == "4");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	ResourceSaver::remove_resource_format_saver(saver);
	remove_root(root);
}

TEST_CASE("[SaveRequest] By-path saver: cancel of a pending request deletes its temp file") {
	const String root = make_root("save_request_by_path_cancel");
	const String path = root.path_join("a.bypath");
	Ref<ByPathTestSaver> saver = add_by_path_saver();
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1), path);
	// r1 stays in the slot until the main thread flushes, so r2 waits with its temp file already written.
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), path);
	CHECK(FileAccess::exists(path + ".tmp"));
	CHECK(read_text(path + ".tmp") == "2");
	r2->cancel();
	CHECK(r2->get_state() == SaveRequest::STATE_CANCELED);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	wait_not_running(r1);
	CHECK(r1->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(read_text(path) == "1");
	ResourceSaver::remove_resource_format_saver(saver);
	remove_root(root);
}

TEST_CASE("[SaveRequest] By-path saver: a superseded pending request's temp file is deleted") {
	const String root = make_root("save_request_by_path_supersede");
	const String path = root.path_join("a.bypath");
	Ref<ByPathTestSaver> saver = add_by_path_saver();
	Ref<SaveRequest> r1 = ResourceSaver::save_threaded_request(make_resource(1), path);
	Ref<SaveRequest> r2 = ResourceSaver::save_threaded_request(make_resource(2), path);
	CHECK(read_text(path + ".tmp") == "2");
	// save() supersedes the pending r2 and deletes its temp file before it writes.
	CHECK(ResourceSaver::save(make_resource(9), path) == OK);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	SIGNAL_WATCH(*r2, "finished");
	SIGNAL_WATCH(*r2, "failed");
	wait_not_running(r2);
	wait_not_running(r1);
	CHECK(r2->get_state() == SaveRequest::STATE_CANCELED);
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_CHECK_FALSE("failed");
	SIGNAL_UNWATCH(*r2, "finished");
	SIGNAL_UNWATCH(*r2, "failed");
	CHECK(read_text(path) == "9");
	ResourceSaver::remove_resource_format_saver(saver);
	remove_root(root);
}

TEST_CASE("[SaveRequest] A request pending behind an external writer starts when the writer ends") {
	const String root = make_root("save_request_external_writer");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request;
	{
		SaveRequest::ExternalWriteGuard guard(ProjectSettings::get_singleton()->localize_path(path));
		request = ResourceSaver::save_threaded_request(make_resource(5), path);
		MessageQueue::get_singleton()->flush();
		CHECK(request->get_state() == SaveRequest::STATE_RUNNING);
		CHECK_FALSE(FileAccess::exists(path));
	}
	wait_not_running(request);
	CHECK(request->get_state() == SaveRequest::STATE_FINISHED);
	CHECK(loaded_value(path) == 5);
	ResourceSaver::clear_threaded_save_tasks();
	remove_root(root);
}

TEST_CASE("[SaveRequest] Cancel of a request released by an external writer frees the path") {
	const String root = make_root("save_request_external_cancel");
	const String path = root.path_join("a.res");
	Ref<SaveRequest> request;
	{
		SaveRequest::ExternalWriteGuard guard(ProjectSettings::get_singleton()->localize_path(path));
		request = ResourceSaver::save_threaded_request(make_resource(6), path);
	}
	// The writer ended and queued the flush that would start the request; cancel() comes first.
	request->cancel();
	CHECK(request->get_state() == SaveRequest::STATE_CANCELED);
	MessageQueue::get_singleton()->flush();
	CHECK(request->get_state() == SaveRequest::STATE_CANCELED);
	// Returns only if no slot is left for the path.
	ResourceSaver::clear_threaded_save_tasks();
	CHECK_FALSE(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	remove_root(root);
}

} // namespace TestSaveRequest
