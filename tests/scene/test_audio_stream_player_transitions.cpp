/**************************************************************************/
/*  test_audio_stream_player_transitions.cpp                              */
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

TEST_FORCE_LINK(test_audio_stream_player_transitions)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/safe_refcount.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_transitions.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For interactive_music.

#ifdef MODULE_INTERACTIVE_MUSIC_ENABLED
#include "modules/interactive_music/audio_stream_playlist.h"
#endif // MODULE_INTERACTIVE_MUSIC_ENABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED

namespace TestAudioStreamPlayerTransitions {

using TestAudioSpeakerMixer::SpeakerMixer;

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorText *>(p_self)->texts.push_back(String::utf8(p_message));
	}

	ErrorText() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorText() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static Ref<AudioStreamWAV> make_wav(double p_seconds) {
	// Silent 16-bit mono WAV; the tests check state and gains, not sound.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(false);
	Vector<uint8_t> data;
	data.resize(MAX(2, int(p_seconds * 44100.0) * 2));
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	return wav;
}

static Ref<AudioStreamTransition> make_transition(AudioStreamTransition::Mode p_mode, float p_fade_out = 1.0f, float p_fade_in = 1.0f, AudioMixerServer::FadeCurve p_curve = AudioMixerServer::FADE_CURVE_LINEAR) {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(p_mode);
	transition->set_fade_out_duration(p_fade_out);
	transition->set_fade_in_duration(p_fade_in);
	transition->set_curve(p_curve);
	return transition;
}

