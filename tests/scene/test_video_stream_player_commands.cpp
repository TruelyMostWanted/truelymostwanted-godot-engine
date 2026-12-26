/**************************************************************************/
/*  test_video_stream_player_commands.cpp                                 */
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

TEST_FORCE_LINK(test_video_stream_player_commands)

#include "core/object/callable_mp.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/video_command.h"
#include "scene/resources/video_stream_playlist.h"
#include "scene/resources/video_stream_transitions.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/scene/freeable_video_player.h"
#include "tests/signal_watcher.h"

namespace TestVideoStreamPlayerCommands {

using TestAudioSpeakerMixer::LOUDNESS;
using TestAudioSpeakerMixer::SpeakerMixer;

static const char *FILM_PATH = "res://video_commands/film.webm";
static const char *CUT_PATH = "res://video_commands/cut.tres";
static const char *MISSING_PATH = "res://video_commands/missing.webm";

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorText *>(p_self)->texts.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error)); // `ERR_PRINT()` has only the first text.
	}

	// The errors since the last call, one per line.
	String take() {
		const String taken = String("\n").join(texts);
		texts.clear();
		return taken;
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

// A film of a format of its own, 100 seconds long, with the same loudness from start to end.
class FilmPlayback : public VideoStreamPlayback {
	Vector<float> tone;
	Ref<ImageTexture> texture;
	bool playing = false;
	bool paused = false;
	double position = 0.0;

public:
	static constexpr double LENGTH = 100.0;

	virtual void play() override { playing = true; }
	virtual void stop() override {
		playing = false;
		position = 0.0;
	}
	virtual bool is_playing() const override { return playing; }
	virtual void set_paused(bool p_paused) override { paused = p_paused; }
	virtual bool is_paused() const override { return paused; }
	virtual double get_length() const override { return LENGTH; }
	virtual double get_playback_position() const override { return position; }
	virtual void seek(double p_time) override {
		if (p_time < LENGTH) { // As WebM and Theora, which ignore a time past the end.
			position = p_time;
		}
	}
	virtual Ref<Texture2D> get_texture() const override { return texture; }
	virtual int get_channels() const override { return 2; }
	virtual int get_mix_rate() const override { return AudioServer::get_singleton()->get_mix_rate(); }

	virtual void update(double p_delta) override {
		if (!playing || paused || texture->get_width() == 0) {
			return; // As WebM and Theora, also without a film to decode.
		}
		texture->update(Image::create_empty(16, 16, false, Image::FORMAT_RGBA8));
		position += p_delta;
		if (mix_callback != nullptr) {
			mix_callback(mix_udata, tone.ptr(), tone.size() / 2); // Takes what fits.
		}
	}

	FilmPlayback(bool p_is_broken = false) {
		tone.resize(2 * 4096);
		tone.fill(LOUDNESS);
		if (p_is_broken) {
			texture.instantiate(); // As a file that is no film: a picture without a size.
			return;
		}
		texture = ImageTexture::create_from_image(Image::create_empty(16, 16, false, Image::FORMAT_RGBA8));
	}
};

class Film : public VideoStream {
public:
	bool is_broken = false;
	FreeableVideoPlayer *freed_player = nullptr; // As a script of a format that frees the player while the film is opened.

	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		if (freed_player != nullptr) {
			freed_player->free();
		}
		return memnew(FilmPlayback(is_broken));
	}
};

static Ref<Film> make_film(const String &p_path = String()) {
	Ref<Film> film;
	film.instantiate();
	if (!p_path.is_empty()) {
		film->set_path(p_path); // The loader finds it as long as it lives.
	}
	return film;
}

static Ref<VideoStreamPlaylist> make_playlist(int p_count) {
	Ref<VideoStreamPlaylist> playlist;
	playlist.instantiate();
	for (int i = 0; i < p_count; i++) {
		playlist->add_stream(make_film());
	}
	return playlist;
}

static Ref<VideoStreamTransition> make_transition(VideoStreamTransition::Mode p_mode, float p_duration, const String &p_path = String()) {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(p_mode);
	transition->set_duration(p_duration);
	if (!p_path.is_empty()) {
		transition->set_path(p_path);
	}
	return transition;
}

static Ref<VideoCommand> make_command(VideoCommand::Command p_command) {
	Ref<VideoCommand> command;
	command.instantiate();
	command->set_command(p_command);
	return command;
}

