/**************************************************************************/
/*  clip_writer_gif.cpp                                                   */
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

#include "clip_writer_gif.h"

Error ClipWriterGIF::write_begin() {
	const Size2i size = get_settings().size;
	ERR_FAIL_COND_V_MSG(size.width > UINT16_MAX || size.height > UINT16_MAX, ERR_INVALID_PARAMETER, "A GIF is at most 65535 pixels wide and high.");

	const uint8_t header[] = {
		'G', 'I', 'F', '8', '9', 'a',
		uint8_t(size.width), uint8_t(size.width >> 8), uint8_t(size.height), uint8_t(size.height >> 8),
		0x70, 0, 0, // 8 bits per channel, no common colors.
		0x21, 0xFF, 11, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0',
		3, 1, 0, 0, 0 // Repeat, 0 = forever.
	};
	return store_data(header, sizeof(header));
}

Error ClipWriterGIF::write_picture(const ClipPicture &p_picture) {
	const uint64_t start = (p_picture.time_usec + USEC_PER_STEP / 2) / USEC_PER_STEP;
	const bool is_first = shown.is_empty();
	if (!is_first && start < frame_start + MIN_STEPS) {
		return OK; // Too early, left out.
	}

	Ref<Image> image = p_picture.image;
	if (image->get_format() != Image::FORMAT_RGB8) {
		image.instantiate();
		image->copy_internals_from(p_picture.image);
		image->convert(Image::FORMAT_RGB8);
	}
	const Vector<uint8_t> pixels = image->get_data();

	const Rect2i changed = is_first ? Rect2i(Point2i(), get_settings().size) : _get_changed_rect(pixels.ptr());
	if (!changed.has_area()) {
		return OK; // The picture before stays longer.
	}
	if (!is_first) {
		const Error err = _store_frame(start);
		if (err != OK) {
			return err;
		}
	}
	_encode_frame(pixels.ptr(), changed);
	shown = pixels;
	frame_start = start;
	return OK;
}

Error ClipWriterGIF::write_end(uint64_t p_end_usec) {
	const Error err = _store_frame((p_end_usec + USEC_PER_STEP / 2) / USEC_PER_STEP);
	if (err != OK) {
		return err;
	}
	const uint8_t trailer = 0x3B;
	return store_data(&trailer, 1);
}

Rect2i ClipWriterGIF::_get_changed_rect(const uint8_t *p_pixels) const {
	const Size2i size = get_settings().size;
	const uint8_t *before = shown.ptr();
	const size_t row_bytes = size_t(size.width) * 3;

	int top = 0;
	while (top < size.height && memcmp(p_pixels + top * row_bytes, before + top * row_bytes, row_bytes) == 0) {
		top++;
	}
	if (top == size.height) {
		return Rect2i();
	}
	int bottom = size.height - 1;
	while (memcmp(p_pixels + bottom * row_bytes, before + bottom * row_bytes, row_bytes) == 0) {
		bottom--;
	}

	int left = size.width - 1;
	int right = 0;
	for (int y = top; y <= bottom; y++) {
		const uint8_t *row = p_pixels + y * row_bytes;
		const uint8_t *row_before = before + y * row_bytes;
		int x = 0;
		while (x < left && memcmp(row + x * 3, row_before + x * 3, 3) == 0) {
			x++;
		}
		left = x;
		x = size.width - 1;
		while (x > right && memcmp(row + x * 3, row_before + x * 3, 3) == 0) {
			x--;
		}
		right = x;
	}
	return Rect2i(left, top, right - left + 1, bottom - top + 1);
}

// Returns the number of colors, or 0 if there are more than `MAX_COLORS`.
uint32_t ClipWriterGIF::_pick_exact_colors(const uint8_t *p_pixels, const Rect2i &p_rect, uint8_t *r_palette) {
	uint32_t slot_colors[EXACT_SLOTS]; // The color plus 1, 0 = free.
	uint8_t slot_indices[EXACT_SLOTS];
	memset(slot_colors, 0, sizeof(slot_colors));

	const size_t row_bytes = size_t(get_settings().size.width) * 3;
	uint32_t color_count = 0;
	uint32_t last_key = 0;
	uint8_t last_index = 0;
	uint8_t *index = indices.ptr();
	for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
		const uint8_t *pixel = p_pixels + y * row_bytes + p_rect.position.x * 3;
		for (int x = 0; x < p_rect.size.width; x++, pixel += 3) {
			const uint32_t key = (uint32_t(pixel[0]) << 16 | uint32_t(pixel[1]) << 8 | pixel[2]) + 1;
			if (key != last_key) {
				uint32_t slot = (key * 2654435761u) >> 22;
				while (slot_colors[slot] != 0 && slot_colors[slot] != key) {
					slot = (slot + 1) % EXACT_SLOTS;
				}
				if (slot_colors[slot] == 0) {
					if (color_count == MAX_COLORS) {
						return 0;
					}
					slot_colors[slot] = key;
					slot_indices[slot] = color_count;
					memcpy(r_palette + color_count * 3, pixel, 3);
					color_count++;
				}
				last_key = key;
				last_index = slot_indices[slot];
			}
			*index++ = last_index;
		}
	}
	return color_count;
}

