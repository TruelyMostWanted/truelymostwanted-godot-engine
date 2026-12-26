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

#include "core/config/engine.h"
#include "scene/2d/audio_listener_2d.h"
#include "scene/2d/audio_speaker_2d.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"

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

// A constant sound on the bus "DJ", and a speaker of this bus on the same screen.
struct SpeakerScene {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	AudioSpeaker2D *speaker = memnew(AudioSpeaker2D);

	SpeakerScene() {
		Window *root = SceneTree::get_singleton()->get_root();
		root->set_size(Size2i(1000, 600));
		mixer.play("DJ");
		speaker->set_name("Jukebox");
		speaker->set_bus("DJ");
		speaker->set_position(LEFT_BELOW);
		root->add_child(speaker);
	}

	~SpeakerScene() {
		memdelete(speaker);
	}

	Vector<float> get_levels() {
		mixer.settle();
		return mixer.get_levels();
	}
};

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] Defaults") {
	AudioSpeaker2D *speaker = memnew(AudioSpeaker2D);
	CHECK(speaker->get_bus() == StringName("Master"));
	CHECK(speaker->is_enabled());
	CHECK(speaker->get_volume_db() == 0);
	CHECK(speaker->get_volume_linear() == 1);
	CHECK(speaker->get_stereo_side() == AuSE::STEREO_SIDE_BOTH);
	CHECK(speaker->get_max_distance() == 2000);
	CHECK(speaker->get_attenuation() == 1);
	CHECK(speaker->get_panning_strength() == 1);
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-4: A speaker is as loud as a 2D player at the same place") {
	// The same numbers as in the tests of the player above.
	SpeakerScene scene;
	AudioSpeaker2D *speaker = scene.speaker;
	speaker->set_position(RIGHT);
	CHECK(are_levels_equal(scene.get_levels(), { 0.38281, 0.49219 }));
	speaker->set_position(CENTER);
	CHECK(are_levels_equal(scene.get_levels(), { 0.5, 0.5 }));
	speaker->set_position(LEFT_BELOW);
	CHECK(are_levels_equal(scene.get_levels(), { 0.43029, 0.28686 }));

	speaker->set_attenuation(3);
	CHECK(are_levels_equal(scene.get_levels(), { 0.22131, 0.14754 }));
	speaker->set_attenuation(1);
	speaker->set_max_distance(800);
	CHECK(are_levels_equal(scene.get_levels(), { 0.17574, 0.11716 }));
	speaker->set_max_distance(2000);
	speaker->set_volume_db(-6);
	CHECK(are_levels_equal(scene.get_levels(), { 0.21566, 0.14377 }));
	speaker->set_volume_linear(1);
	speaker->set_panning_strength(2);
	CHECK(are_levels_equal(scene.get_levels(), { 0.50201, 0.21515 }));
	speaker->set_panning_strength(1);

	AudioListener2D *listener = memnew(AudioListener2D);
	listener->set_position(Vector2(200, 100));
	listener->set_rotation(Math::PI / 2);
	SceneTree::get_singleton()->get_root()->add_child(listener);
	listener->make_current();
	CHECK(are_levels_equal(scene.get_levels(), { 0.24355, 0.45231 }));
	memdelete(listener);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-10: A new speaker plays at its place from the first block on") {
	SpeakerScene scene;
	CHECK(scene.mixer.is_block_ramp(LOUDNESS, LOUDNESS * 0.43029f));
	CHECK(scene.mixer.is_block_constant(LOUDNESS * 0.43029f));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-9: Out of range it is silent and still counts as a speaker") {
	SpeakerScene scene;
	scene.speaker->set_max_distance(500);
	CHECK(are_levels_equal(scene.get_levels(), { 0, 0 }));
	CHECK(are_levels_equal(scene.get_levels(), { 0, 0 }));
	scene.speaker->set_enabled(false);
	CHECK(are_levels_equal(scene.get_levels(), { 1, 1 }));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-14: Nothing of a stereo song gets lost, or only one side is played") {
	SpeakerMixer mixer;
	SceneTree::get_singleton()->get_root()->set_size(Size2i(1000, 600));
	mixer.play("DJ", get_player_volumes(AudioFrame(1, 0.2)));
	AudioSpeaker2D *speaker = memnew(AudioSpeaker2D);
	speaker->set_bus("DJ");
	speaker->set_position(CENTER); // Half on each side.
	SceneTree::get_singleton()->get_root()->add_child(speaker);
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { 0.3, 0.3 }));
	speaker->set_stereo_side(AuSE::STEREO_SIDE_LEFT);
	CHECK(speaker->get_stereo_side() == AuSE::STEREO_SIDE_LEFT);
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { 0.5, 0.5 }));

	// The side stays when the speaker is switched on again.
	speaker->set_enabled(false);
	speaker->set_stereo_side(AuSE::STEREO_SIDE_RIGHT);
	speaker->set_enabled(true);
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { 0.1, 0.1 }));
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-17, REQ-18: Message and warnings for a missing bus, and for Master") {
	SpeakerScene scene;
	WarningRecorder recorder;
	ERR_PRINT_OFF;
	scene.speaker->set_bus("Radoi");
	ERR_PRINT_ON;
	REQUIRE(recorder.warnings.size() == 1);
	CHECK(recorder.warnings[0] == R"(AudioSpeaker2D: The bus "Radoi" does not exist. The speaker "/root/Jukebox" is silent.)");
	const PackedStringArray missing = { "The bus \"Radoi\" does not exist. This speaker is silent." };
	CHECK(scene.speaker->get_configuration_warnings() == missing);

	scene.speaker->set_bus("DJ");
	CHECK(scene.speaker->get_configuration_warnings().is_empty());

	scene.speaker->set_bus("Master");
	const PackedStringArray whole_game = { "This speaker plays the bus \"Master\", so all sounds of the game come from this place. Choose another bus, or set an output mode for \"Master\" in the Audio panel." };
	CHECK(scene.speaker->get_configuration_warnings() == whole_game);
	scene.audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	CHECK(scene.speaker->get_configuration_warnings().is_empty());
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-18: In the editor a new output mode updates the warning, without a look in every frame") {
	SpeakerScene scene;
	SceneTree *tree = SceneTree::get_singleton();
	Window *root = tree->get_root();
	root->remove_child(scene.speaker);
	Engine::get_singleton()->set_editor_hint(true);
	scene.speaker->set_bus("Master");
	root->add_child(scene.speaker);
	tree->set_edited_scene_root(scene.speaker);
	CHECK_FALSE(scene.speaker->is_processing_internal());

	Array expected;
	expected.push_back(Array({ scene.speaker }));
	SIGNAL_WATCH(tree, "node_configuration_warning_changed");
	scene.audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	SIGNAL_CHECK("node_configuration_warning_changed", expected);
	CHECK(scene.speaker->get_configuration_warnings().is_empty());
	scene.audio->set_bus_output_mode(scene.mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY); // Not the bus of the speaker.
	SIGNAL_CHECK_FALSE("node_configuration_warning_changed");
	scene.audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_AUTO);
	SIGNAL_CHECK("node_configuration_warning_changed", expected);
	CHECK(scene.speaker->get_configuration_warnings().size() == 1);

	SIGNAL_UNWATCH(tree, "node_configuration_warning_changed");
	tree->set_edited_scene_root(nullptr);
	Engine::get_singleton()->set_editor_hint(false);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioSpeaker2D] REQ-19: A wrong number gives an error and changes nothing") {
	AudioSpeaker2D *speaker = memnew(AudioSpeaker2D);
	ErrorDetector errors;
	const auto is_refused = [&errors]() {
		const bool refused = errors.has_error;
		errors.clear();
		return refused;
	};
	ERR_PRINT_OFF;
	speaker->set_max_distance(0);
	CHECK(is_refused());
	speaker->set_max_distance(NAN);
	CHECK(is_refused());
	speaker->set_attenuation(NAN);
	CHECK(is_refused());
	speaker->set_panning_strength(-1);
	CHECK(is_refused());
	speaker->set_stereo_side(AuSE::StereoSide(3));
	CHECK(is_refused());
	speaker->set_stereo_side(AuSE::StereoSide(-1));
	CHECK(is_refused());
	speaker->set_volume_db(NAN);
	CHECK(is_refused());
	speaker->set_volume_linear(-1);
	CHECK(is_refused());
	ERR_PRINT_ON;
	CHECK(speaker->get_max_distance() == 2000);
	CHECK(speaker->get_attenuation() == 1);
	CHECK(speaker->get_panning_strength() == 1);
	CHECK(speaker->get_stereo_side() == AuSE::STEREO_SIDE_BOTH);
	CHECK(speaker->get_volume_db() == 0);
	memdelete(speaker);
}

} // namespace TestAudioSpeaker2D

#endif // _2D_DISABLED
