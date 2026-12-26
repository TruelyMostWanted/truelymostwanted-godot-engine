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

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_spectrum_texture.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_polyphonic.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/packed_scene.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/audio_tap.h"
#include "servers/audio/effects/audio_effect_amplify.h"
#include "servers/rendering/rendering_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

// Draws a frame with a chosen length, so that a test does not depend on the speed of the machine.
class TestAudioSpectrumTextureAccessor {
public:
	static void draw_frame(const Ref<AudioSpectrumTexture> &p_texture, double p_delta = 0.0) {
		AudioSpectrumTexture::_update_pictures({ p_texture.ptr() }, p_delta);
	}

	static uint64_t get_written(const Ref<AudioSpectrumTexture> &p_texture) {
		return p_texture->tap.written.get();
	}

	static uint32_t get_buffer_size(const Ref<AudioSpectrumTexture> &p_texture) {
		return p_texture->tap.samples.size();
	}

	// The samples before this number, the way a drawn frame reads them.
	static LocalVector<AudioFrame> read_latest(const Ref<AudioSpectrumTexture> &p_texture, uint64_t p_written, uint32_t p_frames) {
		p_texture->_read_latest(p_written, p_frames);
		return LocalVector<AudioFrame>(p_texture->latest);
	}
};

namespace TestAudioSpectrumTexture {

// One step of the mixer, see `AudioServer::init()`.
constexpr int STEP = 512;

// Plays a constant level, a ramp from 0 to the level every 256 samples, or a pure tone. Levels and ramps are exact floats.
class LevelPlayback : public AudioStreamPlayback {
	GDCLASS(LevelPlayback, AudioStreamPlayback);

public:
	AudioFrame level;
	bool ramp = false;
	double frequency = 0.0; // Above 0: a pure tone, the level is its amplitude.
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
			if (frequency > 0.0) {
				p_buffer[i] *= float(Math::sin(Math::fmod(frequency * (position + i) / AudioServer::get_singleton()->get_mix_rate(), 1.0) * Math::TAU));
			}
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

// Everything that `play()` has started, the mixer of the test stops it at its end.
LocalVector<ObjectID> started_playbacks;

void play(const Ref<LevelPlayback> &p_playback, const StringName &p_bus, float p_volume = 1.0f) {
	started_playbacks.push_back(p_playback->get_instance_id());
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
// All subcases of a test share one AudioServer, so at the end nothing may play on.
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
		for (const ObjectID &id : started_playbacks) {
			const Ref<LevelPlayback> playback = ObjectDB::get_ref<LevelPlayback>(id);
			if (playback.is_valid()) {
				AudioServer::get_singleton()->stop_playback_stream(playback);
			}
		}
		started_playbacks.reset();
		mix(2); // The first step fades out.
		AudioServer::get_singleton()->update();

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

TEST_CASE("[Audio][AudioTap] The sound of one subcase does not play on in the next one") {
	{
		Mixer mixer;
		play(make_playback(0.5f, 0.25f), "Music");
		CHECK_FALSE(is_silent(mixer.mix(2)));
	}
	Mixer mixer;
	AddedTap added;
	AudioServer::get_singleton()->set_tap_bus(&added.tap, "Music");
	CHECK(is_silent(mixer.mix(2)));
	CHECK(added.is_silent());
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
	CHECK_FALSE(ClassDB::has_method("AudioServer", "is_source_sampled"));
}

// Counts how often the lock is taken. The sound still comes from the dummy driver.
class LockDriver : public AudioDriver {
	AudioDriver *dummy = AudioDriver::get_singleton();
	int locks = 0;
	int depth = 0;

public:
	bool called_locked = false;

	virtual const char *get_name() const override { return "Lock"; }
	virtual Error init() override { return OK; }
	virtual void start() override {}
	virtual int get_mix_rate() const override { return dummy->get_mix_rate(); }
	virtual SpeakerMode get_speaker_mode() const override { return dummy->get_speaker_mode(); }
	virtual void lock() override {
		dummy->lock();
		locks++;
		depth++;
	}
	virtual void unlock() override {
		depth--;
		dummy->unlock();
	}
	virtual void finish() override {}
	virtual void start_sample_playback(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) override { called_locked = called_locked || depth > 0; }
	virtual void stop_sample_playback(const Ref<AudioSamplePlayback> &p_playback) override { called_locked = called_locked || depth > 0; }

	bool take_locked() {
		const bool locked = locks > 0;
		locks = 0;
		return locked;
	}

	LockDriver() { set_singleton(); }
	~LockDriver() { dummy->set_singleton(); }
};

TEST_CASE("[Audio][AudioTap] The samples are read and changed under the lock, without a sample nothing is locked (REQ-17)") {
	Mixer mixer;
	LockDriver driver;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<LevelPlayback> playback = make_playback(0.5f, 0.5f);
	playback->sample = true;
	LocalVector<ObjectID> playbacks;
	playbacks.push_back(playback->get_instance_id());
	Ref<AudioSamplePlayback> sample;
	sample.instantiate();
	sample->stream_playback = playback;
	sample->bus = "Music";

	CHECK_FALSE(audio_server->is_source_sampled("Music"));
	CHECK_FALSE(audio_server->is_source_sampled(playbacks));
	CHECK_FALSE(driver.take_locked());

	audio_server->start_sample_playback(sample);
	CHECK(driver.take_locked());
	CHECK(audio_server->is_sample_playback_active(sample));
	CHECK(driver.take_locked());
	CHECK(audio_server->is_source_sampled("Music"));
	CHECK(driver.take_locked());
	CHECK(audio_server->is_source_sampled(playbacks));
	CHECK(driver.take_locked());

	audio_server->stop_sample_playback(sample);
	CHECK(driver.take_locked());
	CHECK_FALSE(audio_server->is_sample_playback_active(sample));
	CHECK_FALSE(audio_server->is_source_sampled("Music"));
	CHECK_FALSE(audio_server->is_source_sampled(playbacks));
	CHECK_FALSE(driver.take_locked());
	CHECK_FALSE(driver.called_locked);
}

// The shortest of some runs, so that other programs count less.
uint64_t get_mix_time(Mixer &p_mixer, int p_steps) {
	uint64_t shortest = UINT64_MAX;
	for (int i = 0; i < 5; i++) {
		const uint64_t begin = OS::get_singleton()->get_ticks_usec();
		p_mixer.mix(p_steps);
		shortest = MIN(shortest, OS::get_singleton()->get_ticks_usec() - begin);
	}
	return shortest;
}

// Prints the numbers for `Expected | Measured`. The limit compares two times of the same machine, 1.09 times was measured.
TEST_CASE("[Audio][AudioTap] Time of the mixer for one minute of sound (REQ-23)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const int steps = int(audio_server->get_mix_rate()) * 60 / STEP;
	play(make_playback(0.5f, 0.25f), "Music");
	mixer.mix(8);
	const uint64_t without_tap = get_mix_time(mixer, steps);

	AddedTap added;
	audio_server->set_tap_bus(&added.tap, "Music");
	const uint64_t with_tap = get_mix_time(mixer, steps);

	MESSAGE("Mixer, one minute of sound: ", without_tap, " usec without a buffer, ", with_tap, " usec with one.");
	CHECK(with_tap <= 2 * without_tap);
	CHECK(added.tap.written.get() == uint64_t(5 * steps) * STEP);
}

// The names of the settings in the inspector, in their order.
Vector<String> get_listed_settings(const Ref<AudioSpectrumTexture> &p_texture) {
	List<PropertyInfo> properties;
	p_texture->get_property_list(&properties);
	Vector<String> names;
	bool own = false;
	for (const PropertyInfo &property : properties) {
		if (property.usage & PROPERTY_USAGE_CATEGORY) {
			own = property.name == "AudioSpectrumTexture";
		} else if (own && (property.usage & PROPERTY_USAGE_EDITOR) && property.name != "script") { // Every object has a script.
			names.push_back(property.name);
		}
	}
	return names;
}

String get_bus_options(const Ref<AudioSpectrumTexture> &p_texture) {
	List<PropertyInfo> properties;
	p_texture->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == "bus") {
			return property.hint_string;
		}
	}
	return String();
}

bool is_picture(const Ref<AudioSpectrumTexture> &p_texture, int p_width, const Color &p_color) {
	const Ref<Image> image = p_texture->get_image();
	if (image.is_null() || image->get_width() != p_width || image->get_height() != 1 || image->get_format() != Image::FORMAT_RGBAH) {
		return false;
	}
	for (int x = 0; x < p_width; x++) {
		if (image->get_pixel(x, 0) != p_color) {
			return false;
		}
	}
	return true;
}

const Color SPECTRUM_SILENCE = Color(0, 0, 0, 1);
const Color WAVEFORM_SILENCE = Color(0.5, 0.5, 0.5, 1);

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Defaults of the class page") {
	CHECK(ClassDB::can_instantiate("AudioSpectrumTexture"));
	CHECK(ClassDB::is_parent_class("AudioSpectrumTexture", "Texture2D"));
	CHECK(ClassDB::get_integer_constant("AudioSpectrumTexture", "MODE_SPECTRUM") == 0);
	CHECK(ClassDB::get_integer_constant("AudioSpectrumTexture", "MODE_WAVEFORM") == 1);

	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	CHECK(texture->get_bus() == StringName("Master"));
	CHECK(texture->get_player_path() == NodePath());
	CHECK(texture->get_player() == nullptr);
	CHECK_FALSE(texture->is_local_to_scene());
	CHECK(texture->get_mode() == AudioSpectrumTexture::MODE_SPECTRUM);
	CHECK(texture->get_width() == 64);
	CHECK(texture->get_height() == 1);
	CHECK(texture->get_fft_size() == AudioEffectSpectrumAnalyzer::FFT_SIZE_1024);
	CHECK(texture->get_min_frequency() == 20.0f);
	CHECK(texture->get_max_frequency() == 16000.0f);
	CHECK(texture->get_min_db() == -60.0f);
	CHECK(texture->get_max_db() == -6.0f);
	CHECK(texture->get_rise_time() == 0.05f);
	CHECK(texture->get_fall_time() == 0.3f);
	CHECK(texture->get_waveform_length() == 0.02f);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A new setting is kept and emits changed once (REQ-5)") {
	struct Setting {
		const char *name;
		Variant value;
	};
	const Setting settings[] = {
		{ "bus", StringName("Music") },
		{ "player_path", NodePath("Radio") },
		{ "mode", AudioSpectrumTexture::MODE_WAVEFORM },
		{ "width", 32 },
		{ "fft_size", AudioEffectSpectrumAnalyzer::FFT_SIZE_4096 },
		{ "min_frequency", 40.0 },
		{ "max_frequency", 120.0 },
		{ "min_db", -80.0 },
		{ "max_db", -20.0 },
		{ "rise_time", 0.0 },
		{ "fall_time", 0.75 },
		{ "waveform_length", 0.125 },
	};

	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	SIGNAL_WATCH(texture.ptr(), "changed");
	for (const Setting &setting : settings) {
		CAPTURE(setting.name);
		texture->set(setting.name, setting.value);
		CHECK(texture->get(setting.name) == setting.value);
		SIGNAL_CHECK("changed", { {} });

		// The same value again is no change.
		texture->set(setting.name, setting.value);
		SIGNAL_CHECK_FALSE("changed");
	}
	SIGNAL_UNWATCH(texture.ptr(), "changed");
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The limits themselves are allowed (REQ-5)") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	ErrorDetector detector;

