/**************************************************************************/
/*  test_environment_transition_area.cpp                                  */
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

TEST_FORCE_LINK(test_environment_transition_area)

#if !defined(_3D_DISABLED) && (!defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED))

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/world_environment.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/environment_transition.h"
#include "tests/test_tools.h"

#ifndef PHYSICS_2D_DISABLED
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/character_body_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/environment_transition_area_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/resources/2d/concave_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/physics_2d/physics_server_2d_dummy.h"
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/animatable_body_3d.h"
#include "scene/3d/physics/character_body_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/environment_transition_area_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"
#endif // PHYSICS_3D_DISABLED

namespace TestEnvironmentTransitionArea {

#define CHECK_NEAR(m_what, m_value, m_expected) \
	CHECK_MESSAGE(Math::abs(double(m_value) - double(m_expected)) < 0.0001, (m_what), ": ", double(m_value), ", expected ", double(m_expected))

enum BodyKind {
	BODY_CHARACTER,
	BODY_RIGID,
	BODY_STATIC,
	BODY_ANIMATABLE,
};

static int finished_count = 0;

static void _on_finished(Environment *p_environment) {
	finished_count++;
}

static Ref<EnvironmentTransition> _make_transition(float p_duration) {
	Ref<EnvironmentTransition> transition;
	transition.instantiate();
	transition->set_duration(p_duration);
	return transition;
}

static Ref<Environment> _make_look(float p_fog_density) {
	Ref<Environment> look;
	look.instantiate();
	look->set_background(Environment::BG_CANVAS);
	look->set_fog_enabled(true);
	look->set_fog_density(p_fog_density);
	return look;
}

// The dimensions with a physics server: true is 2D.
static LocalVector<bool> _get_dimensions() {
	LocalVector<bool> dimensions;
#ifndef PHYSICS_3D_DISABLED
	if (!Object::cast_to<PhysicsServer3DDummy>(PhysicsServer3D::get_singleton())) {
		dimensions.push_back(false);
	}
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
	if (!Object::cast_to<PhysicsServer2DDummy>(PhysicsServer2D::get_singleton())) {
		dimensions.push_back(true);
	}
#endif // PHYSICS_2D_DISABLED
	if (dimensions.is_empty()) {
		MESSAGE("Not tested: this build has no physics server.");
	}
	return dimensions;
}

// The field with areas and bodies on one line, in meters (2D: 100 pixels each). The time moves only by frames() and wait().
struct Stage {
	bool is_2d = false;
	Ref<Environment> field = _make_look(0.08);
	Ref<Environment> city = _make_look(0.01);
	Ref<Environment> forest = _make_look(0.05);
	Ref<Environment> tavern = _make_look(0.02);
	Ref<EnvironmentTransition> in_3s = _make_transition(3.0);
	Ref<EnvironmentTransition> out_8s = _make_transition(8.0);
	Node *scene = memnew(Node);
	WorldEnvironment *world = nullptr;

	explicit Stage(bool p_is_2d, bool p_has_world = true) :
			is_2d(p_is_2d) {
		SceneTree *tree = SceneTree::get_singleton();
		tree->get_root()->add_child(scene);
		tree->set_current_scene(scene);
		finished_count = 0;
		if (p_has_world) {
			world = memnew(WorldEnvironment);
			world->set_environment(field);
			world->connect("transition_finished", callable_mp_static(&_on_finished));
			scene->add_child(world);
		}
	}

	~Stage() {
		SceneTree::get_singleton()->set_pause(false);
		SceneTree::get_singleton()->set_current_scene(nullptr);
		memdelete(scene);
	}

	void add_box(Node *p_object, double p_from, double p_to) const {
#ifndef PHYSICS_2D_DISABLED
		if (is_2d) {
			Ref<RectangleShape2D> rectangle;
			rectangle.instantiate();
			rectangle->set_size(Vector2(p_to - p_from, 4) * 100);
			CollisionShape2D *shape_node = memnew(CollisionShape2D);
			shape_node->set_shape(rectangle);
			shape_node->set_position(Vector2((p_from + p_to) * 50, 0));
			p_object->add_child(shape_node);
		}
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
		if (!is_2d) {
			Ref<BoxShape3D> box;
			box.instantiate();
			box->set_size(Vector3(p_to - p_from, 4, 4));
			CollisionShape3D *shape_node = memnew(CollisionShape3D);
			shape_node->set_shape(box);
			shape_node->set_position(Vector3((p_from + p_to) * 0.5, 0, 0));
			p_object->add_child(shape_node);
		}
#endif // PHYSICS_3D_DISABLED
	}

