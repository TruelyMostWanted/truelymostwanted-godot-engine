/**************************************************************************/
/*  test_audio_stream_player_commands.cpp                                 */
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

TEST_FORCE_LINK(test_audio_stream_player_commands)

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_mixer_server.h"
#include "scene/audio/audio_speaker.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_mixer_channel.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_transitions.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For interactive_music.

#ifdef MODULE_INTERACTIVE_MUSIC_ENABLED
#include "modules/interactive_music/audio_stream_interactive.h"
#include "modules/interactive_music/audio_stream_playlist.h"
#endif // MODULE_INTERACTIVE_MUSIC_ENABLED

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

namespace TestAudioStreamPlayerCommands {

using TestAudioSpeakerMixer::SpeakerMixer;

static Ref<AudioStreamWAV> make_song() {
	// Ten silent seconds; the tests check what plays, not its sound.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	Vector<uint8_t> data;
	data.resize_initialized(10 * 44100 * 2);
	wav->set_data(data);
	return wav;
}

static Ref<AudioCommand> make_command(AudioCommand::Command p_type, float p_fade_time = -1.0f) {
	Ref<AudioCommand> command;
	command.instantiate();
	command->set_command(p_type);
	command->set_fade_time(p_fade_time);
	return command;
}

template <typename T>
static T *add_player(const Ref<AudioStream> &p_stream, const String &p_name = "Jukebox") {
	T *player = memnew(T);
	player->set_name(p_name);
	player->set_stream(p_stream);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

// Mixes on the test thread. The nodes get a physics frame before and a frame after each block.
static void run(SpeakerMixer &r_mixer, double p_seconds = 0.05) {
	const double block_seconds = TestAudioSpeakerMixer::BLOCK / 44100.0;
	for (double mixed = 0.0; mixed < p_seconds; mixed += block_seconds) {
		SceneTree::get_singleton()->physics_process(block_seconds);
		r_mixer.mix_block();
		SceneTree::get_singleton()->process(block_seconds);
	}
}

// Keeps the texts of all errors and warnings while it lives. The console stays quiet.
struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		// `ERR_PRINT()` has only the first text.
		static_cast<ErrorRecorder *>(p_self)->texts.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
	}
	// True if exactly this text came since the last call.
	bool take(const String &p_expected) {
		const bool same = texts.size() == 1 && texts[0] == p_expected;
		if (!same) {
			MESSAGE("Printed: ", String(" | ").join(texts));
		}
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

struct Step {
	Ref<AudioCommand> command;
	Error result;
	bool sounds; // Afterwards.
	bool paused;
};

// Runs the same commands on one player by itself and on the other one through the server.
template <typename T>
static void check_commands() {
	SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	T *own = add_player<T>(make_song(), "Own");
	T *served = add_player<T>(make_song(), "Served");
	const String path = TestUtils::get_temp_path("player_commands_song.wav");
	REQUIRE(ResourceSaver::save(make_song(), path) == OK);

	const Ref<AudioCommand> seek = make_command(AudioCommand::COMMAND_SEEK);
	seek->set_position(4.0f);
	const Ref<AudioCommand> pitch = make_command(AudioCommand::COMMAND_SET_PITCH);
	pitch->set_pitch_scale(1.5f);
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, 0.02f);
	volume->set_volume_db(-6.0f);
	const Ref<AudioCommand> change = make_command(AudioCommand::COMMAND_CROSS_FADE, 0.02f);
	change->set_stream_path(path);
	const Ref<AudioCommand> clip = make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP);
	clip->set_clip_name("Battle");