	texture->set_width(1);
	CHECK(texture->get_width() == 1);
	texture->set_width(4096);
	CHECK(texture->get_width() == 4096);
	texture->set_fft_size(AudioEffectSpectrumAnalyzer::FFT_SIZE_256);
	CHECK(texture->get_fft_size() == AudioEffectSpectrumAnalyzer::FFT_SIZE_256);
	texture->set_min_frequency(1.0f);
	CHECK(texture->get_min_frequency() == 1.0f);
	texture->set_max_frequency(1.0f);
	CHECK(texture->get_max_frequency() == 1.0f);
	texture->set_fall_time(0.0f);
	CHECK(texture->get_fall_time() == 0.0f);
	texture->set("waveform_length", 0.001);
	CHECK(texture->get_waveform_length() == 0.001f);
	texture->set("waveform_length", 0.2);
	CHECK(texture->get_waveform_length() == 0.2f);
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Swapped values are kept without an error (REQ-5, REQ-16)") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	ErrorDetector detector;

	texture->set_min_frequency(1000.0f);
	texture->set_max_frequency(100.0f);
	texture->set_min_db(-10.0f);
	texture->set_max_db(-50.0f);
	CHECK_FALSE(detector.has_error);
	CHECK(texture->get_min_frequency() == 1000.0f);
	CHECK(texture->get_max_frequency() == 100.0f);
	CHECK(texture->get_min_db() == -10.0f);
	CHECK(texture->get_max_db() == -50.0f);

	// Equal ends are allowed too.
	texture->set_max_db(-10.0f);
	CHECK_FALSE(detector.has_error);
	CHECK(texture->get_max_db() == -10.0f);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A wrong number is an error and the old value stays (REQ-16)") {
	struct WrongValue {
		const char *name;
		Variant value;
	};
	const WrongValue wrong_values[] = {
		{ "mode", -1 },
		{ "mode", 2 },
		{ "width", 0 },
		{ "width", -5 },
		{ "width", 4097 },
		{ "fft_size", -1 },
		{ "fft_size", AudioEffectSpectrumAnalyzer::FFT_SIZE_MAX },
		{ "min_frequency", 0.5 },
		{ "min_frequency", Math::NaN },
		{ "max_frequency", 0.0 },
		{ "max_frequency", Math::NaN },
		{ "min_db", Math::NaN },
		{ "max_db", Math::NaN },
		{ "rise_time", -0.1 },
		{ "rise_time", Math::NaN },
		{ "fall_time", -0.1 },
		{ "fall_time", Math::NaN },
		{ "waveform_length", 0.0 },
		{ "waveform_length", 0.25 },
		{ "waveform_length", Math::NaN },
	};

	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	SIGNAL_WATCH(texture.ptr(), "changed");
	for (const WrongValue &wrong : wrong_values) {
		CAPTURE(wrong.name);
		CAPTURE(wrong.value);
		const Variant before = texture->get(wrong.name);
		ErrorDetector detector;
		ERR_PRINT_OFF;
		texture->set(wrong.name, wrong.value);
		ERR_PRINT_ON;
		CHECK(detector.has_error);
		CHECK(texture->get(wrong.name) == before);
		SIGNAL_CHECK_FALSE("changed");
	}
	SIGNAL_UNWATCH(texture.ptr(), "changed");
	CHECK(is_picture(texture, 64, SPECTRUM_SILENCE));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The inspector lists the settings of the chosen mode") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	const Vector<String> spectrum = { "mode", "bus", "player_path", "width", "fft_size", "min_frequency", "max_frequency", "min_db", "max_db", "rise_time", "fall_time" };
	const Vector<String> waveform = { "mode", "bus", "player_path", "width", "waveform_length" };
	CHECK(get_listed_settings(texture) == spectrum);

