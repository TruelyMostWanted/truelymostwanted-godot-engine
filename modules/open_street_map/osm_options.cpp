/**************************************************************************/
/*  osm_options.cpp                                                       */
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

#include "osm_options.h"

#include "open_street_map_projection.h"

#include "core/object/class_db.h"

String OSMOptions::get_problem(String &r_property) const {
	if (!Math::is_finite(center_latitude) || Math::abs(center_latitude) > OpenStreetMapProjection::MAX_LATITUDE) {
		r_property = "center_latitude";
		return vformat("The latitude of the center goes from -85 to 85 degrees, not %s.", center_latitude);
	}
	if (!Math::is_finite(center_longitude) || Math::abs(center_longitude) > OpenStreetMapProjection::MAX_LONGITUDE) {
		r_property = "center_longitude";
		return vformat("The longitude of the center goes from -180 to 180 degrees, not %s.", center_longitude);
	}
	if (!size.is_finite() || size.x < 0 || size.y < 0 || (size.x == 0) != (size.y == 0)) {
		r_property = "size";
		return vformat("The size needs a width and a height above 0, or both 0 for the whole file, not %s.", size);
	}
	if (max_points < 1) {
		r_property = "max_points";
		return vformat("The largest number of points must be 1 or more, not %d.", max_points);
	}
	return String();
}

void OSMOptions::set_center_latitude(double p_center_latitude) {
	center_latitude = p_center_latitude;
	emit_changed();
}

void OSMOptions::set_center_longitude(double p_center_longitude) {
	center_longitude = p_center_longitude;
	emit_changed();
}

void OSMOptions::set_size(const Vector2 &p_size) {
	size = p_size;
	emit_changed();
}

void OSMOptions::set_max_points(int p_max_points) {
	max_points = p_max_points;
	emit_changed();
}

void OSMOptions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_center_latitude", "center_latitude"), &OSMOptions::set_center_latitude);
	ClassDB::bind_method(D_METHOD("get_center_latitude"), &OSMOptions::get_center_latitude);
	ClassDB::bind_method(D_METHOD("set_center_longitude", "center_longitude"), &OSMOptions::set_center_longitude);
	ClassDB::bind_method(D_METHOD("get_center_longitude"), &OSMOptions::get_center_longitude);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &OSMOptions::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &OSMOptions::get_size);
	ClassDB::bind_method(D_METHOD("set_max_points", "max_points"), &OSMOptions::set_max_points);
	ClassDB::bind_method(D_METHOD("set_max_point_count", "max_point_count"), &OSMOptions::set_max_points);
	ClassDB::bind_method(D_METHOD("get_max_points"), &OSMOptions::get_max_points);
	ClassDB::bind_method(D_METHOD("get_max_point_count"), &OSMOptions::get_max_points);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "center_latitude", PROPERTY_HINT_RANGE, U"-85,85,0.000001,suffix:°"), "set_center_latitude", "get_center_latitude");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "center_longitude", PROPERTY_HINT_RANGE, U"-180,180,0.000001,suffix:°"), "set_center_longitude", "get_center_longitude");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_point_count", PROPERTY_HINT_RANGE, "1,20000000,1,or_greater", PROPERTY_USAGE_EDITOR), "set_max_point_count", "get_max_point_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_points", PROPERTY_HINT_RANGE, "1,20000000,1,or_greater", PROPERTY_USAGE_NO_EDITOR), "set_max_points", "get_max_points"); // The older name, which files hold.
}
