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

#include "modules/modules_enabled.gen.h" // For webm.

#ifdef MODULE_WEBM_ENABLED

#include "core/object/callable_mp.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_utils.h"

#include "modules/webm/video_stream_webm.h"

namespace TestVideoStreamPlayer {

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

} // namespace TestVideoStreamPlayer

#endif // MODULE_WEBM_ENABLED
