/**************************************************************************/
/*  test_video_stream_player_playlist.cpp                                 */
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

TEST_FORCE_LINK(test_video_stream_player_playlist)

#include "core/config/project_settings.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/video_stream_playlist.h"
#include "scene/resources/video_stream_transitions.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/scene/freeable_video_player.h"
#include "tests/test_utils.h"

namespace TestVideoStreamPlayerPlaylist {

using TestAudioSpeakerMixer::SpeakerMixer;

static constexpr double STEP = 0.05;
static const char *LIST_SETTING = "video/transitions/default_list";

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorText *>(p_self)->texts.push_back(String::utf8(p_message));
	}

	// All texts since the last call.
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

// A film of a format of its own. Its first picture may come late, and its sound is on one side.
class FilmPlayback : public VideoStreamPlayback {
	Vector<float> tone;
	bool playing = false;
	bool paused = false;

public:
	Ref<ImageTexture> texture;
	double length = 100.0;
	bool is_length_known = true;
	double position = 0.0;
	int late_updates = 0; // Without a picture.
	bool broken = false;

	void set_tone(int p_side) {
		tone.resize(2 * 4096);
		for (int i = 0; i < tone.size(); i++) {
			tone.write[i] = i % 2 == p_side ? TestAudioSpeakerMixer::LOUDNESS : 0.0f;
		}
	}

	virtual void play() override { playing = true; }
	virtual void stop() override {
		playing = false;
		position = 0.0;
	}
	virtual bool is_playing() const override { return playing; }
	virtual void set_paused(bool p_paused) override { paused = p_paused; }
	virtual bool is_paused() const override { return paused; }
	virtual double get_length() const override { return is_length_known ? length : 0.0; }
	virtual double get_playback_position() const override { return position; }
	virtual void seek(double p_time) override { position = p_time; }
	virtual Ref<Texture2D> get_texture() const override { return texture; }
	virtual int get_channels() const override { return 2; }
	virtual int get_mix_rate() const override { return AudioServer::get_singleton()->get_mix_rate(); }

	FreeableVideoPlayer *freed_by_update = nullptr;

	virtual void update(double p_delta) override {
		if (freed_by_update != nullptr) {
			freed_by_update->free();
		}
		if (!playing || paused || broken) {
			return;
		}
		if (late_updates > 0) {
			late_updates--;
			return;
		}
		texture->update(Image::create_empty(texture->get_width(), texture->get_height(), false, Image::FORMAT_RGBA8));
		position += p_delta;
		if (mix_callback != nullptr) {
			mix_callback(mix_udata, tone.ptr(), tone.size() / 2); // Takes what fits.
		}
		if (position >= length) {
			playing = false;
			position = 0.0;
		}
	}
};

class Film : public VideoStream {
public:
	Size2i size = Size2i(16, 16);
	double length = 100.0;
	bool is_length_known = true;
	int side = 0;
	int late_updates = 0;
	bool broken = false;
	int times_opened = 0;
	VideoStreamPlayer *stopped_player = nullptr; // As a script of a format that stops the player while the film is opened.
	FreeableVideoPlayer *freed_player = nullptr; // The same, but it frees the player.
	bool frees_with_first_picture = false; // Else before the film is there.
	Ref<FilmPlayback> playback; // The last one.

	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		times_opened++;
		if (stopped_player != nullptr) {
			stopped_player->stop();
		}
		if (freed_player != nullptr && !frees_with_first_picture) {
			freed_player->free();
		}
		playback.instantiate();
		playback->texture.instantiate();
		playback->broken = broken;
		if (!broken) {
			playback->texture->set_image(Image::create_empty(size.width, size.height, false, Image::FORMAT_RGBA8));
		}
		playback->length = length;
		playback->freed_by_update = frees_with_first_picture ? freed_player : nullptr;
		playback->is_length_known = is_length_known;
		playback->late_updates = late_updates;
		playback->set_tone(side);
		return playback;
	}

	double get_position() const { return playback->position; }
	bool is_open() const { return playback.is_valid() && playback->is_playing(); }
};

// Writes down what the signals of a player say, in their order.
class SignalLog : public Object {
public:
	VideoStreamPlayer *player = nullptr;
	Vector<String> names;
	Vector<int> tracks; // Every film that started.
	bool plays_again = false; // At the end.
	bool stops_at_start = false;
	bool leaves_at_start = false;

	void on_track_changed(int p_index, const Ref<VideoStream> &p_stream) {
		CHECK(player->get_current_track_index() == p_index);
		CHECK(player->get_current_track_stream() == p_stream);
		names.push_back(vformat("track %d", p_index));
		tracks.push_back(p_index);
	}
	void on_stream_changed(const Ref<VideoStream> &p_stream) { names.push_back("stream_changed"); }
	void on_transition_finished() { names.push_back("transition_finished"); }
	void on_playing_changed(bool p_playing) {
		names.push_back(p_playing ? "playing" : "not playing");
		if (p_playing && stops_at_start) {
			player->stop();
		}
		if (p_playing && leaves_at_start) {
			SceneTree::get_singleton()->get_root()->remove_child(player);
		}
	}
	void on_finished() {
		names.push_back("finished");
		if (plays_again && names.size() < 20) { // The limit: a fault here is no crash of all tests.
			player->play();
		}
	}

	String take() {
		const String taken = String(", ").join(names);
		names.clear();
		return taken;
	}
};

static Ref<Film> make_film(double p_length = 100.0, int p_side = 0) {
	Ref<Film> film;
	film.instantiate();
	film->length = p_length;
	film->side = p_side;
	return film;
}

static Vector<Ref<Film>> make_films(int p_count, double p_length = 100.0) {
	Vector<Ref<Film>> films;
	for (int i = 0; i < p_count; i++) {
		films.push_back(make_film(p_length, i % 2));
	}
	return films;
}

static Ref<VideoStreamTransition> make_transition(VideoStreamTransition::Mode p_mode, float p_duration) {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(p_mode);
	transition->set_duration(p_duration);
	transition->set_fade_out_duration(p_duration);
	transition->set_fade_in_duration(p_duration);
	return transition;
}

static Ref<VideoStreamTransitions> make_transitions(const Ref<VideoStreamTransition> &p_default = Ref<VideoStreamTransition>()) {
	Ref<VideoStreamTransitions> transitions;
	transitions.instantiate();
	transitions->set_default_transition(p_default);
	return transitions;
}

static void add_rule(const Ref<VideoStreamTransitions> &p_transitions, const String &p_from, const String &p_to, float p_duration) {
	Ref<VideoStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(p_from);
	rule->set_to_path(p_to);
	rule->set_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, p_duration));
	p_transitions->add_rule(rule);
}

static void next_frames(int p_count = 1) {
	for (int i = 0; i < p_count; i++) {
		SceneTree::get_singleton()->process(STEP);
	}
}

static bool is_near(double p_value, double p_expected, double p_tolerance) {
	return Math::abs(p_value - p_expected) <= p_tolerance;
}

