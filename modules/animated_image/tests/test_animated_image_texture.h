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

#include "core/os/memory.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED
#include "../editor/animated_image_editor_plugin.h"
#endif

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

// One game frame. The next picture is there when it ends, however slow the worker thread is.
static void process_frame(const Ref<AnimatedImageTexture> &p_texture, double p_seconds) {
	SceneTree::get_singleton()->process(p_seconds);
	p_texture->wait_for_next_frame();
}

// The clocks move at the end of a game frame, so a second one without time looks at them.
static void pass_time(const Ref<AnimatedImageTexture> &p_texture, double p_seconds) {
	process_frame(p_texture, p_seconds);
	process_frame(p_texture, 0.0);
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
	CHECK_FALSE(texture->has_mipmaps());
	CHECK(texture->get_speed_scale() == 1.0f);

	CHECK(texture->get_size() == Size2(0, 0));
	CHECK(texture->get_format() == Image::FORMAT_MAX);
	CHECK_FALSE(texture->is_pixel_opaque(0, 0));
	CHECK(texture->get_image().is_null());
	CHECK(texture->get_rid().is_valid());
	texture->restart();
	pass_time(texture, 1.0);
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
	CHECK(texture->get_format() == Image::FORMAT_RGBA8);
	CHECK(texture->get_mipmap_count() == 0);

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

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: A click finds the visible pixels of the shown frame") {
	const Rect2i rect(0, 0, 4, 1);
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(AnimatedImage::load_from_buffer(gif_join({
			png_header(4, 1),
			png_animation(2),
			png_control(0, rect),
			png_data(4, { RED, TRANSPARENT_PIXEL, 0xFF000019, 0xFF00001A }), // Alpha 25 is below 10 %, 26 is above.
			png_control(1, rect),
			png_frame_data(2, 4, { TRANSPARENT_PIXEL, GREEN, GREEN, TRANSPARENT_PIXEL }),
			png_end(),
	})));
	REQUIRE(texture.is_valid());
	MessageRecorder messages;
	CHECK(texture->is_pixel_opaque(0, 0));
	CHECK_FALSE(texture->is_pixel_opaque(1, 0));
	CHECK_FALSE(texture->is_pixel_opaque(2, 0));
	CHECK(texture->is_pixel_opaque(3, 0));

	texture->set_current_frame(1);
	CHECK_FALSE(texture->is_pixel_opaque(0, 0));
	CHECK(texture->is_pixel_opaque(1, 0));
	CHECK(texture->is_pixel_opaque(2, 0));
	CHECK_FALSE(texture->is_pixel_opaque(3, 0));

	// Outside of the picture.
	CHECK_FALSE(texture->is_pixel_opaque(-1, 0));
	CHECK_FALSE(texture->is_pixel_opaque(4, 0));
	CHECK_FALSE(texture->is_pixel_opaque(1, -1));
	CHECK_FALSE(texture->is_pixel_opaque(1, 1));
	CHECK(messages.errors.is_empty());
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: Every frame stays for its time") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	const RID rid = texture->get_rid();
	check_shows(texture, 0, RED);
	pass_time(texture, 0.05);
	check_shows(texture, 0, RED);
	pass_time(texture, 0.06);
	check_shows(texture, 1, GREEN);
	pass_time(texture, 0.15);
	check_shows(texture, 1, GREEN);
	pass_time(texture, 0.05);
	check_shows(texture, 2, BLUE);
	pass_time(texture, 0.25);
	check_shows(texture, 2, BLUE);
	pass_time(texture, 0.05);
	check_shows(texture, 0, RED); // Forever.
	CHECK(texture->get_rid() == rid);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-4: At most one new frame per game frame") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	pass_time(texture, 10.0);
	check_shows(texture, 1, GREEN);
	// The time left is at most the length of the frame: one more step, then the next frame has its own time again.
	pass_time(texture, 0.01);
	check_shows(texture, 2, BLUE);
	pass_time(texture, 0.01);
	check_shows(texture, 2, BLUE);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-11: It starts at the first use") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	pass_time(texture, 0.15);
	check_shows(texture, 0, RED); // Looking at the picture is no use.
	CHECK_FALSE(texture->is_playing());

	texture->get_rid();
	CHECK(texture->is_playing());
	check_shows(texture, 0, RED);
	pass_time(texture, 0.05);
	check_shows(texture, 0, RED);
	pass_time(texture, 0.06);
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
	pass_time(texture, 0.0); // The start comes with the messages of the main thread.
	CHECK(texture->is_playing());
	pass_time(texture, 0.11);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-10: Clocks") {
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AnimatedImageTexture> texture = make_texture();

	SUBCASE("The clock game stops with the game") {
		texture->get_rid();
		tree->set_pause(true);
		pass_time(texture, 0.15);
		check_shows(texture, 0, RED);
		CHECK(texture->is_playing()); // A paused game does not change it.
		tree->set_pause(false);
		pass_time(texture, 0.11);
		check_shows(texture, 1, GREEN);
	}

	SUBCASE("The clock always runs on") {
		texture->set_clock("always");
		texture->get_rid();
		tree->set_pause(true);
		pass_time(texture, 0.11);
		check_shows(texture, 1, GREEN);
		tree->set_pause(false);
	}

	SUBCASE("Another clock while it plays") {
		texture->get_rid();
		tree->set_pause(true);
		texture->set_clock("always");
		pass_time(texture, 0.0);
		pass_time(texture, 0.11);
		check_shows(texture, 1, GREEN);
		tree->set_pause(false);
	}

	SUBCASE("An unknown clock warns when it starts, and game is used") {
		MessageRecorder messages;
		texture->set_clock("menu");
		CHECK(messages.warnings.is_empty());
		texture->get_rid();
		pass_time(texture, 0.11);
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
		pass_time(texture, 0.11);
		check_shows(texture, 1, GREEN);

		MessageRecorder messages;
		TimeServer::get_singleton()->remove_clock("animated_image_test");
		pass_time(texture, 0.0);
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.size() == 1);
		pass_time(texture, 0.21);
		check_shows(texture, 2, BLUE);
	}
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Pause, go on and start again") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	pass_time(texture, 0.05);
	texture->set_paused(true);
	CHECK(texture->is_paused());
	CHECK_FALSE(texture->is_playing());
	pass_time(texture, 1.0);
	check_shows(texture, 0, RED);

	texture->set_paused(false);
	CHECK(texture->is_playing());
	pass_time(texture, 0.06); // It goes on from the 50 ms before.
	check_shows(texture, 1, GREEN);

	texture->restart();
	check_shows(texture, 0, RED);
	pass_time(texture, 0.11);
	check_shows(texture, 1, GREEN);

	texture->set_paused(true);
	texture->restart();
	check_shows(texture, 0, RED);
	CHECK(texture->is_paused());
	pass_time(texture, 0.15);
	check_shows(texture, 0, RED);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Jump to a frame") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->get_rid();
	texture->set_current_frame(2);
	check_shows(texture, 2, BLUE);
	texture->set_current_frame(1);
	check_shows(texture, 1, GREEN);
	pass_time(texture, 0.15);
	check_shows(texture, 1, GREEN);
	pass_time(texture, 0.06);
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
	pass_time(texture, 0.31);
	check_shows(texture, 2, BLUE);
	REQUIRE_FALSE(texture->is_playing()); // The end.

	texture->set_current_frame(1);
	check_shows(texture, 1, GREEN);
	CHECK_FALSE(texture->is_playing());
	pass_time(texture, 1.0);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-8: Speed") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->set_speed_scale(2.0f);
	texture->get_rid();
	pass_time(texture, 0.06);
	check_shows(texture, 1, GREEN);
	texture->set_speed_scale(0.0f);
	pass_time(texture, 10.0);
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
	pass_time(texture, 0.11);
	pass_time(texture, 0.21);
	pass_time(texture, 0.31);
	check_shows(texture, 0, RED); // The second play.
	SIGNAL_CHECK_FALSE("finished");
	pass_time(texture, 0.11);
	pass_time(texture, 0.21);
	check_shows(texture, 2, BLUE);
	SIGNAL_CHECK_FALSE("finished"); // The last frame stays for its full time.
	pass_time(texture, 0.31);
	SIGNAL_CHECK("finished", once);
	check_shows(texture, 2, BLUE);
	CHECK_FALSE(texture->is_playing());
	pass_time(texture, 1.0);
	SIGNAL_CHECK_FALSE("finished");
	check_shows(texture, 2, BLUE);

	// The plays are counted anew.
	texture->restart();
	CHECK(texture->is_playing());
	pass_time(texture, 0.11);
	pass_time(texture, 0.21);
	pass_time(texture, 0.31);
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
	pass_time(texture, 0.31);
	check_shows(texture, 0, RED);
	SIGNAL_CHECK_FALSE("finished");

	texture->set_loop_mode(AnimatedImageTexture::LOOP_ONCE); // Counts from the next end.
	CHECK(texture->is_playing());
	texture->set_current_frame(2);
	pass_time(texture, 0.31);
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
	pass_time(texture, 1.0);
	CHECK_FALSE(texture->is_playing());
	SIGNAL_CHECK_FALSE("finished");
	SIGNAL_UNWATCH(texture.ptr(), "finished");
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-12: A copy has its own time and the same file") {
	const Ref<AnimatedImageTexture> texture = make_texture();
	texture->set_speed_scale(0.5f);
	texture->set_clock("always");
	texture->set_mipmaps(true);
	texture->get_rid();
	pass_time(texture, 0.21);
	check_shows(texture, 1, GREEN);

	const Ref<AnimatedImageTexture> copy = texture->duplicate();
	REQUIRE(copy.is_valid());
	CHECK(copy->get_animated_image() == texture->get_animated_image());
	CHECK(copy->get_speed_scale() == 0.5f);
	CHECK(copy->get_clock() == StringName("always"));
	CHECK(copy->has_mipmaps());
	CHECK_FALSE(copy->is_playing());
	check_shows(copy, 0, RED);

	copy->get_rid();
	texture->set_paused(true);
	pass_time(copy, 0.21);
	check_shows(copy, 1, GREEN);
	copy->set_current_frame(2);
	check_shows(texture, 1, GREEN);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-22: A new image begins at frame 0, only then it is changed") {
	const Array once = { {} };
	const Ref<AnimatedImageTexture> texture = make_texture();
	const RID rid = texture->get_rid();
	SIGNAL_WATCH(texture.ptr(), "changed");
	pass_time(texture, 0.11);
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

