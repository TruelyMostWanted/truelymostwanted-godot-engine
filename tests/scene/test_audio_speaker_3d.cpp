/**************************************************************************/
/*  test_audio_speaker_3d.cpp                                             */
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

TEST_FORCE_LINK(test_audio_speaker_3d)

#ifndef _3D_DISABLED

#include "scene/3d/audio_listener_3d.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/audio/audio_speaker_internal.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"

namespace TestAudioSpeaker3D {

using namespace TestAudioSpeakerMixer;

constexpr AudioDriver::SpeakerMode SPEAKER_MODES[4] = { AudioDriver::SPEAKER_MODE_STEREO, AudioDriver::SPEAKER_SURROUND_31, AudioDriver::SPEAKER_SURROUND_51, AudioDriver::SPEAKER_SURROUND_71 };
const Vector3 RIGHT_FRONT(3, 0, -4); // 5 meters from the origin.

// A camera at the origin and a player with a constant sound.
struct PlayerScene {
	SpeakerMixer mixer;
	Camera3D *camera = memnew(Camera3D);
	AudioStreamPlayer3D *player = memnew(AudioStreamPlayer3D);

	PlayerScene() {
		SceneTree::get_singleton()->get_root()->add_child(camera);
		camera->make_current();
		player->set_stream(memnew(ConstantStream));
		player->set_unit_size(2);
		player->set_position(RIGHT_FRONT);
		SceneTree::get_singleton()->get_root()->add_child(player);
		player->play();
	}

	~PlayerScene() {
		memdelete(player);
		memdelete(camera);
	}

	Vector<float> get_levels() {
		mixer.settle();
		return mixer.get_levels();
	}
};

// The numbers of the players in this file come from the code before the place math moved into AudioSpeakerInternal.
TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-4, REQ-6, REQ-16: A 3D player is as loud as before in every speaker layout") {
	struct Expected {
		Vector3 position;
		Vector<float> levels[4]; // Stereo, 3.1, 5.1 and 7.1: front, center and bass, rear, side.
	};
	const Expected expected[] = {
		{ Vector3(3, 0, -4), {
									 { 0.22627, 0.32985 },
									 { 0.16441, 0.28663, 0.22541, 0.40000 },
									 { 0.14815, 0.25829, 0.22223, 0.40000, 0.00173, 0.14815 },
									 { 0.12825, 0.22359, 0.19485, 0.40000, 0.00138, 0.11815, 0.04948, 0.19794 },
							 } },
		{ Vector3(-6, 2, 3), {
									 { 0.25044, 0.13752 },
									 { 0.26640, 0.01858, 0.10157, 0.28571 },
									 { 0.12207, 0.00851, 0.05092, 0.28571, 0.23777, 0.08680 },
									 { 0.10568, 0.00737, 0.04465, 0.28571, 0.18963, 0.06923, 0.16583, 0.01276 },
							 } },
		{ Vector3(0, -1, -20), {
									   { 0.07062, 0.07062 },
									   { 0.05731, 0.05731, 0.05837, 0.09988 },
									   { 0.05460, 0.05460, 0.06084, 0.09988, 0.01250, 0.01250 },
									   { 0.04876, 0.04876, 0.05503, 0.09988, 0.01028, 0.01028, 0.03147, 0.03147 },
							   } },
	};

	PlayerScene scene;
	for (int mode = 0; mode < 4; mode++) {
		CAPTURE(mode);
		scene.mixer.set_speaker_mode(SPEAKER_MODES[mode]);
		for (const Expected &row : expected) {
			CAPTURE(row.position);
			scene.player->set_position(row.position);
			CHECK(are_levels_equal(scene.get_levels(), row.levels[mode]));
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-4, REQ-6: Every volume property of a 3D player works as before") {
	PlayerScene scene;
	AudioStreamPlayer3D *player = scene.player;

	player->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_INVERSE_SQUARE_DISTANCE);
	CHECK(are_levels_equal(scene.get_levels(), { 0.09051, 0.13194 }));
	player->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_LOGARITHMIC);
	CHECK(are_levels_equal(scene.get_levels(), { 0.06859, 0.09999 }));
	player->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_DISABLED);
	CHECK(are_levels_equal(scene.get_levels(), { 0.56569, 0.82462 }));
	player->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE);

	player->set_max_distance(10);
	CHECK(are_levels_equal(scene.get_levels(), { 0.11314, 0.16492 }));
	player->set_max_distance(4);
	CHECK(are_levels_equal(scene.get_levels(), { 0, 0 }));
	player->set_max_distance(0);

	player->set_volume_db(-6);
	CHECK(are_levels_equal(scene.get_levels(), { 0.11341, 0.16532 }));
	player->set_volume_db(0);
	player->set_max_db(-12);
	CHECK(are_levels_equal(scene.get_levels(), { 0.14209, 0.20714 }));
	player->set_max_db(3);

	player->set_panning_strength(0.5);
	CHECK(are_levels_equal(scene.get_levels(), { 0.25799, 0.30568 }));
	player->set_panning_strength(0);
	CHECK(are_levels_equal(scene.get_levels(), { 0.28284, 0.28284 }));
	player->set_panning_strength(1);

	AudioListener3D *listener = memnew(AudioListener3D);
	listener->set_position(Vector3(1, 0, 2));
	listener->set_rotation(Vector3(0, Math::PI / 2, 0));
	SceneTree::get_singleton()->get_root()->add_child(listener);
	listener->make_current();
	CHECK(are_levels_equal(scene.get_levels(), { 0.14676, 0.28011 }));
	player->set_position(Vector3(-6, 2, 3));
	CHECK(are_levels_equal(scene.get_levels(), { 0.20045, 0.18410 }));
	memdelete(listener);
}

TEST_CASE("[Audio][AudioSpeaker3D] REQ-4: A place far away or beside the emission angle is duller") {
	AudioPlace3D place;
	place.unit_size = 2;
	place.transform.origin = RIGHT_FRONT;
	AudioSpeakerInternal::ListenerVolumes volumes;

	// 5 meters away it is 0.4 as loud, so the filter takes 0.6 of its 24 dB.
	const float dull = Math::db_to_linear(-14.4);
	CHECK(AudioSpeakerInternal::calculate_volumes_3d(place, Vector3(), RIGHT_FRONT, volumes) == doctest::Approx(dull));
	CHECK(volumes[0].left == doctest::Approx(0.22627).epsilon(0.001));
	CHECK(volumes[0].right == doctest::Approx(0.32985).epsilon(0.001));

	// It points to the back, away from the listener.
	place.emission_angle_enabled = true;
	place.transform.basis = Basis::looking_at(RIGHT_FRONT);
	CHECK(AudioSpeakerInternal::calculate_volumes_3d(place, Vector3(), RIGHT_FRONT, volumes) == doctest::Approx(Math::db_to_linear(-26.4)));
	place.transform.basis = Basis::looking_at(-RIGHT_FRONT);
	CHECK(AudioSpeakerInternal::calculate_volumes_3d(place, Vector3(), RIGHT_FRONT, volumes) == doctest::Approx(dull));
}

} // namespace TestAudioSpeaker3D

#endif // _3D_DISABLED
