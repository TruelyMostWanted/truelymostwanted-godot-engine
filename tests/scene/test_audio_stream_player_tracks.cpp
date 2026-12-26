/**************************************************************************/
/*  test_audio_stream_player_tracks.cpp                                   */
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

TEST_FORCE_LINK(test_audio_stream_player_tracks)

#include "modules/modules_enabled.gen.h" // For interactive_music.

#ifdef MODULE_INTERACTIVE_MUSIC_ENABLED

#include "core/object/callable_mp.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/signal_watcher.h"

#include "modules/interactive_music/audio_stream_playlist.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

namespace TestAudioStreamPlayerTracks {

using TestAudioSpeakerMixer::SpeakerMixer;

constexpr double TRACK_SECONDS = 2.0;

static Ref<AudioStreamWAV> make_track() {
	// Silent 16-bit mono WAV; the tests check which track plays, not its sound.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(false);
	Vector<uint8_t> data;
	data.resize_initialized(int(TRACK_SECONDS * 44100.0) * 2);
	wav->set_data(data);
	return wav;
}

static Ref<AudioStreamPlaylist> make_playlist(int p_tracks, bool p_loop = true) {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_loop(p_loop);
	playlist->set_fade_time(0.1f);
	for (int i = 0; i < p_tracks; i++) {
		playlist->add_stream(make_track());
	}
	return playlist;
}

template <typename T>
static T *add_player(const Ref<AudioStream> &p_stream) {
	T *player = memnew(T);
	player->set_stream(p_stream);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

// Mixes on the test thread, so no test waits for real time. The nodes get a physics frame before and a frame after each block.
static void run(SpeakerMixer &r_mixer, double p_seconds = 0.05) {
	const double block_seconds = TestAudioSpeakerMixer::BLOCK / 44100.0;
	for (double mixed = 0.0; mixed < p_seconds; mixed += block_seconds) {
		SceneTree::get_singleton()->physics_process(block_seconds);
		r_mixer.mix_block();
		SceneTree::get_singleton()->process(block_seconds);
	}
}

// The indices of `track_changed`, in the order of the calls.
struct TrackRecorder {
	static inline Vector<int> indices;

	static void track_changed(int p_index, const Ref<AudioStream> &p_stream) {
		indices.push_back(p_index);
	}
	static bool take(const Vector<int> &p_expected) {
		const bool same = indices == p_expected;
		indices.clear();
		return same;
	}

	TrackRecorder(Node *p_player) {
		indices.clear();
		p_player->connect("track_changed", callable_mp_static(&TrackRecorder::track_changed));
	}
};

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		// `ERR_PRINT()` has only the first text.
		static_cast<ErrorRecorder *>(p_self)->texts.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
	}
	// True if exactly this error came since the last call.
	bool take(const String &p_expected) {
		const bool same = texts.size() == 1 && texts[0] == p_expected;
		texts.clear();
		return same;
	}

