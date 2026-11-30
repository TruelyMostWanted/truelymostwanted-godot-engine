/**************************************************************************/
/*  test_cutscene.cpp                                                     */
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

TEST_FORCE_LINK(test_cutscene)

#include "core/input/input_event.h"
#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/animation_player.h"
#include "scene/main/cutscene_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation_library.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestCutscene {

TEST_CASE("[Cutscene] Source, validation and the voice track of a video") {
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	CHECK(cutscene->get_source() == Cutscene::SOURCE_NONE);
	CHECK(cutscene->validate().size() == 1);
	CHECK(cutscene->is_skippable());
	CHECK(cutscene->get_skip_hold_time() == doctest::Approx(0.0));
	cutscene->set_skip_hold_time(-1.0);
	CHECK(cutscene->get_skip_hold_time() == doctest::Approx(0.0));

	// The animation is a text field with suggestions in the Inspector (no StringName "&" label).
	List<PropertyInfo> properties;
	cutscene->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == "animation") {
			CHECK(property.hint == PROPERTY_HINT_ENUM_SUGGESTION);
		}
	}

	cutscene->set_animation("intro");
	CHECK(cutscene->get_source() == Cutscene::SOURCE_ANIMATION);
	CHECK(cutscene->get_length() == doctest::Approx(-1.0)); // Only the AnimationPlayer of the scene knows it.
	cutscene->set_scene_path("res://cutscenes/door.tscn");
	CHECK(cutscene->get_source() == Cutscene::SOURCE_SCENE);
	CHECK(cutscene->validate().is_empty());
	cutscene->set_video_path("res://cutscenes/ending.ogv");
	CHECK(cutscene->get_source() == Cutscene::SOURCE_VIDEO);
	CHECK(cutscene->validate().size() == 1); // Scene and video at once.
	cutscene->set_scene_path(String());
	CHECK(cutscene->validate().is_empty());

	CHECK(cutscene->get_video_audio_track() == -1); // No tracks: the player's audio_track stays.
	cutscene->set_video_audio_locales(PackedStringArray({ "en", "de", "fr" }));
	TranslationServer *ts = TranslationServer::get_singleton();
	ts->set_locale_for("audio", "de_AT");
	CHECK(cutscene->get_video_audio_track() == 1); // The parent locale.
	ts->set_locale_for("audio", "fr");
	CHECK(cutscene->get_video_audio_track() == 2);
	ts->clear_locale_for("audio");

	cutscene->set_video_audio_locales(PackedStringArray({ "en", "en", "" }));
	CHECK(cutscene->validate().size() == 2); // A duplicate and an empty locale.
}

// A parent with a target and an AnimationPlayer: "intro" (1 s) moves the target and has method keys at 0.5 s and 1 s.
static AnimationPlayer *_make_scene(Node *p_parent, Node2D *&r_target) {
	r_target = memnew(Node2D);
	r_target->set_name("Target");
	p_parent->add_child(r_target);
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("Animation");
	p_parent->add_child(player);

	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(1.0);
	const int value_track = animation->add_track(Animation::TYPE_VALUE);
	animation->track_set_path(value_track, NodePath("Target:position:x"));
	animation->track_insert_key(value_track, 0.0, 0.0);
	animation->track_insert_key(value_track, 1.0, 10.0);
	const int method_track = animation->add_track(Animation::TYPE_METHOD);
	animation->track_set_path(method_track, NodePath("Target"));
	Dictionary middle;
	middle["method"] = "set_meta";
	middle["args"] = Array({ "middle", true });
	animation->track_insert_key(method_track, 0.5, middle);
	Dictionary last;
	last["method"] = "set_meta";
	last["args"] = Array({ "last", true });
	animation->track_insert_key(method_track, 1.0, last);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("intro", animation);
	player->add_animation_library("", library);
	return player;
}

