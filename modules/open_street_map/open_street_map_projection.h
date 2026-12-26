/**************************************************************************/
/*  open_street_map_projection.h                                          */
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

#include "core/math/vector2.h"

// Latitude and longitude to meters from a center and back (#936): Mercator on the WGS84 ellipsoid with the scale of the center,
// x to the east, y to the south. Saved maps depend on it, so it never changes.
struct OpenStreetMapProjection {
	static constexpr double MAX_LATITUDE = 85.0;
	static constexpr double MAX_LONGITUDE = 180.0;

	double origin_latitude = 0.0;
	double origin_longitude = 0.0;

	// True for a finite latitude up to 85 degrees and a finite longitude up to 180 degrees.
	static bool is_valid_place(double p_latitude, double p_longitude);

	// The shorter way around the earth counts, so a map across the date line stays in one piece.
	Vector2 get_position(double p_latitude, double p_longitude) const;
	double get_latitude(const Vector2 &p_position) const;
	double get_longitude(const Vector2 &p_position) const;

	OpenStreetMapProjection() {}
	OpenStreetMapProjection(double p_origin_latitude, double p_origin_longitude);

private:
	double radius = 0.0; // Radius of the ellipsoid times the scale of the center.
	double origin_y = 0.0; // Mercator value of the latitude of the center.
};
