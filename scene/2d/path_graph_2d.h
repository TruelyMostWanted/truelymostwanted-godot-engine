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
#include "scene/2d/node_2d.h"
#include "scene/resources/2d/waypoint_graph_2d.h"

class PathGraph2D : public Node2D {
	GDCLASS(PathGraph2D, Node2D);

	Ref<WaypointGraph2D> graph;
	// Filled from the graph by the first call that needs it after a change.
	mutable Ref<AStar2D> astar;
	// What the game closed (true) or opened (false). It wins over the drawn state and is not saved.
	HashMap<int32_t, bool> disabled_points;
	mutable bool dirty = true;

	void _graph_changed();
	void _update_astar() const;

protected:
	static void _bind_methods();

public:
	void set_graph(const Ref<WaypointGraph2D> &p_graph);
	Ref<WaypointGraph2D> get_graph() const;

	Ref<AStar2D> get_astar() const;

	void set_point_disabled(int64_t p_id, bool p_disabled = true);
	bool is_point_disabled(int64_t p_id) const;

	PackedStringArray get_configuration_warnings() const override;
};
