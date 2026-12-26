/**************************************************************************/
/*  test_video_stream_player.cpp                                          */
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

TEST_FORCE_LINK(test_video_stream_player)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/templates/safe_refcount.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "servers/audio/audio_server.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For webm.

#ifdef MODULE_WEBM_ENABLED
#include "modules/webm/video_stream_webm.h"
#endif

namespace TestVideoStreamPlayer {

#ifdef MODULE_WEBM_ENABLED

// Counts the pictures of the video texture and the ends of the film.
class SignalCounter : public Object {
public:
	int pictures = 0;
	int finished = 0;

	void on_texture_changed() { pictures++; }
	void on_finished() { finished++; }
};

// 10 pictures in 1 second, with Opus sound.
static constexpr int CLIP_PICTURES = 10;
// Half a picture, so no picture is skipped.
static constexpr double STEP = 0.05;
// Twice the length of the clip, so a film that never ends fails instead of hanging.
static constexpr int MAX_STEPS = 40;

static VideoStreamPlayer *create_player(SignalCounter *p_counter) {
	Ref<VideoStreamWebm> stream;
	stream.instantiate();
	stream->set_file(TestUtils::get_data_path("video/testsrc_64x64_1s.webm"));

	VideoStreamPlayer *player = memnew(VideoStreamPlayer);
	player->set_buffering_msec(2000); // Holds the sound of the whole clip, so the test does not wait for the audio thread.
	player->set_stream(stream);
	SceneTree::get_singleton()->get_root()->add_child(player);

	const Ref<Texture2D> texture = player->get_video_texture();
	REQUIRE(texture.is_valid());
	REQUIRE(texture->get_size() == Size2(64, 64));
	texture->connect_changed(callable_mp(p_counter, &SignalCounter::on_texture_changed));
	player->connect("finished", callable_mp(p_counter, &SignalCounter::on_finished));
	return player;
}

// Returns how many pictures were counted before the step in which the film ended.
static int play_to_end(VideoStreamPlayer *p_player, const SignalCounter *p_counter) {
	int pictures = p_counter->pictures;
	p_player->play();
	for (int i = 0; i < MAX_STEPS && p_player->is_playing(); i++) {
		pictures = p_counter->pictures;
		SceneTree::get_singleton()->process(STEP);
	}
	return pictures;
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A WebM film keeps its last picture at the end") {
	SignalCounter *counter = memnew(SignalCounter);
	VideoStreamPlayer *player = create_player(counter);
	const Ref<Texture2D> texture = player->get_video_texture();

	const int pictures_before_end = play_to_end(player, counter);
	CHECK_FALSE(player->is_playing());
	CHECK(pictures_before_end == CLIP_PICTURES);
	CHECK(counter->pictures == CLIP_PICTURES); // The end does not touch the picture.
	CHECK(counter->finished == 1);

	for (int i = 0; i < 5; i++) {
		SceneTree::get_singleton()->process(STEP);
	}
	CHECK(counter->pictures == CLIP_PICTURES);
	CHECK(counter->finished == 1);

	player->stop(); // Nothing plays any more, so the last picture stays.
	CHECK(counter->pictures == CLIP_PICTURES);
	CHECK(player->get_video_texture() == texture);

	// The decoder was reset: the film plays again, into the same texture.
	play_to_end(player, counter);
	CHECK_FALSE(player->is_playing());
	CHECK(counter->pictures == 2 * CLIP_PICTURES);
	CHECK(counter->finished == 2);
	CHECK(player->get_video_texture() == texture);

	memdelete(player);
	memdelete(counter);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] stop() in the middle of a WebM film empties the texture") {
	SignalCounter *counter = memnew(SignalCounter);
	VideoStreamPlayer *player = create_player(counter);
	const Ref<Texture2D> texture = player->get_video_texture();

	player->play();
	for (int i = 0; i < 6; i++) {
		SceneTree::get_singleton()->process(STEP);
	}
	REQUIRE(player->is_playing());
	const int pictures = counter->pictures;
	CHECK(pictures > 0);
	CHECK(pictures < CLIP_PICTURES);

	player->stop();
	CHECK_FALSE(player->is_playing());
	CHECK(counter->pictures == pictures + 1); // The empty picture.
	CHECK(counter->finished == 0);
	CHECK(player->get_video_texture() == texture);

	memdelete(player);
	memdelete(counter);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A WebM film with loop starts again without an empty picture") {
	SignalCounter *counter = memnew(SignalCounter);
	VideoStreamPlayer *player = create_player(counter);
	player->set_loop(true);

	player->play();
	double previous_position = 0.0;
	bool restarted = false;
	for (int i = 0; i < MAX_STEPS && !restarted; i++) {
		SceneTree::get_singleton()->process(STEP);
		restarted = player->get_stream_position() < previous_position;
		previous_position = player->get_stream_position();
	}
	CHECK(restarted);
	CHECK(player->is_playing());
	CHECK(counter->pictures == CLIP_PICTURES); // No empty picture at the end.
	CHECK(counter->finished == 0);

