/**************************************************************************/
/*  test_transition_screen.cpp                                            */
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

#include "core/io/resource_loader.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_transition_screen)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/preloads.h"
#include "core/io/resource_database.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/load_request_observer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/transition_screen.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestTransitionScreen {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static String _scene_dir() {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("test_transition_screen");
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

// Saves a scene whose root is a plain node with the given name; returns its path.
static String _save_scene(const String &p_file, const String &p_root_name) {
	Node *root = memnew(Node);
	root->set_name(p_root_name);
	Ref<PackedScene> packed;
	packed.instantiate();
	packed->pack(root);
	memdelete(root);
	const String path = _scene_dir().path_join(p_file);
	CHECK(ResourceSaver::save(packed, path) == OK);
	return path;
}

// One emission without arguments, for SIGNAL_CHECK (a nested initializer list would be flattened).
static Array _one_emission() {
	Array emissions;
	emissions.push_back(Array());
	return emissions;
}

static bool _is_alive(ObjectID p_id) {
	return ObjectDB::get_instance(p_id) != nullptr;
}

// Runs frames of `p_delta` seconds until `p_done` returns true, for at most 30 seconds (slow or sanitizer runners);
// loading may run on threads or, without threads, one file per frame.
template <typename F>
static void _run_until(F p_done, double p_delta = 0.0) {
	const uint64_t end_msec = OS::get_singleton()->get_ticks_msec() + 30000;
	while (!p_done() && OS::get_singleton()->get_ticks_msec() < end_msec) {
		SceneTree::get_singleton()->process(p_delta);
		OS::get_singleton()->delay_usec(500);
	}
}

static void _run_until_freed(ObjectID p_id, double p_delta = 0.05) {
	_run_until([p_id]() { return !_is_alive(p_id); }, p_delta);
}

static void _run_until_state(TransitionScreen *p_screen, TransitionScreen::State p_state, double p_delta = 0.0) {
	_run_until([p_screen, p_state]() { return p_screen->get_state() >= p_state; }, p_delta);
}

TEST_CASE("[SceneTree][TransitionScreen] Defaults, overrides and clamped durations") {
	TransitionScreen *screen = memnew(TransitionScreen);
	CHECK(screen->get_layer() == 100);
	CHECK(screen->get_process_mode() == Node::PROCESS_MODE_ALWAYS);
	CHECK(screen->get_next_scene().is_empty());
	CHECK(screen->get_min_duration() == doctest::Approx(0.0));
	CHECK(screen->get_fade_in_duration() == doctest::Approx(0.3));
	CHECK(screen->get_fade_out_duration() == doctest::Approx(0.3));
	CHECK_FALSE(screen->is_skippable());
	CHECK(screen->is_auto_finish());
	CHECK_FALSE(screen->is_free_current_scene_before_loading());
	CHECK(screen->get_preload_assets().is_null());
	CHECK(screen->get_state() == TransitionScreen::STATE_IDLE);
	REQUIRE(screen->get_load_progress().is_valid());
	CHECK(screen->get_load_progress() == screen->get_load_progress()); // Live: the same request on every call.
	CHECK(screen->get_load_progress()->get_state() == LoadRequest::STATE_IDLE);

	screen->set_min_duration(-1.0);
	screen->set_fade_in_duration(-2.0);
	screen->set_fade_out_duration(-3.0);
	CHECK(screen->get_min_duration() == doctest::Approx(0.0));
	CHECK(screen->get_fade_in_duration() == doctest::Approx(0.0));
	CHECK(screen->get_fade_out_duration() == doctest::Approx(0.0));
	memdelete(screen);

	SplashScreen *splash = memnew(SplashScreen);
	CHECK(splash->get_min_duration() == doctest::Approx(2.0));
	CHECK(splash->get_fade_in_duration() == doctest::Approx(0.0));
	CHECK(splash->is_skippable());
	memdelete(splash);

	LoadingScreen *loading = memnew(LoadingScreen);
	CHECK(loading->get_tip_label().is_empty());
	CHECK(loading->get_tips().is_empty());
	CHECK(loading->get_tip_interval() == doctest::Approx(5.0));
	CHECK(loading->get_current_tip().is_empty());
	loading->set_tip_interval(-1.0);
	CHECK(loading->get_tip_interval() == doctest::Approx(0.0));
	memdelete(loading);
}

