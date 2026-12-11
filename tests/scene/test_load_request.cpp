/**************************************************************************/
/*  test_load_request.cpp                                                 */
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

TEST_FORCE_LINK(test_load_request)

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/data_result.h"
#include "core/io/dir_access.h"
#include "core/io/files_manifest.h"
#include "core/io/preloads.h"
#include "core/io/resource_database.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/gui/control.h"
#include "scene/main/load_request.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/theme.h"
#include "tests/signal_watcher.h"

namespace TestLoadRequest {

static LocalVector<float> recorded_ratios;
static int recorded_changes = 0;

static void _record_changed(const Ref<LoadRequest> &p_request) {
	recorded_changes++;
	recorded_ratios.push_back(p_request->get_ratio());
}

static void _watch(const Ref<LoadRequest> &p_request) {
	recorded_ratios.clear();
	recorded_changes = 0;
	p_request->connect(SNAME("changed"), callable_mp_static(&_record_changed).bind(p_request));
}

static void _unwatch(const Ref<LoadRequest> &p_request) {
	p_request->disconnect(SNAME("changed"), callable_mp_static(&_record_changed).bind(p_request));
}

static bool _is_monotonic() {
	for (uint32_t idx = 1; idx < recorded_ratios.size(); idx++) {
		if (recorded_ratios[idx] < recorded_ratios[idx - 1]) {
			return false;
		}
	}
	return true;
}

// Expected emissions for `SIGNAL_CHECK` (built with push_back: a nested initializer list is flattened).
static Array _emissions(int p_count, const Array &p_args = Array()) {
	Array emissions;
	for (int idx = 0; idx < p_count; idx++) {
		emissions.push_back(p_args);
	}
	return emissions;
}

// Flushes the main message queue until the request stops running (the load threads send the events).
static bool _wait(const Ref<LoadRequest> &p_request) {
	for (int frame = 0; frame < 4000; frame++) {
		MessageQueue::get_singleton()->flush();
		if (p_request->get_state() != LoadRequest::STATE_RUNNING) {
			return true;
		}
		OS::get_singleton()->delay_usec(500);
	}
	return false;
}

static String _dir() {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("test_load_request");
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

// Saves a text resource; with `p_dependency` it refers to it as an external resource.
static String _save(const String &p_name, const Ref<Resource> &p_dependency = Ref<Resource>()) {
	Ref<Resource> resource;
	resource.instantiate();
	resource->set_name(p_name);
	if (p_dependency.is_valid()) {
		resource->set_meta("dependency", p_dependency);
	}
	const String path = _dir().path_join(p_name + ".tres");
	CHECK(ResourceSaver::save(resource, path) == OK);
	return path;
}

TEST_CASE("[LoadRequest] Custom steps: counts, weights, coalesced signals, finished once") {
	Ref<LoadRequest> request;
	request.instantiate();
	CHECK(request->get_kind() == LoadRequest::KIND_GROUP);
	CHECK(request->get_state() == LoadRequest::STATE_IDLE);

	const Ref<LoadRequest> assets = request->add_custom("assets", 80);
	const Ref<LoadRequest> world = request->add_custom("world", 20);
	REQUIRE(assets.is_valid());
	REQUIRE(world.is_valid());
	assets->set_status_text("Streaming assets");
	CHECK(assets->get_kind() == LoadRequest::KIND_CUSTOM);
	CHECK(request->get_step("world") == world);
	CHECK(request->get_steps().size() == 2);
	CHECK(request->get_total_count() == 100);
	ERR_PRINT_OFF;
	CHECK(request->add_custom("assets").is_null()); // Names are unique.
	request->complete_unit(); // Only custom steps count units.
	ERR_PRINT_ON;
	CHECK(request->get_completed_count() == 0);

	_watch(request);
	SIGNAL_WATCH(request.ptr(), "started");
	SIGNAL_WATCH(request.ptr(), "finished");
	request->start();
	SIGNAL_CHECK("started", _emissions(1));
	CHECK(request->is_running());
	CHECK(request->get_current_status_text() == "Streaming assets");

	// Count mode: the aggregate of the real units of all steps.
	assets->complete_unit(40);
	assets->complete_unit(40);
	CHECK(request->get_completed_count() == 80);
	CHECK(request->get_ratio() == doctest::Approx(0.8));
	MessageQueue::get_singleton()->flush();
	CHECK(recorded_changes == 1); // Two units, one flush: one `changed`.
	SIGNAL_CHECK_FALSE("finished");
	CHECK(assets->is_finished());
	CHECK(request->get_current_step() == world);

	// Custom mode: the weights of the steps decide.
	request->set_weight_mode(LoadRequest::WEIGHT_MODE_CUSTOM);
	assets->set_weight(1.0f);
	world->set_weight(3.0f);
	CHECK(request->get_ratio() == doctest::Approx(0.25));
	world->set_weight(0.0f);
	assets->set_weight(0.0f);
	CHECK(request->get_ratio() == doctest::Approx(0.8)); // Every weight 0: the counts decide.

	world->complete_unit(20);
	MessageQueue::get_singleton()->flush();
	CHECK(request->is_finished());
	CHECK(request->get_ratio() == doctest::Approx(1.0));
	SIGNAL_CHECK("finished", _emissions(1));
	world->complete_unit(); // Already complete: it does not finish again.
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("finished");
	CHECK(_is_monotonic());

	SIGNAL_UNWATCH(request.ptr(), "started");
	SIGNAL_UNWATCH(request.ptr(), "finished");
	_unwatch(request);
}

TEST_CASE("[LoadRequest] finish() ends a custom step with an error and a DataResult") {
	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> parse = request->add_custom("parse", 3);
	const Ref<LoadRequest> other = request->add_custom("other", 1);
	SIGNAL_WATCH(request.ptr(), "failed");
	request->start();
	const Ref<DataResult> result = DataResult::create(Variant(), ERR_PARSE_ERROR, "unexpected token", 4, 2);
	parse->finish(ERR_PARSE_ERROR, result);
	MessageQueue::get_singleton()->flush();
	CHECK(parse->get_state() == LoadRequest::STATE_FAILED);
	CHECK(parse->get_error() == ERR_PARSE_ERROR);
	CHECK(parse->get_result() == result);
	CHECK(request->get_state() == LoadRequest::STATE_FAILED);
	CHECK(request->get_error() == ERR_PARSE_ERROR);
	CHECK(other->get_result().is_null());
	SIGNAL_CHECK("failed", _emissions(1, Array({ int(ERR_PARSE_ERROR) })));
	SIGNAL_UNWATCH(request.ptr(), "failed");

	Ref<LoadRequest> ok_request;
	ok_request.instantiate();
	const Ref<LoadRequest> step = ok_request->add_custom("parse", 3);
	ok_request->start();
	step->finish(OK, DataResult::create(Dictionary(), OK));
	MessageQueue::get_singleton()->flush();
	CHECK(step->is_finished());
	CHECK(ok_request->is_finished());
	CHECK(step->get_result()->is_ok());
}

static void _complete_on_thread(void *p_userdata) {
	LoadRequest *step = static_cast<LoadRequest *>(p_userdata);
	for (int idx = 0; idx < 10; idx++) {
		step->complete_unit();
	}
}

TEST_CASE("[LoadRequest] complete_unit() from another thread counts on the main thread") {
	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> server = request->add_custom("server", 10);
	request->start();
	Thread thread;
	thread.start(&_complete_on_thread, server.ptr());
	thread.wait_to_finish();
	CHECK(server->get_completed_count() == 0); // Applied in the flush, on the main thread.
	MessageQueue::get_singleton()->flush();
	CHECK(server->get_completed_count() == 10);
	CHECK(request->is_finished());
}

TEST_CASE("[LoadRequest] Resources and dependencies load with events and monotonic progress") {
	const String dependency_path = _save("load_request_dependency");
	String main_path;
	{
		const Ref<Resource> dependency = ResourceLoader::load(dependency_path);
		REQUIRE(dependency.is_valid());
		main_path = _save("load_request_main", dependency);
	}
	const String other_path = _save("load_request_other");
	REQUIRE_FALSE(ResourceCache::has(dependency_path)); // Released, so it loads again with the main file.

	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> main = request->add_resource(main_path);
	request->add_resource(other_path, "Resource", "other");
	CHECK(main->get_kind() == LoadRequest::KIND_RESOURCE);
	CHECK(main->get_name() == StringName(main_path));
	CHECK(request->get_step("other").is_valid());

	_watch(request);
	request->start();
	CHECK(request->get_ratio() < 1.0f); // Exactly 1 only when finished.
	REQUIRE(_wait(request));
	CHECK(main->get_total_count() == 2); // The main file and its dependency, collected on a worker task.
	CHECK(request->get_total_count() == 3);
	CHECK(request->is_finished());
	CHECK(request->get_completed_count() == 3);
	CHECK(request->get_ratio() == doctest::Approx(1.0));
	CHECK(recorded_changes >= 1);
	CHECK(_is_monotonic());
	CHECK(request->get_resource(main_path).is_valid());
	CHECK(request->get_resource(other_path).is_valid());
	CHECK(request->get_resource(dependency_path).is_null()); // Dependencies are counted, not returned.
	CHECK(request->get_resources().size() == 2);
	_unwatch(request);

	// A missing file fails its step and the parent once; the other steps still count.
	Ref<LoadRequest> failing;
	failing.instantiate();
	const Ref<LoadRequest> missing = failing->add_resource(_dir().path_join("missing.tres"));
	failing->add_custom("server");
	SIGNAL_WATCH(failing.ptr(), "failed");
	ERR_PRINT_OFF;
	failing->start();
	CHECK(_wait(failing));
	ERR_PRINT_ON;
	CHECK(missing->get_state() == LoadRequest::STATE_FAILED);
	CHECK(failing->get_state() == LoadRequest::STATE_FAILED);
	CHECK(failing->get_error() != OK);
	SIGNAL_CHECK("failed", _emissions(1, Array({ int(failing->get_error()) })));
	SIGNAL_UNWATCH(failing.ptr(), "failed");

	DirAccess::remove_absolute(main_path);
	DirAccess::remove_absolute(dependency_path);
	DirAccess::remove_absolute(other_path);
}

TEST_CASE("[LoadRequest] Manifest and preloads steps, files weighed by size") {
	const String first = _save("load_request_manifest_a");
	const String second = _save("load_request_manifest_b");
	Ref<FilesManifest> manifest;
	manifest.instantiate();
	manifest->set_file_paths(PackedStringArray({ first, second }));

	ResourceDatabase *database = ResourceDatabase::get_singleton();
	REQUIRE(database);
	database->clear();
	Ref<Preloads> preloads;
	preloads.instantiate();
	preloads->set_paths(PackedStringArray({ first }));
	Dictionary keys;
	keys["first"] = first;
	preloads->set_keys(keys);

	Ref<LoadRequest> request;
	request.instantiate();
	request->set_weigh_files_by_size(true);
	const Ref<LoadRequest> files = request->add_manifest(manifest, "files");
	const Ref<LoadRequest> assets = request->add_preloads(preloads, "assets");
	CHECK(files->get_kind() == LoadRequest::KIND_MANIFEST);
	CHECK(assets->get_kind() == LoadRequest::KIND_PRELOADS);
	SIGNAL_WATCH(database, "preload_finished");
	_watch(request);
	request->start();
	REQUIRE(_wait(request));
	CHECK(files->get_total_count() == 2);
	MessageQueue::get_singleton()->flush();
	CHECK(request->is_finished());
	CHECK(_is_monotonic());
	CHECK(files->get_resources().size() == 2);
	CHECK(database->has_resource(first));
	CHECK(database->has_resource("first")); // The keys of the preloads are applied.
	SIGNAL_CHECK("preload_finished", _emissions(1, Array({ preloads, int(OK) })));
	SIGNAL_UNWATCH(database, "preload_finished");
	_unwatch(request);

	database->clear();
	DirAccess::remove_absolute(first);
	DirAccess::remove_absolute(second);
}

TEST_CASE("[LoadRequest] Timing profile: saved when finished, weights the steps of the next run") {
	const String profile_path = "user://test_load_request/profile/timing.cfg"; // Profiles are saved in user:// only.
	DirAccess::remove_absolute(profile_path);

	Ref<LoadRequest> first_run;
	first_run.instantiate();
	first_run->set_timing_profile(profile_path);
	first_run->add_custom("short");
	first_run->add_custom("long");
	first_run->start();
	first_run->get_step("short")->complete_unit();
	first_run->get_step("long")->complete_unit();
	MessageQueue::get_singleton()->flush();
	CHECK(first_run->is_finished());
	Ref<ConfigFile> saved;
	saved.instantiate();
	REQUIRE(saved->load(profile_path) == OK);
	CHECK(saved->has_section_key("durations", "short"));
	CHECK(saved->has_section_key("durations", "long"));

	// A measured profile: "long" took three times as long as "short".
	saved->set_value("durations", "short", 100.0);
	saved->set_value("durations", "long", 300.0);
	REQUIRE(saved->save(profile_path) == OK);

	Ref<LoadRequest> next_run;
	next_run.instantiate();
	next_run->set_timing_profile(profile_path);
	next_run->set_weight_mode(LoadRequest::WEIGHT_MODE_PROFILE);
	next_run->add_custom("short");
	next_run->add_custom("long", 2);
	next_run->start();
	next_run->get_step("short")->complete_unit();
	CHECK(next_run->get_ratio() == doctest::Approx(0.25));
	next_run->get_step("long")->complete_unit();
	CHECK(next_run->get_ratio() == doctest::Approx(0.625));

	// A step without a profile entry: the counts decide.
	next_run->add_custom("new");
	CHECK(next_run->get_ratio() == doctest::Approx(0.5));
	MessageQueue::get_singleton()->flush();

	DirAccess::remove_absolute(profile_path);
}

TEST_CASE("[LoadRequest] Background streaming: finished steps leave, the group runs again") {
	Ref<LoadRequest> streaming;
	streaming.instantiate();
	streaming->set_keep_finished_steps(false);
	const Ref<LoadRequest> chunk = streaming->add_custom("chunk");
	const Ref<LoadRequest> other = streaming->add_custom("other");
	SIGNAL_WATCH(streaming.ptr(), "started");
	SIGNAL_WATCH(streaming.ptr(), "finished");
	streaming->start();
	chunk->complete_unit();
	MessageQueue::get_singleton()->flush();
	// The finished step left, its units stay: the bar and the counts do not go back.
	CHECK(streaming->get_steps().size() == 1);
	CHECK(streaming->get_ratio() == doctest::Approx(0.5));
	CHECK(streaming->get_completed_count() == 1);
	CHECK(streaming->get_total_count() == 2);
	SIGNAL_CHECK_FALSE("finished");
	other->complete_unit();
	MessageQueue::get_singleton()->flush();
	CHECK(streaming->get_steps().is_empty());
	CHECK(streaming->is_finished());
	CHECK(streaming->get_ratio() == doctest::Approx(1.0));
	SIGNAL_CHECK("finished", _emissions(1));

	streaming->add_custom("chunk_2");
	CHECK(streaming->is_finished()); // The new step waits for start().
	streaming->start();
	SIGNAL_CHECK("started", _emissions(2));
	CHECK(streaming->is_running());
	// The counts keep the steps of the first burst; the ratio starts over for the new one.
	CHECK(streaming->get_total_count() == 3);
	CHECK(streaming->get_completed_count() == 2);
	CHECK(streaming->get_ratio() == doctest::Approx(0.0));
	streaming->cancel();
	CHECK(streaming->get_state() == LoadRequest::STATE_CANCELED);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(streaming.ptr(), "started");
	SIGNAL_UNWATCH(streaming.ptr(), "finished");
}

// Scenes and spawns build in slices on `process_frame`.

static const char *BUDGET_SETTING = "application/run/load_request_frame_budget_msec";

// One frame of the main loop: the build slice, then the flush of the events.
static void _frame() {
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	MessageQueue::get_singleton()->flush();
}

// Runs frames until the request stops running; records the completed count after each frame.
static bool _run_frames(const Ref<LoadRequest> &p_request, LocalVector<int> &r_counts) {
	for (int frame = 0; frame < 4000; frame++) {
		_frame();
		r_counts.push_back(p_request->get_completed_count());
		if (p_request->get_state() != LoadRequest::STATE_RUNNING) {
			return true;
		}
		OS::get_singleton()->delay_usec(200);
	}
	return false;
}

// Saves a scene of a root and `p_children` children; every child is in the group "built".
static String _save_scene(const String &p_name, int p_children) {
	Node *root = memnew(Node);
	root->set_name("Root");
	for (int idx = 0; idx < p_children; idx++) {
		Node *child = memnew(Node);
		child->set_name(vformat("Child%d", idx));
		child->add_to_group("built", true);
		root->add_child(child);
		child->set_owner(root);
	}
	Ref<PackedScene> packed;
	packed.instantiate();
	CHECK(packed->pack(root) == OK);
	memdelete(root);
	const String path = _dir().path_join(p_name + ".tscn");
	CHECK(ResourceSaver::save(packed, path) == OK);
	return path;
}

static LocalVector<int> recorded_setup;

static void _record_setup(Node *p_node, int p_index) {
	CHECK_FALSE(p_node->is_inside_tree()); // Before `add_child()`.
	p_node->set_name(vformat("Spawned%d", p_index));
	recorded_setup.push_back(p_index);
}

TEST_CASE("[LoadRequest][SceneTree] Scene step: loads the file, builds one node per frame with budget 0, adds the root") {
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 0);
	const String path = _save_scene("load_request_scene", 30);
	Node *parent = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> scene = request->add_scene(path, parent, "arena");
	REQUIRE(scene.is_valid());
	CHECK(scene->get_kind() == LoadRequest::KIND_SCENE);
	CHECK(scene->get_node() == nullptr);
	_watch(request);
	SIGNAL_WATCH(request.ptr(), "finished");
	request->start();
	LocalVector<int> counts;
	REQUIRE(_run_frames(request, counts));
	CHECK(request->is_finished());
	SIGNAL_CHECK("finished", _emissions(1));
	CHECK(scene->get_total_count() == 1 + 31); // The file and its nodes.
	CHECK(scene->get_completed_count() == 32);
	CHECK(request->get_ratio() == doctest::Approx(1.0));
	CHECK(_is_monotonic());
	// Budget 0: at most one node per frame.
	int slices = 0;
	for (uint32_t idx = 1; idx < counts.size(); idx++) {
		CHECK(counts[idx] - counts[idx - 1] <= 1);
		slices += counts[idx] > counts[idx - 1] ? 1 : 0;
	}
	CHECK(slices >= 31);
	CHECK(recorded_changes >= 31); // A `changed` per built node.

	Node *root = scene->get_node();
	REQUIRE(root != nullptr);
	CHECK(root->get_parent() == parent);
	CHECK(root->get_child_count() == 30);
	CHECK(root->get_scene_file_path() == path);
	CHECK(root->get_node_or_null(NodePath("Child29"))->get_owner() == root);
	CHECK(SceneTree::get_singleton()->get_nodes_in_group("built").size() == 30);
	CHECK(request->get_resource(path).is_valid()); // The PackedScene.

	SIGNAL_UNWATCH(request.ptr(), "finished");
	_unwatch(request);
	memdelete(parent);
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 8);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Scene step: without a parent, cancel while building, freed parent, not a scene") {
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 0);
	const String path = _save_scene("load_request_orphan", 5);
	LocalVector<int> counts;

	// Without a parent the root stays outside the tree and belongs to the caller.
	Ref<LoadRequest> orphan;
	orphan.instantiate();
	const Ref<LoadRequest> step = orphan->add_scene(path);
	orphan->start();
	REQUIRE(_run_frames(orphan, counts));
	CHECK(orphan->is_finished());
	Node *root = step->get_node();
	REQUIRE(root != nullptr);
	CHECK(root->get_parent() == nullptr);
	CHECK(root->get_child_count() == 5);
	memdelete(root);
	CHECK(step->get_node() == nullptr);

	// Cancel while building: the partly built nodes are freed, nothing is added.
	Node *parent = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	Ref<LoadRequest> canceled;
	canceled.instantiate();
	const Ref<LoadRequest> canceled_step = canceled->add_scene(path, parent);
	canceled->start();
	for (int frame = 0; frame < 4000 && canceled_step->get_completed_count() < 3; frame++) {
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	CHECK(canceled_step->get_completed_count() == 3); // The file and two nodes.
	canceled->cancel();
	_frame();
	_frame();
	CHECK(canceled->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(parent->get_child_count() == 0);
	CHECK(canceled_step->get_node() == nullptr);

	// The parent is freed before the root is added.
	Node *gone = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(gone);
	Ref<LoadRequest> lost;
	lost.instantiate();
	lost->add_scene(path, gone);
	lost->start();
	memdelete(gone);
	ERR_PRINT_OFF;
	REQUIRE(_run_frames(lost, counts));
	ERR_PRINT_ON;
	CHECK(lost->get_state() == LoadRequest::STATE_FAILED);
	CHECK(lost->get_error() == ERR_DOES_NOT_EXIST);

	// A file that is not a scene fails the step.
	const String resource_path = _save("load_request_not_a_scene");
	Ref<LoadRequest> wrong;
	wrong.instantiate();
	wrong->add_scene(resource_path, parent);
	ERR_PRINT_OFF;
	wrong->start();
	REQUIRE(_run_frames(wrong, counts));
	ERR_PRINT_ON;
	CHECK(wrong->get_state() == LoadRequest::STATE_FAILED);
	CHECK(wrong->get_error() != OK);
	CHECK(parent->get_child_count() == 0);

	memdelete(parent);
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 8);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(resource_path);
}

