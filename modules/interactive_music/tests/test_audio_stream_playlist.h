/**************************************************************************/
/*  test_audio_stream_playlist.h                                          */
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

#include "../audio_stream_playlist.h"

#include "core/io/marshalls.h"
#include "core/templates/hash_set.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"

namespace TestAudioStreamPlaylist {

static Ref<AudioStreamWAV> make_track(double p_seconds, const String &p_name = String()) {
	// Silent 16-bit mono WAV without loop; the tests check indices, not sound.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(false);
	Vector<uint8_t> data;
	data.resize(MAX(2, int(p_seconds * 44100.0) * 2));
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	wav->set_name(p_name);
	return wav;
}

TEST_CASE("[Audio][AudioStreamPlaylist] Typed list API") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	Ref<AudioStreamWAV> a = make_track(1.0, "A");
	Ref<AudioStreamWAV> b = make_track(1.0, "B");
	Ref<AudioStreamWAV> c = make_track(1.0);

	playlist->add_stream(a);
	playlist->add_stream(c);
	playlist->insert_stream(1, b);
	CHECK(playlist->get_stream_count() == 3);
	CHECK(playlist->get_streams().size() == 3);
	CHECK(playlist->find_stream(b) == 1);
	CHECK(playlist->find_stream(make_track(1.0)) == -1);
	CHECK(playlist->get_stream_name(0) == "A");
	CHECK(playlist->get_stream_name(2) == ""); // No name and no file.

	playlist->move_stream(0, 2);
	CHECK(playlist->get_list_stream(0) == b);
	CHECK(playlist->get_list_stream(1) == c);
	CHECK(playlist->get_list_stream(2) == a);

	playlist->remove_stream(1);
	CHECK(playlist->get_stream_count() == 2);
	CHECK(playlist->find_stream(c) == -1);

	ERR_PRINT_OFF;
	playlist->remove_stream(5);
	playlist->move_stream(0, 9);
	playlist->add_stream(playlist); // A playlist cannot contain itself.
	ERR_PRINT_ON;
	CHECK(playlist->get_stream_count() == 2);

	TypedArray<AudioStream> streams;
	streams.push_back(c);
	playlist->set_streams(streams);
	CHECK(playlist->get_stream_count() == 1);
	CHECK(playlist->get_list_stream(0) == c);
	CHECK(playlist->get_list_stream(1).is_null());
}

TEST_CASE("[Audio][AudioStreamPlaylist] Old stream_count and stream_N properties still load") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	Ref<AudioStreamWAV> a = make_track(1.0);
	Ref<AudioStreamWAV> b = make_track(1.0);

	// What the text loader does for a file saved before `streams` existed.
	bool valid = false;
	playlist->set("stream_count", 2, &valid);
	CHECK(valid);
	playlist->set("stream_0", a, &valid);
	playlist->set("stream_1", b, &valid);
	CHECK(valid);
	const TypedArray<AudioStream> streams = playlist->get_streams();
	REQUIRE(streams.size() == 2);
	CHECK(Ref<AudioStream>(streams[0]) == a);
	CHECK(Ref<AudioStream>(streams[1]) == b);

	// Only `streams` is stored now.
	List<PropertyInfo> properties;
	playlist->get_property_list(&properties);
	bool streams_stored = false;
	for (const PropertyInfo &property : properties) {
		if (property.name == "streams") {
			streams_stored = (property.usage & PROPERTY_USAGE_STORAGE) != 0;
		} else if (property.name.begins_with("stream_")) {
			CHECK((property.usage & PROPERTY_USAGE_STORAGE) == 0);
		}
	}
	CHECK(streams_stored);
}

TEST_CASE("[Audio][AudioStreamPlaylist] Playback publishes the current track") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(true);
	Ref<AudioStreamWAV> a = make_track(0.05);
	Ref<AudioStreamWAV> b = make_track(0.05);
	playlist->add_stream(a);
	playlist->add_stream(b);

	Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	REQUIRE(playback.is_valid());
	CHECK(playback->get_current_index() == -1);
	CHECK(playback->get_current_stream().is_null());

	playback->start(0.0);
	CHECK(playback->get_current_index() == 0);
	CHECK(playback->get_current_stream() == a);
	AudioStreamPlayback::TrackInfo info;
	REQUIRE(playback->get_track_info(info));
	const uint32_t first_serial = info.serial;

	// Mix 0.075 s at the server rate: the second track has started 0.025 s ago.
	const int rate = int(AudioServer::get_singleton()->get_mix_rate());
	Vector<AudioFrame> buffer;
	buffer.resize(rate);
	playback->mix(buffer.ptrw(), 1.0f, int(rate * 0.075));
	CHECK(playback->get_current_index() == 1);
	CHECK(playback->get_current_stream() == b);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.025).epsilon(0.05));
	REQUIRE(playback->get_track_info(info));
	CHECK(info.serial == first_serial + 1);

	// Looping back to the first track counts as a new track.
	playback->mix(buffer.ptrw(), 1.0f, int(rate * 0.05));
	CHECK(playback->get_current_index() == 0);
	REQUIRE(playback->get_track_info(info));
	CHECK(info.serial == first_serial + 2);

	playback->stop();
	CHECK(playback->get_current_index() == -1);
}

TEST_CASE("[Audio][AudioStreamPlaylist] Start times and indices round trip, with loop and fade time") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->add_stream(make_track(1.0));
	playlist->add_stream(Ref<AudioStream>()); // Null entries take no time.
	playlist->add_stream(make_track(2.0));
	playlist->add_stream(make_track(0.5));

	CHECK(playlist->get_length() == doctest::Approx(3.5));
	CHECK(playlist->get_stream_length(1) == doctest::Approx(0.0));
	CHECK(playlist->get_stream_start_time(0) == doctest::Approx(0.0));
	CHECK(playlist->get_stream_start_time(2) == doctest::Approx(1.0));
	CHECK(playlist->get_stream_start_time(3) == doctest::Approx(3.0));
	for (int index : { 0, 2, 3 }) {
		const double start = playlist->get_stream_start_time(index);
		CHECK(playlist->get_stream_index_at(start) == index);
		CHECK(playlist->get_stream_index_at(start + playlist->get_stream_length(index) * 0.5) == index);
	}

	// The fade time does not change the timeline.
	playlist->set_fade_time(0.5f);
	CHECK(playlist->get_stream_start_time(3) == doctest::Approx(3.0));
	CHECK(playlist->get_stream_index_at(2.9) == 2);

	// Past the end: wraps with loop, -1 without.
	playlist->set_loop(true);
	CHECK(playlist->get_stream_index_at(3.5 + 1.5) == 2);
	playlist->set_loop(false);
	CHECK(playlist->get_stream_index_at(3.6) == -1);
	CHECK(playlist->get_stream_index_at(-0.1) == -1);
}