TEST_CASE("[SceneTree][TransitionScreen] Without a next scene: fade in, wait, fade out, free") {
	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_fade_in_duration(0.4);
	screen->set_fade_out_duration(0.4);
	screen->set_min_duration(0.2);
	const ObjectID id = screen->get_instance_id();
	SIGNAL_WATCH(screen, "started");
	SIGNAL_WATCH(screen, "loaded");
	SIGNAL_WATCH(screen, "finished");

	SceneTree::get_singleton()->get_root()->add_child(screen);
	CHECK(screen->get_fade() == doctest::Approx(0.0));
	CHECK(screen->get_state() == TransitionScreen::STATE_IDLE);

	SceneTree::get_singleton()->process(0.1); // First frame starts; its delta is not counted.
	SIGNAL_CHECK("started", _one_emission());
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_IN);

	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(0.5));

	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(1.0));
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED);
	CHECK(screen->get_load_progress()->get_steps().is_empty()); // Nothing to load: loaded at once.
	SIGNAL_CHECK("loaded", _one_emission());

	SceneTree::get_singleton()->process(0.1);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED); // 0.1 of 0.2 s fully visible.

	SceneTree::get_singleton()->process(0.1);
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_OUT);
	CHECK(screen->get_fade() == doctest::Approx(1.0));

	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(0.5));
	SIGNAL_CHECK_FALSE("finished");

	SceneTree::get_singleton()->process(0.2);
	SIGNAL_CHECK("finished", _one_emission());
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(_is_alive(id)); // Freed: the watcher's connections are gone with it.
}

TEST_CASE("[SceneTree][TransitionScreen] Changes the current scene while fully visible") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next.tscn", "NextScene");
	Node *old_scene = memnew(Node);
	old_scene->set_name("OldScene");
	tree->add_current_scene(old_scene);
	const ObjectID old_id = old_scene->get_instance_id();

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.1);
	const ObjectID id = screen->get_instance_id();
	tree->get_root()->add_child(screen);

	_run_until_state(screen, TransitionScreen::STATE_FADING_OUT);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_FADING_OUT);
	CHECK(screen->get_load_progress()->get_state() == LoadRequest::STATE_FINISHED);
	CHECK(screen->get_load_progress()->get_ratio() == doctest::Approx(1.0));
	tree->process(0.0); // The new scene is added at the end of the frame of the change.
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("NextScene"));
	CHECK_FALSE(_is_alive(old_id));
	CHECK(screen->is_inside_tree()); // Still there for the fade-out.

	_run_until_freed(id);
	CHECK_FALSE(_is_alive(id));
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][TransitionScreen] As the current scene it survives the change; auto_finish waits for finish()") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_manual.tscn", "ManualNext");
	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	screen->set_auto_finish(false);
	const ObjectID id = screen->get_instance_id();
	tree->add_current_scene(screen);

	_run_until_state(screen, TransitionScreen::STATE_LOADED);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_LOADED);
	tree->process(1.0);
	tree->process(1.0);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED); // Waits for finish().
	CHECK(tree->get_current_scene() == screen);

	screen->finish();
	tree->process(0.0);
	tree->process(0.0);
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("ManualNext"));
	CHECK_FALSE(_is_alive(id)); // Fade-out of 0 s: freed right after the change.
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][TransitionScreen] Skippable: a key press ends min_duration") {
	SceneTree *tree = SceneTree::get_singleton();
	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(1.0);
	screen->set_min_duration(100.0);
	screen->set_skippable(true);
	tree->get_root()->add_child(screen);
	SIGNAL_WATCH(screen, "skipped");

	tree->process(0.0);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED);
	SEND_GUI_KEY_EVENT(Key::A);
	SIGNAL_CHECK("skipped", _one_emission());
	tree->process(0.0);
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_OUT);

	SIGNAL_UNWATCH(screen, "skipped");
	memdelete(screen);
}

TEST_CASE("[SceneTree][TransitionScreen] Free the current scene before loading; never load its own scene") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_low_memory.tscn", "LowMemoryNext");
	Node *old_scene = memnew(Node);
	tree->add_current_scene(old_scene);
	const ObjectID old_id = old_scene->get_instance_id();

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	screen->set_free_current_scene_before_loading(true);
	screen->set_auto_finish(false);
	tree->get_root()->add_child(screen);
	tree->process(0.0);
	tree->process(0.0);
	CHECK(tree->get_current_scene() == nullptr);
	CHECK_FALSE(_is_alive(old_id));
	_run_until_state(screen, TransitionScreen::STATE_LOADED);
	const ObjectID id = screen->get_instance_id();
	screen->finish();
	_run_until_freed(id);
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("LowMemoryNext"));
	tree->unload_current_scene();

	// A screen whose next scene is its own file does not change the scene.
	TransitionScreen *self_loop = memnew(TransitionScreen);
	self_loop->set_scene_file_path(path);
	self_loop->set_next_scene(path);
	self_loop->set_fade_in_duration(0.0);
	self_loop->set_fade_out_duration(0.0);
	const ObjectID loop_id = self_loop->get_instance_id();
	tree->get_root()->add_child(self_loop);
	_run_until_freed(loop_id);
	CHECK(tree->get_current_scene() == nullptr);
}

static void _add_message(void *p_messages, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	static_cast<PackedStringArray *>(p_messages)->push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
}

