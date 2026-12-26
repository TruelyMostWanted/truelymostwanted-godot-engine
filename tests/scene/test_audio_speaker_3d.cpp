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
#include "scene/3d/audio_speaker_3d.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/audio/audio_speaker_internal.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/test_tools.h"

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

// A player and a speaker of the bus "DJ" at the same place. Only one of them is heard.
struct CompareScene {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	Camera3D *camera = memnew(Camera3D);
	AudioStreamPlayer3D *player = memnew(AudioStreamPlayer3D);
	AudioSpeaker3D *speaker = memnew(AudioSpeaker3D);

	CompareScene(const Ref<AudioStream> &p_stream) {
		Window *root = SceneTree::get_singleton()->get_root();
		root->add_child(camera);
		camera->make_current();
		player->set_stream(p_stream);
		root->add_child(player);
		speaker->set_name("Radio");
		speaker->set_bus("DJ");
		root->add_child(speaker);
		// Only the front, or the one signal of the speaker would be louder with surround.
		mixer.play(p_stream->instantiate_playback(), "DJ", { AudioFrame(1, 1), AudioFrame(), AudioFrame(), AudioFrame() });
		// Silent without its speaker.
		audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	}

	~CompareScene() {
		memdelete(speaker);
		memdelete(player);
		memdelete(camera);
	}

	void set_position(const Vector3 &p_position) {
		player->set_position(p_position);
		speaker->set_position(p_position);
	}

	void set_both(const StringName &p_property, const Variant &p_value) {
		player->set(p_property, p_value);
		speaker->set(p_property, p_value);
	}

	Vector<float> get_player_peaks() {
		speaker->set_enabled(false);
		player->play();
		mixer.settle();
		return mixer.get_peaks();
	}

	Vector<float> get_speaker_peaks() {
		player->stop();
		speaker->set_enabled(true);
		mixer.settle();
		return mixer.get_peaks();
	}