template <typename T>
static T *make_player(const Ref<AudioStream> &p_stream) {
	T *player = memnew(T);
	player->set_stream(p_stream);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

static void frame(double p_delta) {
	SceneTree::get_singleton()->process(p_delta);
}

static bool is_active(const Ref<AudioStreamPlayback> &p_playback) {
	return AudioServer::get_singleton()->is_playback_active(p_playback);
}

static bool is_paused(const Ref<AudioStreamPlayback> &p_playback) {
	return AudioServer::get_singleton()->is_playback_paused(p_playback);
}

// Mixes on the test thread, so no test waits for real time.
static bool mix_to_end(SpeakerMixer &r_mixer, const Ref<AudioStreamPlayback> &p_playback) {
	for (int i = 0; i < 100 && is_active(p_playback); i++) {
		r_mixer.mix_block();
	}
	return !is_active(p_playback);
}

static Array one_emission(const Array &p_args = Array()) {
	Array emissions;
	emissions.push_back(p_args);
	return emissions;
}

static Array one_stream(const Ref<AudioStream> &p_stream) {
	Array args;
	args.push_back(p_stream);
	return one_emission(args);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a cut stops the old stream and starts the new one at full volume (REQ-2, REQ-6, REQ-16)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");
	SIGNAL_WATCH(player, "playing_changed");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_CUT));
	CHECK(player->get_stream() == fight);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK(player->is_playing());
	CHECK_FALSE(is_active(calm_playback));
	CHECK(is_active(player->get_stream_playback()));
	SIGNAL_CHECK("stream_changed", one_stream(fight));

	frame(0.01);
	SIGNAL_CHECK("fade_finished", one_emission()); // Also after a cut.
	SIGNAL_CHECK_FALSE("playing_changed");
	CHECK_FALSE(player->is_fading());

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: without a transition it is a crossfade of one second with equal loudness (REQ-3, REQ-7, REQ-8, moment 1)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");
	SIGNAL_WATCH(player, "playing_changed");

	player->transition_to(fight);
	CHECK(player->get_stream() == fight);
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	SIGNAL_CHECK("stream_changed", one_stream(fight));

	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(Math::sin(Math::PI * 0.25)).epsilon(0.001));
	CHECK(is_active(calm_playback)); // Both play.
	CHECK(is_active(player->get_stream_playback()));
	CHECK(player->is_fading());
	SIGNAL_CHECK_FALSE("fade_finished");

	frame(0.4);
	SIGNAL_CHECK_FALSE("fade_finished"); // 0.9 of 1 second.
	frame(0.2);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK_FALSE(is_active(calm_playback));
	CHECK_FALSE(player->is_fading());
	CHECK(player->is_playing());
	SIGNAL_CHECK("fade_finished", one_emission());
	SIGNAL_CHECK_FALSE("playing_changed");

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: the curve and the two times come from the transition, copied at the call (REQ-3, REQ-8)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();

	Ref<AudioStreamTransition> transition = make_transition(AudioStreamTransition::MODE_CROSSFADE, 0.5f, 2.0f, AudioMixerServer::FADE_CURVE_EASE_IN);
	player->transition_to(fight, transition);
	transition->set_fade_in_duration(10.0f); // Counts for the next change.
	frame(0.4);
	CHECK(is_active(calm_playback));
	frame(0.2);
	CHECK_FALSE(is_active(calm_playback)); // The fade out takes 0.5 seconds.
	CHECK(player->is_fading());
	frame(0.4);
	CHECK(player->get_fade_gain() == doctest::Approx(0.25)); // Half of 2 seconds, ease in.
	frame(1.1);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK_FALSE(player->is_fading());

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: fade out and in never plays both together (REQ-4, REQ-16, REQ-25)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");
	SIGNAL_WATCH(player, "playing_changed");
	SIGNAL_WATCH(player, "finished");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.5f, 1.0f));
	CHECK(player->get_stream() == calm); // Changes when the new stream starts.
	CHECK(player->is_fading());
	frame(0.25);
	CHECK(player->get_stream_playback() == calm_playback);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	CHECK(player->is_playing());
	SIGNAL_CHECK_FALSE("stream_changed");

	frame(0.3);
	CHECK_FALSE(is_active(calm_playback));
	CHECK(player->get_stream() == fight);
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	CHECK(player->is_playing());
	CHECK(player->is_fading());
	SIGNAL_CHECK("stream_changed", one_stream(fight));
	SIGNAL_CHECK_FALSE("fade_finished"); // Not for the silence in between.

	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	frame(0.6);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK_FALSE(player->is_fading());
	SIGNAL_CHECK("fade_finished", one_emission());
	SIGNAL_CHECK_FALSE("playing_changed");
	SIGNAL_CHECK_FALSE("finished");

	// With a fade in of 0 the first hit comes at full volume.
	player->transition_to(calm, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.5f, 0.0f));
	frame(0.6);
	CHECK(player->get_stream() == calm);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	frame(0.01);
	SIGNAL_CHECK("fade_finished", one_emission());

	// With a fade out of 0 the new one starts at once.
	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 0.0f, 1.0f));
	CHECK(player->get_stream() == fight);
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: the same stream again goes on (REQ-9, moment 3)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");

	// It plays at full volume: nothing changes and no signal comes.
	player->transition_to(calm, linear);
	CHECK(player->get_stream_playback() == calm_playback);
	CHECK_FALSE(player->is_fading());
	frame(0.01);
	SIGNAL_CHECK_FALSE("stream_changed");
	SIGNAL_CHECK_FALSE("fade_finished");

	// It fades in: the second call does not start the fade again.
	player->transition_to(fight, linear);
	const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
	frame(0.5);
	player->transition_to(fight, linear);
	CHECK(player->get_stream_playback() == fight_playback);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	SIGNAL_CHECK("stream_changed", one_stream(fight));
	frame(0.6);
	CHECK_FALSE(player->is_fading());
	SIGNAL_CHECK("fade_finished", one_emission());

	// It waits: the fade out does not start again.
	player->transition_to(calm, out_in);
	frame(0.5);
	player->transition_to(calm, out_in);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	frame(0.6);
	CHECK(player->get_stream() == calm);
	SIGNAL_CHECK("stream_changed", one_stream(calm));

	// It was fading out to silence: it gets loud again where it is.
	frame(1.1);
	SIGNAL_DISCARD("fade_finished");
	const Ref<AudioStreamPlayback> again = player->get_stream_playback();
	player->fade_out(1.0f);
	frame(0.5);
	player->transition_to(calm, linear);
	CHECK(player->get_stream_playback() == again);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	frame(1.1);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK(player->is_playing());
	SIGNAL_CHECK("fade_finished", one_emission());
	SIGNAL_CHECK_FALSE("stream_changed");

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a third stream starts, all others get quiet from their volume (REQ-10, moment 5)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	Ref<AudioStreamWAV> boss = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);

	player->transition_to(fight, linear);
	frame(0.5);
	const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
	player->transition_to(boss, linear);
	const Ref<AudioStreamPlayback> boss_playback = player->get_stream_playback();
	CHECK(player->get_stream() == boss);
	frame(0.6);
	CHECK(is_active(calm_playback)); // Follows the new transition: 1 second from now.
	CHECK(is_active(fight_playback));
	frame(0.5);
	CHECK_FALSE(is_active(calm_playback));
	CHECK_FALSE(is_active(fight_playback));
	CHECK(is_active(boss_playback));
	CHECK_FALSE(player->is_fading());
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));

	// While a stream waits, the third one takes its place. The waiting one never starts.
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);
	player->transition_to(calm, out_in);
	frame(0.5);
	SIGNAL_WATCH(player, "stream_changed");
	player->transition_to(fight, out_in);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.25));
	CHECK(player->get_stream() == boss);
	frame(0.6);
	CHECK_FALSE(is_active(boss_playback));
	SIGNAL_CHECK("stream_changed", one_stream(fight));
	SIGNAL_UNWATCH(player, "stream_changed");

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: turned around, a stream that can be heard goes on where it is (REQ-8, REQ-10, REQ-11, moment 2)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);

	SUBCASE("Crossfade, from the volume that is heard") {
		player->transition_to(fight); // Equal power.
		frame(0.3);
		const float fight_gain = player->get_fade_gain();
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		SIGNAL_WATCH(player, "stream_changed");
		SIGNAL_WATCH(player, "fade_finished");
		player->transition_to(calm, linear);
		const float calm_gain = player->get_fade_gain();
		CHECK(player->get_stream() == calm);
		CHECK(player->get_stream_playback() == calm_playback);
		CHECK(fight_gain * fight_gain + calm_gain * calm_gain == doctest::Approx(1.0).epsilon(0.001));
		SIGNAL_CHECK("stream_changed", one_stream(calm));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(calm_gain + (1.0f - calm_gain) * 0.5f));
		CHECK(is_active(fight_playback));
		frame(0.6);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK(is_active(calm_playback));
		CHECK_FALSE(is_active(fight_playback));
		SIGNAL_CHECK("fade_finished", one_emission());
		SIGNAL_UNWATCH(player, "stream_changed");
		SIGNAL_UNWATCH(player, "fade_finished");
	}

	SUBCASE("Cut") {
		player->transition_to(fight, linear);
		frame(0.5);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		player->transition_to(calm, make_transition(AudioStreamTransition::MODE_CUT));
		CHECK(player->get_stream_playback() == calm_playback);
		CHECK_FALSE(is_active(fight_playback));
		frame(0.01);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK_FALSE(player->is_fading());
	}

	SUBCASE("Fade out and in: all others get silent first") {
		player->transition_to(fight, linear);
		frame(0.5);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		player->transition_to(calm, out_in);
		CHECK(player->get_stream() == fight);
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.25));
		CHECK(is_active(calm_playback));
		frame(0.6);
		CHECK_FALSE(is_active(fight_playback));
		CHECK(player->get_stream() == calm);
		CHECK(player->get_stream_playback() == calm_playback);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.75));
	}

	SUBCASE("While the new stream waits, it never starts") {
		SIGNAL_WATCH(player, "stream_changed");
		SIGNAL_WATCH(player, "fade_finished");
		player->transition_to(fight, out_in);
		frame(0.5);
		player->transition_to(calm, out_in);
		CHECK(player->get_stream_playback() == calm_playback);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.75));
		frame(0.6);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK_FALSE(player->is_fading());
		SIGNAL_CHECK_FALSE("stream_changed");
		SIGNAL_CHECK("fade_finished", one_emission());
		SIGNAL_UNWATCH(player, "stream_changed");
		SIGNAL_UNWATCH(player, "fade_finished");
	}

	SUBCASE("If it is silent already, it starts again") {
		player->transition_to(fight, linear);
		frame(1.1);
		player->transition_to(calm, linear);
		CHECK(player->get_stream_playback() != calm_playback);
		CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	}

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a pause holds both streams and the change (REQ-12, REQ-37, moment 4)") {
	SpeakerMixer mixer;
	Ref<AudioStreamWAV> calm = make_wav(60.0);
	Ref<AudioStreamWAV> fight = make_wav(60.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);

	SUBCASE("Paused game, crossfade") {
		player->transition_to(fight, linear);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		frame(0.5);
		mixer.mix_block();
		SceneTree::get_singleton()->set_pause(true);
		CHECK(is_paused(calm_playback));
		CHECK(is_paused(fight_playback));
		mixer.mix_block(); // The last block fades out.
		const double calm_position = calm_playback->get_playback_position();
		const double fight_position = fight_playback->get_playback_position();
		CHECK(calm_position > 0.0);
		CHECK(fight_position > 0.0);
		for (int i = 0; i < 10; i++) {
			mixer.mix_block();
		}
		frame(5.0);
		CHECK(calm_playback->get_playback_position() == doctest::Approx(calm_position));
		CHECK(fight_playback->get_playback_position() == doctest::Approx(fight_position));
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));

		SceneTree::get_singleton()->set_pause(false);
		CHECK(is_active(calm_playback));
		CHECK(is_active(fight_playback));
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.6);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK_FALSE(is_active(calm_playback));
	}

	SUBCASE("Paused player, a stream waits") {
		player->transition_to(fight, out_in);
		frame(0.5);
		player->set_stream_paused(true);
		CHECK(player->get_stream_paused());
		CHECK_FALSE(player->is_playing());
		frame(5.0);
		CHECK(player->get_stream() == calm);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		player->set_stream_paused(false);
		CHECK(player->is_playing());
		frame(0.6);
		CHECK(player->get_stream() == fight);
		CHECK(player->is_playing());
	}

	SUBCASE("Paused player, a change that starts in the pause") {
		player->set_stream_paused(true);
		player->transition_to(fight, linear);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		CHECK(player->get_stream_paused());
		CHECK(is_paused(calm_playback));
		CHECK(is_paused(fight_playback));
		frame(5.0);
		CHECK(player->get_fade_gain() == doctest::Approx(0.0));
		CHECK(is_paused(calm_playback));
		player->set_stream_paused(false);
		CHECK(is_active(calm_playback));
		CHECK(is_active(fight_playback));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	}

	SUBCASE("A player that always runs plays on") {
		player->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		player->transition_to(fight, linear);
		SceneTree::get_singleton()->set_pause(true);
		CHECK(is_active(calm_playback));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		SceneTree::get_singleton()->set_pause(false);
	}

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: other calls end the change (REQ-13)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);

	SUBCASE("stop() during a crossfade") {
		player->transition_to(fight, linear);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		frame(0.5);
		player->stop();
		CHECK_FALSE(is_active(calm_playback));
		CHECK_FALSE(is_active(fight_playback));
		CHECK_FALSE(player->is_playing());
		CHECK_FALSE(player->is_fading());
	}

	SUBCASE("stop() while a stream waits") {
		player->transition_to(fight, out_in);
		frame(0.5);
		player->stop();
		frame(2.0);
		CHECK_FALSE(player->is_playing());
		CHECK_FALSE(player->is_fading());
		CHECK(player->get_stream() == calm);
	}

	SUBCASE("play() during a crossfade") {
		player->transition_to(fight, linear);
		frame(0.5);
		player->play();
		CHECK_FALSE(is_active(calm_playback));
		CHECK(player->get_stream() == fight);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK_FALSE(player->is_fading());
	}

	SUBCASE("play() while a stream waits") {
		player->transition_to(fight, out_in);
		frame(0.5);
		player->play();
		frame(2.0);
		CHECK(player->get_stream() == calm);
		CHECK(player->is_playing());
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	}

	SUBCASE("Another stream while a stream waits") {
		Ref<AudioStreamWAV> boss = make_wav(10.0);
		player->transition_to(fight, out_in);
		player->set_stream(boss);
		frame(2.0);
		CHECK(player->get_stream() == boss);
		CHECK_FALSE(player->is_playing());
	}

	SUBCASE("crossfade_to() while a stream waits") {
		Ref<AudioStreamWAV> boss = make_wav(10.0);
		player->transition_to(fight, out_in);
		player->crossfade_to(boss, 1.0f);
		frame(2.0);
		CHECK(player->get_stream() == boss);
		CHECK(player->is_playing());
	}

	SUBCASE("fade_in() while a stream waits") {
		player->transition_to(fight, out_in);
		frame(0.5);
		player->fade_in(1.0f);
		frame(2.0);
		CHECK(player->get_stream_playback() == calm_playback);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	}

	SUBCASE("fade_out() while a stream waits") {
		player->transition_to(fight, out_in);
		frame(0.5);
		player->fade_out(1.0f);
		frame(2.0);
		CHECK_FALSE(player->is_playing());
		CHECK(player->get_stream() == calm);
	}

	SUBCASE("seek() keeps the change") {
		player->transition_to(fight, linear);
		frame(0.5);
		player->seek(2.0f);
		CHECK(is_active(calm_playback));
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.6);
		CHECK_FALSE(is_active(calm_playback));
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));

		player->transition_to(calm, out_in);
		frame(0.5);
		player->seek(1.0f);
		CHECK(player->get_stream() == fight);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.6);
		CHECK(player->get_stream() == calm);
	}

	SUBCASE("A removed player is silent") {
		player->transition_to(fight, linear);
		const Ref<AudioStreamPlayback> fight_playback = player->get_stream_playback();
		frame(0.5);
		SceneTree::get_singleton()->get_root()->remove_child(player);
		CHECK_FALSE(is_active(calm_playback));
		CHECK_FALSE(is_active(fight_playback));
		SceneTree::get_singleton()->get_root()->add_child(player);
		CHECK(is_active(calm_playback));
		memdelete(player);
		player = nullptr;
		CHECK_FALSE(is_active(calm_playback));
		CHECK_FALSE(is_active(fight_playback));
	}

	if (player) {
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: the old stream ends early, the new one starts at once (REQ-14, REQ-25, moment 6)") {
	SpeakerMixer mixer;
	Ref<AudioStreamWAV> calm = make_wav(0.05);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "finished");
	SIGNAL_WATCH(player, "playing_changed");
	SIGNAL_WATCH(player, "stream_changed");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 100.0f, 1.0f));
	REQUIRE(mix_to_end(mixer, calm_playback));
	CHECK(player->is_playing()); // Also before the player has seen the end.
	frame(0.1);
	CHECK(player->get_stream() == fight);
	CHECK(player->is_playing());
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	SIGNAL_CHECK("stream_changed", one_stream(fight));
	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_CHECK_FALSE("playing_changed");

	SIGNAL_UNWATCH(player, "finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	SIGNAL_UNWATCH(player, "stream_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: an old stream that ends during a crossfade is let go at once (REQ-14, REQ-24)") {
	SpeakerMixer mixer;
	Ref<AudioStreamWAV> calm = make_wav(0.05);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_CROSSFADE, 100.0f, 0.5f));
	frame(0.6);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK(player->is_fading()); // The old stream still plays.
	REQUIRE(mix_to_end(mixer, calm_playback));
	frame(0.1);
	CHECK_FALSE(player->is_fading()); // Long before the end of its fade out.
	CHECK(player->is_playing());
	CHECK(player->get_stream() == fight);

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a new stream shorter than its fade in ends as always, and the old one stops too (REQ-10, REQ-16)") {
	SpeakerMixer mixer;
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(0.05);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "finished");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_CROSSFADE, 100.0f, 100.0f));
	REQUIRE(mix_to_end(mixer, player->get_stream_playback()));
	frame(0.1);
	CHECK_FALSE(is_active(calm_playback));
	CHECK_FALSE(player->is_playing());
	CHECK_FALSE(player->is_fading());
	SIGNAL_CHECK("finished", one_emission());

	SIGNAL_UNWATCH(player, "finished");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: if nothing plays, only the new stream fades in (REQ-15, REQ-16)") {
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(Ref<AudioStream>());
	SIGNAL_WATCH(player, "stream_changed");
	SIGNAL_WATCH(player, "fade_finished");
	SIGNAL_WATCH(player, "playing_changed");
	Array playing;
	playing.push_back(true);

	SUBCASE("Fade out and in does not wait") {
		player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 5.0f, 1.0f));
		CHECK(player->get_stream() == fight);
		CHECK(player->is_playing());
		CHECK(player->get_fade_gain() == doctest::Approx(0.0));
		SIGNAL_CHECK("stream_changed", one_stream(fight));
		SIGNAL_CHECK("playing_changed", one_emission(playing));
		frame(0.5);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		frame(0.6);
		SIGNAL_CHECK("fade_finished", one_emission());
	}

	SUBCASE("A cut starts at full volume") {
		player->transition_to(fight, make_transition(AudioStreamTransition::MODE_CUT));
		CHECK(player->is_playing());
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		frame(0.01);
		SIGNAL_CHECK("fade_finished", one_emission());
	}

	SUBCASE("The stream of the player starts too") {
		player->set_stream(fight);
		SIGNAL_DISCARD("stream_changed");
		player->transition_to(fight);
		CHECK(player->is_playing());
		SIGNAL_CHECK("stream_changed", one_stream(fight)); // It says that the new stream starts.
	}

	SIGNAL_UNWATCH(player, "stream_changed");
	SIGNAL_UNWATCH(player, "fade_finished");
	SIGNAL_UNWATCH(player, "playing_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: errors change nothing (REQ-20)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "stream_changed");
	{
		ErrorText error;
		player->transition_to(Ref<AudioStream>());
		REQUIRE_FALSE(error.texts.is_empty());
		CHECK(error.texts[error.texts.size() - 1] == "Cannot change to a null stream; use fade_out() to fade to silence.");
	}
	CHECK(player->get_stream_playback() == calm_playback);
	CHECK(player->is_playing());
	CHECK_FALSE(player->is_fading());

	// A change that runs goes on too.
	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN));
	frame(0.5);
	{
		ErrorText error;
		player->transition_to(Ref<AudioStream>());
	}
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	SIGNAL_CHECK_FALSE("stream_changed");
	frame(0.6);
	SIGNAL_CHECK("stream_changed", one_stream(fight));

	AudioStreamPlayer *outside = memnew(AudioStreamPlayer);
	outside->set_stream(calm);
	{
		ErrorText error;
		outside->transition_to(fight);
		REQUIRE_FALSE(error.texts.is_empty());
		CHECK(error.texts[error.texts.size() - 1] == "Cannot change the stream outside the scene tree.");
	}
	CHECK(outside->get_stream() == calm);
	CHECK_FALSE(outside->is_fading());
	memdelete(outside);

	SIGNAL_UNWATCH(player, "stream_changed");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Players without transition_to work as before (REQ-23)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	CHECK_FALSE(player->is_fading());
	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));

	// crossfade_to() starts the same stream again.
	player->crossfade_to(calm, 1.0f);
	CHECK(player->get_stream_playback() != calm_playback);
	CHECK(is_active(calm_playback));

	// play() lets its old stream fade out, seek() ends the old stream.
	player->play();
	CHECK(is_active(calm_playback));
	player->crossfade_to(fight, 1.0f);
	player->seek(1.0f);
	CHECK_FALSE(is_active(calm_playback));
	CHECK(player->is_playing());

	memdelete(player);
}