TEST_CASE("[SceneTree][TransitionScreen] SceneTree.change_scene_with_transition()") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_tree.tscn", "TreeNext");
	Node *old_scene = memnew(Node);
	tree->add_current_scene(old_scene);
	const int child_count = tree->get_root()->get_child_count();

	ERR_PRINT_OFF;
	CHECK(tree->change_scene_with_transition(String(), Ref<PackedScene>()) == ERR_INVALID_PARAMETER);
	Node *not_a_screen = memnew(Node);
	Ref<PackedScene> wrong;
	wrong.instantiate();
	wrong->pack(not_a_screen);
	memdelete(not_a_screen);
	CHECK(tree->change_scene_with_transition(path, wrong) == ERR_INVALID_PARAMETER);
	CHECK(tree->change_scene_with_transition(_scene_dir().path_join("missing.tscn"), Ref<PackedScene>()) == ERR_CANT_OPEN);
	Ref<PackedScene> empty;
	empty.instantiate();
	PackedStringArray messages;
	ErrorHandlerList handler;
	handler.errfunc = _add_message;
	handler.userdata = &messages;
	add_error_handler(&handler);
	CHECK(tree->change_scene_with_transition(path, empty) == ERR_CANT_CREATE);
	remove_error_handler(&handler);
	CHECK(messages.has("The transition scene can't be instantiated."));
	ERR_PRINT_ON;

	// Null transition scene: built-in black fade. A second transition is rejected while it runs.
	REQUIRE(tree->change_scene_with_transition(path, Ref<PackedScene>()) == OK);
	ERR_PRINT_OFF;
	CHECK(tree->change_scene_with_transition(path, Ref<PackedScene>()) == ERR_BUSY);
	ERR_PRINT_ON;
	tree->process(0.0); // Added deferred.
	REQUIRE(tree->get_root()->get_child_count() == child_count + 1);
	TransitionScreen *screen = Object::cast_to<TransitionScreen>(tree->get_root()->get_child(child_count));
	REQUIRE(screen != nullptr);
	CHECK(screen->get_next_scene() == path);
	CHECK(screen->get_child_count() == 1);
	_run_until_freed(screen->get_instance_id());
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("TreeNext"));
	tree->unload_current_scene();
}

static int covered_calls = 0;

static void _count_covered_call() {
	covered_calls++;
}

TEST_CASE("[SceneTree][TransitionScreen] Started without a path the scene always stays") {
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_scene = memnew(Node);
	old_scene->set_name("KeptScene");
	tree->add_current_scene(old_scene);

	// A splash without a next scene would change to the main scene, and this one would free the current scene first.
	SplashScreen *splash = memnew(SplashScreen);
	splash->set_name("Splash");
	splash->set_next_scene(_save_scene("next_ignored.tscn", "IgnoredNext"));
	splash->set_free_current_scene_before_loading(true);
	splash->set_min_duration(0.0);
	splash->set_fade_out_duration(0.1);
	Ref<PackedScene> packed;
	packed.instantiate();
	packed->pack(splash);
	memdelete(splash);

	covered_calls = 0;
	Error err = FAILED;
	TransitionScreen *screen = TransitionScreen::start_transition(tree, String(), packed, callable_mp_static(&_count_covered_call), true, err);
	REQUIRE(screen != nullptr);
	CHECK(err == OK);
	_run_until_freed(screen->get_instance_id());
	CHECK(covered_calls == 1);
	CHECK(tree->get_current_scene() == old_scene);
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][LoadingScreen] An observed bar, tips and the preload list") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_loading.tscn", "LoadingNext");
	const String asset_path = _save_scene("asset.tscn", "Asset");
	ResourceDatabase *database = ResourceDatabase::get_singleton();
	REQUIRE(database != nullptr);
	database->clear();

	LoadingScreen *screen = memnew(LoadingScreen);
	ProgressBar *bar = memnew(ProgressBar);
	bar->set_name("Bar");
	bar->set_max(200.0);
	screen->add_child(bar);
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	observer->set_source(LoadRequestObserver::SOURCE_RUNNING_TRANSITION);
	bar->add_child(observer);
	Label *label = memnew(Label);
	label->set_name("Tip");
	screen->add_child(label);
	screen->set_tip_label(NodePath("Tip"));
	screen->set_tips(PackedStringArray({ "first", "second" }));
	screen->set_tip_interval(1.0);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(10.0);
	screen->set_auto_finish(false);
	Ref<Preloads> preloads;
	preloads.instantiate();
	preloads->set_paths(PackedStringArray({ asset_path }));
	screen->set_preload_assets(preloads);
	tree->get_root()->add_child(screen);

	CHECK(label->get_text() == "first");
	CHECK(screen->get_current_tip() == "first");
	CHECK(observer->get_progress() == screen->get_load_progress());
	CHECK(bar->get_value() == doctest::Approx(0.0));
	tree->process(0.6);
	tree->process(0.6);
	CHECK(label->get_text() == "second");
	tree->process(1.0);
	CHECK(label->get_text() == "first");

	_run_until_state(screen, TransitionScreen::STATE_LOADED);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_LOADED);
	CHECK(bar->get_value() == doctest::Approx(200.0));
	CHECK(database->has_resource(asset_path));

	const ObjectID id = screen->get_instance_id();
	screen->finish();
	tree->process(0.0);
	tree->process(0.0);
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("LoadingNext"));
	memdelete(screen);
	CHECK_FALSE(_is_alive(id));
	tree->unload_current_scene();
	database->clear();
}

