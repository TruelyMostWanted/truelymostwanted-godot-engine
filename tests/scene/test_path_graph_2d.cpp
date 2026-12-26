/**************************************************************************/
/*  test_path_graph_2d.cpp                                                */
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

TEST_FORCE_LINK(test_path_graph_2d)

#include "core/object/message_queue.h"
#include "scene/2d/path_graph_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

namespace TestPathGraph2D {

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

// The village of the guide: 1 gate, 2 crossroads, 3 cliff, 4 bridge, 5 shop, 6 ford.
static Ref<WaypointGraph2D> make_village() {
	Ref<WaypointGraph2D> village;
	village.instantiate();
	village->add_point(Vector2(96, 320));
	village->add_point(Vector2(288, 320));
	village->add_point(Vector2(288, 160));
	village->add_point(Vector2(480, 320));
	village->add_point(Vector2(672, 320));
	village->add_point(Vector2(480, 480), 3.0);
	village->connect_points(1, 2);
	village->connect_points(2, 3);
	village->connect_points(2, 4);
	village->connect_points(4, 5);
	village->connect_points(2, 6);
	village->connect_points(6, 5);
	village->connect_points(3, 5, false);
	return village;
}

// Approximate, for ways of a node that is rotated or scaled.
static bool is_way(const PackedVector2Array &p_way, const PackedVector2Array &p_expected) {
	bool matches = p_way.size() == p_expected.size();
	for (int64_t i = 0; matches && i < p_way.size(); i++) {
		matches = p_way[i].is_equal_approx(p_expected[i]);
	}
	if (!matches) {
		MESSAGE(vformat("The way is %s, expected is %s", p_way, p_expected));
	}
	return matches;
}

TEST_CASE("[SceneTree][PathGraph2D] get_astar() has the points and connections of the graph") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	village->set_point_disabled(3);
	roads->set_graph(village);
	CHECK(roads->get_graph() == village);

	Ref<AStar2D> astar = roads->get_astar();
	REQUIRE(astar.is_valid());

	SUBCASE("Same numbers, positions, weights and closed points") {
		CHECK(astar->get_point_count() == 6);
		for (const int64_t id : village->get_point_ids()) {
			REQUIRE(astar->has_point(id));
			CHECK(astar->get_point_position(id) == village->get_point_position(id));
			CHECK(astar->get_point_weight_scale(id) == doctest::Approx(id == 6 ? 3.0 : 1.0));
			CHECK(astar->is_point_disabled(id) == (id == 3));
		}
	}

	SUBCASE("Same connections, both ways and one way") {
		CHECK(astar->are_points_connected(1, 2, false));
		CHECK(astar->are_points_connected(2, 1, false));
		CHECK(astar->are_points_connected(3, 5, false));
		CHECK_FALSE(astar->are_points_connected(5, 3, false));
		CHECK_FALSE(astar->are_points_connected(1, 5));
	}

	SUBCASE("A change of the graph is there at the next call") {
		const int64_t harbor = village->add_point(Vector2(96, 480));
		village->connect_points(1, harbor);
		village->remove_point(6);
		astar = roads->get_astar();
		CHECK(astar->are_points_connected(1, harbor));
		CHECK_FALSE(astar->has_point(6));
		CHECK(astar->get_point_count() == 6);
	}

	SUBCASE("Another graph replaces the points, the old one is no longer watched") {
		Ref<WaypointGraph2D> path;
		path.instantiate();
		path->add_point(Vector2(1, 2));
		roads->set_graph(path);
		CHECK(roads->get_astar()->get_point_count() == 1);
		// A point that only the search has is gone after a rebuild.
		roads->get_astar()->add_point(100, Vector2());
		village->remove_point(1);
		CHECK(roads->get_astar()->has_point(100));
	}

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-14: a script closes and opens a point") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	roads->set_graph(village);

	SUBCASE("Before and after the first search") {
		roads->set_point_disabled(4);
		CHECK(roads->is_point_disabled(4));
		CHECK(roads->get_astar()->is_point_disabled(4));
		roads->set_point_disabled(4, false);
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK_FALSE(roads->get_astar()->is_point_disabled(4));
	}

	SUBCASE("The way avoids the closed bridge") {
		CHECK(roads->get_astar()->get_id_path(1, 5) == PackedInt64Array({ 1, 2, 4, 5 }));
		roads->set_point_disabled(4);
		CHECK(roads->get_astar()->get_id_path(1, 5) == PackedInt64Array({ 1, 2, 3, 5 }));
	}

