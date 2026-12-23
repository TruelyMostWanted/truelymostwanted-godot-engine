/**************************************************************************/
/*  waypoint_graph_2d.h                                                   */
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
#include "core/templates/local_vector.h"

class WaypointGraph2D : public Resource {
	GDCLASS(WaypointGraph2D, Resource);
	// Reads both lists in one pass when it builds its search.
	friend class PathGraph2D;

	struct Waypoint {
		Vector2 position;
		int32_t id = 0;
		float weight_scale = 1.0f;
		bool disabled = false;
	};

	struct WaypointConnection {
		int32_t from_id = 0;
		int32_t to_id = 0;
		bool bidirectional = true;
	};

	// Sorted by id: the ids only grow and new points go to the end.
	LocalVector<Waypoint> points;
	// At most one entry per pair of points.
	LocalVector<WaypointConnection> connections;
	// One above INT32_MAX when all numbers are used.
	int64_t next_id = 1;

	int64_t _find_point(int64_t p_id) const;
	int64_t _find_connection(int64_t p_id, int64_t p_to_id) const;
	Dictionary _get_data() const;
	void _set_data(const Dictionary &p_data);

protected:
	static void _bind_methods();

public:
	int64_t add_point(const Vector2 &p_position, float p_weight_scale = 1.0f);
	void remove_point(int64_t p_id);
	void clear();
	bool has_point(int64_t p_id) const;
	int64_t get_point_count() const;
	PackedInt64Array get_point_ids() const;

	void set_point_position(int64_t p_id, const Vector2 &p_position);
	Vector2 get_point_position(int64_t p_id) const;
	void set_point_weight_scale(int64_t p_id, float p_weight_scale);
	float get_point_weight_scale(int64_t p_id) const;
	void set_point_disabled(int64_t p_id, bool p_disabled = true);
	bool is_point_disabled(int64_t p_id) const;

	void connect_points(int64_t p_id, int64_t p_to_id, bool p_bidirectional = true);
	void disconnect_points(int64_t p_id, int64_t p_to_id, bool p_bidirectional = true);
	bool are_points_connected(int64_t p_id, int64_t p_to_id, bool p_bidirectional = true) const;
	PackedInt64Array get_point_connections(int64_t p_id) const;
};