TEST_CASE("[Audio][AudioStreamPlaylist] Position in the playlist follows the play order") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->add_stream(make_track(0.05));
	playlist->add_stream(make_track(0.05));
	Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	REQUIRE(playback.is_valid());

	// A start in the middle of the second track (what seek() does).
	playback->start(0.07);
	CHECK(playback->get_current_index() == 1);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.02).epsilon(0.01));
	CHECK(playback->get_position_in_playlist() == doctest::Approx(0.07).epsilon(0.01));

	const int rate = int(AudioServer::get_singleton()->get_mix_rate());
	Vector<AudioFrame> buffer;
	buffer.resize(rate);
	playback->mix(buffer.ptrw(), 1.0f, int(rate * 0.04)); // Loops back into the first track at 0.01.
	CHECK(playback->get_current_index() == 0);
	CHECK(playback->get_position_in_playlist() == doctest::Approx(0.01).epsilon(0.05));
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] The track serial changes once per track, together with the index") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(true);
	playlist->add_stream(make_track(0.05));
	playlist->add_stream(make_track(0.05));
	Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	REQUIRE(playback.is_valid());

	// I read the track info like AudioStreamPlayerInternal::process() does and record one entry per track change.
	Vector<int> changes;
	uint32_t last_serial = 0;
	bool seen = false;
	const auto poll = [&]() {
		AudioStreamPlayback::TrackInfo info;
		if (playback->get_track_info(info) && info.index >= 0 && (!seen || info.serial != last_serial)) {
			seen = true;
			last_serial = info.serial;
			changes.push_back(info.index);
		}
	};

	playback->start(0.0);
	poll();
	poll();

	// 12 blocks of 0.01 s cross two track changes: 0 -> 1 at 0.05 s, 1 -> 0 at 0.1 s.
	const int rate = int(AudioServer::get_singleton()->get_mix_rate());
	Vector<AudioFrame> buffer;
	buffer.resize(rate);
	for (int block = 0; block < 12; block++) {
		playback->mix(buffer.ptrw(), 1.0f, int(rate * 0.01));
		poll();
		poll();
	}
	playback->stop();

	REQUIRE(changes.size() == 3);
	CHECK(changes[0] == 0);
	CHECK(changes[1] == 1);
	CHECK(changes[2] == 0);
}

// Transitions between the tracks. Each track has its own channel, so the mixed sound says how loud each one is.

static constexpr float LEVEL = 0.5f;

static Ref<AudioStreamWAV> make_loud_track(double p_seconds, bool p_left, bool p_right) {
	// The track loops, so that its sound would go on after its end if nothing stops it.
	const int frames = p_seconds * 44100.0;
	Vector<uint8_t> data;
	data.resize(frames * 4);
	uint8_t *data_ptr = data.ptrw();
	for (int i = 0; i < frames; i++) {
		encode_uint16(p_left ? uint16_t(LEVEL * 32768.0f) : 0, data_ptr + i * 4);
		encode_uint16(p_right ? uint16_t(LEVEL * 32768.0f) : 0, data_ptr + i * 4 + 2);
	}
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(true);
	wav->set_data(data);
	wav->set_loop_mode(AudioStreamWAV::LOOP_FORWARD);
	wav->set_loop_begin(0);
	wav->set_loop_end(frames);
	return wav;
}

static Ref<AudioStreamPlaylist> make_loud_playlist(double p_seconds, bool p_loop) {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(p_loop);
	playlist->add_stream(make_loud_track(p_seconds, true, false));
	playlist->add_stream(make_loud_track(p_seconds, false, true));
	return playlist;
}

static TrackTransition make_track_transition(AudioStreamTransition::Mode p_mode, float p_fade_out, float p_fade_in, AudioMixerServer::FadeCurve p_curve = AudioMixerServer::FADE_CURVE_LINEAR) {
	TrackTransition transition;
	transition.mode = p_mode;
	transition.curve = p_curve;
	transition.fade_out_duration = p_fade_out;
	transition.fade_in_duration = p_fade_in;
	return transition;
}

// What a player hands over: the same transition between all different tracks.
static TrackTransitions make_table(int p_tracks, const TrackTransition &p_transition) {
	TrackTransitions table;
	table.transitions.push_back(p_transition);
	for (int from = 0; from < p_tracks; from++) {
		for (int to = 0; to < p_tracks; to++) {
			table.pairs.push_back(from == to ? 0 : 1);
		}
	}
	return table;
}

static Vector<AudioFrame> mix_seconds(const Ref<AudioStreamPlayback> &p_playback, double p_seconds, int p_block = 512) {
	const int total = p_seconds * AudioServer::get_singleton()->get_mix_rate();
	Vector<AudioFrame> frames;
	frames.resize_initialized(total);
	for (int done = 0; done < total; done += p_block) {
		p_playback->mix(frames.ptrw() + done, 1.0f, MIN(p_block, total - done));
	}
	return frames;
}