void ClipWriterGIF::_measure_box(ColorBox &r_box) const {
	double count = 0.0;
	double sum[3] = {};
	double square_sum[3] = {};
	for (uint32_t i = r_box.begin; i < r_box.end; i++) {
		const ColorBin &bin = bins[used_bins[i]];
		count += bin.count;
		for (int c = 0; c < 3; c++) {
			sum[c] += bin.sum[c];
			square_sum[c] += double(bin.sum[c]) * bin.sum[c] / bin.count;
		}
	}
	r_box.error = 0.0;
	for (int c = 0; c < 3; c++) {
		r_box.mean[c] = sum[c] / count;
		const double channel_error = square_sum[c] - sum[c] * r_box.mean[c];
		if (channel_error > r_box.error) {
			r_box.error = channel_error;
			r_box.axis = c;
		}
	}
}

// Splits the group with the largest error at its mean, until there are `MAX_COLORS` groups.
uint32_t ClipWriterGIF::_pick_grouped_colors(const uint8_t *p_pixels, const Rect2i &p_rect, uint8_t *r_palette) {
	bins.resize(BIN_COUNT);
	for (ColorBin &bin : bins) {
		bin = ColorBin();
	}
	used_bins.clear();

	const size_t row_bytes = size_t(get_settings().size.width) * 3;
	for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
		const uint8_t *pixel = p_pixels + y * row_bytes + p_rect.position.x * 3;
		for (int x = 0; x < p_rect.size.width; x++, pixel += 3) {
			const uint32_t bin_index = _get_bin(pixel);
			ColorBin &bin = bins[bin_index];
			if (bin.count == 0) {
				used_bins.push_back(bin_index);
			}
			bin.count++;
			bin.sum[0] += pixel[0];
			bin.sum[1] += pixel[1];
			bin.sum[2] += pixel[2];
		}
	}

	ColorBox boxes[MAX_COLORS];
	uint32_t box_count = 1;
	boxes[0].end = used_bins.size();
	_measure_box(boxes[0]);
	while (box_count < MAX_COLORS) {
		uint32_t worst = 0;
		for (uint32_t i = 1; i < box_count; i++) {
			if (boxes[i].error > boxes[worst].error) {
				worst = i;
			}
		}
		ColorBox &box = boxes[worst];
		if (box.error <= 0.0) {
			break; // Every group is one bin.
		}
		uint32_t middle = box.begin;
		for (uint32_t i = box.begin; i < box.end; i++) {
			const ColorBin &bin = bins[used_bins[i]];
			if (double(bin.sum[box.axis]) / bin.count <= box.mean[box.axis]) {
				SWAP(used_bins[i], used_bins[middle]);
				middle++;
			}
		}
		if (middle == box.begin || middle == box.end) {
			box.error = 0.0; // Only a rounding error was left.
			continue;
		}
		ColorBox &other = boxes[box_count++];
		other.begin = middle;
		other.end = box.end;
		box.end = middle;
		_measure_box(box);
		_measure_box(other);
	}

	for (uint32_t i = 0; i < box_count; i++) {
		for (int c = 0; c < 3; c++) {
			r_palette[i * 3 + c] = uint8_t(boxes[i].mean[c] + 0.5);
		}
		for (uint32_t j = boxes[i].begin; j < boxes[i].end; j++) {
			bins[used_bins[j]].index = i;
		}
	}

	uint8_t *index = indices.ptr();
	for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
		const uint8_t *pixel = p_pixels + y * row_bytes + p_rect.position.x * 3;
		for (int x = 0; x < p_rect.size.width; x++, pixel += 3) {
			*index++ = bins[_get_bin(pixel)].index;
		}
	}
	return box_count;
}