	SIGNAL_WATCH(texture.ptr(), "property_list_changed");
	texture->set_mode(AudioSpectrumTexture::MODE_WAVEFORM);
	SIGNAL_CHECK("property_list_changed", { {} });
	SIGNAL_UNWATCH(texture.ptr(), "property_list_changed");
	CHECK(get_listed_settings(texture) == waveform);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The inspector lists the buses of the project") {
	Mixer mixer;
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	CHECK(get_bus_options(texture) == "Master,Music,Effects");
	AudioServer::get_singleton()->set_bus_name(2, "Voice");
	CHECK(get_bus_options(texture) == "Master,Music,Voice");

	// A name without a bus is kept, it is not replaced by Master.
	texture->set_bus("Musik");
	CHECK(texture->get_bus() == StringName("Musik"));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Before the first frame the picture is silence") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	CHECK(is_picture(texture, 64, SPECTRUM_SILENCE));
	texture->set_width(3);
	CHECK(is_picture(texture, 3, SPECTRUM_SILENCE));
	texture->set_mode(AudioSpectrumTexture::MODE_WAVEFORM);
	CHECK(is_picture(texture, 3, WAVEFORM_SILENCE));

	// Shaders keep the RID, so it stays the same.
	const RID rid = texture->get_rid();
	CHECK(rid.is_valid());
	texture->set_width(256);
	texture->set_mode(AudioSpectrumTexture::MODE_SPECTRUM);
	CHECK(texture->get_rid() == rid);
	CHECK(is_picture(texture, 256, SPECTRUM_SILENCE));

	// `get_image()` is a copy.
	texture->get_image()->fill(Color(1, 1, 1, 1));
	CHECK(is_picture(texture, 256, SPECTRUM_SILENCE));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Only the settings are saved, and loading brings them back (REQ-21)") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	texture->set_bus("Music");
	texture->set_width(32);
	const String path = TestUtils::get_temp_path("audio_spectrum_texture.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);

	// Only what differs from the default is in the file.
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("type=\"AudioSpectrumTexture\""));
	const String settings = text.get_slice("[resource]", 1).strip_edges();
	CHECK(settings == "bus = &\"Music\"\nwidth = 32");

	// The settings of both modes are saved, also those that the inspector hides.
	texture->set_mode(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_fft_size(AudioEffectSpectrumAnalyzer::FFT_SIZE_2048);
	texture->set_min_frequency(12000.0f);
	texture->set_max_frequency(40.0f);
	texture->set_min_db(-80.0f);
	texture->set_max_db(-20.0f);
	texture->set_rise_time(0.25f);
	texture->set_fall_time(0.75f);
	texture->set_waveform_length(0.125f);
	REQUIRE(ResourceSaver::save(texture, path) == OK);

	Ref<AudioSpectrumTexture> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_bus() == StringName("Music"));
	CHECK(loaded->get_mode() == AudioSpectrumTexture::MODE_WAVEFORM);
	CHECK(loaded->get_width() == 32);
	CHECK(loaded->get_fft_size() == AudioEffectSpectrumAnalyzer::FFT_SIZE_2048);
	CHECK(loaded->get_min_frequency() == 12000.0f);
	CHECK(loaded->get_max_frequency() == 40.0f);
	CHECK(loaded->get_min_db() == -80.0f);
	CHECK(loaded->get_max_db() == -20.0f);
	CHECK(loaded->get_rise_time() == 0.25f);
	CHECK(loaded->get_fall_time() == 0.75f);
	CHECK(loaded->get_waveform_length() == 0.125f);
	CHECK(is_picture(loaded, 32, WAVEFORM_SILENCE));
}

using Frame = TestAudioSpectrumTextureAccessor;

enum Channel {
	BOTH,
	LEFT,
	RIGHT,
};

Vector<float> get_row(const Ref<AudioSpectrumTexture> &p_texture, Channel p_channel = BOTH) {
	const Ref<Image> image = p_texture->get_image();
	Vector<float> row;
	for (int x = 0; x < image->get_width(); x++) {
		row.push_back(image->get_pixel(x, 0)[int(p_channel)]);
	}
	return row;
}

int get_brightest(const Vector<float> &p_row) {
	int brightest = 0;
	for (int i = 1; i < p_row.size(); i++) {
		if (p_row[i] > p_row[brightest]) {
			brightest = i;
		}
	}
	return brightest;
}

bool is_row(const Vector<float> &p_row, float p_value, float p_tolerance = 0.002f) {
	for (float value : p_row) {
		if (Math::abs(value - p_value) > p_tolerance) {
			return false;
		}
	}
	return true;
}

// The frequency of a step of the analyzer with 1024 steps. Such a tone falls into this step completely.
double get_step_frequency(int p_step) {
	return p_step * double(AudioServer::get_singleton()->get_mix_rate()) / 2048.0;
}

// The pixel of a frequency, computed from the class page: equal steps in pitch have equal width.
int get_expected_pixel(double p_frequency, int p_width, double p_min_frequency, double p_max_frequency) {
	return int(p_width * Math::log(p_frequency / p_min_frequency) / Math::log(p_max_frequency / p_min_frequency));
}

Ref<LevelPlayback> play_tone(double p_frequency, float p_left, float p_right, const StringName &p_bus = "Music") {
	const Ref<LevelPlayback> playback = make_playback(p_left, p_right);
	playback->frequency = p_frequency;
	play(playback, p_bus);
	return playback;
}

