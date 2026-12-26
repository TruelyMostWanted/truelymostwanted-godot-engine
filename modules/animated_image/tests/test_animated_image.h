/**************************************************************************/
/*  test_animated_image.h                                                 */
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

#include "../animated_image.h"
#include "../animated_image_gif_reader.h"
#include "../animated_image_png_reader.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/sprite_frames.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "../animated_image_texture.h"
#include "../editor/animated_image_editor_plugin.h"
#include "../editor/resource_importer_animated_image_texture.h"
#include "../editor/resource_importer_animated_sprite_frames.h"

#include "core/io/resource_format_binary.h"
#include "core/io/resource_loader.h"
#include "editor/import/resource_importer_texture.h"
#endif // TOOLS_ENABLED

namespace TestAnimatedImage {

// The pictures use code size 7: every LZW code is one byte, so the pixels can be read in the arrays.
// 0x80 starts the codes, 0x81 ends them. Colors: 0 red, 1 green, 2 blue, 3 white.

static const uint32_t RED = 0xFF0000FF;
static const uint32_t GREEN = 0x00FF00FF;
static const uint32_t BLUE = 0x0000FFFF;
static const uint32_t WHITE = 0xFFFFFFFF;
static const uint32_t TRANSPARENT_PIXEL = 0x00000000;

static PackedByteArray gif_end() {
	return { 0x3B };
}

static PackedByteArray gif_header(int p_width, int p_height) {
	return {
		'G', 'I', 'F', '8', '9', 'a',
		uint8_t(p_width & 0xFF), uint8_t(p_width >> 8), uint8_t(p_height & 0xFF), uint8_t(p_height >> 8),
		0x81, 0, 0, // 4 colors.
		255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255
	};
}

static PackedByteArray gif_loop(int p_repeats) {
	return {
		0x21, 0xFF, 11, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0',
		3, 1, uint8_t(p_repeats & 0xFF), uint8_t(p_repeats >> 8), 0
	};
}

// The delay is in 10 ms.
static PackedByteArray gif_control(int p_delay, int p_disposal = 0, int p_transparent_index = -1) {
	return {
		0x21, 0xF9, 4, uint8_t((p_disposal << 2) | (p_transparent_index >= 0 ? 1 : 0)),
		uint8_t(p_delay & 0xFF), uint8_t(p_delay >> 8), uint8_t(MAX(p_transparent_index, 0)), 0
	};
}

static PackedByteArray gif_image(const Rect2i &p_rect, const PackedByteArray &p_pixels, bool p_interlaced = false) {
	PackedByteArray image = {
		0x2C,
		uint8_t(p_rect.position.x), 0, uint8_t(p_rect.position.y), 0,
		uint8_t(p_rect.size.x), 0, uint8_t(p_rect.size.y), 0,
		uint8_t(p_interlaced ? 0x40 : 0),
		7, uint8_t(p_pixels.size() + 2), 0x80
	};
	image.append_array(p_pixels);
	image.append_array(PackedByteArray({ 0x81, 0 }));
	return image;
}

static PackedByteArray gif_join(const Vector<PackedByteArray> &p_parts) {
	PackedByteArray data;
	for (const PackedByteArray &part : p_parts) {
		data.append_array(part);
	}
	return data;
}

// Three frames of one pixel: red 100 ms, green 200 ms, blue 300 ms.
static PackedByteArray gif_three_frames() {
	return gif_join({
			gif_header(1, 1),
			gif_control(10),
			gif_image(Rect2i(0, 0, 1, 1), { 0 }),
			gif_control(20),
			gif_image(Rect2i(0, 0, 1, 1), { 1 }),
			gif_control(30),
			gif_image(Rect2i(0, 0, 1, 1), { 2 }),
			gif_end(),
	});
}

struct GIFResult {
	Error error = FAILED;
	LocalVector<AnimatedImageFrame> frames;
	Vector2i size;
	uint32_t loop_count = 0;

	explicit GIFResult(const PackedByteArray &p_data) {
		error = AnimatedImageGIFReader::read_frames(p_data, frames, size, loop_count);
	}
};

static uint32_t gif_get_pixel(const Vector<uint8_t> &p_rgba, int p_index) {
	const uint8_t *pixel = p_rgba.ptr() + p_index * 4;
	return (uint32_t(pixel[0]) << 24) | (uint32_t(pixel[1]) << 16) | (uint32_t(pixel[2]) << 8) | pixel[3];
}

// Checks every pixel of one frame.
static void gif_check_pixels(const PackedByteArray &p_data, uint32_t p_frame, const Vector<uint32_t> &p_expected) {
	const GIFResult result(p_data);
	REQUIRE(result.error == OK);
	REQUIRE(result.frames.size() > p_frame);

	Vector<uint8_t> rgba;
	REQUIRE(AnimatedImageGIFReader::read_frame_pixels(p_data, result.frames[p_frame], rgba) == OK);
	REQUIRE(rgba.size() == p_expected.size() * 4);
	for (int i = 0; i < p_expected.size(); i++) {
		CHECK_MESSAGE(gif_get_pixel(rgba, i) == p_expected[i], "Pixel ", i);
	}
}

TEST_CASE("[AnimatedImage][GIF] The first six bytes decide whether it is a GIF") {
	const uint8_t gif_87[] = { 'G', 'I', 'F', '8', '7', 'a' };
	const uint8_t gif_89[] = { 'G', 'I', 'F', '8', '9', 'a' };
	const uint8_t gif_88[] = { 'G', 'I', 'F', '8', '8', 'a' };
	const uint8_t png[] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	CHECK(AnimatedImageGIFReader::is_gif(gif_87, 6));
	CHECK(AnimatedImageGIFReader::is_gif(gif_89, 6));
	CHECK_FALSE(AnimatedImageGIFReader::is_gif(gif_88, 6));
	CHECK_FALSE(AnimatedImageGIFReader::is_gif(png, 8));
	CHECK_FALSE(AnimatedImageGIFReader::is_gif(gif_89, 5));
	CHECK_FALSE(AnimatedImageGIFReader::is_gif(nullptr, 0));
}

TEST_CASE("[AnimatedImage][GIF] Size, place and time of every frame") {
	const PackedByteArray data = gif_join({
			gif_header(300, 2),
			gif_control(10),
			gif_image(Rect2i(0, 0, 2, 2), { 0, 1, 2, 3 }),
			gif_image(Rect2i(1, 1, 1, 1), { 1 }), // Without a graphic control block.
			gif_end(),
	});
	const GIFResult result(data);
	CHECK(result.error == OK);
	CHECK(result.size == Vector2i(300, 2));
	REQUIRE(result.frames.size() == 2);

	const AnimatedImageFrame &first = result.frames[0];
	CHECK(first.position == 25); // The header has 13 bytes, the colors 12.
	CHECK(first.byte_size == 27); // Graphic control block 8, image block 19.
	CHECK(first.rect == Rect2i(0, 0, 2, 2));
	CHECK(first.duration == doctest::Approx(0.1f));

	const AnimatedImageFrame &second = result.frames[1];
	CHECK(second.position == 52);
	CHECK(second.byte_size == 16);
	CHECK(second.rect == Rect2i(1, 1, 1, 1));
	CHECK(int(second.blend) == int(AnimatedImageFrame::BLEND_OVER));
}

TEST_CASE("[AnimatedImage][GIF] REQ-6: Times of 10 ms or less become 100 ms") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	const GIFResult result(gif_join({
			gif_header(1, 1),
			gif_control(0),
			image,
			gif_control(1),
			image,
			gif_control(2),
			image,
			gif_control(1000),
			image,
			image, // Without a time.
			gif_end(),
	}));
	CHECK(result.error == OK);
	REQUIRE(result.frames.size() == 5);
	CHECK(result.frames[0].duration == doctest::Approx(0.1f));
	CHECK(result.frames[1].duration == doctest::Approx(0.1f));
	CHECK(result.frames[2].duration == doctest::Approx(0.02f));
	CHECK(result.frames[3].duration == doctest::Approx(10.0f));
	CHECK(result.frames[4].duration == doctest::Approx(0.1f));
}

TEST_CASE("[AnimatedImage][GIF] Number of plays") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	CHECK(GIFResult(gif_join({ gif_header(1, 1), image, gif_end() })).loop_count == 1);
	CHECK(GIFResult(gif_join({ gif_header(1, 1), gif_loop(0), image, gif_end() })).loop_count == 0);
	CHECK(GIFResult(gif_join({ gif_header(1, 1), gif_loop(1), image, gif_end() })).loop_count == 2);
	CHECK(GIFResult(gif_join({ gif_header(1, 1), gif_loop(65535), image, gif_end() })).loop_count == 65536);

	const PackedByteArray other_loop = {
		0x21, 0xFF, 11, 'A', 'N', 'I', 'M', 'E', 'X', 'T', 'S', '1', '.', '0',
		3, 1, 4, 0, 0
	};
	CHECK(GIFResult(gif_join({ gif_header(1, 1), other_loop, image, gif_end() })).loop_count == 5);
}

TEST_CASE("[AnimatedImage][GIF] What happens to a frame before the next one") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	const GIFResult result(gif_join({
			gif_header(1, 1),
			gif_control(10, 0),
			image,
			gif_control(10, 1),
			image,
			gif_control(10, 2),
			image,
			gif_control(10, 3),
			image,
			gif_control(10, 4), // Some programs write 4 instead of 3.
			image,
			image, // The values of the frame before do not stay.
			gif_end(),
	}));
	REQUIRE(result.frames.size() == 6);
	CHECK(int(result.frames[0].disposal) == int(AnimatedImageFrame::DISPOSAL_KEEP));
	CHECK(int(result.frames[1].disposal) == int(AnimatedImageFrame::DISPOSAL_KEEP));
	CHECK(int(result.frames[2].disposal) == int(AnimatedImageFrame::DISPOSAL_CLEAR));
	CHECK(int(result.frames[3].disposal) == int(AnimatedImageFrame::DISPOSAL_RESTORE));
	CHECK(int(result.frames[4].disposal) == int(AnimatedImageFrame::DISPOSAL_RESTORE));
	CHECK(int(result.frames[5].disposal) == int(AnimatedImageFrame::DISPOSAL_KEEP));
}

