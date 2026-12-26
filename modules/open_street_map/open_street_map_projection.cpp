/**************************************************************************/
/*  open_street_map_projection.cpp                                        */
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

#include "open_street_map_projection.h"

#include "core/math/math_funcs.h"

static constexpr double WGS84_RADIUS = 6378137.0;
static constexpr double WGS84_ECCENTRICITY_SQUARED = 0.00669437999014;

static double _latitude_to_mercator(double p_radians) {
	const double e = Math::sqrt(WGS84_ECCENTRICITY_SQUARED);
	const double s = Math::sin(p_radians);
	return Math::atanh(s) - e * Math::atanh(e * s);
}

static double _mercator_to_latitude(double p_value) {
	const double e = Math::sqrt(WGS84_ECCENTRICITY_SQUARED);
	double s = Math::tanh(p_value);
	// Each step makes the error about 150 times smaller, so 8 steps reach the limit of a double.
	for (int i = 0; i < 8; i++) {
		s = Math::tanh(p_value + e * Math::atanh(e * s));
	}
	return Math::asin(s);
}

static double _wrap_longitude(double p_degrees) {
	if (p_degrees >= -180.0 && p_degrees <= 180.0) {
		return p_degrees;
	}
	return Math::fposmod(p_degrees + 180.0, 360.0) - 180.0;
}

bool OpenStreetMapProjection::is_valid_place(double p_latitude, double p_longitude) {
	return Math::is_finite(p_latitude) && Math::is_finite(p_longitude) && Math::abs(p_latitude) <= MAX_LATITUDE && Math::abs(p_longitude) <= MAX_LONGITUDE;
}

Vector2 OpenStreetMapProjection::get_position(double p_latitude, double p_longitude) const {
	const double x = Math::deg_to_rad(_wrap_longitude(p_longitude - origin_longitude)) * radius;
	const double y = (origin_y - _latitude_to_mercator(Math::deg_to_rad(p_latitude))) * radius;
	return Vector2(x, y);
}

double OpenStreetMapProjection::get_latitude(const Vector2 &p_position) const {
	return Math::rad_to_deg(_mercator_to_latitude(origin_y - double(p_position.y) / radius));
}

double OpenStreetMapProjection::get_longitude(const Vector2 &p_position) const {
	return _wrap_longitude(origin_longitude + Math::rad_to_deg(double(p_position.x) / radius));
}

OpenStreetMapProjection::OpenStreetMapProjection(double p_origin_latitude, double p_origin_longitude) :
		origin_latitude(p_origin_latitude), origin_longitude(p_origin_longitude) {
	const double latitude = Math::deg_to_rad(p_origin_latitude);
	const double s = Math::sin(latitude);
	radius = WGS84_RADIUS * Math::cos(latitude) / Math::sqrt(1.0 - WGS84_ECCENTRICITY_SQUARED * s * s);
	origin_y = _latitude_to_mercator(latitude);
}
