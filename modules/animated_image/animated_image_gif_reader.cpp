/**************************************************************************/
/*  animated_image_gif_reader.cpp                                         */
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

#include "animated_image_gif_reader.h"

#include <cstring>

static constexpr int64_t GIF_HEADER_SIZE = 13;
static constexpr int64_t GIF_IMAGE_BLOCK_SIZE = 10; // With the separator.
static constexpr uint8_t GIF_BLOCK_EXTENSION = 0x21;
static constexpr uint8_t GIF_BLOCK_IMAGE = 0x2C;
static constexpr uint8_t GIF_BLOCK_TRAILER = 0x3B;
static constexpr uint8_t GIF_EXTENSION_GRAPHIC_CONTROL = 0xF9;
static constexpr uint8_t GIF_EXTENSION_APPLICATION = 0xFF;
static constexpr int GIF_MAX_CODE_BITS = 12;
static constexpr int GIF_MAX_CODES = 1 << GIF_MAX_CODE_BITS;

static int _gif_read_u16(const uint8_t *p_bytes) {
	return p_bytes[0] | (p_bytes[1] << 8);
}

// Bytes of the color table that the flags of the header or of an image block announce.
static int64_t _gif_get_palette_size(uint8_t p_flags) {
	return (p_flags & 0x80) ? int64_t(3) << ((p_flags & 0x07) + 1) : 0;
}

// Moves behind a chain of sub-blocks and its empty end block. False: the data ends before.
static bool _gif_skip_sub_blocks(const uint8_t *p_data, int64_t p_end, int64_t &r_position) {
	while (r_position < p_end) {
		const int64_t block_size = p_data[r_position++];
		if (block_size == 0) {
			return true;
		}
		r_position += block_size;
	}
	return false;
}

struct AnimatedImageGIFBlock {
	Rect2i rect;
	int64_t palette_position = 0;
	int64_t palette_size = 0;
	int64_t codes_position = 0; // The first sub-block.
	int min_code_bits = 0;
	bool interlaced = false;
};

// Reads the image block at `p_position`, which points to its separator.
static bool _gif_read_image_block(const uint8_t *p_data, int64_t p_end, int64_t p_position, AnimatedImageGIFBlock &r_block) {
	if (p_end - p_position < GIF_IMAGE_BLOCK_SIZE) {
		return false;
	}
	const uint8_t *bytes = p_data + p_position + 1;
	r_block.rect = Rect2i(_gif_read_u16(bytes), _gif_read_u16(bytes + 2), _gif_read_u16(bytes + 4), _gif_read_u16(bytes + 6));
	r_block.interlaced = (bytes[8] & 0x40) != 0;
	r_block.palette_position = p_position + GIF_IMAGE_BLOCK_SIZE;
	r_block.palette_size = _gif_get_palette_size(bytes[8]);

	const int64_t code_bits_position = r_block.palette_position + r_block.palette_size;
	if (code_bits_position >= p_end) {
		return false;
	}
	r_block.min_code_bits = p_data[code_bits_position];
	r_block.codes_position = code_bits_position + 1;
	return r_block.min_code_bits >= 1 && r_block.min_code_bits <= 8;
}

// Writes the pixels of a frame one after the other, in the order of the file.
struct AnimatedImageGIFPixelWriter {
	uint8_t *rgba = nullptr;
	const uint8_t *palette = nullptr;
	int color_count = 0;
	int transparent_index = -1;
	int width = 0;
	int height = 0;
	bool interlaced = false;

	int x = 0;
	int y = 0;
	int pass = 0;
	int64_t pixels_left = 0;

	void write(uint8_t p_index) {
		if (p_index < color_count && p_index != transparent_index) {
			uint8_t *pixel = rgba + (int64_t(y) * width + x) * 4;
			const uint8_t *color = palette + p_index * 3;
			pixel[0] = color[0];
			pixel[1] = color[1];
			pixel[2] = color[2];
			pixel[3] = 255;
		}
		pixels_left--;
		x++;
		if (x == width) {
			x = 0;
			next_row();
		}
	}

	void next_row() {
		if (!interlaced) {
			y++;
			return;
		}
		// Every 8th row, the rows in the middle of them, then every 4th and every 2nd.
		static constexpr int PASS_START[4] = { 0, 4, 2, 1 };
		static constexpr int PASS_STEP[4] = { 8, 8, 4, 2 };
		y += PASS_STEP[pass];
		while (y >= height && pass < 3) {
			pass++;
			y = PASS_START[pass];
		}
	}
};

