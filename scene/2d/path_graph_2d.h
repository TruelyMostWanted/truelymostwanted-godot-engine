/**************************************************************************/
/*  path_graph_2d.h                                                       */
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

#include "core/math/a_star.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/2d/node_2d.h"
#include "scene/resources/2d/waypoint_graph_2d.h"

class PathGraph2D : public Node2D {
	GDCLASS(PathGraph2D, Node2D);
	friend class PathGraph2DEditor;

	// A connection with its positions, to find the nearest place of a road fast.
	struct Connection {
		Vector2 from_position;
		Vector2 to_position;
		int32_t from_id = 0;
		int32_t to_id = 0;
		bool bidirectional = true;
	};

	// Where a way starts or ends.
	struct Place {
		Vector2 position;
		Vector2 global_position;
		const Connection *connection = nullptr;
		// The point at this place, 0 between two points.
		int32_t point_id = 0;
	};

	// An open point next to a place, and the weight of the piece between them.
	struct PlaceLink {
		int32_t point_id = 0;
		real_t weight_scale = 1.0;
	};

	Ref<WaypointGraph2D> graph;
	// Both are filled from the graph by the first call that needs them after a change.
	mutable Ref<AStar2D> astar;
	mutable LocalVector<Connection> connections;
	// What the game closed (true) or opened (false). It wins over the drawn state and is not saved.
	HashMap<int32_t, bool> disabled_points;
	mutable bool dirty = true;

	void _graph_changed();
	void _update_astar() const;
	bool _is_scaled_to_zero() const;

	bool _find_nearest_place(const Transform2D &p_transform, const Vector2 &p_global_position, Place &r_place) const;
	void _get_place_links(const Place &p_place, bool p_leaving, LocalVector<PlaceLink> &r_links) const;
	bool _get_direct_cost(const Place &p_from, const Place &p_to, real_t &r_cost) const;
	bool _find_cheapest_path(const Vector2 &p_from, const LocalVector<PlaceLink> &p_from_links, const Vector2 &p_to, const LocalVector<PlaceLink> &p_to_links, PackedInt64Array &r_ids, real_t &r_cost) const;
	int32_t _find_nearest_reachable_point(const Transform2D &p_transform, const LocalVector<PlaceLink> &p_from_links, const Vector2 &p_global_position) const;

#ifdef DEBUG_ENABLED
	void _debug_draw();
#endif

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_graph(const Ref<WaypointGraph2D> &p_graph);
	Ref<WaypointGraph2D> get_graph() const;

	Ref<AStar2D> get_astar() const;
	PackedVector2Array get_global_path(const Vector2 &p_from, const Vector2 &p_to, bool p_allow_partial_path = false) const;

	void set_point_disabled(int64_t p_id, bool p_disabled = true);
	bool is_point_disabled(int64_t p_id) const;

	PackedStringArray get_configuration_warnings() const override;
};
