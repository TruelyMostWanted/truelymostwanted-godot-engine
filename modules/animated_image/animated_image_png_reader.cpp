/**************************************************************************/
/*  animated_image_png_reader.cpp                                         */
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

#include "animated_image_png_reader.h"

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "drivers/png/png_driver_common.h"

#include <zlib.h>

#include <cstring>

static constexpr uint32_t _png_type(char p_a, char p_b, char p_c, char p_d) {
	return (uint32_t(uint8_t(p_a)) << 24) | (uint32_t(uint8_t(p_b)) << 16) | (uint32_t(uint8_t(p_c)) << 8) | uint32_t(uint8_t(p_d));
}

static constexpr uint8_t PNG_FILE_SIGNATURE[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
static constexpr int64_t PNG_FILE_SIGNATURE_SIZE = 8;
static constexpr int64_t PNG_CHUNK_START_SIZE = 8; // Length and type.
static constexpr int64_t PNG_CHUNK_EXTRA_SIZE = 12; // Length, type and checksum.
static constexpr uint32_t PNG_HEADER_LENGTH = 13;
static constexpr uint32_t PNG_ANIMATION_CONTROL_LENGTH = 8;
static constexpr uint32_t PNG_FRAME_CONTROL_LENGTH = 26;
static constexpr uint32_t PNG_SEQUENCE_LENGTH = 4;
static constexpr uint32_t PNG_CHUNK_HEADER = _png_type('I', 'H', 'D', 'R');
static constexpr uint32_t PNG_CHUNK_PALETTE = _png_type('P', 'L', 'T', 'E');
static constexpr uint32_t PNG_CHUNK_TRANSPARENCY = _png_type('t', 'R', 'N', 'S');
static constexpr uint32_t PNG_CHUNK_GAMMA = _png_type('g', 'A', 'M', 'A');
static constexpr uint32_t PNG_CHUNK_SRGB = _png_type('s', 'R', 'G', 'B');
static constexpr uint32_t PNG_CHUNK_DATA = _png_type('I', 'D', 'A', 'T');
static constexpr uint32_t PNG_CHUNK_END = _png_type('I', 'E', 'N', 'D');
static constexpr uint32_t PNG_CHUNK_ANIMATION_CONTROL = _png_type('a', 'c', 'T', 'L');
static constexpr uint32_t PNG_CHUNK_FRAME_CONTROL = _png_type('f', 'c', 'T', 'L');
static constexpr uint32_t PNG_CHUNK_FRAME_DATA = _png_type('f', 'd', 'A', 'T');

static uint32_t _png_read_u32(const uint8_t *p_bytes) {
	return (uint32_t(p_bytes[0]) << 24) | (uint32_t(p_bytes[1]) << 16) | (uint32_t(p_bytes[2]) << 8) | p_bytes[3];
}

static void _png_write_u32(uint8_t *p_bytes, uint32_t p_value) {
	p_bytes[0] = uint8_t(p_value >> 24);
	p_bytes[1] = uint8_t(p_value >> 16);
	p_bytes[2] = uint8_t(p_value >> 8);
	p_bytes[3] = uint8_t(p_value);
}

struct AnimatedImagePNGChunk {
	uint32_t type = 0;
	uint32_t length = 0;
	const uint8_t *bytes = nullptr; // Behind length and type.
	int64_t end = 0; // The first byte behind the chunk. It can lie behind the end of the file.

	// The checksum covers the type too. Only for a chunk that lies in the file.
	bool is_good() const {
		return uint32_t(crc32(0, bytes - 4, length + 4)) == _png_read_u32(bytes + length);
	}
};

// Reads length and type of the chunk at `p_position`. False: the data ends before.
static bool _png_read_chunk_start(const uint8_t *p_data, int64_t p_end, int64_t p_position, AnimatedImagePNGChunk &r_chunk) {
	if (p_end - p_position < PNG_CHUNK_START_SIZE) {
		return false;
	}
	r_chunk.length = _png_read_u32(p_data + p_position);
	r_chunk.type = _png_read_u32(p_data + p_position + 4);
	r_chunk.bytes = p_data + p_position + PNG_CHUNK_START_SIZE;
	r_chunk.end = p_position + PNG_CHUNK_EXTRA_SIZE + r_chunk.length;
	return true;
}

static void _png_append_chunk(Vector<uint8_t> &r_png, uint32_t p_type, const uint8_t *p_bytes, uint32_t p_length) {
	const int64_t position = r_png.size();
	r_png.resize(position + PNG_CHUNK_EXTRA_SIZE + p_length);
	uint8_t *chunk = r_png.ptrw() + position;
	_png_write_u32(chunk, p_length);
	_png_write_u32(chunk + 4, p_type);
	if (p_length > 0) {
		memcpy(chunk + PNG_CHUNK_START_SIZE, p_bytes, p_length);
	}
	_png_write_u32(chunk + PNG_CHUNK_START_SIZE + p_length, uint32_t(crc32(0, chunk + 4, p_length + 4)));
}

// Checks the kind of pixels in the header chunk: bits, colors, compression, filter and interlacing.
static bool _png_is_pixel_format_valid(const uint8_t *p_header) {
	const int bit_depth = p_header[8];
	const bool is_small = bit_depth == 1 || bit_depth == 2 || bit_depth == 4;
	bool valid = false;
	switch (p_header[9]) {
		case 0: { // Gray.
			valid = is_small || bit_depth == 8 || bit_depth == 16;
		} break;
		case 3: { // Palette.
			valid = is_small || bit_depth == 8;
		} break;
		case 2: // RGB.
		case 4: // Gray with alpha.
		case 6: { // RGBA.
			valid = bit_depth == 8 || bit_depth == 16;
		} break;
		default: {
		} break;
	}
	return valid && p_header[10] == 0 && p_header[11] == 0 && p_header[12] <= 1;
}

// Reads the bytes of a frame control chunk. False: a value is not allowed.
static bool _png_read_frame_control(const uint8_t *p_bytes, const Vector2i &p_picture_size, AnimatedImageFrame &r_frame) {
	const uint32_t width = _png_read_u32(p_bytes + 4);
	const uint32_t height = _png_read_u32(p_bytes + 8);
	const uint32_t x = _png_read_u32(p_bytes + 12);
	const uint32_t y = _png_read_u32(p_bytes + 16);
	if (width == 0 || height == 0 || uint64_t(x) + width > uint64_t(p_picture_size.x) || uint64_t(y) + height > uint64_t(p_picture_size.y)) {
		return false;
	}
	r_frame.rect = Rect2i(int32_t(x), int32_t(y), int32_t(width), int32_t(height));

	const uint32_t numerator = (uint32_t(p_bytes[20]) << 8) | p_bytes[21];
	uint32_t denominator = (uint32_t(p_bytes[22]) << 8) | p_bytes[23];
	if (denominator == 0) {
		denominator = 100;
	}
	r_frame.duration = numerator * 100 <= denominator ? 0.1f : float(numerator) / float(denominator); // As in browsers.

	switch (p_bytes[24]) {
		case 0: {
			r_frame.disposal = AnimatedImageFrame::DISPOSAL_KEEP;
		} break;
		case 1: {
			r_frame.disposal = AnimatedImageFrame::DISPOSAL_CLEAR;
		} break;
		case 2: {
			r_frame.disposal = AnimatedImageFrame::DISPOSAL_RESTORE;
		} break;
		default: {
			return false;
		}
	}
	r_frame.blend = p_bytes[25] == 0 ? AnimatedImageFrame::BLEND_REPLACE : AnimatedImageFrame::BLEND_OVER;
	return p_bytes[25] <= 1;
}

bool AnimatedImagePNGReader::is_png(const uint8_t *p_data, int64_t p_size) {
	return p_data != nullptr && p_size >= PNG_FILE_SIGNATURE_SIZE && memcmp(p_data, PNG_FILE_SIGNATURE, PNG_FILE_SIGNATURE_SIZE) == 0;
}

bool AnimatedImagePNGReader::has_animation(const String &p_path) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	uint8_t signature[PNG_FILE_SIGNATURE_SIZE] = {};
	const int64_t signature_size = int64_t(file->get_buffer(signature, PNG_FILE_SIGNATURE_SIZE));
	if (!is_png(signature, signature_size)) {
		return false;
	}

	file->set_big_endian(true);
	const int64_t file_size = int64_t(file->get_length());
	int64_t position = PNG_FILE_SIGNATURE_SIZE;
	while (position + PNG_CHUNK_EXTRA_SIZE <= file_size) {
		file->seek(uint64_t(position));
		const uint32_t length = file->get_32();
		const uint32_t type = file->get_32();
		position += PNG_CHUNK_EXTRA_SIZE + length;
		if (type == PNG_CHUNK_DATA || position > file_size) {
			return false;
		}
		if (type == PNG_CHUNK_ANIMATION_CONTROL) {
			return length == PNG_ANIMATION_CONTROL_LENGTH && file->get_32() > 1;
		}
	}
	return false;
}

