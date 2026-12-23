/**************************************************************************/
/*  test_transition_screen_tweener.cpp                                    */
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

TEST_FORCE_LINK(test_transition_screen_tweener)

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/animation/tween.h"
#include "scene/gui/color_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/transition_screen.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"

namespace TestTransitionScreenTweener {

static PackedStringArray call_log;

static void _log(const String &p_text) {
	call_log.push_back(p_text);
}

static Callable _logger(const String &p_text) {
	return callable_mp_static(&_log).bind(p_text);
}

static TransitionScreen *_find_screen() {
	Window *root = SceneTree::get_singleton()->get_root();
	for (int i = root->get_child_count() - 1; i >= 0; i--) {
		TransitionScreen *screen = Object::cast_to<TransitionScreen>(root->get_child(i));
		if (screen && !screen->is_queued_for_deletion()) {
			return screen;
		}
	}
	return nullptr;
}

static String _current_scene_name() {
	const Node *scene = SceneTree::get_singleton()->get_current_scene();
	return scene ? String(scene->get_name()) : String("none");
}

// Logs what a player would see at the moment of the callback.
static void _log_covered() {
	const TransitionScreen *screen = _find_screen();
	call_log.push_back(vformat("covered %s %d", _current_scene_name(), screen ? int(screen->get_fade() * 100.0f) : -1));
}

static void _log_scene() {
	call_log.push_back("after " + _current_scene_name());
}

// Collects the messages of errors and warnings, and keeps them out of the console.
struct Messages {
	ErrorHandlerList handler;
	PackedStringArray errors;
	PackedStringArray warnings;

	static void _add(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		Messages *self = static_cast<Messages *>(p_self);
		const String text = String::utf8(p_message && p_message[0] ? p_message : p_error);
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings.push_back(text);
		} else {
			self->errors.push_back(text);
		}
	}