	SceneTree::get_singleton()->process(STEP);
	CHECK(counter->pictures == CLIP_PICTURES + 1); // The first picture of the next round.

	memdelete(player);
	memdelete(counter);
}

#endif // MODULE_WEBM_ENABLED

// The pixels of a target texture need a graphics card. Without one, its size shows which picture was written.

// The texture of a plugin: it never reports a new picture.
class SilentTexture : public Texture2D {
public:
	Size2i size;

	virtual int get_width() const override { return size.width; }
	virtual int get_height() const override { return size.height; }
};

class FakePlayback : public VideoStreamPlayback {
	bool playing = false;

public:
	Ref<ImageTexture> image_texture;
	Ref<SilentTexture> silent_texture;
	int updates_left = 1000; // The film ends with the last one.
	Size2i next_size; // Shown by the next update.
	bool updating = false;

	void show_picture(const Size2i &p_size) {
		if (silent_texture.is_valid()) {
			silent_texture->size = p_size;
		} else {
			image_texture->set_image(Image::create_empty(p_size.width, p_size.height, false, Image::FORMAT_RGBA8));
		}
	}

	virtual void play() override { playing = true; }
	virtual void stop() override {
		if (playing && image_texture.is_valid()) {
			image_texture->update(Image::create_empty(image_texture->get_width(), image_texture->get_height(), false, Image::FORMAT_RGBA8));
		}
		playing = false;
	}
	virtual bool is_playing() const override { return playing; }
	virtual Ref<Texture2D> get_texture() const override {
		if (silent_texture.is_valid()) {
			return silent_texture;
		}
		return image_texture;
	}
	virtual void update(double p_delta) override {
		updating = true;
		if (next_size != Size2i()) {
			show_picture(next_size);
			next_size = Size2i();
		}
		updates_left--;
		if (updates_left <= 0) {
			playing = false;
		}
		updating = false;
	}
};

class FakeStream : public VideoStream {
public:
	Size2i size;
	bool silent = false;
	Ref<FakePlayback> playback; // The last one.

	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		playback.instantiate();
		if (silent) {
			playback->silent_texture.instantiate();
		} else {
			playback->image_texture.instantiate();
		}
		playback->show_picture(size);
		return playback;
	}
};

// Stands in for a texture of the paint tool. Once DrawableTexture2D has its own `picture` (#940), use that one.
class PaintedTexture : public DrawableTexture2D {
	GDCLASS(PaintedTexture, DrawableTexture2D);

	Ref<Resource> picture;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_picture", "picture"), &PaintedTexture::set_picture);
		ClassDB::bind_method(D_METHOD("get_picture"), &PaintedTexture::get_picture);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "picture", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_picture", "get_picture");
	}

public:
	void set_picture(const Ref<Resource> &p_picture) {
		picture = p_picture;
		emit_changed();
	}
	Ref<Resource> get_picture() const { return picture; }
};

struct ErrorCollector {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void collect(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorCollector *>(p_self)->messages.push_back(String::utf8(p_error) + String::utf8(p_message));
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCollector() { remove_error_handler(&handler); }
};

class ChangeCounter : public Object {
public:
	int changes = 0;

	void on_changed() { changes++; }
};

// Changes the player in a handler, once.
class PlayerChanger : public Object {
public:
	VideoStreamPlayer *player = nullptr;
	Ref<FakePlayback> playback;
	Ref<VideoStream> next_film;
	bool free_player = false;
	int calls = 0;
	bool called_in_update = false;

	void on_target_changed() {
		calls++;
		if (playback->updating) {
			called_in_update = true; // Changing the player here would crash.
			return;
		}
		if (player == nullptr) {
			return;
		}
		VideoStreamPlayer *current = player;
		player = nullptr;
		if (free_player) {
			memdelete(current);
		} else {
			current->set_stream(next_film);
		}
	}

	void on_playing_changed(bool p_playing) {
		if (p_playing || player == nullptr) {
			return;
		}
		VideoStreamPlayer *current = player;
		player = nullptr;
		current->set_stream(next_film);
	}
};

static Ref<FakeStream> create_film(const Size2i &p_size, bool p_silent = false) {
	Ref<FakeStream> film;
	film.instantiate();
	film->size = p_size;
	film->silent = p_silent;
	return film;
}

static VideoStreamPlayer *add_player(const Ref<VideoStream> &p_film, const Ref<DrawableTexture2D> &p_target = Ref<DrawableTexture2D>()) {
	VideoStreamPlayer *player = memnew(VideoStreamPlayer);
	player->set_stream(p_film);
	player->set_target_texture(p_target);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

static Ref<DrawableTexture2D> create_target() {
	Ref<DrawableTexture2D> target;
	target.instantiate();
	return target;
}

static void next_frame() {
	SceneTree::get_singleton()->process(0.05);
}

// A player reports the setup of its target texture deferred.
static void flush_signals() {
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] Without a target texture, the player behaves as before") {
	VideoStreamPlayer *player = add_player(create_film(Size2i(320, 180)));

	CHECK(player->get_target_texture().is_null());
	CHECK(player->get_output_mode() == VideoStreamPlayer::OUTPUT_MODE_AUTO);
	CHECK(player->get_minimum_size() == Size2(320, 180));
	CHECK(player->get_configuration_warnings().is_empty());

	player->set_expand(true);
	CHECK(player->get_minimum_size() == Size2());

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] The output mode decides whether the player takes space") {
	const Ref<DrawableTexture2D> target = create_target();
	VideoStreamPlayer *player = add_player(create_film(Size2i(320, 180)));

