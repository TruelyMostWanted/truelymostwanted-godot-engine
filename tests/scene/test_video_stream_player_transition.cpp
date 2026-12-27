/**************************************************************************/
/*  test_video_stream_player_transition.cpp                               */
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

TEST_FORCE_LINK(test_video_stream_player_transition)

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/video_stream_transitions.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/test_utils.h"

namespace TestVideoStreamPlayerTransition {

using TestAudioSpeakerMixer::SpeakerMixer;

static constexpr double STEP = 0.05;
static const char *LIST_SETTING = "video/transitions/default_list";

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		// `ERR_PRINT()` gives its text as the error, without a message.
		static_cast<ErrorText *>(p_self)->texts.push_back(String::utf8(p_message[0] != 0 ? p_message : p_error));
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

// A film of a format of its own, with a known length. Its first picture may come late, and its sound is on one side.
class FilmPlayback : public VideoStreamPlayback {
	Vector<float> tone;
	bool playing = false;
	bool paused = false;

public:
	Ref<ImageTexture> texture;
	double length = 100.0;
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
	virtual double get_length() const override { return length; }
	virtual double get_playback_position() const override { return position; }
	virtual void seek(double p_time) override { position = p_time; }
	virtual Ref<Texture2D> get_texture() const override { return texture; }
	virtual int get_channels() const override { return 2; }
	virtual int get_mix_rate() const override { return AudioServer::get_singleton()->get_mix_rate(); }

	virtual void update(double p_delta) override {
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
	int side = 0;
	int late_updates = 0;
	bool broken = false;
	int times_opened = 0;
	Ref<FilmPlayback> playback; // The last one.

	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		times_opened++;
		playback.instantiate();
		playback->texture.instantiate();
		playback->broken = broken;
		if (!broken) {
			playback->texture->set_image(Image::create_empty(size.width, size.height, false, Image::FORMAT_RGBA8));
		}
		playback->length = length;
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
	Vector<String> names;

	void on_stream_changed(const Ref<VideoStream> &p_stream) { names.push_back("stream_changed"); }
	void on_transition_finished() { names.push_back("transition_finished"); }
	void on_playing_changed(bool p_playing) { names.push_back(p_playing ? "playing" : "not playing"); }
	void on_finished() { names.push_back("finished"); }
	void go_on_to(const Ref<VideoStream> &p_stream, VideoStreamPlayer *p_player, const Ref<VideoStream> &p_next) { p_player->transition_to(p_next); }

	String take() {
		const String taken = String(", ").join(names);
		names.clear();
		return taken;
	}
};

static Ref<Film> make_film(int p_side = 0, double p_length = 100.0) {
	Ref<Film> film;
	film.instantiate();
	film->side = p_side;
	film->length = p_length;
	return film;
}

static Ref<Film> make_sized_film(const Size2i &p_size, double p_length = 100.0) {
	const Ref<Film> film = make_film(0, p_length);
	film->size = p_size;
	return film;
}

static Ref<VideoStreamTransition> make_transition(VideoStreamTransition::Mode p_mode, float p_duration = 1.0f, float p_fade_in_duration = 1.0f) {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(p_mode);
	transition->set_duration(p_duration);
	transition->set_fade_out_duration(p_duration);
	transition->set_fade_in_duration(p_fade_in_duration);
	return transition;
}

static void next_frames(int p_count = 1) {
	for (int i = 0; i < p_count; i++) {
		SceneTree::get_singleton()->process(STEP);
	}
}

// A player in the tree that plays a film, with the log of its signals.
struct Player {
	VideoStreamPlayer *node = memnew(VideoStreamPlayer);
	SignalLog *log = memnew(SignalLog);

	Player(const Ref<Film> &p_film = Ref<Film>()) {
		node->set_buffering_msec(2000);
		SceneTree::get_singleton()->get_root()->add_child(node);
		if (p_film.is_valid()) {
			node->set_stream(p_film);
			node->play();
			next_frames(2);
		}
		node->connect("stream_changed", callable_mp(log, &SignalLog::on_stream_changed));
		node->connect("transition_finished", callable_mp(log, &SignalLog::on_transition_finished));
		node->connect("playing_changed", callable_mp(log, &SignalLog::on_playing_changed));
		node->connect("finished", callable_mp(log, &SignalLog::on_finished));
	}

	~Player() {
		memdelete(node);
		memdelete(log);
	}

