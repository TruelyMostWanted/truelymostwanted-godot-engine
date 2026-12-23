/**************************************************************************/
/*  path_graph_2d.cpp                                                     */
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

#include "path_graph_2d.h"

#include "core/config/engine.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "scene/2d/path_graph_style.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"

// With a weight below 1, a way can cost less than its length. The estimate must not be higher than the real cost, or the
// search misses the cheapest way.
class PathGraphAStar2D : public AStar2D {
	GDSOFTCLASS(PathGraphAStar2D, AStar2D);

protected:
	virtual real_t _estimate_cost(int64_t p_from_id, int64_t p_end_id) override {
		return AStar2D::_estimate_cost(p_from_id, p_end_id) * lowest_weight_scale;
	}

public:
	real_t lowest_weight_scale = 1.0;
};

void PathGraph2D::_graph_changed() {
	dirty = true;

	// A deleted point is forgotten here too.
	LocalVector<int32_t> deleted_ids;
	for (const KeyValue<int32_t, bool> &E : disabled_points) {
		if (!graph->has_point(E.key)) {
			deleted_ids.push_back(E.key);
		}
	}
	for (const int32_t id : deleted_ids) {
		disabled_points.erase(id);
	}

	update_configuration_warnings();
	queue_redraw();
}

void PathGraph2D::_update_astar() const {
	if (!dirty) {
		return;
	}
	if (astar.is_null()) {
		astar = Ref<AStar2D>(memnew(PathGraphAStar2D));
	}
	astar->clear();
	connections.clear();

	real_t lowest_weight_scale = 1.0;
	for (const WaypointGraph2D::Waypoint &point : graph->points) {
		lowest_weight_scale = MIN(lowest_weight_scale, (real_t)point.weight_scale);
		astar->add_point(point.id, point.position, point.weight_scale);
		const bool *disabled = disabled_points.getptr(point.id);
		astar->set_point_disabled(point.id, disabled ? *disabled : point.disabled);
	}
	static_cast<PathGraphAStar2D *>(astar.ptr())->lowest_weight_scale = lowest_weight_scale;
	for (const WaypointGraph2D::WaypointConnection &connection : graph->connections) {
		astar->connect_points(connection.from_id, connection.to_id, connection.bidirectional);
	}
	for (const WaypointGraph2D::Waypoint &point : graph->points) {
		const int64_t id = point.id;
		for (const int64_t to_id : astar->get_point_connections(id)) {
			const bool bidirectional = astar->are_points_connected(to_id, id, false);
			if (bidirectional && to_id < id) {
				continue; // Already there from the other point.
			}
			Connection connection;
			connection.from_position = astar->get_point_position(id);
			connection.to_position = astar->get_point_position(to_id);
			connection.from_id = (int32_t)id;
			connection.to_id = (int32_t)to_id;
			connection.bidirectional = bidirectional;
			connections.push_back(connection);
		}
	}
	dirty = false;
}

// No position of the world can be converted to such a node.
bool PathGraph2D::_is_scaled_to_zero() const {
	const Transform2D global_xform = get_global_transform();
	// Node2D stores CMP_EPSILON instead of a scale of 0.
	const Size2 node_scale = global_xform.get_scale().abs();
	return global_xform.determinant() == 0 || MIN(node_scale.x, node_scale.y) < 2 * CMP_EPSILON;
}

// False if the graph has no connection with an open end.
bool PathGraph2D::_find_nearest_place(const Transform2D &p_transform, const Vector2 &p_global_position, Place &r_place) const {
	real_t nearest_distance = Math::INF;
	for (const Connection &connection : connections) {
		const Vector2 from = p_transform.xform(connection.from_position);
		const Vector2 to = p_transform.xform(connection.to_position);
		const Vector2 closest = Geometry2D::get_closest_point_to_segment(p_global_position, from, to);
		const real_t distance = closest.distance_squared_to(p_global_position);
		if (distance >= nearest_distance || (astar->is_point_disabled(connection.from_id) && astar->is_point_disabled(connection.to_id))) {
			continue;
		}
		nearest_distance = distance;
		r_place.connection = &connection;
		r_place.global_position = closest;
	}
	if (r_place.connection == nullptr) {
		return false;
	}

	// At the end of a connection, the place is the point itself, with all its other connections.
	const Connection &connection = *r_place.connection;
	const Vector2 from = p_transform.xform(connection.from_position);
	const Vector2 to = p_transform.xform(connection.to_position);
	if (r_place.global_position.is_equal_approx(from)) {
		r_place.point_id = connection.from_id;
		r_place.position = connection.from_position;
		r_place.global_position = from;
	} else if (r_place.global_position.is_equal_approx(to)) {
		r_place.point_id = connection.to_id;
		r_place.position = connection.to_position;
		r_place.global_position = to;
	} else {
		r_place.position = p_transform.affine_inverse().xform(r_place.global_position);
	}
	return true;
}