	player->set_target_texture(target);
	CHECK(player->get_target_texture() == target);
	CHECK(player->get_minimum_size() == Size2());

	player->play();
	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_DIRECT_AND_TEXTURE); // Also while a film plays.
	CHECK(player->get_minimum_size() == Size2(320, 180));
	CHECK(player->is_playing());

	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_TEXTURE_ONLY);
	CHECK(player->get_minimum_size() == Size2());

	player->set_target_texture(Ref<DrawableTexture2D>());
	CHECK(player->get_minimum_size() == Size2());

	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_AUTO);
	CHECK(player->get_minimum_size() == Size2(320, 180));

	ERR_PRINT_OFF;
	player->set_output_mode((VideoStreamPlayer::OutputMode)3);
	ERR_PRINT_ON;
	CHECK(player->get_output_mode() == VideoStreamPlayer::OUTPUT_MODE_AUTO);

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A target texture without an own size gets the size of the film") {
	const Ref<DrawableTexture2D> target = create_target();
	VideoStreamPlayer *player = add_player(Ref<VideoStream>(), target);
	CHECK(target->get_size() == Size2(64, 64)); // No film yet.
	const RID rid = target->get_rid();

	player->set_stream(create_film(Size2i(320, 180)));
	CHECK(target->get_size() == Size2(320, 180)); // Before the start.
	player->play();
	next_frame();
	CHECK(target->get_size() == Size2(320, 180));

	player->set_stream(create_film(Size2i(100, 200)));
	CHECK(target->get_size() == Size2(100, 200));

	player->set_stream(Ref<VideoStream>());
	CHECK(target->get_size() == Size2(100, 200)); // The last picture stays.

	player->set_stream(create_film(Size2i(50, 40)));
	CHECK(target->get_size() == Size2(50, 40));
	CHECK(target->get_rid() == rid); // The surfaces keep their texture.

	player->set_target_texture(Ref<DrawableTexture2D>());
	CHECK(target->get_size() == Size2(50, 40));
	player->set_stream(create_film(Size2i(320, 180)));
	CHECK(target->get_size() == Size2(50, 40)); // The link is over.

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A target texture with an own size keeps it") {
	const Ref<DrawableTexture2D> target = create_target();
	target->setup(1024, 512, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8, Color(0, 0, 0, 0));
	VideoStreamPlayer *player = add_player(create_film(Size2i(320, 180)), target);
	CHECK(target->get_size() == Size2(1024, 512));
	player->play();
	next_frame();
	player->set_stream(create_film(Size2i(100, 200)));
	CHECK(target->get_size() == Size2(1024, 512));

	// The size can also be set after the link.
	const Ref<DrawableTexture2D> late_target = create_target();
	player->set_target_texture(late_target);
	CHECK(late_target->get_size() == Size2(100, 200));
	late_target->setup(256, 256, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8, Color(0, 0, 0, 0));
	player->play();
	next_frame();
	CHECK(late_target->get_size() == Size2(256, 256));

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] The target texture follows the picture of the player") {
	const Ref<DrawableTexture2D> target = create_target();

	SUBCASE("The film reports its pictures") {
		const Ref<FakeStream> film = create_film(Size2i(10, 10));
		VideoStreamPlayer *player = add_player(film, target);
		player->play();
		film->playback->show_picture(Size2i(20, 10));
		CHECK(target->get_size() == Size2(20, 10));

		player->set_paused(true);
		film->playback->show_picture(Size2i(30, 10)); // A jump while paused.
		CHECK(target->get_size() == Size2(30, 10));
		player->set_paused(false);

		film->playback->updates_left = 1;
		next_frame();
		CHECK_FALSE(player->is_playing());
		CHECK(target->get_size() == Size2(30, 10)); // The end.
		memdelete(player);
	}

	SUBCASE("The film of a plugin does not report them") {
		const Ref<FakeStream> film = create_film(Size2i(10, 10), true);
		VideoStreamPlayer *player = add_player(film, target);
		CHECK(target->get_size() == Size2(10, 10));

		player->play();
		film->playback->show_picture(Size2i(20, 10));
		CHECK(target->get_size() == Size2(10, 10));
		next_frame();
		CHECK(target->get_size() == Size2(20, 10));

		player->set_paused(true);
		film->playback->show_picture(Size2i(30, 10));
		next_frame();
		CHECK(target->get_size() == Size2(20, 10)); // No work while paused.
		player->set_stream_position(0.5);
		CHECK(target->get_size() == Size2(30, 10)); // A jump.
		player->set_paused(false);

		film->playback->show_picture(Size2i(40, 10));
		film->playback->updates_left = 1;
		next_frame();
		CHECK_FALSE(player->is_playing());
		CHECK(target->get_size() == Size2(40, 10)); // The end.

		film->playback->show_picture(Size2i(50, 10));
		player->stop();
		CHECK(target->get_size() == Size2(50, 10));
		memdelete(player);
	}

	SUBCASE("A texture set in the middle of a film") {
		const Ref<FakeStream> film = create_film(Size2i(10, 10));
		VideoStreamPlayer *player = add_player(film);
		player->play();
		film->playback->show_picture(Size2i(20, 10));
		player->set_target_texture(target);
		CHECK(target->get_size() == Size2(20, 10));
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A new picture of the same size does not set the target texture up again") {
	ChangeCounter *counter = memnew(ChangeCounter);
	const Ref<DrawableTexture2D> target = create_target();
	const Ref<FakeStream> film = create_film(Size2i(320, 180));
	VideoStreamPlayer *player = add_player(film, target);
	flush_signals();
	target->connect_changed(callable_mp(counter, &ChangeCounter::on_changed));

	player->play();
	for (int i = 0; i < 5; i++) {
		film->playback->show_picture(Size2i(320, 180));
		next_frame();
	}
	player->stop();
	flush_signals();
	CHECK(counter->changes == 0);

	memdelete(player);
	memdelete(counter);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A hidden player goes on, a removed one stops") {
	const Ref<DrawableTexture2D> target = create_target();
	const Ref<FakeStream> film = create_film(Size2i(10, 10));
	VideoStreamPlayer *player = add_player(film, target);

	player->play();
	player->hide();
	const int updates_left = film->playback->updates_left;
	next_frame();
	CHECK(player->is_playing());
	CHECK(film->playback->updates_left == updates_left - 1);
	film->playback->show_picture(Size2i(20, 10));
	CHECK(target->get_size() == Size2(20, 10));

	SceneTree::get_singleton()->get_root()->remove_child(player);
	CHECK_FALSE(player->is_playing());
	CHECK(target->get_size() == Size2(20, 10));

	memdelete(player);
	CHECK(target->get_size() == Size2(20, 10));
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] Of several players with one target texture, the last started one is visible") {
	const Ref<DrawableTexture2D> target = create_target();
	const Ref<FakeStream> film_a = create_film(Size2i(10, 10));
	const Ref<FakeStream> film_b = create_film(Size2i(20, 20));
	VideoStreamPlayer *a = add_player(film_a, target);
	VideoStreamPlayer *b = add_player(film_b, target);

	a->play();
	CHECK(target->get_size() == Size2(10, 10));
	b->play();
	CHECK(target->get_size() == Size2(20, 20));

	// The other one plays on without a picture.
	film_a->playback->show_picture(Size2i(11, 10));
	next_frame();
	CHECK(a->is_playing());
	CHECK(target->get_size() == Size2(20, 20));

	SUBCASE("A loop is no new start") {
		a->set_loop(true);
		film_a->playback->updates_left = 1;
		next_frame();
		CHECK(a->is_playing());
		CHECK(target->get_size() == Size2(20, 20));
	}

	SUBCASE("play() takes the texture back") {
		a->play();
		CHECK(target->get_size() == Size2(11, 10));
		film_b->playback->show_picture(Size2i(21, 20));
		CHECK(target->get_size() == Size2(11, 10));
	}

	SUBCASE("A paused player keeps the texture") {
		b->set_paused(true);
		film_a->playback->show_picture(Size2i(12, 10));
		CHECK(target->get_size() == Size2(20, 20));
	}

	SUBCASE("After stop(), the next new picture takes over") {
		b->stop();
		CHECK(target->get_size() == Size2(20, 20));
		film_a->playback->show_picture(Size2i(12, 10));
		CHECK(target->get_size() == Size2(12, 10));
	}

	SUBCASE("After the end, the next new picture takes over") {
		film_b->playback->updates_left = 1;
		next_frame();
		CHECK_FALSE(b->is_playing());
		CHECK(target->get_size() == Size2(20, 20));
		film_a->playback->show_picture(Size2i(12, 10));
		CHECK(target->get_size() == Size2(12, 10));
	}

	SUBCASE("After the player is removed, the next new picture takes over") {
		memdelete(b);
		b = nullptr;
		CHECK(target->get_size() == Size2(20, 20));
		film_a->playback->show_picture(Size2i(12, 10));
		CHECK(target->get_size() == Size2(12, 10));
	}

	memdelete(a);
	if (b) {
		memdelete(b);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] Mipmaps of the target texture can be turned on at any time") {
	ChangeCounter *counter = memnew(ChangeCounter);
	const Ref<DrawableTexture2D> target = create_target();
	VideoStreamPlayer *a = add_player(create_film(Size2i(10, 10)), target);
	VideoStreamPlayer *b = add_player(create_film(Size2i(20, 20)), target);
	b->play();
	flush_signals();
	target->connect_changed(callable_mp(counter, &ChangeCounter::on_changed));

	target->set_use_mipmaps(true);
	CHECK(target->get_use_mipmaps());
	flush_signals();
	CHECK(counter->changes == 2); // The flag, and one setup by the player that writes.
	CHECK(target->get_size() == Size2(20, 20));

	b->set_stream(create_film(Size2i(30, 30)));
	CHECK(target->get_use_mipmaps());
	CHECK(target->get_size() == Size2(30, 30));

	memdelete(a);
	memdelete(b);
	memdelete(counter);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A painted texture is never overwritten") {
	const String message = "\"Target Texture\" is a painted texture. The video is not written into it. Use a new DrawableTexture2D.";
	Ref<PaintedTexture> target;
	target.instantiate();
	Ref<Resource> picture;
	picture.instantiate();
	target->set_picture(picture);
	const Ref<FakeStream> film = create_film(Size2i(320, 180));
	VideoStreamPlayer *player = add_player(film);

	ErrorCollector errors;
	ERR_PRINT_OFF;
	player->set_target_texture(target);
	player->play();
	for (int i = 0; i < 3; i++) {
		film->playback->show_picture(Size2i(320 + i, 180));
		next_frame();
	}
	ERR_PRINT_ON;
	REQUIRE(errors.messages.size() == 1); // Not for every picture.
	CHECK(errors.messages[0] == message);
	CHECK(player->is_playing());
	CHECK(target->get_size() == Size2(64, 64)); // Not touched.
	CHECK(player->get_minimum_size() == Size2(322, 180)); // In Auto mode, the player draws itself.
	REQUIRE(player->get_configuration_warnings().size() == 1);
	CHECK(player->get_configuration_warnings()[0] == message);

	target->set_picture(Ref<Resource>());
	CHECK(target->get_size() == Size2(322, 180));
	CHECK(player->get_minimum_size() == Size2());
	CHECK(player->get_configuration_warnings().is_empty());
	CHECK(errors.messages.size() == 1);

	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A picture of the film is never saved") {
	const Ref<DrawableTexture2D> target = create_target();
	const Ref<FakeStream> film = create_film(Size2i(320, 180));
	VideoStreamPlayer *player = add_player(film, target);
	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_DIRECT_AND_TEXTURE);
	player->play();
	film->playback->show_picture(Size2i(320, 180));
	next_frame();
	player->set_stream(Ref<VideoStream>()); // The fake film cannot be saved. Its picture stays in the texture.
	REQUIRE(target->get_size() == Size2(320, 180));

	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(player) == OK);
	const String path = TestUtils::get_temp_path("video_target.tscn");
	REQUIRE(ResourceSaver::save(scene, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("[sub_resource type=\"DrawableTexture2D\""));
	CHECK(text.contains("target_texture = SubResource("));
	CHECK(text.contains("output_mode = 1"));
	CHECK_FALSE(text.contains("Image"));
	CHECK_FALSE(text.contains("PackedByteArray"));

	// Without the two properties, the file is as before.
	player->set_target_texture(Ref<DrawableTexture2D>());
	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_AUTO);
	REQUIRE(scene->pack(player) == OK);
	REQUIRE(ResourceSaver::save(scene, path) == OK);
	const String old_text = FileAccess::get_file_as_string(path);
	CHECK_FALSE(old_text.contains("target_texture"));
	CHECK_FALSE(old_text.contains("output_mode"));

	DirAccess::remove_absolute(path);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A target texture that does not fit gives one error, and the film goes on") {
	ErrorCollector errors;

	SUBCASE("Another format") {
		const Ref<DrawableTexture2D> target = create_target();
		target->setup(128, 128, DrawableTexture2D::DRAWABLE_FORMAT_RGBAH);
		const Ref<FakeStream> film = create_film(Size2i(320, 180));
		VideoStreamPlayer *player = add_player(film);

		ERR_PRINT_OFF;
		player->set_target_texture(target);
		player->play();
		for (int i = 0; i < 3; i++) {
			film->playback->show_picture(Size2i(320, 180));
			next_frame();
		}
		ERR_PRINT_ON;
		REQUIRE(errors.messages.size() == 1);
		CHECK(errors.messages[0] == "The video needs a DrawableTexture2D with the format RGBA8.");
		CHECK(player->is_playing());
		CHECK(target->get_size() == Size2(128, 128));
		CHECK(player->get_minimum_size() == Size2(320, 180)); // In Auto mode, the player draws itself.

		target->setup(128, 128, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
		CHECK(player->get_minimum_size() == Size2());
		CHECK(errors.messages.size() == 1);
		memdelete(player);
	}

	SUBCASE("A film that is too large") {
		const Ref<DrawableTexture2D> target = create_target();
		VideoStreamPlayer *player = add_player(create_film(Size2i(320, 180)), target);

		ERR_PRINT_OFF;
		player->set_stream(create_film(Size2i(16384, 8192), true));
		player->play();
		next_frame();
		next_frame();
		ERR_PRINT_ON;
		REQUIRE(errors.messages.size() == 1);
		CHECK(errors.messages[0] == "The video has 16384 x 8192 pixels. A DrawableTexture2D has at most 16383 per side.");
		CHECK(player->is_playing());
		CHECK(target->get_size() == Size2(320, 180));
		CHECK(player->get_minimum_size() == Size2(16384, 8192));

		player->set_stream(Ref<VideoStream>());
		CHECK(target->get_size() == Size2(320, 180)); // The last picture stays.

		player->set_stream(create_film(Size2i(16383, 1), true)); // The largest side that fits.
		CHECK(target->get_size() == Size2(16383, 1));
		CHECK(player->get_minimum_size() == Size2());
		CHECK(errors.messages.size() == 1);
		memdelete(player);
	}

	SUBCASE("A film that is too large, set before the texture") {
		const Ref<DrawableTexture2D> target = create_target();
		VideoStreamPlayer *player = add_player(create_film(Size2i(16384, 8192), true));

		ERR_PRINT_OFF;
		player->set_target_texture(target);
		ERR_PRINT_ON;
		CHECK(errors.messages.size() == 1);
		CHECK_FALSE(target->is_set_up_for_video());

		player->set_stream(Ref<VideoStream>());
		CHECK(target->is_set_up_for_video()); // Transparent, not the pink placeholder.
		CHECK(target->get_size() == Size2(64, 64));
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A listener of the target texture may change or free the player") {
	const Ref<DrawableTexture2D> target = create_target();
	const Ref<FakeStream> film = create_film(Size2i(10, 10));
	VideoStreamPlayer *player = add_player(film, target);
	const ObjectID player_id = player->get_instance_id();
	player->play();
	flush_signals();

	PlayerChanger *changer = memnew(PlayerChanger);
	changer->player = player;
	changer->playback = film->playback;
	target->connect_changed(callable_mp(changer, &PlayerChanger::on_target_changed));
	film->playback->next_size = Size2i(20, 10); // Sets the texture up in the middle of the update.

	SUBCASE("No film") {
		next_frame();
		flush_signals();
		CHECK(player->get_stream().is_null());
		CHECK_FALSE(player->is_playing());
		CHECK(target->get_size() == Size2(20, 10));
		CHECK(changer->calls == 1);
	}

	SUBCASE("A film of another size") {
		changer->next_film = create_film(Size2i(30, 30));
		next_frame();
		flush_signals();
		CHECK(player->get_stream() == changer->next_film);
		CHECK(target->get_size() == Size2(30, 30));
		CHECK(changer->calls == 2); // One setup for each size.
	}

	SUBCASE("The player is freed") {
		changer->free_player = true;
		next_frame();
		flush_signals();
		CHECK(ObjectDB::get_instance(player_id) == nullptr);
		CHECK(target->get_size() == Size2(20, 10));
		CHECK(changer->calls == 1);
	}
	CHECK_FALSE(changer->called_in_update);

	memdelete(changer);
	if (ObjectDB::get_instance(player_id) != nullptr) {
		memdelete(player);
	}
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A film set by a listener of playing_changed is let go") {
	VideoStreamPlayer *player = add_player(create_film(Size2i(10, 10)));
	player->play();

	const Ref<FakeStream> inner_film = create_film(Size2i(20, 20));
	PlayerChanger *changer = memnew(PlayerChanger);
	changer->player = player;
	changer->next_film = inner_film;
	player->connect("playing_changed", callable_mp(changer, &PlayerChanger::on_playing_changed));

	const Ref<FakeStream> outer_film = create_film(Size2i(30, 30));
	player->set_stream(outer_film);
	CHECK(player->get_stream() == outer_film);
	CHECK(player->get_minimum_size() == Size2(30, 30));

	REQUIRE(inner_film->playback.is_valid());
	List<Object::Connection> connections;
	inner_film->playback->image_texture->get_signal_connection_list("changed", &connections);
	CHECK(connections.is_empty());

	memdelete(player);
	memdelete(changer);
}

TEST_CASE("[VideoStreamPlayer] The whole video is in the middle of a target texture with an own size") {
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1920, 1080), Size2i(1920, 1080)) == Rect2i(0, 0, 1920, 1080));
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1920, 1080), Size2i(1024, 1024)) == Rect2i(0, 224, 1024, 576));
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(100, 200), Size2i(1024, 512)) == Rect2i(384, 0, 256, 512)); // Tall, and enlarged.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(16383, 1), Size2i(64, 64)) == Rect2i(0, 31, 64, 1)); // At least 1 pixel.
}

