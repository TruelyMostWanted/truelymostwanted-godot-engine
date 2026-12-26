/**************************************************************************/
/*  animated_image_texture.h                                              */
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

#include "animated_image.h"

#include "core/object/worker_thread_pool.h"
#include "core/variant/binder_common.h"
#include "scene/resources/texture.h"

// Plays an `AnimatedImage` on one texture. Only the shown and the next frame are unpacked, a worker thread reads the
// next one ahead of time. The time comes from a clock of `TimeServer` and is looked up once per game frame, and only
// while the frames go on.
class AnimatedImageTexture : public Texture2D {
	GDCLASS(AnimatedImageTexture, Texture2D);

public:
	enum LoopMode {
		LOOP_FROM_FILE,
		LOOP_FOREVER,
		LOOP_ONCE,
		LOOP_MODE_MAX,
	};

private:
	Ref<AnimatedImage> animated_image;
	StringName clock = "game";
	StringName used_clock; // `clock`, or `game` if that one does not exist. Empty: look it up again.
	double clock_time = 0.0; // Time of the clock at the last look.
	double time_in_frame = 0.0; // In seconds.
	int32_t current_frame = 0;
	uint32_t plays_done = 0;
	float speed_scale = 1.0f;
	uint8_t loop_mode = LOOP_FROM_FILE;
	bool paused = false;
	bool mipmaps = false;
	bool ended = false;
	mutable bool used = false; // Somebody asked for the texture, so it can start.

	mutable Mutex mutex; // For the canvas and the texture: thumbnails ask for the picture on a thread.
	mutable Ref<Image> canvas; // The shown picture. It is never changed, only replaced: the render thread can still read it.
	mutable RID texture;

	// `next_cursor.canvas` is the picture of the next frame. While the task runs, only the task uses `next_cursor` and
	// `read_error`, and it does not take the lock. It only runs when there is a canvas.
	mutable AnimatedImage::Cursor next_cursor;
	mutable Error read_error = OK;
	WorkerThreadPool::TaskID read_task = WorkerThreadPool::INVALID_TASK_ID;

	Error _read_frame(int p_frame) const;
	Error _read_canvas(int p_frame) const;
	RID _create_texture(Error &r_error) const;
	void _read_ahead(int p_frame);
	void _wait_for_task();
	bool _is_frame_ready(int p_frame);
	bool _is_last_frame() const;
	bool _show_frame(int p_frame);
	void _start_clock();
	void _update_processing();
	void _process_frame();
	void _image_changed();

protected:
	static void _bind_methods();

public:
	static Ref<AnimatedImageTexture> create_from_animated_image(const Ref<AnimatedImage> &p_animated_image);

	void set_animated_image(const Ref<AnimatedImage> &p_animated_image);
	Ref<AnimatedImage> get_animated_image() const;

	void set_clock(const StringName &p_clock);
	StringName get_clock() const;

	void set_current_frame(int p_frame);
	int get_current_frame() const;

	void set_loop_mode(LoopMode p_loop_mode);
	LoopMode get_loop_mode() const;

	void set_mipmaps(bool p_mipmaps);
	virtual bool has_mipmaps() const override;

	void set_paused(bool p_paused);
	bool is_paused() const;

	void set_speed_scale(float p_speed_scale);
	float get_speed_scale() const;

	bool is_playing() const;
	void restart();

	// Only for C++, for example for tests: waits until the worker thread has read the next frame.
	void wait_for_next_frame();

	virtual int get_width() const override;
	virtual int get_height() const override;
	virtual RID get_rid() const override;
	virtual Image::Format get_format() const override;
	virtual int get_mipmap_count() const override;
	virtual bool has_alpha() const override;
	virtual bool is_pixel_opaque(int p_x, int p_y) const override;
	virtual Ref<Image> get_image() const override;

	~AnimatedImageTexture();
};

VARIANT_ENUM_CAST(AnimatedImageTexture::LoopMode);
