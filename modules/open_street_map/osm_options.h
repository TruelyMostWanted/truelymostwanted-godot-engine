/**************************************************************************/
/*  osm_options.h                                                         */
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

// Which part of a map file is read, and how much of it at most. It only holds values, reading checks them.
class OSMOptions : public Resource {
	GDCLASS(OSMOptions, Resource);

	double center_latitude = 0.0;
	double center_longitude = 0.0;
	Vector2 size;
	int max_points = 2000000;

protected:
	static void _bind_methods();

public:
	void set_center_latitude(double p_center_latitude);
	double get_center_latitude() const { return center_latitude; }
	void set_center_longitude(double p_center_longitude);
	double get_center_longitude() const { return center_longitude; }
	void set_size(const Vector2 &p_size);
	Vector2 get_size() const { return size; }
	void set_max_points(int p_max_points);
	int get_max_points() const { return max_points; }

	// C++ only: what is wrong with the values, or an empty text. `r_property` is the name of the wrong one.
	String get_problem(String &r_property) const;
};
