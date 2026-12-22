/**************************************************************************/
/*  test_waypoint_graph_2d.cpp                                            */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_waypoint_graph_2d)

#include "core/object/callable_mp.h"
#include "scene/resources/2d/waypoint_graph_2d.h"

namespace TestWaypointGraph2D {

// Counts the errors and keeps the last message.
struct ErrorCounter {
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorCounter *self = (ErrorCounter *)p_self;
		self->count++;
		self->last = String::utf8(p_errorexp != nullptr && p_errorexp[0] != '\0' ? p_errorexp : p_error);
	}

	ErrorCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCounter() { remove_error_handler(&handler); }

	// True if exactly one error with this text came since the last call.
	bool take(const String &p_message) {
		const bool matches = count == 1 && last == p_message;
		if (!matches) {
			MESSAGE(vformat("%d errors, last: %s", count, last));
		}
		count = 0;
		last = String();
		return matches;
	}

	ErrorHandlerList handler;
	int count = 0;
	String last;
};

static int change_count = 0;

static void _count_change() {
	change_count++;
}

// The number of `changed` signals since the last call.
static int take_changes() {
	const int count = change_count;
	change_count = 0;
	return count;
}

static void watch_changes(const Ref<WaypointGraph2D> &p_graph) {
	p_graph->connect_changed(callable_mp_static(&_count_change));
	change_count = 0;
}

static PackedInt64Array sorted_connections(const Ref<WaypointGraph2D> &p_graph, int64_t p_id) {
	PackedInt64Array ids = p_graph->get_point_connections(p_id);
	ids.sort();
	return ids;
}

// The example of the class page: 1 is the gate, 2 the bridge, 3 the ford.
static Ref<WaypointGraph2D> make_roads() {
	Ref<WaypointGraph2D> roads;
	roads.instantiate();
	const int64_t gate = roads->add_point(Vector2(96, 320));
	const int64_t bridge = roads->add_point(Vector2(480, 320));
	const int64_t ford = roads->add_point(Vector2(480, 480), 3.0);
	roads->connect_points(gate, bridge);
	roads->connect_points(gate, ford);
	return roads;
}

TEST_CASE("[WaypointGraph2D] A new graph is empty") {
	Ref<WaypointGraph2D> graph;
	graph.instantiate();

	CHECK(graph->get_point_count() == 0);
	CHECK(graph->get_point_ids() == PackedInt64Array());
	CHECK_FALSE(graph->has_point(1));
}

