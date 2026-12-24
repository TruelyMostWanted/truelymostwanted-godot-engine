/**************************************************************************/
/*  test_audio_server_speakers.cpp                                        */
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

TEST_FORCE_LINK(test_audio_server_speakers)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "scene/audio/audio_mixer_server.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_mixer_channel.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_polyphonic.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_bus_layout.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/effects/audio_effect_amplify.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"

namespace TestAudioServerSpeakers {

using namespace TestAudioSpeakerMixer;

// Volumes for the first pair of channels.
AudioServer::SpeakerVolumes get_speaker_volumes(float p_left, float p_right) {
	AudioServer::SpeakerVolumes volumes;
	volumes.volume[0] = AudioFrame(p_left, p_right);
	return volumes;
}

Vector<String> get_bus_properties(const Ref<AudioBusLayout> &p_layout) {
	List<PropertyInfo> properties;
	p_layout->get_property_list(&properties);
	Vector<String> names;
	for (const PropertyInfo &property : properties) {
		if (property.name.begins_with("bus/")) {
			names.push_back(property.name);
		}
	}
	return names;
}

TEST_CASE("[Audio][AudioServer] REQ-6: Without an output mode a bus sounds and is saved as before") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	CHECK(audio->get_bus_output_mode(0) == AuSE::BUS_OUTPUT_MODE_AUTO);
	CHECK(audio->get_bus_output_mode(mixer.dj) == AuSE::BUS_OUTPUT_MODE_AUTO);

	const Vector<String> expected = {
		"bus/0/name", "bus/0/solo", "bus/0/mute", "bus/0/bypass_fx", "bus/0/volume_db", "bus/0/send",
		"bus/1/name", "bus/1/solo", "bus/1/mute", "bus/1/bypass_fx", "bus/1/volume_db", "bus/1/send"
	};
	CHECK(get_bus_properties(audio->generate_bus_layout()) == expected);

	mixer.play("DJ");
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));
}

TEST_CASE("[Audio][AudioServer] REQ-8: The output mode is set per bus and saved with the buses") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	CHECK(int(AuSE::BUS_OUTPUT_MODE_AUTO) == 0);
	CHECK(int(AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS) == 1);
	CHECK(int(AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY) == 2);

	SIGNAL_WATCH(audio, "bus_layout_changed");
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	SIGNAL_CHECK_FALSE("bus_layout_changed");
	SIGNAL_UNWATCH(audio, "bus_layout_changed");
	CHECK(audio->get_bus_output_mode(0) == AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	CHECK(audio->get_bus_output_mode(mixer.dj) == AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);

	const Ref<AudioBusLayout> layout = audio->generate_bus_layout();
	CHECK(int(layout->get("bus/0/output_mode")) == 1);
	CHECK(int(layout->get("bus/1/output_mode")) == 2);
	const Vector<String> properties = get_bus_properties(layout);
	CHECK(properties.has("bus/0/output_mode"));
	CHECK(properties.find("bus/1/output_mode") == properties.find("bus/1/send") + 1);

	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_AUTO);
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_AUTO);
	CHECK_FALSE(get_bus_properties(audio->generate_bus_layout()).has("bus/1/output_mode"));

	audio->set_bus_layout(layout);
	CHECK(audio->get_bus_output_mode(0) == AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	CHECK(audio->get_bus_output_mode(mixer.dj) == AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
}

TEST_CASE("[Audio][AudioServer] REQ-8: A new output mode of a bus emits a signal") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	SIGNAL_WATCH(audio, "bus_output_mode_changed");
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_AUTO); // It has this mode already.
	SIGNAL_CHECK_FALSE("bus_output_mode_changed");
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	Array expected;
	expected.push_back(Array({ mixer.dj, 2 }));
	SIGNAL_CHECK("bus_output_mode_changed", expected);
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	expected.clear();
	expected.push_back(Array({ 0, 1 }));
	SIGNAL_CHECK("bus_output_mode_changed", expected);

	ERR_PRINT_OFF;
	audio->set_bus_output_mode(2, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY); // There is no such bus.
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("bus_output_mode_changed");
	SIGNAL_UNWATCH(audio, "bus_output_mode_changed");
}

TEST_CASE("[Audio][AudioServer] REQ-11: Without speakers only a bus with speakers only is silent") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	const float meter = Math::linear_to_db(LOUDNESS);

	for (int bus = 0; bus < 2; bus++) {
		CAPTURE(bus);
		REQUIRE(mixer.is_block_constant(LOUDNESS));

		// The change takes exactly one block, then it is silent. The meter goes on.
		audio->set_bus_output_mode(bus, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
		CHECK(mixer.is_block_ramp(LOUDNESS, 0));
		CHECK(mixer.is_block_constant(0));
		CHECK(audio->get_bus_peak_volume_left_db(bus, 0) == doctest::Approx(meter));
		CHECK(audio->get_bus_peak_volume_right_db(bus, 0) == doctest::Approx(meter));

		audio->set_bus_output_mode(bus, AuSE::BUS_OUTPUT_MODE_AUTO);
		CHECK(mixer.is_block_ramp(0, LOUDNESS));
		CHECK(mixer.is_block_constant(LOUDNESS));

		audio->set_bus_output_mode(bus, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
		CHECK(mixer.is_block_constant(LOUDNESS));
		CHECK(mixer.is_block_constant(LOUDNESS));
	}
}

TEST_CASE("[Audio][AudioServer] REQ-11: A loaded bus with speakers only is silent from its first block") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	const Ref<AudioBusLayout> layout = audio->generate_bus_layout();
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_AUTO);
	mixer.play("DJ");
	REQUIRE(mixer.is_block_constant(LOUDNESS));

	audio->set_bus_layout(layout);
	CHECK(mixer.is_block_constant(0));
}