Error AnimatedImagePNGReader::read_frames(const PackedByteArray &p_data, LocalVector<AnimatedImageFrame> &r_frames, Vector2i &r_size, uint32_t &r_loop_count) {
	r_frames.clear();
	r_size = Vector2i();
	r_loop_count = 1;

	const uint8_t *data = p_data.ptr();
	const int64_t size = p_data.size();
	AnimatedImagePNGChunk chunk;
	if (!is_png(data, size) || !_png_read_chunk_start(data, size, PNG_FILE_SIGNATURE_SIZE, chunk)) {
		return ERR_FILE_CORRUPT;
	}
	if (size > int64_t(UINT32_MAX)) {
		return ERR_OUT_OF_MEMORY; // The position of a frame has 32 bits.
	}
	if (chunk.type != PNG_CHUNK_HEADER || chunk.length != PNG_HEADER_LENGTH || chunk.end > size || !chunk.is_good() || !_png_is_pixel_format_valid(chunk.bytes)) {
		return ERR_FILE_CORRUPT;
	}

	const uint32_t width = _png_read_u32(chunk.bytes);
	const uint32_t height = _png_read_u32(chunk.bytes + 4);
	if (width == 0 || height == 0 || width > uint32_t(INT32_MAX) || height > uint32_t(INT32_MAX)) {
		return ERR_FILE_CORRUPT;
	}
	r_size = Vector2i(int32_t(width), int32_t(height));
	if (r_size.x > AnimatedImageFrame::MAX_SIDE || r_size.y > AnimatedImageFrame::MAX_SIDE) {
		return ERR_OUT_OF_MEMORY;
	}
	const Rect2i picture_rect(Point2i(), r_size);
	bool needs_palette = chunk.bytes[9] == 3;

	bool has_control = false;
	bool animated = false;
	uint32_t frame_count = 1; // As the file announces it.
	uint32_t next_sequence = 0;
	bool data_found = false; // The picture that every PNG has. It can be left out of the animation.

	AnimatedImageFrame frame;
	bool frame_open = false;
	uint32_t frame_data_type = 0; // 0 as long as the open frame has no pixels.
	uint32_t previous_type = PNG_CHUNK_HEADER;

	int64_t position = chunk.end;
	while (_png_read_chunk_start(data, size, position, chunk)) {
		// Only the next chunk shows that the pixels of a frame are complete.
		if (frame_open && frame_data_type != 0 && chunk.type != frame_data_type) {
			r_frames.push_back(frame);
			frame_open = false;
			if (r_frames.size() == frame_count) {
				return OK;
			}
		}
		if (chunk.type == PNG_CHUNK_END || chunk.end > size) {
			break;
		}

		if (chunk.type == PNG_CHUNK_PALETTE) {
			if (!chunk.is_good()) {
				break;
			}
			needs_palette = false;
		} else if (chunk.type == PNG_CHUNK_ANIMATION_CONTROL && !has_control && !data_found) {
			if (chunk.length != PNG_ANIMATION_CONTROL_LENGTH || !chunk.is_good()) {
				break;
			}
			has_control = true;
			if (_png_read_u32(chunk.bytes) > 1) {
				animated = true;
				frame_count = _png_read_u32(chunk.bytes);
				r_loop_count = MIN(_png_read_u32(chunk.bytes + 4), uint32_t(INT32_MAX));
			}
		} else if (chunk.type == PNG_CHUNK_FRAME_CONTROL && animated) {
			if (frame_open || chunk.length != PNG_FRAME_CONTROL_LENGTH || !chunk.is_good() || _png_read_u32(chunk.bytes) != next_sequence) {
				break;
			}
			next_sequence++;
			frame = AnimatedImageFrame();
			if (!_png_read_frame_control(chunk.bytes, r_size, frame)) {
				break;
			}
			frame.position = uint32_t(position);
			frame_open = true;
			frame_data_type = 0;
		} else if (chunk.type == PNG_CHUNK_DATA) {
			if (needs_palette || (data_found && previous_type != PNG_CHUNK_DATA) || !chunk.is_good()) {
				break;
			}
			if (!data_found && !animated) {
				frame.position = uint32_t(position);
				frame.rect = picture_rect;
				frame.duration = 0.1f; // As a GIF without a time.
				frame_open = true;
			}
			data_found = true;
			if (frame_open) {
				if (frame.rect != picture_rect) {
					break;
				}
				frame_data_type = PNG_CHUNK_DATA;
				frame.byte_size = uint32_t(chunk.end - frame.position);
			}
		} else if (chunk.type == PNG_CHUNK_FRAME_DATA && animated) {
			if (!frame_open || !data_found || chunk.length < PNG_SEQUENCE_LENGTH || !chunk.is_good() || _png_read_u32(chunk.bytes) != next_sequence) {
				break;
			}
			next_sequence++;
			frame_data_type = PNG_CHUNK_FRAME_DATA;
			frame.byte_size = uint32_t(chunk.end - frame.position);
		}
		previous_type = chunk.type;
		position = chunk.end;
	}

	return r_frames.is_empty() ? ERR_FILE_CORRUPT : ERR_FILE_EOF;
}