// How loud the left and the right track are at a time, from 0 to 1.
static bool is_loud(const Vector<AudioFrame> &p_frames, double p_time, double p_left, double p_right) {
	const AudioFrame frame = p_frames[int(p_time * AudioServer::get_singleton()->get_mix_rate())] / LEVEL;
	const bool as_expected = Math::abs(frame.left - p_left) < 0.02 && Math::abs(frame.right - p_right) < 0.02;
	if (!as_expected) {
		MESSAGE("At ", p_time, " s: left ", frame.left, ", right ", frame.right);
	}
	return as_expected;
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: a crossfade starts the next track early (REQ-34, REQ-36, case 1)") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(1.0, false);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();

	SUBCASE("Linear, with two different times") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.2f)));
		playback->start();
		const Vector<AudioFrame> frames = mix_seconds(playback, 1.7);
		CHECK(is_loud(frames, 0.3, 1.0, 0.0));
		CHECK(is_loud(frames, 0.59, 1.0, 0.0));
		CHECK(is_loud(frames, 0.7, 0.75, 0.5));
		CHECK(is_loud(frames, 0.8, 0.5, 1.0));
		CHECK(is_loud(frames, 0.99, 0.025, 1.0));
		CHECK(is_loud(frames, 1.01, 0.0, 1.0)); // The old track is silent exactly at its end.
		CHECK(is_loud(frames, 1.59, 0.0, 1.0)); // The last track just ends.
		CHECK(is_loud(frames, 1.61, 0.0, 0.0));
		CHECK_FALSE(playback->is_playing());
	}

	SUBCASE("Equal power") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.4f, AudioMixerServer::FADE_CURVE_EQUAL_POWER)));
		playback->start();
		const Vector<AudioFrame> frames = mix_seconds(playback, 1.1);
		CHECK(is_loud(frames, 0.8, Math::SQRT12, Math::SQRT12));
		CHECK(is_loud(frames, 1.01, 0.0, 1.0));
	}

	SUBCASE("The track information changes with the first sound of the next track") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.4f)));
		playback->start();
		AudioStreamPlayback::TrackInfo info;
		playback->get_track_info(info);
		const uint32_t serial = info.serial;
		mix_seconds(playback, 0.59);
		CHECK(playback->get_current_index() == 0);
		mix_seconds(playback, 0.06);
		CHECK(playback->get_current_index() == 1);
		CHECK(playback->get_position_in_stream() == doctest::Approx(0.05).epsilon(0.05));
		// The start times have no overlap, so the position jumps forward.
		CHECK(playback->get_position_in_playlist() == doctest::Approx(1.05).epsilon(0.01));
		CHECK(playback->get_playback_position() == doctest::Approx(1.05).epsilon(0.01));
		playback->get_track_info(info);
		CHECK(info.serial == serial + 1);
	}

	SUBCASE("A mix that stops and goes on, in blocks of another size (case 6)") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.4f)));
		playback->start();
		mix_seconds(playback, 0.7, 64);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.4, 333);
		CHECK(is_loud(frames, 0.0, 0.75, 0.25));
		CHECK(is_loud(frames, 0.2, 0.25, 0.75));
		CHECK(is_loud(frames, 0.31, 0.0, 1.0));
	}

	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: fade out and in never plays both tracks (REQ-33, case 2)") {
	const Ref<AudioStreamPlaybackPlaylist> playback = make_loud_playlist(1.0, false)->instantiate_playback();
	playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.4f, 0.2f)));
	playback->start();
	const Vector<AudioFrame> frames = mix_seconds(playback, 2.1);
	CHECK(is_loud(frames, 0.59, 1.0, 0.0));
	CHECK(is_loud(frames, 0.8, 0.5, 0.0));
	CHECK(is_loud(frames, 0.99, 0.025, 0.0));
	CHECK(is_loud(frames, 1.1, 0.0, 0.5));
	CHECK(is_loud(frames, 1.21, 0.0, 1.0));
	CHECK(is_loud(frames, 1.99, 0.0, 1.0)); // The last track does not fade out.
	CHECK(is_loud(frames, 2.01, 0.0, 0.0));
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: a cut leaves nothing of the old track (REQ-33, case 3)") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.5, false);
	playlist->set_fade_time(0.3f); // Not used.
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CUT, 0.0f, 0.0f)));
	playback->start();
	const Vector<AudioFrame> frames = mix_seconds(playback, 0.7);
	CHECK(is_loud(frames, 0.49, 1.0, 0.0));
	CHECK(is_loud(frames, 0.51, 0.0, 1.0));
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: without one, the playlist sounds as before (REQ-32, case 4)") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.5, true);
	playlist->set_fade_time(0.2f);
	const Ref<AudioStreamPlaybackPlaylist> without_table = playlist->instantiate_playback();
	without_table->start();
	const Vector<AudioFrame> expected = mix_seconds(without_table, 1.3);
	CHECK(is_loud(expected, 0.49, 1.0, 0.0));
	CHECK(is_loud(expected, 0.6, 0.5, 1.0)); // `fade_time` after the end of the old track.
	CHECK(is_loud(expected, 0.75, 0.0, 1.0));

	// Every frame against the rule of the playlist: a track starts when the one before ends, and that one gets quiet in a line for `fade_time`.
	const double rate = AudioServer::get_singleton()->get_mix_rate();
	int wrong = 0;
	for (int i = 0; i < expected.size(); i++) {
		const double time = i / rate;
		const double track_time = Math::fmod(time, 0.5);
		if (track_time < 0.002 || track_time > 0.498) {
			continue; // The change itself may be a frame early or late.
		}
		const bool left_plays = int(time / 0.5) % 2 == 0;
		const float old_gain = time < 0.5 ? 0.0f : MAX(0.0f, 1.0f - float(track_time) / 0.2f);
		const AudioFrame frame = expected[i] / LEVEL;
		wrong += Math::abs(frame.left - (left_plays ? 1.0f : old_gain)) > 0.02f || Math::abs(frame.right - (left_plays ? old_gain : 1.0f)) > 0.02f ? 1 : 0;
	}
	CHECK(wrong == 0);

	// A table with a transition, but not for these two tracks.
	TrackTransitions table = make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.2f, 0.2f));
	table.pairs[1] = 0;
	table.pairs[2] = 0;
	const Ref<AudioStreamPlaybackPlaylist> nothing_found = playlist->instantiate_playback();
	nothing_found->set_track_transitions(table);
	nothing_found->start();
	const Vector<AudioFrame> frames = mix_seconds(nothing_found, 1.3);
	int different = 0;
	for (int i = 0; i < frames.size(); i++) {
		different += frames[i].left != expected[i].left || frames[i].right != expected[i].right ? 1 : 0;
	}
	CHECK(different == 0);
}

