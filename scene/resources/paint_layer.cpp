/**************************************************************************/
/*  paint_layer.cpp                                                       */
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

#include "paint_layer.h"

#include "core/object/class_db.h"

#include <cstring> // memcmp

static Ref<Image> _copy_image(const Ref<Image> &p_image) {
	// The pixels are shared until one of the two images is written to.
	return Image::create_from_data(p_image->get_width(), p_image->get_height(), p_image->has_mipmaps(), p_image->get_format(), p_image->get_data());
}

// The smallest rectangle with all pixels that differ, empty if none does.
Rect2i PaintLayer::_find_changed_region(const Ref<Image> &p_new_image) const {
	const int width = p_new_image->get_width();
	const int height = p_new_image->get_height();
	if (image.is_null()) {
		return Rect2i(0, 0, width, height);
	}

	const uint32_t *old_pixels = reinterpret_cast<const uint32_t *>(image->ptr());
	const uint32_t *new_pixels = reinterpret_cast<const uint32_t *>(p_new_image->ptr());
	if (old_pixels == new_pixels) {
		return Rect2i();
	}

	int left = width;
	int right = -1;
	int top = height;
	int bottom = -1;
	for (int y = 0; y < height; y++) {
		const uint32_t *old_row = old_pixels + int64_t(y) * width;
		const uint32_t *new_row = new_pixels + int64_t(y) * width;
		if (memcmp(old_row, new_row, width * sizeof(uint32_t)) == 0) {
			continue;
		}
		top = MIN(top, y);
		bottom = y;
		int first = 0;
		while (old_row[first] == new_row[first]) {
			first++;
		}
		int last = width - 1;
		while (old_row[last] == new_row[last]) {
			last--;
		}
		left = MIN(left, first);
		right = MAX(right, last);
	}
	if (bottom < 0) {
		return Rect2i();
	}
	return Rect2i(left, top, right - left + 1, bottom - top + 1);
}

void PaintLayer::set_image(const Ref<Image> &p_image) {
	if (p_image.is_null() && image.is_null()) {
		return; // The default value, for example when an empty layer is duplicated.
	}
	ERR_FAIL_COND_MSG(p_image.is_null() || p_image->is_empty(), "The image of a layer must not be empty.");
	ERR_FAIL_COND_MSG(image.is_valid() && image->get_size() != p_image->get_size(), vformat("The image of this layer must have the size %s, got %s.", image->get_size(), p_image->get_size()));

	Ref<Image> new_image = _copy_image(p_image);
	ERR_FAIL_COND_MSG(new_image.is_null() || new_image->is_empty(), "The image of a layer could not be copied.");
	if (new_image->is_compressed()) {
		ERR_FAIL_COND_MSG(new_image->decompress() != OK || new_image->is_compressed(), "The compressed image of a layer could not be unpacked.");
	}
	new_image->clear_mipmaps();
	new_image->convert(Image::FORMAT_RGBA8);

	const Rect2i region = _find_changed_region(new_image);
	if (!region.has_area()) {
		return;
	}
	image = new_image;
	emit_signal(SNAME("region_changed"), region);
}

Ref<Image> PaintLayer::get_image() const {
	if (image.is_null()) {
		return Ref<Image>();
	}
	return _copy_image(image);
}

void PaintLayer::set_opacity(float p_opacity) {
	// Written so that NAN fails the comparison.
	ERR_FAIL_COND_MSG(!(p_opacity >= 0.0f && p_opacity <= 1.0f), vformat("The opacity of a layer must be from 0 to 1, got %f.", p_opacity));
	if (opacity == p_opacity) {
		return;
	}
	opacity = p_opacity;
	emit_changed();
}

void PaintLayer::set_visible(bool p_visible) {
	if (visible == p_visible) {
		return;
	}
	visible = p_visible;
	emit_changed();
}

void PaintLayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_image", "value"), &PaintLayer::set_image);
	ClassDB::bind_method(D_METHOD("get_image"), &PaintLayer::get_image);
	ClassDB::bind_method(D_METHOD("set_opacity", "value"), &PaintLayer::set_opacity);
	ClassDB::bind_method(D_METHOD("get_opacity"), &PaintLayer::get_opacity);
	ClassDB::bind_method(D_METHOD("set_visible", "value"), &PaintLayer::set_visible);
	ClassDB::bind_method(D_METHOD("is_visible"), &PaintLayer::is_visible);

	// The getter returns a new copy each time, so savers must keep the first one they read.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "image", PROPERTY_HINT_RESOURCE_TYPE, Image::get_class_static(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_RESOURCE_NOT_PERSISTENT), "set_image", "get_image");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "opacity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_opacity", "get_opacity");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "visible"), "set_visible", "is_visible");

	ADD_SIGNAL(MethodInfo("region_changed", PropertyInfo(Variant::RECT2I, "region")));
}
