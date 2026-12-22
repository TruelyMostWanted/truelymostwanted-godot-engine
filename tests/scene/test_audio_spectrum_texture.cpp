/**************************************************************************/
/*  test_audio_spectrum_texture.cpp                                       */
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

TEST_FORCE_LINK(test_audio_spectrum_texture)

#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/audio_tap.h"
#include "servers/audio/effects/audio_effect_amplify.h"

namespace TestAudioSpectrumTexture {

// One step of the mixer, see `AudioServer::init()`.
constexpr int STEP = 512;

// Plays a constant level or a ramp from 0 to the level, every 256 samples. All values are exact floats.
class LevelPlayback : public AudioStreamPlayback {
	GDCLASS(LevelPlayback, AudioStreamPlayback);

public:
	AudioFrame level;
	bool ramp = false;
	bool sample = false;
	int length = -1; // In samples, -1 = endless.
	int position = 0;
	bool playing = false;

	static AudioFrame get_value(const AudioFrame &p_level, bool p_ramp, int p_position) {
		return p_ramp ? p_level * (float(p_position % 256) / 256.0f) : p_level;
	}

	virtual void start(double p_from_pos = 0.0) override {
		position = 0;
		playing = true;
	}
	virtual void stop() override { playing = false; }
	virtual bool is_playing() const override { return playing; }
	virtual int get_loop_count() const override { return 0; }
	virtual double get_playback_position() const override { return 0.0; }
	virtual void seek(double p_time) override {}
	virtual void tag_used_streams() override {}
	virtual bool get_is_sample() const override { return sample; }

	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		const int frames = length < 0 ? p_frames : MIN(p_frames, length - position);
		for (int i = 0; i < p_frames; i++) {
			p_buffer[i] = i < frames ? get_value(level, ramp, position + i) : AudioFrame(0, 0);
		}
		position += frames;
		playing = frames == p_frames;
		return frames;
	}
};

Ref<LevelPlayback> make_playback(float p_left, float p_right, bool p_ramp = false) {
	Ref<LevelPlayback> playback;
	playback.instantiate();
	playback->level = AudioFrame(p_left, p_right);
	playback->ramp = p_ramp;
	return playback;
}

Vector<AudioFrame> make_volumes(float p_front, float p_other) {
	Vector<AudioFrame> volumes;
	volumes.push_back(AudioFrame(p_front, p_front));
	for (int i = 1; i < AuSC::MAX_CHANNELS_PER_BUS; i++) {
		volumes.push_back(AudioFrame(p_other, p_other));
	}
	return volumes;
}

void play(const Ref<LevelPlayback> &p_playback, const StringName &p_bus, float p_volume = 1.0f) {
	AudioServer::get_singleton()->start_playback_stream(p_playback, p_bus, make_volumes(p_volume, p_volume));
}

Vector<Ref<AudioStreamPlayback>> make_list(const Ref<LevelPlayback> &p_first, const Ref<LevelPlayback> &p_second = Ref<LevelPlayback>()) {
	Vector<Ref<AudioStreamPlayback>> list;
	list.push_back(p_first);
	if (p_second.is_valid()) {
		list.push_back(p_second);
	}
	return list;
}

// Stops the thread of the dummy driver, so a test mixes step by step. Adds the buses "Music" (1) and "Effects" (2).
struct Mixer {
	Mixer(AudioDriver::SpeakerMode p_mode = AudioDriver::SPEAKER_MODE_STEREO) {
		AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
		driver->finish();
		driver->set_use_threads(false);
		driver->set_speaker_mode(p_mode);
		driver->init();
		driver->start();

		AudioServer *audio_server = AudioServer::get_singleton();
		audio_server->set_bus_count(3);
		audio_server->set_bus_name(1, "Music");
		audio_server->set_bus_name(2, "Effects");
	}

	~Mixer() {
		AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
		driver->set_use_threads(true);
		driver->set_speaker_mode(AudioDriver::SPEAKER_MODE_STEREO);
	}

