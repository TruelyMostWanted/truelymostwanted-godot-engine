/**************************************************************************/
/*  responsive_rule.h                                                     */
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

#include "core/io/resource.h"
#include "scene/gui/flex_container.h"

// One layout for the children of a ResponsiveContainer, and from which size on it applies.
class ResponsiveRule : public Resource {
	GDCLASS(ResponsiveRule, Resource);

	int min_width = 0; // In pixels of the container, 0 = no limit.
	float min_aspect_ratio = 0.0f; // Width by height of the visible picture, 0 = no limit.
	FlexContainer::DirectionMode direction = FlexContainer::DIRECTION_ROW;
	FlexContainer::WrapMode wrap = FlexContainer::WRAP_NONE;
	FlexContainer::JustifyMode justify = FlexContainer::JUSTIFY_START;
	FlexContainer::AlignMode align_items = FlexContainer::ALIGN_STRETCH;
	int gap = -1; // -1 = the gap of the container.
	int line_gap = -1;

protected:
	static void _bind_methods();

public:
	void set_min_width(int p_min_width);
	int get_min_width() const { return min_width; }
	void set_min_aspect_ratio(float p_min_aspect_ratio);
	float get_min_aspect_ratio() const { return min_aspect_ratio; }

	void set_direction(FlexContainer::DirectionMode p_direction);
	FlexContainer::DirectionMode get_direction() const { return direction; }
	void set_wrap(FlexContainer::WrapMode p_wrap);
	FlexContainer::WrapMode get_wrap() const { return wrap; }
	void set_justify(FlexContainer::JustifyMode p_justify);
	FlexContainer::JustifyMode get_justify() const { return justify; }
	void set_align_items(FlexContainer::AlignMode p_align_items);
	FlexContainer::AlignMode get_align_items() const { return align_items; }
	void set_gap(int p_gap);
	int get_gap() const { return gap; }
	void set_line_gap(int p_line_gap);
	int get_line_gap() const { return line_gap; }
};