static void physics_frame(double p_delta) {
	SceneTree::get_singleton()->physics_process(p_delta);
}

// 2D and 3D start a stream in the next physics frame.
template <typename T>
static void check_player_at_a_place() {
	Ref<AudioStreamWAV> music = make_wav(60.0);
	Ref<AudioStreamWAV> news = make_wav(60.0);
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);
	T *radio = make_player<T>(music);
	radio->play();
	physics_frame(0.1);
	const Ref<AudioStreamPlayback> music_playback = radio->get_stream_playback();
	REQUIRE(is_active(music_playback));
	SIGNAL_WATCH(radio, "stream_changed");
	SIGNAL_WATCH(radio, "fade_finished");
	SIGNAL_WATCH(radio, "finished");

	// Crossfade. Two calls in the same frame start it once.
	radio->transition_to(news, linear);
	radio->transition_to(news, linear);
	CHECK(radio->is_playing());
	SIGNAL_CHECK("stream_changed", one_stream(news));
	const Ref<AudioStreamPlayback> news_playback = radio->get_stream_playback();
	physics_frame(0.5);
	CHECK(is_active(music_playback));
	CHECK(is_active(news_playback));
	CHECK(radio->get_fade_gain() == doctest::Approx(0.5));
	physics_frame(0.6);
	CHECK_FALSE(is_active(music_playback));
	CHECK(radio->get_fade_gain() == doctest::Approx(1.0));
	SIGNAL_CHECK("fade_finished", one_emission());

	// Turned around before the next physics frame: the new stream never starts.
	radio->transition_to(music, linear);
	const Ref<AudioStreamPlayback> dropped = radio->get_stream_playback();
	radio->transition_to(news, linear);
	CHECK(radio->get_stream_playback() == news_playback);
	physics_frame(0.1);
	CHECK_FALSE(is_active(dropped));
	CHECK(is_active(news_playback));
	physics_frame(1.1);
	CHECK_FALSE(radio->is_fading());
	SIGNAL_DISCARD("stream_changed");
	SIGNAL_DISCARD("fade_finished");

	// Fade out and in: the waiting stream starts one physics frame after the silence.
	radio->transition_to(music, out_in);
	physics_frame(1.1);
	CHECK_FALSE(is_active(news_playback));
	CHECK(radio->get_stream() == music);
	CHECK(radio->is_playing());
	physics_frame(0.5);
	CHECK(is_active(radio->get_stream_playback()));
	CHECK(radio->get_fade_gain() == doctest::Approx(0.5));

	// A pause before the first physics frame holds the stream that starts.
	radio->transition_to(news, linear);
	const Ref<AudioStreamPlayback> paused_playback = radio->get_stream_playback();
	radio->set_stream_paused(true);
	physics_frame(0.5);
	CHECK(is_paused(paused_playback));
	CHECK(radio->get_fade_gain() == doctest::Approx(0.0));
	radio->set_stream_paused(false);
	physics_frame(0.5);
	CHECK(is_active(paused_playback));
	CHECK(radio->get_fade_gain() == doctest::Approx(0.5));
	SIGNAL_CHECK_FALSE("finished");

	radio->stop();
	CHECK_FALSE(radio->is_playing());
	CHECK_FALSE(radio->is_fading());

	SIGNAL_UNWATCH(radio, "stream_changed");
	SIGNAL_UNWATCH(radio, "fade_finished");
	SIGNAL_UNWATCH(radio, "finished");
	memdelete(radio);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer2D] transition_to: works at a place (REQ-17)") {
	check_player_at_a_place<AudioStreamPlayer2D>();
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] transition_to: works at a place (REQ-17)") {
	check_player_at_a_place<AudioStreamPlayer3D>();
}