TEST_CASE("[AnimatedImage][GIF] REQ-5: Pixels of a frame") {
	SUBCASE("One after the other") {
		gif_check_pixels(gif_join({ gif_header(2, 2), gif_image(Rect2i(0, 0, 2, 2), { 0, 1, 2, 3 }), gif_end() }), 0, { RED, GREEN, BLUE, WHITE });
	}

	SUBCASE("Interlaced") {
		// The file holds the rows 0, 8, 4, 2, 6, 1, 3, 5, 7.
		gif_check_pixels(gif_join({ gif_header(1, 9), gif_image(Rect2i(0, 0, 1, 9), { 0, 1, 2, 3, 0, 1, 2, 3, 0 }, true), gif_end() }), 0, { RED, GREEN, WHITE, BLUE, BLUE, WHITE, RED, RED, GREEN });
	}

	SUBCASE("Interlaced with one row") {
		gif_check_pixels(gif_join({ gif_header(2, 1), gif_image(Rect2i(0, 0, 2, 1), { 1, 2 }, true), gif_end() }), 0, { GREEN, BLUE });
	}

	SUBCASE("Transparent color") {
		gif_check_pixels(gif_join({ gif_header(3, 1), gif_control(10, 0, 1), gif_image(Rect2i(0, 0, 3, 1), { 0, 1, 2 }), gif_end() }), 0, { RED, TRANSPARENT_PIXEL, BLUE });
	}

	SUBCASE("A comment between the control block and the picture") {
		const PackedByteArray comment = { 0x21, 0xFE, 2, 'H', 'i', 0 };
		const PackedByteArray data = gif_join({ gif_header(2, 1), gif_control(20, 0, 1), comment, gif_image(Rect2i(0, 0, 2, 1), { 0, 1 }), gif_end() });
		gif_check_pixels(data, 0, { RED, TRANSPARENT_PIXEL });
		CHECK(GIFResult(data).frames[0].duration == doctest::Approx(0.2f));
	}

	SUBCASE("Colors per frame") {
		const PackedByteArray own_colors = {
			0x2C, 0, 0, 0, 0, 2, 0, 1, 0, 0x80, // 2 colors.
			10, 20, 30, 40, 50, 60,
			7, 4, 0x80, 0, 1, 0x81, 0
		};
		const PackedByteArray data = gif_join({ gif_header(2, 1), own_colors, gif_image(Rect2i(0, 0, 2, 1), { 0, 1 }), gif_end() });
		gif_check_pixels(data, 0, { 0x0A141EFF, 0x28323CFF });
		gif_check_pixels(data, 1, { RED, GREEN });
	}

	SUBCASE("A color that does not exist is transparent") {
		gif_check_pixels(gif_join({ gif_header(2, 1), gif_image(Rect2i(0, 0, 2, 1), { 0, 4 }), gif_end() }), 0, { RED, TRANSPARENT_PIXEL });
	}

	SUBCASE("The pixels end too early") {
		gif_check_pixels(gif_join({ gif_header(2, 2), gif_image(Rect2i(0, 0, 2, 2), { 0, 1 }), gif_end() }), 0, { RED, GREEN, TRANSPARENT_PIXEL, TRANSPARENT_PIXEL });
	}

	SUBCASE("A wrong code ends the pixels") {
		gif_check_pixels(gif_join({ gif_header(2, 2), gif_image(Rect2i(0, 0, 2, 2), { 0, 0xFF, 1 }), gif_end() }), 0, { RED, TRANSPARENT_PIXEL, TRANSPARENT_PIXEL, TRANSPARENT_PIXEL });
	}

	SUBCASE("More pixels than the frame has") {
		gif_check_pixels(gif_join({ gif_header(1, 1), gif_image(Rect2i(0, 0, 1, 1), { 2, 3, 3 }), gif_end() }), 0, { BLUE });
	}

	SUBCASE("Codes that repeat pixels") {
		// Codes of 3 bits: start, 1, 6 (1 1), 7 (1 1 1), then the end with 4 bits.
		const PackedByteArray packed = { 0x2C, 0, 0, 0, 0, 6, 0, 1, 0, 0, 2, 2, 0x8C, 0x5F, 0 };
		gif_check_pixels(gif_join({ gif_header(6, 1), packed, gif_end() }), 0, { GREEN, GREEN, GREEN, GREEN, GREEN, GREEN });
	}

	SUBCASE("Code size 1 for two colors") {
		// Start and 1 with 2 bits, 4 (1 1), 5 (1 1 1), 0 and 1 with 3 bits, 1 and the end with 4 bits. Chrome and FFmpeg read it the same way.
		const PackedByteArray packed = { 0x2C, 0, 0, 0, 0, 9, 0, 1, 0, 0, 1, 3, 0xC6, 0x22, 0x31, 0 };
		gif_check_pixels(gif_join({ gif_header(9, 1), packed, gif_end() }), 0, { GREEN, GREEN, GREEN, GREEN, GREEN, GREEN, RED, GREEN, GREEN });
	}
}

TEST_CASE("[AnimatedImage][GIF] REQ-5: Codes grow to 12 bits and the table fills up") {
	// 100 x 100 pixels, one code each and never a new start: 4096 codes are reached.
	const int side = 100;
	PackedByteArray codes;
	uint32_t bits = 0;
	int bit_count = 0;
	int code_bits = 3;
	int next_code = 6;
	auto add_code = [&](uint32_t p_code) {
		bits |= p_code << bit_count;
		bit_count += code_bits;
		while (bit_count >= 8) {
			codes.push_back(uint8_t(bits & 0xFF));
			bits >>= 8;
			bit_count -= 8;
		}
	};
	add_code(4);
	for (int i = 0; i < side * side; i++) {
		add_code(uint32_t((i * i / 7) % 4));
		if (i > 0 && next_code < 4096) {
			next_code++;
			if (next_code == (1 << code_bits) && code_bits < 12) {
				code_bits++;
			}
		}
	}
	add_code(5);
	codes.push_back(uint8_t(bits & 0xFF));
	CHECK(code_bits == 12);
	CHECK(next_code == 4096);

	PackedByteArray image = { 0x2C, 0, 0, 0, 0, uint8_t(side), 0, uint8_t(side), 0, 0, 2 };
	for (int64_t from = 0; from < codes.size(); from += 255) {
		const PackedByteArray block = codes.slice(from, MIN(from + 255, codes.size()));
		image.push_back(uint8_t(block.size()));
		image.append_array(block);
	}
	image.push_back(0);

	const PackedByteArray data = gif_join({ gif_header(side, side), image, gif_end() });
	const GIFResult result(data);
	REQUIRE(result.error == OK);
	REQUIRE(result.frames.size() == 1);
	Vector<uint8_t> rgba;
	REQUIRE(AnimatedImageGIFReader::read_frame_pixels(data, result.frames[0], rgba) == OK);
	REQUIRE(rgba.size() == side * side * 4);

	const uint32_t colors[4] = { RED, GREEN, BLUE, WHITE };
	int wrong_pixels = 0;
	for (int i = 0; i < side * side; i++) {
		if (gif_get_pixel(rgba, i) != colors[(i * i / 7) % 4]) {
			wrong_pixels++;
		}
	}
	CHECK(wrong_pixels == 0);
}

TEST_CASE("[AnimatedImage][GIF] REQ-17: Empty and broken files have no frame") {
	const PackedByteArray broken_files[] = {
		PackedByteArray(),
		{ 'G', 'I', 'F', '8', '9', 'a' },
		{ 'h', 'e', 'l', 'l', 'o', ' ', 'w', 'o', 'r', 'l', 'd', '!', '!', '!' },
		gif_header(1, 1),
		gif_join({ gif_header(1, 1), gif_end() }),
		gif_join({ gif_header(0, 0), gif_image(Rect2i(0, 0, 1, 1), { 0 }), gif_end() }), // The size does not come from the first frame.
		gif_join({ gif_header(0, 1), gif_image(Rect2i(0, 0, 1, 1), { 0 }), gif_end() }),
		gif_join({ gif_header(1, 1), { 0x55 }, gif_image(Rect2i(0, 0, 1, 1), { 0 }), gif_end() }),
	};
	for (const PackedByteArray &data : broken_files) {
		const GIFResult result(data);
		CHECK(result.error == ERR_FILE_CORRUPT);
		CHECK(result.frames.is_empty());
	}
}

TEST_CASE("[AnimatedImage][GIF] REQ-17, REQ-18: Cut off files keep the good frames") {
	const PackedByteArray data = gif_three_frames();
	const GIFResult whole(data);
	REQUIRE(whole.error == OK);
	REQUIRE(whole.frames.size() == 3);

	SUBCASE("In frame 1") {
		const GIFResult result(data.slice(0, whole.frames[0].position + whole.frames[0].byte_size - 1));
		CHECK(result.error == ERR_FILE_CORRUPT);
		CHECK(result.frames.is_empty());
	}

	SUBCASE("In frame 3") {
		const PackedByteArray cut = data.slice(0, whole.frames[2].position + whole.frames[2].byte_size - 1);
		const GIFResult result(cut);
		CHECK(result.error == ERR_FILE_EOF);
		CHECK(result.size == Vector2i(1, 1));
		REQUIRE(result.frames.size() == 2);
		CHECK(result.frames[1].duration == doctest::Approx(0.2f));

		Vector<uint8_t> rgba;
		REQUIRE(AnimatedImageGIFReader::read_frame_pixels(cut, result.frames[1], rgba) == OK);
		REQUIRE(rgba.size() == 4);
		CHECK(gif_get_pixel(rgba, 0) == GREEN);
	}

	SUBCASE("At every byte") {
		for (int64_t length = 0; length < data.size(); length++) {
			const GIFResult result(data.slice(0, length));
			uint32_t good_frames = 0;
			for (const AnimatedImageFrame &frame : whole.frames) {
				if (int64_t(frame.position) + frame.byte_size <= length) {
					good_frames++;
				}
			}
			CHECK(result.frames.size() == good_frames);
			CHECK(result.error == (good_frames == 0 ? ERR_FILE_CORRUPT : ERR_FILE_EOF));
		}
	}
}

TEST_CASE("[AnimatedImage][GIF] REQ-19: Giant pictures are refused") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	const PackedByteArray giant_image = {
		0x2C, 0, 0, 0, 0, 0x30, 0x75, 0x30, 0x75, 0, // 30000 x 30000 px.
		7, 3, 0x80, 0, 0x81, 0
	};

	SUBCASE("The picture") {
		const GIFResult result(gif_join({ gif_header(30000, 30000), image, gif_end() }));
		CHECK(result.error == ERR_OUT_OF_MEMORY);
		CHECK(result.frames.is_empty());
		CHECK(result.size == Vector2i(30000, 30000)); // For the message.
	}

	SUBCASE("The limit") {
		CHECK(GIFResult(gif_join({ gif_header(4096, 4096), image, gif_end() })).error == OK);
		CHECK(GIFResult(gif_join({ gif_header(4097, 1), image, gif_end() })).error == ERR_OUT_OF_MEMORY);
		CHECK(GIFResult(gif_join({ gif_header(1, 4097), image, gif_end() })).error == ERR_OUT_OF_MEMORY);
	}

	SUBCASE("The first frame") {
		const GIFResult result(gif_join({ gif_header(1, 1), giant_image, gif_end() }));
		CHECK(result.error == ERR_OUT_OF_MEMORY);
		CHECK(result.frames.is_empty());
		CHECK(result.size == Vector2i(30000, 30000));
	}

	SUBCASE("A later frame") {
		const GIFResult result(gif_join({ gif_header(1, 1), image, giant_image, gif_end() }));
		CHECK(result.error == ERR_FILE_EOF);
		CHECK(result.frames.size() == 1);
	}

	SUBCASE("A frame that was not read from the file") {
		const PackedByteArray data = gif_join({ gif_header(1, 1), giant_image, gif_end() });
		AnimatedImageFrame frame;
		frame.position = 25;
		frame.byte_size = uint32_t(giant_image.size());
		frame.rect = Rect2i(0, 0, 30000, 30000);
		Vector<uint8_t> rgba;
		CHECK(AnimatedImageGIFReader::read_frame_pixels(data, frame, rgba) == ERR_OUT_OF_MEMORY);
		CHECK(rgba.is_empty());
	}
}

TEST_CASE("[AnimatedImage][GIF] A frame that does not fit the file gives no pixels") {
	const PackedByteArray data = gif_three_frames();
	const GIFResult result(data);
	REQUIRE(result.frames.size() == 3);
	Vector<uint8_t> rgba;

	AnimatedImageFrame outside = result.frames[2];
	outside.position = uint32_t(data.size());
	CHECK(AnimatedImageGIFReader::read_frame_pixels(data, outside, rgba) == ERR_FILE_CORRUPT);

	AnimatedImageFrame other_size = result.frames[0];
	other_size.rect = Rect2i(0, 0, 2, 2);
	CHECK(AnimatedImageGIFReader::read_frame_pixels(data, other_size, rgba) == ERR_FILE_CORRUPT);

	CHECK(AnimatedImageGIFReader::read_frame_pixels(PackedByteArray(), result.frames[0], rgba) == ERR_FILE_CORRUPT);
	CHECK(rgba.is_empty());
}