TEST_CASE("[Audio][AudioStreamPlaylist] Without transitions, the next round is shuffled when it starts (REQ-23, REQ-32)") {
	constexpr int TRACKS = 8;
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(true);
	playlist->set_shuffle(true);
	for (int i = 0; i < TRACKS; i++) {
		playlist->add_stream(make_track(0.05));
	}
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	playback->start();
	mix_seconds(playback, 0.05 * TRACKS - 0.025); // Into the last track of the first round.
	REQUIRE(playback->get_loop_count() == 0);
	playlist->set_shuffle(false);
	for (int i = 0; i < TRACKS; i++) {
		mix_seconds(playback, 0.05);
		CHECK(playback->get_loop_count() == 1);
		CHECK(playback->get_current_index() == i);
	}
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] After the last track the rest of the block is silent (REQ-23)") {
	const Ref<AudioStreamPlaybackPlaylist> playback = make_loud_playlist(0.05, false)->instantiate_playback();
	playback->start();
	const int end = 0.1 * AudioServer::get_singleton()->get_mix_rate();
	Vector<AudioFrame> frames;
	frames.resize(end + 1000);
	frames.fill(AudioFrame(1, 1)); // What another sound has left in the buffer.
	playback->mix(frames.ptrw(), 1.0f, frames.size());
	int loud = 0;
	for (int i = end + 3; i < frames.size(); i++) {
		loud += frames[i].left != 0.0f || frames[i].right != 0.0f ? 1 : 0;
	}
	CHECK(loud == 0);
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: never more than two tracks at once (REQ-35)") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.4, false);
	playlist->add_stream(make_loud_track(0.4, true, true));
	playlist->set_fade_time(1.0f);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	TrackTransitions table = make_table(3, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.2f, 0.2f));
	table.pairs[1] = 0; // From the first to the second track: a long `fade_time`.
	playback->set_track_transitions(table);
	playback->start();
	const Vector<AudioFrame> frames = mix_seconds(playback, 0.75);
	CHECK(is_loud(frames, 0.59, 0.81, 1.0)); // The first track gets quiet for one second ...
	CHECK(is_loud(frames, 0.7, 0.5, 1.0)); // ... but the third one starts, so it stops. Left is only the third one.
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: from the last to the first track (REQ-33)") {
	SUBCASE("With a loop") {
		const Ref<AudioStreamPlaybackPlaylist> playback = make_loud_playlist(0.5, true)->instantiate_playback();
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.2f, 0.2f)));
		playback->start();
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.85);
		CHECK(is_loud(frames, 0.4, 0.5, 0.5));
		CHECK(is_loud(frames, 0.55, 0.0, 1.0));
		CHECK(is_loud(frames, 0.7, 0.5, 0.5)); // The second track started at 0.3 s and fades out from 0.6 s on.
		CHECK(is_loud(frames, 0.82, 1.0, 0.0));
		CHECK(playback->get_current_index() == 0);
		CHECK(playback->get_loop_count() == 1);
		CHECK(playback->get_position_in_playlist() == doctest::Approx(0.25).epsilon(0.02));
		playback->stop();
	}

	SUBCASE("The loop is switched off while the last track plays") {
		const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.5, true);
		const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.2f, 0.2f)));
		playback->start();
		mix_seconds(playback, 0.55);
		playlist->set_loop(false);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.3);
		CHECK(is_loud(frames, 0.2, 0.0, 1.0));
		CHECK(is_loud(frames, 0.27, 0.0, 0.0));
		CHECK_FALSE(playback->is_playing());
	}

	SUBCASE("Shuffled: every round has all tracks, and the change between two rounds is early too") {
		const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.2, true);
		playlist->add_stream(make_loud_track(0.2, true, true));
		playlist->set_shuffle(true);
		const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
		playback->set_track_transitions(make_table(3, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.1f, 0.1f)));
		playback->start();

		Vector<int> tracks;
		Vector<double> times;
		uint32_t serial = 0;
		for (int block = 0; block < 400; block++) { // 4 seconds, about 13 rounds.
			AudioStreamPlayback::TrackInfo info;
			playback->get_track_info(info);
			if (tracks.is_empty() || info.serial != serial) {
				serial = info.serial;
				tracks.push_back(info.index);
				times.push_back(block * 0.01);
			}
			mix_seconds(playback, 0.01);
		}
		playback->stop();

		REQUIRE(tracks.size() >= 20);
		bool rounds_complete = true;
		bool changes_in_time = true;
		for (int i = 0; i + 2 < tracks.size(); i += 3) {
			rounds_complete = rounds_complete && tracks[i] != tracks[i + 1] && tracks[i] != tracks[i + 2] && tracks[i + 1] != tracks[i + 2];
		}
		for (int i = 0; i + 1 < tracks.size(); i++) {
			// The same track again goes on without a transition.
			const double expected = tracks[i] == tracks[i + 1] ? 0.2 : 0.1;
			changes_in_time = changes_in_time && Math::abs(times[i + 1] - times[i] - expected) < 0.025;
		}
		CHECK(rounds_complete);
		CHECK(changes_in_time);
	}
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: a start in the last seconds of a track (REQ-34)") {
	const Ref<AudioStreamPlaybackPlaylist> playback = make_loud_playlist(1.0, false)->instantiate_playback();

	SUBCASE("The crossfade takes the time that is left") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.4f)));
		playback->start(0.8);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
		CHECK(is_loud(frames, 0.1, 0.5, 0.25));
		CHECK(is_loud(frames, 0.21, 0.0, 0.525));
		CHECK(is_loud(frames, 0.41, 0.0, 1.0));
	}

	SUBCASE("So does the fade out") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.4f, 0.4f)));
		playback->start(0.8);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
		CHECK(is_loud(frames, 0.1, 0.5, 0.0));
		CHECK(is_loud(frames, 0.4, 0.0, 0.5));
	}

	SUBCASE("A start ends the change that runs") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.4f)));
		playback->start();
		mix_seconds(playback, 0.8);
		playback->start(0.1);
		CHECK(is_loud(mix_seconds(playback, 0.1), 0.05, 1.0, 0.0));
	}

	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] Transitions: other tracks in the list drop the table") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.5, false);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	const TrackTransitions table = make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.2f, 0.2f));
	playback->set_track_transitions(table);
	playback->start();
	playlist->add_stream(make_loud_track(0.5, true, true));
	CHECK_FALSE(playback->is_playing());
	playback->start();
	CHECK(is_loud(mix_seconds(playback, 0.45), 0.4, 1.0, 0.0));
	playback->stop();

	ERR_PRINT_OFF;
	playback->set_track_transitions(table); // For two tracks, but the list has three.
	ERR_PRINT_ON;
	playback->start();
	CHECK(is_loud(mix_seconds(playback, 0.45), 0.4, 1.0, 0.0));
	playback->stop();
}