// Follows the sound at once and hears the bus "Music" from now on.
Ref<AudioSpectrumTexture> make_texture(AudioSpectrumTexture::DataMode p_mode = AudioSpectrumTexture::MODE_SPECTRUM) {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	texture->set_mode(p_mode);
	texture->set_bus("Music");
	texture->set_rise_time(0.0f);
	texture->set_fall_time(0.0f);
	Frame::draw_frame(texture);
	return texture;
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The picture follows everything on its bus (REQ-1)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> music = make_texture();
	const Ref<AudioSpectrumTexture> master = make_texture();
	master->set_bus("Master");
	Frame::draw_frame(master);

	const double low = get_step_frequency(20);
	const double middle = get_step_frequency(100);
	const double high = get_step_frequency(400);
	play_tone(low, 0.25f, 0.25f);
	play_tone(middle, 0.25f, 0.25f);
	play_tone(high, 0.25f, 0.25f, "Effects");
	mixer.mix(8);
	Frame::draw_frame(music);
	Frame::draw_frame(master);

	// A tone with a quarter of the amplitude has -18 dB: (60 - 18.06) / 54 = 0.777.
	const Vector<float> music_row = get_row(music);
	const Vector<float> master_row = get_row(master);
	const int low_pixel = get_expected_pixel(low, 64, 20, 16000);
	const int middle_pixel = get_expected_pixel(middle, 64, 20, 16000);
	const int high_pixel = get_expected_pixel(high, 64, 20, 16000);
	CHECK(music_row[low_pixel] == doctest::Approx(0.777).epsilon(0.01));
	CHECK(music_row[middle_pixel] == doctest::Approx(0.777).epsilon(0.01));
	CHECK(music_row[high_pixel] == 0.0f);
	CHECK(master_row[low_pixel] == doctest::Approx(0.777).epsilon(0.01));
	CHECK(master_row[middle_pixel] == doctest::Approx(0.777).epsilon(0.01));
	CHECK(master_row[high_pixel] == doctest::Approx(0.777).epsilon(0.01));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Another bus is shown at once, without samples of the one before (REQ-1)") {
	Mixer mixer;
	play(make_playback(0.5f, 0.5f), "Music");
	play(make_playback(0.25f, 0.25f), "Effects");
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.75f));

	texture->set_bus("Effects");
	Frame::draw_frame(texture);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.625f));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Low sounds are left, and equal steps in pitch are equal steps in width (REQ-3)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	Vector<int> pixels;
	for (int step : { 25, 50, 100, 200, 400 }) {
		CAPTURE(step);
		const Ref<LevelPlayback> tone = play_tone(get_step_frequency(step), 0.5f, 0.5f);
		mixer.mix(8);
		Frame::draw_frame(texture);
		pixels.push_back(get_brightest(get_row(texture)));
		CHECK(pixels[pixels.size() - 1] == get_expected_pixel(get_step_frequency(step), 64, 20, 16000));
		AudioServer::get_singleton()->stop_playback_stream(tone);
		mixer.mix(2);
	}
	// An octave is 64 * log(2) / log(800) = 6.6 pixels.
	for (int i = 1; i < pixels.size(); i++) {
		CHECK(pixels[i] - pixels[i - 1] >= 6);
		CHECK(pixels[i] - pixels[i - 1] <= 7);
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The waveform shows the wave itself, the newest sample on the right (REQ-4)") {
	Mixer mixer;
	const float mix_rate = AudioServer::get_singleton()->get_mix_rate();
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));

	// 256 samples: one ramp, wherever it starts.
	play(make_playback(1.0f, 1.0f, true), "Music");
	mixer.mix(4);
	texture->set_waveform_length(256.0f / mix_rate);
	texture->set_width(256);
	Frame::draw_frame(texture);
	const Vector<float> row = get_row(texture);
	// The mixer holds back the last samples of a playback.
	const int newest = (4 * STEP - AuSC::LOOKAHEAD_BUFFER_SIZE - 1) % 256;
	bool same = true;
	for (int x = 0; x < 256; x++) {
		const float sample = ((newest + 1 + x) % 256) / 256.0f;
		same = same && Math::abs(row[x] - (0.5f + 0.5f * sample)) < 0.002f;
	}
	CHECK(same);

	// One pixel is the newest sample.
	texture->set_width(1);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.5f + 0.5f * newest / 256.0f));

	// More pixels than samples: the points between are blended.
	texture->set_width(511);
	Frame::draw_frame(texture);
	const Vector<float> fine_row = get_row(texture);
	bool blended = true;
	for (int x = 1; x < 510; x += 2) {
		blended = blended && Math::abs(fine_row[x] - 0.5f * (fine_row[x - 1] + fine_row[x + 1])) < 0.002f;
		blended = blended && Math::abs(fine_row[x - 1] - row[(x - 1) / 2]) < 0.002f;
	}
	CHECK(blended);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A wave that is too loud stays between 0 and 1 (REQ-4, REQ-6)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	play(make_playback(3.0f, -3.0f), "Music");
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture, LEFT), 1.0f, 0.0f));
	CHECK(is_row(get_row(texture, RIGHT), 0.0f, 0.0f));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] I choose the bands and their frequencies (REQ-5)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	const double frequency = get_step_frequency(46); // 990 Hz with 44100 Hz.
	play_tone(frequency, 0.5f, 0.5f);
	mixer.mix(8);

	SUBCASE("One band") {
		texture->set_width(1);
		texture->set_min_frequency(frequency * 0.9);
		texture->set_max_frequency(frequency * 1.1);
		Frame::draw_frame(texture);
		CHECK(get_row(texture)[0] > 0.85f);

		texture->set_min_frequency(frequency * 2.0);
		texture->set_max_frequency(frequency * 4.0);
		Frame::draw_frame(texture);
		CHECK(get_row(texture)[0] == 0.0f);
	}

	SUBCASE("Swapped ends are the same picture") {
		texture->set_width(16);
		texture->set_min_frequency(100.0f);
		texture->set_max_frequency(4000.0f);
		texture->set_min_db(-70.0f);
		texture->set_max_db(-10.0f);
		Frame::draw_frame(texture);
		const Vector<float> row = get_row(texture);
		CHECK(get_brightest(row) == get_expected_pixel(frequency, 16, 100, 4000));

		texture->set_min_frequency(4000.0f);
		texture->set_max_frequency(100.0f);
		texture->set_min_db(-10.0f);
		texture->set_max_db(-70.0f);
		Frame::draw_frame(texture);
		CHECK(get_row(texture) == row);
	}

	SUBCASE("Bands above half the mix rate stay 0") {
		const double half_rate = AudioServer::get_singleton()->get_mix_rate() * 0.5;
		play_tone(half_rate * 0.95, 0.5f, 0.5f);
		mixer.mix(8);
		texture->set_max_frequency(half_rate * 4.0);
		texture->set_min_db(-200.0f); // The rest of every band below is louder.
		Frame::draw_frame(texture);
		const Vector<float> row = get_row(texture);
		const int last = get_expected_pixel(half_rate * 0.999, 64, 20, half_rate * 4.0);
		CHECK(row[last] > 0.9f);
		bool above_is_zero = true;
		for (int i = last + 1; i < row.size(); i++) {
			above_is_zero = above_is_zero && row[i] == 0.0f;
		}
		CHECK(last < 63);
		CHECK(above_is_zero);
	}

	SUBCASE("Every size of the analyzer finds the tone, also when it changes while sound plays") {
		texture->set_width(16);
		for (int size = 0; size < AudioEffectSpectrumAnalyzer::FFT_SIZE_MAX; size++) {
			CAPTURE(size);
			texture->set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize(size));
			Frame::draw_frame(texture);
			mixer.mix(20); // More than the 8192 samples of the largest size.
			Frame::draw_frame(texture);
			CHECK(get_brightest(get_row(texture)) == get_expected_pixel(frequency, 16, 20, 16000));
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A pure tone at full volume reaches the top, silence is exactly 0 (REQ-6)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	mixer.mix(8);
	Frame::draw_frame(texture);
	CHECK(is_picture(texture, 64, SPECTRUM_SILENCE));

	float lowest = 1.0f;
	float highest = 0.0f;
	// Steps of the analyzer, also between two of them.
	for (double step : { 5.0, 20.5, 46.0, 46.25, 46.5, 46.75, 250.5, 700.0 }) {
		CAPTURE(step);
		const Ref<LevelPlayback> tone = play_tone(step * get_step_frequency(1), 1.0f, 1.0f);
		mixer.mix(8);
		Frame::draw_frame(texture);
		const Vector<float> row = get_row(texture);
		const float level = row[get_brightest(row)];
		CHECK(level >= 0.97f);
		CHECK(level <= 1.0f);
		lowest = MIN(lowest, level);
		highest = MAX(highest, level);
		AudioServer::get_singleton()->stop_playback_stream(tone);
		mixer.mix(2);
	}
	MESSAGE("Pure tone at full volume, Expected | Measured: 0.97 to 1.0 | ", lowest, " to ", highest);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Equal loudness limits: 1 from there on, the rest 0 (REQ-6)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	play_tone(get_step_frequency(46), 0.5f, 0.5f); // -12 dB.
	mixer.mix(8);
	texture->set_min_db(-14.0f);
	texture->set_max_db(-14.0f);
	Frame::draw_frame(texture);
	const Vector<float> row = get_row(texture);
	CHECK(row[get_expected_pixel(get_step_frequency(46), 64, 20, 16000)] == 1.0f);
	CHECK(row[0] == 0.0f);
	CHECK(row[63] == 0.0f);

	texture->set_min_db(-10.0f);
	texture->set_max_db(-10.0f);
	Frame::draw_frame(texture);
	CHECK(is_picture(texture, 64, SPECTRUM_SILENCE));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Bars rise and fall with the same speed at 30 and at 144 frames per second (REQ-7)") {
	Mixer mixer;
	const int pixel = get_expected_pixel(get_step_frequency(46), 64, 20, 16000);
	for (int frames_per_second : { 30, 144 }) {
		CAPTURE(frames_per_second);
		const Ref<AudioSpectrumTexture> texture = make_texture();
		texture->set_max_db(-20.0f); // The tone is louder, so the band goes to 1.
		texture->set_rise_time(1.0f);
		texture->set_fall_time(2.0f);
		const Ref<LevelPlayback> tone = play_tone(get_step_frequency(46), 0.5f, 0.5f);
		mixer.mix(8);

		// Half a second of a rise of one second.
		for (int i = 0; i < frames_per_second / 2; i++) {
			mixer.mix(1);
			Frame::draw_frame(texture, 1.0 / frames_per_second);
		}
		CHECK(get_row(texture)[pixel] == doctest::Approx(0.5).epsilon(0.002));
		for (int i = 0; i < frames_per_second; i++) {
			mixer.mix(1);
			Frame::draw_frame(texture, 1.0 / frames_per_second);
		}
		CHECK(get_row(texture)[pixel] == 1.0f);

		// Half a second of a fall of two seconds.
		AudioServer::get_singleton()->stop_playback_stream(tone);
		mixer.mix(8);
		for (int i = 0; i < frames_per_second / 2; i++) {
			mixer.mix(1);
			Frame::draw_frame(texture, 1.0 / frames_per_second);
		}
		CHECK(get_row(texture)[pixel] == doctest::Approx(0.75).epsilon(0.002));

		texture->set_fall_time(0.0f);
		Frame::draw_frame(texture, 1.0 / frames_per_second);
		CHECK(is_picture(texture, 64, SPECTRUM_SILENCE));
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Every drawn frame has a new picture while sound plays (REQ-8)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	play_tone(441.7, 0.5f, 0.5f);
	mixer.mix(4);
	SIGNAL_WATCH(texture.ptr(), "changed");
	Vector<float> before = get_row(texture);
	for (int i = 0; i < 10; i++) {
		mixer.mix(1);
		RS::get_singleton()->emit_signal("frame_pre_draw");
		const Vector<float> row = get_row(texture);
		CHECK(row != before);
		before = row;
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(texture.ptr(), "changed");
}

int get_frame_connections() {
	List<Object::Connection> connections;
	RS::get_singleton()->get_signal_connection_list("frame_pre_draw", &connections);
	return connections.size();
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Without a texture nothing runs per frame (REQ-23)") {
	const int before = get_frame_connections();
	Ref<AudioSpectrumTexture> first;
	first.instantiate();
	Ref<AudioSpectrumTexture> second;
	second.instantiate();
	CHECK(get_frame_connections() == before + 1); // One for all textures.
	first.unref();
	CHECK(get_frame_connections() == before + 1);
	second.unref();
	CHECK(get_frame_connections() == before);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A frame that was held up shows the newest samples, not half overwritten ones (REQ-8)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	const Ref<LevelPlayback> old_sound = make_playback(0.25f, 0.25f);
	play(old_sound, "Music");
	mixer.mix(8);
	const uint64_t written = Frame::get_written(texture);

	// Nothing new: the samples that were asked for.
	LocalVector<AudioFrame> samples = Frame::read_latest(texture, written, STEP);
	CHECK(samples[0].left == doctest::Approx(0.25));
	CHECK(samples[STEP - 1].left == doctest::Approx(0.25));

	// The mixer has filled the whole buffer again before the samples are read.
	AudioServer::get_singleton()->stop_playback_stream(old_sound);
	mixer.mix(2);
	play_tone(441.7, 0.5f, 0.25f); // No whole number of waves fits into the buffer.
	mixer.mix(2 * int(Frame::get_buffer_size(texture)) / STEP);
	samples = Frame::read_latest(texture, written, STEP);
	const LocalVector<AudioFrame> newest = Frame::read_latest(texture, Frame::get_written(texture), STEP);
	bool same = samples.size() == newest.size();
	for (uint32_t i = 0; same && i < samples.size(); i++) {
		same = samples[i].left == newest[i].left && samples[i].right == newest[i].right;
	}
	CHECK(same);
}

#ifdef THREADS_ENABLED
// Makes, changes and deletes textures until the test has drawn its frames, as C# and loading in the background do.
struct TextureThread {
	SafeNumeric<uint32_t> made;
	SafeFlag stop;

	static void run(void *p_self) {
		TextureThread *self = static_cast<TextureThread *>(p_self);
		while (!self->stop.is_set()) {
			const uint32_t i = self->made.get();
			Ref<AudioSpectrumTexture> texture;
			texture.instantiate();
			texture->set_bus("Music");
			self->made.increment();
			texture->set_width(1 + i * 37 % 1024);
			texture->set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize(i % AudioEffectSpectrumAnalyzer::FFT_SIZE_MAX));
			texture->set_mode(i % 2 ? AudioSpectrumTexture::MODE_WAVEFORM : AudioSpectrumTexture::MODE_SPECTRUM);
			texture->set_width(1 + i * 53 % 1024);
			texture->set_mode(AudioSpectrumTexture::MODE_SPECTRUM);
		}
	}
};

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Another thread makes, changes and deletes textures while frames are drawn (REQ-8)") {
	Mixer mixer;
	const int connections_before = get_frame_connections();
	ErrorDetector detector;
	TextureThread textures;
	Thread thread;
	thread.start(TextureThread::run, &textures);
	while (textures.made.get() == 0) {
		OS::get_singleton()->delay_usec(100);
	}
	for (int i = 0; i < 1000; i++) {
		RS::get_singleton()->emit_signal("frame_pre_draw");
		if (i % 10 == 0) {
			OS::get_singleton()->delay_usec(100); // Leaves the lock to the other thread.
		}
	}
	textures.stop.set();
	thread.wait_to_finish();
	MESSAGE("Textures made by the other thread: ", textures.made.get());
	CHECK(textures.made.get() > 1);
	CHECK_FALSE(detector.has_error);
	CHECK(get_frame_connections() == connections_before);

	// The mixer writes into no deleted buffer, and a new texture works.
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	play(make_playback(0.5f, 0.5f), "Music");
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.75f));
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Narrow bands next to each other are not equal (REQ-9)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture();
	texture->set_fft_size(AudioEffectSpectrumAnalyzer::FFT_SIZE_256); // One step is 86 Hz with 44100 Hz.
	texture->set_min_frequency(100.0f);
	texture->set_max_frequency(2000.0f);
	texture->set_min_db(-140.0f); // Also the quiet bands far from the tone have a value.
	texture->set_max_db(0.0f);
	Frame::draw_frame(texture);
	play_tone(470.0, 0.5f, 0.5f);
	mixer.mix(8);
	Frame::draw_frame(texture);

	const Vector<float> row = get_row(texture);
	int equal = 0;
	for (int i = 1; i < row.size(); i++) {
		CHECK(row[i] > 0.0f);
		equal += row[i] == row[i - 1] ? 1 : 0;
	}
	CHECK(equal == 0);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Volume and mute of the bus do not change its picture (REQ-11)") {
	Mixer mixer;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	play(make_playback(0.5f, 0.5f), "Music");
	audio_server->set_bus_volume_db(1, -30.0f);
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.75f));
	audio_server->set_bus_mute(1, true);
	mixer.mix(4);
	Frame::draw_frame(texture);
	CHECK(is_row(get_row(texture), 0.75f));
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Red is both sides, green left, blue right, alpha 1 (REQ-12, REQ-13)") {
	Mixer mixer;
	SUBCASE("Spectrum: red is the louder side") {
		const Ref<AudioSpectrumTexture> texture = make_texture();
		const int low = get_expected_pixel(get_step_frequency(46), 64, 20, 16000);
		const int high = get_expected_pixel(get_step_frequency(300), 64, 20, 16000);
		play_tone(get_step_frequency(46), 0.5f, 0.0f);
		play_tone(get_step_frequency(300), 0.0f, 0.5f);
		mixer.mix(8);
		Frame::draw_frame(texture);
		CHECK(get_row(texture, LEFT)[low] > 0.85f);
		CHECK(get_row(texture, RIGHT)[low] == 0.0f);
		CHECK(get_row(texture, BOTH)[low] == get_row(texture, LEFT)[low]);
		CHECK(get_row(texture, LEFT)[high] == 0.0f);
		CHECK(get_row(texture, RIGHT)[high] > 0.85f);
		CHECK(get_row(texture, BOTH)[high] == get_row(texture, RIGHT)[high]);
		CHECK(texture->get_image()->get_pixel(low, 0).a == 1.0f);
	}

	SUBCASE("Waveform: red is the average") {
		const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
		play(make_playback(0.5f, -0.25f), "Music");
		mixer.mix(4);
		Frame::draw_frame(texture);
		CHECK(is_row(get_row(texture, LEFT), 0.75f));
		CHECK(is_row(get_row(texture, RIGHT), 0.375f));
		CHECK(is_row(get_row(texture, BOTH), 0.5625f));

		// As a script reads it.
		const Ref<Image> image = texture->call("get_image");
		REQUIRE(image.is_valid());
		CHECK(image->get_pixel(0, 0).is_equal_approx(texture->get_image()->get_pixel(0, 0)));
		CHECK(image->get_pixel(0, 0).a == 1.0f);
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Without new samples the picture goes to silence (REQ-14)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> spectrum = make_texture();
	const Ref<AudioSpectrumTexture> waveform = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	const int pixel = get_expected_pixel(get_step_frequency(46), 64, 20, 16000);
	const Ref<LevelPlayback> tone = play_tone(get_step_frequency(46), 0.5f, 0.5f);
	mixer.mix(8);
	Frame::draw_frame(spectrum, 0.01);
	Frame::draw_frame(waveform, 0.01);
	CHECK(get_row(spectrum)[pixel] > 0.85f);

	ErrorDetector detector;
	SUBCASE("The playback stops") {
		AudioServer::get_singleton()->stop_playback_stream(tone);
		mixer.mix(8);
		Frame::draw_frame(spectrum, 0.01);
		Frame::draw_frame(waveform, 0.01);
	}
	SUBCASE("The mixer itself sleeps") {
		// A frame between two steps of the mixer is no silence.
		Frame::draw_frame(spectrum, 0.01);
		Frame::draw_frame(waveform, 0.01);
		CHECK(get_row(spectrum)[pixel] > 0.85f);
		CHECK_FALSE(is_picture(waveform, 64, WAVEFORM_SILENCE));
		for (int i = 0; i < 10; i++) {
			Frame::draw_frame(spectrum, 0.05);
			Frame::draw_frame(waveform, 0.05);
		}
	}
	CHECK(is_picture(spectrum, 64, SPECTRUM_SILENCE));
	CHECK(is_picture(waveform, 64, WAVEFORM_SILENCE));
	CHECK_FALSE(detector.has_error);
}