	Messages() {
		handler.errfunc = _add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~Messages() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// A current scene named "OldScene" and an empty log; everything is gone again at the end.
struct TestWorld {
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_scene = memnew(Node);
	ObjectID old_id = old_scene->get_instance_id();

	TestWorld() {
		call_log.clear();
		old_scene->set_name("OldScene");
		tree->add_current_scene(old_scene);
	}
	~TestWorld() {
		TransitionScreen *screen = _find_screen();
		if (screen) {
			memdelete(screen);
		}
		tree->process(0.0);
		tree->unload_current_scene();
		call_log.clear();
	}
};

static String _path(const String &p_file) {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("test_transition_screen_tweener");
	DirAccess::make_dir_recursive_absolute(dir);
	return dir.path_join(p_file);
}

// Packs and frees the node.
static Ref<PackedScene> _pack(Node *p_root) {
	if (String(p_root->get_name()).is_empty()) {
		p_root->set_name("Root");
	}
	Ref<PackedScene> packed;
	packed.instantiate();
	packed->pack(p_root);
	memdelete(p_root);
	return packed;
}

// Saves a scene with one node named "NextScene"; returns its path.
static String _save_next_scene() {
	Node *root = memnew(Node);
	root->set_name("NextScene");
	const String path = _path("next.tscn");
	CHECK(ResourceSaver::save(_pack(root), path) == OK);
	return path;
}

static Ref<PackedScene> _make_screen(bool p_auto_finish = true, bool p_skippable = false, double p_fade_out = 0.1) {
	TransitionScreen *screen = memnew(TransitionScreen);
	screen->set_fade_in_duration(0.1);
	screen->set_fade_out_duration(p_fade_out);
	screen->set_auto_finish(p_auto_finish);
	screen->set_skippable(p_skippable);
	return _pack(screen);
}

// Runs frames until `p_done` returns true, for at most 30 seconds: loading may run on threads.
template <typename F>
static void _run_until(F p_done, double p_delta = 0.05) {
	const uint64_t end_msec = OS::get_singleton()->get_ticks_msec() + 30000;
	while (!p_done() && OS::get_singleton()->get_ticks_msec() < end_msec) {
		SceneTree::get_singleton()->process(p_delta);
		OS::get_singleton()->delay_usec(500);
	}
}

static void _run_frames(int p_count) {
	for (int i = 0; i < p_count; i++) {
		SceneTree::get_singleton()->process(0.05);
	}
}

static void _run_until_ended(const Ref<Tween> &p_tween) {
	_run_until([&p_tween]() { return !p_tween->is_valid(); });
	CHECK_FALSE(p_tween->is_valid());
}

// Runs until the screen is fully visible and waits there; returns it.
static TransitionScreen *_run_until_loaded() {
	_run_until([]() { return _find_screen() && _find_screen()->get_state() >= TransitionScreen::STATE_LOADED; });
	TransitionScreen *screen = _find_screen();
	REQUIRE(screen != nullptr);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_LOADED);
	return screen;
}

static void _run_until_screen_gone() {
	_run_until([]() { return _find_screen() == nullptr; });
	CHECK(_find_screen() == nullptr);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-1, 3: Runs between other steps and changes the scene in the dark") {
	TestWorld world;
	const String path = _save_next_scene();
	Ref<Tween> tween = world.tree->create_tween();
	tween->tween_callback(_logger("before"));
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(path, _make_screen());
	REQUIRE(step.is_valid());
	CHECK(step->get_error() == OK); // Before the start.
	Ref<TransitionScreenTweener> chained = step->set_covered_callback(callable_mp_static(&_log_covered));
	CHECK(chained == step);
	tween->tween_callback(callable_mp_static(&_log_scene));

	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "before", "covered OldScene 100", "after NextScene" }));
	CHECK(step->get_error() == OK);
	CHECK(ObjectDB::get_instance(world.old_id) == nullptr);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-2: The next step waits until the picture is back") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(_save_next_scene(), _make_screen(false));
	tween->tween_callback(_logger("after"));

	TransitionScreen *screen = _run_until_loaded();
	const ObjectID screen_id = screen->get_instance_id();
	SIGNAL_WATCH(step.ptr(), "finished");
	_run_frames(40);
	CHECK(call_log.is_empty()); // However long it takes.
	SIGNAL_CHECK_FALSE("finished");
	CHECK(step->get_error() == OK);

	screen->finish();
	_run_until([screen_id]() {
		const TransitionScreen *running = ObjectDB::get_instance<TransitionScreen>(screen_id);
		return !running || running->get_state() == TransitionScreen::STATE_COMPLETED || !call_log.is_empty();
	});
	CHECK(call_log.is_empty()); // Not while it fades out.
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("finished", emissions);
	SIGNAL_UNWATCH(step.ptr(), "finished");
	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "after" }));
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-4, 5: Without a path the scene stays; the callback runs once, covered") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(true, false, 0.0));
	step->set_covered_callback(_logger("replaced"));
	step->set_covered_callback(callable_mp_static(&_log_covered)); // The last one counts.

	_run_until([]() { return !call_log.is_empty(); });
	TransitionScreen *screen = _find_screen();
	REQUIRE(screen != nullptr);
	CHECK(screen->get_fade() == doctest::Approx(1.0)); // The frame of the jump is drawn covered, even with a fade of 0 s.
	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "covered OldScene 100" }));
	CHECK(world.tree->get_current_scene() == world.old_scene);
	CHECK(step->get_error() == OK);

	// With a path, too: one covered frame after the change.
	call_log.clear();
	tween = world.tree->create_tween();
	step = tween->tween_transition_screen(_save_next_scene(), _make_screen(true, false, 0.0));
	step->set_covered_callback(callable_mp_static(&_log_covered));
	_run_until([]() { return !call_log.is_empty(); });
	screen = _find_screen();
	REQUIRE(screen != nullptr);
	CHECK(screen->get_fade() == doctest::Approx(1.0));
	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "covered OldScene 100" }));
	CHECK(_current_scene_name() == "NextScene");
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-5: The callback does not wait for auto_finish without a path; an empty one removes it") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(false));
	step->set_covered_callback(callable_mp_static(&_log_covered));
	TransitionScreen *screen = _run_until_loaded();
	CHECK(call_log == PackedStringArray({ "covered OldScene 100" }));
	screen->finish();
	_run_until_ended(tween);
	CHECK(call_log.size() == 1);

	call_log.clear();
	tween = world.tree->create_tween();
	step = tween->tween_transition_screen(_save_next_scene(), _make_screen());
	step->set_covered_callback(callable_mp_static(&_log_covered));
	step->set_covered_callback(Callable());
	_run_until_ended(tween);
	CHECK(call_log.is_empty());
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-5: The object of the callback was freed") {
	TestWorld world;
	Node *target = memnew(Node);
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen());
	step->set_covered_callback(Callable(target, "queue_free"));
	tween->tween_callback(_logger("after"));
	memdelete(target);
	Messages messages;
	_run_until_ended(tween);
	CHECK(messages.errors == PackedStringArray({ "The object of the covered callback no longer exists. The callback is skipped." }));
	CHECK(call_log == PackedStringArray({ "after" }));
	CHECK(_find_screen() == nullptr);
	CHECK(step->get_error() == OK);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-6: A black fade by default, or an own screen scene unchanged") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(_save_next_scene(), Ref<PackedScene>());
	_run_until([]() { return _find_screen() != nullptr; });
	TransitionScreen *screen = _find_screen();
	REQUIRE(screen != nullptr);
	CHECK(screen->get_fade_in_duration() == doctest::Approx(0.3));
	CHECK(screen->get_fade_out_duration() == doctest::Approx(0.3));
	REQUIRE(screen->get_child_count() == 1);
	const ColorRect *background = Object::cast_to<ColorRect>(screen->get_child(0));
	REQUIRE(background != nullptr);
	CHECK(background->get_color() == Color(0, 0, 0));
	_run_until_ended(tween);

	LoadingScreen *own = memnew(LoadingScreen);
	own->set_name("Wipe");
	own->set_layer(50);
	own->set_fade_in_duration(0.2);
	own->set_tips(PackedStringArray({ "tip" }));
	tween = world.tree->create_tween();
	tween->tween_transition_screen(_save_next_scene(), _pack(own));
	_run_until([]() { return _find_screen() != nullptr; });
	const LoadingScreen *running = Object::cast_to<LoadingScreen>(_find_screen());
	REQUIRE(running != nullptr);
	CHECK(running->get_name() == StringName("Wipe"));
	CHECK(running->get_layer() == 50);
	CHECK(running->get_fade_in_duration() == doctest::Approx(0.2));
	CHECK(running->get_current_tip() == "tip");
	_run_until_ended(tween);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-7: The picture comes back without the tween") {
	TestWorld world;
	Node *bound = memnew(Node);
	world.tree->get_root()->add_child(bound);
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(_save_next_scene(), _make_screen(false));
	step->set_covered_callback(callable_mp_static(&_log_covered));
	tween->tween_callback(callable_mp_static(&_log_scene));

	SUBCASE("The tween is killed in the dark") {
		TransitionScreen *screen = _run_until_loaded();
		tween->kill();
		step.unref();
		tween.unref();
		_run_frames(2);
		screen->finish();
		_run_until_screen_gone();
		_run_frames(3);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100" })); // Later steps do not run.
	}
	SUBCASE("The node of the tween is gone") {
		tween->bind_node(bound);
		TransitionScreen *screen = _run_until_loaded();
		memdelete(bound);
		bound = nullptr;
		_run_frames(2);
		screen->finish();
		_run_until_screen_gone();
		_run_frames(3);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100" }));
	}
	SUBCASE("The game is paused") {
		TransitionScreen *screen = _run_until_loaded();
		world.tree->set_pause(true);
		screen->finish();
		_run_until_screen_gone();
		_run_frames(3);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100" })); // The tween waits.
		world.tree->set_pause(false);
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100", "after NextScene" }));
		CHECK(step->get_error() == OK);
	}
	SUBCASE("The tween is paused") {
		TransitionScreen *screen = _run_until_loaded();
		tween->pause();
		screen->finish();
		_run_until_screen_gone();
		_run_frames(3);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100" }));
		tween->play();
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100", "after NextScene" }));
	}
	CHECK(_current_scene_name() == "NextScene");
	if (bound) {
		memdelete(bound);
	}
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-8: Another script changes the scene, or frees the screen") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(false));
	step->set_covered_callback(callable_mp_static(&_log_covered));
	tween->tween_callback(callable_mp_static(&_log_scene));
	TransitionScreen *screen = _run_until_loaded();

	SUBCASE("Another scene") {
		Node *other = memnew(Node);
		other->set_name("OtherScene");
		CHECK(world.tree->change_scene_to_node(other) == OK);
		_run_frames(2);
		screen->finish();
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100", "after OtherScene" }));
		CHECK(step->get_error() == OK);
	}
	SUBCASE("The screen is freed") {
		screen->queue_free();
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "covered OldScene 100", "after OldScene" }));
		CHECK(step->get_error() == ERR_SKIP);
	}
	CHECK(_find_screen() == nullptr);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-9, 11: A step that cannot start is skipped, and get_error() tells why") {
	TestWorld world;
	const String missing = _path("missing.tscn");
	Ref<PackedScene> not_a_screen = _pack(memnew(Node));
	Ref<PackedScene> empty;
	empty.instantiate();
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> wrong_path = tween->tween_transition_screen(missing, Ref<PackedScene>());
	wrong_path->set_covered_callback(callable_mp_static(&_log_covered));
	Ref<TransitionScreenTweener> wrong_root = tween->tween_transition_screen(_save_next_scene(), not_a_screen);
	Ref<TransitionScreenTweener> no_nodes = tween->tween_transition_screen(_save_next_scene(), empty);
	tween->tween_callback(callable_mp_static(&_log_scene));
	SIGNAL_WATCH(wrong_path.ptr(), "finished");
	const int child_count = world.tree->get_root()->get_child_count();

	Messages messages;
	_run_until_ended(tween);
	CHECK(messages.errors.has(vformat("The next scene \"%s\" does not exist. This step is skipped.", missing)));
	CHECK(messages.errors.has("The root node of the transition scene must be a TransitionScreen, LoadingScreen or SplashScreen. This step is skipped."));
	CHECK(messages.errors.has("The transition scene can't be instantiated. This step is skipped."));
	CHECK(wrong_path->get_error() == ERR_CANT_OPEN);
	CHECK(wrong_root->get_error() == ERR_INVALID_PARAMETER);
	CHECK(no_nodes->get_error() == ERR_CANT_CREATE);
	CHECK(call_log == PackedStringArray({ "after OldScene" }));
	CHECK(world.tree->get_root()->get_child_count() == child_count); // No screen was added.
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("finished", emissions);
	SIGNAL_UNWATCH(wrong_path.ptr(), "finished");
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-10, 11: A scene that cannot be loaded") {
	TestWorld world;
	const String broken = _path("broken.tscn");
	{
		Ref<FileAccess> file = FileAccess::open(broken, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("this is not a scene");
	}
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(broken, _make_screen());
	step->set_covered_callback(callable_mp_static(&_log_covered));
	tween->tween_callback(callable_mp_static(&_log_scene));

	Messages messages;
	_run_until_ended(tween);
	CHECK_FALSE(messages.errors.is_empty());
	CHECK(step->get_error() != OK);
	CHECK(call_log == PackedStringArray({ "after OldScene" })); // The callback is not called.
	CHECK(world.tree->get_current_scene() == world.old_scene);
	CHECK(_find_screen() == nullptr);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-12: A second transition does not disturb the first one") {
	TestWorld world;
	Ref<Tween> first = world.tree->create_tween();
	Ref<TransitionScreenTweener> first_step = first->tween_transition_screen(_save_next_scene(), _make_screen(false));
	TransitionScreen *screen = _run_until_loaded();

	Ref<Tween> second = world.tree->create_tween();
	Ref<TransitionScreenTweener> second_step = second->tween_transition_screen(String(), Ref<PackedScene>());
	second_step->set_covered_callback(callable_mp_static(&_log_covered));
	second->tween_callback(_logger("second goes on"));
	Messages messages;
	_run_until_ended(second);
	CHECK(messages.errors == PackedStringArray({ "A scene transition is already running. This step is skipped." }));
	CHECK(second_step->get_error() == ERR_BUSY);
	CHECK(call_log == PackedStringArray({ "second goes on" }));
	CHECK(_find_screen() == screen);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED);

	screen->finish();
	_run_until_ended(first);
	CHECK(first_step->get_error() == OK);
	CHECK(_current_scene_name() == "NextScene");
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-13: A warning when later steps are lost with the old scene") {
	TestWorld world;
	Node *door = memnew(Node);
	door->set_name("Door");
	world.old_scene->add_child(door);
	const String path = _save_next_scene();
	const PackedStringArray lost = { "The tween is bound to \"Door\", which is part of the scene that is left. Its later steps will not run. Create the tween with get_tree().create_tween()." };
	Ref<Tween> tween = world.tree->create_tween();
	Messages messages;

	SUBCASE("Bound, and a step follows") {
		tween->bind_node(door);
		tween->tween_transition_screen(path, _make_screen());
		tween->tween_callback(_logger("lost"));
		_run_until_ended(tween);
		CHECK(messages.warnings == lost);
	}
	SUBCASE("Bound, and another round follows") {
		tween->bind_node(door);
		tween->set_loops(2);
		tween->tween_transition_screen(path, _make_screen());
		_run_until_ended(tween);
		CHECK(messages.warnings == lost);
	}
	SUBCASE("Bound, as the last step") {
		tween->bind_node(door);
		tween->tween_transition_screen(path, _make_screen());
		_run_until_ended(tween);
		CHECK(messages.warnings.is_empty());
	}
	SUBCASE("Not bound") {
		tween->tween_transition_screen(path, _make_screen());
		tween->tween_callback(_logger("not lost"));
		_run_until_ended(tween);
		CHECK(messages.warnings.is_empty());
		CHECK(call_log == PackedStringArray({ "not lost" }));
	}
	_run_until_screen_gone();
	CHECK(messages.errors.is_empty());
	CHECK_FALSE(call_log.has("lost"));
	CHECK(_current_scene_name() == "NextScene");
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-14: A warning when nothing happens behind the screen") {
	TestWorld world;
	Messages messages;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen());
	_run_until([]() { return _find_screen() != nullptr; });
	CHECK(_find_screen() != nullptr); // It still runs.
	_run_until_ended(tween);
	CHECK(messages.warnings == PackedStringArray({ "Nothing happens behind the transition screen. Pass the path of a scene, or set a covered callback." }));
	CHECK(messages.errors.is_empty());
	CHECK(step->get_error() == OK);

	messages.warnings.clear();
	tween = world.tree->create_tween();
	step = tween->tween_transition_screen(String(), _make_screen());
	step->set_covered_callback(callable_mp_static(&_log_covered));
	_run_until_ended(tween);
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-15: The covered scene gets no input; skipping works") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(false, true, 1.0));
	step->set_covered_callback(callable_mp_static(&_log_covered));
	TransitionScreen *screen = _run_until_loaded();
	_run_frames(5);
	CHECK(screen->get_state() == TransitionScreen::STATE_LOADED);
	SEND_GUI_KEY_EVENT(Key::A); // Skips the waiting.
	CHECK(world.tree->get_root()->is_input_handled());
	_run_frames(1);
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_OUT);
	SEND_GUI_KEY_EVENT(Key::A);
	CHECK_FALSE(world.tree->get_root()->is_input_handled());
	_run_until_ended(tween);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-16: Starts from a pause menu") {
	TestWorld world;
	world.tree->set_pause(true);
	Ref<Tween> tween = world.tree->create_tween();
	tween->set_pause_mode(Tween::TWEEN_PAUSE_PROCESS);
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(_save_next_scene(), _make_screen());
	tween->tween_callback(callable_mp_static(&_log_scene));
	_run_until_ended(tween);
	CHECK(world.tree->is_paused());
	world.tree->set_pause(false);
	CHECK(step->get_error() == OK);
	CHECK(call_log == PackedStringArray({ "after NextScene" }));
}

TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-18: Loops and parallel steps") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();

	SUBCASE("Every round starts a new transition") {
		tween->set_loops(3);
		Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen());
		step->set_covered_callback(_logger("covered"));
		tween->tween_callback(_logger("after"));
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "covered", "after", "covered", "after", "covered", "after" }));
		CHECK(step->get_error() == OK);
	}
	SUBCASE("A parallel step runs at the same time") {
		Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(false));
		step->set_covered_callback(_logger("covered"));
		tween->parallel();
		tween->tween_callback(_logger("parallel"));
		tween->tween_callback(_logger("after"));
		TransitionScreen *screen = _run_until_loaded();
		CHECK(call_log == PackedStringArray({ "parallel", "covered" }));
		screen->finish();
		_run_until_ended(tween);
		CHECK(call_log == PackedStringArray({ "parallel", "covered", "after" }));
	}
	SUBCASE("A skipped step in an endless loop does not block the game") {
		tween->set_loops(0);
		tween->tween_transition_screen(_path("missing.tscn"), Ref<PackedScene>());
		Messages messages;
		_run_frames(3);
		CHECK(tween->is_valid());
		CHECK(messages.errors.size() == 4); // One per round: at the first start and after each of the three frames.
		tween->kill();
		_run_frames(1);
	}
}