TEST_CASE("[Audio][AudioServer] REQ-1: A sound that plays once is heard from every speaker of its bus") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0));
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.25, 0));
	audio->add_bus_speaker("DJ", false, get_speaker_volumes(0.125, 1));
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS * 0.875f));
	CHECK(mixer.is_block_constant(LOUDNESS, 1));
}

TEST_CASE("[Audio][AudioServer] REQ-2: All speakers of a bus are together, also after a pause") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	const Ref<AudioStreamPlayback> song = memnew(SawPlayback);
	mixer.play(song, "DJ", get_player_volumes(AudioFrame(1, 1)));
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 0));
	mixer.mix_block();
	// The second one comes later.
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(0, 1));
	mixer.mix_block();
	for (int i = 0; i < 20; i++) {
		CHECK(mixer.are_sides_equal());
	}

	audio->set_playback_paused(song, true);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(0));
	audio->set_playback_paused(song, false);
	for (int i = 0; i < 20; i++) {
		CHECK(mixer.are_sides_equal());
	}
}

// Adds sound to the bus "DJ" as a video player does it.
void mix_video(void *p_userdata) {
	AudioServer *audio = AudioServer::get_singleton();
	AudioFrame *buffer = audio->thread_get_channel_mix_buffer(audio->thread_find_bus_index("DJ"), 0);
	for (int i = 0; i < audio->thread_get_mix_buffer_size(); i++) {
		buffer[i] += AudioFrame(0.1, 0.1);
	}
}

TEST_CASE("[Audio][AudioServer] REQ-3: A speaker plays all that is on its bus") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ", get_player_volumes(AudioFrame(0.5, 0.5)));
	mixer.play("DJ", get_player_volumes(AudioFrame(0.25, 0.25)));
	audio->add_mix_callback(mix_video, nullptr);
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	mixer.mix_block();
	CHECK(mixer.is_block_constant(0.25f + 0.125f + 0.1f));
	audio->remove_mix_callback(mix_video, nullptr);
}

TEST_CASE("[Audio][AudioServer] REQ-7: With a speaker the bus is heard only through it, unless its mode says both") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0));
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS * 0.5f));
	CHECK(mixer.is_block_constant(0, 1));

	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS * 1.5f));
	CHECK(mixer.is_block_constant(LOUDNESS, 1));

	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS * 0.5f));
}

TEST_CASE("[Audio][AudioServer] REQ-9: Out of range of all speakers it is silent") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	mixer.mix_block();
	REQUIRE(mixer.is_block_constant(LOUDNESS));

	audio->set_bus_speaker_volumes(speaker, get_speaker_volumes(0, 0));
	CHECK(mixer.is_block_ramp(LOUDNESS, 0));
	for (int i = 0; i < 5; i++) {
		CHECK(mixer.is_block_constant(0));
	}
}

TEST_CASE("[Audio][AudioServer] REQ-10: Every change of a speaker is spread over one block") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ", get_player_volumes(AudioFrame(1, 0.5)));
	REQUIRE(mixer.is_block_constant(0.5));

	// Switched on: the bus goes from direct to the speaker. Both sides as one signal are 0.375.
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.4, 0));
	CHECK(mixer.is_block_ramp(0.5, 0.15));
	CHECK(mixer.is_block_constant(0.15));

	// Moved.
	audio->set_bus_speaker_volumes(speaker, get_speaker_volumes(1, 0));
	CHECK(mixer.is_block_ramp(0.15, 0.375));
	CHECK(mixer.is_block_constant(0.375));

	// Another side.
	audio->set_bus_speaker_stereo_side(speaker, AuSE::STEREO_SIDE_RIGHT);
	CHECK(mixer.is_block_ramp(0.375, 0.25));
	CHECK(mixer.is_block_constant(0.25));

	// Removed.
	audio->remove_bus_speaker(speaker);
	CHECK(mixer.is_block_ramp(0.25, 0.5));
	CHECK(mixer.is_block_constant(0.5));

	// The same for `Master`.
	speaker = audio->add_bus_speaker("Master", true, get_speaker_volumes(0.4, 0));
	CHECK(mixer.is_block_ramp(0.5, 0.15));
	CHECK(mixer.is_block_constant(0.15));
	audio->remove_bus_speaker(speaker);
	CHECK(mixer.is_block_ramp(0.15, 0.5));
	CHECK(mixer.is_block_constant(0.5));
}