// Many frames of 64 x 64 px with 100 ms each, in the colors red, green and blue by turns.
static constexpr int LARGE_SIDE = 64;
static constexpr int64_t LARGE_CANVAS_BYTES = LARGE_SIDE * LARGE_SIDE * 4;

static Ref<AnimatedImage> make_large(int p_frames) {
	PackedByteArray packed[3];
	const uint32_t colors[3] = { RED, GREEN, BLUE };
	for (int i = 0; i < 3; i++) {
		Vector<uint32_t> pixels;
		pixels.resize(LARGE_SIDE * LARGE_SIDE);
		pixels.fill(colors[i]);
		packed[i] = png_pack_colors(LARGE_SIDE, pixels);
	}
	Vector<PackedByteArray> parts = { png_header(LARGE_SIDE, LARGE_SIDE), png_animation(p_frames) };
	uint32_t sequence = 0;
	for (int i = 0; i < p_frames; i++) {
		parts.push_back(png_control(sequence++, Rect2i(0, 0, LARGE_SIDE, LARGE_SIDE)));
		parts.push_back(i == 0 ? png_chunk("IDAT", packed[0]) : png_frame_bytes(sequence++, packed[i % 3]));
	}
	parts.push_back(png_end());
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join(parts));
	REQUIRE(animated_image.is_valid());
	REQUIRE(animated_image->get_frame_count() == p_frames);
	return animated_image;
}