// Collects the messages, and keeps them out of the console.
struct MessageLog {
	Vector<String> messages;
	ErrorHandlerList handler;

	MessageLog() {
		handler.errfunc = _add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~MessageLog() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}

	// The messages of the texture only: the driver of the tests warns about samples too.
	Vector<String> take() {
		Vector<String> own;
		for (const String &message : messages) {
			if (message.contains("AudioSpectrumTexture: ")) {
				own.push_back(message);
			}
		}
		messages.clear();
		return own;
	}

	static void _add(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<MessageLog *>(p_self)->messages.push_back(String(p_type == ERR_HANDLER_WARNING ? "W " : "E ") + String::utf8(p_error) + String::utf8(p_message));
	}
};

// An endless sound with a constant level.
Ref<AudioStreamWAV> make_stream(float p_left, float p_right) {
	Vector<uint8_t> data;
	data.resize(4096 * 4);
	int16_t *samples = reinterpret_cast<int16_t *>(data.ptrw());
	for (int i = 0; i < 4096; i++) {
		samples[i * 2] = int16_t(p_left * 32768.0f);
		samples[i * 2 + 1] = int16_t(p_right * 32768.0f);
	}
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_stereo(true);
	stream->set_mix_rate(int(AudioServer::get_singleton()->get_mix_rate()));
	stream->set_data(data);
	stream->set_loop_mode(AudioStreamWAV::LOOP_FORWARD);
	stream->set_loop_begin(0);
	stream->set_loop_end(4096);
	return stream;
}