TEST_CASE("[Audio][AudioServer] REQ-11: Without its speakers the bus is heard directly again") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	AudioServer::BusSpeaker *first = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0));
	AudioServer::BusSpeaker *second = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.25, 0));
	mixer.mix_block();
	audio->remove_bus_speaker(first);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS * 0.25f));
	audio->remove_bus_speaker(second);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS));

	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	AudioServer::BusSpeaker *third = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0));
	mixer.mix_block();
	REQUIRE(mixer.is_block_constant(LOUDNESS * 0.5f));
	audio->remove_bus_speaker(third);
	mixer.mix_block();
	CHECK(mixer.is_block_constant(0));
}

TEST_CASE("[Audio][AudioServer] REQ-12: Master can be played, and no setup makes a loop") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	const float meter = Math::linear_to_db(LOUDNESS);

	audio->add_bus_speaker("Master", true, get_speaker_volumes(0.5, 0));
	mixer.mix_block();
	for (int i = 0; i < 10; i++) {
		CHECK(mixer.is_block_constant(LOUDNESS * 0.5f));
	}
	// The bus itself does not hear its speaker.
	CHECK(audio->get_bus_peak_volume_left_db(0, 0) == doctest::Approx(meter));

	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	mixer.mix_block();
	for (int i = 0; i < 10; i++) {
		CHECK(mixer.is_block_constant(LOUDNESS * 1.5f));
	}
	CHECK(audio->get_bus_peak_volume_left_db(0, 0) == doctest::Approx(meter));

	// A bus that sends to itself goes to `Master`, so its speaker does too.
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_AUTO);
	audio->set_bus_send(mixer.dj, "DJ");
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0.5));
	mixer.mix_block();
	for (int i = 0; i < 10; i++) {
		CHECK(mixer.is_block_constant(LOUDNESS * 0.25f));
	}
}

TEST_CASE("[Audio][AudioServer] REQ-13: A speaker is not later than its bus") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();

	// The bus is heard directly on the left, its speaker on the right.
	mixer.play(memnew(SawPlayback), "DJ", get_player_volumes(AudioFrame(1, 0)));
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0, 1), AuSE::STEREO_SIDE_LEFT);
	mixer.mix_block();
	for (int i = 0; i < 5; i++) {
		CHECK(mixer.are_sides_equal());
	}

	audio->remove_bus_speaker(speaker);
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	audio->add_bus_speaker("Master", true, get_speaker_volumes(0, 1), AuSE::STEREO_SIDE_LEFT);
	mixer.mix_block();
	for (int i = 0; i < 5; i++) {
		CHECK(mixer.are_sides_equal());
	}
}

TEST_CASE("[Audio][AudioServer] REQ-15: Effects, volume, mute and solo of the bus count for its speakers") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	mixer.mix_block();
	REQUIRE(mixer.is_block_constant(LOUDNESS));

	Ref<AudioEffectAmplify> amplify;
	amplify.instantiate();
	amplify->set_volume_linear(0.5);
	audio->add_bus_effect(mixer.dj, amplify);
	CHECK(mixer.is_block_constant(LOUDNESS * 0.5f));

	audio->set_bus_volume_linear(mixer.dj, 0.5);
	CHECK(mixer.is_block_constant(LOUDNESS * 0.25f));

	audio->set_bus_mute(mixer.dj, true);
	CHECK(mixer.is_block_constant(0));
	audio->set_bus_mute(mixer.dj, false);
	CHECK(mixer.is_block_constant(LOUDNESS * 0.25f));

	audio->set_bus_count(3);
	audio->set_bus_solo(2, true);
	CHECK(mixer.is_block_constant(0));
	audio->set_bus_solo(2, false);
	audio->set_bus_solo(mixer.dj, true);
	CHECK(mixer.is_block_constant(LOUDNESS * 0.25f));
}