	// Built in code, and set through the bound properties.
	Node *add_area(double p_from, double p_to, const Ref<Environment> &p_enter, const Ref<Environment> &p_exit = Ref<Environment>()) const {
		Node *area = Object::cast_to<Node>(ClassDB::instantiate(is_2d ? "EnvironmentTransitionArea2D" : "EnvironmentTransitionArea3D"));
		area->set("enter_environment", p_enter);
		area->set("enter_transition", in_3s);
		area->set("exit_environment", p_exit);
		area->set("exit_transition", out_8s);
		add_box(area, p_from, p_to);
		scene->add_child(area);
		return area;
	}

	Node *add_body(double p_position, BodyKind p_kind = BODY_CHARACTER) const {
		const char *kinds[] = { "CharacterBody", "RigidBody", "StaticBody", "AnimatableBody" };
		Node *body = Object::cast_to<Node>(ClassDB::instantiate(String(kinds[p_kind]) + (is_2d ? "2D" : "3D")));
		if (p_kind == BODY_RIGID) {
			body->set("gravity_scale", 0.0);
		}
		add_box(body, -0.4, 0.4);
		move(body, p_position);
		scene->add_child(body);
		return body;
	}

	void move(Node *p_body, double p_position) const {
		if (is_2d) {
			p_body->set("position", Vector2(p_position * 100, 0));
		} else {
			p_body->set("position", Vector3(p_position, 0, 0));
		}
	}

	// Physics frames in the order of the main loop. Five are enough for a body to be reported and for the wait of an area.
	void frames(int p_count = 5) const {
		const double step = 1.0 / 60.0;
		for (int i = 0; i < p_count; i++) {
#ifndef PHYSICS_3D_DISABLED
			PhysicsServer3D::get_singleton()->sync();
			PhysicsServer3D::get_singleton()->flush_queries();
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
			PhysicsServer2D::get_singleton()->sync();
			PhysicsServer2D::get_singleton()->flush_queries();
#endif // PHYSICS_2D_DISABLED
			SceneTree::get_singleton()->physics_process(step);
#ifndef PHYSICS_3D_DISABLED
			PhysicsServer3D::get_singleton()->end_sync();
			PhysicsServer3D::get_singleton()->step(step);
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
			PhysicsServer2D::get_singleton()->end_sync();
			PhysicsServer2D::get_singleton()->step(step);
#endif // PHYSICS_2D_DISABLED
		}
	}

	void walk(Node *p_body, double p_position) const {
		move(p_body, p_position);
		frames();
	}

	void wait(double p_seconds) const { SceneTree::get_singleton()->process(p_seconds); }
	Ref<Environment> shown() const { return SceneTree::get_singleton()->get_root()->get_world_3d()->get_environment(); }
	float fog() const { return shown().is_valid() ? shown()->get_fog_density() : -1.0f; }
	Ref<Environment> target() const { return world->get_environment(); }
};

TEST_CASE("[SceneTree][EnvironmentTransitionArea] enter_starts_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		Node *body = stage.add_body(-5);
		stage.frames();
		CHECK_MESSAGE(stage.shown() == stage.field, "Nothing starts before the walk.");

		stage.walk(body, 5);
		stage.wait(1.5);
		CHECK_NEAR("Fog halfway in", stage.fog(), 0.045);
		stage.wait(1.55);
		CHECK_MESSAGE(stage.shown() == stage.city, "The city shows after 3 s.");

		stage.walk(body, -5);
		stage.wait(7.95);
		CHECK_MESSAGE(stage.world->is_transitioning(), "The way out still runs just before 8 s.");
		stage.wait(0.1);
		CHECK_MESSAGE(stage.shown() == stage.field, "The field shows after 8 s.");

		area->set("enter_transition", Variant());
		stage.walk(body, 5);
		stage.wait(0.5);
		CHECK_NEAR("Fog after 0.5 s with no transition", stage.fog(), 0.045);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] change_during_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_area(0, 10, stage.city, stage.field);
		Node *body = stage.add_body(-5);
		stage.walk(body, 5);
		stage.wait(1.5);
		stage.walk(body, -5);
		CHECK_NEAR("Fog at the turn", stage.fog(), 0.045);
		stage.wait(8.0);
		REQUIRE_MESSAGE(stage.shown() == stage.field, "The way back ends at the field.");