// A player in the tree with a playlist, and the log of its signals. It does not play yet.
struct ListPlayer {
	Ref<VideoStreamPlaylist> list;
	VideoStreamPlayer *node = memnew(VideoStreamPlayer);
	SignalLog *log = memnew(SignalLog);

	ListPlayer(const Vector<Ref<Film>> &p_films, bool p_loop = false) {
		TypedArray<VideoStream> streams;
		for (const Ref<Film> &film : p_films) {
			streams.push_back(film);
		}
		list.instantiate();
		list->set_streams(streams);
		list->set_loop(p_loop);
		node->set_buffering_msec(2000);
		node->set_stream(list);
		SceneTree::get_singleton()->get_root()->add_child(node);
		log->player = node;
		node->connect("track_changed", callable_mp(log, &SignalLog::on_track_changed));
		node->connect("stream_changed", callable_mp(log, &SignalLog::on_stream_changed));
		node->connect("transition_finished", callable_mp(log, &SignalLog::on_transition_finished));
		node->connect("playing_changed", callable_mp(log, &SignalLog::on_playing_changed));
		node->connect("finished", callable_mp(log, &SignalLog::on_finished));
	}

	~ListPlayer() {
		memdelete(node);
		memdelete(log);
	}

	void play() {
		node->play();
		CHECK(log->take() == "playing, track 0");
	}

	void set_crossfade(float p_duration) {
		node->set_transitions(make_transitions(make_transition(VideoStreamTransition::MODE_CROSSFADE, p_duration)));
	}

	int get_index() const { return node->get_current_track_index(); }

	// Until so many films have started since the player was made. Returns the frames.
	int wait_for_tracks(int p_count, int p_limit = 1000) const {
		int frames = 0;
		while (log->tracks.size() < p_count && frames < p_limit) {
			next_frames();
			frames++;
		}
		CHECK(log->tracks.size() == p_count);
		return frames;
	}

	void wait_for_end(int p_limit = 1000) const {
		for (int i = 0; i < p_limit && !log->names.has("finished"); i++) {
			next_frames();
		}
		CHECK(log->names.has("finished"));
	}

	// How many frames the running change still needs.
	int count_frames(int p_limit = 200) const {
		int frames = 0;
		while (node->is_transitioning() && frames < p_limit) {
			next_frames();
			frames++;
		}
		return frames;
	}
};