static Ref<VideoCommand> make_play(const String &p_path, float p_position = 0.0f) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_PLAY);
	command->set_stream_path(p_path);
	command->set_position(p_position);
	return command;
}

static Ref<VideoCommand> make_play_track(int p_index) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_PLAY_TRACK);
	command->set_track_index(p_index);
	return command;
}

static Ref<VideoCommand> make_volume(float p_volume_db, float p_fade_time = -1.0f) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_SET_VOLUME);
	command->set_volume_db(p_volume_db);
	command->set_fade_time(p_fade_time);
	return command;
}

static Ref<VideoCommand> make_speed(float p_speed) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_SET_SPEED);
	command->set_speed_scale(p_speed);
	return command;
}

static Ref<VideoCommand> make_seek(float p_position) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_SEEK);
	command->set_position(p_position);
	return command;
}

static Ref<VideoCommand> make_change(const String &p_path, const String &p_transition_path = String()) {
	const Ref<VideoCommand> command = make_command(VideoCommand::COMMAND_TRANSITION_TO);
	command->set_stream_path(p_path);
	command->set_transition_path(p_transition_path);
	return command;
}

static void process(double p_seconds) {
	SceneTree::get_singleton()->process(p_seconds);
}

// A player in the tree. With a stream, it plays since a quarter of a second.
struct Player {
	VideoStreamPlayer *node = memnew(VideoStreamPlayer);

	Player(const Ref<VideoStream> &p_stream = Ref<VideoStream>()) {
		node->set_name("TV");
		SceneTree::get_singleton()->get_root()->add_child(node);
		if (p_stream.is_valid()) {
			node->set_stream(p_stream);
			node->play();
			process(0.25);
		}
	}

	~Player() {
		SceneTree::get_singleton()->set_pause(false);
		memdelete(node);
	}

	Error run(VideoCommand::Command p_command) { return node->execute(make_command(p_command)); }

	// What a command can change, in one text.
	String get_state() const {
		return vformat("track %d, position %.2f, playing %s, paused %s, %.2f dB, speed %.2f, changes %s",
				node->get_current_track_index(), node->get_stream_position(), node->is_playing(), node->is_paused(), node->get_volume_db(), node->get_speed_scale(), node->is_transitioning());
	}
};

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-1: A command has the same result as the call it stands for") {
	const Ref<Film> film = make_film(FILM_PATH);
	Player by_command(make_playlist(4));
	Player by_call(make_playlist(4));
	VideoStreamPlayer *called = by_call.node;
	by_command.node->execute(make_play_track(1));
	called->play_track(1);
	process(1.5);

	Ref<VideoCommand> command;
	SUBCASE("Play") {
		command = make_play(FILM_PATH, 7.5f);
		called->set_stream(film);
		called->play();
		called->set_stream_position(7.5);
	}
	SUBCASE("Stop") {
		command = make_command(VideoCommand::COMMAND_STOP);
		called->stop();
	}
	SUBCASE("Pause") {
		command = make_command(VideoCommand::COMMAND_PAUSE);
		called->set_paused(true);
	}
	SUBCASE("Play Track") {
		command = make_play_track(3);
		called->play_track(3);
	}
	SUBCASE("Play Next") {
		command = make_command(VideoCommand::COMMAND_PLAY_NEXT);
		called->play_next_track();
	}
	SUBCASE("Play Previous") {
		command = make_command(VideoCommand::COMMAND_PLAY_PREVIOUS);
		called->play_previous_track();
	}
	SUBCASE("Set Volume") {
		command = make_volume(-12.0f);
		called->set_volume_db(-12.0f);
	}
	SUBCASE("Set Speed") {
		command = make_speed(0.5f);
		called->set_speed_scale(0.5f);
	}
	SUBCASE("Seek") {
		command = make_seek(20.0f);
		called->set_stream_position(20.0);
	}
	SUBCASE("Restart Track") {
		command = make_command(VideoCommand::COMMAND_RESTART_TRACK);
		called->restart_track();
	}
	SUBCASE("Finish Track") {
		command = make_command(VideoCommand::COMMAND_FINISH_TRACK);
		called->finish_track();
	}
	SUBCASE("Transition To") {
		command = make_change(FILM_PATH);
		called->transition_to(film);
	}

	const String before = by_command.get_state();
	CHECK(by_command.node->execute(command) == OK);
	CHECK(by_command.get_state() == by_call.get_state());
	CHECK(by_command.get_state() != before);
	process(0.5);
	CHECK(by_command.get_state() == by_call.get_state());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-2: A list runs to its end and returns the first error") {
	Player player(make_playlist(4));
	Ref<VideoCommands> list;
	list.instantiate();
	CHECK(player.node->execute_commands(list) == OK);

	list->add_command(make_command(VideoCommand::COMMAND_PLAY_NEXT));
	list->add_command(make_command(VideoCommand::COMMAND_PLAY_NEXT));
	CHECK(player.node->execute_commands(list) == OK);
	CHECK(player.node->get_current_track_index() == 2);

	ErrorText errors;
	list->set_commands({ make_change(MISSING_PATH), Ref<VideoCommand>(), make_speed(0.0f), make_volume(-6.0f) });
	CHECK(player.node->execute_commands(list) == ERR_FILE_NOT_FOUND);
	CHECK(errors.texts.size() == 3);
	CHECK(player.node->get_volume_db() == doctest::Approx(-6.0));

	errors.texts.clear();
	CHECK(player.node->execute_commands(Ref<VideoCommands>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.texts.size() == 1);
}

