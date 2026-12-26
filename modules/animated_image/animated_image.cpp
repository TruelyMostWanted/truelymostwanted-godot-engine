/**************************************************************************/
/*  animated_image.cpp                                                    */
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

#include "animated_image.h"

#include "animated_image_gif_reader.h"
#include "animated_image_png_reader.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/sprite_frames.h"

#include <cstring>

// Reads the list of frames. If there is no good frame, it prints why and the old content stays.
Error AnimatedImage::_read_data(const PackedByteArray &p_data, const String &p_name) {
	LocalVector<AnimatedImageFrame> new_frames;
	Vector2i new_size;
	uint32_t new_loop_count = 0;
	Format new_format = FORMAT_NONE;
	Error error = ERR_FILE_CORRUPT;
	if (AnimatedImageGIFReader::is_gif(p_data.ptr(), p_data.size())) {
		new_format = FORMAT_GIF;
		error = AnimatedImageGIFReader::read_frames(p_data, new_frames, new_size, new_loop_count);
	} else if (AnimatedImagePNGReader::is_png(p_data.ptr(), p_data.size())) {
		new_format = FORMAT_PNG;
		error = AnimatedImagePNGReader::read_frames(p_data, new_frames, new_size, new_loop_count);
	}

	ERR_FAIL_COND_V_MSG(error == ERR_OUT_OF_MEMORY, error, vformat("AnimatedImage: the picture has %d x %d px. At most %d x %d px are possible.", new_size.x, new_size.y, AnimatedImageFrame::MAX_SIDE, AnimatedImageFrame::MAX_SIDE));
	ERR_FAIL_COND_V_MSG(new_frames.is_empty(), ERR_FILE_CORRUPT, vformat("AnimatedImage: %s is neither a GIF nor a PNG file.", p_name));
	if (error != OK) {
		WARN_PRINT(vformat("AnimatedImage: %s is cut off after frame %d. The first %d frames are used.", p_name, new_frames.size(), new_frames.size()));
	}

	MutexLock lock(mutex);
	data = p_data;
	frames = std::move(new_frames);
	size = new_size;
	loop_count = new_loop_count;
	format = new_format;
	image_cursor = Cursor();
	return OK;
}

Ref<AnimatedImage> AnimatedImage::load_from_buffer(const PackedByteArray &p_buffer) {
	Ref<AnimatedImage> image;
	image.instantiate();
	if (image->_read_data(p_buffer, "the data") != OK) {
		return Ref<AnimatedImage>();
	}
	return image;
}

Ref<AnimatedImage> AnimatedImage::load_from_file(const String &p_path) {
	Error error = OK;
	const PackedByteArray buffer = FileAccess::get_file_as_bytes(ResourceUID::ensure_path(p_path), &error);
	ERR_FAIL_COND_V_MSG(error != OK, Ref<AnimatedImage>(), vformat("AnimatedImage: \"%s\" cannot be opened.", p_path));

	Ref<AnimatedImage> image;
	image.instantiate();
	if (image->_read_data(buffer, vformat("\"%s\"", p_path)) != OK) {
		return Ref<AnimatedImage>();
	}
	return image;
}

void AnimatedImage::set_data(const PackedByteArray &p_data) {
	// Inside of another resource, such as an imported texture, the loader sets the path before the data: "<file>::<id>".
	const String path = get_path().get_slice("::", 0);
	if (p_data.is_empty()) {
		MutexLock lock(mutex);
		data.clear();
		frames.clear();
		size = Vector2i();
		loop_count = 0;
		format = FORMAT_NONE;
		image_cursor = Cursor();
	} else if (_read_data(p_data, path.is_empty() ? String("the data") : vformat("\"%s\"", path)) != OK) {
		return;
	}
	emit_changed();
}

PackedByteArray AnimatedImage::get_data() const {
	return data;
}

Vector2i AnimatedImage::get_size() const {
	return size;
}

int AnimatedImage::get_frame_count() const {
	return int(frames.size());
}

float AnimatedImage::get_frame_duration(int p_frame) const {
	ERR_FAIL_INDEX_V(p_frame, int(frames.size()), 0.0f);
	return frames[p_frame].duration;
}

float AnimatedImage::get_length() const {
	double length = 0.0;
	for (const AnimatedImageFrame &frame : frames) {
		length += frame.duration;
	}
	return float(length);
}

int AnimatedImage::get_loop_count() const {
	return int(loop_count);
}