// Collects the errors and warnings as the Output panel shows them, without printing them.
struct MessageRecorder {
	Vector<String> errors;
	Vector<String> warnings;
	ErrorHandlerList handler;

	static void _handle(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		MessageRecorder *self = static_cast<MessageRecorder *>(p_self);
		const String text = String::utf8(p_message != nullptr && p_message[0] != '\0' ? p_message : p_error);
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings.push_back(text);
		} else {
			self->errors.push_back(text);
		}
	}

	MessageRecorder() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~MessageRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static const char *NOT_A_PICTURE = "AnimatedImage: the data is neither a GIF nor a PNG file.";

// Two pixels in a row. The second frame writes only the right one.
static PackedByteArray gif_two_pixels(int p_disposal) {
	return gif_join({
			gif_header(2, 1),
			gif_control(10),
			gif_image(Rect2i(0, 0, 2, 1), { 0, 0 }),
			gif_control(10, p_disposal),
			gif_image(Rect2i(1, 0, 1, 1), { 1 }),
			gif_control(10, 0, 3),
			gif_image(Rect2i(0, 0, 2, 1), { 2, 3 }), // The right pixel is transparent.
			gif_end(),
	});
}

// Checks every pixel of the whole picture at one frame.
static void check_frame_image(const Ref<AnimatedImage> &p_animated_image, int p_frame, const Vector<uint32_t> &p_expected) {
	const Ref<Image> picture = p_animated_image->get_frame_image(p_frame);
	REQUIRE(picture.is_valid());
	CHECK(picture->get_format() == Image::FORMAT_RGBA8);
	CHECK(picture->get_size() == p_animated_image->get_size());
	REQUIRE(picture->get_data().size() == p_expected.size() * 4);
	for (int i = 0; i < p_expected.size(); i++) {
		CHECK_MESSAGE(gif_get_pixel(picture->get_data(), i) == p_expected[i], "Frame ", p_frame, ", pixel ", i);
	}
}

static void check_is_empty(const Ref<AnimatedImage> &p_animated_image) {
	CHECK(p_animated_image->get_data().is_empty());
	CHECK(p_animated_image->get_size() == Vector2i(0, 0));
	CHECK(p_animated_image->get_frame_count() == 0);
	CHECK(p_animated_image->get_length() == 0.0f);
	CHECK(p_animated_image->get_loop_count() == 0);
}

TEST_CASE("[AnimatedImage] REQ-13: Load from bytes") {
	const PackedByteArray data = gif_three_frames();
	MessageRecorder messages;
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(data);
	REQUIRE(animated_image.is_valid());
	CHECK(animated_image->get_data() == data);
	CHECK(animated_image->get_frame_count() == 3);
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[AnimatedImage] REQ-13, REQ-17: Load from a file") {
	// The ending does not matter, the first bytes do.
	const String path = TestUtils::get_temp_path("animated_image_2058.png");
	const PackedByteArray data = gif_three_frames();
	auto store = [&path](const PackedByteArray &p_bytes) {
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(p_bytes);
	};

	store(data);
	{
		MessageRecorder messages;
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_file(path);
		REQUIRE(animated_image.is_valid());
		CHECK(animated_image->get_data() == data);
		CHECK(animated_image->get_frame_count() == 3);
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.is_empty());
	}

	store({ 'h', 'e', 'l', 'l', 'o' });
	{
		MessageRecorder messages;
		CHECK(AnimatedImage::load_from_file(path).is_null());
		REQUIRE(messages.errors.size() == 1);
		CHECK(messages.errors[0] == "AnimatedImage: \"" + path + "\" is neither a GIF nor a PNG file.");
	}

	store(data.slice(0, data.size() - 2));
	{
		MessageRecorder messages;
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_file(path);
		REQUIRE(animated_image.is_valid());
		CHECK(animated_image->get_frame_count() == 2);
		CHECK(messages.errors.is_empty());
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0] == "AnimatedImage: \"" + path + "\" is cut off after frame 2. The first 2 frames are used.");
	}

	DirAccess::remove_absolute(path);
	{
		MessageRecorder messages;
		CHECK(AnimatedImage::load_from_file(path).is_null());
		REQUIRE(messages.errors.size() == 1);
		CHECK(messages.errors[0].contains(path));
	}
}

TEST_CASE("[AnimatedImage] REQ-14: Size, number of frames, times and plays") {
	const Ref<AnimatedImage> once = AnimatedImage::load_from_buffer(gif_three_frames());
	REQUIRE(once.is_valid());
	CHECK(once->get_size() == Vector2i(1, 1));
	CHECK(once->get_frame_count() == 3);
	CHECK(once->get_frame_duration(0) == doctest::Approx(0.1f));
	CHECK(once->get_frame_duration(1) == doctest::Approx(0.2f));
	CHECK(once->get_frame_duration(2) == doctest::Approx(0.3f));
	CHECK(once->get_length() == doctest::Approx(0.6f));
	CHECK(once->get_loop_count() == 1);

	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	const Ref<AnimatedImage> forever = AnimatedImage::load_from_buffer(gif_join({ gif_header(300, 2), gif_loop(0), image, gif_end() }));
	REQUIRE(forever.is_valid());
	CHECK(forever->get_size() == Vector2i(300, 2));
	CHECK(forever->get_frame_count() == 1); // A still picture.
	CHECK(forever->get_loop_count() == 0);

	const Ref<AnimatedImage> three_times = AnimatedImage::load_from_buffer(gif_join({ gif_header(1, 1), gif_loop(2), image, gif_end() }));
	REQUIRE(three_times.is_valid());
	CHECK(three_times->get_loop_count() == 3);
}

TEST_CASE("[AnimatedImage] An empty object") {
	Ref<AnimatedImage> animated_image;
	animated_image.instantiate();
	check_is_empty(animated_image);

	AnimatedImage::Cursor cursor;
	CHECK(animated_image->read_next_frame(cursor) == ERR_UNCONFIGURED);
	CHECK(cursor.frame == -1);
}

TEST_CASE("[AnimatedImage] A frame that does not exist") {
	Ref<AnimatedImage> empty;
	empty.instantiate();
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_three_frames());
	REQUIRE(animated_image.is_valid());

	MessageRecorder messages;
	CHECK(animated_image->get_frame_duration(-1) == 0.0f);
	CHECK(animated_image->get_frame_duration(3) == 0.0f);
	CHECK(empty->get_frame_duration(0) == 0.0f);
	CHECK(messages.errors.size() == 3);
	CHECK(animated_image->get_frame_image(-1).is_null());
	CHECK(animated_image->get_frame_image(3).is_null());
	CHECK(empty->get_frame_image(0).is_null());
	CHECK(messages.errors.size() == 6);
}

TEST_CASE("[AnimatedImage] REQ-5: What happens to a frame before the next one") {
	SUBCASE("It stays") {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_two_pixels(1));
		REQUIRE(animated_image.is_valid());
		check_frame_image(animated_image, 0, { RED, RED });
		check_frame_image(animated_image, 1, { RED, GREEN });
		check_frame_image(animated_image, 2, { BLUE, GREEN });
	}

	SUBCASE("It is cleared") {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_two_pixels(2));
		REQUIRE(animated_image.is_valid());
		check_frame_image(animated_image, 1, { RED, GREEN });
		check_frame_image(animated_image, 2, { BLUE, TRANSPARENT_PIXEL });
	}

	SUBCASE("The picture before it comes back") {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_two_pixels(3));
		REQUIRE(animated_image.is_valid());
		check_frame_image(animated_image, 1, { RED, GREEN });
		check_frame_image(animated_image, 2, { BLUE, RED });
	}

	SUBCASE("The picture comes back after several frames") {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
				gif_header(3, 1),
				gif_control(10),
				gif_image(Rect2i(0, 0, 3, 1), { 0, 0, 0 }),
				gif_control(10, 3),
				gif_image(Rect2i(0, 0, 1, 1), { 1 }),
				gif_control(10, 3),
				gif_image(Rect2i(1, 0, 1, 1), { 2 }),
				gif_image(Rect2i(2, 0, 1, 1), { 3 }),
				gif_end(),
		}));
		REQUIRE(animated_image.is_valid());
		check_frame_image(animated_image, 1, { GREEN, RED, RED });
		check_frame_image(animated_image, 2, { RED, BLUE, RED });
		check_frame_image(animated_image, 3, { RED, RED, WHITE });
	}

	SUBCASE("The first frame is taken away") {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
				gif_header(2, 1),
				gif_control(10, 3),
				gif_image(Rect2i(0, 0, 2, 1), { 0, 0 }),
				gif_image(Rect2i(1, 0, 1, 1), { 1 }),
				gif_end(),
		}));
		REQUIRE(animated_image.is_valid());
		check_frame_image(animated_image, 0, { RED, RED });
		check_frame_image(animated_image, 1, { TRANSPARENT_PIXEL, GREEN });
	}
}

TEST_CASE("[AnimatedImage] REQ-5: Partial frames") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
			gif_header(2, 2),
			gif_image(Rect2i(1, 1, 1, 1), { 0 }), // The rest stays transparent.
			gif_image(Rect2i(1, 0, 2, 2), { 1, 3, 2, 3 }), // The right column is outside.
			gif_image(Rect2i(5, 5, 1, 1), { 3 }), // All of it is outside.
			gif_end(),
	}));
	REQUIRE(animated_image.is_valid());
	check_frame_image(animated_image, 0, { TRANSPARENT_PIXEL, TRANSPARENT_PIXEL, TRANSPARENT_PIXEL, RED });
	check_frame_image(animated_image, 1, { TRANSPARENT_PIXEL, GREEN, TRANSPARENT_PIXEL, BLUE });
	check_frame_image(animated_image, 2, { TRANSPARENT_PIXEL, GREEN, TRANSPARENT_PIXEL, BLUE });
}

TEST_CASE("[AnimatedImage] REQ-5: A first frame larger than the picture is cut") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
			gif_header(2, 1),
			gif_image(Rect2i(0, 0, 3, 2), { 0, 1, 2, 2, 2, 2 }),
			gif_end(),
	}));
	REQUIRE(animated_image.is_valid());
	CHECK(animated_image->get_size() == Vector2i(2, 1));
	check_frame_image(animated_image, 0, { RED, GREEN });
}

TEST_CASE("[AnimatedImage] REQ-5: Replace and draw over") {
	const Ref<Image> canvas = Image::create_empty(4, 1, false, Image::FORMAT_RGBA8);
	canvas->fill_rect(Rect2i(0, 0, 3, 1), Color(1, 0, 0, 1)); // The last pixel stays transparent.
	const Vector<uint8_t> rgba = {
		0,
		0,
		255,
		255, // Solid.
		0,
		0,
		255,
		51, // 20 %.
		0,
		255,
		0,
		0, // Transparent.
		0,
		0,
		255,
		51, // 20 %.
	};
	AnimatedImageFrame frame;
	frame.rect = Rect2i(0, 0, 4, 1);

	SUBCASE("Replace") {
		frame.blend = AnimatedImageFrame::BLEND_REPLACE;
		AnimatedImage::draw_frame(frame, rgba, canvas);
		CHECK(canvas->get_data() == rgba);
	}

	SUBCASE("Draw over") {
		frame.blend = AnimatedImageFrame::BLEND_OVER;
		AnimatedImage::draw_frame(frame, rgba, canvas);
		CHECK(gif_get_pixel(canvas->get_data(), 0) == BLUE);
		CHECK(gif_get_pixel(canvas->get_data(), 1) == 0xCC0033FF); // 80 % red, 20 % blue.
		CHECK(gif_get_pixel(canvas->get_data(), 2) == RED);
		CHECK(gif_get_pixel(canvas->get_data(), 3) == 0x0000FF33); // Nothing below it.
	}

	SUBCASE("Draw over a half transparent pixel") {
		canvas->fill(Color(0, 0, 0, 0));
		AnimatedImageFrame below;
		below.rect = Rect2i(0, 0, 1, 1);
		AnimatedImage::draw_frame(below, { 255, 0, 0, 51 }, canvas);
		frame.rect = Rect2i(0, 0, 1, 1);
		frame.blend = AnimatedImageFrame::BLEND_OVER;
		AnimatedImage::draw_frame(frame, { 0, 0, 255, 51 }, canvas);
		// Alpha 0.2 + 0.2 * 0.8 = 0.36, red 0.16 / 0.36, blue 0.2 / 0.36.
		CHECK(gif_get_pixel(canvas->get_data(), 0) == 0x71008E5C);
	}
}