#ifdef THREADS_ENABLED
// Holds all threads of the pool: a task that comes later cannot begin.
struct BusyPool {
	Semaphore go_on;
	WorkerThreadPool::GroupID group;
	int threads;

	static void hold(void *p_pool, uint32_t p_index) {
		static_cast<BusyPool *>(p_pool)->go_on.wait();
	}

	BusyPool() {
		threads = WorkerThreadPool::get_singleton()->get_thread_count();
		group = WorkerThreadPool::get_singleton()->add_native_group_task(&BusyPool::hold, this, threads, threads, true);
	}

	~BusyPool() {
		go_on.post(threads);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	}
};

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-21: A frame that is not ready comes later, and nothing waits") {
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AnimatedImageTexture> texture = make_texture();
	const RID rid = texture->get_rid();
	{
		BusyPool pool;
		// If one of these waited for the next frame, it would never end.
		for (int i = 0; i < 10; i++) {
			tree->process(0.1);
			CHECK(texture->get_rid() == rid);
			check_shows(texture, 0, RED);
		}
		CHECK(texture->is_playing());
	}

	// No frame is skipped, and the time that was lost is not caught up.
	texture->wait_for_next_frame();
	process_frame(texture, 0.0);
	check_shows(texture, 1, GREEN);
	pass_time(texture, 0.01);
	check_shows(texture, 2, BLUE);
	pass_time(texture, 0.2);
	check_shows(texture, 2, BLUE);
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-9, REQ-21: The end needs no next frame") {
	const Array once = { {} };
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AnimatedImageTexture> texture = make_texture(1);
	texture->get_rid();
	texture->set_current_frame(2);
	SIGNAL_WATCH(texture.ptr(), "finished");
	{
		BusyPool pool;
		tree->process(0.31);
		tree->process(0.0);
		SIGNAL_CHECK("finished", once);
		check_shows(texture, 2, BLUE);
	}
	SIGNAL_UNWATCH(texture.ptr(), "finished");
}
#endif // THREADS_ENABLED