	Vector<int32_t> mix(int p_steps) {
		AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
		Vector<int32_t> output;
		output.resize(p_steps * STEP * driver->get_channels());
		driver->mix_audio(p_steps * STEP, output.ptrw());
		return output;
	}
};

// A buffer that the mixer knows as long as this lives.
struct AddedTap {
	AudioTap tap;

	AddedTap() {
		tap.resize(4 * STEP);
		AudioServer::get_singleton()->add_tap(&tap);
	}
	~AddedTap() {
		AudioServer::get_singleton()->remove_tap(&tap);
	}

	// `p_back` = 0 is the newest sample.
	AudioFrame get_latest(int p_back) const {
		return tap.samples[uint32_t(tap.written.get() - 1 - p_back) & (tap.samples.size() - 1)];
	}

	// True if every sample of the last step has this value.
	bool is_level(float p_left, float p_right, float p_tolerance = 0.0001f) const {
		for (int i = 0; i < STEP; i++) {
			const AudioFrame frame = get_latest(i);
			if (Math::abs(frame.left - p_left) > p_tolerance || Math::abs(frame.right - p_right) > p_tolerance) {
				return false;
			}
		}
		return true;
	}

	bool is_silent() const { return is_level(0.0f, 0.0f, 0.0f); }
};

bool is_silent(const Vector<int32_t> &p_output) {
	for (int32_t value : p_output) {
		if (value != 0) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[Audio][AudioTap] The size is a power of two") {
	AudioTap tap;
	tap.resize(1000);
	CHECK(tap.samples.size() == 1024);
	tap.written.set(5);
	tap.resize(2048);
	CHECK(tap.samples.size() == 2048);
	CHECK(tap.written.get() == 0);
}

TEST_CASE("[Audio][AudioTap] A bus is copied with everything that plays on it, after its effects (REQ-1)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	Ref<AudioEffectAmplify> half;
	half.instantiate();
	half->set_volume_linear(0.5f);
	audio_server->add_bus_effect(1, half);

	AddedTap music;
	audio_server->set_tap_bus(&music.tap, "Music");
	AddedTap master;
	audio_server->set_tap_bus(&master.tap, "Master");

	play(make_playback(0.25f, 0.125f), "Music");
	play(make_playback(0.125f, 0.0625f), "Music");
	play(make_playback(0.5f, 0.25f), "Effects");
	mixer.mix(2);

	CHECK(music.tap.written.get() == 2 * STEP);
	CHECK(music.is_level(0.1875f, 0.09375f));
	CHECK(master.is_level(0.6875f, 0.34375f));
}

TEST_CASE("[Audio][AudioTap] A bus that does not exist gives zeros until it appears (REQ-1)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	AddedTap added;
	audio_server->set_tap_bus(&added.tap, "Radio");
	play(make_playback(0.5f, 0.25f), "Music");

	mixer.mix(2);
	CHECK(added.tap.written.get() == 2 * STEP);
	CHECK(added.is_silent());

	audio_server->set_bus_name(1, "Radio");
	play(make_playback(0.5f, 0.25f), "Radio");
	mixer.mix(2);
	CHECK(added.is_level(0.5f, 0.25f));
}

TEST_CASE("[Audio][AudioTap] Only the chosen playbacks are copied, sample by sample (REQ-2)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<LevelPlayback> first = make_playback(0.5f, 0.25f, true);
	const Ref<LevelPlayback> second = make_playback(0.25f, 0.125f);
	const Ref<LevelPlayback> other = make_playback(0.125f, 0.5f);

	AddedTap one;
	audio_server->set_tap_playbacks(&one.tap, make_list(first));
	AddedTap both;
	audio_server->set_tap_playbacks(&both.tap, make_list(first, second));

	play(first, "Music");
	play(second, "Effects");
	play(other, "Music");
	mixer.mix(3);

	// The mixer holds back the last samples of a playback for its fade-outs.
	bool one_same = true;
	bool both_same = true;
	for (int i = 0; i < 3 * STEP; i++) {
		const int position = i - AuSC::LOOKAHEAD_BUFFER_SIZE;
		const AudioFrame from_first = position < 0 ? AudioFrame(0, 0) : LevelPlayback::get_value(first->level, true, position);
		const AudioFrame from_second = position < 0 ? AudioFrame(0, 0) : second->level;
		one_same = one_same && one.tap.samples[i].left == from_first.left && one.tap.samples[i].right == from_first.right;
		both_same = both_same && both.tap.samples[i].left == from_first.left + from_second.left && both.tap.samples[i].right == from_first.right + from_second.right;
	}
	CHECK(one_same);
	CHECK(both_same);
}

TEST_CASE("[Audio][AudioTap] A playback of a 2D or 3D player is copied once, without distance and filter (REQ-2)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
	AddedTap added;
	audio_server->set_tap_playbacks(&added.tap, make_list(playback));

	// Several buses with their own volumes and a filter, as the positional players do.
	HashMap<StringName, Vector<AudioFrame>> bus_volumes;
	bus_volumes["Music"] = make_volumes(0.1f, 0.1f);
	bus_volumes["Effects"] = make_volumes(0.3f, 0.3f);
	audio_server->start_playback_stream(playback, bus_volumes, 0.0f, 1.0f, 0.5f, 5000.0f);
	mixer.mix(2);
	CHECK(added.is_level(0.5f, 0.25f, 0.0f));
}

TEST_CASE("[Audio][AudioTap] The output and the bus layout are the same with and without a buffer (REQ-10)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	Ref<AudioEffectAmplify> effect;
	effect.instantiate();
	effect->set_volume_db(-4.0f);
	audio_server->add_bus_effect(1, effect);
	audio_server->set_bus_volume_db(1, -3.0f);
	const Ref<AudioBusLayout> layout_before = audio_server->generate_bus_layout();

	const Ref<LevelPlayback> without_tap = make_playback(0.5f, 0.25f, true);
	play(without_tap, "Music", 0.7f);
	const Vector<int32_t> output_without = mixer.mix(8);
	CHECK_FALSE(is_silent(output_without));
	audio_server->stop_playback_stream(without_tap);
	mixer.mix(2);

	const Ref<LevelPlayback> with_tap = make_playback(0.5f, 0.25f, true);
	AddedTap bus;
	audio_server->set_tap_bus(&bus.tap, "Music");
	AddedTap player;
	audio_server->set_tap_playbacks(&player.tap, make_list(with_tap));
	play(with_tap, "Music", 0.7f);
	const Vector<int32_t> output_with = mixer.mix(8);

	CHECK_FALSE(bus.is_silent());
	CHECK_FALSE(player.is_silent());
	CHECK(output_with == output_without);

	const Ref<AudioBusLayout> layout_after = audio_server->generate_bus_layout();
	List<PropertyInfo> properties_before;
	layout_before->get_property_list(&properties_before);
	List<PropertyInfo> properties_after;
	layout_after->get_property_list(&properties_after);
	CHECK(properties_after.size() == properties_before.size());
	for (const PropertyInfo &property : properties_before) {
		CHECK_MESSAGE(layout_after->get(property.name) == layout_before->get(property.name), property.name);
	}
	CHECK(audio_server->get_bus_effect_count(1) == 1);
	CHECK(audio_server->get_bus_effect(1, 0) == effect);
}

TEST_CASE("[Audio][AudioTap] Volume, mute and solo of a bus do not change its samples (REQ-11)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	AddedTap added;
	audio_server->set_tap_bus(&added.tap, "Music");
	play(make_playback(0.5f, 0.25f), "Music");

	audio_server->set_bus_volume_db(1, -20.0f);
	mixer.mix(2);
	CHECK(added.is_level(0.5f, 0.25f));

	audio_server->set_bus_mute(1, true);
	CHECK(is_silent(mixer.mix(2)));
	CHECK(added.is_level(0.5f, 0.25f));
	audio_server->set_bus_mute(1, false);

	audio_server->set_bus_solo(2, true);
	CHECK(is_silent(mixer.mix(2)));
	CHECK(added.is_level(0.5f, 0.25f));
}

TEST_CASE("[Audio][AudioTap] The volume of a playback and a muted bus do not change its samples (REQ-11)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
	AddedTap added;
	audio_server->set_tap_playbacks(&added.tap, make_list(playback));

	play(playback, "Music", 0.0f);
	CHECK(is_silent(mixer.mix(2)));
	CHECK(added.is_level(0.5f, 0.25f, 0.0f));

	audio_server->set_playback_all_bus_volumes_linear(playback, make_volumes(1.0f, 1.0f));
	audio_server->set_bus_mute(1, true);
	CHECK(is_silent(mixer.mix(2)));
	CHECK(added.is_level(0.5f, 0.25f, 0.0f));
}

TEST_CASE("[Audio][AudioTap] No, a paused, a stopped or an ended playback gives zeros (REQ-14)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	AddedTap added;

	SUBCASE("No source and no playback") {
		play(make_playback(0.5f, 0.25f), "Music");
		mixer.mix(2);
		CHECK(added.tap.written.get() == 2 * STEP);
		CHECK(added.is_silent());

		audio_server->set_tap_playbacks(&added.tap, Vector<Ref<AudioStreamPlayback>>());
		mixer.mix(2);
		CHECK(added.is_silent());

		audio_server->set_tap_playbacks(&added.tap, make_list(Ref<LevelPlayback>()));
		mixer.mix(2);
		CHECK(added.is_silent());
	}

	SUBCASE("Paused, then resumed") {
		const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
		audio_server->set_tap_playbacks(&added.tap, make_list(playback));
		play(playback, "Music");
		mixer.mix(2);
		CHECK(added.is_level(0.5f, 0.25f, 0.0f));

		audio_server->set_playback_paused(playback, true);
		mixer.mix(2); // The first step fades out.
		CHECK(added.is_silent());

		audio_server->set_playback_paused(playback, false);
		mixer.mix(2);
		CHECK(added.is_level(0.5f, 0.25f, 0.0f));
	}

	SUBCASE("Stopped") {
		const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
		audio_server->set_tap_playbacks(&added.tap, make_list(playback));
		play(playback, "Music");
		mixer.mix(2);
		audio_server->stop_playback_stream(playback);
		mixer.mix(2);
		CHECK(added.is_silent());
	}

	SUBCASE("Ended and deleted") {
		Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
		playback->length = STEP + 100;
		audio_server->set_tap_playbacks(&added.tap, make_list(playback));
		play(playback, "Music");
		mixer.mix(1);
		CHECK_FALSE(added.is_silent());
		mixer.mix(2);
		CHECK(added.is_silent());

		playback.unref();
		audio_server->update(); // Frees the ended playback.
		mixer.mix(1);
		CHECK(added.is_silent());
		CHECK(added.tap.written.get() == 4 * STEP);
	}

	SUBCASE("Played by the browser itself") {
		const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
		playback->sample = true;
		audio_server->set_tap_playbacks(&added.tap, make_list(playback));
		play(playback, "Music");
		mixer.mix(2);
		CHECK(added.is_silent());
	}
}

TEST_CASE("[Audio][AudioTap] A buffer has one source, the last one set") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<LevelPlayback> playback = make_playback(0.5f, 0.25f);
	play(playback, "Music");
	play(make_playback(0.125f, 0.0625f), "Effects");

	AddedTap added;
	audio_server->set_tap_playbacks(&added.tap, make_list(playback));
	audio_server->set_tap_bus(&added.tap, "Effects");
	mixer.mix(2);
	CHECK(added.is_level(0.125f, 0.0625f));

	audio_server->set_tap_playbacks(&added.tap, make_list(playback));
	mixer.mix(2);
	CHECK(added.is_level(0.5f, 0.25f, 0.0f));
}