	const Step steps[] = {
		{ make_command(AudioCommand::COMMAND_STOP), ERR_UNAVAILABLE, false, false },
		{ make_command(AudioCommand::COMMAND_PLAY), OK, true, false },
		{ make_command(AudioCommand::COMMAND_PAUSE), OK, true, true },
		{ make_command(AudioCommand::COMMAND_PAUSE), ERR_UNAVAILABLE, true, true },
		{ seek, ERR_UNAVAILABLE, true, true },
		{ make_command(AudioCommand::COMMAND_RESUME), OK, true, false },
		{ make_command(AudioCommand::COMMAND_RESUME), ERR_UNAVAILABLE, true, false },
		{ seek, OK, true, false },
		{ pitch, OK, true, false },
		{ volume, OK, true, false },
		{ clip, ERR_UNAVAILABLE, true, false }, // A WAV has no clips.
		{ change, OK, true, false },
		{ make_command(AudioCommand::COMMAND_FADE_OUT, 0.02f), OK, false, false },
		{ make_command(AudioCommand::COMMAND_FADE_IN, 0.02f), OK, true, false },
		{ make_command(AudioCommand::COMMAND_TOGGLE), OK, false, false },
		{ make_command(AudioCommand::COMMAND_TOGGLE), OK, true, false },
		{ make_command(AudioCommand::COMMAND_STOP, 0.02f), OK, false, false },
	};
	{
		ErrorRecorder errors;
		for (const Step &step : steps) {
			INFO("Command: ", AudioCommand::get_command_label(step.command->get_command()));
			step.command->set_channel("Served");
			CHECK(server->execute(step.command) == step.result);
			step.command->set_channel("Nobody"); // REQ-3: a player does not read it.
			CHECK(own->execute(step.command) == step.result);
			CHECK(errors.texts.size() == (step.result == OK ? 0 : 2));
			errors.texts.clear();
			run(mixer);
			for (T *player : { own, served }) {
				CHECK(player->has_stream_playback() == step.sounds);
				CHECK(player->get_stream_paused() == step.paused);
			}
			CHECK(own->get_playback_position() == doctest::Approx(served->get_playback_position()));
			if (step.command == seek && step.result == OK) {
				CHECK(own->get_playback_position() >= 4.0f);
			}
		}
	}
	for (T *player : { own, served }) {
		CHECK(player->get_volume_db() == doctest::Approx(-6.0));
		CHECK(player->get_pitch_scale() == doctest::Approx(1.5));
		CHECK(player->get_stream()->get_path() == path);
	}
	memdelete(own);
	memdelete(served);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-3: A command does the same on a player as through the server") {
	check_commands<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-3: A command does the same on a 2D player as through the server") {
	check_commands<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-3: A command does the same on a 3D player as through the server") {
	check_commands<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-2: A list runs in its order to its end and returns the first error") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	Ref<AudioCommands> list;
	list.instantiate();
	CHECK(player->execute_commands(list) == OK);
	const Ref<AudioCommand> loud = make_command(AudioCommand::COMMAND_SET_VOLUME);
	loud->set_volume_db(3.0f);
	const Ref<AudioCommand> quiet = make_command(AudioCommand::COMMAND_SET_VOLUME);
	quiet->set_volume_db(-9.0f);
	for (const Ref<AudioCommand> &command : { loud, make_command(AudioCommand::COMMAND_PLAY), make_command(AudioCommand::COMMAND_CROSS_FADE), make_command(AudioCommand::COMMAND_ENQUEUE), quiet }) {
		list->add_command(command);
	}