TEST_CASE("[LoadRequest][SceneTree] Spawn step: one instance per frame with budget 0, setup before add_child, cancel") {
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 0);
	const String path = _save_scene("load_request_spawn", 1);
	const Ref<PackedScene> packed = ResourceLoader::load(path);
	REQUIRE(packed.is_valid());
	Node *parent = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	recorded_setup.clear();

	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> spawn = request->add_spawn(packed, 10, parent, callable_mp_static(&_record_setup), "units");
	REQUIRE(spawn.is_valid());
	CHECK(spawn->get_kind() == LoadRequest::KIND_SPAWN);
	CHECK(spawn->get_total_count() == 10);
	request->add_custom("navmesh");
	_watch(request);
	request->start();
	LocalVector<int> counts;
	for (int frame = 0; frame < 4000 && spawn->is_running(); frame++) {
		_frame();
		CHECK(parent->get_child_count() == spawn->get_completed_count()); // Added as they are built.
		counts.push_back(spawn->get_completed_count());
	}
	CHECK(spawn->is_finished());
	CHECK(counts.size() >= 10); // One per frame.
	CHECK(recorded_setup.size() == 10);
	CHECK(recorded_setup[9] == 9);
	CHECK(parent->get_node_or_null(NodePath("Spawned9")) != nullptr);
	CHECK(spawn->get_node() == nullptr);
	CHECK(request->is_running()); // The custom step is still open.
	CHECK(request->get_ratio() == doctest::Approx(10.0 / 11.0).epsilon(0.001)); // COUNT: one unit per instance.
	request->get_step("navmesh")->complete_unit();
	MessageQueue::get_singleton()->flush();
	CHECK(request->is_finished());
	CHECK(_is_monotonic());
	_unwatch(request);

	// Cancel: the spawning stops, the instances added so far stay.
	Ref<LoadRequest> canceled;
	canceled.instantiate();
	const Ref<LoadRequest> canceled_spawn = canceled->add_spawn(packed, 100, parent);
	canceled->start();
	_frame();
	_frame();
	canceled->cancel();
	_frame();
	_frame();
	CHECK(canceled_spawn->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(parent->get_child_count() == 12);

	// Nothing to spawn: finished at once.
	Ref<LoadRequest> empty;
	empty.instantiate();
	empty->add_spawn(packed, 0, parent);
	empty->start();
	MessageQueue::get_singleton()->flush();
	CHECK(empty->is_finished());
	ERR_PRINT_OFF;
	CHECK(empty->add_spawn(packed, 1, nullptr).is_null()); // A spawn needs a parent.
	CHECK(empty->add_scene("").is_null());
	ERR_PRINT_ON;

	memdelete(parent);
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 8);
	DirAccess::remove_absolute(path);
}