// How loud the highest tone is after the player has moved away. The filter of the distance makes it quieter still.
static Vector<float> get_peaks_far_away(bool p_transition) {
	SpeakerMixer mixer;
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->make_current();
	AudioStreamPlayer3D *player = memnew(AudioStreamPlayer3D);
	player->set_stream(memnew(TestAudioSpeakerMixer::HighStream));
	player->set_unit_size(2);
	player->set_attenuation_filter_db(-6);
	player->set_position(Vector3(0, 0, -2));
	SceneTree::get_singleton()->get_root()->add_child(player);
	player->play();
	mixer.settle();
	if (p_transition) {
		// So slow that the old stream stays at full volume here. The new one is silence.
		player->transition_to(make_wav(60.0), make_transition(AudioStreamTransition::MODE_CROSSFADE, 1000.0f, 1000.0f));
		mixer.settle();
	}
	player->set_position(Vector3(0, 0, -20));
	mixer.settle();
	mixer.settle();
	const Vector<float> peaks = mixer.get_peaks();
	memdelete(player);
	memdelete(camera);
	return peaks;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] transition_to: the old stream gets as dull as its place (REQ-17)") {
	const Vector<float> expected = get_peaks_far_away(false);
	const Vector<float> peaks = get_peaks_far_away(true);
	REQUIRE(expected.size() == peaks.size());
	for (int i = 0; i < expected.size(); i++) {
		CAPTURE(i);
		CHECK(expected[i] > 0.001f);
		CHECK(peaks[i] == doctest::Approx(expected[i]).epsilon(0.02));
	}
}
#endif // _3D_DISABLED