template <typename T>
T *add_player(const Ref<AudioStream> &p_stream, const String &p_name = "Radio") {
	T *player = memnew(T);
	player->set_name(p_name);
	player->set_stream(p_stream);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

// The waveform of this player. The first frame makes its playbacks known to the mixer.
void show(const Ref<AudioSpectrumTexture> &p_texture, Mixer &p_mixer) {
	Frame::draw_frame(p_texture, 0.01);
	p_mixer.mix(4);
	Frame::draw_frame(p_texture, 0.01);
}

template <typename T>
void check_player(T *p_player) {
	Mixer mixer;
	play(make_playback(0.25f, 0.25f), "Master"); // Another sound at the same time.
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_player(p_player);
	CHECK(texture->get_player() == p_player);
	show(texture, mixer);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));

	p_player->set_volume_db(-40.0f); // Its volume does not count (REQ-11).
	p_player->play();
	SceneTree::get_singleton()->physics_process(0.01);
	show(texture, mixer);
	CHECK(is_row(get_row(texture, LEFT), 0.75f));
	CHECK(is_row(get_row(texture, RIGHT), 0.625f));

	p_player->stop();
	SceneTree::get_singleton()->physics_process(0.01);
	show(texture, mixer);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));
	memdelete(p_player);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The picture follows only the chosen player, also in 2D and 3D (REQ-2, REQ-11)") {
	SUBCASE("AudioStreamPlayer") {
		check_player(add_player<AudioStreamPlayer>(make_stream(0.5f, 0.25f)));
	}
	SUBCASE("AudioStreamPlayer2D, far away") {
		AudioStreamPlayer2D *player = add_player<AudioStreamPlayer2D>(make_stream(0.5f, 0.25f));
		player->set_area_mask(0);
		player->set_position(Vector2(100000, 0));
		check_player(player);
	}
#ifndef _3D_DISABLED
	SUBCASE("AudioStreamPlayer3D, far away") {
		AudioStreamPlayer3D *player = add_player<AudioStreamPlayer3D>(make_stream(0.5f, 0.25f));
		player->set_area_mask(0);
		player->set_position(Vector3(100000, 0, 0));
		check_player(player);
	}
#endif // _3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] All sounds of a player are shown together (REQ-2)") {
	Mixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.25f, 0.25f));
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_player(player);
	player->play();
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.625f));

	SUBCASE("Two at once") {
		player->set_max_polyphony(2);
		player->play();
		show(texture, mixer);
		CHECK(is_row(get_row(texture), 0.75f));
	}
	SUBCASE("The old and the new sound of a crossfade") {
		player->crossfade_to(make_stream(0.5f, 0.5f), 10.0f);
		show(texture, mixer);
		CHECK(is_row(get_row(texture), 0.875f));
	}
	memdelete(player);
}

