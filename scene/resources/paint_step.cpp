/**************************************************************************/
/*  paint_step.cpp                                                        */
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

#include "paint_step.h"

#include "core/io/compression.h"
#include "core/object/class_db.h"

#include <cstring> // memcpy

static Vector<uint8_t> _compress(const Vector<uint8_t> &p_bytes) {
	Vector<uint8_t> result;
	ERR_FAIL_COND_V(result.resize(Compression::get_max_compressed_buffer_size(p_bytes.size(), Compression::MODE_ZSTD)) != OK, Vector<uint8_t>());
	const int64_t size = Compression::compress(result.ptrw(), p_bytes.ptr(), p_bytes.size(), Compression::MODE_ZSTD);
	ERR_FAIL_COND_V(size <= 0, Vector<uint8_t>());
	result.resize(size);
	result.shrink_to_fit(); // Otherwise the memory of a step is up to four times what is counted.
	return result;
}

// Copies the pixels of a rectangle, row after row. The rectangle must be inside the image.
static Vector<uint8_t> _read_block(const uint8_t *p_pixels, int p_width, const Rect2i &p_rect) {
	Vector<uint8_t> result;
	const int64_t row_bytes = int64_t(p_rect.size.x) * 4;
	ERR_FAIL_COND_V(result.resize(row_bytes * p_rect.size.y) != OK, Vector<uint8_t>());
	uint8_t *target = result.ptrw();
	for (int y = 0; y < p_rect.size.y; y++) {
		memcpy(target + y * row_bytes, p_pixels + (int64_t(p_rect.position.y + y) * p_width + p_rect.position.x) * 4, row_bytes);
	}
	return result;
}

Ref<PaintStep> PaintStep::create_from_pixels(const Ref<PaintPicture> &p_picture, const Ref<PaintLayer> &p_layer, const String &p_action_name, const Ref<Image> &p_image_before, const Rect2i &p_region) {
	ERR_FAIL_COND_V(p_picture.is_null() || p_layer.is_null() || p_image_before.is_null(), Ref<PaintStep>());
	const Ref<Image> &image = p_layer->image;
	ERR_FAIL_COND_V(image.is_null() || p_image_before->get_size() != image->get_size() || p_image_before->get_format() != image->get_format(), Ref<PaintStep>());

	Ref<PaintStep> step;
	step.instantiate();
	step->picture = p_picture;
	step->layer = p_layer;
	step->action_name = p_action_name;

	const Rect2i picture_rect = Rect2i(Point2i(), image->get_size());
	const Rect2i region = p_region.intersection(picture_rect);
	const uint8_t *pixels_before = p_image_before->ptr();
	const uint8_t *pixels_after = image->ptr();
	// Blocks always start at a multiple of their size, whatever the region is.
	for (int y = region.position.y / BLOCK_SIZE * BLOCK_SIZE; y < region.get_end().y; y += BLOCK_SIZE) {
		for (int x = region.position.x / BLOCK_SIZE * BLOCK_SIZE; x < region.get_end().x; x += BLOCK_SIZE) {
			const Rect2i rect = Rect2i(x, y, BLOCK_SIZE, BLOCK_SIZE).intersection(picture_rect);
			const Vector<uint8_t> before = _read_block(pixels_before, image->get_width(), rect);
			const Vector<uint8_t> after = _read_block(pixels_after, image->get_width(), rect);
			if (before == after) {
				continue;
			}
			PaintBlock block;
			block.position = rect.position;
			block.before = _compress(before);
			block.after = _compress(after);
			step->blocks.push_back(block);
		}
	}
	return step->blocks.is_empty() ? Ref<PaintStep>() : step;
}

Ref<PaintStep> PaintStep::create_from_layers(const Ref<PaintPicture> &p_picture, const String &p_action_name, const Vector<Ref<PaintLayer>> &p_layers_before) {
	ERR_FAIL_COND_V(p_picture.is_null(), Ref<PaintStep>());
	if (p_picture->get_layers() == p_layers_before) {
		return Ref<PaintStep>();
	}
	Ref<PaintStep> step;
	step.instantiate();
	step->picture = p_picture;
	step->action_name = p_action_name;
	step->layers_before = p_layers_before;
	step->layers_after = p_picture->get_layers();
	return step;
}