static Node *setup_victim = nullptr;

static void _free_parent_in_setup(Node *p_node, int p_index) {
	if (setup_victim) {
		memdelete(setup_victim); // User code frees the parent before the instance is added.
		setup_victim = nullptr;
	}
}

#ifdef DEBUG_ENABLED
static int wrong_setup_calls = 0;

static void _wrong_setup(Node *p_node) {
	wrong_setup_calls++;
}
#endif

TEST_CASE("[LoadRequest][SceneTree] Spawn and scene steps: a setup that frees the parent or does not fit, cancel before the first node") {
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 0);
	const String path = _save_scene("load_request_setup", 1);
	const Ref<PackedScene> packed = ResourceLoader::load(path);
	REQUIRE(packed.is_valid());
	LocalVector<int> counts;

	// The parent is fetched again after the setup: freed, the step fails and the instance is freed.
	setup_victim = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(setup_victim);
	Ref<LoadRequest> freed;
	freed.instantiate();
	freed->add_spawn(packed, 5, setup_victim, callable_mp_static(&_free_parent_in_setup));
	freed->start();
	ERR_PRINT_OFF;
	REQUIRE(_run_frames(freed, counts));
	ERR_PRINT_ON;
	CHECK(freed->get_state() == LoadRequest::STATE_FAILED);
	CHECK(freed->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(setup_victim == nullptr);

	Node *parent = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(parent);
#ifdef DEBUG_ENABLED
	// A setup with the wrong arguments fails the step at the first instance (argument counts are checked in debug builds).
	wrong_setup_calls = 0;
	Ref<LoadRequest> wrong;
	wrong.instantiate();
	wrong->add_spawn(packed, 5, parent, callable_mp_static(&_wrong_setup));
	wrong->start();
	ERR_PRINT_OFF;
	REQUIRE(_run_frames(wrong, counts));
	ERR_PRINT_ON;
	CHECK(wrong->get_state() == LoadRequest::STATE_FAILED);
	CHECK(wrong->get_error() == ERR_INVALID_PARAMETER);
	CHECK(wrong_setup_calls == 0);
	CHECK(parent->get_child_count() == 0);
#endif

	// Cancel after the file loaded, before the first node (the root does not exist yet).
	Ref<LoadRequest> early;
	early.instantiate();
	const Ref<LoadRequest> early_step = early->add_scene(path, parent);
	early->start();
	for (int frame = 0; frame < 4000 && early_step->get_completed_count() < 1; frame++) {
		_frame();
		OS::get_singleton()->delay_usec(200);
	}
	CHECK(early_step->get_completed_count() == 1); // The file.
	early->cancel();
	_frame();
	CHECK(early->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(parent->get_child_count() == 0);
	CHECK(early_step->get_node() == nullptr);

	memdelete(parent);
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 8);
	DirAccess::remove_absolute(path);
}