Error AnimatedImagePNGReader::read_frame_pixels(const PackedByteArray &p_data, const AnimatedImageFrame &p_frame, Vector<uint8_t> &r_rgba) {
	r_rgba.clear();

	const uint8_t *data = p_data.ptr();
	const int64_t end = int64_t(p_frame.position) + p_frame.byte_size;
	AnimatedImagePNGChunk chunk;
	if (!is_png(data, p_data.size()) || end > p_data.size() || !_png_read_chunk_start(data, p_data.size(), PNG_FILE_SIGNATURE_SIZE, chunk)) {
		return ERR_FILE_CORRUPT;
	}
	if (chunk.type != PNG_CHUNK_HEADER || chunk.length != PNG_HEADER_LENGTH || p_frame.position < chunk.end) {
		return ERR_FILE_CORRUPT;
	}
	const Vector2i size = p_frame.rect.size;
	if (size.x > AnimatedImageFrame::MAX_SIDE || size.y > AnimatedImageFrame::MAX_SIDE) {
		return ERR_OUT_OF_MEMORY;
	}

	// A PNG that holds only this frame: the header with its size, the colors of the file and its pixels.
	uint8_t header[PNG_HEADER_LENGTH];
	memcpy(header, chunk.bytes, PNG_HEADER_LENGTH);
	const Vector2i picture_size(int32_t(_png_read_u32(header)), int32_t(_png_read_u32(header + 4)));
	Rect2i stored_rect(Point2i(), picture_size);
	_png_write_u32(header, uint32_t(size.x));
	_png_write_u32(header + 4, uint32_t(size.y));

	Vector<uint8_t> png;
	png.resize(PNG_FILE_SIGNATURE_SIZE);
	memcpy(png.ptrw(), PNG_FILE_SIGNATURE, PNG_FILE_SIGNATURE_SIZE);
	_png_append_chunk(png, PNG_CHUNK_HEADER, header, PNG_HEADER_LENGTH);

	int64_t position = chunk.end;
	while (_png_read_chunk_start(data, p_data.size(), position, chunk) && chunk.type != PNG_CHUNK_DATA && chunk.end <= p_data.size()) {
		if ((chunk.type == PNG_CHUNK_PALETTE || chunk.type == PNG_CHUNK_TRANSPARENCY || chunk.type == PNG_CHUNK_GAMMA || chunk.type == PNG_CHUNK_SRGB) && chunk.is_good()) {
			_png_append_chunk(png, chunk.type, chunk.bytes, chunk.length);
		}
		position = chunk.end;
	}

	bool has_pixels = false;
	position = p_frame.position;
	while (position < end) {
		if (!_png_read_chunk_start(data, end, position, chunk) || chunk.end > end) {
			return ERR_FILE_CORRUPT;
		}
		if (chunk.type == PNG_CHUNK_FRAME_CONTROL && chunk.length == PNG_FRAME_CONTROL_LENGTH) {
			AnimatedImageFrame stored_frame;
			if (!_png_read_frame_control(chunk.bytes, picture_size, stored_frame)) {
				return ERR_FILE_CORRUPT;
			}
			stored_rect = stored_frame.rect;
		} else if (chunk.type == PNG_CHUNK_DATA) {
			_png_append_chunk(png, PNG_CHUNK_DATA, chunk.bytes, chunk.length);
			has_pixels = true;
		} else if (chunk.type == PNG_CHUNK_FRAME_DATA && chunk.length >= PNG_SEQUENCE_LENGTH) {
			_png_append_chunk(png, PNG_CHUNK_DATA, chunk.bytes + PNG_SEQUENCE_LENGTH, chunk.length - PNG_SEQUENCE_LENGTH);
			has_pixels = true;
		}
		position = chunk.end;
	}
	if (!has_pixels || stored_rect != p_frame.rect) {
		return ERR_FILE_CORRUPT;
	}
	_png_append_chunk(png, PNG_CHUNK_END, nullptr, 0);

	Ref<Image> image;
	image.instantiate();
	const Error error = PNGDriverCommon::png_to_image(png.ptr(), size_t(png.size()), false, image);
	if (error != OK) {
		return error;
	}
	image->convert(Image::FORMAT_RGBA8);
	r_rgba = image->get_data();
	return OK;
}
