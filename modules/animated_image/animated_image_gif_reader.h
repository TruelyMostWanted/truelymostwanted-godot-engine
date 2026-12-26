/**************************************************************************/
/*  animated_image_gif_reader.h                                           */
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

#include "core/error/error_list.h"
#include "core/math/vector2i.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// Finds the frames of a GIF and unpacks the pixels of one frame. It prints nothing, the caller does.
class AnimatedImageGIFReader {
public:
	static bool is_gif(const uint8_t *p_data, int64_t p_size);

	// Reads size, number of plays (0 is forever) and frames, without unpacking pixels.
	// ERR_FILE_EOF: the file is broken after the frames in `r_frames`. ERR_FILE_CORRUPT: no good frame.
	// ERR_OUT_OF_MEMORY: a side is larger than AnimatedImageFrame::MAX_SIDE, `r_size` holds the refused size.
	static Error read_frames(const PackedByteArray &p_data, LocalVector<AnimatedImageFrame> &r_frames, Vector2i &r_size, uint32_t &r_loop_count);

	// Unpacks one frame of read_frames() into RGBA8, with the size of its rect. Missing pixels are transparent.
	static Error read_frame_pixels(const PackedByteArray &p_data, const AnimatedImageFrame &p_frame, Vector<uint8_t> &r_rgba);
};
