/**************************************************************************/
/*  clip_writer_gif.h                                                     */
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

#include "core/templates/local_vector.h"
#include "servers/movie_writer/clip_writer.h"

// Writes a GIF (GIF89a) that repeats forever.
//
// - Each picture has its own colors, at most 256. Up to 256 colors are kept exactly, more are grouped. Alpha is ignored.
// - Only the smallest rectangle with all changes is stored. A picture without a change makes the one before longer.
// - Times are rounded to 0.01 s from the start of the clip, so the rounding never adds up.
// - A picture is written when the next one comes, because only then its length is known.
class ClipWriterGIF : public ClipWriter {
	static constexpr uint32_t MAX_COLORS = 256;
	static constexpr uint64_t USEC_PER_STEP = 10000; // 0.01 s, the unit of a GIF.
	static constexpr uint64_t MIN_STEPS = 2; // Browsers slow shorter pictures down.
	static constexpr uint64_t MAX_STEPS = UINT16_MAX;

	static constexpr uint32_t EXACT_SLOTS = 1024; // A power of two, at most a quarter is used.
	static constexpr uint32_t BIN_COUNT = 1 << 15; // 5 bits per channel.
	static constexpr uint32_t MAX_CODES = 4096;
	static constexpr uint32_t CODE_SLOTS = 8192; // A power of two, at most half is used.

	struct ColorBin {
		uint64_t sum[3] = {};
		uint32_t count = 0;
		uint8_t index = 0;
	};

	// Bins that share one color: a range of `used_bins`.
	struct ColorBox {
		uint32_t begin = 0;
		uint32_t end = 0;
		double mean[3] = {};
		double error = 0.0; // Along `axis`, the channel with the largest error.
		int axis = 0;
	};

	Vector<uint8_t> shown; // RGB8 pixels of the picture before.
	LocalVector<uint8_t> frame; // That picture as it goes into the file, still without its time.
	uint64_t frame_start = 0; // In steps.

	// Kept between the pictures, so they are allocated once.
	LocalVector<uint8_t> indices;
	LocalVector<ColorBin> bins;
	LocalVector<uint32_t> used_bins;

	static uint32_t _get_bin(const uint8_t *p_pixel) { return (p_pixel[0] >> 3) << 10 | (p_pixel[1] >> 3) << 5 | p_pixel[2] >> 3; }

	Rect2i _get_changed_rect(const uint8_t *p_pixels) const;
	uint32_t _pick_exact_colors(const uint8_t *p_pixels, const Rect2i &p_rect, uint8_t *r_palette);
	uint32_t _pick_grouped_colors(const uint8_t *p_pixels, const Rect2i &p_rect, uint8_t *r_palette);
	void _measure_box(ColorBox &r_box) const;
	void _encode_frame(const uint8_t *p_pixels, const Rect2i &p_rect);
	void _compress_indices(uint32_t p_color_bits);
	Error _store_frame(uint64_t p_end);

protected:
	virtual Error write_begin() override;
	virtual Error write_picture(const ClipPicture &p_picture) override;
	virtual Error write_end(uint64_t p_end_usec) override;

public:
	static ClipWriter *create_gif() { return memnew(ClipWriterGIF); }
};