		finished_count = 0;
		for (int i = 0; i < 10; i++) {
			stage.walk(body, i % 2 == 0 ? 5 : -5);
			stage.wait(0.1);
		}
		CHECK_MESSAGE(stage.target() == stage.field, "The last of 10 crossings decides.");
		stage.wait(7.85);
		CHECK_MESSAGE(stage.world->is_transitioning(), "It runs its own 8 s.");
		stage.wait(0.1);
		CHECK_MESSAGE(stage.shown() == stage.field, "It ends at the field.");
		CHECK_MESSAGE(finished_count == 1, "10 crossings end as one change, not ", finished_count, ".");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] required_bodies_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		stage.add_body(2, BODY_STATIC);
		stage.add_body(4, BODY_ANIMATABLE);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "Static and animatable bodies never count.");

		area->set("required_bodies", 2);
		Node *player = stage.add_body(6);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "One of two bodies starts nothing.");
		stage.add_body(8, BODY_RIGID);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.city, "The second body, a rigid one, starts the enter.");
		stage.walk(player, -5);
		CHECK_MESSAGE(stage.target() == stage.field, "The exit starts when one is left.");

		area->set("required_bodies", 0);
		CHECK_MESSAGE(int(area->get("required_bodies")) == 1, "Below 1 is stored as 1.");
		CHECK_MESSAGE(stage.target() == stage.city, "From 2 to 1 with one body inside starts the enter at once.");
		area->set("required_bodies", 2);
		CHECK_MESSAGE(stage.target() == stage.field, "From 1 to 2 starts the exit at once.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] start_inside_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_area(0, 10, stage.city, stage.field);
		stage.add_area(4, 6, stage.tavern, stage.city);
		stage.add_area(20, 30, stage.forest);
		Node *body = stage.add_body(5);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.tavern, "A start in the tavern ends at the tavern, the lower area.");
		stage.wait(1.5);
		CHECK_NEAR("Fog halfway after a start inside", stage.fog(), 0.05);

		stage.walk(body, 25);
		CHECK_MESSAGE(stage.target() == stage.forest, "A teleport from the tavern into the forest ends at the forest.");
		stage.walk(body, 5);
		CHECK_MESSAGE(stage.target() == stage.tavern, "A teleport back into the tavern ends at the tavern.");
		stage.walk(body, -5);
		CHECK_MESSAGE(stage.target() == stage.field, "A teleport into the open field ends at the field.");

		stage.walk(body, 5);
		stage.move(body, -5);
		stage.world->set_environment(stage.field);
		for (int i = 0; i < 5; i++) {
			stage.frames(1);
			stage.wait(0.1);
			CHECK_NEAR("Fog with the look set in the step of the teleport", stage.fog(), 0.08);
		}
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] missing_setup_warning_check") {
	const String nothing_set = "On Enter and On Exit have no Environment, so this area changes nothing. Set an Environment in one of them.";
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, Ref<Environment>());
		CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ nothing_set }), "Both events are empty.");
		area->set("exit_environment", stage.city);
		CHECK_MESSAGE(area->get_configuration_warnings().is_empty(), "One event and a solid shape are enough.");