// The open points where a way that leaves the place goes on, or from where a way comes to it.
void PathGraph2D::_get_place_links(const Place &p_place, bool p_leaving, LocalVector<PlaceLink> &r_links) const {
	if (p_place.point_id != 0 && !astar->is_point_disabled(p_place.point_id)) {
		PlaceLink link;
		link.point_id = p_place.point_id;
		r_links.push_back(link);
		return;
	}

	// Between two points these are the ends of the connection, at a closed point its neighbors.
	for (const Connection &connection : connections) {
		const bool at_place = p_place.point_id == 0 ? &connection == p_place.connection : (connection.from_id == p_place.point_id || connection.to_id == p_place.point_id);
		if (!at_place) {
			continue;
		}
		// A piece counts the weight of the point it leads to.
		if (connection.from_id != p_place.point_id && !astar->is_point_disabled(connection.from_id) && (connection.bidirectional || !p_leaving)) {
			PlaceLink link;
			link.point_id = connection.from_id;
			link.weight_scale = astar->get_point_weight_scale(p_leaving ? connection.from_id : connection.to_id);
			r_links.push_back(link);
		}
		if (connection.to_id != p_place.point_id && !astar->is_point_disabled(connection.to_id) && (connection.bidirectional || p_leaving)) {
			PlaceLink link;
			link.point_id = connection.to_id;
			link.weight_scale = astar->get_point_weight_scale(p_leaving ? connection.to_id : connection.from_id);
			r_links.push_back(link);
		}
	}
}

// Straight along one connection. False if the places do not share one, or if its direction forbids it.
bool PathGraph2D::_get_direct_cost(const Place &p_from, const Place &p_to, real_t &r_cost) const {
	if (p_from.point_id != 0 && p_to.point_id != 0) {
		// Between two different points the search finds the way. With both closed, their connection does not count.
		if (p_from.point_id != p_to.point_id) {
			return false;
		}
		r_cost = 0.0;
		return true;
	}

	const Connection &connection = p_from.point_id == 0 ? *p_from.connection : *p_to.connection;
	for (const Place *place : { &p_from, &p_to }) {
		const bool on_connection = place->point_id == 0 ? place->connection == &connection : (place->point_id == connection.from_id || place->point_id == connection.to_id);
		if (!on_connection) {
			return false;
		}
	}
	const bool forward = connection.from_position.distance_squared_to(p_from.position) <= connection.from_position.distance_squared_to(p_to.position);
	if (!forward && !connection.bidirectional) {
		return false;
	}
	r_cost = p_from.position.distance_to(p_to.position) * astar->get_point_weight_scale(forward ? connection.to_id : connection.from_id);
	return true;
}