TEST_CASE("[SceneTree][TransitionScreen] A failed load emits load_failed, not loaded, and keeps the scene") {
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_scene = memnew(Node);
	old_scene->set_name("KeptScene");
	tree->add_current_scene(old_scene);

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(_scene_dir().path_join("missing.tscn"));
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.5);
	const ObjectID id = screen->get_instance_id();
	SIGNAL_WATCH(screen, "loaded");
	SIGNAL_WATCH(screen, "load_failed");
	SIGNAL_WATCH(screen, "finished");
	tree->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	_run_until_state(screen, TransitionScreen::STATE_FADING_OUT);
	ERR_PRINT_ON;
	CHECK(screen->get_load_error() != OK);
	CHECK(screen->get_load_progress()->get_state() == LoadRequest::STATE_FAILED);
	SIGNAL_CHECK_FALSE("loaded");
	Array failed;
	failed.push_back(Array({ int(screen->get_load_error()) }));
	SIGNAL_CHECK("load_failed", failed);
	tree->process(0.5); // Fades out over the unchanged scene.
	SIGNAL_CHECK("finished", _one_emission());
	CHECK_FALSE(_is_alive(id));
	CHECK(tree->get_current_scene() == old_scene); // Unchanged.
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][TransitionScreen] A missing preload asset does not stop the scene change") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_missing_asset.tscn", "MissingAssetNext");
	ResourceDatabase *database = ResourceDatabase::get_singleton();
	REQUIRE(database != nullptr);
	database->clear();

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	Ref<Preloads> preloads;
	preloads.instantiate();
	preloads->set_paths(PackedStringArray({ _scene_dir().path_join("missing_asset.tscn") }));
	screen->set_preload_assets(preloads);
	const Ref<LoadRequest> request = screen->get_load_progress();
	const ObjectID id = screen->get_instance_id();
	SIGNAL_WATCH(screen, "loaded");
	SIGNAL_WATCH(screen, "load_failed");
	tree->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	_run_until_freed(id);
	ERR_PRINT_ON;
	CHECK_FALSE(_is_alive(id)); // Did not hang in STATE_LOADING.
	SIGNAL_CHECK("loaded", _one_emission());
	SIGNAL_CHECK_FALSE("load_failed");
	CHECK(request->get_step(SNAME("assets"))->get_state() == LoadRequest::STATE_FAILED);
	CHECK(request->get_step(SNAME("scene"))->get_state() == LoadRequest::STATE_FINISHED);
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("MissingAssetNext"));
	tree->unload_current_scene();
	database->clear();
}

TEST_CASE("[SceneTree][TransitionScreen] A request canceled by a script is not restarted") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_scene = memnew(Node);
	old_scene->set_name("KeptScene");
	tree->add_current_scene(old_scene);

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(_save_scene("next_canceled.tscn", "CanceledNext"));
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	const Ref<LoadRequest> request = screen->get_load_progress();
	request->add_custom(SNAME("server"));
	request->cancel();
	const ObjectID id = screen->get_instance_id();
	SIGNAL_WATCH(screen, "load_failed");
	tree->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	_run_until_freed(id);
	ERR_PRINT_ON;
	CHECK_FALSE(_is_alive(id));
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	// The step never ran, but its request was canceled: that is the cause below. The step follows when the screen is freed.
	CHECK(request->get_step(SNAME("scene"))->get_state() == LoadRequest::STATE_CANCELED);
	Array failed;
	failed.push_back(Array({ int(enabled ? ERR_CANCELED : ERR_SKIP) }));
	SIGNAL_CHECK("load_failed", failed);
	CHECK(tree->get_current_scene() == old_scene);
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][TransitionScreen] A request that ended before the screen opened never starts the scene") {
	bool enabled = false;
	SUBCASE("Exact causes off") {}
	SUBCASE("Exact causes on") {
		enabled = true;
	}
	SpecificErrors specific_errors(enabled);
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_scene = memnew(Node);
	old_scene->set_name("KeptScene");
	tree->add_current_scene(old_scene);

	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(_save_scene("next_not_started.tscn", "NotStartedNext"));
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	const Ref<LoadRequest> request = screen->get_load_progress();
	const Ref<LoadRequest> server = request->add_custom(SNAME("server"));
	request->start();
	server->finish();
	_run_until([&request]() { return request->get_state() == LoadRequest::STATE_FINISHED; });
	REQUIRE(request->get_state() == LoadRequest::STATE_FINISHED);
	const ObjectID id = screen->get_instance_id();
	SIGNAL_WATCH(screen, "load_failed");
	tree->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	_run_until_freed(id);
	ERR_PRINT_ON;
	CHECK_FALSE(_is_alive(id));
	Array failed;
	failed.push_back(Array({ int(enabled ? ERR_NOT_STARTED : ERR_SKIP) }));
	SIGNAL_CHECK("load_failed", failed);
	CHECK(tree->get_current_scene() == old_scene);
	tree->unload_current_scene();
}