// Keeps what plays when the signal comes, then starts the next change.
template <typename T>
static void change_in_handler(T *p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition, Array r_playbacks) {
	r_playbacks.push_back(p_player->has_stream_playback() ? p_player->get_stream_playback() : Ref<AudioStreamPlayback>());
	p_player->transition_to(p_stream, p_transition);
}

// `p_frame` is the frame in which the player works. 2D and 3D start a stream one frame after the call.
template <typename T>
static void check_change_in_handler(void (*p_frame)(double), bool p_starts_at_once) {
	SpeakerMixer mixer;
	Ref<AudioStreamWAV> fight = make_wav(60.0);
	Ref<AudioStreamWAV> boss = make_wav(60.0);
	const Ref<AudioStreamTransition> linear = make_transition(AudioStreamTransition::MODE_CROSSFADE);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);
	Array playbacks;

	SUBCASE("During a change") {
		T *player = make_player<T>(make_wav(60.0));
		player->play();
		p_frame(0.1);
		SIGNAL_WATCH(player, "finished");
		const Callable handler = callable_mp_static(&change_in_handler<T>).bind(player, boss, linear, playbacks);
		bool is_fight_active = true;

		SUBCASE("fade_finished, after a crossfade") {
			player->connect("fade_finished", handler, Object::CONNECT_ONE_SHOT);
			player->transition_to(fight, linear);
		}
		SUBCASE("stream_changed, in a fade out and in") {
			player->connect("stream_changed", handler.unbind(1), Object::CONNECT_ONE_SHOT);
			player->transition_to(fight, out_in);
			is_fight_active = p_starts_at_once; // In 2D and 3D the handler comes before its start, so it never starts.
		}

		p_frame(1.1);
		REQUIRE(playbacks.size() == 1);
		const Ref<AudioStreamPlayback> fight_playback = playbacks[0];
		CHECK(player->is_playing());
		CHECK(player->get_stream() == boss);
		SIGNAL_CHECK_FALSE("finished");
		REQUIRE(player->has_stream_playback());
		const Ref<AudioStreamPlayback> boss_playback = player->get_stream_playback();
		CHECK(boss_playback != fight_playback);

		p_frame(0.5);
		CHECK(is_active(boss_playback));
		CHECK(is_active(fight_playback) == is_fight_active);
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		p_frame(0.6);
		CHECK(is_active(boss_playback));
		CHECK_FALSE(is_active(fight_playback));
		CHECK_FALSE(player->is_fading());
		SIGNAL_CHECK_FALSE("finished");

		SIGNAL_UNWATCH(player, "finished");
		memdelete(player);
	}

	SUBCASE("finished, the new stream fades in without a wait") {
		T *player = make_player<T>(make_wav(0.05));
		player->play();
		p_frame(0.01);
		REQUIRE(mix_to_end(mixer, player->get_stream_playback()));
		SIGNAL_WATCH(player, "finished");
		player->connect("finished", callable_mp_static(&change_in_handler<T>).bind(player, boss, out_in, playbacks), Object::CONNECT_ONE_SHOT);

		p_frame(0.1);
		REQUIRE(playbacks.size() == 1);
		CHECK(player->is_playing());
		CHECK(player->get_stream() == boss);
		CHECK(player->get_fade_gain() == doctest::Approx(0.0));
		SIGNAL_CHECK("finished", one_emission()); // Only for the old stream.
		REQUIRE(player->has_stream_playback());

		p_frame(0.5);
		CHECK(is_active(player->get_stream_playback()));
		CHECK(player->get_fade_gain() == doctest::Approx(0.5));
		p_frame(0.6);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		CHECK_FALSE(player->is_fading());
		SIGNAL_CHECK_FALSE("finished");

		SIGNAL_UNWATCH(player, "finished");
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a signal handler starts the next change (REQ-10, REQ-15, REQ-16)") {
	check_change_in_handler<AudioStreamPlayer>(frame, true);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer2D] transition_to: a signal handler starts the next change (REQ-10, REQ-15, REQ-16, REQ-17)") {
	check_change_in_handler<AudioStreamPlayer2D>(physics_frame, false);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] transition_to: a signal handler starts the next change (REQ-10, REQ-15, REQ-16, REQ-17)") {
	check_change_in_handler<AudioStreamPlayer3D>(physics_frame, false);
}
#endif // _3D_DISABLED

// Paths of streams that only exist in these tests.
static const char *CALM = "res://audio_stream_player_transitions/calm.wav";
static const char *FIGHT = "res://audio_stream_player_transitions/fight.wav";
static const char *BOSS = "res://audio_stream_player_transitions/boss.wav";

static Ref<AudioStreamWAV> make_song(const String &p_path) {
	Ref<AudioStreamWAV> song = make_wav(60.0);
	song->set_path(p_path, true); // The audio server can still hold the song of the subcase before.
	return song;
}

static Ref<AudioStreamTransition> crossfade(float p_seconds) {
	return make_transition(AudioStreamTransition::MODE_CROSSFADE, p_seconds, p_seconds);
}

static void add_rule(const Ref<AudioStreamTransitions> &p_list, const String &p_from, const String &p_to, float p_seconds) {
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(p_from);
	rule->set_to_path(p_to);
	rule->set_transition(crossfade(p_seconds));
	p_list->add_rule(rule);
}

static Ref<AudioStreamTransitions> make_list(float p_default_seconds = 0.0f) {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	if (p_default_seconds > 0.0f) {
		list->set_default_transition(crossfade(p_default_seconds));
	}
	return list;
}

static String save_list(const Ref<Resource> &p_list, const String &p_name) {
	const String path = TestUtils::get_temp_path("audio_stream_player_transitions_" + p_name + ".tres");
	REQUIRE(ResourceSaver::save(p_list, path) == OK);
	return path;
}

// Sets the project setting while it lives.
struct ProjectListSetting {
	const String before = GLOBAL_GET("audio/transitions/default_list");

	void set(const String &p_path) {
		ProjectSettings::get_singleton()->set_setting("audio/transitions/default_list", p_path);
	}

	ProjectListSetting(const String &p_path) {
		AudioStreamTransitions::clear_project_list();
		set(p_path);
	}

	~ProjectListSetting() {
		set(before);
		AudioStreamTransitions::clear_project_list();
	}
};

// The transitions of the lists are linear crossfades of different length, so the gain after half a
// second says which one runs. Without one it is the crossfade of one second with equal loudness.
static const double NOTHING_FOUND = 0.5 / Math::sin(Math::PI * 0.25);