Ref<PaintLayer> PaintStep::copy_look(const Ref<PaintLayer> &p_layer) {
	ERR_FAIL_COND_V(p_layer.is_null(), Ref<PaintLayer>());
	Ref<PaintLayer> look;
	look.instantiate();
	look->set_name(p_layer->get_name());
	look->set_visible(p_layer->is_visible());
	look->set_opacity(p_layer->get_opacity());
	return look;
}

Ref<PaintStep> PaintStep::create_from_look(const Ref<PaintPicture> &p_picture, const Ref<PaintLayer> &p_layer, const String &p_action_name, const Ref<PaintLayer> &p_look_before) {
	ERR_FAIL_COND_V(p_picture.is_null() || p_layer.is_null() || p_look_before.is_null(), Ref<PaintStep>());
	if (p_layer->get_name() == p_look_before->get_name() && p_layer->is_visible() == p_look_before->is_visible() && p_layer->get_opacity() == p_look_before->get_opacity()) {
		return Ref<PaintStep>();
	}
	Ref<PaintStep> step;
	step.instantiate();
	step->picture = p_picture;
	step->layer = p_layer;
	step->action_name = p_action_name;
	step->layers_before.push_back(p_look_before);
	step->layers_after.push_back(copy_look(p_layer));
	return step;
}

void PaintStep::_write_blocks(bool p_after) {
	ERR_FAIL_COND_MSG(layer->image.is_null(), "The layer of this step has no image any more.");
	const Rect2i picture_rect = Rect2i(Point2i(), layer->image->get_size());
	const int width = picture_rect.size.x;
	uint8_t *pixels = layer->image->ptrw();
	Rect2i region;
	for (const PaintBlock &block : blocks) {
		const Rect2i rect = Rect2i(block.position, Size2i(BLOCK_SIZE, BLOCK_SIZE)).intersection(picture_rect);
		const int64_t row_bytes = int64_t(rect.size.x) * 4;
		const int64_t byte_count = row_bytes * rect.size.y;
		const Vector<uint8_t> &compressed = p_after ? block.after : block.before;
		uint8_t bytes[BLOCK_SIZE * BLOCK_SIZE * 4];
		ERR_CONTINUE(byte_count == 0 || Compression::decompress(bytes, byte_count, compressed.ptr(), compressed.size(), Compression::MODE_ZSTD) != byte_count);
		for (int y = 0; y < rect.size.y; y++) {
			memcpy(pixels + (int64_t(rect.position.y + y) * width + rect.position.x) * 4, bytes + y * row_bytes, row_bytes);
		}
		region = region.has_area() ? region.merge(rect) : rect;
	}
	layer->_emit_region_changed(region);
}

void PaintStep::_set_state(bool p_applied) {
	if (picture.is_null()) {
		return; // Made with new().
	}
	const Ref<PaintStep> keep_alive = this; // A listener may clear the undo.
	applied = p_applied;
	const Vector<Ref<PaintLayer>> &layers = p_applied ? layers_after : layers_before;
	if (!blocks.is_empty()) {
		_write_blocks(p_applied);
	} else if (layer.is_valid()) {
		const Ref<PaintLayer> look = layers[0];
		if (layer->get_name() != look->get_name()) {
			layer->set_name(look->get_name());
		}
		layer->set_visible(look->is_visible());
		layer->set_opacity(look->get_opacity());
	} else {
		picture->set_layers(layers);
	}
}

void PaintStep::apply() {
	_set_state(true);
}

void PaintStep::revert() {
	_set_state(false);
}

int64_t PaintStep::get_memory_usage() const {
	int64_t bytes = sizeof(PaintStep);
	for (const PaintBlock &block : blocks) {
		bytes += sizeof(PaintBlock) + block.before.size() + block.after.size();
	}
	if (layer.is_null()) {
		// The layers in the picture need their memory anyway. Counted are those that only undo or redo can bring back.
		const Vector<Ref<PaintLayer>> &shown_layers = applied ? layers_after : layers_before;
		for (const Ref<PaintLayer> &other_layer : applied ? layers_before : layers_after) {
			if (!shown_layers.has(other_layer) && other_layer->image.is_valid()) {
				bytes += other_layer->image->get_data_size();
			}
		}
	}
	return bytes;
}

void PaintStep::_bind_methods() {
	ClassDB::bind_method(D_METHOD("apply"), &PaintStep::apply);
	ClassDB::bind_method(D_METHOD("revert"), &PaintStep::revert);
	ClassDB::bind_method(D_METHOD("get_action_name"), &PaintStep::get_action_name);
	ClassDB::bind_method(D_METHOD("get_memory_usage"), &PaintStep::get_memory_usage);
}
