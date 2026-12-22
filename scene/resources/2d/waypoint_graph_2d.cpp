/**************************************************************************/
/*  waypoint_graph_2d.cpp                                                 */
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

#include "waypoint_graph_2d.h"

#include "core/object/class_db.h"

int64_t WaypointGraph2D::_find_point(int64_t p_id) const {
	int64_t low = 0;
	int64_t high = (int64_t)points.size() - 1;
	while (low <= high) {
		const int64_t middle = (low + high) / 2;
		const int64_t middle_id = points[middle].id;
		if (middle_id == p_id) {
			return middle;
		}
		if (middle_id < p_id) {
			low = middle + 1;
		} else {
			high = middle - 1;
		}
	}
	return -1;
}

int64_t WaypointGraph2D::_find_connection(int64_t p_id, int64_t p_to_id) const {
	for (uint32_t i = 0; i < connections.size(); i++) {
		const WaypointConnection &connection = connections[i];
		if ((connection.from_id == p_id && connection.to_id == p_to_id) || (connection.from_id == p_to_id && connection.to_id == p_id)) {
			return i;
		}
	}
	return -1;
}

int64_t WaypointGraph2D::add_point(const Vector2 &p_position, float p_weight_scale) {
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), -1, vformat("Cannot add a point at position %s. It must be a finite number.", p_position));
	ERR_FAIL_COND_V_MSG(!Math::is_finite(p_weight_scale) || p_weight_scale < 0.0f, -1, vformat("Cannot add a point with weight %s. It must be a finite number of 0 or more.", p_weight_scale));

	Waypoint point;
	point.position = p_position;
	point.id = next_id++;
	point.weight_scale = p_weight_scale;
	points.push_back(point);
	emit_changed();
	return point.id;
}

void WaypointGraph2D::remove_point(int64_t p_id) {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_MSG(index < 0, vformat("The graph has no point %d.", p_id));

	points.remove_at(index);
	uint32_t kept = 0;
	for (uint32_t i = 0; i < connections.size(); i++) {
		if (connections[i].from_id != p_id && connections[i].to_id != p_id) {
			connections[kept++] = connections[i];
		}
	}
	connections.resize(kept);
	emit_changed();
}

void WaypointGraph2D::clear() {
	if (points.is_empty()) {
		return;
	}
	// The next id stays, so no number is used twice.
	points.clear();
	connections.clear();
	emit_changed();
}

bool WaypointGraph2D::has_point(int64_t p_id) const {
	return _find_point(p_id) >= 0;
}

int64_t WaypointGraph2D::get_point_count() const {
	return points.size();
}

PackedInt64Array WaypointGraph2D::get_point_ids() const {
	PackedInt64Array ids;
	ids.resize(points.size());
	int64_t *ids_ptrw = ids.ptrw();
	for (uint32_t i = 0; i < points.size(); i++) {
		ids_ptrw[i] = points[i].id;
	}
	return ids;
}

void WaypointGraph2D::set_point_position(int64_t p_id, const Vector2 &p_position) {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_MSG(index < 0, vformat("The graph has no point %d.", p_id));
	ERR_FAIL_COND_MSG(!p_position.is_finite(), vformat("Cannot move point %d to position %s. It must be a finite number.", p_id, p_position));

	if (points[index].position == p_position) {
		return;
	}
	points[index].position = p_position;
	emit_changed();
}

Vector2 WaypointGraph2D::get_point_position(int64_t p_id) const {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_V_MSG(index < 0, Vector2(), vformat("The graph has no point %d.", p_id));
	return points[index].position;
}

void WaypointGraph2D::set_point_weight_scale(int64_t p_id, float p_weight_scale) {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_MSG(index < 0, vformat("The graph has no point %d.", p_id));
	ERR_FAIL_COND_MSG(!Math::is_finite(p_weight_scale) || p_weight_scale < 0.0f, vformat("Cannot set the weight of point %d to %s. It must be a finite number of 0 or more.", p_id, p_weight_scale));

	if (points[index].weight_scale == p_weight_scale) {
		return;
	}
	points[index].weight_scale = p_weight_scale;
	emit_changed();
}

float WaypointGraph2D::get_point_weight_scale(int64_t p_id) const {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_V_MSG(index < 0, 0.0f, vformat("The graph has no point %d.", p_id));
	return points[index].weight_scale;
}

void WaypointGraph2D::set_point_disabled(int64_t p_id, bool p_disabled) {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_MSG(index < 0, vformat("The graph has no point %d.", p_id));

	if (points[index].disabled == p_disabled) {
		return;
	}
	points[index].disabled = p_disabled;
	emit_changed();
}

bool WaypointGraph2D::is_point_disabled(int64_t p_id) const {
	const int64_t index = _find_point(p_id);
	ERR_FAIL_COND_V_MSG(index < 0, false, vformat("The graph has no point %d.", p_id));
	return points[index].disabled;
}