#ifdef TOOLS_ENABLED // Else `is_editor_hint()` is always false.
TEST_CASE("[SceneTree][TransitionScreenTweener] REQ-19: Nothing is covered in the editor") {
	TestWorld world;
	const int child_count = world.tree->get_root()->get_child_count();
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(_save_next_scene(), Ref<PackedScene>());
	tween->tween_callback(_logger("after"));
	{
		Messages messages;
		const bool editor_hint = Engine::get_singleton()->is_editor_hint();
		Engine::get_singleton()->set_editor_hint(true);
		tween->custom_step(0.1);
		tween->custom_step(0.1);
		Engine::get_singleton()->set_editor_hint(editor_hint);
		CHECK(messages.errors == PackedStringArray({ "A transition screen does not run in the editor. This step is skipped." }));
	}
	CHECK(step->get_error() == ERR_UNAVAILABLE);
	CHECK(call_log == PackedStringArray({ "after" }));
	_run_frames(2);
	CHECK(world.tree->get_root()->get_child_count() == child_count);
	CHECK(world.tree->get_current_scene() == world.old_scene);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][TransitionScreenTweener] With a time scale of 0 the transition and the tween wait") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen());
	step->set_covered_callback(_logger("covered"));
	tween->tween_callback(_logger("after"));
	_run_until([]() { return _find_screen() && _find_screen()->get_fade() > 0.0f; });
	const TransitionScreen *screen = _find_screen();
	REQUIRE(screen != nullptr);
	REQUIRE(screen->get_state() == TransitionScreen::STATE_FADING_IN);

	const float fade = screen->get_fade();
	for (int i = 0; i < 20; i++) {
		world.tree->process(0.0); // The main loop multiplies the delta by `Engine.time_scale`.
	}
	CHECK(_find_screen() == screen);
	CHECK(screen->get_state() == TransitionScreen::STATE_FADING_IN);
	CHECK(screen->get_fade() == doctest::Approx(fade));
	CHECK(tween->is_valid());
	CHECK(call_log.is_empty());

	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "covered", "after" }));
	CHECK(step->get_error() == OK);
}

