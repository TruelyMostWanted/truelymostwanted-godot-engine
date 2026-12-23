/**************************************************************************/
/*  test_audio_speaker_2d.cpp                                             */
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

TEST_FORCE_LINK(test_audio_speaker_2d)

#ifndef _2D_DISABLED

#include "scene/2d/audio_listener_2d.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"

namespace TestAudioSpeaker2D {

using namespace TestAudioSpeakerMixer;

const Vector2 RIGHT(750, 300); // 250 pixels beside the center of the screen.
const Vector2 LEFT_BELOW(100, 700); // 566 pixels away.
const Vector2 CENTER(500, 300);

// A screen of 1000 x 600 pixels and a player with a constant sound.
struct PlayerScene {
	SpeakerMixer mixer;
	AudioStreamPlayer2D *player = memnew(AudioStreamPlayer2D);

	PlayerScene() {
		Window *root = SceneTree::get_singleton()->get_root();
		root->set_size(Size2i(1000, 600));
		player->set_stream(memnew(ConstantStream));
		player->set_position(LEFT_BELOW);
		root->add_child(player);
		player->play();
	}

	~PlayerScene() {
		memdelete(player);
	}

	Vector<float> get_levels() {
		mixer.settle();
		return mixer.get_levels();
	}
};

// The numbers of the players in this file come from the code before the place math moved into AudioSpeakerInternal.
TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-4, REQ-6: A 2D player is as loud as before") {
	PlayerScene scene;
	AudioStreamPlayer2D *player = scene.player;
	REQUIRE(SceneTree::get_singleton()->get_root()->get_visible_rect().size == Vector2(1000, 600));

	player->set_position(RIGHT);
	CHECK(are_levels_equal(scene.get_levels(), { 0.38281, 0.49219 }));
	player->set_position(CENTER);
	CHECK(are_levels_equal(scene.get_levels(), { 0.5, 0.5 }));
	player->set_position(LEFT_BELOW);
	CHECK(are_levels_equal(scene.get_levels(), { 0.43029, 0.28686 }));

	player->set_attenuation(3);
	CHECK(are_levels_equal(scene.get_levels(), { 0.22131, 0.14754 }));
	player->set_attenuation(1);
	player->set_max_distance(800);
	CHECK(are_levels_equal(scene.get_levels(), { 0.17574, 0.11716 }));
	player->set_max_distance(500);
	CHECK(are_levels_equal(scene.get_levels(), { 0, 0 }));
	player->set_max_distance(2000);
	player->set_volume_db(-6);
	CHECK(are_levels_equal(scene.get_levels(), { 0.21566, 0.14377 }));
	player->set_volume_db(0);
	player->set_panning_strength(2);
	CHECK(are_levels_equal(scene.get_levels(), { 0.50201, 0.21515 }));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-4, REQ-6: With an AudioListener2D a 2D player is as loud as before") {
	PlayerScene scene;
	AudioListener2D *listener = memnew(AudioListener2D);
	listener->set_position(Vector2(200, 100));
	listener->set_rotation(Math::PI / 2);
	SceneTree::get_singleton()->get_root()->add_child(listener);
	listener->make_current();

	scene.player->set_position(RIGHT);
	CHECK(are_levels_equal(scene.get_levels(), { 0.31832, 0.38906 }));
	scene.player->set_position(LEFT_BELOW);
	CHECK(are_levels_equal(scene.get_levels(), { 0.24355, 0.45231 }));
	scene.player->set_position(CENTER);
	CHECK(are_levels_equal(scene.get_levels(), { 0.36888, 0.45085 }));
	memdelete(listener);
}

} // namespace TestAudioSpeaker2D

#endif // _2D_DISABLED