void WaypointGraph2D::connect_points(int64_t p_id, int64_t p_to_id, bool p_bidirectional) {
	ERR_FAIL_COND_MSG(!has_point(p_id), vformat("The graph has no point %d.", p_id));
	ERR_FAIL_COND_MSG(!has_point(p_to_id), vformat("The graph has no point %d.", p_to_id));
	ERR_FAIL_COND_MSG(p_id == p_to_id, vformat("Cannot connect point %d to itself.", p_id));

	const int64_t index = _find_connection(p_id, p_to_id);
	if (index < 0) {
		WaypointConnection connection;
		connection.from_id = p_id;
		connection.to_id = p_to_id;
		connection.bidirectional = p_bidirectional;
		connections.push_back(connection);
		emit_changed();
		return;
	}

	// As in AStar2D, a one-way call adds its direction and never removes the other one.
	WaypointConnection &connection = connections[index];
	if (connection.bidirectional || (!p_bidirectional && connection.from_id == p_id)) {
		return;
	}
	connection.bidirectional = true;
	emit_changed();
}

void WaypointGraph2D::disconnect_points(int64_t p_id, int64_t p_to_id, bool p_bidirectional) {
	ERR_FAIL_COND_MSG(!has_point(p_id), vformat("The graph has no point %d.", p_id));
	ERR_FAIL_COND_MSG(!has_point(p_to_id), vformat("The graph has no point %d.", p_to_id));

	const int64_t index = _find_connection(p_id, p_to_id);
	if (index < 0) {
		return;
	}

	WaypointConnection &connection = connections[index];
	if (!p_bidirectional && connection.bidirectional) {
		// Only the other direction is left.
		connection.from_id = p_to_id;
		connection.to_id = p_id;
		connection.bidirectional = false;
	} else if (p_bidirectional || connection.from_id == p_id) {
		connections.remove_at(index);
	} else {
		return;
	}
	emit_changed();
}

bool WaypointGraph2D::are_points_connected(int64_t p_id, int64_t p_to_id, bool p_bidirectional) const {
	ERR_FAIL_COND_V_MSG(!has_point(p_id), false, vformat("The graph has no point %d.", p_id));
	ERR_FAIL_COND_V_MSG(!has_point(p_to_id), false, vformat("The graph has no point %d.", p_to_id));

	const int64_t index = _find_connection(p_id, p_to_id);
	return index >= 0 && (p_bidirectional || connections[index].bidirectional || connections[index].from_id == p_id);
}

PackedInt64Array WaypointGraph2D::get_point_connections(int64_t p_id) const {
	ERR_FAIL_COND_V_MSG(!has_point(p_id), PackedInt64Array(), vformat("The graph has no point %d.", p_id));

	PackedInt64Array ids;
	for (const WaypointConnection &connection : connections) {
		if (connection.from_id == p_id) {
			ids.push_back(connection.to_id);
		} else if (connection.to_id == p_id && connection.bidirectional) {
			ids.push_back(connection.from_id);
		}
	}
	return ids;
}

void WaypointGraph2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_point", "position", "weight_scale"), &WaypointGraph2D::add_point, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("remove_point", "id"), &WaypointGraph2D::remove_point);
	ClassDB::bind_method(D_METHOD("clear"), &WaypointGraph2D::clear);
	ClassDB::bind_method(D_METHOD("has_point", "id"), &WaypointGraph2D::has_point);
	ClassDB::bind_method(D_METHOD("get_point_count"), &WaypointGraph2D::get_point_count);
	ClassDB::bind_method(D_METHOD("get_point_ids"), &WaypointGraph2D::get_point_ids);

	ClassDB::bind_method(D_METHOD("set_point_position", "id", "position"), &WaypointGraph2D::set_point_position);
	ClassDB::bind_method(D_METHOD("get_point_position", "id"), &WaypointGraph2D::get_point_position);
	ClassDB::bind_method(D_METHOD("set_point_weight_scale", "id", "weight_scale"), &WaypointGraph2D::set_point_weight_scale);
	ClassDB::bind_method(D_METHOD("get_point_weight_scale", "id"), &WaypointGraph2D::get_point_weight_scale);
	ClassDB::bind_method(D_METHOD("set_point_disabled", "id", "disabled"), &WaypointGraph2D::set_point_disabled, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("is_point_disabled", "id"), &WaypointGraph2D::is_point_disabled);

	ClassDB::bind_method(D_METHOD("connect_points", "id", "to_id", "bidirectional"), &WaypointGraph2D::connect_points, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("disconnect_points", "id", "to_id", "bidirectional"), &WaypointGraph2D::disconnect_points, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("are_points_connected", "id", "to_id", "bidirectional"), &WaypointGraph2D::are_points_connected, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_point_connections", "id"), &WaypointGraph2D::get_point_connections);
}
