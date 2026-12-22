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

#include "tests/test_macros.h"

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

} // namespace TestAnimatedImage
