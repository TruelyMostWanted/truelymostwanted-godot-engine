/**************************************************************************/
/*  test_load_request_data.cpp                                            */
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

TEST_FORCE_LINK(test_load_request_data)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/templates/safe_refcount.h"
#include "scene/main/load_request.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestLoadRequestData {

// A format made for the test: one whole number per line.
class NumbersFormat : public DataFormat {
	Ref<FileAccess> file;
	LocalVector<Ref<FileAccess>> outputs;

public:
	int block_records = 1000;
	int build_usec = 0;
	SafeFlag *gate = nullptr; // Closed: the worker waits after the first step.

	void wait_at_gate() const {
		for (int turn = 0; gate && !gate->is_set() && turn < 10000; turn++) {
			OS::get_singleton()->delay_usec(500);
		}
	}

	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		if (file.is_null()) {
			file = FileAccess::open(p_job.files[0].path, FileAccess::READ);
			if (file.is_null()) {
				return DataResult::create(Variant(), ERR_FILE_NOT_FOUND, "No such file.");
			}
		} else {
			wait_at_gate();
		}
		r_block.byte_start = file->get_position();
		while (file->get_position() < file->get_length() && r_block.records.size() < block_records) {
			const String line = file->get_line();
			if (!line.is_valid_int()) {
				return DataResult::create(Variant(), ERR_PARSE_ERROR, "Not a number.", 3);
			}
			r_block.records.push_back(line.to_int());
		}
		r_block.byte_end = file->get_position();
		r_last = file->get_position() >= file->get_length();
		if (r_last) {
			file.unref();
		}
		return Ref<DataResult>();
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		if (build_usec > 0) {
			OS::get_singleton()->delay_usec(build_usec);
		}
		return DataFormat::build_record(p_job, p_block, p_record, r_object);
	}

	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override {
		if (outputs.is_empty()) {
			for (const FileEntry &entry : p_job.files) {
				outputs.push_back(FileAccess::open(entry.temp_path, FileAccess::WRITE));
			}
		} else {
			wait_at_gate();
		}
		const Array values = p_job.values;
		for (const Ref<FileAccess> &output : outputs) {
			output->store_line(itos(values[int(r_records_done)]));
		}
		r_records_done++;
		r_last = r_records_done == values.size();
		if (r_last) {
			outputs.clear();
		}
		return Ref<DataResult>();
	}
};

static Array _numbers(int p_count, int p_first = 0) {
	Array numbers;
	for (int idx = 0; idx < p_count; idx++) {
		numbers.push_back(p_first + idx);
	}
	return numbers;
}

static String _path(const String &p_name) {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("test_load_request_data");
	DirAccess::make_dir_recursive_absolute(dir);
	return dir.path_join(p_name);
}

static void _store(const String &p_path, const Array &p_numbers) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	for (const Variant &number : p_numbers) {
		file->store_line(itos(number));
	}
}

static Array _stored(const String &p_path) {
	Array numbers;
	for (const String &line : FileAccess::get_file_as_string(p_path).split("\n", false)) {
		numbers.push_back(line.to_int());
	}
	return numbers;
}

static Ref<LoadRequest> _load(const String &p_path, const Variant &p_target, NumbersFormat *p_format = nullptr, bool p_build_on_worker = false) {
	return DataRequests::start_read(p_format ? p_format : memnew(NumbersFormat), { p_path }, p_target, Ref<RefCounted>(), Ref<DataLayout>(), p_build_on_worker);
}

static Ref<LoadRequest> _save(const String &p_path, const Variant &p_value, SafeFlag *p_gate = nullptr) {
	NumbersFormat *format = memnew(NumbersFormat);
	format->gate = p_gate;
	return DataRequests::start_write(format, { p_path }, p_value);
}

