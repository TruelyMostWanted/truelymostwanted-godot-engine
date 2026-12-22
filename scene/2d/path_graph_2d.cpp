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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"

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
}

void PathGraph2D::_update_astar() const {
	if (!dirty) {
		return;
	}
	if (astar.is_null()) {
		astar.instantiate();
	}
	astar->clear();

	const PackedInt64Array ids = graph->get_point_ids();
	for (const int64_t id : ids) {
		astar->add_point(id, graph->get_point_position(id), graph->get_point_weight_scale(id));
		astar->set_point_disabled(id, is_point_disabled(id));
	}
	for (const int64_t id : ids) {
		// A two-way connection is listed at both of its points.
		for (const int64_t to_id : graph->get_point_connections(id)) {
			astar->connect_points(id, to_id, false);
		}
	}
	dirty = false;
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
}

Ref<WaypointGraph2D> PathGraph2D::get_graph() const {
	return graph;
}

Ref<AStar2D> PathGraph2D::get_astar() const {
	ERR_FAIL_COND_V_MSG(graph.is_null(), Ref<AStar2D>(), vformat("The node \"%s\" has no graph.", get_description()));
	_update_astar();
	return astar;
}

void PathGraph2D::set_point_disabled(int64_t p_id, bool p_disabled) {
	ERR_FAIL_COND_MSG(graph.is_null(), vformat("The node \"%s\" has no graph.", get_description()));
	ERR_FAIL_COND_MSG(!graph->has_point(p_id), vformat("The graph of \"%s\" has no point %d.", get_description(), p_id));

	disabled_points[(int32_t)p_id] = p_disabled;
	if (!dirty) {
		astar->set_point_disabled(p_id, p_disabled);
	}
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
	ClassDB::bind_method(D_METHOD("set_point_disabled", "id", "disabled"), &PathGraph2D::set_point_disabled, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("is_point_disabled", "id"), &PathGraph2D::is_point_disabled);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "graph", PROPERTY_HINT_RESOURCE_TYPE, WaypointGraph2D::get_class_static()), "set_graph", "get_graph");
}