// Moves of a script through the tracks. A move changes the order at once, and the sound in the next mix.

static constexpr AudioStreamPlayback::TrackMove STEP = AudioStreamPlayback::TRACK_MOVE_STEP;
static constexpr AudioStreamPlayback::TrackMove GO_TO = AudioStreamPlayback::TRACK_MOVE_TO;
static constexpr AudioStreamPlayback::TrackMove RESTART = AudioStreamPlayback::TRACK_MOVE_RESTART;
static constexpr AudioStreamPlayback::TrackMove FINISH = AudioStreamPlayback::TRACK_MOVE_FINISH;

static Ref<AudioStreamPlaylist> make_silent_playlist(int p_tracks, bool p_loop, bool p_shuffle = false, double p_seconds = 2.0) {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(p_loop);
	playlist->set_shuffle(p_shuffle);
	for (int i = 0; i < p_tracks; i++) {
		playlist->add_stream(make_track(p_seconds));
	}
	return playlist;
}

static Ref<AudioStreamPlaybackPlaylist> start_playlist(const Ref<AudioStreamPlaylist> &p_playlist) {
	const Ref<AudioStreamPlaybackPlaylist> playback = p_playlist->instantiate_playback();
	playback->start();
	mix_seconds(playback, 0.05);
	return playback;
}

// Runs one move and returns the track that plays then.
static int move_to(const Ref<AudioStreamPlaybackPlaylist> &p_playback, AudioStreamPlayback::TrackMove p_move, int p_value = 0) {
	p_playback->move_track(p_move, p_value);
	mix_seconds(p_playback, 0.05);
	return p_playback->get_current_index();
}

static uint32_t get_serial(const Ref<AudioStreamPlaybackPlaylist> &p_playback) {
	AudioStreamPlayback::TrackInfo info;
	p_playback->get_track_info(info);
	return info.serial;
}