TEST_CASE("[AnimatedImage] REQ-15: One frame as a still picture") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_two_pixels(3));
	REQUIRE(animated_image.is_valid());

	// Forward, the same again, backward and with a jump.
	check_frame_image(animated_image, 0, { RED, RED });
	check_frame_image(animated_image, 2, { BLUE, RED });
	check_frame_image(animated_image, 2, { BLUE, RED });
	check_frame_image(animated_image, 1, { RED, GREEN });
	check_frame_image(animated_image, 0, { RED, RED });

	// A picture that was taken out is my own.
	const Ref<Image> first = animated_image->get_frame_image(0);
	const Ref<Image> second = animated_image->get_frame_image(1);
	REQUIRE(first.is_valid());
	REQUIRE(second.is_valid());
	CHECK(gif_get_pixel(first->get_data(), 1) == RED);
	second->fill(Color(1, 1, 1, 1));
	check_frame_image(animated_image, 1, { RED, GREEN });
	check_frame_image(animated_image, 2, { BLUE, RED });
}

TEST_CASE("[AnimatedImage] Several players read one file") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_three_frames());
	REQUIRE(animated_image.is_valid());
	AnimatedImage::Cursor left;
	AnimatedImage::Cursor right;
	REQUIRE(animated_image->read_next_frame(left) == OK);
	REQUIRE(animated_image->read_next_frame(left) == OK);
	REQUIRE(animated_image->read_next_frame(right) == OK);
	CHECK(left.frame == 1);
	CHECK(right.frame == 0);
	CHECK(gif_get_pixel(left.canvas->get_data(), 0) == GREEN);
	CHECK(gif_get_pixel(right.canvas->get_data(), 0) == RED);

	// After the last frame it starts again.
	REQUIRE(animated_image->read_next_frame(left) == OK);
	CHECK(left.frame == 2);
	REQUIRE(animated_image->read_next_frame(left) == OK);
	CHECK(left.frame == 0);
	CHECK(gif_get_pixel(left.canvas->get_data(), 0) == RED);
}

TEST_CASE("[AnimatedImage] A second play starts with an empty picture") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
			gif_header(2, 1),
			gif_image(Rect2i(0, 0, 1, 1), { 0 }),
			gif_image(Rect2i(1, 0, 1, 1), { 1 }),
			gif_end(),
	}));
	REQUIRE(animated_image.is_valid());
	AnimatedImage::Cursor cursor;
	for (int i = 0; i < 3; i++) {
		REQUIRE(animated_image->read_next_frame(cursor) == OK);
	}
	CHECK(cursor.frame == 0);
	CHECK(gif_get_pixel(cursor.canvas->get_data(), 0) == RED);
	CHECK(gif_get_pixel(cursor.canvas->get_data(), 1) == TRANSPARENT_PIXEL);
}

TEST_CASE("[AnimatedImage] REQ-17: Setting the data") {
	const PackedByteArray data = gif_three_frames();
	const Array once = { {} };
	Ref<AnimatedImage> animated_image;
	animated_image.instantiate();
	SIGNAL_WATCH(animated_image.ptr(), "changed");

	animated_image->set_data(data);
	SIGNAL_CHECK("changed", once);
	CHECK(animated_image->get_frame_count() == 3);
	check_frame_image(animated_image, 1, { GREEN });

	{
		// The old content stays.
		MessageRecorder messages;
		animated_image->set_data({ 'h', 'e', 'l', 'l', 'o' });
		animated_image->set_data(gif_header(1, 1));
		SIGNAL_CHECK_FALSE("changed");
		REQUIRE(messages.errors.size() == 2);
		CHECK(messages.errors[0] == NOT_A_PICTURE);
		CHECK(messages.errors[1] == NOT_A_PICTURE);
		CHECK(animated_image->get_data() == data);
		CHECK(animated_image->get_frame_count() == 3);
		CHECK(animated_image->get_length() == doctest::Approx(0.6f));
		check_frame_image(animated_image, 2, { BLUE });
	}

	// Other pictures of the same size: nothing of the old ones is left.
	animated_image->set_data(gif_join({ gif_header(1, 1), gif_image(Rect2i(0, 0, 1, 1), { 3 }), gif_end() }));
	SIGNAL_CHECK("changed", once);
	CHECK(animated_image->get_frame_count() == 1);
	check_frame_image(animated_image, 0, { WHITE });

	{
		MessageRecorder messages;
		animated_image->set_data(PackedByteArray());
		SIGNAL_CHECK("changed", once);
		CHECK(messages.errors.is_empty());
		check_is_empty(animated_image);
	}
	SIGNAL_UNWATCH(animated_image.ptr(), "changed");
}

TEST_CASE("[AnimatedImage] Only the data is saved, a copy reads it again") {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_three_frames());
	REQUIRE(animated_image.is_valid());
	const Ref<AnimatedImage> copy = animated_image->duplicate();
	REQUIRE(copy.is_valid());
	CHECK(copy->get_data() == animated_image->get_data());
	CHECK(copy->get_frame_count() == 3);
	check_frame_image(copy, 2, { BLUE });
}

TEST_CASE("[AnimatedImage] REQ-17: Empty and broken bytes give one error") {
	const PackedByteArray data = gif_three_frames();
	const PackedByteArray broken_files[] = {
		PackedByteArray(),
		{ 'h', 'e', 'l', 'l', 'o' },
		{ 0xFF, 0xD8, 0xFF, 0xE0 }, // The start of a JPEG file.
		gif_header(1, 1),
		data.slice(0, 40), // Cut off in the first frame.
	};
	for (const PackedByteArray &broken : broken_files) {
		MessageRecorder messages;
		CHECK(AnimatedImage::load_from_buffer(broken).is_null());
		CHECK(messages.warnings.is_empty());
		REQUIRE(messages.errors.size() == 1);
		CHECK(messages.errors[0] == NOT_A_PICTURE);
	}
}

TEST_CASE("[AnimatedImage] REQ-18: A cut off file plays its good frames") {
	const PackedByteArray data = gif_three_frames();
	MessageRecorder messages;
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(data.slice(0, data.size() - 2));
	REQUIRE(animated_image.is_valid());
	CHECK(animated_image->get_frame_count() == 2);
	CHECK(animated_image->get_length() == doctest::Approx(0.3f));
	check_frame_image(animated_image, 1, { GREEN });
	CHECK(messages.errors.is_empty());
	REQUIRE(messages.warnings.size() == 1);
	CHECK(messages.warnings[0] == "AnimatedImage: the data is cut off after frame 2. The first 2 frames are used.");
}

TEST_CASE("[AnimatedImage] REQ-19: A giant picture is refused") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	MessageRecorder messages;
	CHECK(AnimatedImage::load_from_buffer(gif_join({ gif_header(30000, 30000), image, gif_end() })).is_null());
	REQUIRE(messages.errors.size() == 1);
	CHECK(messages.errors[0] == "AnimatedImage: the picture has 30000 x 30000 px. At most 4096 x 4096 px are possible.");
	CHECK(messages.warnings.is_empty());

	CHECK(AnimatedImage::load_from_buffer(gif_join({ gif_header(4096, 1), image, gif_end() })).is_valid());
	CHECK(messages.errors.size() == 1);
}

// The PNG pictures store their pixels unpacked, so the colors can be read in the tests.

static void png_push_u32(PackedByteArray &r_bytes, uint32_t p_value) {
	for (int shift = 24; shift >= 0; shift -= 8) {
		r_bytes.push_back(uint8_t(p_value >> shift));
	}
}

static PackedByteArray png_chunk(const char *p_type, const PackedByteArray &p_bytes) {
	PackedByteArray chunk;
	png_push_u32(chunk, uint32_t(p_bytes.size()));
	for (int i = 0; i < 4; i++) {
		chunk.push_back(uint8_t(p_type[i]));
	}
	chunk.append_array(p_bytes);

	uint32_t checksum = 0xFFFFFFFF;
	for (int64_t i = 4; i < chunk.size(); i++) {
		checksum ^= chunk[i];
		for (int bit = 0; bit < 8; bit++) {
			checksum = (checksum >> 1) ^ ((checksum & 1) != 0 ? 0xEDB88320 : 0);
		}
	}
	png_push_u32(chunk, ~checksum);
	return chunk;
}

// Signature and header chunk: 33 bytes. Color type 6 is RGBA.
static PackedByteArray png_header(uint32_t p_width, uint32_t p_height, int p_color_type = 6, int p_bit_depth = 8, bool p_interlaced = false) {
	PackedByteArray bytes;
	png_push_u32(bytes, p_width);
	png_push_u32(bytes, p_height);
	bytes.append_array(PackedByteArray({ uint8_t(p_bit_depth), uint8_t(p_color_type), 0, 0, uint8_t(p_interlaced ? 1 : 0) }));
	PackedByteArray data = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	data.append_array(png_chunk("IHDR", bytes));
	return data;
}

static PackedByteArray png_end() {
	return png_chunk("IEND", PackedByteArray());
}

static PackedByteArray png_animation(uint32_t p_frames, uint32_t p_plays = 0) {
	PackedByteArray bytes;
	png_push_u32(bytes, p_frames);
	png_push_u32(bytes, p_plays);
	return png_chunk("acTL", bytes);
}

static PackedByteArray png_control(uint32_t p_sequence, const Rect2i &p_rect, int p_numerator = 1, int p_denominator = 10, int p_disposal = 0, int p_blend = 0) {
	PackedByteArray bytes;
	png_push_u32(bytes, p_sequence);
	png_push_u32(bytes, uint32_t(p_rect.size.x));
	png_push_u32(bytes, uint32_t(p_rect.size.y));
	png_push_u32(bytes, uint32_t(p_rect.position.x));
	png_push_u32(bytes, uint32_t(p_rect.position.y));
	png_push_u32(bytes, (uint32_t(p_numerator) << 16) | uint32_t(p_denominator));
	bytes.push_back(uint8_t(p_disposal));
	bytes.push_back(uint8_t(p_blend));
	return png_chunk("fcTL", bytes);
}

// Puts the rows into one unpacked zlib block. Every row starts with its filter, 0 is none.
static PackedByteArray png_pack(const PackedByteArray &p_rows) {
	const uint16_t length = uint16_t(p_rows.size());
	PackedByteArray packed = { 0x78, 0x01, 1, uint8_t(length & 0xFF), uint8_t(length >> 8), uint8_t(~length & 0xFF), uint8_t((~length >> 8) & 0xFF) };
	packed.append_array(p_rows);
	uint32_t a = 1;
	uint32_t b = 0;
	for (const uint8_t byte : p_rows) {
		a = (a + byte) % 65521;
		b = (b + a) % 65521;
	}
	png_push_u32(packed, (b << 16) | a);
	return packed;
}

static PackedByteArray png_pack_colors(int p_width, const Vector<uint32_t> &p_colors) {
	PackedByteArray rows;
	for (int i = 0; i < p_colors.size(); i++) {
		if (i % p_width == 0) {
			rows.push_back(0);
		}
		png_push_u32(rows, p_colors[i]);
	}
	return png_pack(rows);
}

