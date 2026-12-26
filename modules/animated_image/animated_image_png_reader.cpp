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

static Error _png_append_chunk(Vector<uint8_t> &r_png, uint32_t p_type, const uint8_t *p_bytes, uint32_t p_length) {
	const int64_t position = r_png.size();
	const Error error = r_png.resize(position + PNG_CHUNK_EXTRA_SIZE + p_length);
	if (error != OK) {
		return error;
	}
	uint8_t *chunk = r_png.ptrw() + position;
	_png_write_u32(chunk, p_length);
	_png_write_u32(chunk + 4, p_type);
	if (p_length > 0) {
		memcpy(chunk + PNG_CHUNK_START_SIZE, p_bytes, p_length);
	}
	_png_write_u32(chunk + PNG_CHUNK_START_SIZE + p_length, uint32_t(crc32(0, chunk + 4, p_length + 4)));
	return OK;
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

// Unpacks the pixels of a frame without keeping them, to see whether they are complete.
class AnimatedImagePNGPixelCheck {
	static constexpr int PASS_COUNT = 7; // An interlaced picture is stored as up to 7 small ones.
	static constexpr uint32_t BUFFER_SIZE = 8192;

	z_stream stream = {};
	bool stream_open = false;
	int64_t row_sizes[PASS_COUNT] = {}; // In bytes, with the filter in front.
	int64_t row_counts[PASS_COUNT] = {};
	int pass = 0;
	int64_t bytes_to_filter = 0; // To the start of the next row, or to the end of the last one. Negative: more bytes than rows.
	uint8_t buffer[BUFFER_SIZE];

	void _add_pass(int p_pass, int64_t p_width, int64_t p_height, int p_pixel_bits) {
		const bool has_pixels = p_width > 0 && p_height > 0;
		row_sizes[p_pass] = has_pixels ? (p_width * p_pixel_bits + 7) / 8 + 1 : 0;
		row_counts[p_pass] = has_pixels ? p_height : 0;
	}

	void _skip_finished_passes() {
		while (pass < PASS_COUNT && row_counts[pass] == 0) {
			pass++;
		}
	}

	// False: a filter that does not exist.
	bool _check_rows(int64_t p_size) {
		while (bytes_to_filter < p_size && pass < PASS_COUNT) {
			if (buffer[bytes_to_filter] > 4) {
				return false;
			}
			bytes_to_filter += row_sizes[pass];
			row_counts[pass]--;
			_skip_finished_passes();
		}
		bytes_to_filter -= p_size;
		return true;
	}

public:
	enum Result {
		RESULT_MORE, // Good so far, the pixels go on in the next chunk.
		RESULT_COMPLETE,
		RESULT_COMPLETE_WITH_REST, // All pixels are there, and more behind them.
		RESULT_BROKEN,
	};

	// `p_header` is the header chunk of the file.
	bool start(const uint8_t *p_header, const Vector2i &p_size) {
		static constexpr int CHANNELS[7] = { 1, 0, 3, 1, 2, 0, 4 }; // By color type.
		const int pixel_bits = CHANNELS[p_header[9]] * p_header[8];
		for (int i = 0; i < PASS_COUNT; i++) {
			if (p_header[12] == 1) {
				static constexpr int START_X[PASS_COUNT] = { 0, 4, 0, 2, 0, 1, 0 };
				static constexpr int START_Y[PASS_COUNT] = { 0, 0, 4, 0, 2, 0, 1 };
				static constexpr int STEP_X[PASS_COUNT] = { 8, 8, 4, 4, 2, 2, 1 };
				static constexpr int STEP_Y[PASS_COUNT] = { 8, 8, 8, 4, 4, 2, 2 };
				_add_pass(i, (p_size.x - START_X[i] + STEP_X[i] - 1) / STEP_X[i], (p_size.y - START_Y[i] + STEP_Y[i] - 1) / STEP_Y[i], pixel_bits);
			} else {
				_add_pass(i, i == 0 ? p_size.x : 0, p_size.y, pixel_bits);
			}
		}
		pass = 0;
		_skip_finished_passes();
		bytes_to_filter = 0;

		if (stream_open) {
			return inflateReset(&stream) == Z_OK;
		}
		stream_open = inflateInit(&stream) == Z_OK;
		return stream_open;
	}

	// The unpacked size of the frame. Only right after start().
	int64_t get_byte_count() const {
		int64_t byte_count = 0;
		for (int i = 0; i < PASS_COUNT; i++) {
			byte_count += row_sizes[i] * row_counts[i];
		}
		return byte_count;
	}

	// How many bytes at the end of the last chunk were not needed.
	uint32_t get_unused_size() const {
		return stream.avail_in;
	}

	// Takes the packed bytes of the next chunk. It stops as soon as there is more than the frame needs.
	Result add(const uint8_t *p_bytes, uint32_t p_length) {
		stream.next_in = const_cast<Bytef *>(p_bytes);
		stream.avail_in = p_length;
		do {
			stream.next_out = buffer;
			stream.avail_out = BUFFER_SIZE;
			const int result = inflate(&stream, Z_NO_FLUSH);
			if (!_check_rows(int64_t(BUFFER_SIZE) - stream.avail_out)) {
				return RESULT_BROKEN;
			}
			if (bytes_to_filter < 0) {
				return RESULT_COMPLETE_WITH_REST;
			}
			if (result == Z_BUF_ERROR) {
				return RESULT_MORE; // Nothing left to unpack in this chunk.
			}
			if (result == Z_STREAM_END) {
				if (pass < PASS_COUNT || bytes_to_filter > 0) {
					return RESULT_BROKEN;
				}
				return stream.avail_in == 0 ? RESULT_COMPLETE : RESULT_COMPLETE_WITH_REST;
			}
			if (result != Z_OK) {
				return RESULT_BROKEN;
			}
		} while (stream.avail_in > 0 || stream.avail_out == 0);
		return RESULT_MORE;
	}

	AnimatedImagePNGPixelCheck() {}
	AnimatedImagePNGPixelCheck(const AnimatedImagePNGPixelCheck &) = delete;
	AnimatedImagePNGPixelCheck &operator=(const AnimatedImagePNGPixelCheck &) = delete;

	~AnimatedImagePNGPixelCheck() {
		if (stream_open) {
			inflateEnd(&stream);
		}
	}
};

// Replaces the pixel chunks from `p_position` to the end by one that holds exactly `p_byte_count` unpacked bytes.
// libpng prints a warning for everything behind the pixels, each time a frame is read.
static Error _png_repack_pixels(Vector<uint8_t> &r_png, int64_t p_position, int64_t p_byte_count) {
	Vector<uint8_t> packed;
	AnimatedImagePNGChunk chunk;
	int64_t position = p_position;
	while (_png_read_chunk_start(r_png.ptr(), r_png.size(), position, chunk)) {
		const int64_t packed_size = packed.size();
		if (packed.resize(packed_size + chunk.length) != OK) {
			return ERR_OUT_OF_MEMORY;
		}
		if (chunk.length > 0) {
			memcpy(packed.ptrw() + packed_size, chunk.bytes, chunk.length);
		}
		position = chunk.end;
	}

	Vector<uint8_t> rows;
	if (rows.resize(p_byte_count) != OK) {
		return ERR_OUT_OF_MEMORY;
	}
	// It reports an error when there is more than fits. Only the number of bytes counts here.
	uLongf row_bytes = uLongf(p_byte_count);
	uncompress(rows.ptrw(), &row_bytes, packed.ptr(), uLong(packed.size()));
	if (int64_t(row_bytes) != p_byte_count) {
		return ERR_FILE_CORRUPT;
	}

	uLongf packed_size = compressBound(uLong(p_byte_count));
	if (packed.resize(int64_t(packed_size)) != OK || compress2(packed.ptrw(), &packed_size, rows.ptr(), uLong(p_byte_count), Z_NO_COMPRESSION) != Z_OK) {
		return ERR_OUT_OF_MEMORY;
	}
	const Error error = r_png.resize(p_position);
	if (error != OK) {
		return error;
	}
	return _png_append_chunk(r_png, PNG_CHUNK_DATA, packed.ptr(), uint32_t(packed_size));
}

// Copies the chunks in front of the pixels that change the colors. libpng prints a warning for every wrong one,
// each time a frame is read, and goes on without it. So wrong ones are left out here.
static Error _png_append_color_chunks(const uint8_t *p_data, int64_t p_end, const uint8_t *p_header, int64_t p_position, Vector<uint8_t> &r_png) {
	const int bit_depth = p_header[8];
	const int color_type = p_header[9];
	uint32_t palette_colors = 0;
	bool has_transparency = false;
	bool has_gamma = false;
	bool has_srgb = false;

	AnimatedImagePNGChunk chunk;
	int64_t position = p_position;
	while (_png_read_chunk_start(p_data, p_end, position, chunk) && chunk.type != PNG_CHUNK_DATA && chunk.end <= p_end) {
		position = chunk.end;
		uint8_t transparent_color[6] = {};
		const uint8_t *bytes = chunk.bytes;
		bool valid = false;
		if (chunk.type == PNG_CHUNK_PALETTE) {
			valid = color_type == 3 && palette_colors == 0 && chunk.is_good();
			if (valid) {
				palette_colors = MIN(chunk.length / 3, 1u << bit_depth);
			}
		} else if (chunk.type == PNG_CHUNK_TRANSPARENCY && !has_transparency) {
			if (color_type == 3) {
				valid = chunk.length > 0 && chunk.length <= palette_colors && chunk.is_good();
			} else if (chunk.length == (color_type == 0 ? 2u : 6u) && (color_type == 0 || color_type == 2) && chunk.is_good()) {
				// Only the bits that a pixel has count.
				const uint32_t mask = (1u << bit_depth) - 1;
				for (uint32_t i = 0; i < chunk.length; i += 2) {
					transparent_color[i] = uint8_t(chunk.bytes[i] & (mask >> 8));
					transparent_color[i + 1] = uint8_t(chunk.bytes[i + 1] & mask);
				}
				bytes = transparent_color;
				valid = true;
			}
			has_transparency = valid;
		} else if (chunk.type == PNG_CHUNK_GAMMA && !has_gamma && palette_colors == 0) {
			valid = chunk.length == 4 && _png_read_u32(chunk.bytes) <= uint32_t(INT32_MAX) && chunk.is_good();
			has_gamma = valid;
		} else if (chunk.type == PNG_CHUNK_SRGB && !has_srgb && palette_colors == 0) {
			valid = chunk.length == 1 && chunk.bytes[0] <= 3 && chunk.is_good();
			has_srgb = valid;
		}
		if (valid) {
			const Error error = _png_append_chunk(r_png, chunk.type, bytes, chunk.length);
			if (error != OK) {
				return error;
			}
		}
	}
	return OK;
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
	const uint8_t *header = chunk.bytes;
	const bool uses_palette = header[9] == 3;
	bool has_palette = false;

	bool has_control = false;
	bool animated = false;
	uint32_t frame_count = 1; // As the file announces it.
	uint32_t next_sequence = 0;
	bool data_found = false; // The picture that every PNG has. It can be left out of the animation.

	AnimatedImageFrame frame;
	bool frame_open = false;
	AnimatedImagePNGPixelCheck pixels;
	uint32_t frame_data_type = 0; // 0 as long as the open frame has no pixels.
	uint32_t previous_type = PNG_CHUNK_HEADER;

	int64_t position = chunk.end;
	while (_png_read_chunk_start(data, size, position, chunk)) {
		if (chunk.type == PNG_CHUNK_END || chunk.end > size) {
			break;
		}
		if (frame_open && frame_data_type != 0 && chunk.type != frame_data_type) {
			break; // The pixels of the frame are not complete.
		}

		const uint8_t *packed = nullptr; // Pixels of the open frame.
		uint32_t packed_size = 0;
		if (chunk.type == PNG_CHUNK_PALETTE && uses_palette && !data_found) {
			if (has_palette || chunk.length == 0 || chunk.length > 256 * 3 || chunk.length % 3 != 0 || !chunk.is_good()) {
				break;
			}
			has_palette = true;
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
			if ((uses_palette && !has_palette) || (data_found && previous_type != PNG_CHUNK_DATA) || !chunk.is_good()) {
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
				packed = chunk.bytes;
				packed_size = chunk.length;
			}
		} else if (chunk.type == PNG_CHUNK_FRAME_DATA && animated) {
			if ((!frame_open && previous_type != PNG_CHUNK_FRAME_DATA) || !data_found || chunk.length < PNG_SEQUENCE_LENGTH || !chunk.is_good() || _png_read_u32(chunk.bytes) != next_sequence) {
				break;
			}
			next_sequence++;
			if (frame_open) {
				packed = chunk.bytes + PNG_SEQUENCE_LENGTH;
				packed_size = chunk.length - PNG_SEQUENCE_LENGTH;
			}
		}

		if (packed != nullptr) {
			if (frame_data_type == 0 && !pixels.start(header, frame.rect.size)) {
				break;
			}
			frame_data_type = chunk.type;
			const AnimatedImagePNGPixelCheck::Result result = pixels.add(packed, packed_size);
			if (result == AnimatedImagePNGPixelCheck::RESULT_BROKEN) {
				break;
			}
			if (result != AnimatedImagePNGPixelCheck::RESULT_MORE) {
				int64_t frame_end = chunk.end;
				if (result == AnimatedImagePNGPixelCheck::RESULT_COMPLETE_WITH_REST) {
					// An end inside the chunk tells read_frame_pixels() to leave out the rest. 4 is the checksum.
					frame_end -= 4 + int64_t(pixels.get_unused_size());
				}
				frame.byte_size = uint32_t(frame_end - frame.position);
				r_frames.push_back(frame);
				if (r_frames.size() == frame_count) {
					return OK;
				}
				frame_open = false; // More chunks of this frame are passed over.
			}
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
	Error error = png.resize(PNG_FILE_SIGNATURE_SIZE);
	if (error != OK) {
		return error;
	}
	memcpy(png.ptrw(), PNG_FILE_SIGNATURE, PNG_FILE_SIGNATURE_SIZE);
	error = _png_append_chunk(png, PNG_CHUNK_HEADER, header, PNG_HEADER_LENGTH);
	if (error == OK) {
		error = _png_append_color_chunks(data, p_data.size(), header, chunk.end, png);
	}

	const int64_t pixels_position = png.size();
	bool has_pixels = false;
	bool has_rest = false; // The frame ends inside its last chunk: there is more behind the pixels.
	int64_t position = p_frame.position;
	while (error == OK && position < end) {
		if (!_png_read_chunk_start(data, end, position, chunk) || chunk.end > p_data.size()) {
			return ERR_FILE_CORRUPT;
		}
		position = chunk.end;
		if (chunk.end > end) {
			has_rest = true;
			chunk.length = uint32_t(MIN(int64_t(chunk.length), end - (chunk.bytes - data)));
		}
		if (chunk.type == PNG_CHUNK_FRAME_CONTROL && chunk.length == PNG_FRAME_CONTROL_LENGTH) {
			AnimatedImageFrame stored_frame;
			if (!_png_read_frame_control(chunk.bytes, picture_size, stored_frame)) {
				return ERR_FILE_CORRUPT;
			}
			stored_rect = stored_frame.rect;
		} else if (chunk.type == PNG_CHUNK_DATA) {
			error = _png_append_chunk(png, PNG_CHUNK_DATA, chunk.bytes, chunk.length);
			has_pixels = true;
		} else if (chunk.type == PNG_CHUNK_FRAME_DATA && chunk.length >= PNG_SEQUENCE_LENGTH) {
			error = _png_append_chunk(png, PNG_CHUNK_DATA, chunk.bytes + PNG_SEQUENCE_LENGTH, chunk.length - PNG_SEQUENCE_LENGTH);
			has_pixels = true;
		}
	}
	if (error != OK) {
		return error;
	}
	if (!has_pixels || stored_rect != p_frame.rect) {
		return ERR_FILE_CORRUPT;
	}
	if (has_rest) {
		AnimatedImagePNGPixelCheck pixels;
		if (!pixels.start(header, size)) {
			return ERR_OUT_OF_MEMORY;
		}
		error = _png_repack_pixels(png, pixels_position, pixels.get_byte_count());
		if (error != OK) {
			return error;
		}
	}
	error = _png_append_chunk(png, PNG_CHUNK_END, nullptr, 0);
	if (error != OK) {
		return error;
	}

	Ref<Image> image;
	image.instantiate();
	error = PNGDriverCommon::png_to_image(png.ptr(), size_t(png.size()), false, image);
	if (error != OK) {
		return error;
	}
	image->convert(Image::FORMAT_RGBA8);
	r_rgba = image->get_data();
	return OK;
}