TEST_CASE("[Audio][AudioServer] REQ-16: Speakers work with stereo, 3.1, 5.1 and 7.1") {
	CHECK(int(AuSE::STEREO_SIDE_BOTH) == 0);
	CHECK(int(AuSE::STEREO_SIDE_LEFT) == 1);
	CHECK(int(AuSE::STEREO_SIDE_RIGHT) == 2);

	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	// On the bus: front 0.2 and 0.1, center 0.1, bass 0.4, rear 0.05 and 0.1, side 0.1 and 0.05.
	const Vector<AudioFrame> player_volumes = { AudioFrame(0.4, 0.2), AudioFrame(0.2, 0.8), AudioFrame(0.1, 0.2), AudioFrame(0.2, 0.1) };
	const float bus_outputs[8] = { 0.2, 0.1, 0.1, 0.4, 0.05, 0.1, 0.1, 0.05 };
	mixer.play("DJ", player_volumes);

	// Front, then 0.707 of center, rear and side. No bass.
	const float left[4] = { 0.2, 0.2707, 0.30605, 0.37675 };
	const float right[4] = { 0.1, 0.1707, 0.2414, 0.27675 };
	const AudioDriver::SpeakerMode modes[4] = { AudioDriver::SPEAKER_MODE_STEREO, AudioDriver::SPEAKER_SURROUND_31, AudioDriver::SPEAKER_SURROUND_51, AudioDriver::SPEAKER_SURROUND_71 };

	for (int mode = 0; mode < 4; mode++) {
		CAPTURE(mode);
		mixer.set_speaker_mode(modes[mode]);
		const int last_output = mode * 2 + 1;

		// With a place: one signal on the first and the last output only.
		AudioServer::SpeakerVolumes volumes;
		volumes.volume[0].left = 1;
		volumes.volume[mode].right = 1;
		AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, volumes);
		mixer.mix_block();
		for (int output = 0; output <= last_output; output++) {
			CAPTURE(output);
			const bool played = output == 0 || output == last_output;
			CHECK(mixer.is_block_constant(played ? (left[mode] + right[mode]) / 2 : 0, output));
		}
		audio->set_bus_speaker_stereo_side(speaker, AuSE::STEREO_SIDE_LEFT);
		mixer.mix_block();
		CHECK(mixer.is_block_constant(left[mode]));
		audio->set_bus_speaker_stereo_side(speaker, AuSE::STEREO_SIDE_RIGHT);
		mixer.mix_block();
		CHECK(mixer.is_block_constant(right[mode]));
		audio->remove_bus_speaker(speaker);

		// Without a place: the channels stay.
		for (AudioFrame &volume : volumes.volume) {
			volume = AudioFrame(1, 1);
		}
		speaker = audio->add_bus_speaker("DJ", false, volumes);
		mixer.mix_block();
		for (int output = 0; output <= last_output; output++) {
			CAPTURE(output);
			CHECK(mixer.is_block_constant(bus_outputs[output], output));
		}
		audio->remove_bus_speaker(speaker);
		mixer.mix_block();
	}
}

TEST_CASE("[Audio][AudioServer] REQ-17: A speaker of a missing bus is silent until the bus exists") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	audio->add_bus_speaker("Club", true, get_speaker_volumes(0.5, 0.5));
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));

	audio->set_bus_count(3);
	audio->set_bus_name(2, "Club");
	mixer.play("Club", get_player_volumes(AudioFrame(0.5, 0.5)));
	CHECK(mixer.is_block_constant(LOUDNESS + LOUDNESS * 0.25f));

	// The player falls back to `Master` as always, the speaker does not.
	audio->remove_bus(2);
	CHECK(mixer.is_block_constant(LOUDNESS + LOUDNESS * 0.5f));
	CHECK(mixer.is_block_constant(LOUDNESS + LOUDNESS * 0.5f));
}

TEST_CASE("[Audio][AudioServer] REQ-27: Without a speaker in range there is no extra work, and removed ones are freed") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0, 0));
	mixer.mix_block();
	mixer.play("DJ");
	CHECK(audio->is_bus_channel_active(mixer.dj, 0));
	CHECK_FALSE(audio->is_bus_channel_active(0, 0));

	// As in a game: new volumes every frame, then the speaker leaves.
	for (int i = 0; i < 5; i++) {
		audio->set_bus_speaker_volumes(speaker, get_speaker_volumes(0.5, 0.5));
		audio->update();
		mixer.mix_block();
	}
	CHECK(mixer.is_block_constant(LOUDNESS * 0.5f));
	CHECK(audio->get_bus_speaker_count() == 1);
	audio->remove_bus_speaker(speaker);
	audio->update(); // Not yet: it fades out first.
	CHECK(audio->get_bus_speaker_count() == 1);
	CHECK(mixer.is_block_ramp(LOUDNESS * 0.5f, LOUDNESS));
	audio->update();
	CHECK(audio->get_bus_speaker_count() == 0);
	CHECK(mixer.is_block_constant(LOUDNESS));
}

TEST_CASE("[Audio][AudioServer] REQ-27: Removed speakers are freed while the device sleeps") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	for (int i = 0; i < 3; i++) {
		audio->remove_bus_speaker(audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1)));
	}
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	CHECK(audio->get_bus_speaker_count() == 4); // The next mix step could still come.
	OS::get_singleton()->delay_usec(600'000);
	audio->update();
	CHECK(audio->get_bus_speaker_count() == 1);
}

#ifdef THREADS_ENABLED
// Mixes without a pause on a thread of its own and remembers the quietest and the loudest value.
struct MixThread {
	SpeakerMixer &mixer;
	Thread thread;
	SafeFlag exit;
	SafeNumeric<uint32_t> block_count;
	float lowest = 1;
	float highest = 0;

	static void _run(void *p_self) {
		MixThread *self = static_cast<MixThread *>(p_self);
		while (!self->exit.is_set()) {
			for (const float value : self->mixer.mix_all_outputs()) {
				self->lowest = MIN(self->lowest, value);
				self->highest = MAX(self->highest, value);
			}
			self->block_count.increment();
		}
	}

	// Until a whole block was mixed after this call.
	void wait_for_block() {
		const uint32_t target = block_count.get() + 2;
		while (block_count.get() < target) {
			Thread::yield();
		}
	}

	void finish() {
		exit.set();
		thread.wait_to_finish();
	}

	MixThread(SpeakerMixer &r_mixer) :
			mixer(r_mixer) {
		thread.start(_run, this);
	}
};