TEST_CASE("[SceneTree][CutscenePlayer] Skipping an animation applies its end state and the last method keys") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Node *stage = memnew(Node);
	root->add_child(stage);
	Node2D *target = nullptr;
	AnimationPlayer *animation_player = _make_scene(stage, target);
	SubtitlePlayer *subtitles = memnew(SubtitlePlayer);
	subtitles->set_name("Subtitles");
	stage->add_child(subtitles);
	CutscenePlayer *cutscenes = memnew(CutscenePlayer);
	stage->add_child(cutscenes);
	cutscenes->set_animation_player(NodePath("../Animation"));
	cutscenes->set_subtitle_player(NodePath("../Subtitles"));

	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_animation("intro");
	cutscenes->set_cutscene(cutscene);

	Array no_args;
	no_args.push_back(Array());
	SIGNAL_WATCH(cutscenes, "started");
	SIGNAL_WATCH(cutscenes, "skipped");
	SIGNAL_WATCH(cutscenes, "finished");
	cutscenes->play();
	SIGNAL_CHECK("started", no_args);
	CHECK(cutscenes->is_playing());
	CHECK(animation_player->is_playing());
	CHECK(subtitles->get_sync_node() == NodePath("../Animation")); // The subtitles follow the clock.

	cutscenes->skip();
	// No flush: the last method key ran before `skipped` and `finished` (deferred keys are run at once on a skip).
	CHECK(bool(target->get_meta("last", false)));
	SIGNAL_CHECK("skipped", no_args);
	SIGNAL_CHECK("finished", no_args);
	CHECK_FALSE(cutscenes->is_playing());
	CHECK_FALSE(animation_player->is_playing());
	CHECK(target->get_position().x == doctest::Approx(10.0));
	CHECK(bool(target->get_meta("last", false)));
	CHECK_FALSE(bool(target->get_meta("middle", false))); // Keys in between are not called.
	CHECK(subtitles->get_sync_node() == NodePath()); // Restored.

	// Not skippable: skip() does nothing, stop() ends it without signals.
	cutscene->set_skippable(false);
	cutscenes->play();
	cutscenes->skip();
	CHECK(cutscenes->is_playing());
	SIGNAL_DISCARD("finished");
	cutscenes->stop();
	CHECK_FALSE(cutscenes->is_playing());
	SIGNAL_CHECK_FALSE("finished");

	// A missing animation finishes at once, so a waiting flow graph goes on.
	cutscene->set_animation("missing");
	ERR_PRINT_OFF;
	cutscenes->play();
	ERR_PRINT_ON;
	SIGNAL_CHECK("finished", no_args);

	SIGNAL_UNWATCH(cutscenes, "started");
	SIGNAL_UNWATCH(cutscenes, "skipped");
	SIGNAL_UNWATCH(cutscenes, "finished");
	memdelete(stage);
}

TEST_CASE("[SceneTree][CutscenePlayer] Natural end, hold to skip, freed while playing") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Node *stage = memnew(Node);
	root->add_child(stage);
	Node2D *target = nullptr;
	AnimationPlayer *animation_player = _make_scene(stage, target);
	SubtitlePlayer *subtitles = memnew(SubtitlePlayer);
	subtitles->set_name("Subtitles");
	stage->add_child(subtitles);
	CutscenePlayer *cutscenes = memnew(CutscenePlayer);
	stage->add_child(cutscenes);
	cutscenes->set_animation_player(NodePath("../Animation"));
	cutscenes->set_subtitle_player(NodePath("../Subtitles"));
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_animation("intro");
	cutscenes->set_cutscene(cutscene);

	Array no_args;
	no_args.push_back(Array());
	SIGNAL_WATCH(cutscenes, "skipped");
	SIGNAL_WATCH(cutscenes, "finished");
	SIGNAL_WATCH(cutscenes, "skip_progress");

	// Played to the end: every method key runs, `finished` without `skipped`.
	cutscenes->play();
	animation_player->advance(1.5);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("finished", no_args);
	SIGNAL_CHECK_FALSE("skipped");
	CHECK(bool(target->get_meta("middle", false)));
	CHECK(subtitles->get_sync_node() == NodePath());

	// Hold to skip: skip_progress while the action is held, skipped at 1.0.
	cutscene->set_skip_hold_time(0.5);
	cutscenes->play();
	Ref<InputEventAction> press;
	press.instantiate();
	press->set_action("ui_cancel");
	press->set_pressed(true);
	root->push_input(press);
	Array zero_progress;
	zero_progress.push_back(Array({ 0.0 }));
	SIGNAL_CHECK("skip_progress", zero_progress);
	SceneTree::get_singleton()->process(0.3);
	CHECK(cutscenes->is_playing());
	SIGNAL_DISCARD("skip_progress");
	SceneTree::get_singleton()->process(0.3);
	SIGNAL_CHECK("skipped", no_args);
	SIGNAL_CHECK("finished", no_args);
	CHECK_FALSE(cutscenes->is_playing());
	SIGNAL_DISCARD("skip_progress");
	press->set_pressed(false);
	root->push_input(press);

	SIGNAL_UNWATCH(cutscenes, "skipped");
	SIGNAL_UNWATCH(cutscenes, "finished");
	SIGNAL_UNWATCH(cutscenes, "skip_progress");

	// Freed while playing: the subtitles get their sync node back.
	cutscenes->play();
	CHECK(subtitles->get_sync_node() == NodePath("../Animation"));
	memdelete(cutscenes);
	CHECK(subtitles->get_sync_node() == NodePath());
	CHECK_FALSE(animation_player->is_playing());
	memdelete(stage);
}