static void clear_list(bool p_playing, const Ref<VideoCommands> &p_list) {
	p_list->get_commands().clear();
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-2: A handler that changes the list does not change the run") {
	Player player(make_film());
	Ref<VideoCommands> list;
	list.instantiate();
	list->set_commands({ make_command(VideoCommand::COMMAND_STOP), make_volume(-6.0f) });
	player.node->connect("playing_changed", callable_mp_static(&clear_list).bind(list), Object::CONNECT_ONE_SHOT);
	CHECK(player.node->execute_commands(list) == OK);
	CHECK(list->get_commands().is_empty());
	CHECK(player.node->get_volume_db() == doctest::Approx(-6.0));
}

static FreeableVideoPlayer *freed_player = nullptr;

static void free_player(bool p_playing) {
	freed_player->free();
}

static void free_player_with_new_film(const Ref<VideoStream> &p_stream) {
	freed_player->free();
}

static void remove_player_with_new_film(const Ref<VideoStream> &p_stream, Node *p_player) {
	p_player->get_parent()->remove_child(p_player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-2: A signal may free the player while its commands run") {
	const Ref<Film> film = make_film(FILM_PATH);
	FreeableVideoPlayer freeable;
	freed_player = &freeable;
	VideoStreamPlayer *player = freeable.node;
	player->set_name("TV");
	const ObjectID player_id = player->get_instance_id();
	Ref<VideoCommands> list;
	list.instantiate();
	ErrorText errors;
	// The engine advises against it, by an error of its own that comes first.
	const auto take_engine_error = [&errors]() {
		REQUIRE(errors.texts.size() >= 1);
		CHECK(errors.texts[0].contains(FreeableVideoPlayer::SIGNAL_ERROR));
		errors.texts.remove_at(0);
	};

	SUBCASE("The rest of the list does not run") {
		player->set_stream(film);
		player->play();
		player->connect("playing_changed", callable_mp_static(&free_player), Object::CONNECT_ONE_SHOT);
		list->set_commands({ make_command(VideoCommand::COMMAND_STOP), make_volume(-6.0f), make_volume(-3.0f) });
		CHECK(player->execute_commands(list) == ERR_UNCONFIGURED);
		take_engine_error();
		CHECK(errors.take() == "The player 'TV' was freed by a signal of command 1. 2 more did not run.");
	}
	SUBCASE("The new film does not play") {
		player->connect("stream_changed", callable_mp_static(&free_player_with_new_film), Object::CONNECT_ONE_SHOT);
		CHECK(player->execute(make_play(FILM_PATH)) == ERR_UNAVAILABLE);
		take_engine_error();
		CHECK(errors.take() == "'Play' ended early: the player 'TV' was freed by a signal.");
	}
	SUBCASE("The command that freed it was done") {
		player->set_stream(film);
		player->connect("playing_changed", callable_mp_static(&free_player), Object::CONNECT_ONE_SHOT);
		CHECK(player->execute(make_play("", 3.0f)) == OK);
		take_engine_error();
		CHECK(errors.texts.is_empty());
	}
	CHECK(ObjectDB::get_instance(player_id) == nullptr);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-3, REQ-14: A film frees the player while a command opens it") {
	const Ref<Film> film = make_film(FILM_PATH);
	for (const Ref<VideoCommand> &command : { make_play(FILM_PATH), make_change(FILM_PATH) }) {
		FreeableVideoPlayer freeable;
		freeable.node->set_name("TV");
		film->freed_player = &freeable;
		ErrorText errors;
		CHECK(freeable.node->execute(command) == ERR_UNAVAILABLE);
		CHECK(errors.take() == vformat("'%s' ended early: the player 'TV' was freed while the film was opened.", VideoCommand::get_command_label(command->get_command())));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-3: A signal takes the player out of the tree before the new film plays") {
	const Ref<Film> film = make_film(FILM_PATH);
	Player player;
	player.node->connect("stream_changed", callable_mp_static(&remove_player_with_new_film).bind(player.node), Object::CONNECT_ONE_SHOT);
	ErrorText errors;
	CHECK(player.node->execute(make_play(FILM_PATH)) == ERR_UNAVAILABLE);
	CHECK(errors.take() == "'Play' ended early: a signal took the player 'TV' out of the scene tree.");
	CHECK_FALSE(player.node->is_playing());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-3, REQ-9: A position past the end ends the film, as at its end") {
	const Ref<Film> film = make_film(FILM_PATH);
	const float end = FilmPlayback::LENGTH;
	SUBCASE("A film alone") {
		for (const Ref<VideoCommand> &command : { make_seek(end), make_seek(end + 50.0f), make_play("", end + 50.0f), make_play(FILM_PATH, end) }) {
			Player player(film);
			SIGNAL_WATCH(player.node, "finished");
			CHECK(player.node->execute(command) == OK);
			CHECK_FALSE(player.node->is_playing());
			SIGNAL_CHECK("finished", { {} });
			process(0.1);
			SIGNAL_CHECK_FALSE("finished");
			SIGNAL_UNWATCH(player.node, "finished");
		}
	}
	SUBCASE("A film that repeats") {
		Player player(film);
		player.node->set_loop(true);
		CHECK(player.node->execute(make_seek(end)) == OK);
		CHECK(player.node->is_playing());
		CHECK(player.node->get_stream_position() == 0.0);
	}
	SUBCASE("A playlist") {
		const Ref<VideoStreamPlaylist> list = make_playlist(2);
		Player player(list);
		SIGNAL_WATCH(player.node, "finished");
		CHECK(player.node->execute(make_seek(end + 50.0f)) == OK);
		CHECK(player.node->is_playing());
		CHECK(player.node->get_current_track_index() == 1);

		// After the last film comes the first one, unless the list has an end.
		CHECK(list->has_loop());
		CHECK(player.node->execute(make_seek(end + 50.0f)) == OK);
		CHECK(player.node->is_playing());
		CHECK(player.node->get_current_track_index() == 0);
		SIGNAL_CHECK_FALSE("finished");

		list->set_loop(false);
		CHECK(player.node->execute(make_play_track(1)) == OK);
		CHECK(player.node->execute(make_seek(end + 50.0f)) == OK);
		CHECK_FALSE(player.node->is_playing());
		SIGNAL_CHECK("finished", { {} });
		SIGNAL_UNWATCH(player.node, "finished");
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-3: Play takes a file or the film that is set, from a position") {
	const Ref<Film> film = make_film(FILM_PATH);
	Player player;
	{
		ErrorText errors;
		CHECK(player.node->execute(make_play("")) == ERR_UNCONFIGURED);
		CHECK(errors.take() == "'Play' needs a stream on the player 'TV'.");
	}
	CHECK(player.node->execute(make_play(FILM_PATH, 12.5f)) == OK);
	CHECK(player.node->get_stream() == film);
	CHECK(player.node->is_playing());
	CHECK(player.node->get_stream_position() == 12.5);

	player.node->stop();
	CHECK(player.node->execute(make_play("", 3.0f)) == OK);
	CHECK(player.node->get_stream() == film);
	CHECK(player.node->is_playing());
	CHECK(player.node->get_stream_position() == 3.0);

	CHECK(player.node->execute(make_play("", -3.0f)) == OK);
	CHECK(player.node->get_stream_position() == 0.0);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-4: Stop, pause, resume and toggle") {
	const Ref<Film> film = make_film();
	Player player(film);
	CHECK(player.run(VideoCommand::COMMAND_PAUSE) == OK);
	CHECK(player.node->is_paused());
	CHECK(player.run(VideoCommand::COMMAND_RESUME) == OK);
	CHECK_FALSE(player.node->is_paused());
	CHECK(player.node->is_playing());
	CHECK(player.run(VideoCommand::COMMAND_STOP) == OK);
	CHECK_FALSE(player.node->is_playing());
	CHECK(player.run(VideoCommand::COMMAND_STOP) == OK);

	// Toggle uses no fields, also if the file has values for them.
	const Ref<VideoCommand> toggle = make_play(MISSING_PATH, 8.0f);
	toggle->set_command(VideoCommand::COMMAND_TOGGLE);
	CHECK(player.node->execute(toggle) == OK);
	CHECK(player.node->is_playing());
	CHECK(player.node->get_stream() == film);
	CHECK(player.node->get_stream_position() == 0.0);
	CHECK(player.node->execute(toggle) == OK);
	CHECK_FALSE(player.node->is_playing());

	player.node->play();
	player.node->set_paused(true);
	CHECK(player.node->execute(toggle) == OK);
	CHECK_FALSE(player.node->is_playing());

	Player empty;
	ErrorText errors;
	CHECK(empty.node->execute(toggle) == ERR_UNCONFIGURED);
	CHECK(errors.texts.size() == 1);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-5: Next and previous go one film") {
	Player player(make_playlist(3));
	CHECK(player.run(VideoCommand::COMMAND_PLAY_NEXT) == OK);
	CHECK(player.node->get_current_track_index() == 1);
	CHECK(player.run(VideoCommand::COMMAND_PLAY_PREVIOUS) == OK);
	CHECK(player.node->get_current_track_index() == 0);

	// Paused, the new film shows its first picture and stays paused.
	player.node->set_paused(true);
	CHECK(player.run(VideoCommand::COMMAND_PLAY_NEXT) == OK);
	CHECK(player.node->get_current_track_index() == 1);
	CHECK(player.node->is_paused());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-6: Play Track chooses a film by its number") {
	Player player(make_playlist(3));
	CHECK(player.node->execute(make_play_track(2)) == OK);
	CHECK(player.node->get_current_track_index() == 2);

	ErrorText errors;
	for (const int index : { -1, 3 }) {
		CHECK(player.node->execute(make_play_track(index)) == ERR_INVALID_PARAMETER);
		CHECK(errors.take() == vformat("'Play Track' needs a film of the playlist, got %d. The playlist has 3 films.", index));
		CHECK(player.node->get_current_track_index() == 2);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-7: A film starts again, or ends") {
	Player player(make_playlist(3));
	player.node->set_stream_position(30.0);
	CHECK(player.run(VideoCommand::COMMAND_RESTART_TRACK) == OK);
	CHECK(player.node->get_current_track_index() == 0);
	CHECK(player.node->get_stream_position() < 1.0);
	CHECK(player.node->is_playing());

	CHECK(player.run(VideoCommand::COMMAND_FINISH_TRACK) == OK);
	CHECK(player.node->get_current_track_index() == 1);
	CHECK(player.node->is_playing());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-8: A playlist command without a playlist changes nothing") {
	ErrorText errors;
	Player single(make_film());
	Player empty(make_playlist(0));
	errors.texts.clear(); // An empty playlist cannot play.
	const VideoCommand::Command commands[] = {
		VideoCommand::COMMAND_PLAY_TRACK,
		VideoCommand::COMMAND_PLAY_NEXT,
		VideoCommand::COMMAND_PLAY_PREVIOUS,
		VideoCommand::COMMAND_RESTART_TRACK,
		VideoCommand::COMMAND_FINISH_TRACK,
	};
	const String before = single.get_state();
	for (const VideoCommand::Command command : commands) {
		CAPTURE(command);
		CHECK(single.run(command) == ERR_UNAVAILABLE);
		CHECK(errors.take() == vformat("'%s' needs a VideoStreamPlaylist as stream of the player 'TV'.", VideoCommand::get_command_label(command)));
		CHECK(single.get_state() == before);

		CHECK(empty.run(command) == (command == VideoCommand::COMMAND_PLAY_TRACK ? ERR_INVALID_PARAMETER : ERR_UNAVAILABLE));
		CHECK(errors.texts.size() == 1);
		errors.texts.clear();
		CHECK_FALSE(empty.node->is_playing());
	}
	for (const VideoCommand::Command command : { VideoCommand::COMMAND_PLAY, VideoCommand::COMMAND_TOGGLE }) {
		CHECK(empty.run(command) == ERR_FILE_NOT_FOUND);
		CHECK(errors.take() == vformat("'%s' needs a film in the playlist of the player '%s'.", VideoCommand::get_command_label(command), empty.node->get_name()));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-9: Seek jumps in the film that plays") {
	Player player(make_film());
	CHECK(player.node->execute(make_seek(42.5f)) == OK);
	CHECK(player.node->get_stream_position() == 42.5);
	CHECK(player.node->execute(make_seek(-1.0f)) == OK);
	CHECK(player.node->get_stream_position() == 0.0);

	player.node->stop();
	ErrorText errors;
	CHECK(player.node->execute(make_seek(5.0f)) == ERR_UNCONFIGURED);
	CHECK(errors.take() == "'Seek' needs a film that plays on the player 'TV'.");
	CHECK(player.node->get_stream_position() == 0.0);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-10: Set Volume moves the volume over the time, a negative time sets it at once") {
	Player player(make_film());
	CHECK(player.node->execute(make_volume(-20.0f, 1.0f)) == OK);
	CHECK(player.node->get_volume_db() == doctest::Approx(0.0));
	process(0.5);
	CHECK(Math::abs(player.node->get_volume_db() + 10.0f) <= 0.5f);
	process(0.25);
	CHECK(player.node->get_volume_db() == doctest::Approx(-15.0));
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-20.0));

	for (const float at_once : { -1.0f, 0.0f }) {
		player.node->set_volume_db(0.0f);
		CHECK(player.node->execute(make_volume(-8.0f, at_once)) == OK);
		CHECK(player.node->get_volume_db() == doctest::Approx(-8.0));
	}
	player.node->execute(make_volume(-200.0f, 1.0f));
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-44.0)); // Half of the way to -80 dB.
	process(0.5);
	CHECK(player.node->get_volume_db() == -80.0f);

	// The sound can also be moved while nothing plays or the film is paused.
	player.node->stop();
	player.node->execute(make_volume(-40.0f, 1.0f));
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-60.0));
	player.node->play();
	player.node->set_paused(true);
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-40.0));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-9, REQ-10: A volume, a time or a position that is not finite changes nothing") {
	Player player(make_film(FILM_PATH));
	const String before = player.get_state();
	const float inf = Math::INF;
	const float nan = Math::NaN;
	ErrorText errors;
	for (const Ref<VideoCommand> &command : { make_volume(inf), make_volume(nan), make_volume(-6.0f, inf), make_volume(-6.0f, nan), make_seek(inf), make_seek(nan), make_play(FILM_PATH, inf) }) {
		CHECK(player.node->execute(command) == ERR_INVALID_PARAMETER);
		CHECK(errors.texts.size() == 1);
		errors.texts.clear();
		CHECK(player.get_state() == before);
	}

	CHECK(player.node->execute(make_volume(-inf)) == OK); // Silence.
	CHECK(player.node->get_volume_db() == doctest::Approx(-80.0));

	// A negative volume turns the wave around and is as loud as the positive one.
	player.node->set_volume(-1.0f);
	CHECK(player.node->execute(make_volume(-20.0f, 1.0f)) == OK);
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-10.0));
	CHECK(errors.texts.is_empty());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-11: A new move starts where the old one stands") {
	Player player(make_film());
	player.node->execute(make_volume(-20.0f, 1.0f));
	process(0.5);
	player.node->execute(make_volume(0.0f, 0.5f));
	CHECK(player.node->get_volume_db() == doctest::Approx(-10.0));
	process(0.25);
	CHECK(player.node->get_volume_db() == doctest::Approx(-5.0));

	SUBCASE("At once") {
		player.node->execute(make_volume(-3.0f));
	}
	SUBCASE("By hand, in dB") {
		player.node->set_volume_db(-3.0f);
	}
	SUBCASE("By hand, linear") {
		player.node->set_volume(Math::db_to_linear(-3.0f));
	}
	process(0.25);
	CHECK(player.node->get_volume_db() == doctest::Approx(-3.0));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-11: A move is heard without a jump") {
	SpeakerMixer mixer;
	Player player(make_film());
	mixer.mix_block();
	CHECK(mixer.is_block_constant(LOUDNESS));

	player.node->execute(make_volume(-24.0f, 1.0f));
	float level = LOUDNESS;
	for (int i = 1; i <= 4; i++) {
		process(0.25);
		const float next_level = LOUDNESS * Math::db_to_linear(-6.0f * i);
		const Vector<float> block = mixer.mix_block();
		CHECK(Math::abs(block[0] - level) < 0.001f);
		CHECK(Math::abs(block[block.size() - 1] - next_level) < 0.001f);
		float highest_step = 0.0f;
		for (int j = 1; j < block.size(); j++) {
			highest_step = MAX(highest_step, Math::abs(block[j] - block[j - 1]));
		}
		CHECK(highest_step < 0.001f);
		CHECK(mixer.is_block_constant(next_level));
		level = next_level;
	}

	// A move while nothing played does not change the start of the next film.
	player.node->stop();
	player.node->execute(make_volume(0.0f, 0.25f));
	process(0.25);
	player.node->play();
	process(0.25);
	const Vector<float> first_block = mixer.mix_block();
	CHECK(Math::abs(first_block[first_block.size() / 2] - LOUDNESS) < 0.001f);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-12: A move waits while the game is paused, unless the player runs in a pause") {
	Player player(make_film());
	player.node->execute(make_volume(-20.0f, 1.0f));
	process(0.25);
	SceneTree::get_singleton()->set_pause(true);
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-5.0));
	SceneTree::get_singleton()->set_pause(false);
	process(0.25);
	CHECK(player.node->get_volume_db() == doctest::Approx(-10.0));

	SceneTree::get_singleton()->set_pause(true);
	player.node->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	process(0.25);
	CHECK(player.node->get_volume_db() == doctest::Approx(-15.0));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-13: Set Speed takes only a speed above 0") {
	Player player(make_film());
	CHECK(player.node->execute(make_speed(0.25f)) == OK);
	CHECK(player.node->get_speed_scale() == 0.25f);

	ErrorText errors;
	CHECK(player.node->execute(make_speed(0.0f)) == ERR_INVALID_PARAMETER);
	CHECK(errors.take() == "'Set Speed' needs a speed above 0, got 0.");
	CHECK(player.node->execute(make_speed(-0.5f)) == ERR_INVALID_PARAMETER);
	CHECK(errors.take() == "'Set Speed' needs a speed above 0, got -0.5.");
	CHECK(player.node->execute(make_speed(NAN)) == ERR_INVALID_PARAMETER);
	CHECK(errors.texts.size() == 1);
	CHECK(player.node->get_speed_scale() == 0.25f);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-14: Transition To uses its own transition, or the one that the lists find") {
	const Ref<Film> film = make_film(FILM_PATH);
	const Ref<VideoStreamTransition> cut = make_transition(VideoStreamTransition::MODE_CUT, 1.0f, CUT_PATH);
	Player player(make_film());
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->set_default_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, 2.0f));
	player.node->set_transitions(list);

	SUBCASE("Its own") {
		CHECK(player.node->execute(make_change(FILM_PATH, CUT_PATH)) == OK);
		CHECK(player.node->get_stream() == film);
		process(0.25);
		CHECK_FALSE(player.node->is_transitioning());
	}
	SUBCASE("From the lists") {
		CHECK(player.node->execute(make_change(FILM_PATH)) == OK);
		CHECK(player.node->get_stream() == film);
		process(0.25);
		process(1.25);
		CHECK(player.node->is_transitioning()); // Without a list it is over after one second.
		process(1.0);
		CHECK_FALSE(player.node->is_transitioning());
	}
	CHECK(player.node->is_playing());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-15: A bad file changes nothing, and the error has its path") {
	const Ref<Film> film = make_film(FILM_PATH);
	const Ref<VideoStreamTransition> cut = make_transition(VideoStreamTransition::MODE_CUT, 1.0f, CUT_PATH);
	Player player(make_film());
	const Ref<VideoStream> old_film = player.node->get_stream();
	const String before = player.get_state();

	struct BadFile {
		Ref<VideoCommand> command;
		String text;
	};
	const BadFile bad_files[] = {
		{ make_play(MISSING_PATH), "'Play' cannot load '" + String(MISSING_PATH) + "'. The film goes on." },
		{ make_play(CUT_PATH), "'Play' cannot load '" + String(CUT_PATH) + "'. The film goes on." },
		{ make_change(""), "'Transition To' needs the path of a film. The film goes on." },
		{ make_change(MISSING_PATH), "'Transition To' cannot load '" + String(MISSING_PATH) + "'. The film goes on." },
		{ make_change(CUT_PATH), "'Transition To' cannot load '" + String(CUT_PATH) + "'. The film goes on." },
		{ make_change(FILM_PATH, MISSING_PATH), "'Transition To' cannot load '" + String(MISSING_PATH) + "'. The film goes on." },
		{ make_change(FILM_PATH, FILM_PATH), "'Transition To' cannot load '" + String(FILM_PATH) + "'. The film goes on." },
	};
	ErrorText errors;
	for (const BadFile &bad_file : bad_files) {
		CAPTURE(bad_file.text);
		CHECK(player.node->execute(bad_file.command) == ERR_FILE_NOT_FOUND);
		CHECK(errors.take() == bad_file.text);
		CHECK(player.node->get_stream() == old_film);
		CHECK(player.get_state() == before);
	}

	// A file that loads but holds no film to show.
	const Ref<Film> broken_film = make_film("res://video_commands/text.ogv");
	broken_film->is_broken = true;
	const Ref<VideoStreamPlaylist> broken_list = make_playlist(0);
	broken_list->add_stream(broken_film);
	broken_list->set_path("res://video_commands/broken_list.tres");
	for (const String &path : { broken_film->get_path(), broken_list->get_path() }) {
		CHECK(player.node->execute(make_play(path)) == ERR_FILE_NOT_FOUND);
		CHECK(errors.take() == vformat("'Play' cannot open '%s'. The film goes on.", path));
		CHECK(player.node->get_stream() == old_film);
		CHECK(player.get_state() == before);
	}
	{
		Player stopped;
		stopped.node->set_stream(broken_film);
		CHECK(stopped.run(VideoCommand::COMMAND_TOGGLE) == ERR_FILE_NOT_FOUND);
		CHECK(errors.take() == vformat("'Toggle' cannot open the stream of the player '%s'. Nothing was changed.", stopped.node->get_name()));
	}
	const Ref<VideoStreamPlaylist> no_films = make_playlist(0);
	no_films->set_path("res://video_commands/no_films.tres");
	CHECK(player.node->execute(make_change(no_films->get_path())) == ERR_FILE_NOT_FOUND);
	CHECK(errors.take() == "The playlist is empty. The old film goes on.");
	CHECK(player.get_state() == before);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-16: Outside the tree nothing changes, and leaving it ends a move") {
	Player player(make_playlist(3));
	Node *root = player.node->get_parent();
	player.node->execute(make_volume(-20.0f, 1.0f));
	process(0.5);
	root->remove_child(player.node);
	CHECK_FALSE(player.node->is_processing_internal());

	const String before = player.get_state();
	{
		ErrorText errors;
		for (int i = 0; i <= (int)VideoCommand::COMMAND_TRANSITION_TO; i++) {
			CAPTURE(i);
			CHECK(player.run((VideoCommand::Command)i) == ERR_UNCONFIGURED);
			CHECK(errors.take() == "The player 'TV' is not in the scene tree. Nothing was changed.");
			CHECK(player.get_state() == before);
		}
	}
	root->add_child(player.node);
	process(0.5);
	CHECK(player.node->get_volume_db() == doctest::Approx(-10.0));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-1: No command and an unknown one change nothing") {
	Player player(make_film());
	const String before = player.get_state();
	ErrorText errors;
	CHECK(player.node->execute(Ref<VideoCommand>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.texts.size() == 1);
	for (const int value : { -1, 14 }) {
		errors.texts.clear();
		CHECK(player.run((VideoCommand::Command)value) == ERR_INVALID_PARAMETER);
		CHECK(errors.take() == vformat("%d is not a valid video command. The film goes on.", value));
	}
	CHECK(player.node->execute(make_volume(NAN)) == ERR_INVALID_PARAMETER);
	CHECK(errors.texts.size() == 1);
	CHECK(player.get_state() == before);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoCommand] REQ-23: A player without a film processes only while a move runs") {
	Player player;
	VideoStreamPlayer *node = player.node;
	CHECK_FALSE(node->is_processing_internal());
	node->execute(make_volume(-6.0f));
	CHECK_FALSE(node->is_processing_internal());
	node->execute(make_volume(-12.0f, 0.5f));
	CHECK(node->is_processing_internal());
	process(0.5);
	CHECK_FALSE(node->is_processing_internal());

	node->execute(make_volume(0.0f, 0.5f));
	node->set_volume_db(-12.0f); // By hand, with the volume that is set already.
	CHECK_FALSE(node->is_processing_internal());

	// A move does not switch off what the film needs, and a stop does not switch off the move.
	node->set_stream(make_film());
	node->play();
	node->execute(make_volume(-6.0f, 0.5f));
	process(0.5);
	CHECK(node->is_processing_internal());
	node->execute(make_volume(0.0f, 0.5f));
	node->stop();
	CHECK(node->is_processing_internal());
	process(0.5);
	CHECK_FALSE(node->is_processing_internal());
}

} // namespace TestVideoStreamPlayerCommands