	SUBCASE("Closing does not build the search again") {
		// A point that only the search has is gone after a rebuild.
		roads->get_astar()->add_point(100, Vector2());
		roads->set_point_disabled(4);
		CHECK(roads->get_astar()->has_point(100));
		village->set_point_position(1, Vector2(90, 320));
		CHECK_FALSE(roads->get_astar()->has_point(100));
	}

	SUBCASE("What the game set wins over the drawn state") {
		village->set_point_disabled(4);
		CHECK(roads->is_point_disabled(4));
		roads->set_point_disabled(4, false);
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK_FALSE(roads->get_astar()->is_point_disabled(4));

		roads->set_point_disabled(2);
		village->set_point_disabled(2, false);
		CHECK(roads->is_point_disabled(2));
		CHECK(roads->get_astar()->is_point_disabled(2));
	}

	SUBCASE("A deleted point is forgotten, also if it comes back") {
		const Dictionary drawn = village->get("_data");
		roads->set_point_disabled(4);
		roads->set_point_disabled(6);
		village->remove_point(4);
		village->set("_data", drawn);
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK(roads->is_point_disabled(6));
	}

	SUBCASE("The same graph changes nothing, another one forgets all closed points") {
		roads->set_point_disabled(4);
		roads->set_graph(village);
		CHECK(roads->is_point_disabled(4));
		roads->set_graph(make_village());
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK_FALSE(roads->get_astar()->is_point_disabled(4));
		roads->set_graph(village);
		CHECK_FALSE(roads->is_point_disabled(4));
	}

	SUBCASE("After a restart the drawn state is back") {
		roads->set_point_disabled(4);
		memdelete(roads);
		roads = memnew(PathGraph2D);
		roads->set_graph(village);
		CHECK_FALSE(roads->is_point_disabled(4));
	}

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-15: closing a point changes neither the graph nor another node") {
	Ref<WaypointGraph2D> village = make_village();
	const Dictionary drawn = village->get("_data");
	PathGraph2D *first = memnew(PathGraph2D);
	PathGraph2D *second = memnew(PathGraph2D);
	first->set_graph(village);
	second->set_graph(village);

	first->set_point_disabled(4);
	CHECK(first->is_point_disabled(4));
	CHECK(first->get_astar()->is_point_disabled(4));
	CHECK_FALSE(second->is_point_disabled(4));
	CHECK_FALSE(second->get_astar()->is_point_disabled(4));
	CHECK_FALSE(village->is_point_disabled(4));
	CHECK(Dictionary(village->get("_data")) == drawn);

	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-18: a wrong call gives one error and changes nothing") {
	Node2D *village_scene = memnew(Node2D);
	village_scene->set_name("Village");
	PathGraph2D *roads = memnew(PathGraph2D);
	roads->set_name("Roads");
	village_scene->add_child(roads);
	SceneTree::get_singleton()->get_root()->add_child(village_scene);

	ErrorCounter errors;
	ERR_PRINT_OFF;

	SUBCASE("No graph") {
		const String message = "The node \"/root/Village/Roads\" has no graph.";
		CHECK(roads->get_astar().is_null());
		CHECK(errors.take(message));
		roads->set_point_disabled(4);
		CHECK(errors.take(message));
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK(errors.take(message));

		// The graph set to null again.
		roads->set_graph(make_village());
		CHECK(roads->get_astar().is_valid());
		roads->set_graph(Ref<WaypointGraph2D>());
		CHECK(errors.count == 0);
		CHECK(roads->get_global_path(Vector2(), Vector2(10, 10), true).is_empty());
		CHECK(errors.take(message));
		CHECK(roads->get_astar().is_null());
		CHECK(errors.take(message));
	}

	SUBCASE("Unknown number") {
		roads->set_graph(make_village());
		roads->set_point_disabled(9);
		CHECK(errors.take("The graph of \"/root/Village/Roads\" has no point 9."));
		CHECK_FALSE(roads->is_point_disabled(9));
		CHECK(errors.take("The graph of \"/root/Village/Roads\" has no point 9."));
		// Too large for the stored numbers, it must not hit point 4.
		roads->set_point_disabled((int64_t(1) << 32) + 4);
		CHECK(errors.take("The graph of \"/root/Village/Roads\" has no point 4294967300."));
		CHECK_FALSE(roads->is_point_disabled(4));
		CHECK_FALSE(roads->get_astar()->has_point(9));
		CHECK(errors.count == 0);
	}

