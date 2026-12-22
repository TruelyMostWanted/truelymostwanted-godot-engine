/**************************************************************************/
/*  test_animated_image_texture.h                                         */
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

#pragma once

#include "../animated_image_texture.h"
#include "test_animated_image.h"

#include "core/os/thread.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

namespace TestAnimatedImageTexture {

using namespace TestAnimatedImage;

// Red 100 ms, green 200 ms, blue 300 ms. 0 plays: forever.
static Ref<AnimatedImage> make_three_frames(int p_plays) {
	PackedByteArray data = gif_three_frames();
	if (p_plays != 1) {
		const int header_size = gif_header(1, 1).size();
		data = gif_join({ data.slice(0, header_size), gif_loop(p_plays == 0 ? 0 : p_plays - 1), data.slice(header_size) });
	}
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(data);
	REQUIRE(animated_image.is_valid());
	REQUIRE(animated_image->get_frame_count() == 3);
	REQUIRE(animated_image->get_loop_count() == p_plays);
	return animated_image;
}

static Ref<AnimatedImage> make_still() {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({ gif_header(2, 1), gif_image(Rect2i(0, 0, 2, 1), { 1, 3 }), gif_end() }));
	REQUIRE(animated_image.is_valid());
	return animated_image;
}

static Ref<AnimatedImageTexture> make_texture(int p_plays = 0) {
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(make_three_frames(p_plays));
	REQUIRE(texture.is_valid());
	return texture;
}

// The clocks move at the end of a game frame, so a second one without time looks at them.
static void pass_time(double p_seconds) {
	SceneTree::get_singleton()->process(p_seconds);
	SceneTree::get_singleton()->process(0.0);
}

// Checks the number of the frame and its first pixel.
static void check_shows(const Ref<AnimatedImageTexture> &p_texture, int p_frame, uint32_t p_color) {
	CHECK(p_texture->get_current_frame() == p_frame);
	const Ref<Image> picture = p_texture->get_image();
	REQUIRE(picture.is_valid());
	CHECK(gif_get_pixel(picture->get_data(), 0) == p_color);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] Defaults and an empty texture") {
	Ref<AnimatedImageTexture> texture;
	texture.instantiate();
	MessageRecorder messages;
	CHECK(texture->get_animated_image().is_null());
	CHECK(texture->get_clock() == StringName("game"));
	CHECK(texture->get_current_frame() == 0);
	CHECK(texture->get_loop_mode() == AnimatedImageTexture::LOOP_FROM_FILE);
	CHECK_FALSE(texture->is_paused());
	CHECK(texture->get_speed_scale() == 1.0f);

	CHECK(texture->get_size() == Size2(0, 0));
	CHECK(texture->get_image().is_null());
	CHECK(texture->get_rid().is_valid());
	texture->restart();
	pass_time(1.0);
	CHECK_FALSE(texture->is_playing());

	Ref<AnimatedImage> empty;
	empty.instantiate();
	texture->set_animated_image(empty);
	CHECK(texture->get_size() == Size2(0, 0));
	CHECK(texture->get_image().is_null());
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());

	texture->set_current_frame(1);
	CHECK(messages.errors.size() == 1);
	CHECK(texture->get_current_frame() == 0);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] Create from an animated image") {
	const Ref<AnimatedImage> animated_image = make_three_frames(1);
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(animated_image);
	REQUIRE(texture.is_valid());
	CHECK(texture->get_animated_image() == animated_image);

	Ref<AnimatedImage> empty;
	empty.instantiate();
	MessageRecorder messages;
	CHECK(AnimatedImageTexture::create_from_animated_image(Ref<AnimatedImage>()).is_null());
	CHECK(messages.errors.size() == 1);
	CHECK(AnimatedImageTexture::create_from_animated_image(empty).is_null());
	CHECK(messages.errors.size() == 2);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: It is a texture with the picture of the frame") {
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(make_still());
	REQUIRE(texture.is_valid());
	CHECK(texture->get_width() == 2);
	CHECK(texture->get_height() == 1);
	CHECK(texture->has_alpha());

	const Ref<Image> picture = texture->get_image();
	REQUIRE(picture.is_valid());
	CHECK(picture->get_size() == Vector2i(2, 1));
	CHECK(picture->get_format() == Image::FORMAT_RGBA8);
	CHECK(gif_get_pixel(picture->get_data(), 0) == GREEN);
	CHECK(gif_get_pixel(picture->get_data(), 1) == WHITE);

	const RID rid = texture->get_rid();
	CHECK(rid.is_valid());
	CHECK(texture->get_rid() == rid);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: Every frame stays for its time") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	const RID rid = texture->get_rid();
	check_shows(texture, 0, RED);
	pass_time(0.05);
	check_shows(texture, 0, RED);
	pass_time(0.06);
	check_shows(texture, 1, GREEN);
	pass_time(0.15);
	check_shows(texture, 1, GREEN);
	pass_time(0.05);
	check_shows(texture, 2, BLUE);
	pass_time(0.25);
	check_shows(texture, 2, BLUE);
	pass_time(0.05);
	check_shows(texture, 0, RED); // Forever.
	CHECK(texture->get_rid() == rid);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: At most one new frame per game frame") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	pass_time(10.0);
	check_shows(texture, 1, GREEN);
	// The time left is at most the length of the frame: one more step, then the next frame has its own time again.
	pass_time(0.01);
	check_shows(texture, 2, BLUE);
	pass_time(0.01);
	check_shows(texture, 2, BLUE);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-11: It starts at the first use") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	pass_time(0.15);
	check_shows(texture, 0, RED); // Looking at the picture is no use.
	CHECK_FALSE(texture->is_playing());

	texture->get_rid();
	CHECK(texture->is_playing());
	check_shows(texture, 0, RED);
	pass_time(0.05);
	check_shows(texture, 0, RED);
	pass_time(0.06);
	check_shows(texture, 1, GREEN);
}