	// How many frames the running change still needs, at most p_limit.
	int count_frames(int p_limit = 100) const {
		int frames = 0;
		while (node->is_transitioning() && frames < p_limit) {
			next_frames();
			frames++;
		}
		return frames;
	}
};

// The loudness of the films with the sides 0 and 1. The first block still moves to it.
static Vector2 get_levels(SpeakerMixer &r_mixer) {
	r_mixer.mix_all_outputs();
	const Vector<float> levels = r_mixer.get_levels();
	return Vector2(levels[0], levels[1]);
}

static bool is_near(double p_value, double p_expected, double p_tolerance = 0.02) {
	return Math::abs(p_value - p_expected) <= p_tolerance;
}

// A change of 0.5 seconds with a shader that fits.
static Ref<VideoStreamTransition> make_wipe() {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type texture_blit; uniform float progress; void blit() { COLOR0 = vec4(progress); }");
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	const Ref<VideoStreamTransition> wipe = make_transition(VideoStreamTransition::MODE_SHADER, 0.5f);
	wipe->set_material(material);
	return wipe;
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

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-2 Every frame of a change has a picture") {
	Ref<VideoStreamTransition> transition;
	SUBCASE("Cut") {
		transition = make_transition(VideoStreamTransition::MODE_CUT);
	}
	SUBCASE("Crossfade") {
		transition = make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.5f);
	}
	SUBCASE("Through a color") {
		transition = make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 0.25f);
	}
	SUBCASE("Shader") {
		transition = make_wipe();
	}

	Ref<DrawableTexture2D> screen;
	screen.instantiate();
	Player player(make_sized_film(Size2i(16, 8)));
	player.node->set_target_texture(screen);
	const Ref<Film> new_film = make_sized_film(Size2i(16, 8));
	new_film->late_updates = 4;
	player.node->transition_to(new_film, transition);
	int frames = 0;
	for (; player.node->is_transitioning() && frames < 100; frames++) {
		REQUIRE(player.node->get_shown_picture().is_valid());
		CHECK(player.node->get_shown_picture()->get_size() == Size2(16, 8));
		CHECK(screen->get_size() == Size2(16, 8));
		next_frames();
	}
	CHECK(frames > 1);
	CHECK(frames < 100);
	CHECK(player.node->get_stream() == new_film);
	CHECK(player.node->get_shown_picture() == new_film->playback->texture);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-10 A cut shows the new film at once") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);