// The player leaves out the clear when the video covers the whole target texture. The pixels are checked in the test project.
TEST_CASE("[VideoStreamPlayer] The video covers the whole target texture only without bars") {
	const Size2i target_size = Size2i(1280, 720);
	const Rect2i whole_target = Rect2i(Point2i(), target_size);

	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1280, 720), target_size) == whole_target);
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(320, 180), target_size) == whole_target); // Enlarged.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(3840, 2160), target_size) == whole_target); // Reduced.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1921, 1080), target_size) == whole_target); // 719.6 rows are rounded to 720.

	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(640, 480), target_size) == Rect2i(160, 0, 960, 720)); // Left and right.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1280, 640), target_size) == Rect2i(0, 40, 1280, 640)); // Above and below.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(854, 480), target_size) == Rect2i(0, 0, 1280, 719)); // 719.4 rows are rounded to 719.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1280, 719), target_size) == Rect2i(0, 0, 1280, 719)); // One row.
	CHECK(VideoStreamPlayer::get_fitted_rect(Size2i(1279, 720), target_size) == Rect2i(0, 0, 1279, 720)); // One column.
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] A warning tells that nobody sees the film") {
	VideoStreamPlayer *player = add_player(create_film(Size2i(320, 180)));
	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_DIRECT_AND_TEXTURE);
	CHECK(player->get_configuration_warnings().is_empty());

	player->set_output_mode(VideoStreamPlayer::OUTPUT_MODE_TEXTURE_ONLY);
	REQUIRE(player->get_configuration_warnings().size() == 1);
	CHECK(player->get_configuration_warnings()[0] == "Nobody sees the video: \"Output Mode\" is \"Texture Only\", but \"Target Texture\" is empty.");

	player->set_target_texture(create_target());
	CHECK(player->get_configuration_warnings().is_empty());

	memdelete(player);
}