	ErrorRecorder errors;
	CHECK(player->execute_commands(list) == ERR_INVALID_PARAMETER); // Of Cross Fade, not the one of Enqueue.
	CHECK(errors.texts.size() == 2);
	CHECK(player->has_stream_playback());
	CHECK(player->get_volume_db() == doctest::Approx(-9.0));
	errors.texts.clear();
	CHECK(player->execute_commands(Ref<AudioCommands>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("The AudioCommands resource is null."));
	memdelete(player);
}

static Ref<AudioCommands> make_list(const Vector<Ref<AudioCommand>> &p_commands) {
	Ref<AudioCommands> list;
	list.instantiate();
	for (const Ref<AudioCommand> &command : p_commands) {
		list->add_command(command);
	}
	return list;
}

// No frame and no mix between the commands: a 2D or 3D player hands its sound over only in the next physics frame.
template <typename T>
static void check_lists_in_one_frame() {
	SpeakerMixer mixer;
	ErrorRecorder errors;
	const Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY);
	const Ref<AudioCommand> seek = make_command(AudioCommand::COMMAND_SEEK);
	seek->set_position(4.0f);
	{
		INFO("Play, Pause");
		T *player = add_player<T>(make_song());
		CHECK(player->execute_commands(make_list({ play, make_command(AudioCommand::COMMAND_PAUSE) })) == OK);
		CHECK(player->get_stream_paused());
		CHECK_FALSE(player->is_playing());
		run(mixer);
		CHECK(player->has_stream_playback());
		CHECK(player->get_stream_paused());
		const float position = player->get_playback_position();
		run(mixer);
		CHECK(player->get_playback_position() == position);
		CHECK(player->execute(make_command(AudioCommand::COMMAND_RESUME)) == OK);
		run(mixer);
		CHECK(player->is_playing());
		CHECK(player->get_playback_position() > position);
		memdelete(player);
	}
	{
		INFO("Play, Seek");
		T *player = add_player<T>(make_song());
		CHECK(player->execute_commands(make_list({ play, seek })) == OK);
		CHECK(player->is_playing());
		run(mixer);
		CHECK(player->is_playing());
		CHECK(player->get_playback_position() >= 4.0f);
		memdelete(player);
	}
	{
		INFO("Play, Fade In");
		T *player = add_player<T>(make_song());
		SIGNAL_WATCH(player, "finished");
		CHECK(player->execute(play) == OK);
		const Ref<AudioStreamPlayback> playback = player->get_stream_playback();
		CHECK(player->execute(make_command(AudioCommand::COMMAND_FADE_IN, 2.0f)) == OK);
		CHECK(player->get_stream_playback() == playback); // Not started twice.
		run(mixer, 0.2);
		CHECK(player->get_stream_playback() == playback);
		CHECK(player->is_playing());
		SIGNAL_CHECK_FALSE("finished");
		SIGNAL_UNWATCH(player, "finished");
		memdelete(player);
	}
	CHECK(errors.texts.is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-2: Play and the next command in the same frame work on a player") {
	check_lists_in_one_frame<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-2: Play and the next command in the same frame work on a 2D player") {
	check_lists_in_one_frame<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1, REQ-2: Play and the next command in the same frame work on a 3D player") {
	check_lists_in_one_frame<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

static void free_changed_player(Node *p_player, bool p_playing) {
	memdelete(p_player);
}

// A handler of `playing_changed` frees the player while its command runs.
template <typename T>
static void check_freed_player() {
	SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	const String path = TestUtils::get_temp_path("player_commands_freed.wav");
	REQUIRE(ResourceSaver::save(make_song(), path) == OK);
	ErrorRecorder errors;
	ObjectID player_id;
	const auto add = [&](bool p_plays) {
		T *player = add_player<T>(make_song());
		player_id = player->get_instance_id();
		if (p_plays) {
			player->play();
			run(mixer);
		}
		server->connect("playing_changed", callable_mp_static(&free_changed_player), Object::CONNECT_ONE_SHOT);
		return player;
	};
	const Ref<AudioCommand> stop = make_command(AudioCommand::COMMAND_STOP);
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME);

	// The rest of the list does not run.
	CHECK(add(true)->execute_commands(make_list({ stop, volume, volume })) == ERR_UNCONFIGURED);
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
	CHECK(errors.take("The player 'Jukebox' was freed by a signal of command 1. 2 more did not run."));
	CHECK(add(true)->execute_commands(make_list({ volume, stop })) == OK);
	CHECK(ObjectDB::get_instance(player_id) == nullptr);

	// The command that freed it was done.
	CHECK(add(true)->execute(make_command(AudioCommand::COMMAND_PAUSE)) == OK);
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
	const Ref<AudioCommand> fade = make_command(AudioCommand::COMMAND_CROSS_FADE, 1.0f);
	fade->set_stream_path(path);
	const Ref<AudioCommand> use = make_command(AudioCommand::COMMAND_USE_TRANSITION);
	use->set_stream_path(path);
	for (const Ref<AudioCommand> &command : { make_command(AudioCommand::COMMAND_PLAY), make_command(AudioCommand::COMMAND_TOGGLE), make_command(AudioCommand::COMMAND_FADE_IN, 1.0f), fade, use }) {
		INFO("Command: ", AudioCommand::get_command_label(command->get_command()));
		CHECK(add(false)->execute(command) == OK);
		CHECK(ObjectDB::get_instance(player_id) == nullptr);
	}
	add(false);
	const Ref<AudioCommand> served = make_command(AudioCommand::COMMAND_PLAY);
	served->set_channel("Jukebox");
	CHECK(server->execute(served) == OK);
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
	CHECK(errors.texts.is_empty());

	// Freed by the end of the old stream: the new one never played.
	const Ref<AudioCommand> other = make_command(AudioCommand::COMMAND_PLAY);
	other->set_stream_path(path);
	CHECK(add(true)->execute(other) == ERR_UNAVAILABLE);
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
	CHECK(errors.take("'Play' ended early: the player 'Jukebox' was freed by a signal."));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-2: A signal may free a player while its commands run") {
	check_freed_player<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-2: A signal may free a 2D player while its commands run") {
	check_freed_player<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-2: A signal may free a 3D player while its commands run") {
	check_freed_player<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1: Set Volume refuses a volume and a time that are not finite, on a player, a speaker and a channel") {
	SpeakerMixer mixer;
	AudioMixerServer *channels = AudioMixerServer::get_singleton();
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	AudioSpeaker *speaker = memnew(AudioSpeaker);
	SceneTree::get_singleton()->get_root()->add_child(speaker);
	Ref<AudioMixerChannel> channel;
	channel.instantiate();
	channel->set_channel_name("Jukebox");
	channels->add_channel(channel);

	const float inf = Math::INF;
	const float nan = Math::NaN;
	ErrorRecorder errors;
	for (const Vector2 &values : { Vector2(inf, 0), Vector2(nan, 0), Vector2(-6, inf), Vector2(-6, nan) }) {
		CAPTURE(values);
		const Ref<AudioCommand> command = make_command(AudioCommand::COMMAND_SET_VOLUME, values.y);
		command->set_volume_db(values.x);
		command->set_channel("Jukebox");
		CHECK(player->execute(command) == ERR_INVALID_PARAMETER);
		CHECK(AudioStreamPlayerServer::get_singleton()->execute(command) == ERR_INVALID_PARAMETER);
		CHECK(speaker->execute(command) == ERR_INVALID_PARAMETER);
		CHECK(channels->execute(command) == ERR_INVALID_PARAMETER);
		CHECK(errors.texts.size() == 4);
		errors.texts.clear();
	}
	CHECK(player->get_volume_db() == 0.0f);
	CHECK(speaker->get_volume_db() == 0.0f);
	CHECK(channels->get_channel_volume_db("Jukebox") == 0.0f);

	channels->remove_channel("Jukebox");
	memdelete(speaker);
	memdelete(player);
}

static void clear_list_of_changed_player(Node *p_player, bool p_playing, const Ref<AudioCommands> &p_list) {
	p_list->get_commands().clear();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-2: A handler that changes the list does not change the run") {
	SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	const Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY);
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME);
	play->set_channel("Jukebox"); // For the server; a player does not read it.
	volume->set_channel("Jukebox");
	volume->set_volume_db(-6.0f);
	const Ref<AudioCommands> list = make_list({ play, volume });
	const Callable clears = callable_mp_static(&clear_list_of_changed_player).bind(list);
	server->connect("playing_changed", clears, Object::CONNECT_ONE_SHOT);
	SUBCASE("On a player") {
		CHECK(player->execute_commands(list) == OK);
	}
	SUBCASE("On AudioStreamPlayerServer") {
		CHECK(server->execute_commands(list) == OK);
	}
	CHECK(list->get_commands().is_empty());
	CHECK(player->get_volume_db() == doctest::Approx(-6.0));
	memdelete(player);
}