TEST_CASE("[WaypointGraph2D] REQ-17: a script builds and changes a graph") {
	Ref<WaypointGraph2D> roads = make_roads();

	SUBCASE("The example of the class page") {
		CHECK(roads->get_point_count() == 3);
		CHECK(roads->get_point_ids() == PackedInt64Array({ 1, 2, 3 }));
		CHECK(roads->has_point(1));
		CHECK(roads->has_point(3));
		CHECK_FALSE(roads->has_point(4));

		CHECK(roads->get_point_position(1) == Vector2(96, 320));
		CHECK(roads->get_point_position(2) == Vector2(480, 320));
		CHECK(roads->get_point_position(3) == Vector2(480, 480));
		CHECK(roads->get_point_weight_scale(1) == 1.0f);
		CHECK(roads->get_point_weight_scale(3) == 3.0f);
		CHECK_FALSE(roads->is_point_disabled(1));

		CHECK(sorted_connections(roads, 1) == PackedInt64Array({ 2, 3 }));
		CHECK(sorted_connections(roads, 2) == PackedInt64Array({ 1 }));
		CHECK(sorted_connections(roads, 3) == PackedInt64Array({ 1 }));
	}

	SUBCASE("Position, weight and closed state") {
		roads->set_point_position(2, Vector2(500, 300));
		roads->set_point_weight_scale(2, 0.0);
		roads->set_point_disabled(2);
		CHECK(roads->get_point_position(2) == Vector2(500, 300));
		CHECK(roads->get_point_weight_scale(2) == 0.0f);
		CHECK(roads->is_point_disabled(2));

		CHECK(roads->get_point_position(1) == Vector2(96, 320));
		CHECK(roads->get_point_weight_scale(1) == 1.0f);
		CHECK_FALSE(roads->is_point_disabled(1));

		roads->set_point_disabled(2, false);
		CHECK_FALSE(roads->is_point_disabled(2));
	}

	SUBCASE("A removed point takes its connections with it") {
		roads->connect_points(2, 3);
		roads->remove_point(1);
		CHECK(roads->get_point_ids() == PackedInt64Array({ 2, 3 }));
		CHECK(sorted_connections(roads, 2) == PackedInt64Array({ 3 }));
		CHECK(sorted_connections(roads, 3) == PackedInt64Array({ 2 }));
	}

	SUBCASE("The guide builds a road from positions") {
		const PackedVector2Array positions = { Vector2(0, 0), Vector2(100, 0), Vector2(200, 50) };
		Ref<WaypointGraph2D> graph;
		graph.instantiate();
		int64_t last = -1;
		for (const Vector2 &position : positions) {
			const int64_t id = graph->add_point(position);
			if (last != -1) {
				graph->connect_points(last, id);
			}
			last = id;
		}
		CHECK(graph->get_point_count() == 3);
		CHECK(sorted_connections(graph, 2) == PackedInt64Array({ 1, 3 }));
		CHECK_FALSE(graph->are_points_connected(1, 3));
	}

	SUBCASE("The methods are bound with their default values") {
		CHECK(int64_t(roads->call("add_point", Vector2(0, 0))) == 4);
		CHECK(double(roads->call("get_point_weight_scale", 4)) == 1.0);
		roads->call("connect_points", 4, 1);
		CHECK(bool(roads->call("are_points_connected", 1, 4)));
		const PackedInt64Array connected = roads->call("get_point_connections", 4);
		CHECK(connected == PackedInt64Array({ 1 }));
		roads->call("disconnect_points", 1, 4);
		CHECK_FALSE(bool(roads->call("are_points_connected", 4, 1)));
		roads->call("set_point_disabled", 4);
		CHECK(bool(roads->call("is_point_disabled", 4)));
	}
}

TEST_CASE("[WaypointGraph2D] REQ-5: a connection goes both ways or one way") {
	Ref<WaypointGraph2D> graph;
	graph.instantiate();
	graph->add_point(Vector2(0, 0));
	graph->add_point(Vector2(100, 0));

	SUBCASE("Both ways") {
		graph->connect_points(1, 2);
		CHECK(graph->are_points_connected(1, 2));
		CHECK(graph->are_points_connected(1, 2, false));
		CHECK(graph->are_points_connected(2, 1, false));
		CHECK(sorted_connections(graph, 1) == PackedInt64Array({ 2 }));
		CHECK(sorted_connections(graph, 2) == PackedInt64Array({ 1 }));
	}

	SUBCASE("One way") {
		graph->connect_points(1, 2, false);
		CHECK(graph->are_points_connected(1, 2));
		CHECK(graph->are_points_connected(2, 1));
		CHECK(graph->are_points_connected(1, 2, false));
		CHECK_FALSE(graph->are_points_connected(2, 1, false));
		CHECK(sorted_connections(graph, 1) == PackedInt64Array({ 2 }));
		CHECK(sorted_connections(graph, 2) == PackedInt64Array());
	}

	SUBCASE("A second call for the other direction makes it two-way") {
		graph->connect_points(1, 2, false);
		graph->connect_points(2, 1, false);
		CHECK(graph->are_points_connected(1, 2, false));
		CHECK(graph->are_points_connected(2, 1, false));
		CHECK(sorted_connections(graph, 1) == PackedInt64Array({ 2 }));
	}

	SUBCASE("A one-way call never removes the other direction") {
		graph->connect_points(1, 2);
		graph->connect_points(1, 2, false);
		CHECK(graph->are_points_connected(2, 1, false));
	}

	SUBCASE("Disconnecting one direction keeps the other one") {
		graph->connect_points(1, 2);
		graph->disconnect_points(1, 2, false);
		CHECK_FALSE(graph->are_points_connected(1, 2, false));
		CHECK(graph->are_points_connected(2, 1, false));

		// This direction is already gone.
		graph->disconnect_points(1, 2, false);
		CHECK(graph->are_points_connected(2, 1, false));

		graph->disconnect_points(2, 1, false);
		CHECK_FALSE(graph->are_points_connected(1, 2));
	}

	SUBCASE("Disconnecting both directions, also of a one-way connection") {
		graph->connect_points(1, 2);
		graph->disconnect_points(2, 1);
		CHECK_FALSE(graph->are_points_connected(1, 2));

		graph->connect_points(1, 2, false);
		graph->disconnect_points(2, 1);
		CHECK_FALSE(graph->are_points_connected(1, 2));
	}
}