// Unpacks the LZW codes until the picture is full, the codes end or a code is wrong.
static void _gif_unpack_codes(const uint8_t *p_data, int64_t p_end, const AnimatedImageGIFBlock &p_block, AnimatedImageGIFPixelWriter &r_writer) {
	// Code `n` stands for the pixels of code `prefix[n]` and the pixel `suffix[n]`.
	uint16_t prefix[GIF_MAX_CODES];
	uint8_t suffix[GIF_MAX_CODES];
	uint8_t stack[GIF_MAX_CODES + 1];

	const int clear_code = 1 << p_block.min_code_bits;
	const int end_code = clear_code + 1;
	int next_code = clear_code + 2;
	int code_bits = p_block.min_code_bits + 1;
	int previous_code = -1;
	uint8_t first_pixel = 0;

	uint32_t bits = 0;
	int bit_count = 0;
	int64_t position = p_block.codes_position;

	while (position < p_end) {
		const int64_t block_size = p_data[position++];
		if (block_size == 0) {
			return;
		}
		const int64_t block_end = MIN(position + block_size, p_end);
		while (position < block_end) {
			bits |= uint32_t(p_data[position++]) << bit_count;
			bit_count += 8;

			while (bit_count >= code_bits) {
				const int code = int(bits & ((1u << code_bits) - 1));
				bits >>= code_bits;
				bit_count -= code_bits;

				if (code == clear_code) {
					next_code = clear_code + 2;
					code_bits = p_block.min_code_bits + 1;
					previous_code = -1;
					continue;
				}
				if (code == end_code) {
					return;
				}
				if (previous_code < 0 ? code > end_code : code > next_code) {
					return;
				}

				int stack_size = 0;
				int walk = code;
				if (code == next_code) {
					// The code that is being defined right now: the previous pixels and their first one again.
					stack[stack_size++] = first_pixel;
					walk = previous_code;
				}
				while (walk > end_code) {
					stack[stack_size++] = suffix[walk];
					walk = prefix[walk];
				}
				first_pixel = uint8_t(walk);
				stack[stack_size++] = first_pixel;

				if (previous_code >= 0 && next_code < GIF_MAX_CODES) {
					prefix[next_code] = uint16_t(previous_code);
					suffix[next_code] = first_pixel;
					next_code++;
				}
				// The next code can be as large as `next_code`. With 2 colors that needs a third bit right after the first code.
				if (next_code >= (1 << code_bits) && code_bits < GIF_MAX_CODE_BITS) {
					code_bits++;
				}
				previous_code = code;

				while (stack_size > 0) {
					r_writer.write(stack[--stack_size]);
					if (r_writer.pixels_left == 0) {
						return;
					}
				}
			}
		}
	}
}

bool AnimatedImageGIFReader::is_gif(const uint8_t *p_data, int64_t p_size) {
	return p_data != nullptr && p_size >= 6 && (memcmp(p_data, "GIF87a", 6) == 0 || memcmp(p_data, "GIF89a", 6) == 0);
}

Error AnimatedImageGIFReader::read_frames(const PackedByteArray &p_data, LocalVector<AnimatedImageFrame> &r_frames, Vector2i &r_size, uint32_t &r_loop_count) {
	r_frames.clear();
	r_size = Vector2i();
	r_loop_count = 1;

	const uint8_t *data = p_data.ptr();
	const int64_t size = p_data.size();
	if (!is_gif(data, size) || size < GIF_HEADER_SIZE) {
		return ERR_FILE_CORRUPT;
	}
	if (size > int64_t(UINT32_MAX)) {
		return ERR_OUT_OF_MEMORY; // The position of a frame has 32 bits.
	}

	const Vector2i picture_size(_gif_read_u16(data + 6), _gif_read_u16(data + 8));
	if (picture_size.x == 0 || picture_size.y == 0) {
		return ERR_FILE_CORRUPT;
	}
	r_size = picture_size;
	if (picture_size.x > AnimatedImageFrame::MAX_SIDE || picture_size.y > AnimatedImageFrame::MAX_SIDE) {
		return ERR_OUT_OF_MEMORY;
	}

	// The graphic control block in front of an image block belongs to its frame.
	int64_t control_position = -1;
	int delay = 0; // In 10 ms.
	uint8_t disposal = AnimatedImageFrame::DISPOSAL_KEEP;

	bool complete = false;
	int64_t position = GIF_HEADER_SIZE + _gif_get_palette_size(data[10]);
	while (position < size) {
		const uint8_t block = data[position];
		if (block == GIF_BLOCK_TRAILER) {
			complete = true;
			break;
		}

		if (block == GIF_BLOCK_EXTENSION) {
			const int64_t extension_position = position;
			if (size - position < 3) {
				break;
			}
			const uint8_t label = data[position + 1];
			position += 2;
			const int64_t block_position = position;
			if (!_gif_skip_sub_blocks(data, size, position)) {
				break;
			}

			const int block_size = data[block_position];
			const uint8_t *bytes = data + block_position + 1;
			if (label == GIF_EXTENSION_GRAPHIC_CONTROL && block_size >= 4) {
				control_position = extension_position;
				delay = _gif_read_u16(bytes + 1);
				switch ((bytes[0] >> 2) & 0x07) {
					case 2: {
						disposal = AnimatedImageFrame::DISPOSAL_CLEAR;
					} break;
					case 3:
					case 4: { // Some programs write 4, browsers take it as 3.
						disposal = AnimatedImageFrame::DISPOSAL_RESTORE;
					} break;
					default: {
						disposal = AnimatedImageFrame::DISPOSAL_KEEP;
					} break;
				}
			} else if (label == GIF_EXTENSION_APPLICATION && block_size == 11 && (memcmp(bytes, "NETSCAPE2.0", 11) == 0 || memcmp(bytes, "ANIMEXTS1.0", 11) == 0)) {
				const uint8_t *loop_block = bytes + 11;
				if (loop_block[0] >= 3 && loop_block[1] == 1) {
					// The file stores the repeats after the first play.
					const int repeats = _gif_read_u16(loop_block + 2);
					r_loop_count = repeats == 0 ? 0 : uint32_t(repeats) + 1;
				}
			}
			continue;
		}

		if (block != GIF_BLOCK_IMAGE) {
			break;
		}

		AnimatedImageGIFBlock image;
		if (!_gif_read_image_block(data, size, position, image)) {
			break;
		}
		if (image.rect.size.x > AnimatedImageFrame::MAX_SIDE || image.rect.size.y > AnimatedImageFrame::MAX_SIDE) {
			if (r_frames.is_empty()) {
				r_size = image.rect.size;
				return ERR_OUT_OF_MEMORY;
			}
			break;
		}
		const int64_t frame_position = control_position >= 0 ? control_position : position;
		position = image.codes_position;
		if (!_gif_skip_sub_blocks(data, size, position)) {
			break;
		}

		AnimatedImageFrame frame;
		frame.position = uint32_t(frame_position);
		frame.byte_size = uint32_t(position - frame_position);
		frame.rect = image.rect;
		frame.duration = delay <= 1 ? 0.1f : float(delay) * 0.01f; // As in browsers.
		frame.disposal = disposal;
		frame.blend = AnimatedImageFrame::BLEND_OVER;
		r_frames.push_back(frame);

		control_position = -1;
		delay = 0;
		disposal = AnimatedImageFrame::DISPOSAL_KEEP;
	}

	if (r_frames.is_empty()) {
		return ERR_FILE_CORRUPT;
	}
	return complete ? OK : ERR_FILE_EOF;
}