TEST_CASE("[SceneTree][TransitionScreen] One transition at a time; input does not reach the covered scene") {
	SceneTree *tree = SceneTree::get_singleton();
	TransitionScreen *first = memnew(TransitionScreen);
	first->set_fade_in_duration(0.0);
	first->set_fade_out_duration(1.0);
	first->set_auto_finish(false);
	tree->get_root()->add_child(first);
	TransitionScreen *second = memnew(TransitionScreen);
	const ObjectID second_id = second->get_instance_id();
	tree->get_root()->add_child(second);

	ERR_PRINT_OFF;
	tree->process(0.0);
	tree->process(0.0);
	ERR_PRINT_ON;
	CHECK(first->get_state() == TransitionScreen::STATE_LOADED);
	CHECK_FALSE(_is_alive(second_id)); // Ignored and freed.

	SEND_GUI_KEY_EVENT(Key::A);
	CHECK(tree->get_root()->is_input_handled()); // Not skippable, still blocked.
	CHECK(first->get_state() == TransitionScreen::STATE_LOADED);

	first->finish();
	tree->process(0.0);
	CHECK(first->get_state() == TransitionScreen::STATE_FADING_OUT);
	SEND_GUI_KEY_EVENT(Key::A);
	CHECK_FALSE(tree->get_root()->is_input_handled()); // The new scene gets input while the screen fades out.
	memdelete(first);
}

TEST_CASE("[SceneTree][TransitionScreen] A screen inside the current scene runs from the root; freeing releases the load") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("next_from_level.tscn", "FromLevelNext");
	Node *level = memnew(Node);
	tree->add_current_scene(level);
	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_fade_out_duration(0.0);
	const ObjectID id = screen->get_instance_id();
	level->add_child(screen);

	tree->process(0.0); // Moves to the root (deferred).
	CHECK(screen->get_parent() == tree->get_root());
	CHECK(screen->get_state() == TransitionScreen::STATE_IDLE);
	_run_until_freed(id);
	CHECK_FALSE(_is_alive(id));
	REQUIRE(tree->get_current_scene() != nullptr);
	CHECK(tree->get_current_scene()->get_name() == StringName("FromLevelNext"));
	tree->unload_current_scene();

	// Freed while loading: the request is canceled and its load is released once the file is done. A custom step that
	// never completes keeps the request running, with and without threads.
	TransitionScreen *freed = memnew(TransitionScreen);
	freed->set_next_scene(path);
	freed->set_fade_in_duration(0.0);
	const Ref<LoadRequest> freed_request = freed->get_load_progress();
	freed_request->add_custom(SNAME("never"));
	tree->get_root()->add_child(freed);
	_run_until([&freed_request]() { return freed_request->is_running(); });
	REQUIRE(freed_request->is_running());
	CHECK(freed->get_state() == TransitionScreen::STATE_LOADING);
	memdelete(freed);
	CHECK(freed_request->get_state() == LoadRequest::STATE_CANCELED);
	_run_until([&path]() { return ResourceLoader::load_threaded_get_status(path) == ResourceLoader::THREAD_LOAD_INVALID_RESOURCE; });
	CHECK(ResourceLoader::load_threaded_get_status(path) == ResourceLoader::THREAD_LOAD_INVALID_RESOURCE);
}

static AnimationPlayer *_add_player(TransitionScreen *p_screen, double p_intro_length, double p_outro_length) {
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("Player");
	Ref<AnimationLibrary> library;
	library.instantiate();
	Ref<Animation> intro;
	intro.instantiate();
	intro->set_length(p_intro_length);
	library->add_animation("intro", intro);
	Ref<Animation> outro;
	outro.instantiate();
	outro->set_length(p_outro_length);
	library->add_animation("outro", outro);
	player->add_animation_library("", library);
	p_screen->add_child(player);
	p_screen->set_animation_player(NodePath("Player"));
	return player;
}

TEST_CASE("[SceneTree][TransitionScreen] Animations replace the built-in fade; their length sets the duration") {
	TransitionScreen *screen = memnew(TransitionScreen);
	CHECK(screen->get_animation_player().is_empty());
	CHECK(screen->get_intro_animation() == StringName());
	CHECK(screen->get_outro_animation() == StringName());
	AnimationPlayer *player = _add_player(screen, 1.0, 0.5);
	screen->set_intro_animation("intro");
	screen->set_outro_animation("outro");
	screen->set_min_duration(0.2);
	screen->set_fade_in_duration(10.0); // Ignored with an animation.
	screen->set_fade_out_duration(10.0);
	const ObjectID id = screen->get_instance_id();
	SceneTree::get_singleton()->get_root()->add_child(screen);

	SceneTree::get_singleton()->process(0.1); // Starts.
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_IN);
	CHECK(player->get_current_animation() == "intro");
	SceneTree::get_singleton()->process(0.5);
	CHECK(screen->get_fade() == doctest::Approx(0.5));
	SceneTree::get_singleton()->process(0.5);
	CHECK(screen->get_fade() < 1.0f); // The phase ends when the player reports the end of the animation.
	SceneTree::get_singleton()->process(0.0);
	CHECK(screen->get_fade() == doctest::Approx(1.0));
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED);

	SceneTree::get_singleton()->process(0.2); // Waited min_duration, no next scene: the outro starts.
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_OUT);
	CHECK(player->get_current_animation() == "outro");
	SceneTree::get_singleton()->process(0.25);
	CHECK(screen->get_fade() == doctest::Approx(0.5));
	SceneTree::get_singleton()->process(0.25);
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(_is_alive(id));
}