static void use_on_thread(void *p_texture) {
	static_cast<AnimatedImageTexture *>(p_texture)->get_rid();
	static_cast<AnimatedImageTexture *>(p_texture)->get_image();
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-11: The first use on another thread") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	Thread thread;
	thread.start(use_on_thread, texture.ptr());
	thread.wait_to_finish();
	pass_time(0.0); // The start comes with the messages of the main thread.
	CHECK(texture->is_playing());
	pass_time(0.11);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-10: Clocks") {
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AnimatedImageTexture> texture = make_texture();

	SUBCASE("The clock game stops with the game") {
		texture->get_rid();
		tree->set_pause(true);
		pass_time(0.15);
		check_shows(texture, 0, RED);
		CHECK(texture->is_playing()); // A paused game does not change it.
		tree->set_pause(false);
		pass_time(0.11);
		check_shows(texture, 1, GREEN);
	}

	SUBCASE("The clock always runs on") {
		texture->set_clock("always");
		texture->get_rid();
		tree->set_pause(true);
		pass_time(0.11);
		check_shows(texture, 1, GREEN);
		tree->set_pause(false);
	}

	SUBCASE("Another clock while it plays") {
		texture->get_rid();
		tree->set_pause(true);
		texture->set_clock("always");
		pass_time(0.0);
		pass_time(0.11);
		check_shows(texture, 1, GREEN);
		tree->set_pause(false);
	}

	SUBCASE("An unknown clock warns when it starts, and game is used") {
		MessageRecorder messages;
		texture->set_clock("menu");
		CHECK(messages.warnings.is_empty());
		texture->get_rid();
		pass_time(0.11);
		texture->set_paused(true);
		texture->set_paused(false);
		CHECK(messages.errors.is_empty());
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0] == "AnimatedImageTexture: no clock named \"menu\". The clock \"game\" is used.");
		CHECK(texture->get_clock() == StringName("menu"));
		check_shows(texture, 1, GREEN);
	}

	SUBCASE("An own clock that is removed") {
		Ref<Clock> clock;
		clock.instantiate();
		clock->set_clock_name("animated_image_test");
		TimeServer::get_singleton()->add_clock(clock);
		texture->set_clock("animated_image_test");
		texture->get_rid();
		pass_time(0.11);
		check_shows(texture, 1, GREEN);

		MessageRecorder messages;
		TimeServer::get_singleton()->remove_clock("animated_image_test");
		pass_time(0.0);
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.size() == 1);
		pass_time(0.21);
		check_shows(texture, 2, BLUE);
	}
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Pause, go on and start again") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	pass_time(0.05);
	texture->set_paused(true);
	CHECK(texture->is_paused());
	CHECK_FALSE(texture->is_playing());
	pass_time(1.0);
	check_shows(texture, 0, RED);

	texture->set_paused(false);
	CHECK(texture->is_playing());
	pass_time(0.06); // It goes on from the 50 ms before.
	check_shows(texture, 1, GREEN);

	texture->restart();
	check_shows(texture, 0, RED);
	pass_time(0.11);
	check_shows(texture, 1, GREEN);

	texture->set_paused(true);
	texture->restart();
	check_shows(texture, 0, RED);
	CHECK(texture->is_paused());
	pass_time(0.15);
	check_shows(texture, 0, RED);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Jump to a frame") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	texture->set_current_frame(2);
	check_shows(texture, 2, BLUE);
	texture->set_current_frame(1);
	check_shows(texture, 1, GREEN);
	pass_time(0.15);
	check_shows(texture, 1, GREEN);
	pass_time(0.06);
	check_shows(texture, 2, BLUE);

	MessageRecorder messages;
	texture->set_current_frame(-1);
	texture->set_current_frame(3);
	CHECK(messages.errors.size() == 2);
	check_shows(texture, 2, BLUE);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: A jump after the end shows the frame and does not play") {
	const Ref<AnimatedImageTexture> texture = make_texture(1);
	texture->get_rid();
	texture->set_current_frame(2);
	pass_time(0.31);
	check_shows(texture, 2, BLUE);
	REQUIRE_FALSE(texture->is_playing()); // The end.

	texture->set_current_frame(1);
	check_shows(texture, 1, GREEN);
	CHECK_FALSE(texture->is_playing());
	pass_time(1.0);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Speed") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->set_speed_scale(2.0f);
	texture->get_rid();
	pass_time(0.06);
	check_shows(texture, 1, GREEN);
	texture->set_speed_scale(0.0f);
	pass_time(10.0);
	check_shows(texture, 1, GREEN);

	MessageRecorder messages;
	texture->set_speed_scale(-1.0f);
	texture->set_speed_scale(NAN);
	CHECK(messages.errors.size() == 2);
	CHECK(texture->get_speed_scale() == 0.0f);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-7, REQ-9: As often as the file says") {
	const Array once = { {} };
	const Ref<AnimatedImageTexture> texture = make_texture(2);
	texture->get_rid();
	SIGNAL_WATCH(texture.ptr(), "finished");
	pass_time(0.11);
	pass_time(0.21);
	pass_time(0.31);
	check_shows(texture, 0, RED); // The second play.
	SIGNAL_CHECK_FALSE("finished");
	pass_time(0.11);
	pass_time(0.21);
	check_shows(texture, 2, BLUE);
	SIGNAL_CHECK_FALSE("finished"); // The last frame stays for its full time.
	pass_time(0.31);
	SIGNAL_CHECK("finished", once);
	check_shows(texture, 2, BLUE);
	CHECK_FALSE(texture->is_playing());
	pass_time(1.0);
	SIGNAL_CHECK_FALSE("finished");
	check_shows(texture, 2, BLUE);

	// The plays are counted anew.
	texture->restart();
	CHECK(texture->is_playing());
	pass_time(0.11);
	pass_time(0.21);
	pass_time(0.31);
	check_shows(texture, 0, RED);
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(texture.ptr(), "finished");
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-7, REQ-9: Forever or once instead") {
	const Array once = { {} };
	const Ref<AnimatedImageTexture> texture = make_texture(1);
	texture->set_loop_mode(AnimatedImageTexture::LOOP_FOREVER);
	texture->get_rid();
	SIGNAL_WATCH(texture.ptr(), "finished");
	texture->set_current_frame(2);
	pass_time(0.31);
	check_shows(texture, 0, RED);
	SIGNAL_CHECK_FALSE("finished");

	texture->set_loop_mode(AnimatedImageTexture::LOOP_ONCE); // Counts from the next end.
	CHECK(texture->is_playing());
	texture->set_current_frame(2);
	pass_time(0.31);
	check_shows(texture, 2, BLUE);
	SIGNAL_CHECK("finished", once);
	SIGNAL_UNWATCH(texture.ptr(), "finished");

	MessageRecorder messages;
	texture->set_loop_mode(AnimatedImageTexture::LoopMode(-1));
	texture->set_loop_mode(AnimatedImageTexture::LoopMode(3));
	CHECK(messages.errors.size() == 2);
	CHECK(texture->get_loop_mode() == AnimatedImageTexture::LOOP_ONCE);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-9: A single picture never plays and never ends") {
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(make_still());
	REQUIRE(texture.is_valid());
	SIGNAL_WATCH(texture.ptr(), "finished");
	texture->set_loop_mode(AnimatedImageTexture::LOOP_ONCE);
	texture->get_rid();
	pass_time(1.0);
	CHECK_FALSE(texture->is_playing());
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(texture.ptr(), "finished");
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-12: A copy has its own time and the same file") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->set_speed_scale(0.5f);
	texture->set_clock("always");
	texture->get_rid();
	pass_time(0.21);
	check_shows(texture, 1, GREEN);

	const Ref<AnimatedImageTexture> copy = texture->duplicate();
	REQUIRE(copy.is_valid());
	CHECK(copy->get_animated_image() == texture->get_animated_image());
	CHECK(copy->get_speed_scale() == 0.5f);
	CHECK(copy->get_clock() == StringName("always"));
	CHECK_FALSE(copy->is_playing());
	check_shows(copy, 0, RED);

	copy->get_rid();
	texture->set_paused(true);
	pass_time(0.21);
	check_shows(copy, 1, GREEN);
	copy->set_current_frame(2);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-22: A new image begins at frame 0, only then it is changed") {
	const Array once = { {} };
	const Ref<AnimatedImageTexture> texture = make_texture();
	const RID rid = texture->get_rid();
	SIGNAL_WATCH(texture.ptr(), "changed");
	pass_time(0.11);
	check_shows(texture, 1, GREEN);
	SIGNAL_CHECK_FALSE("changed"); // Not for every frame.

	texture->set_animated_image(make_still());
	SIGNAL_CHECK("changed", once);
	CHECK(texture->get_size() == Size2(2, 1));
	CHECK(texture->get_rid() == rid);
	check_shows(texture, 0, GREEN);
	CHECK_FALSE(texture->is_playing());

	// Other data in the same image counts as well.
	texture->get_animated_image()->set_data(gif_three_frames());
	SIGNAL_CHECK("changed", once);
	CHECK(texture->get_size() == Size2(1, 1));
	check_shows(texture, 0, RED);
	CHECK(texture->is_playing());

	texture->set_animated_image(Ref<AnimatedImage>());
	SIGNAL_CHECK("changed", once);
	CHECK(texture->get_image().is_null());
	CHECK_FALSE(texture->is_playing());
	SIGNAL_UNWATCH(texture.ptr(), "changed");
}

} // namespace TestAnimatedImageTexture