	bool is_same(float p_least_peak) {
		const Vector<float> player_peaks = get_player_peaks();
		float highest = 0;
		for (const float peak : player_peaks) {
			highest = MAX(highest, peak);
		}
		return highest > p_least_peak && are_levels_equal(get_speaker_peaks(), player_peaks);
	}
};

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] Defaults are those of the 3D player") {
	AudioSpeaker3D *speaker = memnew(AudioSpeaker3D);
	AudioStreamPlayer3D *player = memnew(AudioStreamPlayer3D);
	const char *properties[] = { "bus", "volume_db", "volume_linear", "unit_size", "max_db", "max_distance", "panning_strength", "attenuation_model", "attenuation_filter_cutoff_hz", "attenuation_filter_db", "emission_angle_degrees", "emission_angle_enabled", "emission_angle_filter_attenuation_db" };
	for (const char *property : properties) {
		CAPTURE(property);
		CHECK(speaker->get(property).get_type() != Variant::NIL);
		CHECK(speaker->get(property) == player->get(property));
	}
	CHECK(speaker->is_enabled());
	CHECK(speaker->get_stereo_side() == AuSE::STEREO_SIDE_BOTH);
	memdelete(player);
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-4, REQ-16: A speaker is as loud as a 3D player at the same place, in every speaker layout") {
	CompareScene scene(memnew(ConstantStream));
	scene.set_both("unit_size", 2.0);
	for (int mode = 0; mode < 4; mode++) {
		CAPTURE(mode);
		scene.mixer.set_speaker_mode(SPEAKER_MODES[mode]);
		for (const Vector3 &position : { RIGHT_FRONT, Vector3(-6, 2, 3), Vector3(0, -1, -20) }) {
			CAPTURE(position);
			scene.set_position(position);
			CHECK(scene.is_same(0.05));
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-4: Every volume property sounds as at a 3D player") {
	CompareScene scene(memnew(ConstantStream));
	scene.set_position(RIGHT_FRONT);
	scene.set_both("unit_size", 2.0);
	CHECK(are_levels_equal(scene.get_speaker_peaks(), { 0.22627, 0.32985 }));

	for (int model = 0; model < 4; model++) {
		CAPTURE(model);
		scene.set_both("attenuation_model", model);
		CHECK(scene.is_same(0.05));
	}
	scene.set_both("max_db", -6.0);
	CHECK(scene.is_same(0.05));
	scene.set_both("attenuation_model", 0);
	scene.set_both("max_distance", 10.0);
	CHECK(scene.is_same(0.05));
	scene.set_both("volume_db", -3.0);
	CHECK(scene.is_same(0.05));
	scene.set_both("panning_strength", 0.5);
	CHECK(scene.is_same(0.05));

	AudioListener3D *listener = memnew(AudioListener3D);
	listener->set_position(Vector3(1, 0, 2));
	listener->set_rotation(Vector3(0, Math::PI / 2, 0));
	SceneTree::get_singleton()->get_root()->add_child(listener);
	listener->make_current();
	CHECK(scene.is_same(0.05));
	memdelete(listener);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-4: Far away or beside its angle a speaker is as dull as a 3D player") {
	CompareScene scene(memnew(HighStream));
	scene.set_position(RIGHT_FRONT);
	scene.set_both("unit_size", 2.0);
	const float default_right = scene.get_speaker_peaks()[1];
	CHECK(scene.is_same(0.01));

	// The filter counts twice for the highest tone, so with the default values the next sound would be too quiet to compare.
	scene.set_both("attenuation_filter_db", -6.0);
	scene.set_both("emission_angle_filter_attenuation_db", -6.0);
	const float right = scene.get_speaker_peaks()[1];
	CHECK(right > default_right * 2);
	CHECK(scene.is_same(0.01));

	// It points away from the camera.
	scene.set_both("rotation", Basis::looking_at(RIGHT_FRONT).get_euler());
	scene.set_both("emission_angle_enabled", true);
	CHECK(scene.get_speaker_peaks()[1] < right * 0.5f);
	CHECK(scene.is_same(0.01));
	scene.set_both("rotation", Basis::looking_at(-RIGHT_FRONT).get_euler());
	CHECK(scene.get_speaker_peaks()[1] == doctest::Approx(right).epsilon(0.01));

	scene.set_both("attenuation_filter_db", 0.0);
	CHECK(scene.get_speaker_peaks()[1] > default_right * 2);
	CHECK(scene.get_speaker_peaks()[1] > right);
	CHECK(scene.is_same(0.01));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-9: Out of range it is silent and still counts as a speaker") {
	CompareScene scene(memnew(ConstantStream));
	scene.audio->set_bus_output_mode(scene.mixer.dj, AuSE::BUS_OUTPUT_MODE_AUTO);
	scene.speaker->set_position(RIGHT_FRONT);
	scene.speaker->set_max_distance(4);
	CHECK(are_levels_equal(scene.get_speaker_peaks(), { 0, 0 }));
	CHECK(are_levels_equal(scene.get_speaker_peaks(), { 0, 0 }));
	scene.speaker->set_enabled(false);
	scene.mixer.settle();
	CHECK(are_levels_equal(scene.mixer.get_levels(), { 1, 1 }));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-14: A speaker plays both sides of the bus as one, or only one side") {
	SpeakerMixer mixer;
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->make_current();
	mixer.play("DJ", get_player_volumes(AudioFrame(1, 0))); // A guitar that is only on the left.
	AudioSpeaker3D *speaker = memnew(AudioSpeaker3D);
	speaker->set_bus("DJ");
	speaker->set_max_db(0);
	speaker->set_position(Vector3(5, 0, 0)); // On the right of the listener.
	speaker->set_panning_strength(0);
	SceneTree::get_singleton()->get_root()->add_child(speaker);
	const float half = Math::sqrt(0.5) * 0.5; // Without panning each output has the same power.
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { half, half }));
	speaker->set_stereo_side(AuSE::STEREO_SIDE_LEFT);
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { half * 2, half * 2 }));
	speaker->set_stereo_side(AuSE::STEREO_SIDE_RIGHT);
	mixer.settle();
	CHECK(are_levels_equal(mixer.get_levels(), { 0, 0 }));
	memdelete(speaker);
	memdelete(camera);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-17, REQ-18: Message and warnings for a missing bus, and for Master") {
	CompareScene scene(memnew(ConstantStream));
	WarningRecorder recorder;
	ERR_PRINT_OFF;
	scene.speaker->set_bus("Radoi");
	ERR_PRINT_ON;
	REQUIRE(recorder.warnings.size() == 1);
	CHECK(recorder.warnings[0] == R"(AudioSpeaker3D: The bus "Radoi" does not exist. The speaker "/root/Radio" is silent.)");
	const PackedStringArray missing = { "The bus \"Radoi\" does not exist. This speaker is silent." };
	CHECK(scene.speaker->get_configuration_warnings() == missing);

	scene.speaker->set_bus("Master");
	REQUIRE(scene.speaker->get_configuration_warnings().size() == 1);
	CHECK(scene.speaker->get_configuration_warnings()[0].begins_with("This speaker plays the bus \"Master\""));
	scene.audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	CHECK(scene.speaker->get_configuration_warnings().is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker3D] REQ-19: A wrong number gives an error and changes nothing") {
	struct Wrong {
		const char *property;
		Variant value;
	};
	const Wrong wrong_values[] = {
		{ "volume_db", NAN },
		{ "volume_linear", -1.0 },
		{ "unit_size", 0.0 },
		{ "unit_size", NAN },
		{ "max_db", NAN },
		{ "max_distance", -1.0 },
		{ "max_distance", NAN },
		{ "panning_strength", -1.0 },
		{ "emission_angle_degrees", -1.0 },
		{ "emission_angle_degrees", 91.0 },
		{ "emission_angle_filter_attenuation_db", NAN },
		{ "attenuation_filter_cutoff_hz", 0.0 },
		{ "attenuation_filter_db", NAN },
		{ "attenuation_model", 4 },
		{ "attenuation_model", -1 },
		{ "stereo_side", 3 },
	};
	AudioSpeaker3D *speaker = memnew(AudioSpeaker3D);
	ErrorDetector errors;
	for (const Wrong &wrong : wrong_values) {
		CAPTURE(wrong.property);
		const Variant before = speaker->get(wrong.property);
		errors.clear();
		ERR_PRINT_OFF;
		speaker->set(wrong.property, wrong.value);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
		CHECK(speaker->get(wrong.property) == before);
	}
	memdelete(speaker);
}

} // namespace TestAudioSpeaker3D

#endif // _3D_DISABLED