// A film with an even tone. Like the real ones, it keeps its state in plain values.
class TonePlayback : public FakePlayback {
	bool paused = false;
	Vector<float> tone;

public:
	static constexpr float LEVEL = 0.5;

	virtual void set_paused(bool p_paused) override { paused = p_paused; }
	virtual bool is_paused() const override { return paused; }
	virtual int get_channels() const override { return 1; }
	virtual int get_mix_rate() const override { return AudioServer::get_singleton()->get_mix_rate(); }
	virtual void update(double p_delta) override {
		FakePlayback::update(p_delta);
		if (mix_callback != nullptr) {
			mix_callback(mix_udata, tone.ptr(), tone.size()); // Takes what fits.
		}
	}

	TonePlayback() {
		tone.resize(4096);
		tone.fill(LEVEL);
		updates_left = 1000000;
	}
};

class ToneStream : public VideoStream {
public:
	Ref<TonePlayback> playback; // The last one.

	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		playback.instantiate();
		playback->image_texture.instantiate();
		playback->show_picture(Size2i(16, 16));
		return playback;
	}
};

static Ref<ToneStream> create_tone_film() {
	Ref<ToneStream> film;
	film.instantiate();
	return film;
}

// Listens on the audio thread to what the players mix into the buses "Master" and "Film".
// Create it before the players: the callback that was added first is called last.
struct BusListener {
	static constexpr int BUSES = 2;
	static constexpr int MIXES_PER_LOCK = 8; // The dummy driver mixes 4096 frames at once, the server 512.
	static constexpr uint64_t TIMEOUT_MSEC = 5000;