TEST_CASE("[SceneTree][TransitionScreen] An animation without length or a looping one runs as the built-in fade") {
	TransitionScreen *screen = memnew(TransitionScreen);
	AnimationPlayer *player = _add_player(screen, 0.0, 0.5);
	player->get_animation("outro")->set_loop_mode(Animation::LOOP_LINEAR);
	screen->set_intro_animation("intro");
	screen->set_outro_animation("outro");
	screen->set_fade_in_duration(0.4);
	screen->set_fade_out_duration(0.4);
	const ObjectID id = screen->get_instance_id();
	SceneTree::get_singleton()->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	SceneTree::get_singleton()->process(0.1); // Starts; the zero-length intro falls back.
	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(0.5)); // The built-in fade-in (0.4 s), not an animation wait.
	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(1.0));
	SceneTree::get_singleton()->process(0.0);
	SceneTree::get_singleton()->process(0.2); // The looping outro falls back too.
	ERR_PRINT_ON;
	CHECK(screen->get_fade() == doctest::Approx(0.5));
	SceneTree::get_singleton()->process(0.2);
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(_is_alive(id));
}

TEST_CASE("[SceneTree][TransitionScreen] A missing animation falls back to the built-in fade; mixed phases work") {
	TransitionScreen *screen = memnew(TransitionScreen);
	_add_player(screen, 1.0, 0.5);
	screen->set_intro_animation("missing");
	screen->set_outro_animation("outro");
	screen->set_fade_in_duration(0.4);
	screen->set_fade_out_duration(10.0);
	const ObjectID id = screen->get_instance_id();
	SceneTree::get_singleton()->get_root()->add_child(screen);

	ERR_PRINT_OFF;
	SceneTree::get_singleton()->process(0.1);
	ERR_PRINT_ON;
	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(0.5)); // Built-in fade-in over 0.4 s.
	SceneTree::get_singleton()->process(0.2);
	CHECK(screen->get_fade() == doctest::Approx(1.0));
	SceneTree::get_singleton()->process(0.0);
	SceneTree::get_singleton()->process(0.25);
	CHECK(screen->get_fade() == doctest::Approx(0.5)); // Outro animation (0.5 s), not the 10 s fade.
	SceneTree::get_singleton()->process(0.25);
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(_is_alive(id));

	// Built-in outro after an animated intro starts opaque.
	TransitionScreen *second = memnew(TransitionScreen);
	_add_player(second, 0.2, 0.2);
	second->set_intro_animation("intro");
	second->set_fade_out_duration(0.4);
	const ObjectID second_id = second->get_instance_id();
	SceneTree::get_singleton()->get_root()->add_child(second);
	SceneTree::get_singleton()->process(0.1);
	SceneTree::get_singleton()->process(0.2);
	SceneTree::get_singleton()->process(0.0);
	CHECK(second->get_state() == TransitionScreen::STATE_FADING_OUT);
	CHECK(second->get_fade() == doctest::Approx(1.0));
	SceneTree::get_singleton()->process(0.2);
	CHECK(second->get_fade() == doctest::Approx(0.5));
	_run_until_freed(second_id);
	CHECK_FALSE(_is_alive(second_id));
}

