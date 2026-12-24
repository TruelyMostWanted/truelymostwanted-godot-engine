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
#include "core/io/resource_saver.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/audio_speaker_mixer.h"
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
	CHECK(player->execute(make_command(AudioCommand::Command(22))) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("'22' failed on the player 'Jukebox': 22 is not a valid command."));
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