TEST_CASE("[Audio][AudioTap] With surround sound only the front left and right are copied") {
	Mixer mixer(AudioDriver::SPEAKER_SURROUND_71);
	AudioServer *audio_server = AudioServer::get_singleton();
	AddedTap added;
	audio_server->set_tap_bus(&added.tap, "Master");
	audio_server->start_playback_stream(make_playback(0.5f, 0.25f), "Master", make_volumes(1.0f, 0.5f));

	mixer.mix(1);
	const Vector<int32_t> output = mixer.mix(1);
	CHECK(audio_server->get_bus_channels(0) == 4);
	CHECK(output[2] != 0);
	CHECK(output[2] < output[0]);
	CHECK(added.is_level(0.5f, 0.25f));
}

TEST_CASE("[Audio][AudioTap] After remove_tap() a buffer is never written again") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	play(make_playback(0.5f, 0.25f), "Music");

	AudioTap removed;
	removed.resize(STEP);
	audio_server->add_tap(&removed);
	audio_server->set_tap_bus(&removed, "Music");
	AddedTap kept;
	audio_server->set_tap_bus(&kept.tap, "Music");
	mixer.mix(2);
	CHECK(removed.written.get() == 2 * STEP);

	audio_server->remove_tap(&removed);
	for (AudioFrame &frame : removed.samples) {
		frame = AudioFrame(7, 7);
	}
	mixer.mix(2);
	CHECK(removed.written.get() == 2 * STEP);
	bool same = true;
	for (const AudioFrame &frame : removed.samples) {
		same = same && frame.left == 7.0f && frame.right == 7.0f;
	}
	CHECK(same);
	CHECK(kept.tap.written.get() == 4 * STEP);
	CHECK(kept.is_level(0.5f, 0.25f));
}