template <typename T>
static double seconds_to(T *p_player, const Ref<AudioStream> &p_to, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>()) {
	p_player->transition_to(p_to, p_transition);
	physics_frame(0.5); // The players in 2D and 3D.
	frame(0.5); // The plain player.
	return p_player->get_fade_gain() > 0.0f ? 0.5 / p_player->get_fade_gain() : 0.0;
}

template <typename T>
static double seconds_from(T *p_player, const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_to, const Ref<AudioStreamTransition> &p_transition = Ref<AudioStreamTransition>()) {
	p_player->set_stream(p_from);
	p_player->play();
	return seconds_to(p_player, p_to, p_transition);
}

#define CHECK_SECONDS(m_seconds, m_expected) CHECK((m_seconds) == doctest::Approx(m_expected).epsilon(0.001))

// Each step takes away the transition that counted before.
template <typename T>
static void check_order_of_the_lists() {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamTransitions> own = make_list(5.0f);
	add_rule(own, "", FIGHT, 3.0f); // Less close than the rule of the project.
	const Ref<AudioStreamTransitions> saved = make_list(6.0f);
	add_rule(saved, CALM, FIGHT, 4.0f);
	const String path = save_list(saved, "order");
	{
		ProjectListSetting setting(path);
		T *player = make_player<T>(calm);
		player->set_transitions(own);

		CHECK_SECONDS(seconds_from(player, calm, fight, crossfade(2.0f)), 2.0); // In the call.
		CHECK_SECONDS(seconds_from(player, calm, fight), 3.0); // Rule of the player.
		own->remove_rule(0);
		CHECK_SECONDS(seconds_from(player, calm, fight), 4.0); // Rule of the project.
		const Ref<AudioStreamTransitions> project = AudioStreamTransitions::get_project_list();
		REQUIRE(project.is_valid());
		project->remove_rule(0); // An edited list counts for the next change.
		CHECK_SECONDS(seconds_from(player, calm, fight), 5.0); // General one of the player.
		own->set_default_transition(Ref<AudioStreamTransition>());
		CHECK_SECONDS(seconds_from(player, calm, fight), 6.0); // General one of the project.
		player->set_transitions(Ref<AudioStreamTransitions>());
		CHECK_SECONDS(seconds_from(player, calm, fight), 6.0); // Without a list of its own.
		project->set_default_transition(Ref<AudioStreamTransition>());
		CHECK_SECONDS(seconds_from(player, calm, fight), NOTHING_FOUND);

		memdelete(player);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: the first one found counts (REQ-26, REQ-27, REQ-28)") {
	check_order_of_the_lists<AudioStreamPlayer>();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer2D] Lists: the first one found counts (REQ-26, REQ-27, REQ-28)") {
	check_order_of_the_lists<AudioStreamPlayer2D>();
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer3D] Lists: the first one found counts (REQ-26, REQ-27, REQ-28)") {
	check_order_of_the_lists<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: the old stream of a rule is the one that plays or fades out (REQ-28)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamWAV> boss = make_song(BOSS);
	const Ref<AudioStreamTransition> out_in = make_transition(AudioStreamTransition::MODE_FADE_OUT_IN);
	const Ref<AudioStreamTransitions> own = make_list();
	add_rule(own, CALM, BOSS, 4.0f);
	add_rule(own, FIGHT, BOSS, 2.0f);
	add_rule(own, "", BOSS, 8.0f);
	ProjectListSetting setting("");
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->set_transitions(own);

	SUBCASE("Nothing plays: only rules without an old stream fit") {
		CHECK_SECONDS(seconds_to(player, boss), 8.0);
	}

	SUBCASE("A crossfade runs: the new stream plays already") {
		seconds_from(player, calm, fight, crossfade(1.0f));
		CHECK_SECONDS(seconds_to(player, boss), 2.0);
	}

	SUBCASE("A fade out waits for the next stream: the one that fades out") {
		player->play();
		player->transition_to(fight, out_in);
		frame(0.5);
		CHECK(player->get_stream() == calm);
		CHECK_SECONDS(seconds_to(player, boss), 4.0);
	}

	SUBCASE("A stream waits, and only the stream before the last one can still be heard") {
		player->play();
		player->transition_to(fight, crossfade(10.0f));
		player->transition_to(make_wav(10.0), make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 10.0f, 1.0f));
		frame(0.01); // The fight music was silent, so it stops.
		CHECK_FALSE(player->has_stream_playback());
		CHECK(player->is_fading());
		CHECK_SECONDS(seconds_to(player, boss), 4.0);
	}

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: turned around, a rule from a stream to itself is not used (REQ-11, REQ-28)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamTransitions> own = make_list(8.0f);
	add_rule(own, CALM, CALM, 2.0f);
	double expected = 0.0;
	SUBCASE("The next closest rule counts") {
		add_rule(own, "", CALM, 4.0f);
		expected = 0.5 + 0.5 * 0.5 / 4.0;
	}
	SUBCASE("Without another rule the general transition counts") {
		expected = 0.5 + 0.5 * 0.5 / 8.0;
	}
	ProjectListSetting setting("");
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->set_transitions(own);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();

	// The calm music fades out while the fight music waits.
	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN));
	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	player->transition_to(calm);
	frame(0.5);
	CHECK(player->get_stream_playback() == calm_playback);
	CHECK(player->get_fade_gain() == doctest::Approx(expected));

	// It fades out to silence.
	player->play();
	const Ref<AudioStreamPlayback> again = player->get_stream_playback();
	player->fade_out(1.0f);
	frame(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	player->transition_to(calm);
	frame(0.5);
	CHECK(player->get_stream_playback() == again);
	CHECK(player->get_fade_gain() == doctest::Approx(expected));

	memdelete(player);
}

// A silent stream with tracks that keeps the table of the player.
struct TrackList {
	Vector<Ref<AudioStream>> tracks;
	Vector<double> lengths;
	TrackTransitions table;
	int tables = 0;
};

class TrackListPlayback : public AudioStreamPlayback {
	SafeFlag playing;

public:
	TrackList *list = nullptr;

	virtual void start(double p_from_pos = 0.0) override { playing.set(); }
	virtual void stop() override { playing.clear(); }
	virtual bool is_playing() const override { return playing.is_set(); }
	virtual int get_loop_count() const override { return 0; }
	virtual double get_playback_position() const override { return 0.0; }
	virtual void tag_used_streams() override {}
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override {
		for (int i = 0; i < p_frames; i++) {
			p_buffer[i] = AudioFrame(0, 0);
		}
		return p_frames;
	}

	virtual Vector<Ref<AudioStream>> get_track_streams() const override { return list->tracks; }
	virtual double get_track_length(int p_index) const override { return list->lengths[p_index]; }
	virtual void set_track_transitions(const TrackTransitions &p_transitions) override {
		CHECK_FALSE(playing.is_set()); // The audio thread does not read it yet.
		list->table = p_transitions;
		list->tables++;
	}
};

class TrackListStream : public AudioStream {
public:
	TrackList *list = nullptr;

	virtual Ref<AudioStreamPlayback> instantiate_playback() override {
		Ref<TrackListPlayback> playback;
		playback.instantiate();
		playback->list = list;
		return playback;
	}
};