	player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_CUT));
	CHECK(player.node->get_stream() == new_film);
	CHECK(player.node->get_video_texture() == new_film->playback->texture);
	CHECK(player.node->is_playing());
	CHECK_FALSE(old_film->is_open());
	CHECK(player.count_frames() == 1);
	CHECK(player.log->take() == "stream_changed, transition_finished");
	CHECK(get_levels(mixer).is_equal_approx(Vector2(0, 1)));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-11 Both sounds change together and stay equally loud") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);
	CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));

	player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_CROSSFADE, 1.0f));
	CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
	double previous = 0.0;
	for (int i = 1; i < 20; i++) {
		next_frames();
		const Vector2 levels = get_levels(mixer);
		CHECK(is_near(levels.length_squared(), 1.0)); // The power, which is what is heard.
		CHECK(levels.y > previous);
		previous = levels.y;
		if (i == 10) {
			CHECK(is_near(levels.x, levels.y));
		}
	}
	next_frames(2);
	CHECK_FALSE(player.node->is_transitioning());
	CHECK_FALSE(old_film->is_open());
	CHECK(get_levels(mixer).is_equal_approx(Vector2(0, 1)));
	CHECK(new_film->get_position() > 0.9); // It played during the change.
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-11 Through a color, the films are never heard together") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);

	player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f, 1.0f));
	CHECK(player.node->get_stream() == old_film);
	CHECK_FALSE(new_film->is_open()); // Only a test whether it can be opened.
	next_frames(5);
	Vector2 levels = get_levels(mixer);
	CHECK(is_near(levels.x, Math::SQRT12));
	CHECK(levels.y == 0.0f);
	CHECK(player.node->get_stream() == old_film);

	next_frames(6);
	CHECK(player.node->get_stream() == new_film);
	CHECK_FALSE(old_film->is_open());
	next_frames(9);
	levels = get_levels(mixer);
	CHECK(levels.x == 0.0f);
	CHECK(levels.y > 0.5);
	CHECK(levels.y < 0.9);
	CHECK(player.node->is_transitioning());
	player.count_frames();
	CHECK(get_levels(mixer).is_equal_approx(Vector2(0, 1)));
	CHECK(player.log->take() == "stream_changed, transition_finished");
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-12 Through a color, the player never has both films") {
	const Ref<Film> old_film = make_sized_film(Size2i(16, 8));
	const Ref<Film> new_film = make_sized_film(Size2i(32, 32));
	Player player(old_film);

	player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 0.25f));
	int frames_of_old_film = 0;
	for (int i = 0; player.node->is_transitioning() && i < 100; i++) {
		CHECK(old_film->is_open() != new_film->is_open());
		CHECK(player.node->get_shown_picture()->get_size() == Size2(old_film->is_open() ? old_film->size : new_film->size));
		if (i > 0) {
			CHECK(player.node->get_shown_picture() != old_film->playback->texture);
			CHECK(player.node->get_shown_picture() != new_film->playback->texture);
		}
		frames_of_old_film += old_film->is_open() ? 1 : 0;
		next_frames();
	}
	CHECK(is_near(frames_of_old_film, 5, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-13 An own shader mixes both films, and its material stays as it is") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	const Ref<VideoStreamTransition> wipe = make_wipe();
	Player player(old_film);
	Player other_player(make_film(0));

	player.node->transition_to(new_film, wipe);
	next_frames(3);
	other_player.node->transition_to(make_film(1), wipe);
	next_frames(2);
	CHECK(old_film->is_open());
	CHECK(new_film->is_open());
	CHECK(player.node->get_shown_picture() != other_player.node->get_shown_picture());
	CHECK(player.node->get_video_texture() == new_film->playback->texture); // Never the mixed one.
	CHECK(player.node->get_shown_picture() != new_film->playback->texture);
	CHECK(wipe->get_material()->get_shader_parameter("progress").get_type() == Variant::NIL);

	other_player.node->stop();
	const Vector2 levels = get_levels(mixer);
	CHECK(is_near(levels.x, Math::SQRT12));
	CHECK(is_near(levels.y, Math::SQRT12));
	CHECK(is_near(player.count_frames(), 5, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-14 Times are seconds, and 0 means at once") {
	SpeakerMixer mixer;
	Player player(make_film());

	player.node->transition_to(make_film(), make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.5f));
	CHECK(is_near(player.count_frames(), 10, 1));

	player.node->transition_to(make_film(), make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 0.5f));
	CHECK(is_near(player.count_frames(), 15, 2));

	const Ref<Film> film = make_film();
	player.node->transition_to(film, make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.0f));
	CHECK(player.node->get_stream() == film);
	CHECK(player.count_frames() == 1);

	player.node->transition_to(make_film(), make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.0f, 0.0f));
	CHECK(player.count_frames() <= 2);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-15 One call changes the film at any moment") {
	SpeakerMixer mixer;
	Player player(make_film());
	CHECK_FALSE(player.node->is_transitioning());

	const Ref<Film> film = make_film();
	player.node->call("transition_to", film); // By name, as a script does it.
	CHECK(player.node->is_transitioning());
	CHECK(bool(player.node->call("is_transitioning")));
	CHECK(player.node->get_stream() == film);
	player.count_frames();
	CHECK_FALSE(player.node->is_transitioning());
	CHECK(player.node->is_playing());
	CHECK(player.node->get_stream() == film);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-16 Without a description it is a crossfade of one second") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	Player player(old_film);

	player.node->transition_to(make_film(1));
	next_frames(10);
	CHECK(old_film->is_open());
	const Vector2 levels = get_levels(mixer);
	CHECK(is_near(levels.x, Math::SQRT12));
	CHECK(is_near(levels.y, Math::SQRT12));
	CHECK(is_near(player.count_frames(), 10, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-17 The same film goes on") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);

	const double position = old_film->get_position();
	player.node->transition_to(old_film);
	CHECK_FALSE(player.node->is_transitioning());
	next_frames();
	CHECK(old_film->get_position() > position);
	CHECK(old_film->times_opened == 1);
	CHECK(player.log->take().is_empty());

	// Asked for twice, the change does not start again either.
	player.node->transition_to(new_film);
	next_frames(10);
	player.node->transition_to(new_film);
	CHECK(new_film->times_opened == 1);
	CHECK(is_near(player.count_frames(), 10, 1));

	// Also while the new film waits behind the fade out.
	player.node->transition_to(old_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f, 0.5f));
	next_frames(5);
	player.node->transition_to(old_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f, 0.5f));
	CHECK(is_near(player.count_frames(), 15, 2));
	CHECK(player.node->get_stream() == old_film);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-18 A third film ends both others") {
	SpeakerMixer mixer;
	const Ref<Film> first = make_film(0);
	const Ref<Film> second = make_film(0);
	const Ref<Film> third = make_film(1);
	Player player(first);

	player.node->transition_to(second);
	next_frames(10);
	player.node->transition_to(third);
	CHECK(player.node->get_stream() == third);
	CHECK(player.node->is_transitioning());
	CHECK_FALSE(first->is_open());
	CHECK_FALSE(second->is_open());
	// Silent within one block of the mix, about 0.01 seconds.
	CHECK(get_levels(mixer).x == 0.0f);
	next_frames(10);
	const Vector2 levels = get_levels(mixer);
	CHECK(levels.x == 0.0f);
	CHECK(is_near(levels.y, Math::SQRT12));
	CHECK(is_near(player.count_frames(), 10, 1));
	CHECK(player.log->take() == "stream_changed, stream_changed, transition_finished");

	// The third film comes out of a color: until then, the picture of the moment stands still.
	player.node->transition_to(first);
	next_frames(10);
	const double position = first->get_position();
	player.node->transition_to(second, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f, 0.5f));
	next_frames(5);
	CHECK(player.node->get_stream() == first);
	CHECK(first->get_position() == position);
	CHECK(get_levels(mixer).is_zero_approx());
	player.count_frames();
	CHECK(player.node->get_stream() == second);
	CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-18 The picture of the moment stands still for a third film") {
	Player player(make_sized_film(Size2i(16, 8)));
	const Ref<Film> second = make_sized_film(Size2i(32, 32));
	player.node->transition_to(second);
	next_frames(5);
	const Ref<Texture2D> picture = player.node->get_shown_picture();
	REQUIRE(picture.is_valid());
	CHECK(picture != second->playback->texture);

	SUBCASE("A film that comes late") {
		const Ref<Film> third = make_sized_film(Size2i(8, 8));
		third->late_updates = 4;
		player.node->transition_to(third, make_transition(VideoStreamTransition::MODE_CUT));
		CHECK(player.node->get_shown_picture() == picture);
		next_frames(2);
		CHECK(player.node->get_shown_picture() == picture);
		CHECK(player.node->get_stream() == second);
		player.count_frames();
		CHECK(player.node->get_shown_picture() == third->playback->texture);
	}

	SUBCASE("A crossfade") {
		player.node->transition_to(make_sized_film(Size2i(8, 8)));
		CHECK(player.node->get_shown_picture() != picture); // Mixed out of it.
		CHECK(player.node->get_shown_picture()->get_size() == Size2(8, 8));
		CHECK(picture->get_size() == Size2(32, 32));
	}

	SUBCASE("Through a color, and a fourth film") {
		player.node->transition_to(make_sized_film(Size2i(8, 8)), make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.5f, 0.5f));
		CHECK(player.node->get_shown_picture() == picture);
		next_frames(2);
		const Ref<Texture2D> darker_picture = player.node->get_shown_picture();
		CHECK(darker_picture != picture);
		CHECK(darker_picture->get_size() == Size2(32, 32));
		const Ref<Film> fourth = make_film();
		fourth->late_updates = 4;
		player.node->transition_to(fourth);
		CHECK(player.node->get_shown_picture() == darker_picture);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-19 A change that is turned around runs backwards") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);

	SUBCASE("Crossfade") {
		player.node->transition_to(new_film);
		next_frames(6);
		const Vector2 levels = get_levels(mixer);
		player.node->transition_to(old_film, make_transition(VideoStreamTransition::MODE_CROSSFADE, 5.0f));
		CHECK(player.node->get_stream() == old_film);
		CHECK(get_levels(mixer).is_equal_approx(levels)); // From what is heard, without a jump.
		CHECK(is_near(player.count_frames(), 6, 1)); // With the time it started with.
		CHECK(old_film->times_opened == 1);
		CHECK(old_film->get_position() > 0.5);
		CHECK_FALSE(new_film->is_open());
		CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
		CHECK(player.log->take() == "stream_changed, stream_changed, transition_finished");
	}

	SUBCASE("Twice") {
		player.node->transition_to(new_film);
		next_frames(10);
		player.node->transition_to(old_film);
		next_frames(5);
		player.node->transition_to(new_film);
		CHECK(player.node->get_stream() == new_film);
		CHECK(is_near(player.count_frames(), 15, 1));
		CHECK(new_film->times_opened == 1);
		CHECK(player.node->get_stream() == new_film);
	}

	SUBCASE("With a cut") {
		player.node->transition_to(new_film);
		next_frames(6);
		player.node->transition_to(old_film, make_transition(VideoStreamTransition::MODE_CUT));
		CHECK(player.node->get_stream() == old_film);
		CHECK_FALSE(new_film->is_open());
		CHECK(player.count_frames() == 1);
		CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
	}

	SUBCASE("During the fade out") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 1.0f, 1.0f));
		next_frames(10);
		player.node->transition_to(old_film);
		CHECK(is_near(player.count_frames(), 10, 1));
		CHECK(player.node->get_stream() == old_film);
		CHECK(old_film->times_opened == 1);
		CHECK(player.log->take() == "transition_finished"); // `stream` never changed.
	}

	SUBCASE("During the fade in, the old film is closed already") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 1.0f));
		next_frames(12);
		REQUIRE(player.node->get_stream() == new_film);
		player.node->transition_to(old_film, make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.5f));
		CHECK(old_film->times_opened == 2);
		CHECK(old_film->get_position() < STEP);
		CHECK(is_near(player.count_frames(), 10, 1));
		CHECK(player.node->get_stream() == old_film);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-20 In a pause, both films, both sounds and the change stand still") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);

	for (const bool pause_game : { false, true }) {
		CAPTURE(pause_game);
		player.node->transition_to(new_film);
		next_frames(5);
		const Vector2 levels = get_levels(mixer);
		if (pause_game) {
			SceneTree::get_singleton()->set_pause(true);
		} else {
			player.node->set_paused(true);
		}
		const double old_position = old_film->get_position();
		const double new_position = new_film->get_position();
		next_frames(30);
		CHECK(player.node->is_transitioning());
		CHECK(player.node->is_playing());
		CHECK(old_film->get_position() == old_position);
		CHECK(new_film->get_position() == new_position);
		CHECK(get_levels(mixer).is_zero_approx());
		if (pause_game) {
			SceneTree::get_singleton()->set_pause(false);
		} else {
			player.node->set_paused(false);
		}
		CHECK(get_levels(mixer).is_equal_approx(levels));
		CHECK(is_near(player.count_frames(), 15, 1));

		// A change that starts in the pause waits.
		if (pause_game) {
			SceneTree::get_singleton()->set_pause(true);
		} else {
			player.node->set_paused(true);
		}
		player.node->transition_to(old_film);
		next_frames(30);
		CHECK(player.node->get_stream() == new_film);
		CHECK(player.node->is_transitioning());
		if (pause_game) {
			SceneTree::get_singleton()->set_pause(false);
		} else {
			player.node->set_paused(false);
		}
		CHECK(is_near(player.count_frames(), 21, 1));
		CHECK(player.node->get_stream() == old_film);
	}

	player.node->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	SceneTree::get_singleton()->set_pause(true);
	player.node->transition_to(new_film);
	CHECK(player.node->get_stream() == new_film);
	CHECK(is_near(player.count_frames(), 20, 1));
	SceneTree::get_singleton()->set_pause(false);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-21 The change follows the speed of the film") {
	SpeakerMixer mixer;
	Player player(make_film());

	player.node->set_speed_scale(2.0);
	player.node->transition_to(make_film());
	CHECK(is_near(player.count_frames(), 10, 1));

	player.node->set_speed_scale(0.0);
	player.node->transition_to(make_film());
	CHECK(player.count_frames(30) == 30);
	player.node->set_speed_scale(1.0);
	CHECK(is_near(player.count_frames(), 20, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-22 Other calls end the change, and no sound stays") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	const Ref<Film> new_film = make_film(1);
	Player player(old_film);
	const Ref<VideoStreamTransition> transition = make_transition(VideoStreamTransition::MODE_CROSSFADE);
	bool is_new_film_heard = false;

	SUBCASE("play()") {
		player.node->transition_to(new_film, transition);
		next_frames(5);
		player.node->play();
		CHECK(player.node->get_stream() == new_film);
		CHECK(player.log->take() == "stream_changed, transition_finished");
		is_new_film_heard = true;
	}
	SUBCASE("stop()") {
		player.node->transition_to(new_film, transition);
		next_frames(5);
		player.node->stop();
		CHECK(player.node->get_stream() == new_film);
		CHECK(player.log->take() == "stream_changed, not playing");
	}
	SUBCASE("stop() before the new film started") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN));
		next_frames(5);
		CHECK(player.node->get_stream() == old_film);
		player.node->stop();
		CHECK(player.node->get_stream() == new_film);
	}
	SUBCASE("play() before the new film started") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN));
		next_frames(5);
		player.node->play();
		CHECK(player.node->get_stream() == new_film);
		is_new_film_heard = true;
	}
	SUBCASE("A jump in time") {
		player.node->transition_to(new_film, transition);
		next_frames(5);
		player.node->set_stream_position(7.0);
		CHECK(new_film->get_position() == 7.0);
		is_new_film_heard = true;
	}
	SUBCASE("Another film") {
		const Ref<Film> third = make_film();
		player.node->transition_to(new_film, transition);
		next_frames(5);
		player.node->set_stream(third);
		CHECK(player.node->get_stream() == third);
		CHECK_FALSE(player.node->is_playing());
	}
	SUBCASE("Leaving the tree") {
		player.node->transition_to(new_film, transition);
		next_frames(5);
		SceneTree::get_singleton()->get_root()->remove_child(player.node);
		CHECK_FALSE(player.node->is_playing());
	}

	CHECK_FALSE(player.node->is_transitioning());
	CHECK_FALSE(old_film->is_open());
	next_frames();
	CHECK(get_levels(mixer).is_equal_approx(Vector2(0, is_new_film_heard ? 1 : 0)));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] A listener of stream_changed starts the next change during play()") {
	const Ref<Film> new_film = make_film();
	const Ref<Film> third = make_film();
	Player player(make_film());
	player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN));
	next_frames(5);
	const Callable listener = callable_mp(player.log, &SignalLog::go_on_to).bind(player.node, third);
	player.node->connect("stream_changed", listener, Object::CONNECT_ONE_SHOT);
	player.node->play();
	CHECK(player.node->is_transitioning());
	CHECK(player.count_frames() < 100);
	CHECK(player.node->get_stream() == third);
	CHECK(third->is_open());
	CHECK_FALSE(new_film->is_open());
	CHECK(player.log->take() == "stream_changed, stream_changed, transition_finished");
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-23 If the old film ends early, its last picture stays") {
	const Ref<Film> old_film = make_sized_film(Size2i(16, 8), 0.2);
	const Ref<Film> new_film = make_sized_film(Size2i(32, 32));
	Player player(old_film);

	SUBCASE("During the change") {
		player.node->transition_to(new_film);
		next_frames(8);
		CHECK_FALSE(old_film->is_open());
		CHECK(player.node->is_transitioning());
		CHECK(player.node->get_shown_picture() != new_film->playback->texture);
		CHECK(player.node->get_shown_picture()->get_size() == Size2(32, 32));
	}

	SUBCASE("Before the new film has a picture") {
		new_film->late_updates = 8;
		player.node->transition_to(new_film);
		next_frames(6);
		CHECK_FALSE(old_film->is_open());
		CHECK(player.node->get_stream() == old_film);
		CHECK(player.node->get_shown_picture() != old_film->playback->texture); // A copy: a closed film may lose its picture.
		CHECK(player.node->get_shown_picture()->get_size() == Size2(16, 8));
	}

	SUBCASE("Its position stays with its picture") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN));
		double position = 0.0;
		for (int i = 0; player.node->get_stream() == old_film && i < 100; i++) {
			CHECK(player.node->get_stream_position() >= position);
			position = player.node->get_stream_position();
			next_frames();
		}
		CHECK_FALSE(old_film->is_open());
		CHECK(is_near(position, 0.2, STEP * 1.5)); // The last one before the end.
	}
	CHECK(player.count_frames() < 100);
	CHECK(player.node->get_shown_picture() == new_film->playback->texture);
	CHECK(player.log->take() == "stream_changed, transition_finished");
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-24 If nothing plays, the new film comes without a wait") {
	SpeakerMixer mixer;
	Player player;
	const Ref<Film> film = make_film(1);

	player.node->transition_to(film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 5.0f, 0.5f));
	CHECK(player.node->get_stream() == film);
	CHECK(player.node->is_playing());
	CHECK(player.log->take() == "stream_changed, playing");
	CHECK(is_near(player.count_frames(), 10, 1));
	CHECK(get_levels(mixer).is_equal_approx(Vector2(0, 1)));

	// Only rules without an old film fit, also if the player still has one.
	film->set_file("res://video_transition_player/stopped.webm");
	player.node->stop();
	Ref<VideoStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(film->get_file());
	rule->set_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, 2.0f));
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->add_rule(rule);
	list->set_default_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.25f));
	player.node->set_transitions(list);
	player.node->transition_to(make_film());
	CHECK(is_near(player.count_frames(), 5, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-25 The signals tell the start of the new film and the end of the change") {
	SpeakerMixer mixer;
	Player player(make_film());

	for (const VideoStreamTransition::Mode mode : { VideoStreamTransition::MODE_CUT, VideoStreamTransition::MODE_CROSSFADE, VideoStreamTransition::MODE_FADE_OUT_IN }) {
		CAPTURE(mode);
		player.node->transition_to(make_film(), make_transition(mode, 0.25f, 0.25f));
		bool always_playing = true;
		while (player.node->is_transitioning()) {
			always_playing = always_playing && player.node->is_playing();
			next_frames();
		}
		CHECK(always_playing);
		CHECK(player.node->is_playing());
		CHECK(player.log->take() == "stream_changed, transition_finished");
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-25 The old film stays until the new one has its first picture") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film(0);
	Player player(old_film);
	const Ref<Film> late_film = make_film(1);
	late_film->late_updates = 4;

	for (const VideoStreamTransition::Mode mode : { VideoStreamTransition::MODE_CUT, VideoStreamTransition::MODE_CROSSFADE }) {
		CAPTURE(mode);
		player.node->transition_to(late_film, make_transition(mode, 0.25f));
		CHECK(player.node->get_stream() == old_film);
		CHECK(player.node->is_transitioning());
		next_frames(2);
		CHECK(player.node->get_stream() == old_film);
		CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
		next_frames(2);
		CHECK(player.node->get_stream() == late_film);
		player.count_frames();
		player.node->set_stream(old_film);
		player.node->play();
		next_frames(2);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-26 REQ-28 The list of the project counts for every player") {
	const Ref<Film> old_film = make_film();
	const Ref<Film> new_film = make_film();
	old_film->set_file("res://video_transition_player/old.webm");
	new_film->set_file("res://video_transition_player/new.webm");

	const auto make_list = [&](float p_rule_duration, float p_default_duration) {
		Ref<VideoStreamTransitions> list;
		list.instantiate();
		if (p_rule_duration > 0.0f) {
			Ref<VideoStreamTransitionRule> rule;
			rule.instantiate();
			rule->set_from_path(old_film->get_file());
			rule->set_to_path(new_film->get_file());
			rule->set_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, p_rule_duration));
			list->add_rule(rule);
		}
		if (p_default_duration > 0.0f) {
			list->set_default_transition(make_transition(VideoStreamTransition::MODE_CROSSFADE, p_default_duration));
		}
		return list;
	};
	// Each of the five places has its own time, which shows which one was found.
	const auto count_frames = [&](const Ref<VideoStreamTransitions> &p_own_list, const Ref<VideoStreamTransition> &p_transition) {
		Player player(old_film);
		player.node->set_transitions(p_own_list);
		player.node->transition_to(new_film, p_transition);
		return player.count_frames();
	};

	SpeakerMixer mixer;
	const String path = TestUtils::get_temp_path("video_transition_player_list.tres");
	REQUIRE(ResourceSaver::save(make_list(0.6f, 0.8f), path) == OK);
	{
		const ProjectList project(path);
		CHECK(is_near(count_frames(make_list(0.2f, 0.4f), make_transition(VideoStreamTransition::MODE_CROSSFADE, 1.2f)), 24, 1));
		CHECK(is_near(count_frames(make_list(0.2f, 0.4f), Ref<VideoStreamTransition>()), 4, 1));
		CHECK(is_near(count_frames(make_list(0.0f, 0.4f), Ref<VideoStreamTransition>()), 12, 1));
		CHECK(is_near(count_frames(Ref<VideoStreamTransitions>(), Ref<VideoStreamTransition>()), 12, 1));
	}
	const String general_path = TestUtils::get_temp_path("video_transition_player_general.tres");
	REQUIRE(ResourceSaver::save(make_list(0.0f, 0.8f), general_path) == OK);
	{
		const ProjectList project(general_path);
		CHECK(is_near(count_frames(make_list(0.0f, 0.4f), Ref<VideoStreamTransition>()), 8, 1));
		CHECK(is_near(count_frames(make_list(0.0f, 0.0f), Ref<VideoStreamTransition>()), 16, 1));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-27 REQ-32 A player has a list of its own, and an edit counts from the next change on") {
	SpeakerMixer mixer;
	Player player(make_film());
	Player other_player(make_film());
	CHECK(player.node->get_transitions().is_null());

	const Ref<VideoStreamTransition> transition = make_transition(VideoStreamTransition::MODE_CROSSFADE, 0.5f);
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->set_default_transition(transition);
	player.node->set_transitions(list);
	CHECK(player.node->get_transitions() == list);

	player.node->transition_to(make_film());
	next_frames(5);
	transition->set_duration(2.0f); // The running change keeps its time.
	CHECK(is_near(player.count_frames(), 5, 1));
	player.node->transition_to(make_film());
	CHECK(is_near(player.count_frames(), 40, 1));

	other_player.node->transition_to(make_film());
	CHECK(is_near(other_player.count_frames(), 20, 1));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-37 The size of the new film counts from its start on") {
	const Ref<Film> old_film = make_sized_film(Size2i(16, 8));
	const Ref<Film> new_film = make_sized_film(Size2i(32, 48));
	Player player(old_film);
	Ref<DrawableTexture2D> screen;
	screen.instantiate();
	player.node->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_DIRECT_AND_TEXTURE);
	player.node->set_target_texture(screen);
	CHECK(player.node->get_minimum_size() == Size2(16, 8));

	SUBCASE("Crossfade, there and back") {
		player.node->transition_to(new_film);
		CHECK(player.node->get_minimum_size() == Size2(32, 48));
		CHECK(player.node->get_shown_picture()->get_size() == Size2(32, 48));
		CHECK(screen->get_size() == Size2(32, 48));
		next_frames(5);
		player.node->transition_to(old_film);
		CHECK(player.node->get_minimum_size() == Size2(16, 8));
		CHECK(player.node->get_shown_picture()->get_size() == Size2(16, 8));
		CHECK(screen->get_size() == Size2(16, 8));
	}

	SUBCASE("Through a color") {
		player.node->transition_to(new_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 0.25f));
		next_frames(3);
		CHECK(player.node->get_minimum_size() == Size2(16, 8));
		CHECK(screen->get_size() == Size2(16, 8));
		next_frames(4);
		CHECK(player.node->get_minimum_size() == Size2(32, 48));
		CHECK(screen->get_size() == Size2(32, 48));
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-39 After an error the old film goes on") {
	SpeakerMixer mixer;
	const Ref<Film> old_film = make_film();
	Player player(old_film);
	const Ref<Film> broken_film = make_film();
	broken_film->broken = true;
	broken_film->set_file("res://video_transition_player/broken.webm");

	Vector<String> texts;
	{
		ErrorText error;
		player.node->transition_to(Ref<VideoStream>());
		player.node->transition_to(broken_film);
		player.node->transition_to(broken_film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN));
		texts = error.texts;
	}
	REQUIRE(texts.size() == 3);
	CHECK(texts[0] == "Cannot change to a null stream; use stop() to end the video.");
	CHECK(texts[1] == "The film res://video_transition_player/broken.webm cannot be opened. The old film goes on.");
	CHECK(texts[2] == texts[1]);
	CHECK_FALSE(player.node->is_transitioning());
	CHECK(player.node->get_stream() == old_film);
	CHECK(old_film->is_open());

	// It breaks only behind the color: the old film comes back.
	const Ref<Film> film = make_film();
	player.node->transition_to(film, make_transition(VideoStreamTransition::MODE_FADE_OUT_IN, 0.25f, 0.25f));
	film->broken = true;
	{
		ErrorText error;
		player.count_frames();
		texts = error.texts;
	}
	CHECK(texts.size() == 1);
	CHECK(player.node->get_stream() == old_film);
	CHECK(old_film->is_open());
	CHECK(old_film->times_opened == 1);

	// A shader that does not fit: a crossfade.
	{
		ErrorText error;
		player.node->transition_to(make_film(), make_transition(VideoStreamTransition::MODE_SHADER, 0.5f));
		texts = error.texts;
	}
	REQUIRE(texts.size() == 1);
	CHECK(texts[0] == "The material of the transition is missing or has no texture_blit shader. A crossfade is used.");
	next_frames();
	CHECK(player.node->is_transitioning());
	CHECK(player.node->get_shown_picture() != player.node->get_video_texture());
	CHECK(is_near(player.count_frames(), 10, 1));

	VideoStreamPlayer *outside = memnew(VideoStreamPlayer);
	{
		ErrorText error;
		outside->transition_to(make_film());
		texts = error.texts;
	}
	CHECK(texts.size() == 1);
	CHECK(outside->get_stream().is_null());
	memdelete(outside);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-45 A missing list of the project gives one error, then nothing is different") {
	SpeakerMixer mixer;
	const ProjectList project("res://video_transition_player/missing.tres");
	Player player(make_film());

	int errors = 0;
	int first_frames = 0;
	int second_frames = 0;
	{
		ErrorText error;
		player.node->transition_to(make_film());
		first_frames = player.count_frames();
		player.node->transition_to(make_film());
		second_frames = player.count_frames();
		errors = error.texts.size();
	}
	CHECK(errors == 1);
	CHECK(is_near(first_frames, 20, 1));
	CHECK(is_near(second_frames, 20, 1));
}