static void _frame() {
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends; -1 if it does not.
static int _wait(const Ref<LoadRequest> &p_request) {
	for (int frame = 0; frame < 8000; frame++) {
		if (!p_request->is_running()) {
			return frame;
		}
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	return -1;
}

static int failures = 0;
static void _on_failed(int p_error) {
	failures++;
}

static void _listen(const Ref<LoadRequest> &p_request) {
	failures = 0;
	p_request->connect(SNAME("failed"), callable_mp_static(&_on_failed));
}

TEST_CASE("[LoadRequest][SceneTree] Data request: saves and loads, on the worker and without threads") {
	const String path = _path("round_trip.txt");
	for (int mode = 0; mode < 3; mode++) {
		CAPTURE(mode); // 0: no threads, 1: worker, 2: also builds on the worker.
#ifndef THREADS_ENABLED
		if (mode > 0) {
			break;
		}
#endif
		DataRequests::set_use_worker(mode > 0);
		Array values = _numbers(2500);
		const Ref<LoadRequest> save = _save(path, values);
		CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
		CHECK(save->is_running()); // Never ends inside the call.
		CHECK(save->get_total_count() == 2500);
		values.clear(); // Copied inside the call.
		REQUIRE(_wait(save) >= 0);
		CHECK(save->is_finished());
		CHECK(save->get_completed_count() == 2500);
		CHECK(_stored(path) == _numbers(2500));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		CHECK_FALSE(DataRequests::is_writing(path));

		Array target = { 7 };
		const Ref<LoadRequest> load = _load(path, target, nullptr, mode == 2);
		CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
		CHECK(load->is_running());
		CHECK(load->get_result().is_null());
		CHECK(load->get_total_count() == 0); // Until the file is read.
		float ratio = 0.0f;
		for (int frame = 0; frame < 8000 && load->is_running(); frame++) {
			CHECK(target.size() == 1); // Set in the last step.
			CHECK(load->get_ratio() >= ratio);
			CHECK(load->get_ratio() < 1.0f);
			ratio = load->get_ratio();
			_frame();
			OS::get_singleton()->delay_usec(200);
		}
		CHECK(load->is_finished());
		CHECK(load->get_ratio() == 1.0f);
		CHECK(load->get_completed_count() == 2500);
		CHECK(load->get_total_count() == 2500);
		CHECK(target == _numbers(2500));
		REQUIRE(load->get_result().is_valid());
		CHECK(load->get_result()->is_ok());
	}
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Data request: frame budget of the project, more time with frame_budget_msec (REQ-15, REQ-17)") {
	const String path = _path("budget.txt");
	_store(path, _numbers(120));
	int frames[2] = {};
	for (int run = 0; run < 2; run++) {
		Array target;
		NumbersFormat *format = memnew(NumbersFormat);
		format->build_usec = 1000; // At least 1 ms per object.
		const Ref<LoadRequest> load = _load(path, target, format);
		if (run == 1) {
			ERR_PRINT_OFF;
			load->set_frame_budget_msec(-1);
			ERR_PRINT_ON;
			CHECK(load->get_frame_budget_msec() == 0);
			load->set_frame_budget_msec(200);
		}
		int before = 0;
		for (int frame = 0; frame < 8000 && load->is_running(); frame++) {
			_frame();
			const int built = load->get_completed_count();
			if (run == 0) {
				CHECK(built - before <= 9); // 8 ms of the project setting, one object may go over it.
			}
			frames[run] += built > before ? 1 : 0;
			before = built;
			OS::get_singleton()->delay_usec(200); // The worker needs time to read the file, 8000 empty frames take none.
		}
		CHECK(load->is_finished());
		CHECK(target.size() == 120);
	}
	CHECK(frames[0] >= 13);
	CHECK(frames[1] < frames[0]);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Data request: a failed replace names the files already replaced (REQ-22)") {
	const String first = _path("first.txt");
	const String second = _path("second.txt");
	_store(first, _numbers(1));
	DirAccess::make_dir_recursive_absolute(second); // A folder cannot be replaced by a file.
	const Ref<LoadRequest> save = DataRequests::start_write(memnew(NumbersFormat), { first, second }, _numbers(3, 10));
	_listen(save);
	ERR_PRINT_OFF;
	REQUIRE(_wait(save) >= 0);
	ERR_PRINT_ON;
	CHECK(save->get_state() == LoadRequest::STATE_FAILED);
	CHECK(failures == 1);
	REQUIRE(save->get_result().is_valid());
	const String message = save->get_result()->get_error_message();
	CHECK(message.contains(second));
	CHECK(message.get_slice("Already replaced", 1).contains(first));
	CHECK(_stored(first) == _numbers(3, 10));
	CHECK_FALSE(FileAccess::exists(second + ".tmp"));
	DirAccess::remove_absolute(first);
	DirAccess::remove_absolute(second);
}

#ifdef THREADS_ENABLED
TEST_CASE("[LoadRequest][SceneTree] Data request: saves of one file run in order, a load reads the old file (REQ-25, REQ-26)") {
	const String path = _path("same_file.txt");
	_store(path, _numbers(3));
	SafeFlag gate;
	LocalVector<Ref<LoadRequest>> saves;
	ERR_PRINT_OFF; // The warning at 8 waiting saves.
	for (int idx = 0; idx < 10; idx++) {
		saves.push_back(_save(path, _numbers(5, 100 * (idx + 1)), idx == 0 ? &gate : nullptr));
	}
	ERR_PRINT_ON;
	CHECK(DataRequests::is_writing(path));

	Array target;
	DataRequests::set_use_worker(false); // The save holds a worker, a small machine may have no second one.
	const Ref<LoadRequest> load = _load(path, target);
	REQUIRE(_wait(load) >= 0);
	DataRequests::set_use_worker(true);
	CHECK(target == _numbers(3)); // The old file.
	CHECK(saves[0]->is_running());
	CHECK(saves[1]->get_completed_count() == 0); // Waits.

	gate.set();
	for (uint32_t idx = 0; idx < saves.size(); idx++) {
		REQUIRE(_wait(saves[idx]) >= 0);
		CHECK(saves[idx]->is_finished());
	}
	CHECK(_stored(path) == _numbers(5, 1000));
	CHECK_FALSE(DataRequests::is_writing(path));

	// The other way round: the save waits with the replace until the load has read the old file.
	gate.clear();
	NumbersFormat *format = memnew(NumbersFormat);
	format->block_records = 2;
	format->gate = &gate;
	target.clear();
	const Ref<LoadRequest> slow_load = _load(path, target, format);
	for (int frame = 0; frame < 8000 && slow_load->get_completed_count() < 2; frame++) {
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	_frame(); // The next read is posted, it waits at the gate.
	DataRequests::set_use_worker(false);
	const Ref<LoadRequest> save = _save(path, _numbers(2));
	for (int frame = 0; frame < 50; frame++) {
		_frame();
	}
	DataRequests::set_use_worker(true);
	CHECK(save->get_completed_count() == 2); // Written, not replaced yet.
	CHECK(save->is_running());
	gate.set();
	REQUIRE(_wait(slow_load) >= 0);
	REQUIRE(_wait(save) >= 0);
	CHECK(target == _numbers(5, 1000));
	CHECK(_stored(path) == _numbers(2));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Data request: cancel leaves the target and the old file") {
	const String path = _path("cancel.txt");
	_store(path, _numbers(2000));
	SafeFlag gate;
	Array target = { 7 };
	NumbersFormat *format = memnew(NumbersFormat);
	format->gate = &gate;
	const Ref<LoadRequest> load = _load(path, target, format);
	const Ref<LoadRequest> save = _save(path, _numbers(5), &gate);
	const Ref<LoadRequest> waiting = _save(path, _numbers(6));
	_listen(load);
	_frame();
	load->cancel();
	save->cancel();
	waiting->cancel();
	gate.set();
	for (int frame = 0; frame < 8000 && DataRequests::is_writing(path); frame++) {
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	CHECK(load->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(save->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(waiting->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(load->get_result().is_null());
	CHECK(failures == 0);
	CHECK(target.size() == 1);
	CHECK(_stored(path) == _numbers(2000));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Data request: quitting waits for the saves and stops the loads (REQ-47)") {
	const String path = _path("quit.txt");
	const String other = _path("quit_load.txt");
	_store(other, _numbers(2000));
	const Ref<LoadRequest> first = _save(path, _numbers(3000));
	const Ref<LoadRequest> second = _save(path, _numbers(4000)); // Still waits for the first one.
	Array target;
	const Ref<LoadRequest> load = _load(other, target);
	SceneTree::get_singleton()->get_root()->emit_signal(SceneStringName(tree_exiting));
	CHECK(_stored(path) == _numbers(4000)); // Complete before the engine goes on.
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK(load->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(target.is_empty());
	_frame();
	CHECK(first->is_finished());
	CHECK(second->is_finished());
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(other);
}
#endif // THREADS_ENABLED

TEST_CASE("[LoadRequest][SceneTree] Data request: goes on without a variable, a freed target fails (REQ-46)") {
	const String path = _path("target.txt");
	_store(path, _numbers(1500));
	Array target;
	_load(path, target); // Nobody holds the request.
	for (int frame = 0; frame < 8000 && target.is_empty(); frame++) {
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	CHECK(target.size() == 1500);

	Node *node = memnew(Node);
	const Ref<LoadRequest> freed = _load(path, node);
	_listen(freed);
	memdelete(node);
	REQUIRE(_wait(freed) >= 0);
	CHECK(freed->get_state() == LoadRequest::STATE_FAILED);
	CHECK(freed->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(failures == 1);

	const Ref<LoadRequest> invalid = _load(path, 5);
	_listen(invalid);
	CHECK(invalid->is_running()); // `failed` never comes inside the call.
	REQUIRE(_wait(invalid) >= 0);
	CHECK(invalid->get_error() == ERR_INVALID_PARAMETER);
	CHECK(failures == 1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Data request: broken text keeps the target, a group counts it as one unit") {
	const String path = _path("broken.txt");
	const String good = _path("good.txt");
	_store(good, _numbers(50));
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string("1\n2\nthree\n");
	file.unref();
	Array target = { 7 };
	const Ref<LoadRequest> load = _load(path, target);
	_listen(load);
	REQUIRE(_wait(load) >= 0);
	CHECK(load->get_error() == ERR_PARSE_ERROR);
	REQUIRE(load->get_result().is_valid());
	CHECK(load->get_result()->get_error_line() == 3);
	CHECK(target.size() == 1);

	Ref<LoadRequest> group;
	group.instantiate();
	group->add_custom("other", 1);
	group->add_request(_load(good, target));
	CHECK(group->get_total_count() == 2);
	group->start();
	group->get_step("other")->complete_unit();
	REQUIRE(_wait(group) >= 0);
	CHECK(group->is_finished());
	CHECK(group->get_completed_count() == 2);
	CHECK(target == _numbers(50));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(good);
}

} // namespace TestLoadRequestData