	SafeNumeric<int> mixes;
	SafeNumeric<int> levels[BUSES]; // Of the last mix, in thousandths.

	static void mix(void *p_self) {
		BusListener *self = static_cast<BusListener *>(p_self);
		AudioServer *audio_server = AudioServer::get_singleton();
		for (int i = 0; i < BUSES; i++) {
			const AudioFrame *frames = audio_server->thread_get_channel_mix_buffer(i, 0);
			float level = 0.0;
			for (int j = 0; j < audio_server->thread_get_mix_buffer_size(); j++) {
				level = MAX(level, Math::abs(frames[j].left));
			}
			self->levels[i].set(Math::round(level * 1000.0));
		}
		self->mixes.increment();
	}

	// Plays until the bus has this level. Returns the last level.
	int wait_for_level(int p_bus, int p_level) {
		const uint64_t end = OS::get_singleton()->get_ticks_msec() + TIMEOUT_MSEC;
		while (levels[p_bus].get() != p_level && OS::get_singleton()->get_ticks_msec() < end) {
			next_frame();
			OS::get_singleton()->delay_usec(1000);
		}
		return levels[p_bus].get();
	}

	// More than one batch, so `levels` is not from a mix before this call.
	bool wait_for_new_mixes(bool p_with_frames) {
		const int last_mix = mixes.get() + 2 * MIXES_PER_LOCK;
		const uint64_t end = OS::get_singleton()->get_ticks_msec() + TIMEOUT_MSEC;
		while (mixes.get() < last_mix && OS::get_singleton()->get_ticks_msec() < end) {
			if (p_with_frames) {
				next_frame();
			}
			OS::get_singleton()->delay_usec(1000);
		}
		return mixes.get() >= last_mix;
	}