// Writes a node, its groups, stored properties and persistent connections, then its children, as text; nodes and
// resources are written by their path from the root, so two instances of a scene give the same text.
static void _dump(Node *p_root, Node *p_node, HashMap<Object *, String> &r_seen, String &r_out) {
	const String node_path = String(p_root->get_path_to(p_node));
	r_out += vformat("node %s %s owner=%s file=%s\n", node_path, p_node->get_class(), p_node->get_owner() ? String(p_root->get_path_to(p_node->get_owner())) : String("-"), p_node->get_scene_file_path());
	List<Node::GroupInfo> groups;
	p_node->get_groups(&groups);
	for (const Node::GroupInfo &group : groups) {
		r_out += vformat("  group %s %s\n", group.name, group.persistent);
	}
	List<PropertyInfo> properties;
	p_node->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (!(property.usage & PROPERTY_USAGE_STORAGE)) {
			continue;
		}
		const Variant value = p_node->get(property.name);
		String text = value.stringify();
		if (value.get_type() == Variant::OBJECT) {
			Object *object = value;
			Node *node = Object::cast_to<Node>(object);
			Resource *resource = Object::cast_to<Resource>(object);
			if (node) {
				text = "node:" + String(p_root->get_path_to(node));
			} else if (resource) {
				if (!r_seen.has(resource)) {
					r_seen[resource] = node_path + ":" + String(property.name);
				}
				text = vformat("resource:%s local=%s scene=%s", r_seen[resource], resource->is_local_to_scene(), resource->get_local_scene() ? String(p_root->get_path_to(resource->get_local_scene())) : String("-"));
			} else {
				text = object ? object->get_class() : String("null");
			}
		}
		r_out += vformat("  %s=%s\n", property.name, text);
	}
	List<MethodInfo> signals;
	p_node->get_signal_list(&signals);
	for (const MethodInfo &signal_info : signals) {
		List<Object::Connection> connections;
		p_node->get_signal_connection_list(signal_info.name, &connections);
		for (const Object::Connection &connection : connections) {
			if (!(connection.flags & Object::CONNECT_PERSIST)) {
				continue;
			}
			Node *target = Object::cast_to<Node>(connection.callable.get_object());
			r_out += vformat("  signal %s -> %s.%s %s\n", signal_info.name, target ? String(p_root->get_path_to(target)) : String("?"), connection.callable.get_method(), Variant(connection.callable.get_bound_arguments()).stringify());
		}
	}
	for (int idx = 0; idx < p_node->get_child_count(); idx++) {
		_dump(p_root, p_node->get_child(idx), r_seen, r_out);
	}
}