// Shorter than the system can sleep.
void wait_usec(uint64_t p_usec) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	while (OS::get_singleton()->get_ticks_usec() - start < p_usec) {
	}
}

TEST_CASE("[Audio][AudioServer] REQ-10: Speakers that come and go while another thread mixes are never too loud or silent") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	MixThread mix_thread(mixer);

	// The speaker is as loud as the bus itself, so nobody hears whether it is there.
	for (int i = 0; i < 500; i++) {
		wait_usec(i % 20); // Each round at another moment of the mix step.
		AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", false, get_speaker_volumes(1, 1));
		mix_thread.wait_for_block();
		audio->set_bus_speaker_volumes(speaker, get_speaker_volumes(1, 1));
		wait_usec(i % 20);
		audio->remove_bus_speaker(speaker);
		mix_thread.wait_for_block();
		audio->update();
	}
	mix_thread.finish();
	audio->update();
	CHECK(audio->get_bus_speaker_count() == 0);
	CHECK(mix_thread.lowest == doctest::Approx(LOUDNESS).epsilon(0.001));
	CHECK(mix_thread.highest == doctest::Approx(LOUDNESS).epsilon(0.001));
}
#endif // THREADS_ENABLED

TEST_CASE("[Audio][AudioServer] REQ-19: An unknown side gives an error and changes nothing") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ", get_player_volumes(AudioFrame(1, 0)));
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1), AuSE::STEREO_SIDE_LEFT);
	mixer.mix_block();

	ErrorDetector errors;
	ERR_PRINT_OFF;
	audio->set_bus_speaker_stereo_side(speaker, AuSE::StereoSide(3));
	CHECK(errors.has_error);
	errors.clear();
	CHECK(audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1), AuSE::StereoSide(-1)) == nullptr);
	CHECK(errors.has_error);
	ERR_PRINT_ON;
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));
}