// A scene "Root" with the player "Radio", the node "Table" and a picture with this path.
Ref<PackedScene> make_scene(const NodePath &p_player_path) {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	texture->set_mode(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_player_path(p_player_path);

	Node *root = memnew(Node);
	root->set_name("Root");
	AudioStreamPlayer *radio = memnew(AudioStreamPlayer);
	radio->set_name("Radio");
	radio->set_stream(make_stream(0.5f, 0.5f));
	Node *table = memnew(Node);
	table->set_name("Table");
	TextureRect *picture = memnew(TextureRect);
	picture->set_name("Picture");
	picture->set_texture(texture);
	for (Node *node : { (Node *)radio, table, (Node *)picture }) {
		root->add_child(node);
		node->set_owner(root);
	}
	Ref<PackedScene> scene;
	scene.instantiate();
	scene->pack(root);
	memdelete(root);
	return scene;
}

Ref<AudioSpectrumTexture> get_scene_texture(const Node *p_root) {
	return Object::cast_to<TextureRect>(p_root->get_node(NodePath("Picture")))->get_texture();
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] Every copy of a scene shows its own player (REQ-2)") {
	Mixer mixer;
	ErrorDetector detector;
	const Ref<PackedScene> scene = make_scene(NodePath("Radio"));
	Node *first = scene->instantiate();
	Node *second = scene->instantiate();
	const Ref<AudioSpectrumTexture> first_texture = get_scene_texture(first);
	const Ref<AudioSpectrumTexture> second_texture = get_scene_texture(second);
	CHECK(first_texture != second_texture);
	CHECK(first_texture->is_local_to_scene());
	CHECK(first_texture->get_player() == nullptr); // The scene is not ready.
	Frame::draw_frame(first_texture);

	SceneTree::get_singleton()->get_root()->add_child(first);
	SceneTree::get_singleton()->get_root()->add_child(second);
	Node *first_radio = first->get_node(NodePath("Radio"));
	Node *second_radio = second->get_node(NodePath("Radio"));
	CHECK(first_texture->get_player() == first_radio);
	CHECK(second_texture->get_player() == second_radio);

	Object::cast_to<AudioStreamPlayer>(first_radio)->play();
	show(first_texture, mixer);
	show(second_texture, mixer);
	CHECK(is_row(get_row(first_texture), 0.75f));
	CHECK(is_picture(second_texture, 64, WAVEFORM_SILENCE));

	// A new path in a scene that runs.
	first_texture->set_player_path(NodePath("../" + String(second->get_name()) + "/Radio"));
	CHECK(first_texture->get_player() == second_radio);
	first_texture->set_player_path(NodePath());
	CHECK(first_texture->get_player() == nullptr);
	CHECK_FALSE(detector.has_error);
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A player from code wins over the path, null goes back to it (REQ-2)") {
	const Ref<PackedScene> scene = make_scene(NodePath("Radio"));
	Node *root = scene->instantiate();
	const Ref<AudioSpectrumTexture> texture = get_scene_texture(root);
	AudioStreamPlayer *other = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f), "Other");
	texture->set_player(other); // Before the scene is ready.
	SceneTree::get_singleton()->get_root()->add_child(root);
	CHECK(texture->get_player() == other);
	CHECK(texture->get_player_path() == NodePath("Radio"));

	SIGNAL_WATCH(texture.ptr(), "changed");
	texture->set_player(other);
	SIGNAL_CHECK_FALSE("changed");
	texture->set_player(nullptr);
	CHECK(texture->get_player() == root->get_node(NodePath("Radio")));
	SIGNAL_CHECK("changed", { {} });
	texture->set_player(nullptr);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(texture.ptr(), "changed");
	memdelete(root);
	memdelete(other);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A bus that does not exist: silence, one warning, and it starts when the bus appears (REQ-15)") {
	Mixer mixer;
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	play(make_playback(0.5f, 0.5f), "Music");
	MessageLog log;
	texture->set_bus("Musik");
	for (int i = 0; i < 3; i++) {
		show(texture, mixer);
	}
	const Vector<String> expected = { "W AudioSpectrumTexture: There is no audio bus with the name \"Musik\". The texture stays silent until the bus exists." };
	CHECK(log.take() == expected);
	CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_UNKNOWN_BUS);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));

	AudioServer::get_singleton()->set_bus_name(2, "Musik");
	play(make_playback(0.5f, 0.5f), "Musik");
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.75f));
	CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_LIVE);
	CHECK(log.take().is_empty());

	// Another wrong setting is another warning.
	texture->set_bus("Radio");
	show(texture, mixer);
	CHECK(log.take().size() == 1);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A path to a wrong node: silence and one error that names it (REQ-15)") {
	Mixer mixer;
	play(make_playback(0.5f, 0.5f), "Master"); // The bus is not shown instead.
	struct WrongPath {
		const char *path;
		const char *message;
	};
	const WrongPath wrong_paths[] = {
		{ "Table", "E AudioSpectrumTexture: The node at the path \"Table\" is not an AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D." },
		{ "Nobody", "E AudioSpectrumTexture: There is no node at the path \"Nobody\"." },
	};
	for (const WrongPath &wrong : wrong_paths) {
		CAPTURE(wrong.path);
		Node *root = make_scene(NodePath(wrong.path))->instantiate();
		const Ref<AudioSpectrumTexture> texture = get_scene_texture(root);
		MessageLog log;
		SceneTree::get_singleton()->get_root()->add_child(root);
		show(texture, mixer);
		show(texture, mixer);
		texture->setup_local_to_scene();
		const Vector<String> expected = { wrong.message };
		CHECK(log.take() == expected);
		CHECK(texture->get_player() == nullptr);
		CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_WRONG_NODE);
		CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));

		// The right path works at once.
		texture->set_player_path(NodePath("Radio"));
		CHECK(texture->get_player() == root->get_node(NodePath("Radio")));
		CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_EXAMPLE);
		CHECK(log.take().is_empty());
		memdelete(root);
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A node that is no player is refused, nothing changes (REQ-16)") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f));
	Node *node = memnew(Node);
	texture->set_player(player);
	SIGNAL_WATCH(texture.ptr(), "changed");
	ErrorDetector detector;
	ERR_PRINT_OFF;
	texture->set_player(node);
	ERR_PRINT_ON;
	CHECK(detector.has_error);
	CHECK(texture->get_player() == player);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(texture.ptr(), "changed");
	memdelete(node);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A paused or deleted player gives silence without a message (REQ-14)") {
	Mixer mixer;
	play(make_playback(0.25f, 0.25f), "Master"); // The bus is not shown instead.
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f));
	Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_bus("Master");
	texture->set_player(player);
	player->play();
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.75f));

	ErrorDetector detector;
	player->set_stream_paused(true);
	show(texture, mixer);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));
	player->set_stream_paused(false);
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.75f));

	memdelete(player);
	show(texture, mixer);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));
	CHECK(texture->get_player() == nullptr);
	CHECK_FALSE(detector.has_error);

	// Back to the bus only when I say so.
	texture->set_player(nullptr);
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.625f));
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A sound that is played as a sample: silence and one warning with the way out (REQ-17)") {
	Mixer mixer;
	AudioServer::get_singleton()->set_bus_send(2, "Music");
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f));
	player->set_playback_type(AuSE::PLAYBACK_TYPE_SAMPLE);
	const Ref<AudioSpectrumTexture> texture = make_texture(AudioSpectrumTexture::MODE_WAVEFORM);
	String source;
	MessageLog log;

	SUBCASE("The player") {
		source = "\"Radio\"";
		texture->set_player(player);
	}
	SUBCASE("Its bus") {
		source = "the bus \"Music\"";
		player->set_bus("Music");
	}
	SUBCASE("A bus that its bus sends to") {
		source = "the bus \"Music\"";
		player->set_bus("Effects");
	}

	player->play();
	for (int i = 0; i < 3; i++) {
		show(texture, mixer);
	}
	const Vector<String> expected = { "W AudioSpectrumTexture: The sound of " + source + " is played as a sample and gives no data. Set playback_type of the player to Stream." };
	CHECK(log.take() == expected);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));

	// The way out.
	player->stop();
	player->set_playback_type(AuSE::PLAYBACK_TYPE_STREAM);
	player->play();
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.75f));
	CHECK(log.take().is_empty());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] A sample on another bus is no warning (REQ-17)") {
	Mixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f));
	player->set_playback_type(AuSE::PLAYBACK_TYPE_SAMPLE);
	player->set_bus("Effects");
	const Ref<AudioSpectrumTexture> texture = make_texture();
	MessageLog log;
	player->play();
	show(texture, mixer);
	CHECK(log.take().is_empty());
	memdelete(player);
}

