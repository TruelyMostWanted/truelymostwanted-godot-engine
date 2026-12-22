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

#include "core/os/os.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"
#include "tests/signal_watcher.h"

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

namespace TestAudioStreamPlayerTransitions {

// Keeps the text of the last error while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	String text;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorText *>(p_self)->text = String::utf8(p_message);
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

// The dummy driver mixes in real time on its own thread.
static bool wait_for_end(const Ref<AudioStreamPlayback> &p_playback) {
	for (int i = 0; i < 500 && is_active(p_playback); i++) {
		OS::get_singleton()->delay_usec(10000);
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
		SceneTree::get_singleton()->set_pause(true);
		CHECK(is_paused(calm_playback));
		CHECK(is_paused(fight_playback));
		OS::get_singleton()->delay_usec(400000); // The last block before the pause is mixed.
		const double calm_position = calm_playback->get_playback_position();
		const double fight_position = fight_playback->get_playback_position();
		OS::get_singleton()->delay_usec(300000);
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
	Ref<AudioStreamWAV> calm = make_wav(0.05);
	Ref<AudioStreamWAV> fight = make_wav(10.0);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "finished");
	SIGNAL_WATCH(player, "playing_changed");
	SIGNAL_WATCH(player, "stream_changed");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_FADE_OUT_IN, 100.0f, 1.0f));
	REQUIRE(wait_for_end(calm_playback));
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

TEST_CASE("[SceneTree][Audio][AudioStreamPlayer] transition_to: a new stream shorter than its fade in ends as always, and the old one stops too (REQ-10, REQ-16)") {
	Ref<AudioStreamWAV> calm = make_wav(10.0);
	Ref<AudioStreamWAV> fight = make_wav(0.05);
	AudioStreamPlayer *player = make_player<AudioStreamPlayer>(calm);
	player->play();
	const Ref<AudioStreamPlayback> calm_playback = player->get_stream_playback();
	SIGNAL_WATCH(player, "finished");

	player->transition_to(fight, make_transition(AudioStreamTransition::MODE_CROSSFADE, 100.0f, 100.0f));
	REQUIRE(wait_for_end(player->get_stream_playback()));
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
		CHECK(error.text == "Cannot change to a null stream; use fade_out() to fade to silence.");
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
		CHECK(error.text == "Cannot change the stream outside the scene tree.");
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
#endif // _3D_DISABLED

} // namespace TestAudioStreamPlayerTransitions
