/**************************************************************************/
/*  trail_2d.cpp                                                          */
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

#include "trail_2d.h"

#include "core/object/class_db.h"
#include "scene/resources/curve.h"

void Trail2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			clear();
			set_process_internal(true);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			set_process_internal(false);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			advance(get_process_delta_time());
		} break;
	}
}

void Trail2D::_validate_property(PropertyInfo &p_property) const {
	// The trail owns the points of the Line2D; they are rebuilt every frame and never saved.
	if (p_property.name == "points" || p_property.name == "closed") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

Vector2 Trail2D::_get_record_position() const {
	return local_coords ? get_position() : get_global_position();
}

Transform2D Trail2D::_get_record_transform() const {
	return local_coords ? get_transform() : get_global_transform();
}

void Trail2D::advance(double p_delta) {
	_time += p_delta;
	const Vector2 head = _get_record_position();
	if (emitting) {
		if (_trail.is_empty() || head.distance_to(_trail.front()->get().position) >= min_section_length) {
			TrailPoint point;
			point.position = head;
			point.time = _time;
			_trail.push_front(point);
		}
	}
	_apply_points(head, emitting);
}

void Trail2D::_apply_points(const Vector2 &p_head, bool p_has_head) {
	// Display list, newest (head) first. Point 0 of the Line2D is the head.
	Vector<Vector2> pts;
	Vector<double> times;
	bool has_head = p_has_head && (_trail.is_empty() || p_head.distance_squared_to(_trail.front()->get().position) > CMP_EPSILON2);
	if (has_head) {
		pts.push_back(p_head);
		times.push_back(_time);
	}
	for (const TrailPoint &point : _trail) {
		pts.push_back(point.position);
		times.push_back(point.time);
	}

	int keep = pts.size();
	if (limit_mode == LIMIT_MODE_LIFETIME) {
		for (int i = 0; i < pts.size(); i++) {
			const double age = _time - times[i];
			if (age <= lifetime) {
				continue;
			}
			if (i == 0) {
				keep = 0;
			} else {
				const double newer_age = _time - times[i - 1];
				const double ratio = CLAMP((lifetime - newer_age) / (age - newer_age), 0.0, 1.0);
				pts.write[i] = pts[i - 1].lerp(pts[i], ratio);
				keep = i + 1;
			}
			break;
		}
	} else {
		real_t length = 0.0;
		for (int i = 1; i < pts.size(); i++) {
			const real_t segment = pts[i - 1].distance_to(pts[i]);
			if (length + segment > max_length) {
				const real_t ratio = segment > 0.0 ? (max_length - length) / segment : 0.0;
				pts.write[i] = pts[i - 1].lerp(pts[i], CLAMP(ratio, (real_t)0.0, (real_t)1.0));
				keep = i + 1;
				break;
			}
			length += segment;
		}
	}

	// Drop committed points that can no longer be visible.
	const int committed_keep = MAX(0, keep - (has_head ? 1 : 0));
	while ((int)_trail.size() > committed_keep) {
		_trail.pop_back();
	}

	_current_length = 0.0;
	if (keep < 2) {
		if (get_point_count() > 0) {
			clear_points();
		}
		return;
	}

	const Transform2D inverse = _get_record_transform().affine_inverse();
	Vector<Vector2> local;
	local.resize(keep);
	for (int i = 0; i < keep; i++) {
		local.write[i] = inverse.xform(pts[i]);
		if (i > 0) {
			_current_length += pts[i - 1].distance_to(pts[i]);
		}
	}
	set_points(local);
}

void Trail2D::set_emitting(bool p_emitting) {
	if (emitting == p_emitting) {
		return;
	}
	emitting = p_emitting;
	if (emitting) {
		// A resumed trail starts fresh, so no segment bridges the pause.
		clear();
	}
}

bool Trail2D::is_emitting() const {
	return emitting;
}

void Trail2D::set_limit_mode(LimitMode p_limit_mode) {
	ERR_FAIL_INDEX((int)p_limit_mode, LIMIT_MODE_MAX);
	limit_mode = p_limit_mode;
}

Trail2D::LimitMode Trail2D::get_limit_mode() const {
	return limit_mode;
}

void Trail2D::set_lifetime(real_t p_lifetime) {
	lifetime = MAX(p_lifetime, (real_t)0.0);
}

real_t Trail2D::get_lifetime() const {
	return lifetime;
}

void Trail2D::set_max_length(real_t p_max_length) {
	max_length = MAX(p_max_length, (real_t)0.0);
}

real_t Trail2D::get_max_length() const {
	return max_length;
}

void Trail2D::set_min_section_length(real_t p_min_section_length) {
	min_section_length = MAX(p_min_section_length, (real_t)0.0);
}

real_t Trail2D::get_min_section_length() const {
	return min_section_length;
}

void Trail2D::set_local_coords(bool p_local_coords) {
	if (local_coords == p_local_coords) {
		return;
	}
	local_coords = p_local_coords;
	// Stored points are in the old space.
	clear();
}

bool Trail2D::get_local_coords() const {
	return local_coords;
}

real_t Trail2D::get_current_length() const {
	return _current_length;
}

void Trail2D::clear() {
	_trail.clear();
	_current_length = 0.0;
	if (get_point_count() > 0) {
		clear_points();
	}
}

void Trail2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_emitting", "emitting"), &Trail2D::set_emitting);
	ClassDB::bind_method(D_METHOD("is_emitting"), &Trail2D::is_emitting);

	ClassDB::bind_method(D_METHOD("set_limit_mode", "limit_mode"), &Trail2D::set_limit_mode);
	ClassDB::bind_method(D_METHOD("get_limit_mode"), &Trail2D::get_limit_mode);

	ClassDB::bind_method(D_METHOD("set_lifetime", "lifetime"), &Trail2D::set_lifetime);
	ClassDB::bind_method(D_METHOD("get_lifetime"), &Trail2D::get_lifetime);

	ClassDB::bind_method(D_METHOD("set_max_length", "max_length"), &Trail2D::set_max_length);
	ClassDB::bind_method(D_METHOD("get_max_length"), &Trail2D::get_max_length);

	ClassDB::bind_method(D_METHOD("set_min_section_length", "min_section_length"), &Trail2D::set_min_section_length);
	ClassDB::bind_method(D_METHOD("get_min_section_length"), &Trail2D::get_min_section_length);

	ClassDB::bind_method(D_METHOD("set_local_coords", "local_coords"), &Trail2D::set_local_coords);
	ClassDB::bind_method(D_METHOD("get_local_coords"), &Trail2D::get_local_coords);

	ClassDB::bind_method(D_METHOD("get_current_length"), &Trail2D::get_current_length);
	ClassDB::bind_method(D_METHOD("clear"), &Trail2D::clear);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "emitting"), "set_emitting", "is_emitting");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "limit_mode", PROPERTY_HINT_ENUM, "Time,Length"), "set_limit_mode", "get_limit_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lifetime", PROPERTY_HINT_RANGE, "0.0,10.0,0.001,or_greater,suffix:s"), "set_lifetime", "get_lifetime");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_length", PROPERTY_HINT_RANGE, "0.0,1000.0,0.1,or_greater,suffix:px"), "set_max_length", "get_max_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_section_length", PROPERTY_HINT_RANGE, "0.0,100.0,0.1,or_greater,suffix:px"), "set_min_section_length", "get_min_section_length");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "local_coords"), "set_local_coords", "get_local_coords");

	BIND_ENUM_CONSTANT(LIMIT_MODE_LIFETIME);
	BIND_ENUM_CONSTANT(LIMIT_MODE_MAX_LENGTH);
	BIND_ENUM_CONSTANT(LIMIT_MODE_MAX);
}