TEST_CASE("[SceneTree][TransitionScreen] The live request covers the scene, the preload assets and custom steps") {
	SceneTree *tree = SceneTree::get_singleton();
	const String path = _save_scene("progress_next.tscn", "ProgressNext");
	ResourceDatabase *database = ResourceDatabase::get_singleton();
	REQUIRE(database != nullptr);
	database->clear();

	LoadingScreen *screen = memnew(LoadingScreen);
	Label *counter = memnew(Label);
	counter->set_name("Count");
	screen->add_child(counter);
	LoadRequestObserver *observer = memnew(LoadRequestObserver);
	observer->set_source(LoadRequestObserver::SOURCE_RUNNING_TRANSITION);
	counter->add_child(observer);
	screen->set_next_scene(path);
	screen->set_fade_in_duration(0.0);
	screen->set_auto_finish(false);
	Ref<Preloads> preloads;
	preloads.instantiate();
	const String asset_path = _save_scene("progress_asset.tscn", "ProgressAsset");
	preloads->set_paths(PackedStringArray({ asset_path }));
	screen->set_preload_assets(preloads);
	const Ref<LoadRequest> request = screen->get_load_progress();
	const Ref<LoadRequest> server = request->add_custom(SNAME("server")); // As a script on the screen would in `_ready()`.
	tree->get_root()->add_child(screen);
	CHECK(counter->get_text() == "0 / 1"); // The custom step is known before the transition starts (never "0 / 0").

	_run_until([&request]() { return request->is_running(); }); // Starts the transition and the request.
	REQUIRE(request->is_running());
	const Ref<LoadRequest> scene_step = request->get_step(SNAME("scene"));
	const Ref<LoadRequest> assets_step = request->get_step(SNAME("assets"));
	REQUIRE(scene_step.is_valid());
	REQUIRE(assets_step.is_valid());
	float last_ratio = 0.0f;
	_run_until([&]() {
		CHECK(request->get_ratio() >= last_ratio); // Never goes back.
		CHECK(request->get_ratio() < 1.0f);
		last_ratio = request->get_ratio();
		return scene_step->is_finished() && assets_step->is_finished();
	});
	REQUIRE(scene_step->is_finished());
	REQUIRE(assets_step->is_finished());
	tree->process(0.0);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADING); // Waits for the custom step.
	CHECK(request->is_running());
	server->complete_unit();
	tree->process(0.0);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_LOADED);
	CHECK(screen->get_load_progress() == request); // The same request for the whole transition.
	CHECK(request->get_ratio() == doctest::Approx(1.0));
	CHECK(database->has_resource(asset_path));
	CHECK(request->get_total_count() >= 3); // The scene file and its node, one asset file, one custom unit.
	CHECK(request->get_completed_count() == request->get_total_count());
	CHECK(counter->get_text() == vformat("%d / %d", request->get_completed_count(), request->get_total_count()));

	memdelete(screen);
	database->clear();
}

TEST_CASE("[SceneTree][TransitionScreen] Ready-made templates are complete scenes") {
	const Ref<PackedScene> splash_scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
	REQUIRE(splash_scene.is_valid());
	SplashScreen *splash = Object::cast_to<SplashScreen>(splash_scene->instantiate());
	REQUIRE(splash != nullptr);
	CHECK(splash->get_node_or_null(NodePath("Background")) != nullptr);
	CHECK(splash->get_node_or_null(NodePath("Content/Logo")) != nullptr); // Godot's boot logo without a project image.
	CHECK(splash->get_node_or_null(NodePath("Content/Column")) == nullptr); // No project name and no icon.
	AnimationPlayer *splash_player = Object::cast_to<AnimationPlayer>(splash->get_node_or_null(splash->get_animation_player()));
	REQUIRE(splash_player != nullptr);
	CHECK(splash_player->has_animation(splash->get_intro_animation()));
	CHECK(splash_player->has_animation(splash->get_outro_animation()));
	memdelete(splash);

	const Ref<PackedScene> loading_scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_LOADING);
	REQUIRE(loading_scene.is_valid());
	LoadingScreen *loading = Object::cast_to<LoadingScreen>(loading_scene->instantiate());
	REQUIRE(loading != nullptr);
	CHECK(Object::cast_to<Label>(loading->get_node_or_null(loading->get_tip_label())) != nullptr);
	CHECK(Object::cast_to<ProgressBar>(loading->get_node_or_null(NodePath("Content/Column/ProgressBar"))) != nullptr);
	CHECK(Object::cast_to<Label>(loading->get_node_or_null(NodePath("Content/Column/Count"))) != nullptr);
	// The bar and the count each show the running transition through an observer.
	const char *const observed[2] = { "Content/Column/ProgressBar/LoadRequestObserver", "Content/Column/Count/LoadRequestObserver" };
	for (const char *observer_path : observed) {
		const LoadRequestObserver *observer = Object::cast_to<LoadRequestObserver>(loading->get_node_or_null(NodePath(observer_path)));
		REQUIRE(observer != nullptr);
		CHECK(observer->get_source() == LoadRequestObserver::SOURCE_RUNNING_TRANSITION);
	}
	CHECK(loading->get_tips().size() > 0);
	CHECK(loading->get_animation_player() == NodePath("AnimationPlayer"));
	memdelete(loading);

	ERR_PRINT_OFF;
	CHECK(TransitionScreen::create_template(TransitionScreen::TEMPLATE_MAX).is_null());
	ERR_PRINT_ON;
}

// Sets a project setting for one test and restores it.
struct BootSplashSettingScope {
	String name;
	Variant previous;
	bool existed = false;
	BootSplashSettingScope(const String &p_name, const Variant &p_value) :
			name(p_name) {
		existed = ProjectSettings::get_singleton()->has_setting(name);
		if (existed) {
			previous = ProjectSettings::get_singleton()->get_setting(name);
		}
		ProjectSettings::get_singleton()->set_setting(name, p_value);
	}
	~BootSplashSettingScope() {
		ProjectSettings::get_singleton()->set_setting(name, existed ? previous : Variant());
	}
};

static TextureRect *_instantiate_splash_logo(const Ref<PackedScene> &p_scene, SplashScreen **r_root) {
	*r_root = Object::cast_to<SplashScreen>(p_scene->instantiate());
	REQUIRE(*r_root != nullptr);
	return Object::cast_to<TextureRect>((*r_root)->get_node_or_null(NodePath("Content/Logo")));
}