#ifdef THREADS_ENABLED
void take_audio_lock(void *p_taken) {
	AudioServer::get_singleton()->lock();
	static_cast<SafeFlag *>(p_taken)->set();
	AudioServer::get_singleton()->unlock();
}

TEST_CASE("[Audio][AudioTap] A polyphonic stream with two sounds releases the lock when it stops") {
	Ref<AudioStreamPolyphonic> stream;
	stream.instantiate();
	Ref<AudioStreamPlaybackPolyphonic> playback = stream->instantiate_playback();
	playback->start();
	for (int i = 0; i < 2; i++) {
		REQUIRE(playback->play_stream(make_stream(0.5f, 0.5f), 0, 0, 1, AuSE::PLAYBACK_TYPE_STREAM) != AudioStreamPlaybackPolyphonic::INVALID_ID);
	}
	playback->stop();

	// The lock is recursive, so only another thread can tell.
	SafeFlag taken;
	Thread thread;
	thread.start(take_audio_lock, &taken);
	for (int i = 0; i < 2000 && !taken.is_set(); i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	const bool released = taken.is_set();
	if (!released) {
		AudioServer::get_singleton()->unlock(); // Lets the thread end, and the tests after this one.
	}
	thread.wait_to_finish();
	CHECK(released);
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The path is saved and loading brings it back without a message (REQ-21)") {
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	texture->set_player_path(NodePath("Radio"));
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_stream(0.5f, 0.5f), "Other");
	texture->set_player(player); // Not saved.
	const String path = TestUtils::get_temp_path("audio_spectrum_texture_player.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	const String settings = FileAccess::get_file_as_string(path).get_slice("[resource]", 1).strip_edges();
	CHECK(settings == "resource_local_to_scene = true\nplayer_path = NodePath(\"Radio\")");

	ErrorDetector detector;
	const Ref<AudioSpectrumTexture> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_player_path() == NodePath("Radio"));
	CHECK(loaded->is_local_to_scene());
	CHECK(loaded->get_player() == nullptr);
	CHECK_FALSE(detector.has_error);
	memdelete(player);
}

#ifdef TOOLS_ENABLED
// The editor around a test, with this scene as the open one.
struct EditorHint {
	static inline Node *open_scene = nullptr;
	static Node *get_open_scene() { return open_scene; }

	EditorHint(Node *p_open_scene = nullptr) {
		open_scene = p_open_scene;
		Resource::_get_local_scene_func = get_open_scene;
		Engine::get_singleton()->set_editor_hint(true);
	}
	~EditorHint() {
		Engine::get_singleton()->set_editor_hint(false);
		Resource::_get_local_scene_func = nullptr;
	}
};

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] The editor shows an example while nothing plays, never for a wrong source (REQ-18)") {
	Mixer mixer;
	for (AudioSpectrumTexture::DataMode mode : { AudioSpectrumTexture::MODE_SPECTRUM, AudioSpectrumTexture::MODE_WAVEFORM }) {
		CAPTURE(int(mode));
		const Color silence = mode == AudioSpectrumTexture::MODE_SPECTRUM ? SPECTRUM_SILENCE : WAVEFORM_SILENCE;
		const Ref<AudioSpectrumTexture> texture = make_texture(mode);
		CHECK(is_picture(texture, 64, silence)); // A game.

		EditorHint editor;
		Frame::draw_frame(texture, 0.01);
		CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_EXAMPLE);
		const Vector<float> example = get_row(texture);
		CHECK_FALSE(is_row(example, silence.r, 0.05f));
		for (float level : example) {
			CHECK(level > 0.0f);
			CHECK(level < 1.0f);
		}
		Frame::draw_frame(texture, 0.01);
		CHECK(get_row(texture) == example); // It stands still.

		MessageLog log;
		texture->set_bus("Musik");
		Frame::draw_frame(texture, 0.01);
		CHECK(is_picture(texture, 64, silence));
		CHECK(log.take().size() == 1);

		texture->set_bus("Music");
		const Ref<LevelPlayback> playback = make_playback(0.5f, 0.5f);
		play(playback, "Music");
		mixer.mix(1); // The bus becomes active.
		show(texture, mixer);
		CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_LIVE);
		CHECK(get_row(texture) != example);
		if (mode == AudioSpectrumTexture::MODE_WAVEFORM) {
			CHECK(is_row(get_row(texture), 0.75f));
		}

		// The mixer switches a silent bus off after `audio/buses/channel_disable_time`, 2 s.
		AudioServer::get_singleton()->stop_playback_stream(playback);
		mixer.mix(int(3 * AudioServer::get_singleton()->get_mix_rate()) / STEP);
		Frame::draw_frame(texture, 0.01);
		CHECK(get_row(texture) == example);
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpectrumTexture] In the editor a new texture starts at the open scene (REQ-2, REQ-15, REQ-18)") {
	Mixer mixer;
	Node *root = make_scene(NodePath("Radio"))->instantiate();
	SceneTree::get_singleton()->get_root()->add_child(root);
	EditorHint editor(root);
	MessageLog log;
	Ref<AudioSpectrumTexture> texture;
	texture.instantiate();
	texture->set_mode(AudioSpectrumTexture::MODE_WAVEFORM);
	texture->set_player_path(NodePath("Radio"));
	AudioStreamPlayer *radio = Object::cast_to<AudioStreamPlayer>(root->get_node(NodePath("Radio")));
	CHECK(texture->get_player() == radio);
	CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_EXAMPLE);
	radio->play();
	CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_LIVE);
	show(texture, mixer);
	CHECK(is_row(get_row(texture), 0.75f));
	CHECK(log.take().is_empty());

	texture->set_player_path(NodePath("Table"));
	Frame::draw_frame(texture, 0.01);
	CHECK(texture->get_source_state() == AudioSpectrumTexture::SOURCE_WRONG_NODE);
	CHECK(is_picture(texture, 64, WAVEFORM_SILENCE));
	CHECK(log.take().size() == 1);

	// A file that belongs to another scene is not searched in the open one.
	const String path = TestUtils::get_temp_path("audio_spectrum_texture_editor.tres");
	texture->set_player_path(NodePath("Elsewhere"));
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	log.take();
	const Ref<AudioSpectrumTexture> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_player_path() == NodePath("Elsewhere"));
	CHECK(log.take().is_empty());
	memdelete(root);
}
#endif // TOOLS_ENABLED

} // namespace TestAudioSpectrumTexture