static int freed_calls = 0;

static void free_every_changed_player(Node *p_player, bool p_playing) {
	freed_calls++;
	if (freed_calls == 1) { // A second call would free it twice.
		memdelete(p_player);
	}
}

static void count_changed_player(Node *p_player, bool p_playing) {
	freed_calls++;
}

template <typename T>
static void check_no_signal_while_freed() {
	SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();

	// The handler stays connected and frees the player that starts.
	freed_calls = 0;
	T *player = add_player<T>(make_song());
	const ObjectID player_id = player->get_instance_id();
	server->connect("playing_changed", callable_mp_static(&free_every_changed_player));
	CHECK(player->execute(make_command(AudioCommand::COMMAND_PLAY)) == OK);
	server->disconnect("playing_changed", callable_mp_static(&free_every_changed_player));
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
	CHECK(freed_calls == 1);

	// One that only leaves the tree still emits it. Freed while it plays, it does not.
	player = add_player<T>(make_song());
	player->play();
	run(mixer);
	freed_calls = 0;
	server->connect("playing_changed", callable_mp_static(&count_changed_player));
	Node *root = player->get_parent();
	root->remove_child(player);
	CHECK(freed_calls == 1);
	root->add_child(player);
	CHECK(freed_calls == 2);
	memdelete(player);
	CHECK(freed_calls == 2);
	server->disconnect("playing_changed", callable_mp_static(&count_changed_player));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] A player that is being freed emits no playing_changed") {
	check_no_signal_while_freed<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] A 2D player that is being freed emits no playing_changed") {
	check_no_signal_while_freed<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] A 3D player that is being freed emits no playing_changed") {
	check_no_signal_while_freed<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

template <typename T>
static void check_volume_from_silence() {
	T *player = add_player<T>(make_song());
	SceneTree *tree = SceneTree::get_singleton();
	ErrorRecorder errors;
	player->set_volume_linear(0.0f);
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, 1.0f);
	CHECK(player->execute(volume) == OK);
	tree->process(0.5);
	CHECK(player->get_volume_db() == doctest::Approx(-40.0));
	tree->process(0.6);
	CHECK(player->get_volume_db() == 0.0f);

	volume->set_volume_db(-Math::INF);
	CHECK(player->execute(volume) == OK);
	tree->process(0.5);
	CHECK(player->get_volume_db() == doctest::Approx(-40.0));
	tree->process(0.6);
	CHECK(player->get_volume_linear() == 0.0f);
	CHECK(errors.texts.is_empty());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1: Set Volume from and to silence has a level at every step on a player") {
	check_volume_from_silence<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1: Set Volume from and to silence has a level at every step on a 2D player") {
	check_volume_from_silence<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1: Set Volume from and to silence has a level at every step on a 3D player") {
	check_volume_from_silence<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

template <typename T>
static void check_volume_by_hand() {
	SpeakerMixer mixer;
	T *player = add_player<T>(make_song());
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, 1.0f);
	volume->set_volume_db(-12.0f);

	// The steps of a fade in are not set by hand: the move goes on.
	player->fade_in(0.5f);
	CHECK(player->execute(volume) == OK);
	tree->process(0.25);
	tree->process(0.25);
	CHECK(player->get_volume_db() == doctest::Approx(-6.0));

	player->set_volume_db(-3.0f);
	tree->process(0.25);
	CHECK(player->get_volume_db() == doctest::Approx(-3.0));
	tree->process(1.0);
	CHECK(player->get_volume_db() == doctest::Approx(-3.0));

	// A new move starts from there, and `volume_linear` ends it as well.
	CHECK(player->execute(volume) == OK);
	tree->process(0.5);
	CHECK(player->get_volume_db() == doctest::Approx(-7.5));
	player->set_volume_linear(1.0f);
	tree->process(1.0);
	CHECK(player->get_volume_db() == doctest::Approx(0.0));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] A volume set by hand ends the move of Set Volume") {
	check_volume_by_hand<AudioStreamPlayer>();
