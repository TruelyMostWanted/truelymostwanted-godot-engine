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
#include "core/templates/hash_set.h"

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
	ERR_FAIL_COND_V_MSG(next_id > INT32_MAX, -1, vformat("Cannot add a point. The graph has used all numbers up to %d.", INT32_MAX));

	Waypoint point;
	point.position = p_position;
	point.id = (int32_t)next_id++;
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

Dictionary WaypointGraph2D::_get_data() const {
	PackedInt32Array ids;
	PackedVector2Array positions;
	PackedFloat32Array weight_scales;
	PackedInt32Array disabled;
	for (const Waypoint &point : points) {
		ids.push_back(point.id);
		positions.push_back(point.position);
		weight_scales.push_back(point.weight_scale);
		if (point.disabled) {
			disabled.push_back(point.id);
		}
	}

	PackedInt32Array two_way;
	PackedInt32Array one_way;
	for (const WaypointConnection &connection : connections) {
		PackedInt32Array &ends = connection.bidirectional ? two_way : one_way;
		ends.push_back(connection.from_id);
		ends.push_back(connection.to_id);
	}

	Dictionary data;
	data["connections"] = two_way;
	data["disabled"] = disabled;
	data["ids"] = ids;
	data["next_id"] = next_id;
	data["one_way_connections"] = one_way;
	data["positions"] = positions;
	data["weight_scales"] = weight_scales;
	return data;
}

void WaypointGraph2D::_set_data(const Dictionary &p_data) {
	// The saver writes every key, so a missing one, or one of another type, is damage.
	struct Entry {
		const char *key;
		Variant::Type type;
	};
	const Entry entries[] = {
		{ "connections", Variant::PACKED_INT32_ARRAY },
		{ "disabled", Variant::PACKED_INT32_ARRAY },
		{ "ids", Variant::PACKED_INT32_ARRAY },
		{ "next_id", Variant::INT },
		{ "one_way_connections", Variant::PACKED_INT32_ARRAY },
		{ "positions", Variant::PACKED_VECTOR2_ARRAY },
		{ "weight_scales", Variant::PACKED_FLOAT32_ARRAY },
	};
	Dictionary data = p_data.duplicate();
	for (const Entry &entry : entries) {
		if (data.get(entry.key, Variant()).get_type() != entry.type) {
			ERR_PRINT(vformat("The saved graph has no valid \"%s\". It is not loaded.", entry.key));
			data.erase(entry.key);
		}
	}

	const PackedInt32Array ids = data.get("ids", PackedInt32Array());
	const PackedVector2Array positions = data.get("positions", PackedVector2Array());
	const PackedFloat32Array weight_scales = data.get("weight_scales", PackedFloat32Array());

	// Above every number of the file, so that the number of a left out point stays used.
	int64_t highest_id = 0;
	for (const int32_t id : ids) {
		highest_id = MAX(highest_id, (int64_t)id);
	}
	const int64_t saved_next_id = data.get("next_id", highest_id + 1);
	next_id = CLAMP(saved_next_id, highest_id + 1, (int64_t)INT32_MAX + 1);

	points.clear();
	connections.clear();

	// Without all three lists there are no points to load.
	const bool complete = data.has("ids") && data.has("positions") && data.has("weight_scales");
	if (!complete || ids.size() != positions.size() || ids.size() != weight_scales.size()) {
		emit_changed();
		// A missing list is reported above.
		ERR_FAIL_COND_MSG(complete, vformat("The saved graph has lists of different length (numbers: %d, positions: %d, weights: %d). The graph stays empty.", ids.size(), positions.size(), weight_scales.size()));
		return;
	}

	for (int64_t i = 0; i < ids.size(); i++) {
		Waypoint point;
		point.id = ids[i];
		point.position = positions[i];
		point.weight_scale = weight_scales[i];
		ERR_CONTINUE_MSG(point.id < 1, vformat("The saved graph has a point with the number %d, which is below 1. The point is left out.", point.id));
		ERR_CONTINUE_MSG(has_point(point.id), vformat("The saved graph has the number %d twice. The second point is left out.", point.id));
		ERR_CONTINUE_MSG(!point.position.is_finite() || !Math::is_finite(point.weight_scale) || point.weight_scale < 0.0f, vformat("The saved graph gives point %d position %s and weight %s. Both must be finite numbers, the weight 0 or more. The point is left out.", point.id, point.position, point.weight_scale));

		// The lookup is a binary search, so the points stay sorted by id.
		uint32_t index = points.size();
		while (index > 0 && points[index - 1].id > point.id) {
			index--;
		}
		points.insert(index, point);
	}

	const PackedInt32Array disabled = data.get("disabled", PackedInt32Array());
	for (int64_t i = 0; i < disabled.size(); i++) {
		const int64_t index = _find_point(disabled[i]);
		ERR_CONTINUE_MSG(index < 0, vformat("The saved graph closes point %d, which does not exist. The entry is left out.", disabled[i]));
		points[index].disabled = true;
	}

	// One entry per pair of points, across both lists.
	HashSet<Vector2i> pairs;
	for (int pass = 0; pass < 2; pass++) {
		const bool bidirectional = pass == 0;
		const PackedInt32Array ends = data.get(bidirectional ? "connections" : "one_way_connections", PackedInt32Array());
		if (ends.size() % 2 != 0) {
			ERR_PRINT(vformat("The saved graph ends a list of connections with the single number %d. It is left out.", ends[ends.size() - 1]));
		}
		for (int64_t i = 0; i + 1 < ends.size(); i += 2) {
			WaypointConnection connection;
			connection.from_id = ends[i];
			connection.to_id = ends[i + 1];
			connection.bidirectional = bidirectional;

			// The message names the missing point last.
			const bool from_exists = has_point(connection.from_id);
			ERR_CONTINUE_MSG(!from_exists || !has_point(connection.to_id), vformat("The saved graph connects point %d with point %d, which does not exist. The connection is left out.", from_exists ? connection.from_id : connection.to_id, from_exists ? connection.to_id : connection.from_id));
			ERR_CONTINUE_MSG(connection.from_id == connection.to_id, vformat("The saved graph connects point %d with itself. The connection is left out.", connection.from_id));
			const Vector2i pair(MIN(connection.from_id, connection.to_id), MAX(connection.from_id, connection.to_id));
			ERR_CONTINUE_MSG(pairs.has(pair), vformat("The saved graph connects point %d with point %d twice. The second connection is left out.", connection.from_id, connection.to_id));
			pairs.insert(pair);
			connections.push_back(connection);
		}
	}

	if (saved_next_id <= highest_id) {
		ERR_PRINT(vformat("The saved graph has the next number %d, which is too small. It is set to %d.", saved_next_id, next_id));
	}
	emit_changed();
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

	ClassDB::bind_method(D_METHOD("_get_data"), &WaypointGraph2D::_get_data);
	ClassDB::bind_method(D_METHOD("_set_data", "data"), &WaypointGraph2D::_set_data);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_INTERNAL), "_set_data", "_get_data");
}