	SUBCASE("A position that is not finite") {
		roads->set_graph(make_village());
		const Vector2 shop = Vector2(672, 320);
		for (const real_t number : { (real_t)Math::NaN, (real_t)Math::INF }) {
			const Vector2 wrong = Vector2(number, 0);
			CHECK(roads->get_global_path(wrong, shop).is_empty());
			CHECK(errors.take(vformat("The node \"/root/Village/Roads\" cannot find a way from %s to %s, both positions must be finite.", wrong, shop)));
			CHECK(roads->get_global_path(shop, wrong, true).is_empty());
			CHECK(errors.take(vformat("The node \"/root/Village/Roads\" cannot find a way from %s to %s, both positions must be finite.", shop, wrong)));
		}
	}

	SUBCASE("A node scaled to 0") {
		roads->set_graph(make_village());
		for (const Vector2 &scale : { Vector2(0, 0), Vector2(1, 0), Vector2(0, 1) }) {
			roads->set_scale(scale);
			CHECK(roads->get_global_path(Vector2(96, 320), Vector2(672, 320)).is_empty());
			CHECK(errors.take("The node \"/root/Village/Roads\" is scaled to 0."));
		}
		// Small is not 0.
		roads->set_scale(Vector2(0.001, 0.001));
		CHECK_FALSE(roads->get_global_path(Vector2(), Vector2(1, 1)).is_empty());
		CHECK(errors.count == 0);
	}

