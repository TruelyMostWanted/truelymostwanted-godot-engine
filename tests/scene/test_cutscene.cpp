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

#include "core/object/message_queue.h"
#include "core/string/translation_server.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/animation_player.h"
#include "scene/main/cutscene_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation_library.h"
#include "tests/signal_watcher.h"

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
	MessageQueue::get_singleton()->flush(); // Method keys are deferred by default.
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

} // namespace TestCutscene