#ifdef DEBUG_ENABLED
// The memory that a texture needs while it plays, after it has shown this many frames.
static int64_t get_playing_memory(const Ref<AnimatedImage> &p_animated_image, int p_shown_frames, bool p_mipmaps) {
	const int64_t before = int64_t(Memory::get_mem_usage());
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(p_animated_image);
	REQUIRE(texture.is_valid());
	texture->set_mipmaps(p_mipmaps);
	texture->get_rid();
	for (int i = 0; i < p_shown_frames; i++) {
		pass_time(texture, 0.11);
	}
	CHECK(texture->get_current_frame() == p_shown_frames);
	return int64_t(Memory::get_mem_usage()) - before;
}

TEST_CASE("[SceneTree][AnimatedImageTexture] REQ-20: 10 and 300 frames hold the same number of canvases") {
	get_playing_memory(make_large(10), 8, false); // The pools of the engine grow only once.
	const int64_t few = get_playing_memory(make_large(10), 8, false);
	const int64_t many = get_playing_memory(make_large(300), 280, false);
	// The current and the next canvas. The dummy renderer of the tests keeps a copy of the first picture.
	CHECK(few >= LARGE_CANVAS_BYTES * 3);
	CHECK(few < LARGE_CANVAS_BYTES * 4);
	CHECK(many >= LARGE_CANVAS_BYTES * 3);
	CHECK(many < LARGE_CANVAS_BYTES * 4);

	const int64_t with_mipmaps = get_playing_memory(make_large(10), 8, true);
	// A third more, and the buffers of the pictures keep some free places.
	CHECK(with_mipmaps > few * 5 / 4);
	CHECK(with_mipmaps < few * 8 / 5);
}
#endif // DEBUG_ENABLED

