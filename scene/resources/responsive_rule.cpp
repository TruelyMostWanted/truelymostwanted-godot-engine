/**************************************************************************/
/*  responsive_rule.cpp                                                   */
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

#include "responsive_rule.h"

#include "core/object/class_db.h"

void ResponsiveRule::set_min_width(int p_min_width) {
	ERR_FAIL_COND_MSG(p_min_width < 0, vformat("The smallest width of a rule cannot be negative: %d. Nothing changed.", p_min_width));
	if (min_width == p_min_width) {
		return;
	}
	min_width = p_min_width;
	emit_changed();
}

void ResponsiveRule::set_min_aspect_ratio(float p_min_aspect_ratio) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_min_aspect_ratio) || p_min_aspect_ratio < 0, vformat("The smallest aspect ratio of a rule must be a number from 0: %s. Nothing changed.", p_min_aspect_ratio));
	if (min_aspect_ratio == p_min_aspect_ratio) {
		return;
	}
	min_aspect_ratio = p_min_aspect_ratio;
	emit_changed();
}

void ResponsiveRule::set_direction(FlexContainer::DirectionMode p_direction) {
	ERR_FAIL_INDEX(int(p_direction), 4);
	if (direction == p_direction) {
		return;
	}
	direction = p_direction;
	emit_changed();
}

void ResponsiveRule::set_wrap(FlexContainer::WrapMode p_wrap) {
	ERR_FAIL_INDEX(p_wrap, 3);
	if (wrap == p_wrap) {
		return;
	}
	wrap = p_wrap;
	emit_changed();
}

void ResponsiveRule::set_justify(FlexContainer::JustifyMode p_justify) {
	ERR_FAIL_INDEX(p_justify, 6);
	if (justify == p_justify) {
		return;
	}
	justify = p_justify;
	emit_changed();
}

void ResponsiveRule::set_align_items(FlexContainer::AlignMode p_align_items) {
	ERR_FAIL_INDEX(int(p_align_items), 4);
	if (align_items == p_align_items) {
		return;
	}
	align_items = p_align_items;
	emit_changed();
}

void ResponsiveRule::set_gap(int p_gap) {
	const int new_gap = MAX(p_gap, -1);
	if (gap == new_gap) {
		return;
	}
	gap = new_gap;
	emit_changed();
}

void ResponsiveRule::set_line_gap(int p_line_gap) {
	const int new_line_gap = MAX(p_line_gap, -1);
	if (line_gap == new_line_gap) {
		return;
	}
	line_gap = new_line_gap;
	emit_changed();
}

void ResponsiveRule::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min_width", "min_width"), &ResponsiveRule::set_min_width);
	ClassDB::bind_method(D_METHOD("get_min_width"), &ResponsiveRule::get_min_width);
	ClassDB::bind_method(D_METHOD("set_min_aspect_ratio", "min_aspect_ratio"), &ResponsiveRule::set_min_aspect_ratio);
	ClassDB::bind_method(D_METHOD("get_min_aspect_ratio"), &ResponsiveRule::get_min_aspect_ratio);
	ClassDB::bind_method(D_METHOD("set_direction", "direction"), &ResponsiveRule::set_direction);
	ClassDB::bind_method(D_METHOD("get_direction"), &ResponsiveRule::get_direction);
	ClassDB::bind_method(D_METHOD("set_wrap", "wrap"), &ResponsiveRule::set_wrap);
	ClassDB::bind_method(D_METHOD("get_wrap"), &ResponsiveRule::get_wrap);
	ClassDB::bind_method(D_METHOD("set_justify", "justify"), &ResponsiveRule::set_justify);
	ClassDB::bind_method(D_METHOD("get_justify"), &ResponsiveRule::get_justify);
	ClassDB::bind_method(D_METHOD("set_align_items", "align_items"), &ResponsiveRule::set_align_items);
	ClassDB::bind_method(D_METHOD("get_align_items"), &ResponsiveRule::get_align_items);
	ClassDB::bind_method(D_METHOD("set_gap", "gap"), &ResponsiveRule::set_gap);
	ClassDB::bind_method(D_METHOD("get_gap"), &ResponsiveRule::get_gap);
	ClassDB::bind_method(D_METHOD("set_line_gap", "line_gap"), &ResponsiveRule::set_line_gap);
	ClassDB::bind_method(D_METHOD("get_line_gap"), &ResponsiveRule::get_line_gap);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "min_width", PROPERTY_HINT_RANGE, "0,4096,1,or_greater,suffix:px"), "set_min_width", "get_min_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_aspect_ratio", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_min_aspect_ratio", "get_min_aspect_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "direction", PROPERTY_HINT_ENUM, "Row,Row Reverse,Column,Column Reverse"), "set_direction", "get_direction");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "wrap", PROPERTY_HINT_ENUM, "None,Wrap,Wrap Reverse"), "set_wrap", "get_wrap");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "justify", PROPERTY_HINT_ENUM, "Start,Center,End,Space Between,Space Around,Space Evenly"), "set_justify", "get_justify");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "align_items", PROPERTY_HINT_ENUM, "Start,Center,End,Stretch"), "set_align_items", "get_align_items");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gap", PROPERTY_HINT_RANGE, "-1,128,1,or_greater,suffix:px"), "set_gap", "get_gap");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_gap", PROPERTY_HINT_RANGE, "-1,128,1,or_greater,suffix:px"), "set_line_gap", "get_line_gap");
}