static PackedByteArray png_data(int p_width, const Vector<uint32_t> &p_colors) {
	return png_chunk("IDAT", png_pack_colors(p_width, p_colors));
}

static PackedByteArray png_frame_bytes(uint32_t p_sequence, const PackedByteArray &p_packed) {
	PackedByteArray bytes;
	png_push_u32(bytes, p_sequence);
	bytes.append_array(p_packed);
	return png_chunk("fdAT", bytes);
}

static PackedByteArray png_frame_data(uint32_t p_sequence, int p_width, const Vector<uint32_t> &p_colors) {
	return png_frame_bytes(p_sequence, png_pack_colors(p_width, p_colors));
}

// Three frames of one pixel: red 100 ms, green 200 ms, blue 300 ms.
static PackedByteArray png_three_frames() {
	const Rect2i pixel(0, 0, 1, 1);
	return gif_join({
			png_header(1, 1),
			png_animation(3, 2),
			png_control(0, pixel, 1, 10),
			png_data(1, { RED }),
			png_control(1, pixel, 2, 10),
			png_frame_data(2, 1, { GREEN }),
			png_control(3, pixel, 3, 10),
			png_frame_data(4, 1, { BLUE }),
			png_end(),
	});
}

struct PNGResult {
	Error error = FAILED;
	LocalVector<AnimatedImageFrame> frames;
	Vector2i size;
	uint32_t loop_count = 77;

	explicit PNGResult(const PackedByteArray &p_data) {
		error = AnimatedImagePNGReader::read_frames(p_data, frames, size, loop_count);
	}
};

static void png_check_picture(const PackedByteArray &p_data, int p_frame, const Vector<uint32_t> &p_expected) {
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(p_data);
	REQUIRE(animated_image.is_valid());
	check_frame_image(animated_image, p_frame, p_expected);
}

TEST_CASE("[AnimatedImage][PNG] The first eight bytes decide whether it is a PNG") {
	const PackedByteArray png = png_header(1, 1);
	const PackedByteArray gif = gif_header(1, 1);
	CHECK(AnimatedImagePNGReader::is_png(png.ptr(), 8));
	CHECK_FALSE(AnimatedImagePNGReader::is_png(png.ptr(), 7));
	CHECK_FALSE(AnimatedImagePNGReader::is_png(gif.ptr(), gif.size()));
	CHECK_FALSE(AnimatedImagePNGReader::is_png(nullptr, 0));
}

TEST_CASE("[AnimatedImage][PNG] REQ-3: A still PNG has one frame") {
	const PackedByteArray packed = png_pack_colors(2, { RED, GREEN });
	const PackedByteArray data = gif_join({
			png_header(2, 1),
			png_chunk("IDAT", packed.slice(0, 5)), // The pixels can lie in several chunks.
			png_chunk("IDAT", packed.slice(5)),
			png_end(),
	});
	const PNGResult result(data);
	CHECK(result.error == OK);
	CHECK(result.size == Vector2i(2, 1));
	CHECK(result.loop_count == 1);
	REQUIRE(result.frames.size() == 1);
	CHECK(result.frames[0].position == 33);
	CHECK(result.frames[0].byte_size == uint32_t(packed.size()) + 24);
	CHECK(result.frames[0].rect == Rect2i(0, 0, 2, 1));
	CHECK(result.frames[0].duration == doctest::Approx(0.1f));
	png_check_picture(data, 0, { RED, GREEN });

	// One announced frame is no animation.
	const PNGResult one_frame(gif_join({ png_header(1, 1), png_animation(1), png_control(0, Rect2i(0, 0, 1, 1)), png_data(1, { RED }), png_end() }));
	CHECK(one_frame.error == OK);
	CHECK(one_frame.frames.size() == 1);
	CHECK(one_frame.loop_count == 1);
}

TEST_CASE("[AnimatedImage][PNG] REQ-2: Size, place, time and plays of an animated PNG") {
	const PackedByteArray data = gif_join({
			png_header(3, 2),
			png_animation(2, 4),
			png_control(0, Rect2i(0, 0, 3, 2), 1, 4, 1, 0),
			png_data(3, { RED, RED, RED, RED, RED, RED }),
			png_control(1, Rect2i(1, 1, 2, 1), 3, 2, 2, 1),
			png_frame_data(2, 2, { GREEN, BLUE }),
			png_end(),
	});
	const PNGResult result(data);
	CHECK(result.error == OK);
	CHECK(result.size == Vector2i(3, 2));
	CHECK(result.loop_count == 4);
	REQUIRE(result.frames.size() == 2);

	const AnimatedImageFrame &first = result.frames[0];
	CHECK(first.position == 53); // Behind the header with 33 bytes and the animation control with 20.
	CHECK(first.rect == Rect2i(0, 0, 3, 2));
	CHECK(first.duration == doctest::Approx(0.25f));
	CHECK(int(first.disposal) == int(AnimatedImageFrame::DISPOSAL_CLEAR));
	CHECK(int(first.blend) == int(AnimatedImageFrame::BLEND_REPLACE));

	const AnimatedImageFrame &second = result.frames[1];
	CHECK(second.position == first.position + first.byte_size);
	CHECK(int64_t(second.position) + second.byte_size == data.size() - 12);
	CHECK(second.rect == Rect2i(1, 1, 2, 1));
	CHECK(second.duration == doctest::Approx(1.5f));
	CHECK(int(second.disposal) == int(AnimatedImageFrame::DISPOSAL_RESTORE));
	CHECK(int(second.blend) == int(AnimatedImageFrame::BLEND_OVER));

	CHECK(PNGResult(gif_join({ png_header(1, 1), png_animation(2, 0), png_control(0, Rect2i(0, 0, 1, 1)), png_data(1, { RED }), png_control(1, Rect2i(0, 0, 1, 1)), png_frame_data(2, 1, { RED }), png_end() })).loop_count == 0);
}

TEST_CASE("[AnimatedImage][PNG] REQ-2: The first picture is not part of the animation") {
	const Rect2i pixel(0, 0, 1, 1);
	const PackedByteArray packed = png_pack_colors(1, { BLUE });
	const PackedByteArray data = gif_join({
			png_header(1, 1),
			png_animation(2),
			png_data(1, { WHITE }),
			png_control(0, pixel),
			png_frame_data(1, 1, { GREEN }),
			png_control(2, pixel),
			png_frame_bytes(3, packed.slice(0, 4)), // The pixels can lie in several chunks.
			png_frame_bytes(4, packed.slice(4)),
			png_end(),
	});
	const PNGResult result(data);
	CHECK(result.error == OK);
	CHECK(result.frames.size() == 2);
	png_check_picture(data, 0, { GREEN });
	png_check_picture(data, 1, { BLUE });
}

TEST_CASE("[AnimatedImage][PNG] REQ-2, REQ-3: Look into a file for an animation") {
	const String path = TestUtils::get_temp_path("animated_image_2061.png");
	const PackedByteArray image = png_data(1, { RED });
	struct Sample {
		PackedByteArray data;
		bool animated = false;
	};
	const Sample samples[] = {
		{ png_three_frames(), true },
		{ gif_join({ png_header(1, 1), png_animation(2), image, png_end() }), true },
		{ gif_join({ png_header(1, 1), image, png_end() }), false },
		{ gif_join({ png_header(1, 1), png_animation(1), image, png_end() }), false },
		{ gif_join({ png_header(1, 1), image, png_animation(2), png_end() }), false }, // Too late.
		{ png_three_frames().slice(0, 45), false }, // Cut off in the animation control.
		{ gif_three_frames(), false },
		{ PackedByteArray(), false },
	};
	for (const Sample &sample : samples) {
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_buffer(sample.data);
		}
		CHECK(AnimatedImagePNGReader::has_animation(path) == sample.animated);
	}
	DirAccess::remove_absolute(path);
	CHECK_FALSE(AnimatedImagePNGReader::has_animation(path));
}