TEST_CASE("[Audio][AudioTap] A wrong buffer is refused") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioTap unknown;
	AudioTap small;
	small.resize(STEP / 2);
	AudioTap uneven;
	uneven.samples.resize(STEP + 1);
	AddedTap added;

	ERR_PRINT_OFF;
	audio_server->add_tap(nullptr);
	audio_server->add_tap(&unknown);
	audio_server->add_tap(&small);
	audio_server->add_tap(&uneven);
	audio_server->add_tap(&added.tap);
	audio_server->set_tap_bus(&unknown, "Master");
	audio_server->set_tap_playbacks(&unknown, Vector<Ref<AudioStreamPlayback>>());
	audio_server->remove_tap(&unknown);
	ERR_PRINT_ON;

	mixer.mix(1);
	CHECK(small.written.get() == 0);
	CHECK(uneven.written.get() == 0);
	CHECK(added.tap.written.get() == STEP); // Added once, so written once.
}

TEST_CASE("[Audio][AudioTap] The functions are not open to scripts") {
	CHECK_FALSE(ClassDB::has_method("AudioServer", "add_tap"));
	CHECK_FALSE(ClassDB::has_method("AudioServer", "remove_tap"));
	CHECK_FALSE(ClassDB::has_method("AudioServer", "set_tap_bus"));
	CHECK_FALSE(ClassDB::has_method("AudioServer", "set_tap_playbacks"));
}

// Prints the numbers for `Expected | Measured`. No limit here: the time depends on the machine.
TEST_CASE("[Audio][AudioTap] Time of the mixer for one minute of sound (REQ-23)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const int steps = int(audio_server->get_mix_rate()) * 60 / STEP;
	play(make_playback(0.5f, 0.25f), "Music");
	mixer.mix(8);

	uint64_t begin = OS::get_singleton()->get_ticks_usec();
	mixer.mix(steps);
	const uint64_t without_tap = OS::get_singleton()->get_ticks_usec() - begin;

	AddedTap added;
	audio_server->set_tap_bus(&added.tap, "Music");
	begin = OS::get_singleton()->get_ticks_usec();
	mixer.mix(steps);
	const uint64_t with_tap = OS::get_singleton()->get_ticks_usec() - begin;

	MESSAGE("Mixer, one minute of sound: ", without_tap, " usec without a buffer, ", with_tap, " usec with one.");
	CHECK(added.tap.written.get() == uint64_t(steps) * STEP);
}

} // namespace TestAudioSpectrumTexture