	// For a change that keeps the level: the level of the last mix before it does not count.
	int wait_for_level_again(int p_bus, int p_level) {
		return wait_for_new_mixes(true) ? wait_for_level(p_bus, p_level) : -1;
	}

	// Without a frame in between: the player itself must be silent, also with sound left in its buffer.
	bool is_silent() {
		return wait_for_new_mixes(false) && levels[0].get() == 0 && levels[1].get() == 0;
	}

	BusListener() {
		AudioServer::get_singleton()->set_bus_count(BUSES);
		AudioServer::get_singleton()->set_bus_name(1, "Film");
		AudioServer::get_singleton()->add_mix_callback(mix, this);
	}
	~BusListener() {
		AudioServer::get_singleton()->lock();
		AudioServer::get_singleton()->remove_mix_callback(mix, this);
		AudioServer::get_singleton()->unlock();
	}
};

static VideoStreamPlayer *add_tone_player(const Ref<ToneStream> &p_film) {
	VideoStreamPlayer *player = memnew(VideoStreamPlayer);
	player->set_buffering_msec(2000); // More than the silent checks could use up.
	player->set_stream(p_film);
	SceneTree::get_singleton()->get_root()->add_child(player);
	return player;
}

TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] The sound follows volume, bus, pause, seek and the end of the film") {
	BusListener listener;
	const Ref<ToneStream> film = create_tone_film();
	VideoStreamPlayer *player = add_tone_player(film);
	ChangeCounter *finished = memnew(ChangeCounter);
	player->connect("finished", callable_mp(finished, &ChangeCounter::on_changed));

	CHECK(listener.is_silent());
	player->play();
	CHECK(listener.wait_for_level(0, 500) == 500);
	CHECK(listener.levels[1].get() == 0);

	player->set_volume(0.5);
	CHECK(player->get_volume() == doctest::Approx(0.5));
	CHECK(listener.wait_for_level(0, 250) == 250);
	player->set_volume(1.0);

	player->set_bus("Film");
	CHECK(listener.wait_for_level(1, 500) == 500);
	CHECK(listener.wait_for_level(0, 0) == 0);

	player->set_paused(true);
	CHECK(listener.is_silent());
	player->set_paused(false);
	CHECK(listener.wait_for_level(1, 500) == 500);

	SceneTree::get_singleton()->set_pause(true);
	CHECK(listener.is_silent());
	SceneTree::get_singleton()->set_pause(false);
	CHECK(listener.wait_for_level(1, 500) == 500);

	player->set_stream_position(0.5);
	CHECK(listener.wait_for_level_again(1, 500) == 500);

	player->stop();
	CHECK(listener.is_silent());
	player->play();
	CHECK(listener.wait_for_level(1, 500) == 500);

	player->set_loop(true);
	film->playback->updates_left = 1;
	next_frame();
	CHECK(player->is_playing());
	film->playback->updates_left = 1000000;
	CHECK(listener.wait_for_level_again(1, 500) == 500);
	CHECK(finished->changes == 0);

	player->set_loop(false);
	film->playback->updates_left = 1;
	next_frame();
	CHECK_FALSE(player->is_playing());
	CHECK(finished->changes == 1);
	CHECK(listener.is_silent());

	const Ref<ToneStream> next_film = create_tone_film();
	player->set_stream(next_film);
	CHECK(listener.is_silent());
	player->play();
	CHECK(listener.wait_for_level(1, 500) == 500);

	memdelete(player);
	CHECK(listener.is_silent());
	memdelete(finished);
}