Error AnimatedImageGIFReader::read_frame_pixels(const PackedByteArray &p_data, const AnimatedImageFrame &p_frame, Vector<uint8_t> &r_rgba) {
	r_rgba.clear();

	const uint8_t *data = p_data.ptr();
	const int64_t end = int64_t(p_frame.position) + p_frame.byte_size;
	if (!is_gif(data, p_data.size()) || p_frame.position < GIF_HEADER_SIZE || end > p_data.size()) {
		return ERR_FILE_CORRUPT;
	}

	// Go through the blocks in front of the image block.
	int transparent_index = -1;
	int64_t position = p_frame.position;
	while (position < end && data[position] == GIF_BLOCK_EXTENSION) {
		if (end - position < 3) {
			return ERR_FILE_CORRUPT;
		}
		const uint8_t label = data[position + 1];
		position += 2;
		const int64_t block_position = position;
		if (!_gif_skip_sub_blocks(data, end, position)) {
			return ERR_FILE_CORRUPT;
		}
		if (label == GIF_EXTENSION_GRAPHIC_CONTROL && data[block_position] >= 4) {
			transparent_index = (data[block_position + 1] & 0x01) ? data[block_position + 4] : -1;
		}
	}

	AnimatedImageGIFBlock image;
	if (position >= end || data[position] != GIF_BLOCK_IMAGE || !_gif_read_image_block(data, end, position, image) || image.rect != p_frame.rect) {
		return ERR_FILE_CORRUPT;
	}
	const Vector2i size = image.rect.size;
	if (size.x > AnimatedImageFrame::MAX_SIDE || size.y > AnimatedImageFrame::MAX_SIDE) {
		return ERR_OUT_OF_MEMORY;
	}
	if (size.x == 0 || size.y == 0) {
		return OK;
	}

	// Without its own colors a frame uses those of the file.
	if (image.palette_size == 0) {
		image.palette_position = GIF_HEADER_SIZE;
		image.palette_size = _gif_get_palette_size(data[10]);
		if (image.palette_position + image.palette_size > p_data.size()) {
			return ERR_FILE_CORRUPT;
		}
	}

	const int64_t pixel_count = int64_t(size.x) * size.y;
	if (r_rgba.resize_initialized(pixel_count * 4) != OK) {
		return ERR_OUT_OF_MEMORY;
	}

	AnimatedImageGIFPixelWriter writer;
	writer.rgba = r_rgba.ptrw();
	writer.palette = data + image.palette_position;
	writer.color_count = int(image.palette_size / 3);
	writer.transparent_index = transparent_index;
	writer.width = size.x;
	writer.height = size.y;
	writer.interlaced = image.interlaced;
	writer.pixels_left = pixel_count;
	_gif_unpack_codes(data, end, image, writer);
	return OK;
}