// All films of this file are a format of their own. This one also reports no picture and no position.
class SilentFilmPlayback : public FilmPlayback {
public:
	virtual double get_playback_position() const override { return 0.0; }
	virtual void update(double p_delta) override {}
};

class SilentFilm : public VideoStream {
public:
	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		Ref<SilentFilmPlayback> playback;
		playback.instantiate();
		playback->texture.instantiate();
		playback->texture->set_image(Image::create_empty(16, 16, false, Image::FORMAT_RGBA8));
		return playback;
	}
};

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-48 A format that reports nothing does not hold the change forever") {
	SpeakerMixer mixer;
	Player player(make_film());
	Ref<SilentFilm> film;
	film.instantiate();
	player.node->transition_to(film, make_transition(VideoStreamTransition::MODE_CUT));
	CHECK(player.count_frames() < 20);
	CHECK(player.node->get_stream() == film);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-50 Without a change, a player opens one film and keeps its sound") {
	SpeakerMixer mixer;
	const Ref<Film> film = make_film(0);
	Player player(film);
	for (int i = 0; i < 5; i++) {
		CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
		next_frames();
	}
	CHECK(film->times_opened == 1);
	CHECK_FALSE(player.node->is_transitioning());
	CHECK(player.node->get_video_texture() == film->playback->texture);
	CHECK(player.node->get_shown_picture() == film->playback->texture); // Nothing is mixed.
	CHECK(player.log->take().is_empty());
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer][VideoStreamTransition] REQ-52 If a film ends during the change, the change goes on") {
	SpeakerMixer mixer;

	SUBCASE("The new film") {
		Player player(make_film());
		const Ref<Film> short_film = make_film(1, 0.3);
		player.node->transition_to(short_film);
		next_frames(10);
		CHECK_FALSE(short_film->is_open());
		CHECK(player.node->is_playing());
		CHECK(player.node->get_video_texture() == short_film->playback->texture);
		CHECK(player.node->get_shown_picture() != short_film->playback->texture);
		CHECK(player.node->get_shown_picture()->get_size() == Size2(16, 16));
		CHECK(is_near(player.count_frames(), 10, 1));
		CHECK_FALSE(player.node->is_playing());
		CHECK(player.log->take() == "stream_changed, transition_finished, not playing, finished");
	}

	SUBCASE("The new film, then play()") {
		Player player(make_film(1));
		const Ref<Film> short_film = make_film(1, 0.3);
		player.node->transition_to(short_film);
		next_frames(10);
		CHECK_FALSE(short_film->is_open());
		short_film->playback->set_tone(0); // So the rest of its first run is heard on the other side.
		player.node->play();
		next_frames();
		CHECK(get_levels(mixer).is_equal_approx(Vector2(1, 0)));
	}

	SUBCASE("The new film with loop") {
		Player player(make_film());
		player.node->set_loop(true);
		player.node->transition_to(make_film(1, 0.3));
		player.count_frames();
		CHECK(player.node->is_playing());
		CHECK(player.log->take() == "stream_changed, transition_finished");
	}

	SUBCASE("The old film") {
		const Ref<Film> old_film = make_film(0, 0.4);
		Player player(old_film);
		player.node->transition_to(make_film(1));
		CHECK(is_near(player.count_frames(), 20, 1));
		CHECK(player.node->is_playing());
		CHECK(player.log->take() == "stream_changed, transition_finished");
	}
}

} // namespace TestVideoStreamPlayerTransition
