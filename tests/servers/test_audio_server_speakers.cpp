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
#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_bus_layout.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"

namespace TestAudioServerSpeakers {

constexpr int BLOCK = 512; // Frames of one mix step.
constexpr float LOUDNESS = 0.5f;

// Plays the same value forever, so every change of the output comes from the mixer.
class ConstantPlayback : public AudioStreamPlayback {
	GDCLASS(ConstantPlayback, AudioStreamPlayback);

public:
	virtual void start(double p_from_pos = 0.0) override {}
	virtual void stop() override {}
	virtual bool is_playing() const override { return true; }
	virtual void tag_used_streams() override {}
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		for (int i = 0; i < p_frames; i++) {
			p_buffer[i] = AudioFrame(LOUDNESS, LOUDNESS);
		}
		return p_frames;
	}
};

// Mixes on the test thread: the dummy driver of [Audio] tests starts with a thread of its own.
struct SpeakerMixer {
	AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
	int dj = 1;

	SpeakerMixer() {
		driver->finish();
		driver->set_use_threads(false);
		driver->init();
		driver->start();

		AudioServer *audio = AudioServer::get_singleton();
		audio->set_bus_count(2);
		audio->set_bus_name(dj, "DJ");
	}

	~SpeakerMixer() {
		driver->set_use_threads(true);
	}

	void play(const StringName &p_bus) {
		Vector<AudioFrame> volumes;
		volumes.resize(AuSC::MAX_CHANNELS_PER_BUS);
		volumes.fill(AudioFrame(1, 1));
		AudioServer::get_singleton()->start_playback_stream(Ref<AudioStreamPlayback>(memnew(ConstantPlayback)), p_bus, volumes);
		// The first block starts with the silent lookahead.
		mix_block();
	}

	// The left side of one block as the device gets it, from -1 to 1.
	Vector<float> mix_block() {
		const int channels = driver->get_channels();
		Vector<int32_t> samples;
		samples.resize(BLOCK * channels);
		driver->mix_audio(BLOCK, samples.ptrw());
		Vector<float> left;
		for (int i = 0; i < BLOCK; i++) {
			left.push_back(samples[i * channels] / 2147481600.0f); // ((1 << 20) - 1) << 11 is full level.
		}
		return left;
	}

	bool is_block_constant(float p_value) {
		for (const float value : mix_block()) {
			if (Math::abs(value - p_value) > 0.0001f) {
				return false;
			}
		}
		return true;
	}

	// One straight line over the whole block.
	bool is_block_ramp(float p_from, float p_to) {
		const Vector<float> block = mix_block();
		for (int i = 0; i < BLOCK; i++) {
			if (Math::abs(block[i] - (p_from + (p_to - p_from) * i / BLOCK)) > 0.0001f) {
				return false;
			}
		}
		return true;
	}
};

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

#ifdef TOOLS_ENABLED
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
#endif // TOOLS_ENABLED

} // namespace TestAudioServerSpeakers