TEST_CASE("[Audio][AudioServer] REQ-19: A wrong bus or output mode gives an error and changes nothing") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	const Ref<AudioBusLayout> layout = audio->generate_bus_layout();

	ErrorDetector errors;
	ERR_PRINT_OFF;
	audio->set_bus_output_mode(-1, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	CHECK(errors.has_error);
	errors.clear();
	audio->set_bus_output_mode(2, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	CHECK(errors.has_error);
	errors.clear();
	// Through the binding, as a script passes the number.
	audio->call("set_bus_output_mode", mixer.dj, 3);
	CHECK(errors.has_error);
	errors.clear();
	audio->call("set_bus_output_mode", mixer.dj, -1);
	CHECK(errors.has_error);
	errors.clear();
	CHECK(audio->get_bus_output_mode(-1) == AuSE::BUS_OUTPUT_MODE_AUTO);
	CHECK(errors.has_error);
	errors.clear();
	CHECK(audio->get_bus_output_mode(2) == AuSE::BUS_OUTPUT_MODE_AUTO);
	CHECK(errors.has_error);
	errors.clear();
	layout->set("bus/1/output_mode", 3);
	CHECK(errors.has_error);
	ERR_PRINT_ON;

	CHECK(audio->get_bus_count() == 2);
	CHECK(audio->get_bus_output_mode(0) == AuSE::BUS_OUTPUT_MODE_AUTO);
	CHECK(audio->get_bus_output_mode(mixer.dj) == AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	CHECK(int(layout->get("bus/1/output_mode")) == 1);
}

// Stands in for the web: "Default" means sample, and every sample is at 1 second. The sound still comes from the dummy driver.
class SampleDriver : public AudioDriver {
	AudioDriver *dummy = AudioDriver::get_singleton();

	static bool _has_web_feature(const String &p_feature) { return p_feature == "web"; }

public:
	int started = 0;
	int stopped = 0;
	int paused = 0;

	virtual const char *get_name() const override { return "Sample"; }
	virtual Error init() override { return OK; }
	virtual void start() override {}
	virtual int get_mix_rate() const override { return dummy->get_mix_rate(); }
	virtual SpeakerMode get_speaker_mode() const override { return dummy->get_speaker_mode(); }
	virtual void lock() override { dummy->lock(); }
	virtual void unlock() override { dummy->unlock(); }
	virtual void finish() override {}

	virtual bool is_stream_registered_as_sample(const Ref<AudioStream> &p_stream) const override { return true; }
	virtual void start_sample_playback(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) override { started++; }
	virtual void stop_sample_playback(const Ref<AudioSamplePlayback> &p_playback) override { stopped++; }
	virtual void set_sample_playback_pause(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) override { paused += p_paused ? 1 : -1; }
	virtual double get_sample_playback_position(const Ref<AudioSamplePlayback> &p_playback) override { return 1.0; }

	void set_web(bool p_enabled) { OS::get_singleton()->set_has_server_feature_callback(p_enabled ? _has_web_feature : nullptr); }

	SampleDriver() {
		set_singleton();
		ProjectSettings::get_singleton()->set_setting("audio/general/default_playback_type", 1);
	}
	~SampleDriver() {
		set_web(false);
		ProjectSettings::get_singleton()->set_setting("audio/general/default_playback_type", 0);
		dummy->set_singleton();
	}
};

// 2 seconds that rise from 0 to 1, so the loudness tells the position.
Ref<AudioStreamWAV> get_rising_wav() {
	constexpr int frames = 88200;
	Vector<uint8_t> data;
	data.resize(frames * 2);
	for (int i = 0; i < frames; i++) {
		encode_uint16(uint16_t(int64_t(i) * 32767 / frames), data.ptrw() + i * 2);
	}
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_data(data);
	return wav;
}

AudioStreamPlayer *add_player(const Ref<AudioStream> &p_stream, AuSE::PlaybackType p_type = AuSE::PLAYBACK_TYPE_DEFAULT) {
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_stream(p_stream);
	player->set_bus("DJ");
	player->set_playback_type(p_type);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

// The third block: the first starts with the silent lookahead, and the speaker fades in.
float get_heard_value(SpeakerMixer &r_mixer) {
	r_mixer.mix_block();
	r_mixer.mix_block();
	return r_mixer.mix_block()[0];
}

TEST_CASE("[Audio][AudioServer] REQ-24: A bus is streamed if its way to Master meets a speaker or a mode") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_bus_count(3);
	audio->set_bus_name(2, "Radio");
	audio->set_bus_send(2, "DJ");
	audio->add_bus_speaker("Club", true, get_speaker_volumes(1, 1)); // There is no such bus.
	CHECK_FALSE(audio->is_bus_streamed("Radio"));
	CHECK_FALSE(audio->is_bus_streamed("DJ"));
	CHECK_FALSE(audio->is_bus_streamed("Master"));

	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	CHECK(audio->is_bus_streamed("Radio"));
	CHECK(audio->is_bus_streamed("DJ"));
	CHECK_FALSE(audio->is_bus_streamed("Master"));
	audio->remove_bus_speaker(speaker);
	CHECK_FALSE(audio->is_bus_streamed("Radio"));

	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	CHECK(audio->is_bus_streamed("Radio"));
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_AUTO);

	// A send to a later bus is invalid and goes to `Master`, as in the mixer.
	audio->set_bus_send(mixer.dj, "Radio");
	audio->set_bus_output_mode(2, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	CHECK(audio->is_bus_streamed("Radio"));
	CHECK_FALSE(audio->is_bus_streamed("DJ"));

	// A player on a missing bus plays on `Master`.
	CHECK_FALSE(audio->is_bus_streamed("Missing"));
	audio->add_bus_speaker("Master", true, get_speaker_volumes(1, 1));
	CHECK(audio->is_bus_streamed("Missing"));
	CHECK(audio->is_bus_streamed("DJ"));
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-24, REQ-25, REQ-26: Default sounds of a player reach the speaker, samples do not") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	AudioStreamPlayer *early = add_player(get_rising_wav());
	AudioStreamPlayer *sample = add_player(get_rising_wav(), AuSE::PLAYBACK_TYPE_SAMPLE);
	early->play();
	sample->play();
	early->set_volume_linear(0.5);
	audio->update();
	REQUIRE(driver.started == 2);
	CHECK(driver.stopped == 0);
	CHECK(early->get_stream_playback()->get_is_sample());

	// REQ-25: the running sound goes on at 1 second, with its new volume. From the start it would be near 0.
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	CHECK(driver.stopped == 1);
	CHECK_FALSE(early->get_stream_playback()->get_is_sample());
	CHECK(early->is_playing());
	CHECK(get_heard_value(mixer) == doctest::Approx(0.255).epsilon(0.03));

	// REQ-26.
	CHECK(sample->get_stream_playback()->get_is_sample());
	CHECK(sample->is_playing());

	// REQ-24: a sound that starts after the speaker.
	early->stop();
	mixer.mix_block();
	AudioStreamPlayer *late = add_player(get_rising_wav());
	late->play(1.0);
	CHECK(driver.started == 2);
	CHECK_FALSE(late->get_stream_playback()->get_is_sample());
	CHECK(get_heard_value(mixer) == doctest::Approx(0.51).epsilon(0.03));

	memdelete(early);
	memdelete(late);
	memdelete(sample);
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-25: A paused sample stays paused, also when an output mode arrives") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	AudioStreamPlayer *player = add_player(get_rising_wav());
	player->play();
	player->set_stream_paused(true);
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	audio->update();
	CHECK_FALSE(player->get_stream_playback()->get_is_sample());
	CHECK(player->get_stream_paused());
	CHECK(get_heard_value(mixer) == 0);
	player->set_stream_paused(false);
	CHECK(get_heard_value(mixer) == doctest::Approx(0.515).epsilon(0.03));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-25: A sample goes on as a stream with its last volume and pitch") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	AudioStreamPlayer *player = add_player(get_rising_wav());
	player->play();
	player->set_volume_linear(0.25);
	player->set_volume_linear(0.5);
	player->set_pitch_scale(4);
	CHECK(player->get_stream_playback()->get_is_sample());
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	REQUIRE_FALSE(player->get_stream_playback()->get_is_sample());
	CHECK(get_heard_value(mixer) == doctest::Approx(0.272).epsilon(0.03));
	for (int i = 0; i < 7; i++) {
		mixer.mix_block();
	}
	// 10 blocks at the fourfold speed. At the normal speed it would be at 1.12 seconds.
	CHECK(player->get_playback_position() == doctest::Approx(1.0 + 10 * BLOCK * 4 / 44100.0).epsilon(0.03));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-25: A sample in IMA ADPCM does not start again") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	Vector<uint8_t> data;
	data.resize_initialized(44100); // 2 seconds, 2 frames per byte.
	wav->set_format(AudioStreamWAV::FORMAT_IMA_ADPCM);
	wav->set_mix_rate(44100);
	wav->set_data(data);
	AudioStreamPlayer *player = add_player(wav);
	player->play();
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	CHECK_FALSE(player->get_stream_playback()->get_is_sample());
	CHECK(player->get_playback_position() == doctest::Approx(1.0).epsilon(0.02));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-24, REQ-25: Channels of the audio mixer reach the speaker") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	AudioMixerServer *channels = AudioMixerServer::get_singleton();
	Ref<AudioMixerChannel> channel;
	channel.instantiate();
	channel->set_channel_name("music");
	channel->set_bus("DJ");
	channels->add_channel(channel);
	channels->play("music", get_rising_wav());
	CHECK(driver.started == 1);

	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	CHECK(driver.stopped == 1);
	CHECK(get_heard_value(mixer) == doctest::Approx(0.51).epsilon(0.03));

	channels->play("music", get_rising_wav(), 1.0);
	CHECK(driver.started == 1);
	mixer.mix_block();
	CHECK(get_heard_value(mixer) == doctest::Approx(0.515).epsilon(0.03));
	channels->reset();
}

TEST_CASE("[Audio][AudioServer] REQ-24, REQ-25: Polyphonic sounds follow their own bus and the bus of their player") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_bus_count(3);
	audio->set_bus_name(2, "Radio");
	Ref<AudioStreamPolyphonic> stream;
	stream.instantiate();
	Ref<AudioStreamPlaybackPolyphonic> playback = stream->instantiate_playback();
	mixer.play(playback, "DJ", get_player_volumes(AudioFrame(1, 1)));

	// Without a bus the sound names `Master`, but its player is on "DJ".
	const AudioStreamPlaybackPolyphonic::ID sound = playback->play_stream(get_rising_wav());
	REQUIRE(driver.started == 1);
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->update();
	CHECK(driver.stopped == 1);
	CHECK(playback->is_stream_playing(sound));
	CHECK(get_heard_value(mixer) == doctest::Approx(0.51).epsilon(0.03));
	playback->stop_stream(sound);
	mixer.mix_block();
	mixer.mix_block();

	playback->play_stream(get_rising_wav(), 1.0);
	CHECK(driver.started == 1);
	CHECK(get_heard_value(mixer) == doctest::Approx(0.51).epsilon(0.03));

	// The bus of the sound counts too, here for a player on `Master`.
	Ref<AudioStreamPlaybackPolyphonic> other = stream->instantiate_playback();
	mixer.play(other, "Master", get_player_volumes(AudioFrame(1, 1)));
	other->play_stream(get_rising_wav(), 0, 0, 1, AuSE::PLAYBACK_TYPE_DEFAULT, "DJ");
	CHECK(driver.started == 1);
	other->play_stream(get_rising_wav(), 0, 0, 1, AuSE::PLAYBACK_TYPE_DEFAULT, "Radio");
	CHECK(driver.started == 2);
	audio->set_bus_output_mode(2, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	audio->update();
	CHECK(driver.stopped == 2);
}

TEST_CASE("[SceneTree][Audio][AudioServer] REQ-26: On the web a sample on a bus with speakers gives one message per player") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioStreamPlayer *player = add_player(get_rising_wav(), AuSE::PLAYBACK_TYPE_SAMPLE);
	player->set_name("Song");
	driver.set_web(true);
	WarningRecorder recorder;
	ERR_PRINT_OFF;
	player->play();
	SceneTree::get_singleton()->process(0.1);
	CHECK(recorder.warnings.is_empty()); // No speaker yet.

	AudioServer::get_singleton()->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	driver.set_web(false);
	SceneTree::get_singleton()->process(0.1);
	CHECK(recorder.warnings.is_empty()); // Not on the web.

	driver.set_web(true);
	SceneTree::get_singleton()->process(0.1);
	SceneTree::get_singleton()->process(0.1);
	player->play();
	SceneTree::get_singleton()->process(0.1);
	ERR_PRINT_ON;
	REQUIRE(recorder.warnings.size() == 1);
	const String expected = R"(Speakers play the bus "DJ", but the sound of "/root/Song" is a sample and is heard directly. Set its "Playback Type" to "Default" or "Stream".)";
	CHECK(recorder.warnings[0] == expected);
	CHECK(player->get_stream_playback()->get_is_sample());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a pause also reaches a sample that fades out (#952 REQ-12)") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioStreamPlayer *player = add_player(get_rising_wav());
	player->play();
	REQUIRE(player->get_stream_playback()->get_is_sample());
	player->set_playback_type(AuSE::PLAYBACK_TYPE_STREAM);
	player->transition_to(get_rising_wav());
	REQUIRE_FALSE(player->get_stream_playback()->get_is_sample()); // The old one still is a sample.
	player->set_stream_paused(true);
	CHECK(driver.paused == 1);
	player->set_stream_paused(false);
	CHECK(driver.paused == 0);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: the message about samples also comes while a stream waits (#952, REQ-26)") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioStreamPlayer *player = add_player(get_rising_wav(), AuSE::PLAYBACK_TYPE_SAMPLE);
	Ref<AudioStreamTransition> out_in;
	out_in.instantiate();
	out_in->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
	out_in->set_fade_out_duration(10.0f);
	WarningRecorder recorder;
	driver.set_web(true);
	ERR_PRINT_OFF;
	player->play();
	player->transition_to(get_rising_wav(), out_in);
	AudioServer::get_singleton()->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	SceneTree::get_singleton()->process(0.1);
	SceneTree::get_singleton()->process(0.1);
	ERR_PRINT_ON;
	CHECK(player->is_fading());
	CHECK(recorder.warnings.size() == 1);
	memdelete(player);
}

TEST_CASE("[Audio][AudioServer] REQ-26: On the web a polyphonic sample on a bus with speakers gives one message") {
	SpeakerMixer mixer;
	SampleDriver driver;
	AudioServer *audio = AudioServer::get_singleton();
	Ref<AudioStreamPolyphonic> stream;
	stream.instantiate();
	Ref<AudioStreamPlaybackPolyphonic> playback = stream->instantiate_playback();
	mixer.play(playback, "DJ", get_player_volumes(AudioFrame(1, 1)));
	const Ref<AudioStreamWAV> wav = get_rising_wav();
	WarningRecorder recorder;
	ERR_PRINT_OFF;
	driver.set_web(true);
	LocalVector<AudioStreamPlaybackPolyphonic::ID> sounds;
	sounds.push_back(playback->play_stream(wav, 0, 0, 1, AuSE::PLAYBACK_TYPE_SAMPLE));
	CHECK(recorder.warnings.is_empty()); // No speaker yet.

	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	driver.set_web(false);
	sounds.push_back(playback->play_stream(wav, 0, 0, 1, AuSE::PLAYBACK_TYPE_SAMPLE));
	CHECK(recorder.warnings.is_empty()); // Not on the web.

	driver.set_web(true);
	sounds.push_back(playback->play_stream(wav));
	CHECK(recorder.warnings.is_empty()); // "Default" goes on as a stream.
	CHECK(driver.started == 2);
	sounds.push_back(playback->play_stream(wav, 0, 0, 1, AuSE::PLAYBACK_TYPE_SAMPLE));
	sounds.push_back(playback->play_stream(wav, 0, 0, 1, AuSE::PLAYBACK_TYPE_SAMPLE, "DJ"));
	ERR_PRINT_ON;
	CHECK(driver.started == 4); // They stay samples.
	REQUIRE(recorder.warnings.size() == 1);
	CHECK(recorder.warnings[0].contains("AudioStreamPolyphonic"));

	// A sample and its playback hold each other until the sample stops. This driver never ends one by itself.
	for (const AudioStreamPlaybackPolyphonic::ID sound : sounds) {
		playback->stop_stream(sound);
	}
	mixer.mix_block();
	CHECK(driver.stopped == 4);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Audio][AudioServer] REQ-21: In the editor no bus is streamed") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	audio->add_bus_speaker("DJ", true, get_speaker_volumes(1, 1));
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	REQUIRE(audio->is_bus_streamed("DJ"));
	Engine::get_singleton()->set_editor_hint(true); // The test runner switches it off again.
	CHECK_FALSE(audio->is_bus_streamed("DJ"));
}

TEST_CASE("[Audio][AudioServer] REQ-21: In the editor every bus is heard directly") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	Engine::get_singleton()->set_editor_hint(true); // The test runner switches it off again.
	audio->set_bus_output_mode(0, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	audio->set_bus_output_mode(mixer.dj, AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);

	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(audio->get_bus_output_mode(mixer.dj) == AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);
	CHECK(int(audio->generate_bus_layout()->get("bus/1/output_mode")) == 2);
}

TEST_CASE("[Audio][AudioServer] REQ-21: In the editor speakers are silent and the bus stays direct") {
	SpeakerMixer mixer;
	AudioServer *audio = AudioServer::get_singleton();
	mixer.play("DJ");
	Engine::get_singleton()->set_editor_hint(true); // The test runner switches it off again.
	AudioServer::BusSpeaker *speaker = audio->add_bus_speaker("DJ", true, get_speaker_volumes(0.5, 0.5));
	audio->add_bus_speaker("Master", true, get_speaker_volumes(0.5, 0.5));
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));
	audio->remove_bus_speaker(speaker);
	CHECK(mixer.is_block_constant(LOUDNESS));
	CHECK(mixer.is_block_constant(LOUDNESS));
}
#endif // TOOLS_ENABLED

} // namespace TestAudioServerSpeakers
