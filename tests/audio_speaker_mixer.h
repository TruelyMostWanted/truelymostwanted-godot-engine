/**************************************************************************/
/*  audio_speaker_mixer.h                                                 */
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

#pragma once

#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"

// Mixes audio on the test thread and gives what the device would get.
namespace TestAudioSpeakerMixer {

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

class ConstantStream : public AudioStream {
	GDCLASS(ConstantStream, AudioStream);

public:
	virtual Ref<AudioStreamPlayback> instantiate_playback() override { return memnew(ConstantPlayback); }
};

// A saw that never repeats within one block, so sound that comes too late is seen.
class SawPlayback : public AudioStreamPlayback {
	GDCLASS(SawPlayback, AudioStreamPlayback);

	int position = 0;

public:
	virtual void start(double p_from_pos = 0.0) override {}
	virtual void stop() override {}
	virtual bool is_playing() const override { return true; }
	virtual void tag_used_streams() override {}
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		for (int i = 0; i < p_frames; i++) {
			const float value = (position++ % 1000) / 1000.0f;
			p_buffer[i] = AudioFrame(value, value);
		}
		return p_frames;
	}
};

// The highest possible tone, so a filter that makes the sound dull makes it quiet.
class HighPlayback : public AudioStreamPlayback {
	GDCLASS(HighPlayback, AudioStreamPlayback);

	bool up = false;

public:
	virtual void start(double p_from_pos = 0.0) override {}
	virtual void stop() override {}
	virtual bool is_playing() const override { return true; }
	virtual void tag_used_streams() override {}
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		for (int i = 0; i < p_frames; i++) {
			up = !up;
			p_buffer[i] = up ? AudioFrame(LOUDNESS, LOUDNESS) : AudioFrame(-LOUDNESS, -LOUDNESS);
		}
		return p_frames;
	}
};

class HighStream : public AudioStream {
	GDCLASS(HighStream, AudioStream);

public:
	virtual Ref<AudioStreamPlayback> instantiate_playback() override { return memnew(HighPlayback); }
};

inline Vector<AudioFrame> get_player_volumes(const AudioFrame &p_volume) {
	Vector<AudioFrame> volumes;
	volumes.resize(AuSC::MAX_CHANNELS_PER_BUS);
	volumes.fill(p_volume);
	return volumes;
}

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
		set_speaker_mode(AudioDriver::SPEAKER_MODE_STEREO);
		driver->set_use_threads(true);
	}

	void set_speaker_mode(AudioDriver::SpeakerMode p_mode) {
		driver->finish();
		driver->set_speaker_mode(p_mode);
		driver->init();
		driver->start();
	}

	void play(const StringName &p_bus) {
		play(p_bus, get_player_volumes(AudioFrame(1, 1)));
	}

	void play(const StringName &p_bus, const Vector<AudioFrame> &p_volumes) {
		play(memnew(ConstantPlayback), p_bus, p_volumes);
	}

	void play(const Ref<AudioStreamPlayback> &p_playback, const StringName &p_bus, const Vector<AudioFrame> &p_volumes) {
		AudioServer::get_singleton()->start_playback_stream(p_playback, p_bus, p_volumes);
		// The first block starts with the silent lookahead.
		mix_block();
	}

	// All outputs of one block as the device gets them, one after the other for each frame, from -1 to 1.
	Vector<float> mix_all_outputs() {
		Vector<int32_t> samples;
		samples.resize(BLOCK * driver->get_channels());
		driver->mix_audio(BLOCK, samples.ptrw());
		Vector<float> outputs;
		for (int i = 0; i < BLOCK * AudioServer::get_singleton()->get_channel_count() * 2; i++) {
			outputs.push_back(samples[i] / 2147481600.0f); // ((1 << 20) - 1) << 11 is full level.
		}
		return outputs;
	}

	// One output of one block, 0 is the left side.
	Vector<float> mix_block(int p_output = 0) {
		const Vector<float> outputs = mix_all_outputs();
		const int output_count = outputs.size() / BLOCK;
		Vector<float> block;
		for (int i = 0; i < BLOCK; i++) {
			block.push_back(outputs[i * output_count + p_output]);
		}
		return block;
	}

	// Left and right play the same, and it is not silence.
	bool are_sides_equal() {
		const Vector<float> outputs = mix_all_outputs();
		float peak = 0;
		for (int i = 0; i < BLOCK; i++) {
			if (Math::abs(outputs[i * 2] - outputs[i * 2 + 1]) > 0.0001f) {
				return false;
			}
			peak = MAX(peak, Math::abs(outputs[i * 2]));
		}
		return peak > 0.1f;
	}

	bool is_block_constant(float p_value, int p_output = 0) {
		for (const float value : mix_block(p_output)) {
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

	// Lets the nodes of the scene tree follow their place until the sound no longer changes.
	void settle() {
		for (int i = 0; i < 3; i++) {
			SceneTree::get_singleton()->physics_process(1.0 / 60.0);
			mix_all_outputs();
		}
	}

	// The highest value of every output, for sounds that are not constant.
	Vector<float> get_peaks() {
		const Vector<float> outputs = mix_all_outputs();
		const int output_count = outputs.size() / BLOCK;
		Vector<float> peaks;
		peaks.resize(output_count);
		peaks.fill(0);
		for (int i = 0; i < outputs.size(); i++) {
			float &peak = peaks.write[i % output_count];
			peak = MAX(peak, Math::abs(outputs[i]) / LOUDNESS);
		}
		return peaks;
	}

	// How loud every output plays the constant sound, 1 is unchanged.
	Vector<float> get_levels() {
		const Vector<float> outputs = mix_all_outputs();
		const int output_count = outputs.size() / BLOCK;
		Vector<float> levels;
		for (int i = 0; i < output_count; i++) {
			levels.push_back(outputs[i] / LOUDNESS);
		}
		return levels;
	}
};

inline bool are_levels_equal(const Vector<float> &p_levels, const Vector<float> &p_expected) {
	if (p_levels.size() != p_expected.size()) {
		return false;
	}
	for (int i = 0; i < p_levels.size(); i++) {
		if (Math::abs(p_levels[i] - p_expected[i]) > 0.0002f) {
			return false;
		}
	}
	return true;
}

struct WarningRecorder {
	ErrorHandlerList handler;
	Vector<String> warnings;

	static void _record(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_WARNING) {
			static_cast<WarningRecorder *>(p_self)->warnings.push_back(String::utf8(p_error));
		}
	}

	WarningRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~WarningRecorder() { remove_error_handler(&handler); }
};

} // namespace TestAudioSpeakerMixer