#ifndef _2D_DISABLED
	check_volume_by_hand<AudioStreamPlayer2D>();
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	check_volume_by_hand<AudioStreamPlayer3D>();
#endif // _3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-11: A command that works elsewhere names the place and changes nothing") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	player->play();
	run(mixer);
	const Ref<AudioStreamPlayback> playback = player->get_stream_playback();
	const Ref<AudioStream> song = player->get_stream();

	ErrorRecorder errors;
	for (const AudioCommand::Command type : { AudioCommand::COMMAND_ENQUEUE, AudioCommand::COMMAND_DEQUEUE, AudioCommand::COMMAND_CLEAR, AudioCommand::COMMAND_PLAY_ONE_SHOT }) {
		CHECK(player->execute(make_command(type)) == ERR_UNAVAILABLE);
		CHECK(errors.take(vformat("'%s' works on AudioMixerServer channels, not on a player.", AudioCommand::get_command_label(type))));
	}
	CHECK(player->execute(make_command(AudioCommand::COMMAND_STOP_ALL)) == ERR_UNAVAILABLE);
	CHECK(errors.take("'Stop All' works on AudioStreamPlayerServer."));

	// Wrong values.
	CHECK(player->execute(Ref<AudioCommand>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("The audio command is null."));
	CHECK(player->execute(make_command(AudioCommand::Command(23))) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("'23' failed on the player 'Jukebox': 23 is not a valid command."));
	CHECK(player->execute(make_command(AudioCommand::COMMAND_CROSS_FADE)) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("'Cross Fade' failed on the player 'Jukebox': the command needs a stream_path."));
	CHECK(player->execute(make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP)) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("'Switch To Clip' failed on the player 'Jukebox': the command needs a clip_name."));
	const Ref<AudioCommand> pitch = make_command(AudioCommand::COMMAND_SET_PITCH);
	pitch->set_pitch_scale(0.0f);
	CHECK(player->execute(pitch) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("'Set Pitch' failed on the player 'Jukebox': pitch_scale must be greater than 0."));

	// The stream file is missing or is no audio.
	const Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY);
	play->set_stream_path(TestUtils::get_temp_path("player_commands_nothing.wav"));
	CHECK(player->execute(play) == ERR_FILE_NOT_FOUND);
	CHECK(errors.texts.size() == 1);
	const String no_audio = TestUtils::get_temp_path("player_commands_no_audio.tres");
	Ref<AudioCommands> no_stream;
	no_stream.instantiate();
	REQUIRE(ResourceSaver::save(no_stream, no_audio) == OK);
	play->set_stream_path(no_audio);
	CHECK(player->execute(play) == ERR_FILE_UNRECOGNIZED);
	CHECK(errors.texts.size() == 2);
	DirAccess::remove_absolute(no_audio);
	errors.texts.clear();

	// The player is not as the command needs it.
	CHECK(player->execute(make_command(AudioCommand::COMMAND_RESUME)) == ERR_UNAVAILABLE);
	CHECK(errors.take("'Resume' needs a player that is paused. Nothing was changed on 'Jukebox'."));

	CHECK(player->get_stream_playback() == playback);
	CHECK(player->get_stream() == song);
	CHECK(player->get_pitch_scale() == doctest::Approx(1.0));

	// `loop_mode` is for channels.
	const Ref<AudioCommand> pause = make_command(AudioCommand::COMMAND_PAUSE);
	pause->set_loop_mode(AudioCommand::LOOP_MODE_ON);
	CHECK(player->execute(pause) == OK);
	CHECK(errors.take("'Pause' on the player 'Jukebox': loop_mode is not used, the stream of the player decides."));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-12: A playlist move needs a playlist") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	player->play();
	run(mixer);
	const Ref<AudioStreamPlayback> playback = player->get_stream_playback();

	ErrorRecorder errors;
	for (const AudioCommand::Command type : { AudioCommand::COMMAND_PLAY_NEXT, AudioCommand::COMMAND_PLAY_PREVIOUS, AudioCommand::COMMAND_SET_QUEUE_INDEX, AudioCommand::COMMAND_RESTART_TRACK, AudioCommand::COMMAND_FINISH_TRACK }) {
		const Ref<AudioCommand> command = make_command(type);
		const String label = AudioCommand::get_command_label(type);
		CHECK(player->execute(command) == ERR_UNAVAILABLE);
		CHECK(errors.take(vformat("'%s' needs a playlist on the player 'Jukebox'.", label)));
		command->set_channel("Juke*");
		CHECK(server->execute(command) == ERR_UNAVAILABLE);
		CHECK(errors.take(vformat("Audio command %s failed: it needs a playlist, and no player that fits \"Juke*\" has one.", label)));
	}
	CHECK(player->get_stream_playback() == playback);

	// It does not start the stream either.
	player->stop();
	CHECK(player->execute(make_command(AudioCommand::COMMAND_PLAY_NEXT)) == ERR_UNAVAILABLE);
	CHECK_FALSE(player->is_playing());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-19: Outside the tree nothing changes, and leaving it ends a volume move") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_song());
	Window *root = SceneTree::get_singleton()->get_root();
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, 1.0f);
	volume->set_volume_db(-12.0f);
	CHECK(player->execute(volume) == OK);
	SceneTree::get_singleton()->process(0.5);
	CHECK(player->get_volume_db() == doctest::Approx(-6.0));
	root->remove_child(player);
	CHECK(player->get_volume_db() == doctest::Approx(-12.0)); // As through the server.
	player->set_volume_db(0.0f);
	SceneTree::get_singleton()->process(1.0);
	CHECK(player->get_volume_db() == doctest::Approx(0.0));

	{
		ErrorRecorder errors;
		for (const Ref<AudioCommand> &command : { volume, make_command(AudioCommand::COMMAND_PLAY), make_command(AudioCommand::COMMAND_ENQUEUE) }) {
			CHECK(player->execute(command) == ERR_UNCONFIGURED);
			CHECK(errors.take("The player 'Jukebox' is not in the scene tree. Nothing was changed."));
		}
	}
	CHECK(player->get_volume_db() == doctest::Approx(0.0));
	root->add_child(player);
	CHECK_FALSE(player->has_stream_playback());
	memdelete(player);
}

