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

#include "scene/2d/path_graph_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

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

} // namespace TestPathGraph2D