Ref<Image> AnimatedImage::get_frame_image(int p_frame) const {
	ERR_FAIL_INDEX_V(p_frame, int(frames.size()), Ref<Image>());

	if (p_frame < image_cursor.frame) {
		image_cursor.frame = -1;
	}
	while (image_cursor.frame < p_frame) {
		const Error error = read_next_frame(image_cursor);
		ERR_FAIL_COND_V_MSG(error != OK, Ref<Image>(), vformat("AnimatedImage: frame %d cannot be read.", image_cursor.frame + 1));
	}

	// The pixels are shared until one of the two changes.
	Ref<Image> image;
	image.instantiate();
	image->copy_internals_from(image_cursor.canvas);
	return image;
}

Ref<SpriteFrames> AnimatedImage::create_sprite_frames() const {
	const int frame_count = get_frame_count();
	ERR_FAIL_COND_V_MSG(frame_count == 0, Ref<SpriteFrames>(), "AnimatedImage: an empty object has no sprite frames.");
	const int64_t byte_count = int64_t(size.x) * size.y * 4 * frame_count;
	ERR_FAIL_COND_V_MSG(byte_count > MAX_SPRITE_FRAMES_BYTES, Ref<SpriteFrames>(), vformat("AnimatedImage: %d frames of %d x %d px need %s. Sprite frames can have at most %s.", frame_count, size.x, size.y, String::humanize_size(uint64_t(byte_count)), String::humanize_size(uint64_t(MAX_SPRITE_FRAMES_BYTES))));

	const StringName animation = "default";
	Ref<SpriteFrames> sprite_frames;
	sprite_frames.instantiate(); // It has this animation already.
	sprite_frames->set_animation_speed(animation, 1.0); // So the duration of a frame is its time in seconds.
	sprite_frames->set_animation_loop_mode(animation, loop_count == 1 ? SpriteFrames::LOOP_NONE : SpriteFrames::LOOP_LINEAR);

	const Vector2i most_cells = Vector2i(AnimatedImageFrame::MAX_SIDE, AnimatedImageFrame::MAX_SIDE) / size;
	Cursor cursor;
	int frame = 0;
	while (frame < frame_count) {
		// One sheet, filled row by row.
		const int sheet_frames = MIN(frame_count - frame, most_cells.x * most_cells.y);
		const int columns = MIN(sheet_frames, most_cells.x);
		const int rows = Math::division_round_up(sheet_frames, columns);
		const Ref<Image> sheet = Image::create_empty(columns * size.x, rows * size.y, false, Image::FORMAT_RGBA8);
		ERR_FAIL_COND_V(sheet.is_null() || sheet->is_empty(), Ref<SpriteFrames>());
		for (int i = 0; i < sheet_frames; i++) {
			const Error error = read_next_frame(cursor);
			ERR_FAIL_COND_V_MSG(error != OK, Ref<SpriteFrames>(), vformat("AnimatedImage: frame %d cannot be read.", frame + i));
			sheet->blit_rect(cursor.canvas, Rect2i(Point2i(), size), Point2i(i % columns, i / columns) * size);
		}

		const Ref<ImageTexture> sheet_texture = ImageTexture::create_from_image(sheet);
		for (int i = 0; i < sheet_frames; i++, frame++) {
			Ref<AtlasTexture> frame_texture;
			frame_texture.instantiate();
			frame_texture->set_atlas(sheet_texture);
			frame_texture->set_region(Rect2(Point2i(i % columns, i / columns) * size, size));
			frame_texture->set_filter_clip(true); // Nothing of the frame beside it at the edges.
			sprite_frames->add_frame(animation, frame_texture, frames[frame].duration);
		}
	}
	return sprite_frames;
}

