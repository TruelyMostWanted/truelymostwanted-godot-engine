/**************************************************************************/
/*  open_street_map_style_rule.h                                          */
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

// How one kind of street or area looks: the tag that has to fit, the fill and the outline. Widths are meters.
class OpenStreetMapStyleRule : public Resource {
	GDCLASS(OpenStreetMapStyleRule, Resource);

	String tag_key;
	PackedStringArray tag_values;
	Color color = Color(0.7, 0.7, 0.7);
	float width = 4.0;
	Color outline_color = Color(0.4, 0.4, 0.4);
	float outline_width = 0.0;
	float min_pixels_per_meter = 0.0;

protected:
	static void _bind_methods();

public:
	void set_tag_key(const String &p_tag_key);
	String get_tag_key() const { return tag_key; }
	void set_tag_values(const PackedStringArray &p_tag_values);
	PackedStringArray get_tag_values() const { return tag_values; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_width(float p_width);
	float get_width() const { return width; }
	void set_outline_color(const Color &p_outline_color);
	Color get_outline_color() const { return outline_color; }
	void set_outline_width(float p_outline_width);
	float get_outline_width() const { return outline_width; }
	void set_min_pixels_per_meter(float p_min_pixels_per_meter);
	float get_min_pixels_per_meter() const { return min_pixels_per_meter; }
};