TEST_CASE("[WaypointGraph2D] REQ-9: a point keeps its number, no number comes back") {
	Ref<WaypointGraph2D> roads = make_roads();

	roads->remove_point(2);
	CHECK(roads->add_point(Vector2(700, 320)) == 4);
	CHECK(roads->get_point_ids() == PackedInt64Array({ 1, 3, 4 }));
	CHECK_FALSE(roads->has_point(2));
	CHECK(roads->get_point_position(1) == Vector2(96, 320));
	CHECK(roads->get_point_position(3) == Vector2(480, 480));
	CHECK(roads->get_point_weight_scale(3) == 3.0f);
	CHECK(roads->get_point_position(4) == Vector2(700, 320));
	CHECK(sorted_connections(roads, 1) == PackedInt64Array({ 3 }));

	// The last point too.
	roads->remove_point(4);
	CHECK(roads->add_point(Vector2()) == 5);

	roads->clear();
	CHECK(roads->get_point_count() == 0);
	CHECK(roads->get_point_ids() == PackedInt64Array());
	CHECK(roads->add_point(Vector2()) == 6);
	CHECK(roads->get_point_connections(6) == PackedInt64Array());
}

TEST_CASE("[WaypointGraph2D] REQ-18: a wrong call gives one error and changes nothing") {
	Ref<WaypointGraph2D> roads = make_roads();
	watch_changes(roads);
	const Vector2 bad_position = Vector2(Math::NaN, 0);
	const String no_point = "The graph has no point 9.";

	ERR_PRINT_OFF;
	ErrorCounter errors;

	SUBCASE("Unknown number") {
		roads->remove_point(9);
		CHECK(errors.take(no_point));
		roads->set_point_position(9, Vector2());
		CHECK(errors.take(no_point));
		roads->set_point_weight_scale(9, 2.0);
		CHECK(errors.take(no_point));
		roads->set_point_disabled(9);
		CHECK(errors.take(no_point));

		CHECK(roads->get_point_position(9) == Vector2(0, 0));
		CHECK(errors.take(no_point));
		CHECK(roads->get_point_weight_scale(9) == 0.0f);
		CHECK(errors.take(no_point));
		CHECK_FALSE(roads->is_point_disabled(9));
		CHECK(errors.take(no_point));
		CHECK(roads->get_point_connections(9) == PackedInt64Array());
		CHECK(errors.take(no_point));

		roads->connect_points(1, 9);
		CHECK(errors.take(no_point));
		roads->connect_points(9, 1);
		CHECK(errors.take(no_point));
		roads->disconnect_points(1, 9);
		CHECK(errors.take(no_point));
		roads->disconnect_points(9, 1);
		CHECK(errors.take(no_point));
		CHECK_FALSE(roads->are_points_connected(1, 9));
		CHECK(errors.take(no_point));
		CHECK_FALSE(roads->are_points_connected(9, 1));
		CHECK(errors.take(no_point));
	}

	SUBCASE("A number beyond 32 bits is no other point") {
		const int64_t big = (int64_t(1) << 32) + 1;
		roads->remove_point(big);
		CHECK(errors.take("The graph has no point 4294967297."));
		CHECK_FALSE(roads->has_point(big));
	}

	SUBCASE("A point connected to itself") {
		roads->connect_points(3, 3);
		CHECK(errors.take("Cannot connect point 3 to itself."));
		CHECK_FALSE(roads->are_points_connected(3, 3));
	}

	SUBCASE("Wrong position") {
		CHECK(roads->add_point(bad_position) == -1);
		CHECK(errors.take(vformat("Cannot add a point at position %s. It must be a finite number.", bad_position)));
		CHECK(roads->add_point(Vector2(0, Math::INF)) == -1);
		CHECK(errors.take(vformat("Cannot add a point at position %s. It must be a finite number.", Vector2(0, Math::INF))));
		roads->set_point_position(1, bad_position);
		CHECK(errors.take(vformat("Cannot move point 1 to position %s. It must be a finite number.", bad_position)));
	}

	SUBCASE("Wrong weight") {
		CHECK(roads->add_point(Vector2(), -2.0) == -1);
		CHECK(errors.take("Cannot add a point with weight -2.0. It must be a finite number of 0 or more."));
		CHECK(roads->add_point(Vector2(), Math::NaN) == -1);
		CHECK(errors.count == 1);
		errors.count = 0;
		roads->set_point_weight_scale(3, -2.0);
		CHECK(errors.take("Cannot set the weight of point 3 to -2.0. It must be a finite number of 0 or more."));
		roads->set_point_weight_scale(3, Math::INF);
		CHECK(errors.count == 1);
		errors.count = 0;
	}

	SUBCASE("No error where the class page promises none") {
		CHECK_FALSE(roads->has_point(9));
		roads->disconnect_points(2, 3);
	}

	CHECK(errors.count == 0);
	ERR_PRINT_ON;

	CHECK(take_changes() == 0);
	CHECK(roads->get_point_ids() == PackedInt64Array({ 1, 2, 3 }));
	CHECK(roads->get_point_position(1) == Vector2(96, 320));
	CHECK(roads->get_point_weight_scale(3) == 3.0f);
	CHECK(sorted_connections(roads, 1) == PackedInt64Array({ 2, 3 }));
	// A failed call uses up no number.
	CHECK(roads->add_point(Vector2()) == 4);
}