// Its real judge is the ThreadSanitizer: it reports each value that the audio thread reads without a lock.
TEST_CASE("[SceneTree][Audio][VideoStreamPlayer] The player can be changed while the audio thread mixes") {
	BusListener listener;
	Ref<ToneStream> film = create_tone_film();
	VideoStreamPlayer *player = add_tone_player(film);
	player->play();

	const int last_mix = listener.mixes.get() + 10 * BusListener::MIXES_PER_LOCK;
	const uint64_t end = OS::get_singleton()->get_ticks_msec() + 2 * BusListener::TIMEOUT_MSEC;
	int rounds = 0;
	while (listener.mixes.get() < last_mix && OS::get_singleton()->get_ticks_msec() < end) {
		player->set_volume(rounds % 2 == 0 ? 0.25 : 0.75);
		player->set_speed_scale(rounds % 2 == 0 ? 0.5 : 2.0);
		player->set_bus(rounds % 2 == 0 ? "Film" : "Master");
		next_frame();

		switch (rounds % 8) {
			case 1: {
				player->set_paused(true);
				player->set_paused(false);
			} break;
			case 2: {
				SceneTree::get_singleton()->set_pause(true);
				SceneTree::get_singleton()->set_pause(false);
			} break;
			case 3: {
				player->set_stream_position(0.5);
			} break;
			case 4: {
				player->stop();
				player->play();
			} break;
			case 5: {
				player->set_loop(true);
				film->playback->updates_left = 1;
				next_frame(); // Starts again.
				film->playback->updates_left = 1000000;
			} break;
			case 6: {
				player->set_loop(false);
				film->playback->updates_left = 1;
				next_frame(); // Ends.
				film->playback->updates_left = 1000000;
				player->play();
			} break;
			case 7: {
				film = create_tone_film();
				player->set_stream(film);
				player->play();
			} break;
		}
		rounds++;
	}
	CHECK(listener.mixes.get() >= last_mix);
	CHECK(rounds >= 8); // Every change at least once.

	player->set_volume(1.0);
	player->set_speed_scale(1.0);
	player->set_bus("Film");
	CHECK(player->is_playing());
	CHECK(listener.wait_for_level(1, 500) == 500);

	memdelete(player);
}

} // namespace TestVideoStreamPlayer