// Changes the results only for a way that costs less than `r_cost`. One search for all links: the two places are points of
// the search while it runs.
bool PathGraph2D::_find_cheapest_path(const Vector2 &p_from, const LocalVector<PlaceLink> &p_from_links, const Vector2 &p_to, const LocalVector<PlaceLink> &p_to_links, PackedInt64Array &r_ids, real_t &r_cost) const {
	if (p_from_links.is_empty() || p_to_links.is_empty()) {
		return false;
	}

	// Above every number of the graph.
	constexpr int64_t FROM_ID = (int64_t)INT32_MAX + 1;
	constexpr int64_t TO_ID = FROM_ID + 1;
	constexpr int64_t FIRST_TO_LINK_ID = TO_ID + 1;
	astar->add_point(FROM_ID, p_from);
	for (const PlaceLink &link : p_from_links) {
		astar->connect_points(FROM_ID, link.point_id, false);
	}
	// A search counts the weight of the point it goes to. The last piece has a weight for each link, so each one gets its own
	// point at the place.
	astar->add_point(TO_ID, p_to);
	for (uint32_t i = 0; i < p_to_links.size(); i++) {
		astar->add_point(FIRST_TO_LINK_ID + i, p_to, p_to_links[i].weight_scale);
		astar->connect_points(p_to_links[i].point_id, FIRST_TO_LINK_ID + i, false);
		astar->connect_points(FIRST_TO_LINK_ID + i, TO_ID, false);
	}

	const PackedInt64Array ids = astar->get_id_path(FROM_ID, TO_ID);
	real_t cost = 0.0;
	for (int64_t i = 1; i < ids.size(); i++) {
		cost += astar->get_point_position(ids[i - 1]).distance_to(astar->get_point_position(ids[i])) * astar->get_point_weight_scale(ids[i]);
	}

	for (uint32_t i = 0; i < p_to_links.size(); i++) {
		astar->remove_point(FIRST_TO_LINK_ID + i);
	}
	astar->remove_point(TO_ID);
	astar->remove_point(FROM_ID);

	if (ids.is_empty() || cost >= r_cost) {
		return false;
	}
	r_cost = cost;
	// Without the start and the two points at the end.
	r_ids = ids.slice(1, ids.size() - 2);
	return true;
}

// 0 if no point can be reached.
int32_t PathGraph2D::_find_nearest_reachable_point(const Transform2D &p_transform, const LocalVector<PlaceLink> &p_from_links, const Vector2 &p_global_position) const {
	LocalVector<int32_t> reachable_ids;
	HashSet<int32_t> visited;
	for (const PlaceLink &link : p_from_links) {
		if (!visited.has(link.point_id)) {
			visited.insert(link.point_id);
			reachable_ids.push_back(link.point_id);
		}
	}

	int32_t nearest_id = 0;
	real_t nearest_distance = Math::INF;
	for (uint32_t i = 0; i < reachable_ids.size(); i++) {
		const int32_t id = reachable_ids[i];
		const real_t distance = p_transform.xform(astar->get_point_position(id)).distance_squared_to(p_global_position);
		if (distance < nearest_distance) {
			nearest_distance = distance;
			nearest_id = id;
		}
		for (const int64_t to_id : astar->get_point_connections(id)) {
			if (!visited.has((int32_t)to_id) && !astar->is_point_disabled(to_id)) {
				visited.insert((int32_t)to_id);
				reachable_ids.push_back((int32_t)to_id);
			}
		}
	}
	return nearest_id;
}

