/**************************************************************************/
/*  test_collision_chunk_2d.cpp                                           */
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

TEST_FORCE_LINK(test_collision_chunk_2d)

#ifndef PHYSICS_2D_DISABLED

#include "core/object/callable_mp.h"
#include "scene/2d/physics/area_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/physics_material.h"
#include "scene/resources/world_2d.h"
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/physics_2d/physics_server_2d_dummy.h"

#ifndef NAVIGATION_2D_DISABLED
#include "scene/resources/2d/navigation_mesh_source_geometry_data_2d.h"
#include "scene/resources/2d/navigation_polygon.h"
#endif // NAVIGATION_2D_DISABLED

namespace TestCollisionChunk2D {

static int hook_calls = 0;
static Object *hook_body = nullptr;

static void _on_wall_changed(Object *p_body) {
	hook_calls++;
	hook_body = p_body;
}

static Callable _make_hook() {
	hook_calls = 0;
	hook_body = nullptr;
	return callable_mp_static(&_on_wall_changed);
}

// Returns the calls since the last time.
static int _take_calls() {
	SceneTree::get_singleton()->flush_transform_notifications();
	const int calls = hook_calls;
	hook_calls = 0;
	return calls;
}

// Hits and physics parameters need a real physics server.
static bool _has_physics() {
	return Object::cast_to<PhysicsServer2DDummy>(PhysicsServer2D::get_singleton()) == nullptr;
}

static CollisionShape2D *_add_box(CollisionObject2D *p_parent, const Vector2 &p_position) {
	Ref<RectangleShape2D> rectangle;
	rectangle.instantiate();
	rectangle->set_size(Vector2(20, 20));
	CollisionShape2D *box = memnew(CollisionShape2D);
	box->set_shape(rectangle);
	box->set_position(p_position);
	p_parent->add_child(box);
	return box;
}

static bool _is_hit(const Vector2 &p_point, bool p_areas = false) {
	SceneTree::get_singleton()->flush_transform_notifications();
	// A step hands changed shapes over to the space.
	PhysicsServer2D::get_singleton()->step(0.01);

	PhysicsDirectSpaceState2D *space = SceneTree::get_singleton()->get_root()->get_world_2d()->get_direct_space_state();
	REQUIRE(space != nullptr);
	PS2DT::PointParameters parameters;
	parameters.position = p_point;
	parameters.collide_with_bodies = !p_areas;
	parameters.collide_with_areas = p_areas;
	PS2DT::ShapeResult result;
	return space->intersect_point(parameters, &result, 1) > 0;
}

TEST_CASE("[SceneTree][CollisionChunk2D] A resting wall is not hit until the end of the rest") {
	if (!_has_physics()) {
		return;
	}

	StaticBody2D *wall = memnew(StaticBody2D);
	CollisionShape2D *box = _add_box(wall, Vector2());
	SceneTree::get_singleton()->get_root()->add_child(wall);
	CHECK_FALSE(wall->is_chunk_resting());
	CHECK(_is_hit(Vector2()));

	wall->set_chunk_hook(_make_hook());
	CHECK(wall->is_chunk_resting());
	CHECK_FALSE(_is_hit(Vector2()));
	CHECK_FALSE(box->is_disabled());
	CHECK_FALSE(wall->is_shape_owner_disabled(0));
	CHECK(wall->get_collision_layer() == 1);
	CHECK(_take_calls() == 0);

	wall->set_chunk_hook(Callable());
	CHECK_FALSE(wall->is_chunk_resting());
	CHECK(_is_hit(Vector2()));
	CHECK_FALSE(box->is_disabled());
	CHECK(_take_calls() == 0);

	memdelete(wall);
}

TEST_CASE("[SceneTree][CollisionChunk2D] New, switched and removed shapes stay off while the wall rests") {
	if (!_has_physics()) {
		return;
	}

	StaticBody2D *wall = memnew(StaticBody2D);
	CollisionShape2D *first = _add_box(wall, Vector2());
	CollisionShape2D *second = _add_box(wall, Vector2(100, 0));
	SceneTree::get_singleton()->get_root()->add_child(wall);
	wall->set_chunk_hook(_make_hook());

	_add_box(wall, Vector2(200, 0));
	CHECK_FALSE(_is_hit(Vector2(200, 0)));

	second->set_disabled(true);
	second->set_disabled(false);
	CHECK_FALSE(_is_hit(Vector2(100, 0)));
	second->set_disabled(true);

	memdelete(first);
	CHECK_FALSE(_is_hit(Vector2()));
	CHECK_FALSE(_is_hit(Vector2(100, 0)));
	CHECK_FALSE(_is_hit(Vector2(200, 0)));

	wall->set_chunk_hook(Callable());
	CHECK_FALSE(_is_hit(Vector2()));
	CHECK_FALSE_MESSAGE(_is_hit(Vector2(100, 0)), "A shape that the game switched off stays off.");
	CHECK(_is_hit(Vector2(200, 0)));

	memdelete(wall);
}

TEST_CASE("[SceneTree][CollisionChunk2D] A wall gets its shapes back after its chunk was freed") {
	if (!_has_physics()) {
		return;
	}

	StaticBody2D *wall = memnew(StaticBody2D);
	_add_box(wall, Vector2());
	SceneTree::get_singleton()->get_root()->add_child(wall);

	Node2D *chunk = memnew(Node2D);
	const Callable hook = Callable(chunk, "show");
	wall->set_chunk_hook(hook);
	CHECK_FALSE(_is_hit(Vector2()));

	memdelete(chunk);
	CHECK(wall->is_chunk_resting());
	wall->set_collision_layer(2); // Must not call the freed object.

	// A callable of a freed object counts as an empty one.
	wall->set_chunk_hook(hook);
	CHECK_FALSE(wall->is_chunk_resting());
	CHECK(_is_hit(Vector2()));

	memdelete(wall);
}

#ifndef NAVIGATION_2D_DISABLED
TEST_CASE("[SceneTree][CollisionChunk2D] A resting wall still counts for the navigation mesh") {
	StaticBody2D *wall = memnew(StaticBody2D);
	_add_box(wall, Vector2());
	SceneTree::get_singleton()->get_root()->add_child(wall);
	wall->set_chunk_hook(_make_hook());

	Ref<NavigationPolygon> navigation_polygon;
	navigation_polygon.instantiate();
	Ref<NavigationMeshSourceGeometryData2D> geometry;
	geometry.instantiate();
	StaticBody2D::navmesh_parse_source_geometry(navigation_polygon, geometry, wall);
	CHECK(geometry->get_obstruction_outlines().size() == 1);

	memdelete(wall);
}
#endif // NAVIGATION_2D_DISABLED

TEST_CASE("[SceneTree][CollisionChunk2D] Every change of a resting wall calls the hook, the same value does not") {
	if (!_has_physics()) {
		return;
	}

	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *level = memnew(Node2D);
	StaticBody2D *wall = memnew(StaticBody2D);
	CollisionShape2D *box = _add_box(wall, Vector2());
	level->add_child(wall);
	root->add_child(level);
	SceneTree::get_singleton()->flush_transform_notifications();
	wall->set_chunk_hook(_make_hook());
	CHECK(_take_calls() == 0);

	SUBCASE("Layer, mask, priority and picking") {
		wall->set_collision_layer(4);
		CHECK(_take_calls() == 1);
		CHECK(hook_body == wall);
		wall->set_collision_layer(4);
		CHECK(_take_calls() == 0);

		wall->set_collision_mask(4);
		CHECK(_take_calls() == 1);
		wall->set_collision_mask(4);
		CHECK(_take_calls() == 0);

		wall->set_collision_priority(2.0);
		CHECK(_take_calls() == 1);
		wall->set_collision_priority(2.0);
		CHECK(_take_calls() == 0);

		wall->set_pickable(true);
		CHECK(_take_calls() == 1);
		wall->set_pickable(true);
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Shapes") {
		box->set_disabled(true);
		CHECK(_take_calls() == 1);
		box->set_disabled(true);
		CHECK(_take_calls() == 0);

		box->set_position(Vector2(5, 0));
		CHECK(_take_calls() == 1);
		box->set_position(Vector2(5, 0));
		CHECK(_take_calls() == 0);

		Ref<RectangleShape2D> rectangle = box->get_shape();
		rectangle->set_size(Vector2(40, 20));
		CHECK(_take_calls() == 1);
		rectangle->set_size(Vector2(40, 20));
		CHECK(_take_calls() == 0);

		Ref<RectangleShape2D> other;
		other.instantiate();
		box->set_shape(other);
		CHECK(_take_calls() > 0);
		box->set_shape(other);
		CHECK(_take_calls() == 0);
		rectangle->set_size(Vector2(60, 20));
		CHECK_MESSAGE(_take_calls() == 0, "The old shape no longer belongs to the wall.");

		CollisionShape2D *added = _add_box(wall, Vector2());
		CHECK(_take_calls() > 0);
		memdelete(added);
		CHECK(_take_calls() > 0);
	}

	SUBCASE("One-way") {
		box->set_one_way_collision(true);
		CHECK(_take_calls() == 1);
		box->set_one_way_collision(true);
		CHECK(_take_calls() == 0);

		box->set_one_way_collision_margin(8.0);
		CHECK(_take_calls() == 1);
		box->set_one_way_collision_margin(8.0);
		CHECK(_take_calls() == 0);

		box->set_one_way_collision_direction(Vector2(1, 0));
		CHECK(_take_calls() == 1);
		box->set_one_way_collision_direction(Vector2(1, 0));
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Transform, also of a parent") {
		wall->set_position(Vector2(50, 0));
		CHECK(_take_calls() == 1);
		wall->set_position(Vector2(50, 0));
		CHECK(_take_calls() == 0);

		level->set_position(Vector2(0, 50));
		CHECK(_take_calls() == 1);
		level->set_position(Vector2(0, 50));
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Physics material") {
		Ref<PhysicsMaterial> material;
		material.instantiate();
		material->set_friction(0.5);
		wall->set_physics_material_override(material);
		CHECK(_take_calls() == 1);
		wall->set_physics_material_override(material);
		CHECK(_take_calls() == 0);

		material->set_bounce(0.25);
		CHECK(_take_calls() == 1);
		material->set_bounce(0.25);
		CHECK(_take_calls() == 0);
		material->set_rough(true);
		CHECK(_take_calls() == 1);

		wall->set_physics_material_override(Ref<PhysicsMaterial>());
		CHECK(_take_calls() == 1);
	}

	SUBCASE("Constant velocity") {
		wall->set_constant_linear_velocity(Vector2(10, 0));
		CHECK(_take_calls() == 1);
		wall->set_constant_linear_velocity(Vector2(10, 0));
		CHECK(_take_calls() == 0);

		wall->set_constant_angular_velocity(1.0);
		CHECK(_take_calls() == 1);
		wall->set_constant_angular_velocity(1.0);
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Leaving the tree") {
		level->remove_child(wall);
		CHECK(_take_calls() == 1);
		level->add_child(wall);
		CHECK_MESSAGE(_take_calls() == 0, "Entering again at the same place changes nothing.");
	}

	SUBCASE("Being disabled") {
		wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(_take_calls() == 1);
		wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Being disabled without leaving the physics") {
		wall->set_disable_mode(CollisionObject2D::DISABLE_MODE_KEEP_ACTIVE);
		wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(_take_calls() == 0);
		wall->set_disable_mode(CollisionObject2D::DISABLE_MODE_REMOVE);
		CHECK(_take_calls() == 1);
	}

	SUBCASE("No call after the end of the rest") {
		wall->set_chunk_hook(Callable());
		wall->set_collision_layer(8);
		wall->set_position(Vector2(70, 0));
		CHECK(_take_calls() == 0);
	}

	wall->set_chunk_hook(Callable());
	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] Without a chunk, bodies and areas work as before") {
	if (!_has_physics()) {
		return;
	}

	Window *root = SceneTree::get_singleton()->get_root();
	StaticBody2D *wall = memnew(StaticBody2D);
	Area2D *area = memnew(Area2D);
	CollisionShape2D *wall_box = _add_box(wall, Vector2());
	CollisionShape2D *area_box = _add_box(area, Vector2());
	root->add_child(wall);
	root->add_child(area);
	CHECK(_is_hit(Vector2()));
	CHECK(_is_hit(Vector2(), true));

	wall_box->set_disabled(true);
	area_box->set_disabled(true);
	CHECK_FALSE(_is_hit(Vector2()));
	CHECK_FALSE(_is_hit(Vector2(), true));

	wall_box->set_disabled(false);
	area_box->set_disabled(false);
	wall->set_position(Vector2(100, 0));
	area->set_position(Vector2(100, 0));
	CHECK_FALSE(_is_hit(Vector2()));
	CHECK_FALSE(_is_hit(Vector2(), true));
	CHECK(_is_hit(Vector2(100, 0)));
	CHECK(_is_hit(Vector2(100, 0), true));

	memdelete(wall);
	memdelete(area);
}

} // namespace TestCollisionChunk2D

#endif // PHYSICS_2D_DISABLED