void ClipWriterGIF::_encode_frame(const uint8_t *p_pixels, const Rect2i &p_rect) {
	uint8_t palette[MAX_COLORS * 3] = {};
	indices.resize_uninitialized(uint32_t(p_rect.size.width) * uint32_t(p_rect.size.height));
	uint32_t color_count = _pick_exact_colors(p_pixels, p_rect, palette);
	if (color_count == 0) {
		color_count = _pick_grouped_colors(p_pixels, p_rect, palette);
	}
	uint32_t color_bits = 1;
	while ((1u << color_bits) < color_count) {
		color_bits++;
	}

	const uint8_t header[] = {
		0x21, 0xF9, 4, 1 << 2, 0, 0, 0, 0, // The picture stays under the next one. Bytes 4 and 5: the time, see `_store_frame()`.
		0x2C,
		uint8_t(p_rect.position.x), uint8_t(p_rect.position.x >> 8), uint8_t(p_rect.position.y), uint8_t(p_rect.position.y >> 8),
		uint8_t(p_rect.size.width), uint8_t(p_rect.size.width >> 8), uint8_t(p_rect.size.height), uint8_t(p_rect.size.height >> 8),
		uint8_t(0x80 | (color_bits - 1)) // With its own colors.
	};
	frame.clear();
	for (const uint8_t byte : header) {
		frame.push_back(byte);
	}
	for (uint32_t i = 0; i < (3u << color_bits); i++) {
		frame.push_back(palette[i]);
	}
	_compress_indices(color_bits);
}

// LZW as in appendix F of the GIF89a text.
void ClipWriterGIF::_compress_indices(uint32_t p_color_bits) {
	const uint32_t min_code_bits = MAX(p_color_bits, 2u);
	const uint32_t clear_code = 1u << min_code_bits;
	const uint32_t end_code = clear_code + 1;
	frame.push_back(min_code_bits);

	uint32_t code_bits = min_code_bits + 1;
	uint32_t bit_buffer = 0;
	uint32_t bit_count = 0;
	uint32_t block_start = frame.size(); // Position of the length byte. A block has at most 255 bytes.
	frame.push_back(0);
	const auto push_byte = [&](uint8_t p_byte) {
		if (frame[block_start] == 255) {
			block_start = frame.size();
			frame.push_back(0);
		}
		frame.push_back(p_byte);
		frame[block_start]++;
	};
	const auto push_code = [&](uint32_t p_code) {
		bit_buffer |= p_code << bit_count;
		bit_count += code_bits;
		while (bit_count >= 8) {
			push_byte(bit_buffer & 0xFF);
			bit_buffer >>= 8;
			bit_count -= 8;
		}
	};

	// Known rows of pixels: the code of the row without its last pixel, and that pixel, plus 1. 0 = free.
	uint32_t slot_keys[CODE_SLOTS];
	uint16_t slot_codes[CODE_SLOTS];
	memset(slot_keys, 0, sizeof(slot_keys));
	uint32_t next_code = end_code + 1;

	push_code(clear_code);
	uint32_t code = indices[0];
	for (uint32_t i = 1; i < indices.size(); i++) {
		const uint32_t key = (code << 8 | indices[i]) + 1;
		uint32_t slot = (key * 2654435761u) >> 19;
		while (slot_keys[slot] != 0 && slot_keys[slot] != key) {
			slot = (slot + 1) % CODE_SLOTS;
		}
		if (slot_keys[slot] == key) {
			code = slot_codes[slot];
			continue;
		}

		push_code(code);
		code = indices[i];
		if (next_code < MAX_CODES) {
			slot_keys[slot] = key;
			slot_codes[slot] = next_code;
			if (next_code == (1u << code_bits)) {
				code_bits++;
			}
			next_code++;
		} else {
			push_code(clear_code);
			memset(slot_keys, 0, sizeof(slot_keys));
			next_code = end_code + 1;
			code_bits = min_code_bits + 1;
		}
	}
	push_code(code);
	if (next_code == (1u << code_bits) && next_code < MAX_CODES) {
		code_bits++; // The reader adds one more row before it reads the end.
	}
	push_code(end_code);
	if (bit_count > 0) {
		push_byte(bit_buffer & 0xFF);
	}
	frame.push_back(0);
}

// Writes the waiting picture, shown until `p_end` (in steps).
Error ClipWriterGIF::_store_frame(uint64_t p_end) {
	uint64_t steps = MAX(p_end - frame_start, MIN_STEPS);
	while (steps > 0) {
		// A longer time than a GIF knows: the same picture again. The rest is never too short.
		const uint64_t part = steps <= MAX_STEPS ? steps : MAX_STEPS - MIN_STEPS;
		frame[4] = part & 0xFF;
		frame[5] = part >> 8;
		const Error err = store_data(frame.ptr(), frame.size());
		if (err != OK) {
			return err;
		}
		steps -= part;
	}
	return OK;
}
