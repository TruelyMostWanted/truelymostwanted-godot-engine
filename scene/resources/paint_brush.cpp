/**************************************************************************/
/*  paint_brush.cpp                                                       */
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

#include "paint_brush.h"

#include "core/io/image.h"
#include "core/object/class_db.h"

void PaintBrush::set_tip(const Ref<Texture2D> &p_tip) {
	if (tip == p_tip) {
		return;
	}
	if (p_tip.is_valid()) {
		const Ref<Image> pixels = p_tip->get_image();
		ERR_FAIL_COND_MSG(pixels.is_null() || pixels->is_empty(), "The tip of a brush needs a texture with readable pixels.");
		if (pixels->is_compressed()) {
			Ref<Image> unpacked = Image::create_from_data(pixels->get_width(), pixels->get_height(), pixels->has_mipmaps(), pixels->get_format(), pixels->get_data());
			ERR_FAIL_COND_MSG(unpacked.is_null() || unpacked->decompress() != OK, "The tip of a brush needs a texture with readable pixels, this compressed format cannot be unpacked.");
		}
	}
	tip = p_tip;
	emit_changed();
}

void PaintBrush::set_size(int p_size) {
	ERR_FAIL_COND_MSG(p_size < MIN_SIZE || p_size > MAX_SIZE, vformat("The size of a brush must be from %d to %d, got %d.", MIN_SIZE, MAX_SIZE, p_size));
	if (size == p_size) {
		return;
	}
	size = p_size;
	emit_changed();
}

// The comparisons are written so that NAN fails them.

void PaintBrush::set_hardness(float p_hardness) {
	ERR_FAIL_COND_MSG(!(p_hardness >= 0.0f && p_hardness <= 1.0f), vformat("The hardness of a brush must be from 0 to 1, got %f.", p_hardness));
	if (hardness == p_hardness) {
		return;
	}
	hardness = p_hardness;
	emit_changed();
}

void PaintBrush::set_opacity(float p_opacity) {
	ERR_FAIL_COND_MSG(!(p_opacity >= 0.0f && p_opacity <= 1.0f), vformat("The opacity of a brush must be from 0 to 1, got %f.", p_opacity));
	if (opacity == p_opacity) {
		return;
	}
	opacity = p_opacity;
	emit_changed();
}

void PaintBrush::set_spacing(float p_spacing) {
	ERR_FAIL_COND_MSG(!(p_spacing >= MIN_SPACING && p_spacing <= MAX_SPACING), vformat("The spacing of a brush must be from 0.05 to 10, got %f.", p_spacing));
	if (spacing == p_spacing) {
		return;
	}
	spacing = p_spacing;
	emit_changed();
}

void PaintBrush::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_tip", "value"), &PaintBrush::set_tip);
	ClassDB::bind_method(D_METHOD("get_tip"), &PaintBrush::get_tip);
	ClassDB::bind_method(D_METHOD("set_size", "value"), &PaintBrush::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &PaintBrush::get_size);
	ClassDB::bind_method(D_METHOD("set_hardness", "value"), &PaintBrush::set_hardness);
	ClassDB::bind_method(D_METHOD("get_hardness"), &PaintBrush::get_hardness);
	ClassDB::bind_method(D_METHOD("set_opacity", "value"), &PaintBrush::set_opacity);
	ClassDB::bind_method(D_METHOD("get_opacity"), &PaintBrush::get_opacity);
	ClassDB::bind_method(D_METHOD("set_spacing", "value"), &PaintBrush::set_spacing);
	ClassDB::bind_method(D_METHOD("get_spacing"), &PaintBrush::get_spacing);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tip", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_tip", "get_tip");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "size", PROPERTY_HINT_RANGE, "1,512,1,suffix:px"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hardness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_hardness", "get_hardness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "opacity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_opacity", "get_opacity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spacing", PROPERTY_HINT_RANGE, "0.05,10,0.01"), "set_spacing", "get_spacing");
}
