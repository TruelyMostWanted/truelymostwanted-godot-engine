/**************************************************************************/
/*  animated_image.h                                                      */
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

#include "core/io/image.h"
#include "core/io/resource.h"
#include "core/math/rect2i.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "core/typedefs.h"

class SpriteFrames;

// One frame of a GIF or an animated PNG. The pixels stay packed in the file.
struct AnimatedImageFrame {
	// The largest side of a picture, in pixels. Larger textures do not work on every device.
	static constexpr int32_t MAX_SIDE = 4096;

	// What happens to the part of the frame before the next one is drawn.
	enum Disposal : uint8_t {
		DISPOSAL_KEEP,
		DISPOSAL_CLEAR,
		DISPOSAL_RESTORE,
	};

	enum Blend : uint8_t {
		BLEND_REPLACE,
		BLEND_OVER,
	};

	uint32_t position = 0; // First byte in the file.
	uint32_t byte_size = 0;
	Rect2i rect; // The part of the picture it changes, in pixels. It can reach outside the picture.
	float duration = 0.0f; // In seconds.
	uint8_t disposal = DISPOSAL_KEEP;
	uint8_t blend = BLEND_REPLACE;
};

static_assert(sizeof(AnimatedImageFrame) == 32);

// A GIF or an animated PNG with all its frames. The file stays packed, a frame is read when it is needed.
class AnimatedImage : public Resource {
	GDCLASS(AnimatedImage, Resource);

public:
	// How far one player is. Every player has its own, so that several can share one file.
	struct Cursor {
		int32_t frame = -1; // The frame in `canvas`, -1 before the first one.
		Ref<Image> canvas;
		Ref<Image> restore_canvas; // The picture before a frame that is taken away again.
	};

	enum Format : uint8_t {
		FORMAT_NONE,
		FORMAT_GIF,
		FORMAT_PNG,
	};

private:
	PackedByteArray data;
	LocalVector<AnimatedImageFrame> frames;
	Vector2i size;
	uint32_t loop_count = 0;
	Format format = FORMAT_NONE;

	mutable Mutex mutex; // For `data` and `frames`: a thread can read a frame while the data is set.
	mutable Cursor image_cursor; // For get_frame_image().

	static constexpr int64_t MAX_SPRITE_FRAMES_BYTES = int64_t(512) * 1024 * 1024; // All frames unpacked.

	Error _read_data(const PackedByteArray &p_data, const String &p_name);

protected:
	static void _bind_methods();

public:
	static Ref<AnimatedImage> load_from_buffer(const PackedByteArray &p_buffer);
	static Ref<AnimatedImage> load_from_file(const String &p_path);

	void set_data(const PackedByteArray &p_data);
	PackedByteArray get_data() const;

	Vector2i get_size() const;
	int get_frame_count() const;
	float get_frame_duration(int p_frame) const;
	float get_length() const;
	int get_loop_count() const;
	Ref<Image> get_frame_image(int p_frame) const;
	Ref<SpriteFrames> create_sprite_frames() const;

	Format get_format() const { return format; } // Only for C++, for the Inspector.

	// Draws the next frame into the canvas of the cursor. After the last frame it starts again. It prints nothing.
	// If it fails, the cursor stays as it is.
	Error read_next_frame(Cursor &r_cursor) const;

	// Draws the RGBA8 pixels of one frame into an RGBA8 canvas. What reaches outside is cut.
	static void draw_frame(const AnimatedImageFrame &p_frame, const Vector<uint8_t> &p_rgba, const Ref<Image> &p_canvas);
};