// One frame of the main loop for the sliced scene build of a LoadRequest.
static void _frame() {
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	MessageQueue::get_singleton()->flush();
	OS::get_singleton()->delay_usec(500); // The files load on worker threads.
}

TEST_CASE("[SceneTree][CutscenePlayer] Scene cutscene: loaded, autoplay held back, skip while loading, unloadable video") {
	// A door scene whose player autoplays "open" (1 s, position.x 0 -> 10).
	Node2D *door = memnew(Node2D);
	door->set_name("Door");
	AnimationPlayer *door_player = memnew(AnimationPlayer);
	door_player->set_name("Player");
	door->add_child(door_player);
	door_player->set_owner(door);
	Ref<Animation> open;
	open.instantiate();
	open->set_length(1.0);
	const int track = open->add_track(Animation::TYPE_VALUE);
	open->track_set_path(track, NodePath(".:position:x"));
	open->track_insert_key(track, 0.0, 0.0);
	open->track_insert_key(track, 1.0, 10.0);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("open", open);
	door_player->add_animation_library("", library);
	door_player->set_autoplay("open");
	Ref<PackedScene> packed;
	packed.instantiate();
	CHECK(packed->pack(door) == OK);
	memdelete(door);
	const String path = TestUtils::get_temp_path("cutscene_door.tscn");
	CHECK(ResourceSaver::save(packed, path) == OK);

	Window *root = SceneTree::get_singleton()->get_root().ptr();
	CutscenePlayer *cutscenes = memnew(CutscenePlayer);
	root->add_child(cutscenes);
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_scene_path(path); // Empty animation: the autoplay animation.
	cutscenes->set_cutscene(cutscene);
	CHECK(cutscene->get_length() == doctest::Approx(1.0)); // Read from the packed scene.

	Array no_args;
	no_args.push_back(Array());
	SIGNAL_WATCH(cutscenes, "started");
	SIGNAL_WATCH(cutscenes, "skipped");
	SIGNAL_WATCH(cutscenes, "finished");

	// Played: starts once loaded, under the cutscene player, with the autoplay of the instance cleared.
	cutscenes->play();
	CHECK(cutscenes->is_playing());
	SIGNAL_CHECK_FALSE("started"); // Still loading.
	for (int frame = 0; frame < 4000 && cutscenes->get_child_count() == 0; frame++) {
		_frame();
	}
	SIGNAL_CHECK("started", no_args);
	REQUIRE(cutscenes->get_child_count() == 1);
	Node2D *instance = Object::cast_to<Node2D>(cutscenes->get_child(0));
	REQUIRE(instance != nullptr);
	AnimationPlayer *instance_player = Object::cast_to<AnimationPlayer>(instance->get_node(NodePath("Player")));
	CHECK(instance_player->get_autoplay() == StringName());
	CHECK(instance_player->get_current_animation() == StringName("open"));
	instance_player->advance(1.5);
	SIGNAL_CHECK("finished", no_args);
	SIGNAL_CHECK_FALSE("skipped");
	CHECK(instance->is_queued_for_deletion());
	SceneTree::get_singleton()->process(0.0); // Frees the instance.

	// Skipped while loading: remembered, then the end state at once.
	cutscenes->play();
	cutscenes->skip();
	CHECK(cutscenes->is_playing());
	SIGNAL_CHECK_FALSE("skipped");
	for (int frame = 0; frame < 4000 && cutscenes->is_playing(); frame++) {
		_frame();
	}
	SIGNAL_CHECK("skipped", no_args);
	SIGNAL_CHECK("finished", no_args);
	REQUIRE(cutscenes->get_child_count() == 1);
	instance = Object::cast_to<Node2D>(cutscenes->get_child(0));
	CHECK(instance->get_position().x == doctest::Approx(10.0));
	SceneTree::get_singleton()->process(0.0);
	SIGNAL_DISCARD("started");

	// A video that does not load: an error, and `finished` so a waiting graph goes on.
	cutscene->set_scene_path(String());
	cutscene->set_video_path("res://cutscene_missing.ogv");
	ERR_PRINT_OFF;
	cutscenes->play();
	for (int frame = 0; frame < 4000 && cutscenes->is_playing(); frame++) {
		_frame();
	}
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("started");
	SIGNAL_CHECK("finished", no_args);
	CHECK_FALSE(cutscenes->is_playing());

	SIGNAL_UNWATCH(cutscenes, "started");
	SIGNAL_UNWATCH(cutscenes, "skipped");
	SIGNAL_UNWATCH(cutscenes, "finished");
	memdelete(cutscenes);
}

} // namespace TestCutscene