TEST_CASE("[SceneTree][TransitionScreen] The splash template follows the boot splash settings") {
	SUBCASE("The stretch mode maps to the logo") {
		struct Expected {
			int setting;
			TextureRect::StretchMode stretch;
			TextureRect::ExpandMode expand;
		};
		const Expected expected[6] = {
			{ 0, TextureRect::STRETCH_KEEP_CENTERED, TextureRect::EXPAND_KEEP_SIZE },
			{ 1, TextureRect::STRETCH_KEEP_ASPECT_CENTERED, TextureRect::EXPAND_IGNORE_SIZE },
			{ 2, TextureRect::STRETCH_KEEP_ASPECT_CENTERED, TextureRect::EXPAND_FIT_WIDTH_PROPORTIONAL },
			{ 3, TextureRect::STRETCH_KEEP_ASPECT_CENTERED, TextureRect::EXPAND_FIT_HEIGHT_PROPORTIONAL },
			{ 4, TextureRect::STRETCH_KEEP_ASPECT_COVERED, TextureRect::EXPAND_IGNORE_SIZE },
			{ 5, TextureRect::STRETCH_SCALE, TextureRect::EXPAND_IGNORE_SIZE },
		};
		for (const Expected &entry : expected) {
			BootSplashSettingScope scope("application/boot_splash/stretch_mode", entry.setting);
			const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
			REQUIRE(scene.is_valid());
			SplashScreen *root = nullptr;
			TextureRect *logo = _instantiate_splash_logo(scene, &root);
			REQUIRE(logo != nullptr);
			CHECK(logo->get_stretch_mode() == entry.stretch);
			CHECK(logo->get_expand_mode() == entry.expand);
			memdelete(root);
		}
	}

	SUBCASE("The filter and the background color are read") {
		BootSplashSettingScope filter("application/boot_splash/use_filter", false);
		BootSplashSettingScope color("application/boot_splash/bg_color", Color(0.2f, 0.4f, 0.6f));
		const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
		REQUIRE(scene.is_valid());
		SplashScreen *root = nullptr;
		TextureRect *logo = _instantiate_splash_logo(scene, &root);
		REQUIRE(logo != nullptr);
		CHECK(logo->get_texture_filter() == CanvasItem::TEXTURE_FILTER_NEAREST);
		const ColorRect *background = Object::cast_to<ColorRect>(root->get_node_or_null(NodePath("Background")));
		REQUIRE(background != nullptr);
		CHECK(background->get_color().is_equal_approx(Color(0.2f, 0.4f, 0.6f)));
		memdelete(root);
	}

	SUBCASE("The default logo is embedded, not a file, and fills the screen") {
		const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
		REQUIRE(scene.is_valid());
		SplashScreen *root = nullptr;
		TextureRect *logo = _instantiate_splash_logo(scene, &root);
		REQUIRE(logo != nullptr);
		REQUIRE(logo->get_texture().is_valid());
		CHECK(logo->get_texture()->get_path().is_empty()); // The editor saves it as splash_logo.png.
		CHECK(logo->get_texture_filter() == CanvasItem::TEXTURE_FILTER_LINEAR);
		CHECK(logo->get_anchor(SIDE_RIGHT) == doctest::Approx(1.0));
		CHECK(logo->get_anchor(SIDE_BOTTOM) == doctest::Approx(1.0));
		memdelete(root);
	}

	SUBCASE("The boot image setting replaces the Godot logo") {
		Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
		const Ref<ImageTexture> texture = ImageTexture::create_from_image(image);
		const String path = TestUtils::get_temp_path("boot_splash_image.res");
		REQUIRE(ResourceSaver::save(texture, path) == OK);
		BootSplashSettingScope boot_image("application/boot_splash/image", path);
		const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
		REQUIRE(scene.is_valid());
		SplashScreen *root = nullptr;
		TextureRect *logo = _instantiate_splash_logo(scene, &root);
		REQUIRE(logo != nullptr);
		REQUIRE(logo->get_texture().is_valid());
		CHECK(logo->get_texture()->get_path() == path);
		memdelete(root);
	}

	SUBCASE("show_image off creates no logo") {
		BootSplashSettingScope show_image("application/boot_splash/show_image", false);
		const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_SPLASH);
		REQUIRE(scene.is_valid());
		SplashScreen *root = nullptr;
		TextureRect *logo = _instantiate_splash_logo(scene, &root);
		CHECK(logo == nullptr);
		CHECK(root->get_node_or_null(NodePath("Background")) != nullptr);
		memdelete(root);
	}

	SUBCASE("The loading template keeps its column and ignores the splash image options") {
		BootSplashSettingScope show_image("application/boot_splash/show_image", false);
		const Ref<PackedScene> scene = TransitionScreen::create_template(TransitionScreen::TEMPLATE_LOADING);
		REQUIRE(scene.is_valid());
		Node *root = scene->instantiate();
		REQUIRE(root != nullptr);
		CHECK(root->get_node_or_null(NodePath("Content/Column/Title")) != nullptr);
		memdelete(root);
	}
}

} // namespace TestTransitionScreen
