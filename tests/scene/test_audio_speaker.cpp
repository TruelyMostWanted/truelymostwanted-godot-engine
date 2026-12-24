/**************************************************************************/
/*  test_audio_speaker.cpp                                                */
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

TEST_FORCE_LINK(test_audio_speaker)

#include "core/config/engine.h"
#include "scene/audio/audio_speaker.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/test_tools.h"

namespace TestAudioSpeaker {

using namespace TestAudioSpeakerMixer;

// A constant sound on the bus "DJ", and a speaker of this bus with half the volume.
struct SpeakerScene {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	Window *root = SceneTree::get_singleton()->get_root();
	AudioSpeaker *speaker = memnew(AudioSpeaker);

	SpeakerScene() {
		mixer.play("DJ");
		speaker->set_name("Radio");
		speaker->set_bus("DJ");
		speaker->set_volume_linear(0.5);
	}

	~SpeakerScene() {
		memdelete(speaker);
	}
};

TEST_CASE("[SceneTree][Audio][AudioSpeaker] Defaults") {
	AudioSpeaker *speaker = memnew(AudioSpeaker);
	CHECK(speaker->get_bus() == StringName("Master"));
	CHECK(speaker->is_enabled());
	CHECK(speaker->get_volume_db() == 0);
	CHECK(speaker->get_volume_linear() == 1);
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-5: A speaker without a place is equally loud on every side") {
	SpeakerScene scene;
	scene.root->add_child(scene.speaker);
	scene.mixer.mix_block();
	CHECK(are_levels_equal(scene.mixer.get_levels(), { 0.5, 0.5 }));

	scene.speaker->set_volume_db(-6);
	CHECK(scene.speaker->get_volume_linear() == doctest::Approx(0.50119));
	scene.speaker->set_volume_linear(0.25);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-12.0412));
	scene.mixer.mix_block();
	CHECK(are_levels_equal(scene.mixer.get_levels(), { 0.25, 0.25 }));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-7, REQ-11: The bus is heard only through a speaker that is on and in the tree") {
	SpeakerScene scene;
	CHECK(scene.mixer.is_block_constant(LOUDNESS)); // Not in the tree yet.

	scene.root->add_child(scene.speaker);
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS * 0.5f));

	scene.speaker->set_enabled(false);
	CHECK_FALSE(scene.speaker->is_enabled());
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS));
	scene.speaker->set_enabled(true);
	scene.speaker->set_enabled(true); // Still one speaker.
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS * 0.5f));

	scene.root->remove_child(scene.speaker);
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS));
	scene.audio->set_bus_output_mode(scene.mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(0));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-10: A switch, a new volume and another bus make no click") {
	SpeakerScene scene;
	scene.root->add_child(scene.speaker);
	CHECK(scene.mixer.is_block_ramp(LOUDNESS, LOUDNESS * 0.5f));
	scene.speaker->set_volume_linear(0.25);
	CHECK(scene.mixer.is_block_ramp(LOUDNESS * 0.5f, LOUDNESS * 0.25f));
	scene.speaker->set_enabled(false);
	CHECK(scene.mixer.is_block_ramp(LOUDNESS * 0.25f, LOUDNESS));
	scene.speaker->set_enabled(true);
	CHECK(scene.mixer.is_block_ramp(LOUDNESS, LOUDNESS * 0.25f));

	// The new bus is silent, so only the way of the old one is heard: from the speaker back to direct.
	scene.audio->set_bus_count(3);
	scene.audio->set_bus_name(2, "Quiet");
	CHECK(scene.mixer.is_block_constant(LOUDNESS * 0.25f));
	scene.speaker->set_bus("Quiet");
	CHECK(scene.speaker->get_bus() == StringName("Quiet"));
	CHECK(scene.mixer.is_block_ramp(LOUDNESS * 0.25f, LOUDNESS));
	CHECK(scene.mixer.is_block_constant(LOUDNESS));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-14: All channels of the bus stay as they are") {
	SpeakerMixer mixer;
	mixer.set_speaker_mode(AudioDriver::SPEAKER_SURROUND_71);
	mixer.play("DJ", { AudioFrame(0.4, 0.2), AudioFrame(0.1, 0.8), AudioFrame(0.3, 0.5), AudioFrame(0.6, 0.7) });
	AudioSpeaker *speaker = memnew(AudioSpeaker);
	speaker->set_bus("DJ");
	speaker->set_volume_linear(0.5); // Without the speaker the bus would be twice as loud.
	SceneTree::get_singleton()->get_root()->add_child(speaker);
	mixer.mix_block();
	CHECK(are_levels_equal(mixer.get_levels(), { 0.2, 0.1, 0.05, 0.4, 0.15, 0.25, 0.3, 0.35 }));
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-17: A missing bus is silent, with one message per name") {
	SpeakerScene scene;
	WarningRecorder recorder;
	ERR_PRINT_OFF;
	scene.speaker->set_bus("Radoi");
	CHECK(recorder.warnings.is_empty()); // Not in the tree yet.
	scene.root->add_child(scene.speaker);
	scene.speaker->set_enabled(false);
	scene.speaker->set_enabled(true);
	scene.audio->set_bus_count(3); // Still no such bus.
	REQUIRE(recorder.warnings.size() == 1);
	CHECK(recorder.warnings[0] == R"(AudioSpeaker: The bus "Radoi" does not exist. The speaker "/root/Radio" is silent.)");
	CHECK(scene.speaker->get_bus() == StringName("Radoi")); // Never `Master`.
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS)); // Only the bus "DJ", directly.

	// The bus comes, and the speaker plays it.
	scene.audio->set_bus_name(2, "Radoi");
	scene.mixer.play("Radoi");
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS * 1.5f));
	CHECK(recorder.warnings.size() == 1);

	// Another missing name is another message, also when the bus is renamed.
	scene.speaker->set_bus("DJ");
	scene.audio->set_bus_name(scene.mixer.dj, "Club");
	ERR_PRINT_ON;
	REQUIRE(recorder.warnings.size() == 2);
	CHECK(recorder.warnings[1].contains("\"DJ\""));
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-18: The node warns about a missing bus, not about Master") {
	AudioSpeaker *speaker = memnew(AudioSpeaker);
	CHECK(speaker->get_configuration_warnings().is_empty());
	speaker->set_bus("Radoi");
	const PackedStringArray expected = { "The bus \"Radoi\" does not exist. This speaker is silent." };
	CHECK(speaker->get_configuration_warnings() == expected);
	memdelete(speaker);
}

TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-19: A wrong number gives an error and changes nothing") {
	AudioSpeaker *speaker = memnew(AudioSpeaker);
	speaker->set_volume_db(-3);
	ErrorDetector errors;
	ERR_PRINT_OFF;
	speaker->set_volume_db(NAN);
	CHECK(errors.has_error);
	errors.clear();
	speaker->set_volume_linear(-0.1);
	CHECK(errors.has_error);
	errors.clear();
	speaker->set_volume_linear(NAN);
	CHECK(errors.has_error);
	ERR_PRINT_ON;
	CHECK(speaker->get_volume_db() == -3);

	errors.clear();
	speaker->set_volume_linear(0);
	CHECK_FALSE(errors.has_error);
	CHECK(speaker->get_volume_linear() == 0);
	memdelete(speaker);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Audio][AudioSpeaker] REQ-21: In the editor the node plays nothing") {
	SpeakerScene scene;
	Engine::get_singleton()->set_editor_hint(true);
	scene.root->add_child(scene.speaker);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(scene.mixer.is_block_constant(LOUDNESS));
	CHECK(scene.mixer.is_block_constant(LOUDNESS));
}
#endif // TOOLS_ENABLED

} // namespace TestAudioSpeaker