TEST_CASE("[AnimatedImage][PNG] REQ-6: Times") {
	struct Sample {
		int numerator = 0;
		int denominator = 0;
		float seconds = 0.0f;
	};
	const Sample samples[] = {
		{ 1, 4, 0.25f },
		{ 5, 0, 0.05f }, // The denominator 0 counts as 100.
		{ 1, 0, 0.1f },
		{ 0, 10, 0.1f },
		{ 0, 0, 0.1f },
		{ 1, 100, 0.1f }, // 10 ms.
		{ 10, 1000, 0.1f },
		{ 11, 1000, 0.011f },
		{ 65535, 1, 65535.0f },
	};
	for (const Sample &sample : samples) {
		const PNGResult result(gif_join({
				png_header(1, 1),
				png_animation(2),
				png_control(0, Rect2i(0, 0, 1, 1), sample.numerator, sample.denominator),
				png_data(1, { RED }),
				png_control(1, Rect2i(0, 0, 1, 1)),
				png_frame_data(2, 1, { RED }),
				png_end(),
		}));
		REQUIRE(result.frames.size() == 2);
		CHECK(result.frames[0].duration == doctest::Approx(sample.seconds));
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-5: Offsets, disposal and blend") {
	// Red everywhere, then two pixels on the right, then one pixel on the left.
	auto make = [](int p_disposal, int p_blend) {
		return gif_join({
				png_header(3, 1),
				png_animation(3),
				png_control(0, Rect2i(0, 0, 3, 1)),
				png_data(3, { RED, RED, RED }),
				png_control(1, Rect2i(1, 0, 2, 1), 1, 10, p_disposal, p_blend),
				png_frame_data(2, 2, { 0x0000FF33, TRANSPARENT_PIXEL }), // Blue with 20 %.
				png_control(3, Rect2i(0, 0, 1, 1)),
				png_frame_data(4, 1, { GREEN }),
				png_end(),
		});
	};

	SUBCASE("Replace, it stays") {
		png_check_picture(make(0, 0), 1, { RED, 0x0000FF33, TRANSPARENT_PIXEL });
		png_check_picture(make(0, 0), 2, { GREEN, 0x0000FF33, TRANSPARENT_PIXEL });
	}

	SUBCASE("Draw over, it stays") {
		png_check_picture(make(0, 1), 1, { RED, 0xCC0033FF, RED });
		png_check_picture(make(0, 1), 2, { GREEN, 0xCC0033FF, RED });
	}

	SUBCASE("It is cleared") {
		png_check_picture(make(1, 1), 1, { RED, 0xCC0033FF, RED });
		png_check_picture(make(1, 1), 2, { GREEN, TRANSPARENT_PIXEL, TRANSPARENT_PIXEL });
	}

	SUBCASE("The picture before it comes back") {
		png_check_picture(make(2, 0), 1, { RED, 0x0000FF33, TRANSPARENT_PIXEL });
		png_check_picture(make(2, 0), 2, { GREEN, RED, RED });
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-5: Kinds of pixels") {
	SUBCASE("Colors from a palette, also in later frames") {
		const PackedByteArray data = gif_join({
				png_header(3, 1, 3),
				png_animation(2),
				png_chunk("PLTE", { 255, 0, 0, 0, 255, 0, 0, 0, 255 }),
				png_chunk("tRNS", { 255, 0 }), // The second color is transparent.
				png_control(0, Rect2i(0, 0, 3, 1)),
				png_chunk("IDAT", png_pack({ 0, 0, 2, 0 })),
				png_control(1, Rect2i(1, 0, 2, 1), 1, 10, 0, 1),
				png_frame_bytes(2, png_pack({ 0, 1, 2 })),
				png_end(),
		});
		png_check_picture(data, 0, { RED, BLUE, RED });
		png_check_picture(data, 1, { RED, BLUE, BLUE });
	}

	SUBCASE("Black and white with 1 bit") {
		png_check_picture(gif_join({ png_header(3, 1, 0, 1), png_chunk("IDAT", png_pack({ 0, 0xA0 })), png_end() }), 0, { WHITE, 0x000000FF, WHITE });
	}

	SUBCASE("RGB without alpha") {
		png_check_picture(gif_join({ png_header(2, 1, 2), png_chunk("IDAT", png_pack({ 0, 10, 20, 30, 40, 50, 60 })), png_end() }), 0, { 0x0A141EFF, 0x28323CFF });
	}

	SUBCASE("RGB with 16 bits") {
		png_check_picture(gif_join({ png_header(1, 1, 2, 16), png_chunk("IDAT", png_pack({ 0, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF })), png_end() }), 0, { 0xFF00FFFF });
	}

	SUBCASE("Interlaced") {
		// 3 x 3 gray pixels with the values 10 to 90. Passes: (0, 0) | (2, 0) | row 2: 0, 2 | column 1: row 0, row 2 | row 1.
		const PackedByteArray rows = { 0, 10, 0, 30, 0, 70, 90, 0, 20, 0, 80, 0, 40, 50, 60 };
		png_check_picture(gif_join({ png_header(3, 3, 0, 8, true), png_chunk("IDAT", png_pack(rows)), png_end() }), 0, { 0x0A0A0AFF, 0x141414FF, 0x1E1E1EFF, 0x282828FF, 0x323232FF, 0x3C3C3CFF, 0x464646FF, 0x505050FF, 0x5A5A5AFF });
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-17: Empty and broken files have no frame") {
	const Rect2i pixel(0, 0, 1, 1);
	const PackedByteArray image = png_data(1, { RED });
	PackedByteArray wrong_checksum = image;
	wrong_checksum.set(wrong_checksum.size() - 1, uint8_t(~wrong_checksum[wrong_checksum.size() - 1]));

	const PackedByteArray broken_files[] = {
		PackedByteArray(),
		png_header(1, 1).slice(0, 8),
		png_header(1, 1),
		gif_join({ png_header(1, 1), png_end() }),
		gif_join({ png_header(0, 1), image, png_end() }),
		gif_join({ png_header(1, 1, 5), image, png_end() }), // A color type that does not exist.
		gif_join({ png_header(1, 1, 6, 4), image, png_end() }), // RGBA has 8 or 16 bits.
		gif_join({ png_header(1, 1, 3), image, png_end() }), // No palette.
		gif_join({ png_header(1, 1), wrong_checksum, png_end() }),
		gif_join({ png_header(1, 1), png_animation(2), png_control(1, pixel), image, png_end() }), // Starts with number 1.
		gif_join({ png_header(2, 1), png_animation(2), png_control(0, pixel), png_data(2, { RED, RED }), png_end() }), // Not the whole picture.
		gif_join({ png_header(1, 1), png_animation(2), png_control(0, pixel, 1, 10, 3), image, png_end() }),
		gif_join({ png_header(1, 1), png_animation(2), png_control(0, pixel, 1, 10, 0, 2), image, png_end() }),
		gif_join({ png_header(1, 1), png_animation(2), png_control(0, pixel), png_frame_data(1, 1, { RED }), png_end() }), // No first picture.
	};
	for (const PackedByteArray &data : broken_files) {
		const PNGResult result(data);
		CHECK(result.error == ERR_FILE_CORRUPT);
		CHECK(result.frames.is_empty());

		MessageRecorder messages;
		CHECK(AnimatedImage::load_from_buffer(data).is_null());
		CHECK(messages.warnings.is_empty());
		REQUIRE(messages.errors.size() == 1);
		CHECK(messages.errors[0] == NOT_A_PICTURE);
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-17, REQ-18: Broken files keep the good frames") {
	const PackedByteArray data = png_three_frames();
	const PNGResult whole(data);
	REQUIRE(whole.error == OK);
	REQUIRE(whole.frames.size() == 3);

	SUBCASE("Cut off at every byte") {
		for (int64_t length = 0; length < data.size(); length++) {
			const PNGResult result(data.slice(0, length));
			uint32_t good_frames = 0;
			for (const AnimatedImageFrame &frame : whole.frames) {
				if (int64_t(frame.position) + frame.byte_size <= length) {
					good_frames++;
				}
			}
			CHECK(result.frames.size() == good_frames);
			CHECK(result.error == (good_frames == 3 ? OK : (good_frames == 0 ? ERR_FILE_CORRUPT : ERR_FILE_EOF)));
		}
	}

	SUBCASE("A wrong byte in the pixels of frame 3") {
		PackedByteArray broken = data;
		const int64_t position = int64_t(whole.frames[2].position) + whole.frames[2].byte_size - 10;
		broken.set(position, uint8_t(~broken[position]));

		MessageRecorder messages;
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(broken);
		REQUIRE(animated_image.is_valid());
		CHECK(animated_image->get_frame_count() == 2);
		check_frame_image(animated_image, 1, { GREEN });
		CHECK(messages.errors.is_empty());
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0] == "AnimatedImage: the data is cut off after frame 2. The first 2 frames are used.");
	}

	SUBCASE("A still PNG that ends behind its pixels") {
		png_check_picture(gif_join({ png_header(2, 1), png_data(2, { RED, GREEN }) }), 0, { RED, GREEN });
	}

	SUBCASE("The part of frame 2 is not inside the picture") {
		struct Sample {
			Rect2i rect;
			PackedByteArray packed;
		};
		const Sample samples[] = {
			{ Rect2i(1, 0, 1, 1), png_pack_colors(1, { RED }) },
			{ Rect2i(0, 1, 1, 1), png_pack_colors(1, { RED }) },
			{ Rect2i(0, 0, 2, 1), png_pack_colors(2, { RED, RED }) }, // Larger than the picture.
			{ Rect2i(0, 0, 1, 2), png_pack_colors(1, { RED, RED }) },
			{ Rect2i(0, 0, 0, 1), png_pack({}) },
			{ Rect2i(0, 0, 1, 0), png_pack({}) },
			{ Rect2i(-1, 0, 2, 1), png_pack_colors(2, { RED, RED }) }, // 0xFFFFFFFF + 2 is 1 in 32 bits.
			{ Rect2i(0, -1, 1, 2), png_pack_colors(1, { RED, RED }) },
		};
		for (const Sample &sample : samples) {
			const PNGResult result(gif_join({
					png_header(1, 1),
					png_animation(2),
					png_control(0, Rect2i(0, 0, 1, 1)),
					png_data(1, { RED }),
					png_control(1, sample.rect),
					png_frame_bytes(2, sample.packed),
					png_end(),
			}));
			CHECK(result.error == ERR_FILE_EOF);
			CHECK(result.frames.size() == 1);
		}
	}

	SUBCASE("Fewer frames than announced") {
		const PNGResult result(gif_join({ png_header(1, 1), png_animation(5), png_control(0, Rect2i(0, 0, 1, 1)), png_data(1, { RED }), png_end() }));
		CHECK(result.error == ERR_FILE_EOF);
		CHECK(result.frames.size() == 1);
	}

	SUBCASE("A wrong sequence number in frame 2") {
		const Rect2i pixel(0, 0, 1, 1);
		const PNGResult result(gif_join({ png_header(1, 1), png_animation(2), png_control(0, pixel), png_data(1, { RED }), png_control(1, pixel), png_frame_data(3, 1, { RED }), png_end() }));
		CHECK(result.error == ERR_FILE_EOF);
		CHECK(result.frames.size() == 1);
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-19: Giant pictures are refused") {
	const PackedByteArray image = png_data(1, { RED });
	const PNGResult giant(gif_join({ png_header(30000, 30000), image, png_end() }));
	CHECK(giant.error == ERR_OUT_OF_MEMORY);
	CHECK(giant.frames.is_empty());
	CHECK(giant.size == Vector2i(30000, 30000)); // For the message.

	// The limit, black pixels with 1 bit.
	PackedByteArray one_row;
	one_row.resize_initialized(1 + 4096 / 8);
	CHECK(PNGResult(gif_join({ png_header(4096, 1, 0, 1), png_chunk("IDAT", png_pack(one_row)), png_end() })).error == OK);
	PackedByteArray one_column;
	one_column.resize_initialized(4096 * 2);
	CHECK(PNGResult(gif_join({ png_header(1, 4096, 0, 1), png_chunk("IDAT", png_pack(one_column)), png_end() })).error == OK);
	CHECK(PNGResult(gif_join({ png_header(4097, 1), image, png_end() })).error == ERR_OUT_OF_MEMORY);
	CHECK(PNGResult(gif_join({ png_header(1, 4097), image, png_end() })).error == ERR_OUT_OF_MEMORY);
	CHECK(PNGResult(gif_join({ png_header(0x80000000, 1), image, png_end() })).error == ERR_FILE_CORRUPT); // Not allowed in a PNG.

	MessageRecorder messages;
	CHECK(AnimatedImage::load_from_buffer(gif_join({ png_header(30000, 30000), image, png_end() })).is_null());
	REQUIRE(messages.errors.size() == 1);
	CHECK(messages.errors[0] == "AnimatedImage: the picture has 30000 x 30000 px. At most 4096 x 4096 px are possible.");
}

TEST_CASE("[AnimatedImage][PNG] A frame that does not fit the file gives no pixels") {
	const PackedByteArray data = png_three_frames();
	const PNGResult result(data);
	REQUIRE(result.frames.size() == 3);
	Vector<uint8_t> rgba;

	AnimatedImageFrame outside = result.frames[2];
	outside.position = uint32_t(data.size());
	CHECK(AnimatedImagePNGReader::read_frame_pixels(data, outside, rgba) == ERR_FILE_CORRUPT);

	AnimatedImageFrame other_size = result.frames[1];
	other_size.rect = Rect2i(0, 0, 2, 2);
	CHECK(AnimatedImagePNGReader::read_frame_pixels(data, other_size, rgba) == ERR_FILE_CORRUPT);

	other_size.rect = Rect2i(0, 0, 30000, 30000);
	CHECK(AnimatedImagePNGReader::read_frame_pixels(data, other_size, rgba) == ERR_OUT_OF_MEMORY);

	CHECK(AnimatedImagePNGReader::read_frame_pixels(PackedByteArray(), result.frames[0], rgba) == ERR_FILE_CORRUPT);
	CHECK(rgba.is_empty());
}

TEST_CASE("[AnimatedImage][PNG] REQ-17, REQ-18: Pixels that cannot be unpacked") {
	// The checksums of the chunks are right, the pixels in them are not. The picture has one RGBA pixel.
	const PackedByteArray good = png_pack_colors(1, { GREEN });
	PackedByteArray wrong_pixel = good;
	wrong_pixel.set(8, uint8_t(~wrong_pixel[8])); // Only the checksum of the packed pixels shows it.

	const PackedByteArray broken_pixels[] = {
		PackedByteArray(),
		{ 1, 2, 3, 4 },
		good.slice(0, good.size() - 1), // Cut off.
		wrong_pixel,
		png_pack({ 0, 0, 255, 0 }), // One byte is missing.
		png_pack({ 5, 0, 255, 0, 255 }), // A filter that does not exist.
	};
	const Rect2i pixel(0, 0, 1, 1);
	for (const PackedByteArray &packed : broken_pixels) {
		{
			// The first frame: loading fails.
			MessageRecorder messages;
			CHECK(AnimatedImage::load_from_buffer(gif_join({ png_header(1, 1), png_chunk("IDAT", packed), png_end() })).is_null());
			CHECK(messages.warnings.is_empty());
			REQUIRE(messages.errors.size() == 1);
			CHECK(messages.errors[0] == NOT_A_PICTURE);
		}
		{
			// A later frame: the good ones stay.
			MessageRecorder messages;
			const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({
					png_header(1, 1),
					png_animation(2),
					png_control(0, pixel),
					png_data(1, { RED }),
					png_control(1, pixel),
					png_frame_bytes(2, packed),
					png_end(),
			}));
			REQUIRE(animated_image.is_valid());
			CHECK(animated_image->get_frame_count() == 1);
			CHECK(animated_image->get_length() == doctest::Approx(0.1f));
			check_frame_image(animated_image, 0, { RED });
			CHECK(messages.errors.is_empty());
			REQUIRE(messages.warnings.size() == 1);
			CHECK(messages.warnings[0] == "AnimatedImage: the data is cut off after frame 1. The first 1 frames are used.");
		}
	}

	// An interlaced picture without its last row.
	const PackedByteArray rows = { 0, 10, 0, 30, 0, 70, 90, 0, 20, 0, 80 };
	CHECK(PNGResult(gif_join({ png_header(3, 3, 0, 8, true), png_chunk("IDAT", png_pack(rows)), png_end() })).error == ERR_FILE_CORRUPT);
}

TEST_CASE("[AnimatedImage][PNG] REQ-5, REQ-18: More than the pixels of a frame") {
	// The picture has one green RGBA pixel, and something behind it that is left out without a message.
	PackedByteArray bytes_behind = png_pack_colors(1, { GREEN });
	bytes_behind.append_array({ 1, 2, 3 });
	const PackedByteArray too_much = png_pack({ 0, 0, 255, 0, 255, 0, 7, 7, 7, 7 }); // A second row.

	struct Sample {
		PackedByteArray first; // The packed pixels in one or two chunks.
		PackedByteArray second;
	};
	const Sample samples[] = {
		{ bytes_behind, PackedByteArray() },
		{ png_pack({ 0, 0, 255, 0, 255, 0 }), PackedByteArray() }, // One byte too much.
		{ too_much, PackedByteArray() },
		{ too_much.slice(0, 9), too_much.slice(9) }, // The pixel goes on in the second chunk.
		{ too_much.slice(0, 12), too_much.slice(12) }, // Only the rest is in the second chunk.
		{ too_much.slice(0, 14), too_much.slice(14) }, // The rest begins in the first chunk.
	};
	const Rect2i pixel(0, 0, 1, 1);
	for (const Sample &sample : samples) {
		Vector<PackedByteArray> still = { png_header(1, 1), png_chunk("IDAT", sample.first) };
		Vector<PackedByteArray> first = { png_header(1, 1), png_animation(2), png_control(0, pixel), png_chunk("IDAT", sample.first) };
		Vector<PackedByteArray> later = { png_header(1, 1), png_animation(3), png_control(0, pixel), png_data(1, { RED }), png_control(1, pixel), png_frame_bytes(2, sample.first) };
		uint32_t sequence = 3;
		if (!sample.second.is_empty()) {
			still.push_back(png_chunk("IDAT", sample.second));
			first.push_back(png_chunk("IDAT", sample.second));
			later.push_back(png_frame_bytes(sequence++, sample.second));
		}
		first.append_array({ png_control(1, pixel), png_frame_data(2, 1, { BLUE }), png_end() });
		later.append_array({ png_control(sequence, pixel), png_frame_data(sequence + 1, 1, { BLUE }), png_end() });
		still.push_back(png_end());

		struct Expected {
			PackedByteArray data;
			Vector<uint32_t> colors;
		};
		const Expected pictures[] = {
			{ gif_join(still), { GREEN } },
			{ gif_join(first), { GREEN, BLUE } },
			{ gif_join(later), { RED, GREEN, BLUE } },
		};
		for (const Expected &picture : pictures) {
			MessageRecorder messages;
			const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(picture.data);
			REQUIRE(animated_image.is_valid());
			REQUIRE(animated_image->get_frame_count() == picture.colors.size());
			AnimatedImage::Cursor cursor;
			for (int play = 0; play < 3; play++) {
				for (const uint32_t color : picture.colors) {
					REQUIRE(animated_image->read_next_frame(cursor) == OK);
					CHECK(gif_get_pixel(cursor.canvas->get_data(), 0) == color);
				}
			}
			CHECK(messages.errors.is_empty());
			CHECK(messages.warnings.is_empty());
		}
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-17: Broken palettes") {
	const PackedByteArray palette = png_chunk("PLTE", { 255, 0, 0 });
	const PackedByteArray image = png_chunk("IDAT", png_pack({ 0, 0 }));
	CHECK(PNGResult(gif_join({ png_header(1, 1, 3), palette, image, png_end() })).error == OK);
	CHECK(PNGResult(gif_join({ png_header(1, 1, 3), png_chunk("PLTE", {}), image, png_end() })).error == ERR_FILE_CORRUPT);
	CHECK(PNGResult(gif_join({ png_header(1, 1, 3), png_chunk("PLTE", { 255, 0, 0, 0 }), image, png_end() })).error == ERR_FILE_CORRUPT);
	CHECK(PNGResult(gif_join({ png_header(1, 1, 3), palette, palette, image, png_end() })).error == ERR_FILE_CORRUPT);
	PackedByteArray too_long;
	too_long.resize_initialized(257 * 3);
	CHECK(PNGResult(gif_join({ png_header(1, 1, 3), png_chunk("PLTE", too_long), image, png_end() })).error == ERR_FILE_CORRUPT);
}

TEST_CASE("[AnimatedImage][PNG] REQ-17: Wrong color chunks do not warn at every frame") {
	struct Sample {
		PackedByteArray data;
		uint32_t color = 0;
	};
	const PackedByteArray palette = png_chunk("PLTE", { 255, 0, 0 });
	const PackedByteArray palette_image = png_chunk("IDAT", png_pack({ 0, 0 }));
	const PackedByteArray gray_image = png_chunk("IDAT", png_pack({ 0, 5 }));
	const PackedByteArray image = png_data(1, { RED });
	const Sample samples[] = {
		{ gif_join({ png_header(1, 1, 3), palette, png_chunk("tRNS", { 0, 0 }), palette_image }), RED }, // More than the palette has.
		{ gif_join({ png_header(1, 1, 3), png_chunk("tRNS", { 0 }), palette, palette_image }), RED }, // In front of the palette.
		{ gif_join({ png_header(1, 1, 0), png_chunk("tRNS", { 5 }), gray_image }), 0x050505FF }, // Too short.
		{ gif_join({ png_header(1, 1, 0), png_chunk("tRNS", { 1, 5 }), gray_image }), 0x05050500 }, // Only the lower 8 bits count.
		{ gif_join({ png_header(1, 1), png_chunk("tRNS", { 0, 0 }), image }), RED }, // Not for RGBA.
		{ gif_join({ png_header(1, 1), png_chunk("PLTE", { 1, 2 }), image }), RED }, // Not used for RGBA.
		{ gif_join({ png_header(1, 1), png_chunk("gAMA", { 0, 0 }), png_chunk("sRGB", { 9 }), image }), RED },
	};
	for (const Sample &sample : samples) {
		MessageRecorder messages;
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(sample.data);
		REQUIRE(animated_image.is_valid());
		AnimatedImage::Cursor cursor;
		for (int i = 0; i < 3; i++) {
			REQUIRE(animated_image->read_next_frame(cursor) == OK);
			CHECK(gif_get_pixel(cursor.canvas->get_data(), 0) == sample.color);
		}
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.is_empty());
	}
}

TEST_CASE("[AnimatedImage][PNG] REQ-17: Chunks that claim a giant length") {
	const String path = TestUtils::get_temp_path("animated_image_2061_length.png");
	const PackedByteArray whole = png_three_frames();
	const uint32_t lengths[] = { 0xFFFFFFFF, 0x7FFFFFFF };
	for (const uint32_t length : lengths) {
		PackedByteArray data = whole.slice(0, 33);
		png_push_u32(data, length);
		// With 32 bits 0xFFFFFFFF + 12 is 11: then the good chunks would follow right behind these bytes.
		data.append_array({ 't', 'E', 'X', 't', 0, 0, 0 });
		data.append_array(whole.slice(33));

		const PNGResult result(data);
		CHECK(result.error == ERR_FILE_CORRUPT);
		CHECK(result.frames.is_empty());

		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_buffer(data);
		}
		CHECK_FALSE(AnimatedImagePNGReader::has_animation(path));
	}
	DirAccess::remove_absolute(path);
}

// Checks the frames of the animation `default`: their number, their times and their first pixels.
static void check_sprite_frames(const Ref<SpriteFrames> &p_sprite_frames, const Vector<float> &p_durations, const Vector<uint32_t> &p_colors) {
	REQUIRE(p_sprite_frames.is_valid());
	CHECK(p_sprite_frames->get_animation_names().size() == 1);
	REQUIRE(p_sprite_frames->has_animation("default"));
	CHECK(p_sprite_frames->get_animation_speed("default") == 1.0);
	REQUIRE(p_sprite_frames->get_frame_count("default") == p_durations.size());
	for (int i = 0; i < p_durations.size(); i++) {
		INFO("Frame ", i);
		CHECK(p_sprite_frames->get_frame_duration("default", i) == doctest::Approx(p_durations[i]));
		const Ref<Texture2D> texture = p_sprite_frames->get_frame_texture("default", i);
		REQUIRE(texture.is_valid());
		CHECK(gif_get_pixel(texture->get_image()->get_data(), 0) == p_colors[i]);
	}
}

static Ref<AnimatedImage> make_wide(const Vector2i &p_size, int p_frames) {
	const PackedByteArray control = gif_control(10);
	Vector<PackedByteArray> parts = { gif_header(p_size.x, p_size.y) };
	for (int i = 0; i < p_frames; i++) {
		parts.push_back(control);
		parts.push_back(gif_image(Rect2i(0, 0, 1, 1), { uint8_t(i % 3) }));
	}
	parts.push_back(gif_end());
	const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join(parts));
	REQUIRE(animated_image.is_valid());
	REQUIRE(animated_image->get_frame_count() == p_frames);
	return animated_image;
}