	ERR_PRINT_ON;
	memdelete(village_scene);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-22: a node without a graph or with an empty one has a warning") {
	PathGraph2D *roads = memnew(PathGraph2D);
	PackedStringArray warnings = roads->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "This node has no graph. Click \"Create Graph\" in the toolbar of the 2D view, or set \"Graph\".");

	Ref<WaypointGraph2D> path;
	path.instantiate();
	roads->set_graph(path);
	warnings = roads->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "The graph has no points. Draw them with \"Add Points\" in the 2D view.");

	path->add_point(Vector2());
	CHECK(roads->get_configuration_warnings().is_empty());

	path->clear();
	CHECK(roads->get_configuration_warnings().size() == 1);

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-11, REQ-12: the way starts and ends at the nearest place of a road") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	roads->set_graph(village);

	SUBCASE("From the guard beside the road to the shop") {
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(672, 320)), { Vector2(150, 320), Vector2(288, 320), Vector2(480, 320), Vector2(672, 320) }));
	}

	SUBCASE("Both on one connection, in both directions") {
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(250, 300)), { Vector2(150, 320), Vector2(250, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(250, 300), Vector2(150, 350)), { Vector2(250, 320), Vector2(150, 320) }));
	}

	SUBCASE("Two equal positions become one") {
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(150, 300)), { Vector2(150, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(288, 320), Vector2(288, 320)), { Vector2(288, 320) }));
		// The bridge leads to the shop over a second point at the same position.
		village->add_point(Vector2(672, 320));
		village->disconnect_points(4, 5);
		village->connect_points(4, 7);
		village->connect_points(7, 5);
		CHECK(roads->get_astar()->get_id_path(4, 5) == PackedInt64Array({ 4, 7, 5 }));
		CHECK(is_way(roads->get_global_path(Vector2(480, 320), Vector2(672, 320)), { Vector2(480, 320), Vector2(672, 320) }));
	}

	SUBCASE("A one-way connection only in its direction") {
		const Vector2 high = Vector2(384, 200);
		const Vector2 low = Vector2(576, 280);
		CHECK(is_way(roads->get_global_path(high, low), { high, low }));
		CHECK(is_way(roads->get_global_path(low, high), { low, Vector2(672, 320), Vector2(480, 320), Vector2(288, 320), Vector2(288, 160), high }));
	}

	SUBCASE("A point without a connection is not a road") {
		village->add_point(Vector2(150, 350));
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(96, 320)), { Vector2(150, 320), Vector2(96, 320) }));
	}

	SUBCASE("A moved point counts at the next call") {
		village->set_point_position(1, Vector2(96, 400));
		CHECK(is_way(roads->get_global_path(Vector2(90, 400), Vector2(288, 320)), { Vector2(96, 400), Vector2(288, 320) }));
	}

	SUBCASE("Both between two points, over the ends that cost less") {
		// A square with one connection on each side.
		Ref<WaypointGraph2D> square;
		square.instantiate();
		square->add_point(Vector2(0, 0));
		square->add_point(Vector2(100, 0));
		square->add_point(Vector2(100, 100));
		square->add_point(Vector2(0, 100));
		square->connect_points(1, 2);
		square->connect_points(2, 3);
		square->connect_points(3, 4);
		square->connect_points(4, 1);
		roads->set_graph(square);
		const PackedVector2Array left = { Vector2(40, 0), Vector2(0, 0), Vector2(0, 100), Vector2(40, 100) };
		const PackedVector2Array right = { Vector2(80, 0), Vector2(100, 0), Vector2(100, 100), Vector2(80, 100) };
		CHECK(is_way(roads->get_global_path(left[0], left[3]), left));
		CHECK(is_way(roads->get_global_path(right[0], right[3]), right));

		// Right costs 20 + 260 + 20. Left costs 80 + 100 + 208, because its last piece leads to the slow point too.
		square->set_point_weight_scale(3, 2.6);
		CHECK(is_way(roads->get_global_path(right[0], right[3]), right));
		// Now right costs 20 + 400 + 20, and left 80 + 100 + 80 * 4 = 500. From 60 to 60 it is 480 against 400.
		square->set_point_weight_scale(3, 4.0);
		CHECK(is_way(roads->get_global_path(right[0], right[3]), right));
		CHECK(is_way(roads->get_global_path(Vector2(60, 0), Vector2(60, 100)), { Vector2(60, 0), Vector2(0, 0), Vector2(0, 100), Vector2(60, 100) }));
	}

	SUBCASE("The search has only the points of the graph again after a call") {
		Ref<AStar2D> astar = roads->get_astar();
		roads->get_global_path(Vector2(150, 350), Vector2(576, 330));
		roads->set_point_disabled(5);
		roads->get_global_path(Vector2(150, 350), Vector2(672, 320));
		roads->get_global_path(Vector2(576, 330), Vector2(672, 320), true);
		CHECK(roads->get_astar() == astar);
		CHECK(astar->get_point_ids() == PackedInt64Array({ 1, 2, 3, 4, 5, 6 }));
		CHECK(astar->get_point_connections(1) == PackedInt64Array({ 2 }));
		CHECK(astar->get_point_connections(4) == PackedInt64Array({ 2, 5 }));
		CHECK(astar->get_point_connections(5) == PackedInt64Array({ 4, 6 }));
	}

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-6: a slow point is avoided when another way costs less") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	roads->set_graph(village);

	SUBCASE("A slow point on the way") {
		village->set_point_weight_scale(4, 10.0);
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(672, 320)), { Vector2(150, 320), Vector2(288, 320), Vector2(288, 160), Vector2(672, 320) }));
	}

	SUBCASE("A detour over fast points") {
		Ref<WaypointGraph2D> highway;
		highway.instantiate();
		highway->add_point(Vector2(0, 0));
		highway->add_point(Vector2(100, 0), 0.5);
		highway->add_point(Vector2(100, 100), 0.1);
		highway->add_point(Vector2(200, 0), 0.1);
		highway->connect_points(1, 2);
		highway->connect_points(2, 4);
		highway->connect_points(1, 3);
		highway->connect_points(3, 4);
		roads->set_graph(highway);
		// Straight costs 50 + 10, the detour 14.1 + 14.1.
		CHECK(is_way(roads->get_global_path(Vector2(0, 0), Vector2(200, 0)), { Vector2(0, 0), Vector2(100, 100), Vector2(200, 0) }));
	}

	SUBCASE("A weight of 0, with a closed point and a one-way connection") {
		Ref<WaypointGraph2D> highway;
		highway.instantiate();
		highway->add_point(Vector2(0, 0));
		highway->add_point(Vector2(100, 0), 0.5);
		highway->add_point(Vector2(100, 150), 0.0);
		highway->add_point(Vector2(200, 0), 0.1);
		highway->connect_points(1, 2);
		highway->connect_points(2, 4);
		highway->connect_points(1, 3);
		highway->connect_points(3, 4);
		roads->set_graph(highway);
		const PackedVector2Array over_2 = { Vector2(0, 0), Vector2(100, 0), Vector2(200, 0) };
		const PackedVector2Array over_3 = { Vector2(0, 0), Vector2(100, 150), Vector2(200, 0) };
		// Straight costs 50 + 10, the detour 0 + 18.
		CHECK(is_way(roads->get_global_path(Vector2(0, 0), Vector2(200, 0)), over_3));
		roads->set_point_disabled(3);
		CHECK(is_way(roads->get_global_path(Vector2(0, 0), Vector2(200, 0)), over_2));
		roads->set_point_disabled(3, false);
		CHECK(is_way(roads->get_global_path(Vector2(0, 0), Vector2(200, 0)), over_3));
		// Only from 4 to 3 is left.
		highway->disconnect_points(3, 4, false);
		CHECK(is_way(roads->get_global_path(Vector2(0, 0), Vector2(200, 0)), over_2));
	}

	SUBCASE("The first piece counts the weight of the point it leads to") {
		// Halfway to the ford: turning around is longer, but costs less.
		CHECK(is_way(roads->get_global_path(Vector2(384, 400), Vector2(672, 320)), { Vector2(384, 400), Vector2(288, 320), Vector2(480, 320), Vector2(672, 320) }));
		village->set_point_weight_scale(6, 1.0);
		CHECK(is_way(roads->get_global_path(Vector2(384, 400), Vector2(672, 320)), { Vector2(384, 400), Vector2(480, 480), Vector2(672, 320) }));
	}

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-7: no way leads through a closed point") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	roads->set_graph(village);
	roads->set_point_disabled(4);

	SUBCASE("The way takes the cliff, then the ford") {
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(672, 320)), { Vector2(150, 320), Vector2(288, 320), Vector2(288, 160), Vector2(672, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(672, 320), Vector2(96, 320)), { Vector2(672, 320), Vector2(480, 480), Vector2(288, 320), Vector2(96, 320) }));
	}

	SUBCASE("Off the closed bridge to each open side, but not across") {
		CHECK(is_way(roads->get_global_path(Vector2(480, 320), Vector2(96, 320)), { Vector2(480, 320), Vector2(288, 320), Vector2(96, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(480, 320), Vector2(672, 320)), { Vector2(480, 320), Vector2(672, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(480, 320), Vector2(400, 320)), { Vector2(480, 320), Vector2(400, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(400, 320), Vector2(560, 320)), { Vector2(400, 320), Vector2(288, 320), Vector2(288, 160), Vector2(672, 320), Vector2(560, 320) }));
	}

	SUBCASE("A way ends at the closed bridge") {
		CHECK(is_way(roads->get_global_path(Vector2(96, 320), Vector2(480, 320)), { Vector2(96, 320), Vector2(288, 320), Vector2(480, 320) }));
	}

	SUBCASE("A connection with both ends closed is not a road") {
		roads->set_point_disabled(4, false);
		roads->set_point_disabled(1);
		roads->set_point_disabled(2);
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(672, 320)), { Vector2(288, 320), Vector2(480, 320), Vector2(672, 320) }));
	}

	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-13: without a way the result is empty, or leads as far as possible") {
	PathGraph2D *roads = memnew(PathGraph2D);
	Ref<WaypointGraph2D> village = make_village();
	roads->set_graph(village);
	ErrorCounter errors;

	SUBCASE("Bridge, cliff and ford closed") {
		roads->set_point_disabled(3);
		roads->set_point_disabled(4);
		roads->set_point_disabled(6);
		CHECK(roads->get_global_path(Vector2(150, 350), Vector2(672, 320)).is_empty());
		CHECK(is_way(roads->get_global_path(Vector2(150, 350), Vector2(672, 320), true), { Vector2(150, 320), Vector2(288, 320) }));
	}

	SUBCASE("The nearest point is not always the last one of the road") {
		roads->set_point_disabled(4);
		roads->set_point_disabled(6);
		// Nobody climbs up the cliff.
		CHECK(roads->get_global_path(Vector2(672, 320), Vector2(96, 320)).is_empty());
		CHECK(is_way(roads->get_global_path(Vector2(672, 320), Vector2(96, 320), true), { Vector2(672, 320) }));
		CHECK(is_way(roads->get_global_path(Vector2(384, 200), Vector2(96, 320), true), { Vector2(384, 200), Vector2(672, 320) }));
	}

	SUBCASE("With a way, the partial path is the whole way") {
		CHECK(roads->get_global_path(Vector2(150, 350), Vector2(672, 320), true) == roads->get_global_path(Vector2(150, 350), Vector2(672, 320)));
	}

	SUBCASE("No road at all") {
		for (const int64_t id : village->get_point_ids()) {
			roads->set_point_disabled(id);
		}
		CHECK(roads->get_global_path(Vector2(150, 350), Vector2(672, 320), true).is_empty());

		Ref<WaypointGraph2D> path;
		path.instantiate();
		roads->set_graph(path);
		CHECK(roads->get_global_path(Vector2(150, 350), Vector2(672, 320), true).is_empty());
		path->add_point(Vector2(150, 350));
		CHECK(roads->get_global_path(Vector2(150, 350), Vector2(672, 320), true).is_empty());
	}

	CHECK(errors.count == 0);
	memdelete(roads);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-16: the way fits a node that is moved, rotated or scaled") {
	Node2D *village_scene = memnew(Node2D);
	PathGraph2D *roads = memnew(PathGraph2D);
	village_scene->add_child(roads);
	village_scene->set_position(Vector2(500, -200));

	SUBCASE("The way of the guide, seen from the world") {
		roads->set_graph(make_village());
		roads->set_position(Vector2(40, 30));
		roads->set_rotation(Math::deg_to_rad(30.0));
		roads->set_scale(Vector2(2, 2));
		PackedVector2Array expected;
		for (const Vector2 &position : { Vector2(150, 320), Vector2(288, 320), Vector2(480, 320), Vector2(672, 320) }) {
			expected.push_back(roads->to_global(position));
		}
		CHECK(is_way(roads->get_global_path(roads->to_global(Vector2(150, 350)), roads->to_global(Vector2(672, 320))), expected));

		// The node moves on, the graph stays.
		village_scene->set_position(Vector2());
		CHECK(roads->get_global_path(roads->to_global(Vector2(150, 350)), roads->to_global(Vector2(672, 320)))[0].is_equal_approx(roads->to_global(Vector2(150, 320))));
	}

	SUBCASE("The nearest road is the nearest one in the world") {
		Ref<WaypointGraph2D> path;
		path.instantiate();
		path->add_point(Vector2(0, 0));
		path->add_point(Vector2(0, 100));
		path->add_point(Vector2(1, 60));
		path->add_point(Vector2(100, 60));
		path->connect_points(1, 2);
		path->connect_points(3, 4);
		roads->set_graph(path);
		roads->set_scale(Vector2(10, 1));
		const Vector2 guard = roads->to_global(Vector2(5, 50));
		CHECK(is_way(roads->get_global_path(guard, guard), { roads->to_global(Vector2(5, 60)) }));
	}

	memdelete(village_scene);
}