// Two songs and a transition as files, as "Use Transition" needs them.
struct StationFiles {
	const String calm = TestUtils::get_temp_path("player_commands_calm.wav");
	const String rock = TestUtils::get_temp_path("player_commands_rock.wav");
	const String change = TestUtils::get_temp_path("player_commands_change.tres"); // Fade out in, 1 s and 1 s.
	const String missing = TestUtils::get_temp_path("player_commands_missing.tres");
	Ref<AudioStream> calm_song;

	StationFiles() {
		CHECK(ResourceSaver::save(make_song(), calm) == OK);
		CHECK(ResourceSaver::save(make_song(), rock) == OK);
		Ref<AudioStreamTransition> transition;
		transition.instantiate();
		transition->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
		transition->set_fade_out_duration(1.0f);
		transition->set_fade_in_duration(1.0f);
		transition->set_curve(AudioMixerServer::FADE_CURVE_LINEAR);
		CHECK(ResourceSaver::save(transition, change) == OK);
		calm_song = ResourceLoader::load(calm);
		CHECK(calm_song.is_valid());
	}
	~StationFiles() {
		for (const String &path : { calm, rock, change }) {
			DirAccess::remove_absolute(path);
		}
	}
};

static Ref<AudioCommand> make_use(const String &p_stream_path, const String &p_transition_path = String()) {
	const Ref<AudioCommand> command = make_command(AudioCommand::COMMAND_USE_TRANSITION);
	command->set_stream_path(p_stream_path);
	command->set_transition_path(p_transition_path);
	return command;
}