static Ref<AudioStream> make_track_list(TrackList &r_list, const Vector<Ref<AudioStream>> &p_tracks, double p_length = 60.0) {
	r_list.tracks = p_tracks;
	r_list.lengths.resize(p_tracks.size());
	r_list.lengths.fill(p_length);
	Ref<TrackListStream> stream;
	stream.instantiate();
	stream->list = &r_list;
	return stream;
}

// What the playlist reads for two of its tracks, or null.
static const TrackTransition *find_pair(const TrackList &p_list, int p_from, int p_to) {
	const uint32_t pair = p_from * p_list.tracks.size() + p_to;
	if (pair >= p_list.table.pairs.size() || p_list.table.pairs[pair] == 0) {
		return nullptr;
	}
	return &p_list.table.transitions[p_list.table.pairs[pair] - 1];
}

static double pair_seconds(const TrackList &p_list, int p_from, int p_to) {
	const TrackTransition *transition = find_pair(p_list, p_from, p_to);
	return transition ? transition->fade_out_duration : 0.0;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: the tracks of a playlist find their pairs in both lists (REQ-28, REQ-33)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamWAV> boss = make_song(BOSS);
	const Ref<AudioStreamTransitions> own = make_list(5.0f);
	add_rule(own, "", FIGHT, 3.0f);
	const Ref<AudioStreamTransitions> saved = make_list(6.0f);
	add_rule(saved, CALM, FIGHT, 4.0f);
	add_rule(saved, CALM, BOSS, 7.0f);
	const String path = save_list(saved, "tracks");
	TrackList list;
	const Ref<AudioStream> stream = make_track_list(list, { calm, fight, boss });
	{
		ProjectListSetting setting(path);
		AudioStreamPlayer *player = make_player<AudioStreamPlayer>(stream);
		player->set_transitions(own);
		player->play();
		CHECK(list.tables == 1);
		CHECK_SECONDS(pair_seconds(list, 0, 1), 3.0); // Rule of the player.
		CHECK_SECONDS(pair_seconds(list, 0, 2), 7.0); // Rule of the project.
		CHECK_SECONDS(pair_seconds(list, 1, 0), 5.0); // General one of the player.
		CHECK_SECONDS(pair_seconds(list, 2, 1), 3.0);

		// Later edits count from the next start on.
		own->remove_rule(0);
		own->set_default_transition(Ref<AudioStreamTransition>());
		CHECK(list.tables == 1);
		player->play();
		CHECK(list.tables == 2);
		CHECK_SECONDS(pair_seconds(list, 0, 1), 4.0);
		CHECK_SECONDS(pair_seconds(list, 1, 0), 6.0); // General one of the project.
		memdelete(player);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: which pairs of tracks have no transition (REQ-32)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamTransitions> own = make_list();
	ProjectListSetting setting("");
	TrackList list;

	SUBCASE("The same track again, an empty track, a track without a known length") {
		own->set_default_transition(crossfade(1.0f));
		const Ref<AudioStream> stream = make_track_list(list, { calm, fight, calm, Ref<AudioStream>(), make_wav(1.0) });
		list.lengths.write[4] = 0.0;
		AudioStreamPlayer *player = make_player<AudioStreamPlayer>(stream);
		player->set_transitions(own);
		player->play();
		REQUIRE(list.tables == 1);
		int found = 0;
		for (int from = 0; from < 5; from++) {
			for (int to = 0; to < 5; to++) {
				found += find_pair(list, from, to) ? 1 : 0;
			}
		}
		CHECK(found == 4);
		CHECK(find_pair(list, 0, 1) != nullptr);
		CHECK(find_pair(list, 1, 0) != nullptr);
		CHECK(find_pair(list, 1, 2) != nullptr);
		CHECK(find_pair(list, 2, 1) != nullptr);
		CHECK(list.table.transitions.size() == 1); // Equal values are saved once.
		memdelete(player);
	}

	SUBCASE("Without a list, or with nothing that fits, there is no table") {
		const Ref<AudioStream> stream = make_track_list(list, { calm, fight });
		AudioStreamPlayer *player = make_player<AudioStreamPlayer>(stream);
		player->play();
		CHECK(list.tables == 0);
		add_rule(own, BOSS, "", 1.0f);
		player->set_transitions(own);
		player->play();
		CHECK(list.tables == 0);
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: fades take at most half of the shorter track (REQ-35, case 5)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamTransitions> own = make_list();
	ProjectListSetting setting("");
	TrackList list;
	const Ref<AudioStream> stream = make_track_list(list, { calm, fight });
	list.lengths.write[1] = 2.0;
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(stream);
	player->set_transitions(own);

	SUBCASE("Both fades") {
		own->set_default_transition(make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 10.0f, 0.5f, AudioMixerServer::FADE_CURVE_EASE_IN));
		player->play();
		for (int from = 0; from < 2; from++) {
			const TrackTransition *transition = find_pair(list, from, 1 - from);
			REQUIRE(transition != nullptr);
			CHECK(transition->mode == AudioStreamTransition::MODE_FADE_OUT_IN);
			CHECK(transition->curve == AudioMixerServer::FADE_CURVE_EASE_IN);
			CHECK(transition->fade_out_duration == doctest::Approx(1.0));
			CHECK(transition->fade_in_duration == doctest::Approx(0.5));
		}
	}

	SUBCASE("A cut has no times") {
		own->set_default_transition(make_transition(AudioStreamTransition::MODE_CUT, 10.0f, 10.0f));
		player->play();
		const TrackTransition *transition = find_pair(list, 0, 1);
		REQUIRE(transition != nullptr);
		CHECK(transition->mode == AudioStreamTransition::MODE_CUT);
		CHECK(transition->fade_out_duration == 0.0f);
		CHECK(transition->fade_in_duration == 0.0f);
	}

	memdelete(player);
}

#ifdef MODULE_INTERACTIVE_MUSIC_ENABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: a playlist counts with its file and its track (REQ-28)") {
	const String playlist_path = "res://audio_stream_player_transitions/playlist.tres";
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const Ref<AudioStreamWAV> boss = make_song(BOSS);
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_path(playlist_path, true);
	playlist->add_stream(calm);
	playlist->add_stream(boss);
	const Ref<AudioStreamTransitions> own = make_list();
	ProjectListSetting setting("");
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(playlist);
	player->set_transitions(own);
	player->play();
	REQUIRE(player->get_current_track_stream() == calm);

	SUBCASE("The rule of the file is closer") {
		add_rule(own, CALM, "", 3.0f);
		add_rule(own, playlist_path, FIGHT, 2.0f);
		CHECK_SECONDS(seconds_from(player, playlist, fight), 2.0);
	}

	SUBCASE("The rule of the track is closer") {
		add_rule(own, playlist_path, "", 2.0f);
		add_rule(own, CALM, FIGHT, 3.0f);
		CHECK_SECONDS(seconds_from(player, playlist, fight), 3.0);
	}

	SUBCASE("Equally close: the track, also if its rule is the lower one") {
		add_rule(own, playlist_path, FIGHT, 2.0f);
		add_rule(own, CALM, FIGHT, 3.0f);
		CHECK_SECONDS(seconds_from(player, playlist, fight), 3.0);
	}

	SUBCASE("A track that does not play does not count") {
		add_rule(own, BOSS, FIGHT, 3.0f);
		CHECK_SECONDS(seconds_from(player, playlist, fight), NOTHING_FOUND);
	}

	memdelete(player);
}
#endif // MODULE_INTERACTIVE_MUSIC_ENABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: the list of the project is loaded when a change needs it, and again for another file (REQ-26, REQ-32)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	const String first = save_list(make_list(3.0f), "first");
	const String second = save_list(make_list(4.0f), "second");
	const Ref<AudioStreamTransitions> own = make_list();
	add_rule(own, CALM, FIGHT, 2.0f);
	{
		ProjectListSetting setting(first);
		AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);

		// play() never uses a list.
		player->play();
		CHECK_FALSE(player->is_fading());
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
		player->transition_to(calm); // Nothing has to change.
		CHECK_SECONDS(seconds_to(player, fight, crossfade(5.0f)), 5.0);
		player->set_transitions(own);
		CHECK_SECONDS(seconds_from(player, calm, fight), 2.0);
		CHECK_FALSE(ResourceCache::has(first)); // Nobody needed it until now.

		player->set_transitions(Ref<AudioStreamTransitions>());
		CHECK_SECONDS(seconds_from(player, calm, fight), 3.0);
		CHECK(ResourceCache::has(first));
		{
			// Loaded once: another list that takes its place in the cache is not seen.
			const Ref<AudioStreamTransitions> loaded = AudioStreamTransitions::get_project_list();
			const Ref<AudioStreamTransitions> other = make_list(9.0f);
			other->set_path(first, true);
			CHECK(AudioStreamTransitions::get_project_list() == loaded);
			CHECK_SECONDS(seconds_from(player, calm, fight), 3.0);
		}

		setting.set(second);
		CHECK_SECONDS(seconds_from(player, calm, fight), 4.0);
		setting.set("");
		CHECK_SECONDS(seconds_from(player, calm, fight), NOTHING_FOUND);

		// The project settings save the file as uid://.
		ResourceUID *uids = ResourceUID::get_singleton();
		const ResourceUID::ID id = uids->create_id();
		uids->add_id(id, first);
		setting.set(uids->id_to_text(id));
		CHECK_SECONDS(seconds_from(player, calm, fight), 3.0);
		uids->remove_id(id);

		memdelete(player);
	}
	DirAccess::remove_absolute(first);
	DirAccess::remove_absolute(second);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: a missing or broken list of the project gives one error, and all works as without a list (REQ-40)") {
	const Ref<AudioStreamWAV> calm = make_song(CALM);
	const Ref<AudioStreamWAV> fight = make_song(FIGHT);
	String path;
	// Decided in #952: for a broken file the errors of the loader stay, because they name the broken line. Ours follows once.
	bool loader_has_errors = false;
	bool saved = false; // Only then there is a file to delete. Looking for the unknown uid would print an error of its own.

	SUBCASE("Missing") {
		path = "res://audio_stream_player_transitions/missing.tres";
	}
	SUBCASE("Unknown uid") {
		path = ResourceUID::get_singleton()->id_to_text(ResourceUID::get_singleton()->create_id());
	}
	SUBCASE("Another resource") {
		path = save_list(crossfade(3.0f), "wrong");
		saved = true;
	}
	SUBCASE("Broken") {
		path = TestUtils::get_temp_path("audio_stream_player_transitions_broken.tres");
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[gd_resource type=\"AudioStreamTransitions\" format=3]\n\n[resource\n");
		loader_has_errors = true;
		saved = true;
	}

	{
		ProjectListSetting setting(path);
		AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
		AudioStreamPlayer *other = make_player<AudioStreamPlayer>(calm);
		double first = 0.0;
		double again = 0.0;
		double at_other = 0.0;
		Vector<String> first_texts;
		Vector<String> texts;
		{
			ErrorText error;
			first = seconds_from(player, calm, fight);
			first_texts = error.texts;
			again = seconds_from(player, calm, fight);
			at_other = seconds_from(other, calm, fight);
			texts = error.texts;
		}
		const String expected = vformat("Cannot load the audio stream transitions \"%s\" (project setting \"audio/transitions/default_list\").", path);
		REQUIRE_FALSE(first_texts.is_empty());
		CHECK(first_texts[first_texts.size() - 1] == expected);
		CHECK(first_texts.count(expected) == 1);
		if (loader_has_errors) {
			CHECK(first_texts.size() > 1);
		} else {
			CHECK(first_texts.size() == 1);
		}
		CHECK(texts.size() == first_texts.size()); // Nothing more for the next changes.
		CHECK_SECONDS(first, NOTHING_FOUND);
		CHECK_SECONDS(again, NOTHING_FOUND);
		CHECK_SECONDS(at_other, NOTHING_FOUND);

		// The list of the player still counts.
		player->set_transitions(make_list(2.0f));
		CHECK_SECONDS(seconds_from(player, calm, fight), 2.0);

		memdelete(player);
		memdelete(other);
	}
	if (saved) {
		DirAccess::remove_absolute(path);
	}
}

