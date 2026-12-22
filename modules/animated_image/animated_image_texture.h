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

#include "core/variant/binder_common.h"
#include "scene/resources/texture.h"

// Plays an `AnimatedImage` on one texture. Only the shown frame is unpacked. The time comes from a clock of `TimeServer`
// and is looked up once per game frame, and only while the frames go on.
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
	bool ended = false;
	mutable bool used = false; // Somebody asked for the texture, so it can start.

	mutable Mutex mutex; // For the cursor and the texture: thumbnails ask for the picture on a thread.
	mutable AnimatedImage::Cursor cursor; // The canvas.
	mutable RID texture;

	Error _read_frame(int p_frame) const;
	Ref<Image> _get_picture(Error &r_error) const;
	RID _create_texture(Error &r_error) const;
	bool _show_frame(int p_frame);
	void _start_clock();
	void _update_processing();
	void _process_frame();
	void _image_changed();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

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

	void set_paused(bool p_paused);
	bool is_paused() const;

	void set_speed_scale(float p_speed_scale);
	float get_speed_scale() const;

	bool is_playing() const;
	void restart();

	virtual int get_width() const override;
	virtual int get_height() const override;
	virtual RID get_rid() const override;
	virtual bool has_alpha() const override;
	virtual Ref<Image> get_image() const override;

	~AnimatedImageTexture();
};

VARIANT_ENUM_CAST(AnimatedImageTexture::LoopMode);