#ifdef DEBUG_ENABLED
void PathGraph2D::_debug_draw() {
	if (graph.is_null()) {
		return;
	}
	_update_astar();

	// Sizes in the space of the node, as Path2D has them.
	constexpr real_t LINE_WIDTH = 4;
	constexpr real_t DASH_LENGTH = 8;
	constexpr real_t ARROW_LENGTH = 16;
	constexpr real_t ARROW_HALF_WIDTH = 8;
	constexpr real_t POINT_RADIUS = 8;
	constexpr real_t CROSS_HALF_SIZE = 3.5;
	constexpr real_t CROSS_WIDTH = 2;
	constexpr real_t OUTLINE_WIDTH = 1.5;
	constexpr int NUMBER_SIZE = 14;
	constexpr int NUMBER_OUTLINE_SIZE = 6;
	const Vector2 number_offset = Vector2(11, -11);
	const Color outline_color = TileMapPathGraphStyle::get_outline_color();

	for (const Connection &connection : connections) {
		const Vector2 &from = connection.from_position;
		const Vector2 &to = connection.to_position;
		const bool closed = astar->is_point_disabled(connection.from_id) || astar->is_point_disabled(connection.to_id);
		const Color color = closed ? TileMapPathGraphStyle::get_blocked_color() : TileMapPathGraphStyle::get_walkable_color();

		if (closed) {
			draw_dashed_line(from, to, outline_color, LINE_WIDTH + 2 * OUTLINE_WIDTH, DASH_LENGTH);
			draw_dashed_line(from, to, color, LINE_WIDTH, DASH_LENGTH);
		} else {
			draw_line(from, to, outline_color, LINE_WIDTH + 2 * OUTLINE_WIDTH);
			draw_line(from, to, color, LINE_WIDTH);
		}

		if (!connection.bidirectional && !from.is_equal_approx(to)) {
			const Vector2 direction = from.direction_to(to);
			const Vector2 middle = (from + to) / 2;
			const Vector2 tip = middle + direction * (ARROW_LENGTH / 2);
			const Vector2 back = middle - direction * (ARROW_LENGTH / 2);
			const Vector2 side = direction.orthogonal() * ARROW_HALF_WIDTH;
			const Vector<Vector2> arrow = { tip, back + side, back - side };
			draw_primitive(arrow, { color, color, color }, Vector<Vector2>());
			draw_polyline({ tip, back + side, back - side, tip }, outline_color, OUTLINE_WIDTH);
		}
	}

	const Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	for (const int64_t id : astar->get_point_ids()) {
		const Vector2 point_position = astar->get_point_position(id);
		const bool closed = astar->is_point_disabled(id);
		Color color = TileMapPathGraphStyle::get_walkable_color();
		if (closed) {
			color = TileMapPathGraphStyle::get_blocked_color();
		} else if (astar->get_point_weight_scale(id) > 1) {
			color = TileMapPathGraphStyle::get_slow_color();
		}

		draw_circle(point_position, POINT_RADIUS + OUTLINE_WIDTH, outline_color);
		draw_circle(point_position, POINT_RADIUS, color);
		if (closed) {
			const Vector2 falling = Vector2(CROSS_HALF_SIZE, CROSS_HALF_SIZE);
			const Vector2 rising = Vector2(CROSS_HALF_SIZE, -CROSS_HALF_SIZE);
			draw_line(point_position - falling, point_position + falling, Color(1, 1, 1), CROSS_WIDTH);
			draw_line(point_position - rising, point_position + rising, Color(1, 1, 1), CROSS_WIDTH);
		}
		if (font.is_valid()) {
			const String number = itos(id);
			draw_string_outline(font, point_position + number_offset, number, HORIZONTAL_ALIGNMENT_LEFT, -1, NUMBER_SIZE, NUMBER_OUTLINE_SIZE, outline_color);
			draw_string(font, point_position + number_offset, number, HORIZONTAL_ALIGNMENT_LEFT, -1, NUMBER_SIZE);
		}
	}
}
#endif // DEBUG_ENABLED

void PathGraph2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_DRAW: {
#ifdef DEBUG_ENABLED
			if (Engine::get_singleton()->is_editor_hint() || get_tree()->is_debugging_paths_hint()) {
				_debug_draw();
			}
#endif
		} break;
	}
}

void PathGraph2D::set_graph(const Ref<WaypointGraph2D> &p_graph) {
	if (graph == p_graph) {
		return;
	}
	if (graph.is_valid()) {
		graph->disconnect_changed(callable_mp(this, &PathGraph2D::_graph_changed));
	}
	graph = p_graph;
	disabled_points.clear();
	dirty = true;
	if (graph.is_valid()) {
		graph->connect_changed(callable_mp(this, &PathGraph2D::_graph_changed));
	}
	update_configuration_warnings();
	queue_redraw();
}

Ref<WaypointGraph2D> PathGraph2D::get_graph() const {
	return graph;
}

Ref<AStar2D> PathGraph2D::get_astar() const {
	ERR_FAIL_COND_V_MSG(graph.is_null(), Ref<AStar2D>(), vformat("The node \"%s\" has no graph.", get_description()));
	_update_astar();
	return astar;
}