TEST_CASE("[SceneTree][AnimatedImageTexture] Jump, new image and delete while the worker reads") {
	SceneTree *tree = SceneTree::get_singleton();
	const Ref<AnimatedImage> large = make_large(12);
	MessageRecorder messages;
	for (int i = 0; i < 20; i++) {
		Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(large);
		texture->get_rid();
		tree->process(0.0); // The worker begins.
		texture->set_current_frame(5);
		check_shows(texture, 5, BLUE);
		tree->process(0.0);
		texture->set_current_frame(1);
		check_shows(texture, 1, GREEN);
		tree->process(0.0);
		texture->restart();
		check_shows(texture, 0, RED);
		CHECK(texture->is_playing());

		tree->process(0.0);
		texture->set_animated_image(make_three_frames(0));
		check_shows(texture, 0, RED);
		CHECK(texture->get_size() == Size2(1, 1));
		tree->process(0.0);
		texture->get_animated_image()->set_data(large->get_data());
		CHECK(texture->get_size() == Size2(LARGE_SIDE, LARGE_SIDE));
		pass_time(texture, 0.11);
		check_shows(texture, 1, GREEN);
		tree->process(0.0);
		texture.unref();
	}
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[SceneTree][AnimatedImageTexture] Mipmaps on and off while it plays") {
	const Ref<AnimatedImageTexture> texture = AnimatedImageTexture::create_from_animated_image(make_large(12));
	REQUIRE(texture.is_valid());
	const RID rid = texture->get_rid();
	CHECK_FALSE(texture->get_image()->has_mipmaps());
	pass_time(texture, 0.11);
	check_shows(texture, 1, GREEN);

	texture->set_mipmaps(true);
	CHECK(texture->has_mipmaps());
	CHECK(bool(texture->get("mipmaps"))); // The property uses the getter of Texture2D.
	CHECK(Ref<Texture2D>(texture)->has_mipmaps());
	CHECK(texture->get_mipmap_count() == 6); // 32, 16, 8, 4, 2 and 1 px.
	CHECK(texture->get_rid() == rid);
	check_shows(texture, 1, GREEN); // The same frame.
	CHECK(texture->get_image()->has_mipmaps());
	for (const uint32_t color : { BLUE, RED, GREEN }) {
		pass_time(texture, 0.11);
		const Ref<Image> picture = texture->get_image();
		REQUIRE(picture->has_mipmaps());
		CHECK(picture->get_size() == Vector2i(LARGE_SIDE, LARGE_SIDE));
		// The first and the smallest version have the color of this frame.
		CHECK(gif_get_pixel(picture->get_data(), 0) == color);
		CHECK(gif_get_pixel(picture->get_data(), int(picture->get_data_size() / 4) - 1) == color);
	}

	texture->set_mipmaps(false);
	CHECK_FALSE(texture->has_mipmaps());
	CHECK(texture->get_mipmap_count() == 0);
	check_shows(texture, 4, GREEN);
	CHECK(texture->get_image()->get_data_size() == LARGE_CANVAS_BYTES);
	pass_time(texture, 0.11);
	check_shows(texture, 5, BLUE);
	CHECK(texture->get_image()->get_data_size() == LARGE_CANVAS_BYTES);

	// Without an image there is nothing to change.
	Ref<AnimatedImageTexture> empty;
	empty.instantiate();
	empty->set_mipmaps(true);
	CHECK(empty->get_mipmap_count() == 0);
	CHECK(empty->get_rid().is_valid());
	CHECK(empty->get_image().is_null());
	empty->set_animated_image(make_still());
	CHECK(empty->get_image()->has_mipmaps());
}

#ifdef TOOLS_ENABLED
// The Inspector asks without an object for a value of type Variant, as the payload of a NamedEvent.
TEST_CASE("[SceneTree][AnimatedImageTexture] The Inspector plugins answer no without an object") {
	Ref<EditorInspectorPluginAnimatedImage> animated_image_plugin;
	animated_image_plugin.instantiate();
	Ref<EditorInspectorPluginTexture> texture_plugin;
	texture_plugin.instantiate();
	CHECK_FALSE(animated_image_plugin->can_handle(nullptr));
	CHECK_FALSE(texture_plugin->can_handle(nullptr));

	Ref<AnimatedImageTexture> texture;
	texture.instantiate();
	CHECK(animated_image_plugin->can_handle(texture.ptr()));
	CHECK_FALSE(texture_plugin->can_handle(texture.ptr()));
}
#endif // TOOLS_ENABLED

} // namespace TestAnimatedImageTexture