Error AnimatedImage::read_next_frame(Cursor &r_cursor) const {
	PackedByteArray file_data;
	AnimatedImageFrame previous_frame;
	AnimatedImageFrame frame;
	Vector2i canvas_size;
	Format file_format = FORMAT_NONE;
	int32_t frame_index = 0;
	{
		// Only the copies need the lock, the players unpack at the same time.
		MutexLock lock(mutex);
		if (frames.is_empty()) {
			return ERR_UNCONFIGURED;
		}
		if (r_cursor.canvas.is_valid() && r_cursor.canvas->get_size() == size && r_cursor.frame >= 0 && r_cursor.frame + 1 < int32_t(frames.size())) {
			frame_index = r_cursor.frame + 1;
			previous_frame = frames[r_cursor.frame];
		}
		frame = frames[frame_index];
		file_data = data;
		canvas_size = size;
		file_format = format;
	}

	Vector<uint8_t> rgba;
	Error error = ERR_FILE_UNRECOGNIZED;
	if (file_format == FORMAT_GIF) {
		error = AnimatedImageGIFReader::read_frame_pixels(file_data, frame, rgba);
	} else if (file_format == FORMAT_PNG) {
		error = AnimatedImagePNGReader::read_frame_pixels(file_data, frame, rgba);
	}
	if (error != OK) {
		return error;
	}

	if (r_cursor.canvas.is_null()) {
		r_cursor.canvas.instantiate();
	}
	if (frame_index == 0) {
		r_cursor.canvas->initialize_data(canvas_size.x, canvas_size.y, false, Image::FORMAT_RGBA8); // Transparent.
	} else if (previous_frame.disposal == AnimatedImageFrame::DISPOSAL_CLEAR) {
		r_cursor.canvas->fill_rect(previous_frame.rect, Color(0, 0, 0, 0));
	} else if (previous_frame.disposal == AnimatedImageFrame::DISPOSAL_RESTORE && r_cursor.restore_canvas.is_valid()) {
		r_cursor.canvas->copy_internals_from(r_cursor.restore_canvas);
	}

	if (frame.disposal == AnimatedImageFrame::DISPOSAL_RESTORE) {
		if (r_cursor.restore_canvas.is_null()) {
			r_cursor.restore_canvas.instantiate();
		}
		r_cursor.restore_canvas->copy_internals_from(r_cursor.canvas);
	}

	draw_frame(frame, rgba, r_cursor.canvas);
	r_cursor.frame = frame_index;
	return OK;
}

void AnimatedImage::draw_frame(const AnimatedImageFrame &p_frame, const Vector<uint8_t> &p_rgba, const Ref<Image> &p_canvas) {
	ERR_FAIL_COND(p_canvas.is_null() || p_canvas->get_format() != Image::FORMAT_RGBA8);
	const Rect2i area = Rect2i(Point2i(), p_canvas->get_size()).intersection(p_frame.rect);
	if (!area.has_area()) {
		return;
	}
	ERR_FAIL_COND(p_rgba.size() != int64_t(p_frame.rect.size.x) * p_frame.rect.size.y * 4);

	const int64_t canvas_width = p_canvas->get_width();
	const Point2i from = area.position - p_frame.rect.position;
	uint8_t *canvas_pixels = p_canvas->ptrw();
	for (int y = 0; y < area.size.y; y++) {
		const uint8_t *source = p_rgba.ptr() + (int64_t(from.y + y) * p_frame.rect.size.x + from.x) * 4;
		uint8_t *target = canvas_pixels + ((area.position.y + y) * canvas_width + area.position.x) * 4;
		if (p_frame.blend == AnimatedImageFrame::BLEND_REPLACE) {
			memcpy(target, source, size_t(area.size.x) * 4);
			continue;
		}

		for (int x = 0; x < area.size.x; x++, source += 4, target += 4) {
			const uint32_t alpha = source[3];
			if (alpha == 255) {
				memcpy(target, source, 4);
			} else if (alpha > 0) {
				// The weights of both colors, 255 times larger than the alpha of the result.
				const uint32_t source_weight = alpha * 255;
				const uint32_t target_weight = target[3] * (255 - alpha);
				const uint32_t weight = source_weight + target_weight;
				for (int channel = 0; channel < 3; channel++) {
					target[channel] = uint8_t((source[channel] * source_weight + target[channel] * target_weight + weight / 2) / weight);
				}
				target[3] = uint8_t((weight + 127) / 255);
			}
		}
	}
}

void AnimatedImage::_bind_methods() {
	ClassDB::bind_static_method("AnimatedImage", D_METHOD("load_from_buffer", "buffer"), &AnimatedImage::load_from_buffer);
	ClassDB::bind_static_method("AnimatedImage", D_METHOD("load_from_file", "path"), &AnimatedImage::load_from_file);

	ClassDB::bind_method(D_METHOD("set_data", "value"), &AnimatedImage::set_data);
	ClassDB::bind_method(D_METHOD("get_data"), &AnimatedImage::get_data);

	ClassDB::bind_method(D_METHOD("get_size"), &AnimatedImage::get_size);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &AnimatedImage::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_frame_duration", "frame"), &AnimatedImage::get_frame_duration);
	ClassDB::bind_method(D_METHOD("get_length"), &AnimatedImage::get_length);
	ClassDB::bind_method(D_METHOD("get_loop_count"), &AnimatedImage::get_loop_count);
	ClassDB::bind_method(D_METHOD("get_frame_image", "frame"), &AnimatedImage::get_frame_image);
	ClassDB::bind_method(D_METHOD("create_sprite_frames"), &AnimatedImage::create_sprite_frames);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_data", "get_data");
}