// Once on the player itself and once through the server, on every player that fits.
template <typename T>
static void check_use_transition() {
	SpeakerMixer mixer;
	const StationFiles files;
	T *own = add_player<T>(files.calm_song, "Own");
	T *kitchen = add_player<T>(files.calm_song, "RadioKitchen");
	T *garden = add_player<T>(files.calm_song, "RadioGarden");
	for (T *player : { own, kitchen, garden }) {
		player->play();
	}
	run(mixer);

	ErrorRecorder errors;
	const Ref<AudioCommand> use = make_use(files.rock, files.change);
	use->set_channel("Radio*");
	CHECK(own->execute(use) == OK);
	CHECK(AudioStreamPlayerServer::get_singleton()->execute(use) == OK);
	run(mixer, 0.5);
	for (T *player : { own, kitchen, garden }) {
		CHECK(player->get_stream() == files.calm_song); // It still fades out.
		CHECK(player->is_fading());
		CHECK(player->get_fade_gain() < 0.6f);
	}
	run(mixer, 1.6);
	for (T *player : { own, kitchen, garden }) {
		CHECK(player->get_stream()->get_path() == files.rock);
		CHECK(player->has_stream_playback());
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	}
	CHECK(errors.texts.is_empty());
	for (T *player : { own, kitchen, garden }) {
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-24, REQ-32: Use Transition changes the stream of a player, also through the server") {
	check_use_transition<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-24, REQ-32: Use Transition changes the stream of a 2D player, also through the server") {
	check_use_transition<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-24, REQ-32: Use Transition changes the stream of a 3D player, also through the server") {
	check_use_transition<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-25: Fade Out In with 1 s and 1 s: old song silent after 1 s, new one full after 2 s") {
	SpeakerMixer mixer;
	const StationFiles files;
	SceneTree *tree = SceneTree::get_singleton();
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	player->play();
	run(mixer);
	CHECK(player->execute(make_use(files.rock, files.change)) == OK);
	tree->process(0.5);
	CHECK(player->get_stream() == files.calm_song);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	tree->process(0.5);
	CHECK(player->get_stream()->get_path() == files.rock);
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	tree->process(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	tree->process(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	CHECK_FALSE(player->is_fading());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-26: Use Transition to the song that plays lets it go on") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	player->play();
	run(mixer, 0.5);
	const Ref<AudioStreamPlayback> playback = player->get_stream_playback();
	const float position = player->get_playback_position();
	CHECK(position > 0.4f);

	ErrorRecorder errors;
	const Ref<AudioCommand> use = make_use(files.calm, files.change);
	use->set_channel("Jukebox");
	CHECK(player->execute(use) == OK);
	CHECK(AudioStreamPlayerServer::get_singleton()->execute(use) == OK);
	CHECK(errors.texts.is_empty());
	CHECK_FALSE(player->is_fading());
	run(mixer);
	CHECK(player->get_stream_playback() == playback);
	CHECK(player->get_playback_position() > position);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-27: Use Transition back to a song that fades out makes it loud again from where it is") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	player->play();
	run(mixer, 0.2);
	const Ref<AudioStreamPlayback> playback = player->get_stream_playback();
	// With a crossfade both songs play, with Fade Out In the new one still waits.
	for (const String &change : { String(), files.change }) {
		CHECK(player->execute(make_use(files.rock, change)) == OK);
		SceneTree::get_singleton()->process(0.5);
		CHECK((player->get_stream_playback() == playback) == !change.is_empty());
		CHECK(player->execute(make_use(files.calm, change)) == OK);
		CHECK(player->get_stream_playback() == playback);
		CHECK(player->get_stream() == files.calm_song);
		CHECK(player->get_fade_gain() > 0.1f); // Not from silence.
		SceneTree::get_singleton()->process(1.1);
		CHECK(player->get_stream_playback() == playback);
		CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	}
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-28: Use Transition on a silent player starts at once, with the fade in") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	CHECK(player->execute(make_use(files.rock, files.change)) == OK);
	CHECK(player->has_stream_playback());
	CHECK(player->get_stream()->get_path() == files.rock);
	CHECK(player->get_fade_gain() == doctest::Approx(0.0));
	SceneTree::get_singleton()->process(0.5);
	CHECK(player->get_fade_gain() == doctest::Approx(0.5));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-29: Without a transition file the player chooses") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	player->play();
	run(mixer);
	// No list: a crossfade of one second.
	CHECK(player->execute(make_use(files.rock)) == OK);
	CHECK(player->get_stream()->get_path() == files.rock);
	SceneTree::get_singleton()->process(0.9);
	CHECK(player->is_fading());
	SceneTree::get_singleton()->process(0.2);
	CHECK_FALSE(player->is_fading());

	// Its list says that this change is a cut.
	Ref<AudioStreamTransition> cut;
	cut.instantiate();
	cut->set_mode(AudioStreamTransition::MODE_CUT);
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->set_default_transition(cut);
	player->set_transitions(list);
	CHECK(player->execute(make_use(files.calm)) == OK);
	CHECK(player->get_stream() == files.calm_song);
	CHECK(player->get_fade_gain() == doctest::Approx(1.0));
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-30, REQ-31: Use Transition with a bad file names it and changes nothing") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(files.calm_song);
	player->play();
	run(mixer);
	const Ref<AudioStreamPlayback> playback = player->get_stream_playback();

	struct BadUse {
		Ref<AudioCommand> command;
		Error result;
		String reason;
	};
	const BadUse uses[] = {
		{ make_use(String(), files.change), ERR_INVALID_PARAMETER, "the command needs a stream_path." },
		{ make_use(files.missing, files.change), ERR_FILE_NOT_FOUND, vformat("the stream file \"%s\" does not exist.", files.missing) },
		{ make_use(files.change, files.change), ERR_FILE_UNRECOGNIZED, vformat("\"%s\" is not an AudioStream.", files.change) },
		{ make_use(files.rock, files.missing), ERR_FILE_NOT_FOUND, vformat("the transition file \"%s\" does not exist.", files.missing) },
		{ make_use(files.rock, files.rock), ERR_FILE_UNRECOGNIZED, vformat("\"%s\" is not an AudioStreamTransition.", files.rock) },
	};
	ErrorRecorder errors;
	for (const BadUse &use : uses) {
		CHECK(player->execute(use.command) == use.result);
		CHECK(errors.take(vformat("'Use Transition' failed on the player 'Jukebox': %s", use.reason)));
		use.command->set_channel("Jukebox");
		CHECK(AudioStreamPlayerServer::get_singleton()->execute(use.command) == use.result);
		CHECK(errors.take(vformat("Audio command Use Transition failed: %s", use.reason)));
	}
	CHECK(player->get_stream_playback() == playback);
	CHECK(player->get_stream() == files.calm_song);
	CHECK_FALSE(player->is_fading());
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-33: Use Transition on a mixer channel names the right place and changes nothing") {
	SpeakerMixer mixer;
	const StationFiles files;
	AudioMixerServer *channels = AudioMixerServer::get_singleton();
	REQUIRE(channels != nullptr);
	Ref<AudioMixerChannel> music;
	music.instantiate();
	music->set_channel_name("music");
	channels->add_channel(music);
	channels->play("music", files.calm_song);
	const Ref<AudioStreamPlayback> playback = channels->get_channel_playback("music");
	{
		ErrorRecorder errors;
		const Ref<AudioCommand> use = make_use(files.rock, files.change);
		use->set_channel("music");
		CHECK(channels->execute(use) == ERR_UNAVAILABLE);
		CHECK(errors.take("'Use Transition' works on a player and on AudioStreamPlayerServer, not on a channel."));
	}
	CHECK(channels->get_channel_playback("music") == playback);
	CHECK_FALSE(channels->is_fading("music"));
	channels->reset();
	mixer.mix_block();
}

#ifdef MODULE_INTERACTIVE_MUSIC_ENABLED
static Ref<AudioCommand> make_track_command(int p_index) {
	const Ref<AudioCommand> command = make_command(AudioCommand::COMMAND_SET_QUEUE_INDEX);
	command->set_queue_index(p_index);
	return command;
}

static Ref<AudioStreamPlaylist> make_playlist(int p_tracks) {
	Ref<AudioStreamPlaylist> playlist;
	playlist.instantiate();
	playlist->set_fade_time(0.1f);
	for (int i = 0; i < p_tracks; i++) {
		playlist->add_stream(make_song());
	}
	return playlist;
}

template <typename T>
static void check_playlist() {
	SpeakerMixer mixer;
	T *player = add_player<T>(make_playlist(4));
	player->play();
	run(mixer);

	CHECK(player->execute(make_command(AudioCommand::COMMAND_PLAY_NEXT)) == OK);
	run(mixer);
	CHECK(player->get_current_track_index() == 1);
	CHECK(player->execute(make_track_command(3)) == OK);
	run(mixer);
	CHECK(player->get_current_track_index() == 3);
	CHECK(player->execute(make_command(AudioCommand::COMMAND_PLAY_PREVIOUS)) == OK);
	run(mixer, 0.5);
	CHECK(player->get_current_track_index() == 2);

	CHECK(player->get_track_position() > 0.4);
	CHECK(player->execute(make_command(AudioCommand::COMMAND_RESTART_TRACK)) == OK);
	run(mixer);
	CHECK(player->get_current_track_index() == 2);
	CHECK(player->get_track_position() < 0.1);
	CHECK(player->execute(make_command(AudioCommand::COMMAND_FINISH_TRACK)) == OK);
	run(mixer);
	CHECK(player->get_current_track_index() == 3);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-4, REQ-5, REQ-6: Commands move the playlist of a player") {
	check_playlist<AudioStreamPlayer>();
}

#ifndef _2D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-4, REQ-5, REQ-6: Commands move the playlist of a 2D player") {
	check_playlist<AudioStreamPlayer2D>();
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-4, REQ-5, REQ-6: Commands move the playlist of a 3D player") {
	check_playlist<AudioStreamPlayer3D>();
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-5: A track that is not in the playlist changes nothing") {
	SpeakerMixer mixer;
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(make_playlist(2));
	player->play();
	run(mixer);
	{
		ErrorRecorder errors;
		CHECK(player->execute(make_track_command(5)) == ERR_UNAVAILABLE);
		REQUIRE(errors.texts.size() == 2);
		CHECK(errors.texts[0] == "Track 5 is not in the playlist, it has 2 tracks.");
		CHECK(errors.texts[1] == "'Set Queue Index' needs a player that can change its track. Nothing was changed on 'Jukebox'.");
	}
	run(mixer);
	CHECK(player->get_current_track_index() == 0);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-7: The server moves the playlist of every player that fits") {
	SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	AudioStreamPlayer *kitchen = add_player<AudioStreamPlayer>(make_playlist(4), "RadioKitchen");
	AudioStreamPlayer *garden = add_player<AudioStreamPlayer>(make_playlist(4), "RadioGarden");
	AudioStreamPlayer *news = add_player<AudioStreamPlayer>(make_song(), "RadioNews"); // Without a playlist: passed over.
	for (AudioStreamPlayer *player : { kitchen, garden, news }) {
		player->play();
	}
	run(mixer);
	const Ref<AudioStreamPlayback> song = news->get_stream_playback();

	ErrorRecorder errors;
	const Ref<AudioCommand> commands[] = { make_command(AudioCommand::COMMAND_PLAY_NEXT), make_track_command(3), make_command(AudioCommand::COMMAND_PLAY_PREVIOUS), make_command(AudioCommand::COMMAND_RESTART_TRACK), make_command(AudioCommand::COMMAND_FINISH_TRACK) };
	const int tracks[] = { 1, 3, 2, 2, 3 };
	for (int i = 0; i < 5; i++) {
		commands[i]->set_channel("Radio*");
		CHECK(server->execute(commands[i]) == OK);
		run(mixer);
		CHECK(kitchen->get_current_track_index() == tracks[i]);
		CHECK(garden->get_current_track_index() == tracks[i]);
	}
	CHECK(news->get_stream_playback() == song);
	CHECK(errors.texts.is_empty());
	for (AudioStreamPlayer *player : { kitchen, garden, news }) {
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerCommands] REQ-1: Switch To Clip on a player") {
	SpeakerMixer mixer;
	Ref<AudioStreamInteractive> music;
	music.instantiate();
	music->set_clip_count(2);
	music->set_clip_name(0, "Calm");
	music->set_clip_stream(0, make_song());
	music->set_clip_name(1, "Battle");
	music->set_clip_stream(1, make_song());
	AudioStreamPlayer *player = add_player<AudioStreamPlayer>(music);
	player->play();
	const Ref<AudioCommand> clip = make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP);
	clip->set_clip_name("Battle");
	CHECK(player->execute(clip) == OK);
	CHECK(String(player->get_stream_playback()->get_parameter("switch_to_clip")) == "Battle");
	memdelete(player);
}
#endif // MODULE_INTERACTIVE_MUSIC_ENABLED

} // namespace TestAudioStreamPlayerCommands