#ifndef PHYSICS_3D_DISABLED
		if (!is_2d) {
			CollisionShape3D *walls = memnew(CollisionShape3D);
			walls->set_name("Walls");
			walls->set_shape(memnew(ConcavePolygonShape3D));
			area->add_child(walls);
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "The shape of \"Walls\" is a ConcavePolygonShape3D. It is hollow: only its surface is found, not a body in the middle. Use a CollisionPolygon3D or a BoxShape3D instead." }), "The 3D shape is hollow.");
		}
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
		if (is_2d) {
			Ref<Environment> sky_look;
			sky_look.instantiate();
			sky_look->set_background(Environment::BG_SKY);
			area->set("enter_environment", sky_look);
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "On Enter: the Environment has the background mode Sky. In 2D an Environment only shows with the mode Canvas." }), "The look of On Enter is not Canvas.");
			area->set("enter_environment", Variant());

			CollisionShape2D *walls = memnew(CollisionShape2D);
			walls->set_name("Walls");
			walls->set_shape(memnew(ConcavePolygonShape2D));
			area->add_child(walls);
			CollisionPolygon2D *outline = memnew(CollisionPolygon2D);
			outline->set_name("Outline");
			outline->set_polygon({ Vector2(), Vector2(100, 0), Vector2(0, 100) });
			area->add_child(outline);
			const String hollow_shape = "The shape of \"Walls\" is a ConcavePolygonShape2D. It is hollow: only its edges are found, not a body in the middle. Use a CollisionPolygon2D in the build mode Solids or a RectangleShape2D instead.";
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ hollow_shape }), "The 2D shape is hollow, a solid polygon is not.");
			outline->set_build_mode(CollisionPolygon2D::BUILD_SEGMENTS);
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ hollow_shape, "\"Outline\" is a CollisionPolygon2D in the build mode Segments. It is hollow: only its edges are found, not a body in the middle. Set Build Mode to Solids." }), "The 2D polygon is hollow.");
		}