	ErrorRecorder() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

template <typename T>
static void check_moves() {
	SpeakerMixer mixer;
	const Ref<AudioStreamPlaylist> playlist = make_playlist(4);
	T *player = add_player<T>(playlist);
	const TrackRecorder recorder(player);
	player->set_volume_db(-6.0f);

	// If nothing plays, next starts with the first track, whatever the amount is.
	player->play_next_track(3);
	CHECK(player->is_playing());
	run(mixer);
	CHECK(player->get_current_track_index() == 0);
	CHECK(recorder.take({ 0 }));

	player->play_next_track();
	run(mixer);
	CHECK(player->get_current_track_index() == 1);
	CHECK(player->get_current_track_stream() == playlist->get_list_stream(1));
	CHECK(player->get_track_position() < 0.1);
	CHECK(player->get_position_in_playlist() >= TRACK_SECONDS);
	CHECK(player->get_position_in_playlist() < TRACK_SECONDS + 0.1);
	CHECK(recorder.take({ 1 }));

	player->play_next_track(2);
	run(mixer);
	CHECK(recorder.take({ 3 }));
	player->play_previous_track();
	run(mixer);
	CHECK(recorder.take({ 2 }));
	player->play_previous_track(2);
	run(mixer);
	CHECK(recorder.take({ 0 }));
	player->play_track(2);
	run(mixer, 0.5);
	CHECK(recorder.take({ 2 }));

	CHECK(player->get_track_position() > 0.4);
	player->restart_track();
	run(mixer);
	CHECK(player->get_track_position() < 0.1);
	CHECK(recorder.take({ 2 })); // The same index again.
	player->finish_track();
	run(mixer);
	CHECK(recorder.take({ 3 }));

	CHECK(player->get_volume_db() == doctest::Approx(-6.0));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-1, REQ-2, REQ-3, REQ-21, REQ-22: moves through a playlist") {
	check_moves<AudioStreamPlayer>();
}

template <typename T>
static void check_start() {
	SpeakerMixer mixer;
	T *player = add_player<T>(make_playlist(4));

	SUBCASE("REQ-15: next") {
		player->play_next_track();
		run(mixer);
		CHECK(player->get_current_track_index() == 0);
	}
	SUBCASE("REQ-15: previous") {
		player->play_previous_track();
		run(mixer);
		CHECK(player->get_current_track_index() == 0);
	}
	SUBCASE("REQ-15: a number, only for this start") {
		player->play_track(2);
		run(mixer);
		CHECK(player->get_current_track_index() == 2);
		player->stop();
		player->play();
		run(mixer);
		CHECK(player->get_current_track_index() == 0);
	}
	SUBCASE("REQ-28: start again") {
		player->restart_track();
		run(mixer);
		CHECK(player->get_current_track_index() == 0);
	}
	SUBCASE("REQ-28: finish") {
		player->finish_track();
		run(mixer);
		CHECK(player->get_current_track_index() == 0);
	}
	SUBCASE("REQ-15: calls before the first sound count") {
		const TrackRecorder recorder(player);
		player->play();
		player->play_next_track();
		player->play_next_track();
		// Frames before the first block of sound: the first track is not reported, because it is never heard.
		SceneTree::get_singleton()->physics_process(0.01);
		SceneTree::get_singleton()->process(0.01);
		run(mixer);
		CHECK(player->get_current_track_index() == 2);
		CHECK(recorder.take({ 2 }));
	}

	CHECK(player->is_playing());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-15, REQ-28: if nothing plays, each call starts the playlist") {
	check_start<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer2D] REQ-1, REQ-2, REQ-3, REQ-21, REQ-22: moves through a playlist") {
	check_moves<AudioStreamPlayer2D>();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer2D] REQ-15, REQ-28: if nothing plays, each call starts the playlist") {
	check_start<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] REQ-1, REQ-2, REQ-3, REQ-21, REQ-22: moves through a playlist") {
	check_moves<AudioStreamPlayer3D>();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] REQ-15, REQ-28: if nothing plays, each call starts the playlist") {
	check_start<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-15: a playlist that has just ended starts again") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(1, false));
	player->play();
	run(mixer);
	player->finish_track();
	for (int i = 0; i < 30; i++) {
		mixer.mix_block(); // Without a frame, so the player still holds the playback that has ended.
	}
	REQUIRE_FALSE(player->is_playing());
	player->play_next_track();
	CHECK(player->is_playing());
	run(mixer);
	CHECK(player->get_current_track_index() == 0);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-15: a playlist that has just ended does not stop a waiting transition_to()") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(1, false));
	player->play();
	run(mixer);
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
	transition->set_fade_out_duration(1.0f);
	const Ref<AudioStream> next = make_track();
	player->transition_to(next, transition);
	player->finish_track();
	for (int i = 0; i < 30; i++) {
		mixer.mix_block(); // Without a frame, as above.
	}
	REQUIRE(player->get_stream() != next);
	REQUIRE_FALSE(player->get_stream_playback()->is_playing());

	player->play_next_track();
	run(mixer);
	CHECK(player->get_stream() == next);
	CHECK(player->is_playing());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-16: in a pause the calls count, the track comes after it") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(4));
	player->play();
	run(mixer);
	player->set_stream_paused(true);
	run(mixer);
	const TrackRecorder recorder(player);

	player->play_next_track();
	player->play_next_track();
	run(mixer);
	CHECK(player->get_stream_paused());
	CHECK(player->get_current_track_index() == 0);
	CHECK(recorder.take({}));

	player->set_stream_paused(false);
	run(mixer);
	CHECK(player->get_current_track_index() == 2);
	CHECK(recorder.take({ 2 }));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-16: a call right after the pause waits too") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(4));
	player->play();
	SUBCASE("The first track was heard") {
		run(mixer);
	}
	SUBCASE("Nothing was heard yet") {
	}
	player->set_stream_paused(true); // One more block is mixed to fade out.
	player->play_next_track();
	const TrackRecorder recorder(player);
	run(mixer);
	CHECK(player->get_current_track_index() == 0);
	CHECK_FALSE(recorder.indices.has(1));

	player->set_stream_paused(false);
	run(mixer);
	CHECK(player->get_current_track_index() == 1);
	CHECK(recorder.indices.has(1));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-17: wrong input gives one error and changes nothing") {
	SpeakerMixer mixer;
	const Ref<AudioStreamPlaylist> playlist = make_playlist(4);
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(playlist);
	player->play();
	run(mixer);
	player->play_next_track();
	run(mixer);
	ErrorRecorder errors;

	SUBCASE("A wrong number") {
		player->play_track(7);
		CHECK(errors.take("Track 7 is not in the playlist, it has 4 tracks."));
		player->play_track(-1);
		CHECK(errors.take("Track -1 is not in the playlist, it has 4 tracks."));
		player->play_next_track(-1);
		CHECK(errors.take("The amount must not be negative."));
		player->play_previous_track(-1);
		CHECK(errors.take("The amount must not be negative."));
	}
	SUBCASE("An amount of 0 is no error") {
		player->play_next_track(0);
		player->play_previous_track(0);
		CHECK(errors.texts.is_empty());
	}
	SUBCASE("A track that cannot play") {
		playlist->set_list_stream(2, Ref<AudioStream>());
		player->play_track(2);
		CHECK(errors.take("Track 2 of the playlist cannot play. The next one comes."));
		run(mixer);
		CHECK(player->get_current_track_index() == 3);
		player->play_track(1);
	}
	run(mixer);
	CHECK(errors.texts.is_empty());
	CHECK(player->get_current_track_index() == 1);

	SUBCASE("No playlist, an empty one, or one that cannot play") {
		player->stop();
		player->play_next_track(0);
		CHECK_FALSE(player->is_playing());

		player->set_stream(Ref<AudioStream>());
		player->play_next_track();
		CHECK(errors.take("The stream is no AudioStreamPlaylist."));
		player->set_stream(make_track());
		player->finish_track();
		CHECK(errors.take("The stream is no AudioStreamPlaylist."));

		player->set_stream(make_playlist(0));
		player->play_track(0);
		CHECK(errors.take("Track 0 is not in the playlist, it has 0 tracks."));
		player->restart_track();
		CHECK(errors.take("The playlist has no track that can play."));

		const Ref<AudioStreamPlaylist> silent = make_playlist(1);
		silent->set_list_stream(0, Ref<AudioStream>());
		player->set_stream(silent);
		player->play_track(0);
		CHECK(errors.take("The playlist has no track that can play."));
		CHECK_FALSE(player->is_playing());
	}
	SUBCASE("Outside the scene tree") {
		player->get_parent()->remove_child(player);
		player->play_next_track();
		CHECK(errors.take("Cannot change the track outside the scene tree."));
	}

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-19: two players with the same playlist stand at different tracks") {
	SpeakerMixer mixer;
	const Ref<AudioStreamPlaylist> playlist = make_playlist(4);
	AudioStreamPlayer *kitchen = add_player<AudioStreamPlayer>(playlist);
	AudioStreamPlayer *garage = add_player<AudioStreamPlayer>(playlist);
	kitchen->play();
	garage->play();
	run(mixer);
	kitchen->play_next_track();
	garage->play_track(3);
	run(mixer);
	CHECK(kitchen->get_current_track_index() == 1);
	CHECK(garage->get_current_track_index() == 3);
	memdelete(kitchen);
	memdelete(garage);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-20: of several playbacks, the one that was started last moves") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(4));
	player->set_max_polyphony(2);
	player->play();
	const Ref<AudioStreamPlayback> first = player->get_stream_playback();
	player->play();
	run(mixer);
	player->play_track(2);
	run(mixer);
	CHECK(player->get_current_track_index() == 2);
	AudioStreamPlayback::TrackInfo info;
	REQUIRE(first->get_track_info(info));
	CHECK(info.index == 0);
	CHECK(AudioServer::get_singleton()->is_playback_active(first));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-22: a fade of the player goes on during a move") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(4));
	player->fade_in(10.0f);
	run(mixer, 0.5);
	const float gain = player->get_fade_gain();
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");
	SIGNAL_WATCH(player, "playing_changed");

	player->play_next_track();
	run(mixer, 0.5);
	CHECK(player->get_current_track_index() == 1);
	CHECK(player->is_fading());
	CHECK(player->get_fade_gain() > gain);
	CHECK(player->get_fade_gain() < 0.2f);
	SIGNAL_CHECK_FALSE("stream_changed");
	SIGNAL_CHECK_FALSE("fade_finished");
	SIGNAL_CHECK_FALSE("playing_changed");

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] REQ-21: forward from the last track ends the playlist, and the script hears it") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(2, false));
	player->play_track(1);
	run(mixer);
	SIGNAL_WATCH(player, "finished");
	player->play_next_track();
	run(mixer);
	SIGNAL_CHECK_FALSE("finished"); // Still fades out.
	run(mixer, 0.3);
	Array emissions;
	emissions.push_back(Array()); // `Array({ Array() })` would be an empty array.
	SIGNAL_CHECK("finished", emissions);
	CHECK_FALSE(player->is_playing());
	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
}

} // namespace TestAudioStreamPlayerTracks

#endif // MODULE_INTERACTIVE_MUSIC_ENABLED
