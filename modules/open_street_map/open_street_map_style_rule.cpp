/**************************************************************************/
/*  open_street_map_style_rule.cpp                                        */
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

#include "open_street_map_style_rule.h"

#include "core/object/class_db.h"

void OpenStreetMapStyleRule::set_tag_key(const String &p_tag_key) {
	if (tag_key == p_tag_key) {
		return;
	}
	tag_key = p_tag_key;
	emit_changed();
}

void OpenStreetMapStyleRule::set_tag_values(const PackedStringArray &p_tag_values) {
	if (tag_values == p_tag_values) {
		return;
	}
	tag_values = p_tag_values;
	emit_changed();
}

void OpenStreetMapStyleRule::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	emit_changed();
}

void OpenStreetMapStyleRule::set_width(float p_width) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_width) || p_width < 0.0f, vformat("The width of a rule must be 0 or more meters, not %f.", p_width));
	if (width == p_width) {
		return;
	}
	width = p_width;
	emit_changed();
}

void OpenStreetMapStyleRule::set_outline_color(const Color &p_outline_color) {
	if (outline_color == p_outline_color) {
		return;
	}
	outline_color = p_outline_color;
	emit_changed();
}

void OpenStreetMapStyleRule::set_outline_width(float p_outline_width) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_outline_width) || p_outline_width < 0.0f, vformat("The outline width of a rule must be 0 or more meters, not %f.", p_outline_width));
	if (outline_width == p_outline_width) {
		return;
	}
	outline_width = p_outline_width;
	emit_changed();
}

void OpenStreetMapStyleRule::set_min_pixels_per_meter(float p_min_pixels_per_meter) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_min_pixels_per_meter) || p_min_pixels_per_meter < 0.0f, vformat("The smallest size of a meter must be 0 or more pixels, not %f.", p_min_pixels_per_meter));
	if (min_pixels_per_meter == p_min_pixels_per_meter) {
		return;
	}
	min_pixels_per_meter = p_min_pixels_per_meter;
	emit_changed();
}

void OpenStreetMapStyleRule::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_tag_key", "tag_key"), &OpenStreetMapStyleRule::set_tag_key);
	ClassDB::bind_method(D_METHOD("get_tag_key"), &OpenStreetMapStyleRule::get_tag_key);
	ClassDB::bind_method(D_METHOD("set_tag_values", "tag_values"), &OpenStreetMapStyleRule::set_tag_values);
	ClassDB::bind_method(D_METHOD("get_tag_values"), &OpenStreetMapStyleRule::get_tag_values);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &OpenStreetMapStyleRule::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &OpenStreetMapStyleRule::get_color);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &OpenStreetMapStyleRule::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &OpenStreetMapStyleRule::get_width);
	ClassDB::bind_method(D_METHOD("set_outline_color", "outline_color"), &OpenStreetMapStyleRule::set_outline_color);
	ClassDB::bind_method(D_METHOD("get_outline_color"), &OpenStreetMapStyleRule::get_outline_color);
	ClassDB::bind_method(D_METHOD("set_outline_width", "outline_width"), &OpenStreetMapStyleRule::set_outline_width);
	ClassDB::bind_method(D_METHOD("get_outline_width"), &OpenStreetMapStyleRule::get_outline_width);
	ClassDB::bind_method(D_METHOD("set_min_pixels_per_meter", "min_pixels_per_meter"), &OpenStreetMapStyleRule::set_min_pixels_per_meter);
	ClassDB::bind_method(D_METHOD("get_min_pixels_per_meter"), &OpenStreetMapStyleRule::get_min_pixels_per_meter);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "tag_key"), "set_tag_key", "get_tag_key");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tag_values"), "set_tag_values", "get_tag_values");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "outline_color"), "set_outline_color", "get_outline_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "outline_width", PROPERTY_HINT_RANGE, "0,10,0.1,or_greater,suffix:m"), "set_outline_width", "get_outline_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_pixels_per_meter", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater,suffix:px"), "set_min_pixels_per_meter", "get_min_pixels_per_meter");
}