static String _dump_tree(Node *p_root) {
	HashMap<Object *, String> seen;
	String out;
	_dump(p_root, p_root, seen, out);
	return out;
}

// Builds the scene at `p_path` with `instantiate()` and in slices (budget 0: one node per frame) and compares the trees.
static void _check_same_tree(const String &p_path) {
	const Ref<PackedScene> packed = ResourceLoader::load(p_path);
	REQUIRE(packed.is_valid());
	Node *direct = packed->instantiate();
	REQUIRE(direct != nullptr);
	Ref<LoadRequest> request;
	request.instantiate();
	const Ref<LoadRequest> step = request->add_scene(p_path);
	request->start();
	LocalVector<int> counts;
	REQUIRE(_run_frames(request, counts));
	Node *built = step->get_node();
	REQUIRE(built != nullptr);
	const String expected = _dump_tree(direct);
	CHECK(expected.contains("signal renamed -> Second.set_name"));
	CHECK(expected.contains("shortcut_context=node:Second"));
	CHECK(_dump_tree(built) == expected);
	CHECK(built->get_node_or_null(NodePath("%Second")) != nullptr); // The unique name is registered in the owner.
	memdelete(direct);
	memdelete(built);
}

TEST_CASE("[LoadRequest][SceneTree] instantiate() and the sliced build give the same tree") {
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 0);
	// Connections with binds, node and NodePath properties, a local-to-scene resource shared by two nodes, a unique name.
	Control *root = memnew(Control);
	root->set_name("Root");
	Control *first = memnew(Control);
	first->set_name("First");
	root->add_child(first);
	first->set_owner(root);
	first->add_to_group("built", true);
	Control *second = memnew(Control);
	second->set_name("Second");
	root->add_child(second);
	second->set_owner(root);
	second->set_unique_name_in_owner(true);
	first->connect("renamed", Callable(second, "set_name").bind("Bound"), Object::CONNECT_PERSIST);
	first->set_shortcut_context(second); // A node property: resolved after the last node.
	first->set_focus_neighbor(SIDE_LEFT, NodePath("../Second"));
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_local_to_scene(true);
	first->set_theme(theme);
	second->set_theme(theme);