TEST_CASE("[SceneTree][PathGraph2D] REQ-21: the node is drawn again after every change") {
	ErrorCounter errors;
	SceneTree *tree = SceneTree::get_singleton();
	const bool paths_hint = tree->is_debugging_paths_hint();
	tree->set_debug_paths_hint(true);

	Ref<WaypointGraph2D> village = make_village();
	PathGraph2D *roads = memnew(PathGraph2D);
	tree->get_root()->add_child(roads);
	MessageQueue::get_singleton()->flush();

	SIGNAL_WATCH(roads, "draw");
	Array once;
	once.push_back(Array());

	roads->set_graph(village);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("draw", once);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("draw");

	SUBCASE("A point is closed and opened") {
		roads->set_point_disabled(4);
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
		roads->set_point_disabled(4, false);
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
	}

	SUBCASE("The graph changes") {
		village->set_point_position(6, Vector2(480, 400));
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
		village->set_point_disabled(4);
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
		// A one-way connection without a length has no arrow.
		village->set_point_position(3, village->get_point_position(5));
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
		village->clear();
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
	}

	SUBCASE("The graph is taken away, and its changes no longer count") {
		roads->set_graph(Ref<WaypointGraph2D>());
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("draw", once);
		village->set_point_disabled(4);
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK_FALSE("draw");
	}

	CHECK(errors.count == 0);
	SIGNAL_UNWATCH(roads, "draw");
	memdelete(roads);
	tree->set_debug_paths_hint(paths_hint);
}

} // namespace TestPathGraph2D