#endif // PHYSICS_2D_DISABLED
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] same_environment_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_area(0, 10, stage.city);
		Node *second = stage.add_area(6, 16, stage.city);
		second->set("enter_transition", stage.out_8s);
		Node *body = stage.add_body(3);
		stage.frames();
		stage.wait(1.5);
		stage.walk(body, 8);
		stage.wait(1.5);
		CHECK_MESSAGE(stage.shown() == stage.city, "The second area does not start the change again: it ends at 3 s.");
		stage.walk(body, 3);
		stage.walk(body, 8);
		CHECK_FALSE_MESSAGE(stage.world->is_transitioning(), "Nothing starts when the city shows already.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] overlapping_areas_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *city = stage.add_area(0, 10, stage.city);
		stage.add_area(4, 6, stage.tavern, stage.city);
		stage.add_area(12, 20, stage.forest);
		Node *body = stage.add_body(-5);
		stage.walk(body, 2);
		stage.walk(body, 5);
		CHECK_MESSAGE(stage.target() == stage.tavern, "The tavern inside the city.");
		stage.walk(body, 8);
		CHECK_MESSAGE(stage.target() == stage.city, "Out of the tavern the city is back.");
		stage.walk(body, 11);
		CHECK_MESSAGE(stage.target() == stage.city, "An empty On Exit keeps the look in the gap.");
		stage.walk(body, 15);
		CHECK_MESSAGE(stage.target() == stage.forest, "The forest beside the city.");
		stage.walk(body, 11);
		stage.walk(body, 8);
		CHECK_MESSAGE(stage.target() == stage.city, "The city on the way back.");

		// A second box of the city area, 30 m away. An event would replace the look that was set by hand.
		city->set("exit_environment", stage.field);
		stage.add_box(city, 40, 50);
		stage.world->set_environment(stage.forest);
		stage.walk(body, 45);
		CHECK_MESSAGE(stage.target() == stage.forest, "A jump from box to box of one area starts nothing.");
	}

	if (_get_dimensions().size() == 2) {
		// Both areas lose their body in one step, the upper one first. In the tree order the upper one is the last.
		Stage stage(true);
		Node *upper = stage.add_area(0, 10, stage.city, stage.field);
		stage.add_body(5);
		stage.is_2d = false;
		Node *lower = stage.add_area(0, 10, stage.tavern, stage.forest);
		stage.add_body(5);
		stage.frames();
		upper->set("monitoring", false);
		lower->set("monitoring", false);
		stage.frames(1);
		CHECK_MESSAGE(stage.target() == stage.field, "2D and 3D areas share one order in a frame.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] area_removed_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		stage.add_body(5);
		stage.frames();
		stage.wait(1.5);
		ErrorDetector errors;
		memdelete(area);
		stage.frames();
		stage.wait(1.5);
		CHECK_MESSAGE(stage.shown() == stage.city, "The change of a removed area ends at 3 s.");
		CHECK_FALSE_MESSAGE(errors.has_error, "Removing the area prints no error.");

		area = stage.add_area(0, 10, stage.forest, stage.field);
		stage.frames();
		stage.world->set_environment(stage.city);
		Node *level = memnew(Node);
		stage.scene->add_child(level);
		area->reparent(level);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Moved to another parent it enters anew.");

		stage.scene->remove_child(level);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "A removed level fires no exit.");
		memdelete(level);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] pause_holds_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		SceneTree *tree = SceneTree::get_singleton();
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		Node *body = stage.add_body(5);
		stage.frames();
		stage.wait(1.5);
		tree->set_pause(true);
		stage.frames();
		stage.wait(5.0);
		CHECK_NEAR("Fog in the pause", stage.fog(), 0.045);
		tree->set_pause(false);
		stage.frames();
		stage.wait(1.5);
		CHECK_MESSAGE(stage.shown() == stage.city, "The change goes on after the pause.");

		// An event would replace the look that was set by hand.
		stage.world->set_environment(stage.forest);
		tree->set_pause(true);
		stage.frames();
		tree->set_pause(false);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "A pause fires nothing.");
		area->set_process_mode(Node::PROCESS_MODE_DISABLED);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Switching the area off fires nothing.");
		area->set_process_mode(Node::PROCESS_MODE_INHERIT);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Switching the area on fires nothing.");

		// An area that also processes in the pause is switched off and on again during it.
		area->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		stage.frames();
		tree->set_pause(true);
		area->set_process_mode(Node::PROCESS_MODE_DISABLED);
		stage.frames();
		area->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Switched on again in the pause it fires nothing.");
		tree->set_pause(false);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "It fires nothing after that pause.");
		area->set_process_mode(Node::PROCESS_MODE_INHERIT);
		stage.frames();

		tree->set_pause(true);
		stage.walk(body, -5);
		CHECK_MESSAGE(stage.target() == stage.forest, "A body moved out in the pause waits.");
		tree->set_pause(false);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "It fires the exit after the pause.");
		stage.world->set_environment(stage.forest);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "It fires the exit only once.");

		stage.walk(body, 5);
		area->set_process_mode(Node::PROCESS_MODE_DISABLED);
		stage.walk(body, -5);
		CHECK_MESSAGE(stage.target() == stage.city, "A switched off area does not see the way out.");
		area->set_process_mode(Node::PROCESS_MODE_INHERIT);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "Switched on again it fires the exit.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] no_active_environment_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		const Ref<World3D> world_3d = SceneTree::get_singleton()->get_root()->get_world_3d();
		const Ref<Environment> old_fallback = world_3d->get_fallback_environment();
		for (const bool has_fallback : { false, true }) {
			INFO("Default environment of the project: ", has_fallback);
			Stage stage(is_2d, false);
			world_3d->set_fallback_environment(has_fallback ? stage.field : Ref<Environment>());
			ErrorDetector errors;
			Node *area = stage.add_area(0, 10, stage.city);
			stage.add_body(5);
			const int visible_children = stage.scene->get_child_count(false);
			stage.frames();
			if (has_fallback) {
				CHECK_NEAR("Fog at the start", stage.fog(), 0.08);
			}
			stage.wait(3.05);
			CHECK_MESSAGE(stage.shown() == stage.city, "The scene reaches the city.");
			CHECK_FALSE_MESSAGE(errors.has_error, "No error is printed.");
			CHECK_MESSAGE(stage.scene->get_child_count(true) == visible_children + 1, "The current scene has one node more.");
			CHECK_MESSAGE(stage.scene->get_child_count(false) == visible_children, "It is an internal node.");
			memdelete(area);
			CHECK_MESSAGE(stage.shown() == stage.city, "The look stays without the area.");
		}
		world_3d->set_fallback_environment(old_fallback);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] body_freed_inside_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		for (const bool in_pause : { false, true }) {
			INFO("Freed in a pause: ", in_pause);
			Node *body = stage.add_body(5);
			stage.frames();
			CHECK_MESSAGE(stage.target() == stage.city, "A new body enters.");
			SceneTree::get_singleton()->set_pause(in_pause);
			memdelete(body);
			stage.frames();
			SceneTree::get_singleton()->set_pause(false);
			stage.frames();
			CHECK_MESSAGE(stage.target() == stage.field, "A freed body fires the exit.");
			stage.world->set_environment(stage.forest);
			stage.frames();
			CHECK_MESSAGE(stage.target() == stage.forest, "It fires the exit only once.");
		}

		stage.add_body(5);
		stage.frames();
		area->set("monitoring", false);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "Monitoring off fires the exit.");
		stage.world->set_environment(stage.forest);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Monitoring off fires the exit only once.");
		area->set("monitoring", true);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.city, "Monitoring on fires the enter.");
		stage.world->set_environment(stage.forest);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.forest, "Monitoring on fires the enter only once.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransitionArea] inspector_fields_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = Object::cast_to<Node>(ClassDB::instantiate(is_2d ? "EnvironmentTransitionArea2D" : "EnvironmentTransitionArea3D"));
		List<PropertyInfo> properties;
		ClassDB::get_property_list(area->get_class_name(), &properties, true);
		PackedStringArray rows;
		for (const PropertyInfo &property : properties) {
			if (property.usage & PROPERTY_USAGE_GROUP) {
				rows.push_back(vformat("[%s|%s]", property.name, property.hint_string));
			} else if (property.usage & PROPERTY_USAGE_EDITOR) {
				rows.push_back(property.name);
				const Variant value = area->get(property.name);
				if (property.name == "required_bodies") {
					CHECK_MESSAGE(value.get_type() == Variant::INT, "The number of required bodies is an int.");
				} else {
					// An empty field is an object that is null, not a value of the type Nil.
					CHECK_MESSAGE((value.get_type() == Variant::OBJECT && value.operator Object *() == nullptr), "A new area has an empty ", property.name, ".");
				}
			}
		}
		CHECK_MESSAGE(String(" ").join(rows) == "[On Enter|enter_,0,unfoldable] enter_environment enter_transition [On Exit|exit_,0,unfoldable] exit_environment exit_transition [Trigger|] required_bodies", "The rows of the inspector: ", String(" ").join(rows));
		memdelete(area);