TEST_CASE("[WaypointGraph2D] Every change emits changed once, no change emits nothing") {
	Ref<WaypointGraph2D> graph;
	graph.instantiate();
	watch_changes(graph);

	graph->clear();
	CHECK(take_changes() == 0);

	graph->add_point(Vector2(0, 0));
	CHECK(take_changes() == 1);
	graph->add_point(Vector2(100, 0));
	CHECK(take_changes() == 1);

	graph->set_point_position(1, Vector2(10, 0));
	CHECK(take_changes() == 1);
	graph->set_point_position(1, Vector2(10, 0));
	CHECK(take_changes() == 0);

	graph->set_point_weight_scale(1, 2.0);
	CHECK(take_changes() == 1);
	graph->set_point_weight_scale(1, 2.0);
	CHECK(take_changes() == 0);

	graph->set_point_disabled(1);
	CHECK(take_changes() == 1);
	graph->set_point_disabled(1);
	CHECK(take_changes() == 0);

	graph->disconnect_points(1, 2);
	CHECK(take_changes() == 0);
	graph->connect_points(1, 2, false);
	CHECK(take_changes() == 1);
	graph->connect_points(1, 2, false);
	CHECK(take_changes() == 0);
	graph->disconnect_points(2, 1, false);
	CHECK(take_changes() == 0);
	graph->connect_points(2, 1, false);
	CHECK(take_changes() == 1);
	graph->connect_points(1, 2);
	CHECK(take_changes() == 0);
	graph->connect_points(1, 2, false);
	CHECK(take_changes() == 0);
	graph->disconnect_points(1, 2, false);
	CHECK(take_changes() == 1);
	graph->disconnect_points(1, 2);
	CHECK(take_changes() == 1);

	graph->connect_points(1, 2);
	CHECK(take_changes() == 1);
	graph->remove_point(2);
	CHECK(take_changes() == 1);
	graph->clear();
	CHECK(take_changes() == 1);
}

} // namespace TestWaypointGraph2D