PackedVector2Array PathGraph2D::get_global_path(const Vector2 &p_from, const Vector2 &p_to, bool p_allow_partial_path) const {
	ERR_FAIL_COND_V_MSG(graph.is_null(), PackedVector2Array(), vformat("The node \"%s\" has no graph.", get_description()));
	ERR_FAIL_COND_V_MSG(!p_from.is_finite() || !p_to.is_finite(), PackedVector2Array(), vformat("The node \"%s\" cannot find a way from %s to %s, both positions must be finite.", get_description(), p_from, p_to));
	ERR_FAIL_COND_V_MSG(_is_scaled_to_zero(), PackedVector2Array(), vformat("The node \"%s\" is scaled to 0.", get_description()));

	const Transform2D global_xform = get_global_transform();
	_update_astar();
	Place from;
	Place to;
	if (!_find_nearest_place(global_xform, p_from, from) || !_find_nearest_place(global_xform, p_to, to)) {
		return PackedVector2Array();
	}

	LocalVector<PlaceLink> from_links;
	LocalVector<PlaceLink> to_links;
	_get_place_links(from, true, from_links);
	_get_place_links(to, false, to_links);

	PackedInt64Array ids;
	real_t cost = Math::INF;
	const bool direct = _get_direct_cost(from, to, cost);
	const bool reached = _find_cheapest_path(from.position, from_links, to.position, to_links, ids, cost) || direct;
	if (!reached) {
		if (!p_allow_partial_path) {
			return PackedVector2Array();
		}
		PlaceLink nearest;
		nearest.point_id = _find_nearest_reachable_point(global_xform, from_links, p_to);
		if (nearest.point_id == 0) {
			return PackedVector2Array();
		}
		LocalVector<PlaceLink> nearest_links;
		nearest_links.push_back(nearest);
		_find_cheapest_path(from.position, from_links, astar->get_point_position(nearest.point_id), nearest_links, ids, cost);
	}

	PackedVector2Array path;
	path.push_back(from.global_position);
	for (const int64_t id : ids) {
		const Vector2 point_position = global_xform.xform(astar->get_point_position(id));
		if (!point_position.is_equal_approx(path[path.size() - 1])) {
			path.push_back(point_position);
		}
	}
	if (reached && !to.global_position.is_equal_approx(path[path.size() - 1])) {
		path.push_back(to.global_position);
	}
	return path;
}

void PathGraph2D::set_point_disabled(int64_t p_id, bool p_disabled) {
	ERR_FAIL_COND_MSG(graph.is_null(), vformat("The node \"%s\" has no graph.", get_description()));
	ERR_FAIL_COND_MSG(!graph->has_point(p_id), vformat("The graph of \"%s\" has no point %d.", get_description(), p_id));

	disabled_points[(int32_t)p_id] = p_disabled;
	if (!dirty) {
		astar->set_point_disabled(p_id, p_disabled);
	}
	queue_redraw();
}

bool PathGraph2D::is_point_disabled(int64_t p_id) const {
	ERR_FAIL_COND_V_MSG(graph.is_null(), false, vformat("The node \"%s\" has no graph.", get_description()));
	ERR_FAIL_COND_V_MSG(!graph->has_point(p_id), false, vformat("The graph of \"%s\" has no point %d.", get_description(), p_id));

	const bool *disabled = disabled_points.getptr((int32_t)p_id);
	return disabled ? *disabled : graph->is_point_disabled(p_id);
}

PackedStringArray PathGraph2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();

	if (graph.is_null()) {
		warnings.push_back(RTR("This node has no graph. Click \"Create Graph\" in the toolbar of the 2D view, or set \"Graph\"."));
	} else if (graph->get_point_count() == 0) {
		warnings.push_back(RTR("The graph has no points. Draw them with \"Add Points\" in the 2D view."));
	}

	return warnings;
}

void PathGraph2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_graph", "graph"), &PathGraph2D::set_graph);
	ClassDB::bind_method(D_METHOD("get_graph"), &PathGraph2D::get_graph);

	ClassDB::bind_method(D_METHOD("get_astar"), &PathGraph2D::get_astar);
	ClassDB::bind_method(D_METHOD("get_global_path", "from", "to", "allow_partial_path"), &PathGraph2D::get_global_path, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("set_point_disabled", "id", "disabled"), &PathGraph2D::set_point_disabled, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("is_point_disabled", "id"), &PathGraph2D::is_point_disabled);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "graph", PROPERTY_HINT_RESOURCE_TYPE, WaypointGraph2D::get_class_static()), "set_graph", "get_graph");
}