TEST_CASE("[SceneTree][TransitionScreenTweener] A callback set after the start counts for the next round") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	tween->set_loops(2);
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen());
	step->set_covered_callback(_logger("first"));
	_run_until([]() { return _find_screen() != nullptr; });
	CHECK(call_log.is_empty()); // Started, but not covered yet.
	step->set_covered_callback(_logger("second"));
	_run_until_ended(tween);
	CHECK(call_log == PackedStringArray({ "first", "second" }));
}

TEST_CASE("[SceneTree][TransitionScreenTweener] A tween restarted in the dark is not ended by its old screen") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), _make_screen(false));
	step->set_covered_callback(_logger("covered"));
	tween->tween_callback(_logger("after"));
	TransitionScreen *screen = _run_until_loaded();

	tween->stop();
	tween->play();
	{
		Messages messages;
		_run_until_ended(tween);
		CHECK(messages.errors == PackedStringArray({ "A scene transition is already running. This step is skipped." }));
	}
	CHECK(step->get_error() == ERR_BUSY);
	CHECK(call_log == PackedStringArray({ "covered", "after" }));
	CHECK(_find_screen() == screen);

	screen->finish();
	_run_until_screen_gone();
	CHECK(step->get_error() == ERR_BUSY); // The old screen does not change the result of the second run.
}

TEST_CASE("[SceneTree][TransitionScreenTweener] The path can be a UID") {
	TestWorld world;
	const String path = _save_next_scene();
	const ResourceUID::ID id = ResourceUID::get_singleton()->create_id();
	ResourceUID::get_singleton()->add_id(id, path);
	Ref<Tween> tween = world.tree->create_tween();
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(ResourceUID::get_singleton()->id_to_text(id), _make_screen());
	_run_until_ended(tween);
	ResourceUID::get_singleton()->remove_id(id);
	CHECK(step->get_error() == OK);
	CHECK(_current_scene_name() == "NextScene");
}

TEST_CASE("[SceneTree][TransitionScreenTweener] An ended tween takes no more steps") {
	TestWorld world;
	Ref<Tween> tween = world.tree->create_tween();
	tween->kill();
	Messages messages;
	Ref<TransitionScreenTweener> step = tween->tween_transition_screen(String(), Ref<PackedScene>());
	CHECK(step.is_null());
	CHECK(messages.errors.size() == 1);
}

} // namespace TestTransitionScreenTweener