#ifdef TOOLS_ENABLED
		Engine::get_singleton()->set_editor_hint(true);
		stage.add_area(0, 10, stage.city, stage.forest);
		Node *body = stage.add_body(5);
		stage.frames();
		CHECK_MESSAGE(stage.target() == stage.field, "Nothing fires in the editor on the way in.");
		stage.walk(body, -5);
		CHECK_MESSAGE(stage.target() == stage.field, "Nothing fires in the editor on the way out.");
		Engine::get_singleton()->set_editor_hint(false);
#endif // TOOLS_ENABLED
	}
}

#ifndef PHYSICS_2D_DISABLED
TEST_CASE("[SceneTree][EnvironmentTransitionArea] canvas_glow_change_check") {
	if (!_get_dimensions().has(true)) {
		return;
	}
	Stage stage(true);
	stage.city->set_glow_enabled(true);
	stage.city->set_glow_intensity(0.8);
	stage.city->set_adjustment_enabled(true);
	stage.city->set_adjustment_brightness(1.4);
	stage.add_area(0, 10, stage.city);
	stage.add_body(5);
	stage.frames();
	stage.wait(1.5);
	CHECK_NEAR("Glow intensity halfway through the door", stage.shown()->get_glow_intensity(), 0.4);
	CHECK_NEAR("Brightness halfway through the door", stage.shown()->get_adjustment_brightness(), 1.2);
}
#endif // PHYSICS_2D_DISABLED

TEST_CASE("[SceneTree][EnvironmentTransitionArea] change_frame_cost_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area(0, 10, stage.city, stage.field);
		stage.frames();
		CHECK_FALSE_MESSAGE((area->is_physics_processing_internal() || area->is_processing_internal()), "A waiting area runs no code per frame.");
		area->set_process_mode(Node::PROCESS_MODE_DISABLED);
		area->set_process_mode(Node::PROCESS_MODE_INHERIT);
		CHECK_MESSAGE(area->is_physics_processing_internal(), "Switched on again it waits.");
		stage.frames();
		CHECK_FALSE_MESSAGE(area->is_physics_processing_internal(), "After two physics frames nothing runs any more.");
	}
}

} // namespace TestEnvironmentTransitionArea

#endif // !defined(_3D_DISABLED) && (!defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED))