// The loudness of the films with the sides 0 and 1.
static Vector2 get_levels(SpeakerMixer &r_mixer) {
	r_mixer.mix_all_outputs();
	const Vector<float> levels = r_mixer.get_levels();
	return Vector2(levels[0], levels[1]);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-1 REQ-2 REQ-27 Films of any format follow each other, with a picture in every frame") {
	const Vector<Ref<Film>> films = make_films(3, 0.5);
	films[0]->size = Size2i(16, 8);
	films[1]->size = Size2i(32, 48);
	films[1]->late_updates = 4; // As a format that decodes slowly.
	films[2]->size = Size2i(8, 24);
	ListPlayer player(films, true);
	Ref<DrawableTexture2D> screen;
	screen.instantiate();
	player.node->set_target_texture(screen);
	player.node->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_DIRECT_AND_TEXTURE);

	SUBCASE("Cut") {
	}
	SUBCASE("Crossfade") {
		player.set_crossfade(0.2f);
	}
	SUBCASE("Through a color") {
		player.node->set_transitions(make_transitions(make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.1f)));
	}

	player.play();
	for (int i = 0; i < 80; i++) {
		REQUIRE(player.node->get_shown_picture().is_valid());
		REQUIRE(player.get_index() >= 0);
		const Size2 size = films[player.get_index()]->size;
		CHECK(player.node->get_shown_picture()->get_size() == size);
		CHECK(screen->get_size() == size);
		CHECK(player.node->is_playing());
		next_frames();
	}
	REQUIRE(player.log->tracks.size() >= 5);
	for (int i = 0; i < player.log->tracks.size(); i++) {
		CHECK(player.log->tracks[i] == i % 3);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-3 REQ-36 In a random order, each film comes once per round and never twice in a row") {
	const int count = 4;
	ListPlayer player(make_films(count, 0.1), true);
	player.list->set_shuffle(true);
	player.node->play();
	const int rounds = 12;
	player.wait_for_tracks(rounds * count);

	const Vector<int> tracks = player.log->tracks;
	int rounds_in_list_order = 0;
	for (int i = 0; i < rounds; i++) {
		int films_of_round = 0;
		bool in_list_order = true;
		for (int j = 0; j < count; j++) {
			films_of_round |= 1 << tracks[i * count + j];
			in_list_order = in_list_order && tracks[i * count + j] == j;
		}
		CHECK(films_of_round == (1 << count) - 1);
		rounds_in_list_order += in_list_order ? 1 : 0;
	}
	CHECK(rounds_in_list_order < rounds);
	for (int i = 1; i < tracks.size(); i++) {
		CHECK(tracks[i] != tracks[i - 1]);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-3 A random order without a repeat plays each film once") {
	ListPlayer player(make_films(5, 0.1));
	player.list->set_shuffle(true);
	player.node->play();
	player.wait_for_end();
	Vector<int> tracks = player.log->tracks;
	tracks.sort();
	CHECK(tracks == Vector<int>({ 0, 1, 2, 3, 4 }));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-40 In a random order, a film that repeats keeps the round") {
	ListPlayer player(make_films(5, 0.2), true);
	player.list->set_shuffle(true);
	player.node->play();
	player.node->play_next_track();
	player.list->set_loop_track(true);
	player.wait_for_tracks(5);
	const Vector<int> &tracks = player.log->tracks;
	const int first = tracks[0];
	const int second = tracks[1];
	CHECK(first != second);
	for (int i = 2; i < 5; i++) {
		CHECK(tracks[i] == second);
	}

	player.node->play_previous_track();
	CHECK(player.get_index() == first);
	player.node->play_next_track();
	CHECK(player.get_index() == second);

	player.list->set_loop_track(false);
	player.log->tracks.clear();
	player.wait_for_tracks(3);
	Vector<int> round = { first, second };
	round.append_array(player.log->tracks);
	round.sort();
	CHECK(round == Vector<int>({ 0, 1, 2, 3, 4 }));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-5 A signal for every film, and one at the end") {
	const Vector<Ref<Film>> films = make_films(3, 0.5);
	ListPlayer player(films);
	CHECK(player.get_index() == -1);
	CHECK(player.node->get_current_track_stream().is_null());

	player.play();
	player.wait_for_end();
	CHECK(player.log->take() == "track 1, transition_finished, track 2, transition_finished, not playing, finished");
	CHECK_FALSE(player.node->is_playing());
	CHECK(player.get_index() == -1);
	CHECK(player.node->get_current_track_stream().is_null());
	CHECK(player.node->get_stream() == player.list);
	CHECK(player.node->get_shown_picture() == films[2]->playback->texture); // The last picture stays.

	next_frames(30);
	CHECK(player.log->take().is_empty());
	player.play(); // From the first film again.
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-4 REQ-43 A new list starts again after its last film") {
	const Vector<Ref<Film>> films = make_films(2, 0.5);
	Ref<VideoStreamPlaylist> new_list;
	new_list.instantiate();
	ListPlayer player(films, new_list->has_loop());
	player.play();
	player.wait_for_tracks(6);
	CHECK(player.log->tracks == Vector<int>({ 0, 1, 0, 1, 0, 1 }));
	CHECK_FALSE(player.log->names.has("finished"));
	CHECK_FALSE(player.log->names.has("not playing"));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-6 A script goes to any film, with the change of a film that ends") {
	ListPlayer player(make_films(4));
	SUBCASE("While a film plays") {
		player.set_crossfade(0.5f);
		player.play();
		next_frames(5);
		player.node->play_track(2);
		CHECK(player.get_index() == 2);
		CHECK(player.node->is_transitioning());
		CHECK(is_near(player.count_frames(), 10, 1));
		CHECK(player.log->take() == "track 2, transition_finished");
		player.node->play_track(0);
		player.count_frames();
		CHECK(player.get_index() == 0);
	}
	SUBCASE("If nothing plays") {
		player.node->play_track(3);
		CHECK(player.log->take() == "playing, track 3");
		player.node->play_next_track();
		CHECK(player.log->take() == "not playing, finished");
	}
	SUBCASE("In a random order, the films that were not shown still come") {
		player.list->set_shuffle(true);
		player.node->play();
		const int first = player.get_index();
		player.node->play_track((first + 1) % 4);
		player.node->play_next_track();
		player.node->play_next_track();
		Vector<int> tracks = player.log->tracks;
		tracks.sort();
		CHECK(tracks == Vector<int>({ 0, 1, 2, 3 }));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-7 REQ-8 Forward and back by any amount, around the ends of a list that repeats") {
	ListPlayer player(make_films(3), true);
	player.play();
	struct Step {
		int amount;
		int index;
	};
	for (const Step &step : { Step{ 1, 1 }, Step{ 2, 0 }, Step{ 7, 1 }, Step{ -1, 0 }, Step{ -1, 2 }, Step{ -8, 0 }, Step{ -4, 2 }, Step{ 1, 0 } }) {
		if (step.amount > 0) {
			player.node->play_next_track(step.amount);
		} else {
			player.node->play_previous_track(-step.amount);
		}
		CHECK(player.log->take() == vformat("track %d, transition_finished", step.index));
		CHECK(player.get_index() == step.index);
		next_frames();
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-9 Without a repeat, forward ends the list and back stops at the first film") {
	const Vector<Ref<Film>> films = make_films(3);
	ListPlayer player(films);
	player.play();
	player.node->play_next_track(2);
	CHECK(player.log->take() == "track 2, transition_finished");
	player.node->play_previous_track(9);
	CHECK(player.log->take() == "track 0, transition_finished");

	next_frames(5);
	const double position = films[0]->get_position();
	CHECK(position > 0.0);
	player.node->play_previous_track();
	CHECK(films[0]->get_position() == position);
	CHECK(player.log->take().is_empty());

	SUBCASE("From the last film") {
		player.node->play_track(2);
		player.log->names.clear();
		player.node->play_next_track();
	}
	SUBCASE("By more films than there are") {
		player.node->play_next_track(5);
	}
	CHECK(player.log->take() == "not playing, finished");
	CHECK_FALSE(player.node->is_playing());
	CHECK(player.get_index() == -1);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-10 In a random order, back leads through the films that were shown") {
	ListPlayer player(make_films(4), true);
	player.list->set_shuffle(true);
	player.node->play();
	Vector<int> seen = { player.get_index() };
	for (int i = 0; i < 6; i++) { // Into the second round.
		player.node->play_next_track();
		seen.push_back(player.get_index());
	}
	for (int i = 5; i >= 0; i--) {
		player.node->play_previous_track();
		CHECK(player.get_index() == seen[i]);
	}
	for (int i = 1; i < 7; i++) {
		player.node->play_next_track();
		CHECK(player.get_index() == seen[i]);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-11 A call that leads to the same place lets the film go on") {
	int count = 3;
	SUBCASE("Three films") {
	}
	SUBCASE("One film") {
		count = 1;
	}
	const Vector<Ref<Film>> films = make_films(count);
	ListPlayer player(films, true);
	player.play();
	next_frames(5);
	const double position = films[0]->get_position();
	player.node->play_next_track(count);
	player.node->play_previous_track(count);
	player.node->play_track(0);
	CHECK(films[0]->get_position() == position);
	CHECK(films[0]->times_opened == 1);
	CHECK(player.log->take().is_empty());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-12 Two quick calls count from the film that comes in") {
	const Vector<Ref<Film>> films = make_films(4);
	ListPlayer player(films);
	int frames_between = 0;
	SUBCASE("Cut") {
	}
	SUBCASE("Crossfade") {
		player.set_crossfade(0.5f);
		frames_between = 3;
	}
	SUBCASE("Through a color, before the new film started") {
		player.node->set_transitions(make_transitions(make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f)));
		frames_between = 3;
	}
	player.play();
	player.node->play_next_track();
	next_frames(frames_between);
	player.node->play_next_track();
	player.count_frames();
	CHECK(player.get_index() == 2);
	CHECK(player.node->is_playing());
	CHECK_FALSE(films[0]->is_open());
	CHECK_FALSE(films[1]->is_open());
	CHECK(films[2]->is_open());

	player.node->play_previous_track();
	next_frames(frames_between);
	player.node->play_previous_track();
	player.count_frames();
	CHECK(player.get_index() == 0);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-13 A wrong call gives an error and changes nothing") {
	const Vector<Ref<Film>> films = make_films(3);
	ListPlayer player(films);
	player.play();
	next_frames(5);
	const double position = films[0]->get_position();
	{
		ErrorText errors;
		player.node->play_track(3);
		CHECK(errors.take() == "Track 3 is not in the playlist, it has 3 films.");
		player.node->play_track(-1);
		CHECK(errors.take() == "Track -1 is not in the playlist, it has 3 films.");
		player.node->play_next_track(-1);
		CHECK(errors.take() == "The amount must not be negative.");
		player.node->play_previous_track(-2);
		CHECK(errors.take() == "The amount must not be negative.");
		player.node->play_next_track(0);
		player.node->play_previous_track(0);
		CHECK(errors.take().is_empty());
	}
	CHECK(films[0]->get_position() == position);
	CHECK(films[0]->times_opened == 1);
	CHECK(player.log->take().is_empty());

	const auto call_all = [&](const String &p_error) {
		ErrorText errors;
		player.node->play_next_track();
		CHECK(errors.take() == p_error);
		player.node->play_previous_track();
		CHECK(errors.take() == p_error);
		player.node->play_track(0);
		CHECK(errors.take() == p_error);
		player.node->restart_track();
		CHECK(errors.take() == p_error);
		player.node->finish_track();
		CHECK(errors.take() == p_error);
	};
	ListPlayer empty_player(make_films(0));
	const Ref<Film> single_film = make_film();
	SUBCASE("An empty list") {
		player.node->set_stream(empty_player.list);
		player.log->names.clear();
		call_all("The playlist is empty.");
		CHECK_FALSE(player.node->is_playing());
	}
	SUBCASE("A film alone") {
		player.node->set_stream(single_film);
		player.node->play();
		player.log->names.clear();
		call_all("The stream of the player is not a playlist.");
		CHECK(single_film->is_open());
		CHECK(single_film->times_opened == 1);
	}
	CHECK(player.log->take().is_empty());
}

// The list of the project while it lives.
struct ProjectList {
	ProjectList(const String &p_path) {
		VideoStreamTransitions::clear_project_list();
		ProjectSettings::get_singleton()->set_setting(LIST_SETTING, p_path);
	}
	~ProjectList() {
		ProjectSettings::get_singleton()->set_setting(LIST_SETTING, "");
		VideoStreamTransitions::clear_project_list();
	}
};

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-16 Between two films, the lists are asked as for a change by script") {
	const Vector<Ref<Film>> films = make_films(3, 3.0);
	for (int i = 0; i < 3; i++) {
		films[i]->set_file(vformat("res://video_playlist_player/%d.webm", i));
	}
	ListPlayer player(films);

	SUBCASE("Nothing is found") {
		player.play();
		for (int i = 0; i < 200; i++) {
			next_frames();
			CHECK_FALSE(player.node->is_transitioning());
		}
		CHECK(player.log->take() == "track 1, transition_finished, track 2, transition_finished, not playing, finished");
	}
	SUBCASE("A rule of the player, then its general transition") {
		const Ref<VideoStreamTransitions> transitions = make_transitions(make_transition(VideoStreamTransition::MODE_CROSSFADE, 1.0f));
		add_rule(transitions, films[0]->get_file(), films[1]->get_file(), 0.5f);
		player.node->set_transitions(transitions);
		player.play();
		player.wait_for_tracks(2);
		CHECK(is_near(player.count_frames(), 10, 1));
		player.wait_for_tracks(3);
		CHECK(is_near(player.count_frames(), 20, 1));
	}
	SUBCASE("A rule of the project before the general transition of the player") {
		const Ref<VideoStreamTransitions> transitions = make_transitions();
		add_rule(transitions, films[0]->get_file(), films[1]->get_file(), 0.5f);
		const String path = TestUtils::get_temp_path("video_playlist_player_list.tres");
		REQUIRE(ResourceSaver::save(transitions, path) == OK);
		const ProjectList project(path);
		player.set_crossfade(1.0f);
		player.play();
		player.wait_for_tracks(2);
		CHECK(is_near(player.count_frames(), 10, 1));
		player.wait_for_tracks(3);
		CHECK(is_near(player.count_frames(), 20, 1));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-17 A rule names the list or the film, and the closer one counts") {
	const Vector<Ref<Film>> films = make_films(3, 3.0);
	for (int i = 0; i < 3; i++) {
		films[i]->set_file(vformat("res://video_playlist_player/%d.webm", i));
	}
	ListPlayer player(films);
	player.list->set_file("res://video_playlist_player/intro.tres");
	const Ref<VideoStreamTransitions> transitions = make_transitions();
	add_rule(transitions, player.list->get_file(), String(), 0.5f);
	SUBCASE("From film to film") {
		add_rule(transitions, films[0]->get_file(), films[1]->get_file(), 1.0f);
	}
	SUBCASE("Equally close") {
		add_rule(transitions, films[0]->get_file(), String(), 1.0f);
	}
	player.node->set_transitions(transitions);
	player.play();
	player.wait_for_tracks(2);
	CHECK(is_near(player.count_frames(), 20, 1));
	player.wait_for_tracks(3);
	CHECK(is_near(player.count_frames(), 10, 1)); // Only the rule with the list fits.
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-18 A change ends exactly with the old film") {
	bool is_through_color = false;
	SUBCASE("Crossfade") {
	}
	SUBCASE("Through a color, the fade out ends with it") {
		is_through_color = true;
	}
	for (const float speed : { 1.0f, 0.5f }) { // The second one is slow motion.
		CAPTURE(speed);
		const Vector<Ref<Film>> films = make_films(2, 2.0);
		ListPlayer player(films);
		player.node->set_speed_scale(speed);
		player.node->set_transitions(make_transitions(make_transition(is_through_color ? VideoStreamTransition::MODE_FADE_OUT_IN : VideoStreamTransition::MODE_CROSSFADE, 0.5f)));
		player.play();
		const int frames_to_new_film = player.wait_for_tracks(2);
		if (is_through_color) {
			CHECK(is_near(frames_to_new_film, 40 / speed, 2));
			CHECK_FALSE(films[0]->is_open());
			CHECK(is_near(player.count_frames(), 10 / speed, 1));
			continue;
		}
		CHECK(is_near(frames_to_new_film, 30 / speed, 2));
		CHECK(is_near(films[0]->get_position(), 1.5, 0.06));
		int frames = 0;
		int frames_of_old_film = 0;
		for (; player.node->is_transitioning() && frames < 100; frames++) {
			frames_of_old_film += films[0]->is_open() ? 1 : 0;
			next_frames();
		}
		CHECK(is_near(frames, 10 / speed, 1));
		CHECK(is_near(frames_of_old_film, frames, 1));
		CHECK_FALSE(films[0]->is_open());
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-19 A change takes at most half of the shorter film") {
	const Vector<Ref<Film>> films = { make_film(3.0), make_film(0.8), make_film(3.0) };
	ListPlayer player(films);
	player.set_crossfade(5.0f);
	player.play();
	player.wait_for_tracks(2);
	CHECK(is_near(films[0]->get_position(), 2.6, 0.06));
	CHECK(is_near(player.count_frames(), 8, 1));
	player.wait_for_tracks(3);
	CHECK(is_near(player.count_frames(), 8, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-20 A film without a known length plays to its end, then it cuts") {
	const Vector<Ref<Film>> films = make_films(2, 1.0);
	films[0]->is_length_known = false;
	ListPlayer player(films);
	player.set_crossfade(0.4f);
	player.play();
	for (int i = 0; i < 50 && player.get_index() == 0; i++) {
		CHECK_FALSE(player.node->is_transitioning());
		CHECK(films[1]->times_opened == 0);
		CHECK(films[0]->is_open());
		next_frames();
	}
	CHECK(player.log->take() == "track 1, transition_finished");
	CHECK_FALSE(player.node->is_transitioning());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-21 The same film again cuts and starts from its beginning") {
	const Ref<Film> film = make_film(0.5);
	Vector<Ref<Film>> films = { film };
	bool is_loop_track = false;
	SUBCASE("Twice in the list") {
		films.push_back(film);
	}
	SUBCASE("A list with one film") {
	}
	SUBCASE("A film that repeats") {
		films.push_back(make_film(0.5));
		is_loop_track = true;
	}
	ListPlayer player(films, true);
	player.list->set_loop_track(is_loop_track);
	player.set_crossfade(0.2f);
	player.play();
	for (int i = 0; i < 55; i++) {
		next_frames();
		CHECK_FALSE(player.node->is_transitioning());
		CHECK(player.node->is_playing());
		CHECK(player.node->get_current_track_stream() == film);
		CHECK(player.node->get_shown_picture()->get_size() == Size2(16, 16));
	}
	CHECK(player.log->tracks.size() >= 5);
	CHECK(player.log->tracks[1] == (films.size() == 2 && !is_loop_track ? 1 : 0));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-22 A film that cannot be opened is passed over with one error") {
	const Ref<Film> broken_film = make_film();
	broken_film->broken = true;
	broken_film->set_file("res://video_playlist_player/old_logo.webm");
	const String broken_text = "The film res://video_playlist_player/old_logo.webm cannot be opened. The playlist goes on with the next one.";
	const String empty_text = "The film at index 2 cannot be opened. The playlist goes on with the next one.";

	SUBCASE("At the end of a film, forward and back") {
		ListPlayer player({ make_film(1.0), broken_film, Ref<Film>(), make_film() });
		player.play();
		ErrorText errors;
		player.wait_for_tracks(2);
		CHECK(player.get_index() == 3);
		CHECK(errors.take() == broken_text + "\n" + empty_text);
		player.node->play_previous_track();
		CHECK(player.get_index() == 0);
		CHECK(errors.take() == empty_text + "\n" + broken_text);
		player.node->play_next_track();
		CHECK(player.get_index() == 3);
		CHECK(errors.texts.size() == 2);
	}
	SUBCASE("Only the film that plays can be opened") {
		ListPlayer player({ make_film(), broken_film }, true);
		player.play();
		ErrorText errors;
		player.node->play_next_track();
		CHECK(errors.take() == broken_text);
		CHECK(player.log->take().is_empty());
		CHECK(player.get_index() == 0);
	}
	SUBCASE("No film can be opened") {
		ListPlayer player({ broken_film, broken_film }, true);
		ErrorText errors;
		player.node->play();
		CHECK(errors.take() == broken_text + "\n" + broken_text);
		CHECK(player.log->take() == "finished");
		CHECK_FALSE(player.node->is_playing());
		next_frames(5);
		CHECK(errors.texts.is_empty());
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-23 The list is changed while it plays") {
	const Vector<Ref<Film>> films = make_films(3, 1.0);
	const Ref<Film> new_film = make_film(1.0);
	ListPlayer player(films);
	player.play();
	next_frames(5);

	SUBCASE("The film that plays is removed") {
		player.list->set_loop_track(true); // It is not in the list any more, so it does not repeat.
		player.list->remove_stream(0);
		CHECK(player.get_index() == -1);
		CHECK(player.node->get_current_track_stream() == films[0]);
		next_frames(5);
		CHECK(films[0]->is_open());
		CHECK(player.log->take().is_empty());
		SUBCASE("At its end") {
			player.wait_for_tracks(2);
		}
		SUBCASE("By a call") {
			player.node->finish_track();
		}
		CHECK(player.log->take() == "track 0, transition_finished");
		CHECK(player.node->get_current_track_stream() == films[1]);
	}
	SUBCASE("Another film is put in after the next one is open") {
		next_frames(9);
		CHECK(films[1]->times_opened == 1);
		player.list->insert_stream(1, new_film);
		player.wait_for_tracks(2);
		CHECK(player.node->get_current_track_stream() == new_film);
		CHECK_FALSE(films[1]->is_open());
		player.wait_for_tracks(3);
		CHECK(player.node->get_current_track_stream() == films[1]);
		CHECK(player.get_index() == 2);
	}
	SUBCASE("The film that plays is moved to the end") {
		player.list->move_stream(0, 2);
		CHECK(player.get_index() == 2);
		player.wait_for_end();
		CHECK(player.log->tracks.size() == 1);
	}
	SUBCASE("In a random order, a new film still comes in this round") {
		player.list->set_shuffle(true);
		player.list->add_stream(new_film);
		player.wait_for_end();
		Vector<int> tracks = player.log->tracks;
		tracks.sort();
		CHECK(tracks == Vector<int>({ 0, 1, 2, 3 }));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-24 After a pause, the list goes on from the same point") {
	bool is_call = false;
	SUBCASE("It goes on") {
	}
	SUBCASE("A call in the pause shows the first picture at once") {
		is_call = true;
	}
	for (const bool is_game_paused : { false, true }) {
		CAPTURE(is_game_paused);
		const Vector<Ref<Film>> films = make_films(3, 1.0);
		ListPlayer player(films);
		player.set_crossfade(0.2f);
		player.play();
		next_frames(13);
		CHECK(films[1]->times_opened == 1); // Open already.
		const double position = films[0]->get_position();
		const auto set_paused = [&](bool p_paused) {
			if (is_game_paused) {
				SceneTree::get_singleton()->set_pause(p_paused);
			} else {
				player.node->set_paused(p_paused);
			}
		};

		set_paused(true);
		next_frames(30);
		CHECK(films[0]->get_position() == position);
		CHECK(films[1]->get_position() == 0.0);
		CHECK(player.get_index() == 0);
		CHECK(player.log->tracks.size() == 1);
		player.log->names.clear();

		if (is_call) {
			player.node->play_track(2);
			CHECK(player.log->take() == "track 2, transition_finished");
			CHECK(player.node->get_shown_picture() == films[2]->playback->texture);
			next_frames(10);
			CHECK(films[2]->get_position() == 0.0);
			set_paused(false);
			next_frames(5);
			CHECK(films[2]->get_position() > 0.0);
		} else {
			set_paused(false);
			CHECK(is_near(player.wait_for_tracks(2), 3, 1));
			CHECK(films[1]->times_opened == 1);
		}
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 Other calls end the list, and no sound stays") {
	enum End {
		END_STOP,
		END_STREAM,
		END_TRANSITION,
		END_LEAVE,
	};
	End end = END_STOP;
	SUBCASE("stop()") {
	}
	SUBCASE("Another film") {
		end = END_STREAM;
	}
	SUBCASE("A change to another film") {
		end = END_TRANSITION;
	}
	SUBCASE("Leaving the scene") {
		end = END_LEAVE;
	}
	for (const bool in_change : { false, true }) { // Without a change, the next film is open already.
		CAPTURE(in_change);
		SpeakerMixer mixer;
		const Vector<Ref<Film>> films = make_films(2, 2.0);
		const Ref<Film> other_film = make_film(1.0);
		ListPlayer player(films);
		player.set_crossfade(0.5f);
		player.play();
		next_frames(in_change ? 35 : 25);
		CHECK(films[1]->times_opened == 1);
		CHECK(player.node->is_transitioning() == in_change);
		player.log->names.clear();

		switch (end) {
			case END_STOP: {
				player.node->stop();
				CHECK(player.log->take() == "not playing");
			} break;
			case END_STREAM: {
				player.node->set_stream(other_film);
			} break;
			case END_TRANSITION: {
				player.node->transition_to(other_film, make_transition(VideoStreamTransition::MODE_CUT, 0.0f));
				next_frames();
				CHECK(player.node->get_stream() == other_film);
			} break;
			case END_LEAVE: {
				SceneTree::get_singleton()->get_root()->remove_child(player.node);
			} break;
		}
		const bool is_heard = end == END_TRANSITION;
		CHECK(player.node->is_playing() == is_heard);
		CHECK_FALSE(films[0]->is_open());
		CHECK_FALSE(films[1]->is_open());
		CHECK(player.get_index() == (is_heard ? 0 : -1));
		next_frames();
		mixer.mix_all_outputs(); // The first block still moves to the new loudness.
		CHECK(get_levels(mixer).is_equal_approx(Vector2(is_heard ? 1 : 0, 0)));
		next_frames(60);
		CHECK(player.log->tracks.size() == (in_change ? 2 : 1)); // No other film of the list came.
		CHECK_FALSE(player.node->is_playing());
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A jump in time stays in the film that plays") {
	const Vector<Ref<Film>> films = make_films(2, 4.0);
	ListPlayer player(films);
	player.play();
	next_frames(5);
	player.node->set_stream_position(3.8);
	CHECK(player.get_index() == 0);
	CHECK(player.node->get_stream_length() == 4.0);
	player.wait_for_tracks(2);
	CHECK(player.log->take() == "track 1, transition_finished");
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-30 REQ-42 A film alone plays as before, and the player can repeat it") {
	const Ref<Film> film = make_film(0.5);
	ListPlayer player(make_films(0));
	player.node->set_stream(film);
	player.node->set_loop(true);
	CHECK(player.node->get_configuration_warnings().is_empty());
	player.log->names.clear();
	player.node->play();
	next_frames(35);
	CHECK(player.log->take() == "playing");
	CHECK(film->is_open());
	CHECK(film->times_opened == 1);
	CHECK(player.get_index() == 0);
	CHECK(player.node->get_current_track_stream() == film);

	player.node->set_loop(false);
	player.wait_for_end();
	CHECK(player.log->take() == "not playing, finished");
	CHECK(player.log->tracks.is_empty());
	CHECK(player.get_index() == -1);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-31 A list that cuts has one film open, and the next one just before it is needed") {
	const Vector<Ref<Film>> films = make_films(3, 2.0);
	ListPlayer player(films);
	CHECK(films[0]->times_opened == 0);
	player.play();
	for (int i = 0; i < 60 && player.get_index() == 0; i++) {
		const double rest = 2.0 - films[0]->get_position();
		if (rest > 0.52) {
			CHECK(films[1]->times_opened == 0);
		} else if (rest < 0.48) {
			CHECK(films[1]->times_opened == 1);
			CHECK(films[1]->get_position() == 0.0); // It waits, and nothing more is decoded.
		}
		CHECK(films[2]->times_opened == 0);
		next_frames();
	}
	CHECK(player.get_index() == 1);
	CHECK_FALSE(films[0]->is_open());
	CHECK(films[1]->times_opened == 1);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-32 The film that plays starts again, and the order stays") {
	const Vector<Ref<Film>> films = make_films(4);
	ListPlayer player(films);
	player.list->set_shuffle(true);
	player.set_crossfade(0.5f);
	player.node->play();
	const int first = player.get_index();
	player.node->play_next_track();
	player.count_frames();
	const int second = player.get_index();
	player.log->names.clear();
	const Ref<Film> film = films[second];
	CHECK(film->get_position() > 0.0);

	player.node->restart_track();
	CHECK(player.log->take() == vformat("track %d, transition_finished", second));
	CHECK(film->get_position() == 0.0);
	CHECK(film->is_open());
	CHECK(player.node->get_shown_picture() == film->playback->texture);
	CHECK_FALSE(player.node->is_transitioning());

	player.node->set_paused(true);
	player.node->restart_track();
	CHECK(player.log->tracks[player.log->tracks.size() - 1] == second);
	next_frames(5);
	CHECK(film->get_position() == 0.0);
	player.node->set_paused(false);

	player.node->play_previous_track();
	player.count_frames();
	CHECK(player.get_index() == first);
	player.node->play_next_track();
	player.count_frames();
	CHECK(player.get_index() == second);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-33 Ending a film goes on as at its end") {
	const Vector<Ref<Film>> films = make_films(2);
	SUBCASE("With the change to the next film, then the end of the list") {
		ListPlayer player(films);
		player.set_crossfade(0.5f);
		player.play();
		next_frames(5);
		player.node->finish_track();
		CHECK(player.node->is_transitioning());
		CHECK(is_near(player.count_frames(), 10, 1));
		CHECK(player.log->take() == "track 1, transition_finished");
		player.node->finish_track();
		CHECK(player.log->take() == "not playing, finished");
	}
	SUBCASE("The list repeats") {
		ListPlayer player(films, true);
		player.play();
		player.node->finish_track();
		player.node->finish_track();
		CHECK(player.log->take() == "track 1, transition_finished, track 0, transition_finished");
	}
	SUBCASE("The only film of a list that repeats") {
		ListPlayer player({ films[0] }, true);
		player.play();
		next_frames(5);
		player.node->finish_track();
		CHECK(player.log->take() == "track 0, transition_finished");
		CHECK(films[0]->get_position() == 0.0);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-34 REQ-35 REQ-38 REQ-39 A film that repeats") {
	const Vector<Ref<Film>> films = make_films(3, 0.5);
	bool is_loop = false;
	SUBCASE("The list does not repeat") {
	}
	SUBCASE("The list repeats too") {
		is_loop = true;
	}
	ListPlayer player(films, is_loop);
	player.list->set_loop_track(true);
	player.play();
	player.wait_for_tracks(3);
	CHECK(player.log->tracks == Vector<int>({ 0, 0, 0 }));

	// Forward leads to the next film, which then repeats.
	player.node->play_next_track();
	CHECK(player.get_index() == 1);
	player.wait_for_tracks(6);
	CHECK(player.get_index() == 1);

	// Ending it starts it again.
	next_frames(3);
	player.log->names.clear();
	player.node->finish_track();
	CHECK(player.log->take() == "track 1, transition_finished");
	CHECK(films[1]->get_position() == 0.0);
	CHECK(player.node->get_shown_picture() == films[1]->playback->texture);

	// The last film repeats too, and the list does not end.
	player.node->play_track(2);
	player.log->tracks.clear();
	player.wait_for_tracks(3);
	CHECK(player.log->tracks == Vector<int>({ 2, 2, 2 }));
	CHECK_FALSE(player.log->names.has("finished"));
	player.log->names.clear();
	player.node->play_next_track();
	CHECK(player.log->take() == (is_loop ? "track 0, transition_finished" : "not playing, finished"));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-41 Repeating a film can be turned on and off until its end") {
	const Vector<Ref<Film>> films = make_films(2, 1.0);
	ListPlayer player(films);
	player.play();
	next_frames(16);
	CHECK(films[1]->times_opened == 1); // The next film is open already.
	player.list->set_loop_track(true);
	player.wait_for_tracks(2);
	CHECK(player.get_index() == 0);
	CHECK_FALSE(films[1]->is_open());

	next_frames(16);
	player.list->set_loop_track(false);
	player.wait_for_tracks(3);
	CHECK(player.get_index() == 1);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-37 If nothing plays, starting again and ending start the list") {
	ListPlayer player(make_films(3));
	SUBCASE("Start again") {
		player.node->restart_track();
	}
	SUBCASE("End") {
		player.node->finish_track();
	}
	SUBCASE("Forward by several films") {
		player.node->play_next_track(2);
	}
	CHECK(player.log->take() == "playing, track 0");
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-37 During a change, starting again and ending count for the film that comes in") {
	const Vector<Ref<Film>> films = make_films(4);
	ListPlayer player(films);
	player.set_crossfade(0.5f);
	player.play();
	player.node->play_next_track();
	next_frames(4);
	player.log->names.clear();
	CHECK(films[1]->get_position() > 0.0);
	SUBCASE("Start again") {
		player.node->restart_track();
		CHECK(player.log->take() == "track 1");
		CHECK(films[1]->get_position() == 0.0);
		CHECK(films[0]->is_open()); // The old film still fades out.
		CHECK(is_near(player.count_frames(), 6, 1));
		CHECK(player.log->take() == "transition_finished");
		CHECK(player.get_index() == 1);
	}
	SUBCASE("End") {
		player.node->finish_track();
		player.count_frames();
		CHECK(player.log->take() == "track 2, transition_finished");
	}
	SUBCASE("End a film that repeats") {
		player.list->set_loop_track(true);
		player.node->finish_track();
		CHECK(player.log->take() == "track 1");
		CHECK(films[1]->get_position() == 0.0);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-42 The repeat of the player does nothing with a list, and the node warns") {
	const Vector<Ref<Film>> films = make_films(2, 0.5);
	ListPlayer player(films);
	CHECK(player.node->get_configuration_warnings().is_empty());
	player.node->set_loop(true);
	CHECK(player.node->get_configuration_warnings() == PackedStringArray({ "Loop does nothing with a playlist. Use Loop or Loop Track of the playlist." }));

	player.play();
	player.wait_for_end();
	CHECK(player.log->tracks == Vector<int>({ 0, 1 }));

	player.node->set_loop(false);
	CHECK(player.node->get_configuration_warnings().is_empty());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-5 REQ-22 A list without a usable film ends once, also if a script plays it again at the end") {
	const Ref<Film> broken_film = make_film();
	broken_film->broken = true;
	Vector<Ref<Film>> films;
	SUBCASE("An empty list, and it says why") {
	}
	SUBCASE("Only films that cannot be opened") {
		films = { broken_film, broken_film };
	}
	ListPlayer player(films);
	player.log->plays_again = true;
	ErrorText errors;
	player.node->play();
	CHECK(player.log->take() == "finished");
	CHECK_FALSE(player.node->is_playing());
	if (films.is_empty()) {
		CHECK(errors.texts.size() == 1);
	}
	next_frames(5);
	CHECK(player.log->take().is_empty());

	player.log->plays_again = false;
	player.list->add_stream(make_film());
	player.node->play();
	CHECK(player.log->take() == vformat("playing, track %d", films.size()));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A script stops the player while a list starts") {
	const Vector<Ref<Film>> films = make_films(2);
	ListPlayer player(films);
	SUBCASE("stop()") {
		player.log->stops_at_start = true;
	}
	SUBCASE("Leaving the scene") {
		player.log->leaves_at_start = true;
	}
	player.node->play();
	CHECK(player.log->take() == "playing, not playing");
	CHECK_FALSE(player.node->is_playing());
	CHECK_FALSE(films[0]->is_open());
	CHECK(player.get_index() == -1);

	if (player.log->leaves_at_start) {
		SceneTree::get_singleton()->get_root()->add_child(player.node);
	}
	player.log->stops_at_start = false;
	player.log->leaves_at_start = false;
	player.play();
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A film stops the player while it is opened") {
	const Vector<Ref<Film>> films = make_films(3, 1.0);
	ListPlayer player(films);
	player.play();
	films[1]->stopped_player = player.node;
	SUBCASE("By a call") {
		player.node->play_next_track();
	}
	SUBCASE("At the end of the film before") {
		next_frames(30);
	}
	CHECK(films[1]->times_opened == 1);
	CHECK(player.log->take() == "not playing");
	CHECK_FALSE(player.node->is_playing());
	CHECK_FALSE(films[1]->is_open());
	CHECK(player.get_index() == -1);
	next_frames(5);
	CHECK(player.log->take().is_empty());
	player.play();
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-1 REQ-32 A film that is over at its first picture does not hold up the list") {
	const Vector<Ref<Film>> films = make_films(3, 1.0);
	ListPlayer player(films);
	SUBCASE("The first one") {
		films[0]->length = 0.0;
		player.play();
		CHECK(player.node->is_playing());
		player.wait_for_end();
		CHECK(player.log->tracks == Vector<int>({ 0, 1, 2 }));
	}
	SUBCASE("In the middle") {
		films[1]->length = 0.0;
		player.play();
		player.wait_for_end();
		CHECK(player.log->tracks == Vector<int>({ 0, 1, 2 }));
	}
	SUBCASE("Started again") {
		player.play();
		films[0]->length = 0.0;
		player.node->restart_track();
		player.wait_for_end();
		CHECK(player.log->tracks == Vector<int>({ 0, 0, 1, 2 }));
	}
	player.log->names.clear();
	player.play();
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-3 REQ-22 In a random order that repeats, one good film is enough") {
	const Ref<Film> broken_film = make_film();
	const Ref<Film> other_broken_film = make_film();
	broken_film->broken = true;
	other_broken_film->broken = true;
	ListPlayer player({ make_film(0.1), broken_film, other_broken_film }, true);
	player.list->set_shuffle(true);
	ErrorText errors;
	player.node->play();
	for (int i = 1; i <= 200; i++) {
		errors.texts.clear();
		player.wait_for_tracks(i + 1, 50);
		CHECK(errors.texts.size() <= 2); // One for each film.
	}
	CHECK_FALSE(player.log->names.has("finished"));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-23 REQ-32 The place of the film that plays after an edit") {
	const Ref<Film> film = make_film();
	ListPlayer player({ film, make_film(), film });
	player.play();
	SUBCASE("A removed film starts again") {
		player.list->remove_stream(0);
		player.node->restart_track();
		CHECK(player.log->take() == "track -1, transition_finished");
		CHECK(player.get_index() == -1);
		CHECK(player.node->get_current_track_stream() == film);
	}
	SUBCASE("The same film is in the list twice") {
		player.node->play_track(2);
		player.log->names.clear();
		player.list->insert_stream(0, make_film());
		CHECK(player.get_index() == 3);
		player.node->restart_track();
		CHECK(player.log->take() == "track 3, transition_finished");
		player.list->remove_stream(0);
		CHECK(player.get_index() == 2);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A stop while the old film fades to the color starts no other film") {
	const Vector<Ref<Film>> films = make_films(2);
	const Vector<Ref<Film>> other_films = make_films(1);
	ListPlayer player(films);
	ListPlayer other_player(other_films);
	const Ref<VideoStreamTransition> fade = make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f);
	player.node->set_transitions(make_transitions(fade));
	player.play();
	SUBCASE("The next film of the list") {
		player.node->play_next_track();
		next_frames(3);
		CHECK(player.node->is_transitioning());
		const int times_opened = films[1]->times_opened;
		player.node->stop();
		CHECK(player.log->take() == "not playing");
		CHECK(films[1]->times_opened == times_opened);
		CHECK(player.node->get_shown_picture() == films[0]->playback->texture);
	}
	SUBCASE("The first film of another list") {
		player.node->transition_to(other_player.list, fade);
		next_frames(3);
		const int times_opened = other_films[0]->times_opened;
		player.node->stop();
		CHECK(player.log->take() == "not playing, stream_changed");
		CHECK(other_films[0]->times_opened == times_opened);
		CHECK(player.node->get_stream() == other_player.list);
	}
	CHECK_FALSE(player.node->is_playing());
	CHECK(player.get_index() == -1);
}

static int freed_calls = 0;
static FreeableVideoPlayer *freed_player = nullptr;

static void free_player(bool p_playing) {
	freed_calls++;
	freed_player->free();
}

static void free_player_of_track(int p_index, const Ref<VideoStream> &p_stream) {
	free_player(true);
}

static void count_calls(bool p_playing) {
	freed_calls++;
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A handler frees the player, and one that is being freed emits no playing_changed") {
	enum {
		FREED_AT_START,
		FREED_BY_STOP,
		FREED_BY_STREAM,
		FREED_BY_PAUSE,
		FREED_BY_FIRST_FILM,
		FREED_BY_NEXT_FILM,
		FREED_AFTER_LEAVE,
	};
	Ref<VideoStreamPlaylist> list;
	list.instantiate();
	list->add_stream(make_film());
	list->add_stream(make_film());
	const Ref<VideoStream> film = make_film();
	for (const Ref<VideoStream> &stream : { Ref<VideoStream>(list), film }) {
		for (int way = FREED_AT_START; way <= FREED_AFTER_LEAVE; way++) {
			CAPTURE(way);
			FreeableVideoPlayer freeable;
			freed_player = &freeable;
			VideoStreamPlayer *player = freeable.node;
			const ObjectID player_id = player->get_instance_id();
			player->set_stream(stream);
			freed_calls = 0;
			const Callable frees = callable_mp_static(&free_player);
			ERR_PRINT_OFF;

			switch (way) {
				case FREED_AT_START: {
					player->connect("playing_changed", frees);
					player->play();
				} break;
				case FREED_BY_STOP: {
					player->play();
					player->connect("playing_changed", frees);
					player->stop();
				} break;
				case FREED_BY_STREAM: {
					player->play();
					player->connect("playing_changed", frees);
					player->set_stream(make_film());
				} break;
				case FREED_BY_PAUSE: {
					player->play();
					player->connect("playing_changed", frees);
					player->set_paused(true);
				} break;
				case FREED_BY_FIRST_FILM: {
					player->set_stream(list);
					player->connect("track_changed", callable_mp_static(&free_player_of_track));
					player->play();
				} break;
				case FREED_BY_NEXT_FILM: {
					player->set_stream(list);
					player->play();
					player->connect("track_changed", callable_mp_static(&free_player_of_track));
					player->play_next_track();
				} break;
				case FREED_AFTER_LEAVE: {
					player->play();
					player->connect("playing_changed", callable_mp_static(&count_calls));
					SceneTree::get_singleton()->get_root()->remove_child(player);
					CHECK(freed_calls == 1);
					SceneTree::get_singleton()->get_root()->add_child(player);
					player->play();
					CHECK(freed_calls == 2);
					freed_calls = 1;
					freeable.free();
				} break;
			}
			ERR_PRINT_ON;
			CHECK(ObjectDB::get_instance(player_id) == nullptr);
			CHECK(freed_calls == 1);
			CHECK(freeable.signal_errors == (way == FREED_AFTER_LEAVE ? 0 : 1)); // The engine advises against it, by its own error.
		}
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlaylist][VideoStreamPlayer] REQ-25 A film frees the player while it is opened") {
	enum {
		OPENED_BY_STREAM,
		OPENED_BY_PLAY,
		OPENED_BY_TRANSITION,
		OPENED_BY_NEXT,
		OPENED_BY_RESTART,
		OPENED_BY_STOP_OF_FADE,
		OPENED_MAX,
	};
	for (int way = OPENED_BY_STREAM; way < OPENED_MAX; way++) {
		for (const bool with_first_picture : { false, true }) {
			if (way == OPENED_BY_STREAM && with_first_picture) {
				continue; // `set_stream()` asks for no picture.
			}
			CAPTURE(way);
			CAPTURE(with_first_picture);
			FreeableVideoPlayer freeable;
			VideoStreamPlayer *player = freeable.node;
			const ObjectID player_id = player->get_instance_id();
			const Ref<Film> film = make_film();
			const Ref<Film> old_film = way == OPENED_BY_RESTART ? film : make_film();
			film->frees_with_first_picture = with_first_picture;
			Ref<VideoStreamPlaylist> list;
			list.instantiate();
			list->add_stream(old_film);
			list->add_stream(film);
			if (way != OPENED_BY_PLAY) {
				player->set_stream(list);
				player->play();
			}

			switch (way) {
				case OPENED_BY_STREAM: {
					film->freed_player = &freeable;
					player->set_stream(film);
				} break;
				case OPENED_BY_PLAY: {
					list->remove_stream(0);
					player->set_stream(list);
					film->freed_player = &freeable;
					player->play();
				} break;
				case OPENED_BY_TRANSITION: {
					film->freed_player = &freeable;
					player->transition_to(film);
				} break;
				case OPENED_BY_NEXT: {
					film->freed_player = &freeable;
					player->play_next_track();
				} break;
				case OPENED_BY_RESTART: {
					film->freed_player = &freeable;
					player->restart_track();
				} break;
				case OPENED_BY_STOP_OF_FADE: { // Behind the color, the film is opened a second time.
					player->transition_to(film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f));
					film->freed_player = &freeable;
					player->stop();
				} break;
			}
			CHECK(ObjectDB::get_instance(player_id) == nullptr);
			CHECK(freeable.signal_errors == 0);
			CHECK(film->playback->get_reference_count() == 1); // Nobody else holds the opened film.
		}
	}
}

} // namespace TestVideoStreamPlayerPlaylist