TEST_CASE("[SceneTree][AnimatedImage] REQ-16: Sprite frames have the frames and times of the file") {
	const PackedByteArray files[] = { gif_three_frames(), png_three_frames() };
	for (const PackedByteArray &data : files) {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(data);
		REQUIRE(animated_image.is_valid());
		check_sprite_frames(animated_image->create_sprite_frames(), { 0.1f, 0.2f, 0.3f }, { RED, GREEN, BLUE });
	}
}

TEST_CASE("[SceneTree][AnimatedImage] REQ-16: Sprite frames loop unless the file plays once") {
	const PackedByteArray image = gif_image(Rect2i(0, 0, 1, 1), { 0 });
	struct Sample {
		PackedByteArray loop;
		int plays;
		bool loops;
	};
	const Sample samples[] = {
		{ PackedByteArray(), 1, false },
		{ gif_loop(1), 2, true },
		{ gif_loop(0), 0, true },
	};
	for (const Sample &sample : samples) {
		const Ref<AnimatedImage> animated_image = AnimatedImage::load_from_buffer(gif_join({ gif_header(1, 1), sample.loop, image, image, gif_end() }));
		REQUIRE(animated_image.is_valid());
		REQUIRE(animated_image->get_loop_count() == sample.plays);
		const Ref<SpriteFrames> sprite_frames = animated_image->create_sprite_frames();
		REQUIRE(sprite_frames.is_valid());
		CHECK(sprite_frames->get_animation_loop_mode("default") == (sample.loops ? SpriteFrames::LOOP_LINEAR : SpriteFrames::LOOP_NONE));
	}
}