#ifdef TOOLS_ENABLED
	// An instanced sub-scene with editable children and a changed child.
	const String sub_path = _save_scene("load_request_sub", 2);
	const Ref<PackedScene> sub_packed = ResourceLoader::load(sub_path);
	REQUIRE(sub_packed.is_valid());
	Node *sub = sub_packed->instantiate(PackedScene::GEN_EDIT_STATE_INSTANCE);
	REQUIRE(sub != nullptr);
	root->add_child(sub);
	sub->set_owner(root);
	root->set_editable_instance(sub, true);
	sub->get_child(0)->set_process_priority(7);
#endif
	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(root) == OK);
	memdelete(root);
	const String path = _dir().path_join("load_request_same.tscn");
	REQUIRE(ResourceSaver::save(packed, path) == OK);
	packed.unref();
	_check_same_tree(path);

#ifdef TOOLS_ENABLED
	// An inherited scene: the base scene is built as its first node.
	const Ref<PackedScene> base = ResourceLoader::load(path);
	REQUIRE(base.is_valid());
	Node *inherited = base->instantiate(PackedScene::GEN_EDIT_STATE_MAIN_INHERITED);
	REQUIRE(inherited != nullptr);
	inherited->set_scene_inherited_state(base->get_state());
	inherited->set_scene_file_path(String());
	Node *extra = memnew(Node);
	extra->set_name("Extra");
	inherited->add_child(extra);
	extra->set_owner(inherited);
	Ref<PackedScene> inherited_packed;
	inherited_packed.instantiate();
	REQUIRE(inherited_packed->pack(inherited) == OK);
	memdelete(inherited);
	CHECK(inherited_packed->get_state()->get_base_scene_state().is_valid());
	const String inherited_path = _dir().path_join("load_request_inherited.tscn");
	REQUIRE(ResourceSaver::save(inherited_packed, inherited_path) == OK);
	inherited_packed.unref();
	_check_same_tree(inherited_path);
	DirAccess::remove_absolute(inherited_path);
	DirAccess::remove_absolute(sub_path);