// A track that starts may be loud at once, but nothing may get quiet at once.
static int count_clicks(const Vector<AudioFrame> &p_frames) {
	int clicks = 0;
	for (int i = 1; i < p_frames.size(); i++) {
		clicks += p_frames[i - 1].left - p_frames[i].left > 0.01f || p_frames[i - 1].right - p_frames[i].right > 0.01f ? 1 : 0;
	}
	return clicks;
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-4: with a loop, moves go around in both directions") {
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(3, true));
	CHECK(move_to(playback, STEP, -1) == 2);
	CHECK(move_to(playback, STEP, 1) == 0);
	CHECK(move_to(playback, STEP, 7) == 1);
	CHECK(move_to(playback, STEP, -8) == 2);
	CHECK(move_to(playback, STEP, INT32_MAX) == (2 + INT32_MAX % 3) % 3); // Does not take forever.
	playback->stop();
	CHECK_FALSE(playback->move_track(STEP, 1));
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-5: without a loop, the list has two ends") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(2.0, false);
	playlist->set_fade_time(0.2f);
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(playlist);
	const uint32_t serial = get_serial(playback);
	CHECK(move_to(playback, STEP, -5) == 0);
	CHECK(get_serial(playback) == serial); // The first track goes on.
	CHECK(move_to(playback, STEP, 1) == 1);
	mix_seconds(playback, 0.3);

	SUBCASE("Forward from the last track fades it out") {
		playback->move_track(STEP, 1);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.3);
		CHECK(is_loud(frames, 0.1, 0.0, 0.5));
		CHECK(is_loud(frames, 0.21, 0.0, 0.0));
		CHECK(count_clicks(frames) == 0);
		CHECK_FALSE(playback->is_playing());
	}

	SUBCASE("Back while it fades out makes it loud again") {
		playback->move_track(STEP, 1);
		CHECK(is_loud(mix_seconds(playback, 0.11), 0.1, 0.0, 0.5));
		playback->move_track(STEP, -1);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
		CHECK(is_loud(frames, 0.25, 0.0, 1.0));
		CHECK(playback->is_playing());
		CHECK(playback->get_current_index() == 1);
		CHECK(get_serial(playback) == serial + 1);
	}

	SUBCASE("Further than the list has tracks") {
		CHECK(move_to(playback, STEP, -1) == 0);
		playback->move_track(STEP, 9);
		mix_seconds(playback, 0.5);
		CHECK_FALSE(playback->is_playing());
	}
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-6: in a random order, back leads to the tracks heard before") {
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(6, true, true));
	Vector<int> heard;
	heard.push_back(playback->get_current_index());
	for (int i = 0; i < 9; i++) { // Into the second round.
		heard.push_back(move_to(playback, STEP, 1));
	}
	bool same_back = true;
	for (int i = 8; i >= 0; i--) {
		same_back = move_to(playback, STEP, -1) == heard[i] && same_back;
	}
	CHECK(same_back);
	bool same_forward = true;
	for (int i = 1; i < 10; i++) {
		same_forward = move_to(playback, STEP, 1) == heard[i] && same_forward;
	}
	CHECK(same_forward);
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-7: in a random order, a chosen track keeps the others in the round") {
	constexpr int TRACKS = 6;
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(TRACKS, false, true));
	const int first = playback->get_current_index();
	const int chosen = (first + 3) % TRACKS;
	HashSet<int> heard;
	heard.insert(first);
	CHECK(move_to(playback, GO_TO, chosen) == chosen);
	heard.insert(chosen);
	CHECK(move_to(playback, STEP, -1) == first);
	CHECK(move_to(playback, STEP, 1) == chosen);
	for (int i = 2; i < TRACKS; i++) {
		heard.insert(move_to(playback, STEP, 1));
	}
	CHECK(heard.size() == TRACKS);
	// One that was heard already can come again, and back leads to the one before it.
	const int last = playback->get_current_index();
	CHECK(move_to(playback, GO_TO, first) == first);
	CHECK(move_to(playback, STEP, -1) == last);
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-8: a move to the track that plays lets it go on") {
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(3, true));
	const uint32_t serial = get_serial(playback);
	playback->move_track(GO_TO, 0);
	playback->move_track(STEP, 3);
	playback->move_track(STEP, 0);
	mix_seconds(playback, 0.05);
	CHECK(get_serial(playback) == serial);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.1).epsilon(0.02));
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-9: in a random order, a step never stays at the same track") {
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(3, true, true));
	bool stayed = false;
	int before = playback->get_current_index();
	for (int i = 0; i < 100; i++) {
		const int now = move_to(playback, STEP, i % 7 == 3 ? 3 : 1);
		stayed = stayed || now == before;
		before = now;
	}
	CHECK_FALSE(stayed);
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-10, REQ-29: quick calls count from the track that comes in") {
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(make_silent_playlist(5, true));
	playback->move_track(STEP, 1);
	CHECK(move_to(playback, STEP, 1) == 2);
	// Also during a change that is heard already.
	CHECK(move_to(playback, STEP, 1) == 3);
	CHECK(move_to(playback, FINISH) == 4);
	playback->move_track(FINISH);
	CHECK(move_to(playback, FINISH) == 1);
	playback->stop();

	// Moves before the start count too. The players in 2D and 3D start a moment later.
	const Ref<AudioStreamPlaybackPlaylist> early = make_silent_playlist(5, true)->instantiate_playback();
	CHECK(early->move_track(STEP, -1));
	early->start();
	mix_seconds(early, 0.05);
	CHECK(early->get_current_index() == 4);
	early->stop();

	// The track that comes in starts again, the old one still fades out.
	const Ref<AudioStreamPlaylist> loud = make_loud_playlist(2.0, true);
	loud->set_fade_time(0.5f);
	const Ref<AudioStreamPlaybackPlaylist> change = start_playlist(loud);
	change->move_track(STEP, 1);
	mix_seconds(change, 0.1);
	const uint32_t serial = get_serial(change);
	change->move_track(RESTART);
	const Vector<AudioFrame> frames = mix_seconds(change, 0.2);
	CHECK(is_loud(frames, 0.1, 0.6, 1.0));
	CHECK(count_clicks(frames) == 0);
	CHECK(change->get_current_index() == 1);
	CHECK(change->get_position_in_stream() == doctest::Approx(0.19).epsilon(0.02));
	CHECK(get_serial(change) == serial + 1);
	change->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-11: a move sounds as the end of a track, only now") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(5.0, true);
	playlist->set_fade_time(0.4f);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();

	SUBCASE("Without a transition: the fade time of the list") {
		playback->start();
		mix_seconds(playback, 0.1);
		playback->move_track(STEP, 1);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
		CHECK(is_loud(frames, 0.01, 0.975, 1.0));
		CHECK(is_loud(frames, 0.2, 0.5, 1.0));
		CHECK(is_loud(frames, 0.41, 0.0, 1.0));
	}

	SUBCASE("Crossfade") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.4f, 0.2f)));
		playback->start();
		mix_seconds(playback, 0.1);
		playback->move_track(FINISH);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
		CHECK(is_loud(frames, 0.1, 0.75, 0.5));
		CHECK(is_loud(frames, 0.41, 0.0, 1.0));
	}

	SUBCASE("Fade out and in") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.4f, 0.2f)));
		playback->start();
		mix_seconds(playback, 0.1);
		playback->move_track(STEP, 1);
		const Vector<AudioFrame> out = mix_seconds(playback, 0.39);
		CHECK(is_loud(out, 0.2, 0.5, 0.0));
		CHECK(playback->get_current_index() == 0); // The next track does not sound yet.
		const Vector<AudioFrame> in = mix_seconds(playback, 0.3);
		CHECK(is_loud(in, 0.11, 0.0, 0.5));
		CHECK(is_loud(in, 0.22, 0.0, 1.0));
		CHECK(playback->get_current_index() == 1);
	}

	SUBCASE("Cut") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CUT, 0.0f, 0.0f)));
		playback->start();
		mix_seconds(playback, 0.1);
		playback->move_track(STEP, 1);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.1);
		CHECK(is_loud(frames, 0.005, 0.5, 0.0));
		CHECK(is_loud(frames, 0.011, 0.0, 1.0));
	}

	SUBCASE("The fade takes at most the time that is left") {
		playback->start(4.8);
		mix_seconds(playback, 0.1);
		playback->move_track(STEP, 1);
		const Vector<AudioFrame> frames = mix_seconds(playback, 0.2);
		CHECK(is_loud(frames, 0.05, 0.5, 1.0)); // 0.1 seconds were left.
		CHECK(is_loud(frames, 0.11, 0.0, 1.0));
	}

	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-12, REQ-13: many quick moves do not click, and at most two tracks sound") {
	for (int mode = 0; mode < 5; mode++) {
		CAPTURE(mode);
		// Left, right, left, right: three tracks at once would be louder than one on a side.
		const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(3.0, true);
		playlist->add_stream(make_loud_track(3.0, true, false));
		playlist->add_stream(make_loud_track(3.0, false, true));
		playlist->set_fade_time(mode == 0 ? 0.0f : 0.3f);
		const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
		if (mode >= 2) {
			playback->set_track_transitions(make_table(4, make_track_transition(AudioStreamTransition::Mode(mode - 2), 0.3f, 0.2f)));
		}
		playback->start();
		Vector<AudioFrame> frames = mix_seconds(playback, 0.1);
		const int steps[] = { 1, 1, -1, 1, 2, -1, -1, 1, 1, 1, 0, 0 };
		for (int i = 0; i < 12; i++) {
			if (i == 6) {
				playback->move_track(RESTART);
			} else if (i == 9) {
				playback->move_track(FINISH);
			} else {
				playback->move_track(STEP, steps[i]);
			}
			frames.append_array(mix_seconds(playback, 0.013 * (1 + i % 4)));
		}
		CHECK(count_clicks(frames) == 0);
		bool too_loud = false;
		for (const AudioFrame &frame : frames) {
			too_loud = too_loud || frame.left + frame.right > LEVEL * 2.05f;
		}
		CHECK_FALSE(too_loud);
		mix_seconds(playback, 1.0);
		const AudioFrame frame = mix_seconds(playback, 0.01)[0] / LEVEL;
		CHECK(frame.left + frame.right == doctest::Approx(1.0).epsilon(0.02)); // One track is left, at full volume.
		playback->stop();
	}
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-14: back to a track that still fades out makes it loud again where it is") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(5.0, true);
	playlist->set_fade_time(1.0f);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	playback->start();
	mix_seconds(playback, 0.5);
	playback->move_track(STEP, 1);
	mix_seconds(playback, 0.5);
	const uint32_t serial = get_serial(playback);
	playback->move_track(STEP, -1);
	const Vector<AudioFrame> frames = mix_seconds(playback, 1.1);
	CHECK(is_loud(frames, 0.0, 0.5, 1.0));
	CHECK(is_loud(frames, 0.5, 0.75, 0.5));
	CHECK(is_loud(frames, 1.01, 1.0, 0.0));
	CHECK(count_clicks(frames) == 0);
	CHECK(playback->get_current_index() == 0);
	CHECK(playback->get_position_in_stream() == doctest::Approx(2.1).epsilon(0.01));
	CHECK(get_serial(playback) == serial + 1);
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-12, REQ-14: back to a track in its last seconds does not click and does not start again") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(5.0, true);
	for (int i = 0; i < 2; i++) {
		// `loop_end` is the last frame that is played. One more would be read behind the data, and its random value counts as a click.
		const Ref<AudioStreamWAV> track = playlist->get_list_stream(i);
		track->set_loop_end(track->get_loop_end() - 1);
	}
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();

	SUBCASE("During the crossfade at its end") {
		playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 1.0f, 1.0f)));
		playback->start();
		mix_seconds(playback, 4.5);
		REQUIRE(playback->get_current_index() == 1);
		playback->move_track(STEP, -1);
		Vector<AudioFrame> frames = mix_seconds(playback, 0.2);
		CHECK(playback->get_current_index() == 0);
		CHECK(playback->get_position_in_stream() == doctest::Approx(4.7).epsilon(0.01));
		// Loud after half of the 0.5 seconds, then the change to the next track in the other half.
		frames.append_array(mix_seconds(playback, 0.5));
		CHECK(is_loud(frames, 0.249, 1.0, 0.0));
		CHECK(count_clicks(frames) == 0);
		CHECK(playback->get_current_index() == 1);
	}

	SUBCASE("Without a transition, after a jump shortly before its end") {
		playlist->set_fade_time(0.3f);
		playback->start(4.75);
		mix_seconds(playback, 0.01);
		playback->move_track(STEP, 1);
		mix_seconds(playback, 0.1);
		REQUIRE(playback->get_current_index() == 1);
		playback->move_track(STEP, -1);
		Vector<AudioFrame> frames = mix_seconds(playback, 0.1);
		CHECK(playback->get_current_index() == 0);
		CHECK(playback->get_position_in_stream() == doctest::Approx(4.96).epsilon(0.01));
		frames.append_array(mix_seconds(playback, 0.3));
		CHECK(count_clicks(frames) == 0);
		CHECK(playback->get_current_index() == 1);
	}

	SUBCASE("Too little is left: it starts from its beginning") {
		playlist->set_fade_time(0.3f);
		playback->start(4.9);
		mix_seconds(playback, 0.01);
		playback->move_track(STEP, 1);
		mix_seconds(playback, 0.078); // 0.012 seconds are left.
		playback->move_track(STEP, -1);
		CHECK(count_clicks(mix_seconds(playback, 0.4)) == 0);
		CHECK(playback->get_current_index() == 0);
		CHECK(playback->get_position_in_stream() == doctest::Approx(0.39).epsilon(0.03));
	}

	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-18: entries that cannot play are passed over and do not count") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	Ref<AudioStreamPlaylist> no_length; // An empty playlist has no length.
	no_length.instantiate();
	playlist->add_stream(Ref<AudioStream>());
	playlist->add_stream(make_track(2.0));
	playlist->add_stream(no_length);
	playlist->add_stream(Ref<AudioStream>());
	playlist->add_stream(make_track(2.0));
	playlist->add_stream(make_track(2.0));
	CHECK(playlist->can_play_track(1));
	CHECK_FALSE(playlist->can_play_track(0));
	CHECK_FALSE(playlist->can_play_track(2));
	CHECK_FALSE(playlist->can_play_track(6));

	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(playlist);
	CHECK(playback->get_current_index() == 1);
	CHECK(move_to(playback, STEP, 1) == 4);
	CHECK(move_to(playback, STEP, -1) == 1);
	CHECK(move_to(playback, STEP, 2) == 5);
	CHECK(move_to(playback, STEP, 1) == 1);
	CHECK(move_to(playback, STEP, -1) == 5);
	CHECK(move_to(playback, GO_TO, 2) == 4); // The next one comes.
	playback->stop();

	const Ref<AudioStreamPlaybackPlaylist> chosen = playlist->instantiate_playback();
	chosen->set_start_track(2);
	chosen->start();
	CHECK(chosen->get_current_index() == 4);
	chosen->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-25: a list without a move sounds as before") {
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.5, true);
	playlist->set_fade_time(0.2f);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	playback->start();
	const Vector<AudioFrame> frames = mix_seconds(playback, 1.3);
	CHECK(is_loud(frames, 0.49, 1.0, 0.0));
	CHECK(is_loud(frames, 0.6, 0.5, 1.0));
	CHECK(is_loud(frames, 0.75, 0.0, 1.0));
	CHECK(is_loud(frames, 1.1, 1.0, 0.5));

	// Moves that lead nowhere do not change a single sample.
	const Ref<AudioStreamPlaybackPlaylist> moved = playlist->instantiate_playback();
	moved->start();
	moved->move_track(STEP, 0);
	moved->move_track(GO_TO, 0);
	const Vector<AudioFrame> moved_frames = mix_seconds(moved, 1.3);
	int different = 0;
	for (int i = 0; i < frames.size(); i++) {
		different += frames[i].left != moved_frames[i].left || frames[i].right != moved_frames[i].right ? 1 : 0;
	}
	CHECK(different == 0);
	playback->stop();
	moved->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-26: a restart plays the same track from its start") {
	const Ref<AudioStreamPlaybackPlaylist> playback = make_loud_playlist(2.0, true)->instantiate_playback();
	playback->start();
	mix_seconds(playback, 0.5);
	const uint32_t serial = get_serial(playback);
	playback->move_track(RESTART);
	const Vector<AudioFrame> frames = mix_seconds(playback, 0.11);
	CHECK(is_loud(frames, 0.005, 0.5, 0.0));
	CHECK(is_loud(frames, 0.02, 1.0, 0.0));
	CHECK(count_clicks(frames) == 0);
	CHECK(playback->get_current_index() == 0);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.1).epsilon(0.02));
	CHECK(playback->get_position_in_playlist() == doctest::Approx(0.1).epsilon(0.02));
	CHECK(get_serial(playback) == serial + 1);
	playback->stop();

	// The random order stays.
	const Ref<AudioStreamPlaybackPlaylist> shuffled = start_playlist(make_silent_playlist(6, true, true));
	const int first = shuffled->get_current_index();
	const int second = move_to(shuffled, STEP, 1);
	const int third = move_to(shuffled, STEP, 1);
	CHECK(move_to(shuffled, STEP, -1) == second);
	CHECK(move_to(shuffled, RESTART) == second);
	CHECK(move_to(shuffled, STEP, 1) == third);
	CHECK(move_to(shuffled, STEP, -2) == first);
	shuffled->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-27: finishing a track goes on as at its end") {
	const Ref<AudioStreamPlaylist> playlist = make_silent_playlist(2, true);
	playlist->set_fade_time(0.1f);
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(playlist);
	CHECK(move_to(playback, FINISH) == 1);
	CHECK(move_to(playback, FINISH) == 0);
	CHECK(playback->get_loop_count() == 1);
	playlist->set_loop(false);
	CHECK(move_to(playback, FINISH) == 1);
	playback->move_track(FINISH);
	mix_seconds(playback, 0.15);
	CHECK_FALSE(playback->is_playing());

	// The only track of a list starts again.
	const Ref<AudioStreamPlaybackPlaylist> single = start_playlist(make_silent_playlist(1, true));
	const uint32_t serial = get_serial(single);
	CHECK(move_to(single, FINISH) == 0);
	CHECK(get_serial(single) == serial + 1);
	CHECK(single->get_position_in_stream() == doctest::Approx(0.04).epsilon(0.02));
	single->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-31, REQ-34, REQ-36: a track repeats at its end") {
	bool loop = true;
	SUBCASE("The list repeats too") {}
	SUBCASE("The list does not repeat") {
		loop = false;
	}
	const Ref<AudioStreamPlaylist> playlist = make_loud_playlist(0.2, loop);
	playlist->set_fade_time(0.1f);
	const Ref<AudioStreamPlaybackPlaylist> playback = playlist->instantiate_playback();
	playback->set_track_transitions(make_table(2, make_track_transition(AudioStreamTransition::MODE_CROSSFADE, 0.1f, 0.1f)));
	playback->start(0.21); // The last track.
	mix_seconds(playback, 0.04);
	playlist->set_loop_track(true); // Counts at the end of this track.
	const uint32_t serial = get_serial(playback);
	const Vector<AudioFrame> frames = mix_seconds(playback, 0.5);
	CHECK(is_loud(frames, 0.14, 0.0, 1.0));
	CHECK(is_loud(frames, 0.16, 0.0, 1.0));
	CHECK(is_loud(frames, 0.4, 0.0, 1.0));
	CHECK(playback->get_current_index() == 1);
	CHECK(get_serial(playback) == serial + 2);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.15).epsilon(0.02));

	playlist->set_loop_track(false);
	mix_seconds(playback, 0.1);
	CHECK(playback->is_playing() == loop);
	CHECK(playback->get_current_index() == (loop ? 0 : -1));
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-32, REQ-33, REQ-35: moves while a track repeats") {
	const Ref<AudioStreamPlaylist> playlist = make_silent_playlist(4, true, true, 0.2);
	playlist->set_fade_time(0.0f);
	playlist->set_loop_track(true);
	const Ref<AudioStreamPlaybackPlaylist> playback = start_playlist(playlist);
	const int first = playback->get_current_index();
	const int second = move_to(playback, STEP, 1);
	CHECK(second != first);
	mix_seconds(playback, 0.5);
	CHECK(playback->get_current_index() == second); // The new track repeats, and the round stays.
	const uint32_t serial = get_serial(playback);
	CHECK(move_to(playback, FINISH) == second);
	CHECK(get_serial(playback) == serial + 1);
	CHECK(playback->get_position_in_stream() == doctest::Approx(0.04).epsilon(0.05));
	CHECK(move_to(playback, RESTART) == second);
	CHECK(get_serial(playback) == serial + 2);
	CHECK(move_to(playback, STEP, -1) == first);
	const int chosen = (first + 1) % 4;
	CHECK(move_to(playback, GO_TO, chosen) == chosen);
	mix_seconds(playback, 0.3);
	CHECK(playback->get_current_index() == chosen);
	playback->stop();
}

TEST_CASE("[Audio][AudioStreamPlaylist] REQ-37: repeating one track is off at first") {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	CHECK_FALSE(playlist->has_loop_track());
	playlist->set("loop_track", true);
	CHECK(playlist->has_loop_track());
	CHECK(playlist->get("loop_track") == Variant(true));
	CHECK(playlist->has_loop());
}

} // namespace TestAudioStreamPlaylist