TEST_CASE("[SceneTree][AnimatedImage] REQ-16: Sprite frames lie in sheets of at most 4096 x 4096 px") {
	SUBCASE("Row by row") {
		const Ref<SpriteFrames> sprite_frames = make_wide(Vector2i(2048, 1), 3)->create_sprite_frames();
		check_sprite_frames(sprite_frames, { 0.1f, 0.1f, 0.1f }, { RED, GREEN, BLUE });
		const Rect2 regions[] = { Rect2(0, 0, 2048, 1), Rect2(2048, 0, 2048, 1), Rect2(0, 1, 2048, 1) };
		const Ref<AtlasTexture> first = sprite_frames->get_frame_texture("default", 0);
		REQUIRE(first.is_valid());
		CHECK(first->get_atlas()->get_size() == Size2(4096, 2));
		for (int i = 0; i < 3; i++) {
			const Ref<AtlasTexture> frame = sprite_frames->get_frame_texture("default", i);
			REQUIRE(frame.is_valid());
			CHECK(frame->get_region() == regions[i]);
			CHECK(frame->get_atlas() == first->get_atlas());
		}
	}

	SUBCASE("The next sheet") {
		const Ref<SpriteFrames> sprite_frames = make_wide(Vector2i(4096, 2048), 3)->create_sprite_frames();
		REQUIRE(sprite_frames.is_valid());
		REQUIRE(sprite_frames->get_frame_count("default") == 3);
		const Size2 sheet_sizes[] = { Size2(4096, 4096), Size2(4096, 4096), Size2(4096, 2048) };
		for (int i = 0; i < 3; i++) {
			const Ref<AtlasTexture> frame = sprite_frames->get_frame_texture("default", i);
			REQUIRE(frame.is_valid());
			CHECK(frame->get_size() == Size2(4096, 2048));
			CHECK(frame->get_atlas()->get_size() == sheet_sizes[i]);
		}
	}
}

TEST_CASE("[SceneTree][AnimatedImage] REQ-17: No sprite frames of an empty object or of more than 512 MiB") {
	Ref<AnimatedImage> empty;
	empty.instantiate();
	// 9 frames with 64 MiB each.
	const Ref<AnimatedImage> large = make_wide(Vector2i(4096, 4096), 9);
	MessageRecorder messages;
	CHECK(empty->create_sprite_frames().is_null());
	CHECK(messages.errors.size() == 1);
	CHECK(large->create_sprite_frames().is_null());
	REQUIRE(messages.errors.size() == 2);
	CHECK(messages.errors[1].contains("9 frames of 4096 x 4096 px"));
}

#ifdef TOOLS_ENABLED
static void store_file(const String &p_path, const PackedByteArray &p_bytes) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
}

static HashMap<StringName, Variant> get_default_options(const Ref<ResourceImporter> &p_importer) {
	List<ResourceImporter::ImportOption> options;
	p_importer->get_import_options("res://fire.gif", &options);
	HashMap<StringName, Variant> values;
	for (const ResourceImporter::ImportOption &option : options) {
		values[option.option.name] = option.default_value;
	}
	return values;
}

TEST_CASE("[AnimatedImage][Editor] REQ-23: The text of the preview") {
	const Ref<AnimatedImage> gif = AnimatedImage::load_from_buffer(gif_three_frames());
	const Ref<AnimatedImage> png = AnimatedImage::load_from_buffer(gif_join({ png_header(2, 1), png_data(2, { RED, BLUE }), png_end() }));
	REQUIRE(gif.is_valid());
	REQUIRE(png.is_valid());
	CHECK(gif->get_format() == AnimatedImage::FORMAT_GIF);
	CHECK(png->get_format() == AnimatedImage::FORMAT_PNG);
	CHECK(AnimatedImagePreview::get_info_text(gif) == "1x1 GIF\n3 frames, 0.6 s");
	CHECK(AnimatedImagePreview::get_info_text(png).begins_with("2x1 PNG\n1 frame, "));

	Ref<AnimatedImage> empty;
	empty.instantiate();
	CHECK(AnimatedImagePreview::get_info_text(empty).is_empty());
	CHECK(AnimatedImagePreview::get_info_text(Ref<AnimatedImage>()).is_empty());
}

TEST_CASE("[AnimatedImage][Import] REQ-1, REQ-2, REQ-3: The importer that is picked for a file") {
	// The editor adds them when it starts, so only this test has them here.
	ResourceFormatImporter *formats = ResourceFormatImporter::get_singleton();
	REQUIRE(formats);
	Ref<ResourceImporterTexture> still_importer;
	still_importer.instantiate();
	Ref<ResourceImporterAnimatedImageTexture> importer;
	importer.instantiate();
	Ref<ResourceImporterAnimatedSpriteFrames> sprite_frames_importer; // Never picked by itself.
	sprite_frames_importer.instantiate();
	formats->add_importer(sprite_frames_importer);
	formats->add_importer(still_importer);
	formats->add_importer(importer);

	struct Sample {
		const char *name;
		PackedByteArray data;
		const char *importer;
	};
	const Sample samples[] = {
		{ "animated_image_2069.gif", gif_three_frames(), "animated_image_texture" },
		{ "animated_image_2069.GIF", gif_three_frames(), "animated_image_texture" },
		{ "animated_image_2069.apng", png_three_frames(), "animated_image_texture" },
		{ "animated_image_2069.png", png_three_frames(), "animated_image_texture" },
		{ "animated_image_2069.PNG", png_three_frames(), "animated_image_texture" },
		{ "animated_image_2069_still.png", gif_join({ png_header(1, 1), png_data(1, { RED }), png_end() }), "texture" },
		{ "animated_image_2069_empty.png", PackedByteArray(), "texture" },
	};
	for (const Sample &sample : samples) {
		INFO(sample.name);
		const String path = TestUtils::get_temp_path(sample.name);
		store_file(path, sample.data);
		const Ref<ResourceImporter> picked = formats->get_importer_by_file(path);
		CHECK(picked.is_valid());
		if (picked.is_valid()) {
			CHECK(picked->get_importer_name() == sample.importer);
		}
		DirAccess::remove_absolute(path);
	}

	formats->remove_importer(importer);
	formats->remove_importer(still_importer);
	formats->remove_importer(sprite_frames_importer);
}

TEST_CASE("[AnimatedImage][Import] REQ-1: The options have the defaults of the class and arrive in the texture") {
	Ref<ResourceImporterAnimatedImageTexture> importer;
	importer.instantiate();
	Ref<AnimatedImageTexture> defaults;
	defaults.instantiate();
	HashMap<StringName, Variant> options = get_default_options(importer);
	CHECK(options.size() == 4);
	for (const KeyValue<StringName, Variant> &option : options) {
		INFO(option.key);
		CHECK(option.value == defaults->get(option.key));
	}

	const String source_path = TestUtils::get_temp_path("animated_image_2069_options.gif");
	const String save_path = TestUtils::get_temp_path("animated_image_2069_options");
	store_file(source_path, gif_three_frames());
	options["loop_mode"] = AnimatedImageTexture::LOOP_ONCE;
	options["speed_scale"] = 0.5;
	options["clock"] = StringName("always");
	options["mipmaps"] = true;
	REQUIRE(importer->import(ResourceUID::INVALID_ID, source_path, save_path, options, nullptr) == OK);

	const Ref<AnimatedImageTexture> texture = ResourceLoader::load(save_path + ".res", "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(texture.is_valid());
	REQUIRE(texture->get_animated_image().is_valid());
	CHECK(texture->get_animated_image()->get_data() == gif_three_frames());
	CHECK(texture->get_animated_image()->get_frame_count() == 3);
	CHECK(texture->get_loop_mode() == AnimatedImageTexture::LOOP_ONCE);
	CHECK(texture->get_speed_scale() == 0.5f);
	CHECK(texture->get_clock() == StringName("always"));
	CHECK(texture->has_mipmaps());
	DirAccess::remove_absolute(save_path + ".res");
	DirAccess::remove_absolute(source_path);
}

TEST_CASE("[AnimatedImage][Import] REQ-17: A broken file gives one error and saves nothing") {
	Ref<ResourceImporterAnimatedImageTexture> importer;
	importer.instantiate();
	const String source_path = TestUtils::get_temp_path("animated_image_2069_broken.gif");
	const String save_path = TestUtils::get_temp_path("animated_image_2069_broken");
	store_file(source_path, gif_three_frames().slice(0, 20));

	MessageRecorder messages;
	CHECK(importer->import(ResourceUID::INVALID_ID, source_path, save_path, get_default_options(importer), nullptr) != OK);
	CHECK(messages.errors.size() == 1);
	CHECK_FALSE(FileAccess::exists(save_path + ".res"));
	DirAccess::remove_absolute(source_path);
}

TEST_CASE("[AnimatedImage][Import] REQ-17, REQ-18: The warning of a cut off file names the file, also when the texture is loaded") {
	Ref<ResourceImporterAnimatedImageTexture> importer;
	importer.instantiate();
	const String source_path = TestUtils::get_temp_path("animated_image_2885_cut_off.gif");
	const String save_path = TestUtils::get_temp_path("animated_image_2885_cut_off");
	const PackedByteArray data = gif_three_frames();
	store_file(source_path, data.slice(0, data.size() - 2));
	{
		MessageRecorder messages;
		CHECK(importer->import(ResourceUID::INVALID_ID, source_path, save_path, get_default_options(importer), nullptr) == OK);
		CHECK(messages.errors.is_empty());
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0] == "AnimatedImage: \"" + source_path + "\" is cut off after frame 2. The first 2 frames are used.");
	}

	// As ResourceFormatImporter does it: the imported file is read, the path is the one of the source file.
	Ref<ResourceFormatLoaderBinary> loader;
	loader.instantiate();
	for (const ResourceFormatLoader::CacheMode cache_mode : { ResourceFormatLoader::CACHE_MODE_IGNORE, ResourceFormatLoader::CACHE_MODE_REUSE }) {
		INFO(int(cache_mode));
		MessageRecorder messages;
		const Ref<AnimatedImageTexture> texture = loader->load(save_path + ".res", "res://animated_image_2885.gif", nullptr, false, nullptr, cache_mode);
		REQUIRE(texture.is_valid());
		REQUIRE(texture->get_animated_image().is_valid());
		CHECK(texture->get_animated_image()->get_frame_count() == 2);
		CHECK(messages.errors.is_empty());
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0] == "AnimatedImage: \"res://animated_image_2885.gif\" is cut off after frame 2. The first 2 frames are used.");
	}
	DirAccess::remove_absolute(save_path + ".res");
	DirAccess::remove_absolute(source_path);
}

TEST_CASE("[SceneTree][AnimatedImage][Import] REQ-16: The importer saves sprite frames") {
	Ref<ResourceImporterAnimatedSpriteFrames> importer;
	importer.instantiate();
	CHECK(get_default_options(importer).is_empty());
	const String source_path = TestUtils::get_temp_path("animated_image_2072.gif");
	const String save_path = TestUtils::get_temp_path("animated_image_2072");
	store_file(source_path, gif_three_frames());
	REQUIRE(importer->import(ResourceUID::INVALID_ID, source_path, save_path, HashMap<StringName, Variant>(), nullptr) == OK);
	const Ref<SpriteFrames> sprite_frames = ResourceLoader::load(save_path + ".res", "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	check_sprite_frames(sprite_frames, { 0.1f, 0.2f, 0.3f }, { RED, GREEN, BLUE });
	CHECK(sprite_frames->get_animation_loop_mode("default") == SpriteFrames::LOOP_NONE);
	DirAccess::remove_absolute(save_path + ".res");

	store_file(source_path, { 'h', 'e', 'l', 'l', 'o' });
	MessageRecorder messages;
	CHECK(importer->import(ResourceUID::INVALID_ID, source_path, save_path, HashMap<StringName, Variant>(), nullptr) != OK);
	CHECK(messages.errors.size() == 1);
	CHECK_FALSE(FileAccess::exists(save_path + ".res"));
	DirAccess::remove_absolute(source_path);
}
#endif // TOOLS_ENABLED

} // namespace TestAnimatedImage