#endif
	ProjectSettings::get_singleton()->set_setting(BUDGET_SETTING, 8);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[LoadRequest][SceneTree] Quitting while requests run releases everything") {
	LocalVector<String> paths;
	for (int idx = 0; idx < 4; idx++) {
		paths.push_back(_save(vformat("load_request_quit_%d", idx)));
	}
	// Whatever the root's `tree_exiting` creates once (outside of load requests) is not counted.
	SceneTree::get_singleton()->get_root()->emit_signal(SceneStringName(tree_exiting));
	MessageQueue::get_singleton()->flush();
	const int objects_before = ObjectDB::get_object_count();

	// Once while the files are collected, once while they load (or wait for the flush that gets them).
	for (int phase = 0; phase < 2; phase++) {
		Ref<LoadRequest> request;
		request.instantiate();
		LocalVector<Ref<LoadRequest>> steps;
		for (const String &path : paths) {
			steps.push_back(request->add_resource(path));
		}
		request->start();
		if (phase == 1) {
			for (int frame = 0; frame < 4000 && request->get_total_count() < int(paths.size()); frame++) {
				MessageQueue::get_singleton()->flush(); // Applies the collected files: they are requested.
				OS::get_singleton()->delay_usec(100);
			}
			REQUIRE(request->get_total_count() == int(paths.size()));
		}
		// The game quits: the root leaves the tree.
		SceneTree::get_singleton()->get_root()->emit_signal(SceneStringName(tree_exiting));
		for (const Ref<LoadRequest> &step : steps) {
			// Tiny files may be loaded in the flush that requested them.
			CHECK((step->get_state() == LoadRequest::STATE_CANCELED || (phase == 1 && step->is_finished())));
		}
		for (const String &path : paths) {
			CHECK(ResourceLoader::load_threaded_get_status(path) == ResourceLoader::THREAD_LOAD_INVALID_RESOURCE); // Gotten.
		}
		steps.clear();
		request.unref();
		// A worker may still be about to release its token after the result was gotten: flush until it did.
		for (int attempt = 0; attempt < 1000; attempt++) {
			MessageQueue::get_singleton()->flush();
			if (ObjectDB::get_object_count() == objects_before) {
				break;
			}
			OS::get_singleton()->delay_usec(1000);
		}
		CHECK(ObjectDB::get_object_count() == objects_before); // No request, step, resource or load token is left.
	}

	for (const String &path : paths) {
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[ResourceLoader] A threaded request gotten while its task ends does not leak the load token") {
	const String path = _save("load_request_get_early");
	MessageQueue::get_singleton()->flush();
	const int objects_before = ObjectDB::get_object_count();

	for (int round = 0; round < 20; round++) {
		REQUIRE(ResourceLoader::load_threaded_request(path) == OK);
		// The task may be the last owner of its token after the get.
		Ref<Resource> loaded = ResourceLoader::load_threaded_get(path);
		CHECK(loaded.is_valid());
		loaded.unref();
		for (int attempt = 0; attempt < 1000; attempt++) {
			MessageQueue::get_singleton()->flush(); // Frees the token the task let go.
			if (ObjectDB::get_object_count() == objects_before) {
				break;
			}
			OS::get_singleton()->delay_usec(1000);
		}
		CHECK(ObjectDB::get_object_count() == objects_before);
	}
	DirAccess::remove_absolute(path);
}

} // namespace TestLoadRequest