template <typename T>
static void check_transitions_property() {
	List<PropertyInfo> properties;
	ClassDB::get_property_list(T::get_class_static(), &properties, true);
	String before;
	bool found = false;
	for (const PropertyInfo &property : properties) {
		if (property.name == "transitions") {
			found = true;
			CHECK(before == "stream"); // Below it in the inspector.
			CHECK(property.hint == PROPERTY_HINT_RESOURCE_TYPE);
			CHECK(property.hint_string == "AudioStreamTransitions");
		}
		before = property.name;
	}
	CHECK(found);

	T *player = memnew(T);
	const Ref<AudioStreamTransitions> list = make_list();
	CHECK(player->get_transitions().is_null());
	player->set("transitions", list);
	CHECK(player->get_transitions() == list);
	CHECK(Ref<AudioStreamTransitions>(player->call("get_transitions")) == list);
	player->call("set_transitions", Variant());
	CHECK(player->get_transitions().is_null());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] Lists: the property of the players and the project setting (REQ-26, REQ-27)") {
	check_transitions_property<AudioStreamPlayer>();
	check_transitions_property<AudioStreamPlayer2D>();
#ifndef _3D_DISABLED
	check_transitions_property<AudioStreamPlayer3D>();
#endif // _3D_DISABLED

	List<PropertyInfo> settings;
	ProjectSettings::get_singleton()->get_property_list(&settings);
	bool found = false;
	for (const PropertyInfo &setting : settings) {
		if (setting.name == "audio/transitions/default_list") {
			found = true;
			CHECK(setting.type == Variant::STRING);
			CHECK(setting.hint == PROPERTY_HINT_FILE);
			CHECK(setting.hint_string == "*.tres,*.res");
			CHECK((setting.usage & PROPERTY_USAGE_EDITOR_BASIC_SETTING) != 0); // Without "Advanced Settings".
		}
	}
	CHECK(found);
	CHECK(ProjectSettings::get_singleton()->property_get_revert("audio/transitions/default_list") == Variant(""));
}

} // namespace TestAudioStreamPlayerTransitions
