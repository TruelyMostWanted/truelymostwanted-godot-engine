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
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/area_2d.h"
#include "scene/2d/physics/character_body_2d.h"
#include "scene/2d/physics/collision_chunk_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/joints/pin_joint_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/2d/circle_shape_2d.h"
#include "scene/resources/2d/convex_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/2d/segment_shape_2d.h"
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
static int hook_change = 0;

static void _on_wall_changed(Object *p_body, int p_change) {
	hook_calls++;
	hook_body = p_body;
	hook_change = p_change;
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
	if (Object::cast_to<PhysicsServer2DDummy>(PhysicsServer2D::get_singleton())) {
		MESSAGE("Not tested: this build has no 2D physics server.");
		return false;
	}
	return true;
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

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-13: A wall gets its shapes back after its chunk was freed") {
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

static void _release_wall(Object *p_body, int p_change) {
	StaticBody2D *wall = Object::cast_to<StaticBody2D>(p_body);
	wall->set_chunk_shapes({});
	wall->set_chunk_hook(Callable());
}

static int _count_owners(CollisionObject2D *p_body) {
	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	return owners.size();
}

TEST_CASE("[SceneTree][CollisionChunk2D] A chunk lets go of a wall in the middle of a change") {
	StaticBody2D *wall = memnew(StaticBody2D);
	Ref<RectangleShape2D> shape;
	shape.instantiate();
	const uint32_t first = wall->create_shape_owner(wall);
	wall->shape_owner_add_shape(first, shape);
	wall->shape_owner_add_shape(first, shape);
	const uint32_t second = wall->create_shape_owner(wall);
	wall->shape_owner_add_shape(second, shape);
	SceneTree::get_singleton()->get_root()->add_child(wall);
	wall->set_chunk_hook(callable_mp_static(&_release_wall));
	REQUIRE(wall->is_chunk_resting());

	SUBCASE("A script removes one shape") {
		wall->shape_owner_remove_shape(first, 0);
		CHECK_FALSE(wall->is_chunk_resting());
		CHECK(wall->shape_owner_get_shape_count(first) == 1);
		CHECK(wall->shape_find_owner(1) == second);
	}
	SUBCASE("A script removes all shapes of an owner") {
		wall->remove_shape_owner(first);
		CHECK_FALSE(wall->is_chunk_resting());
		CHECK(_count_owners(wall) == 1);
		CHECK(wall->shape_find_owner(0) == second);
	}
	SUBCASE("It moves") {
		wall->set_position(Vector2(5, 0));
		SceneTree::get_singleton()->flush_transform_notifications();
		CHECK_FALSE(wall->is_chunk_resting());
	}
	SUBCASE("It leaves the tree and a chunk takes it again") {
		wall->get_parent()->remove_child(wall);
		CHECK_FALSE(wall->is_chunk_resting());
		SceneTree::get_singleton()->get_root()->add_child(wall);
		wall->set_chunk_hook(_make_hook());
		CHECK(wall->is_chunk_resting());
	}

	memdelete(wall); // In the last case while it rests.
}

TEST_CASE("[SceneTree][CollisionChunk2D] The shapes of a painted outline stay known until they are taken back") {
	StaticBody2D *wall = memnew(StaticBody2D);
	_add_box(wall, Vector2());
	SceneTree::get_singleton()->get_root()->add_child(wall);
	Ref<RectangleShape2D> painted;
	painted.instantiate();
	wall->set_chunk_hook(_make_hook(), false);
	wall->set_chunk_shapes({ painted });
	wall->set_chunk_shapes({ painted, painted }); // Exchanged: the hook is empty for a moment.
	CHECK(_count_owners(wall) == 1);
	CHECK(wall->shape_find_owner(2) != 0);
	wall->set_collision_layer(2);
	CHECK_MESSAGE(_take_calls() == 1, "The hook is still there, and the exchange did not call it.");

	// In this order too, no painted shape stays behind.
	wall->set_chunk_hook(Callable());
	CHECK(_count_owners(wall) == 1);
	wall->set_chunk_shapes({});
	CHECK(_count_owners(wall) == 1);
	CHECK(wall->create_shape_owner(wall) == 1);

	memdelete(wall);
}

#ifndef NAVIGATION_2D_DISABLED
TEST_CASE("[SceneTree][CollisionChunk2D] REQ-14: A resting wall still counts for the navigation mesh") {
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
		CHECK(hook_change == CollisionObject2D::CHUNK_CHANGE_PROPERTY);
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
		CHECK(hook_change == CollisionObject2D::CHUNK_CHANGE_TRANSFORM);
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

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-19: Without a chunk, bodies and areas work as before") {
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

static int baked_calls = 0;

static void _on_baked() {
	baked_calls++;
}

// Runs the queued builds as before a physics step.
static void _flush() {
	SceneTree::get_singleton()->flush_transform_notifications();
	MessageQueue::get_singleton()->flush();
}

static StaticBody2D *_add_wall(Node *p_parent, const Vector2 &p_position) {
	StaticBody2D *wall = memnew(StaticBody2D);
	_add_box(wall, Vector2());
	wall->set_position(p_position);
	p_parent->add_child(wall);
	return wall;
}

static CollisionChunk2D *_add_chunk(Node *p_parent, const Vector2 &p_position, const Vector2 &p_size) {
	CollisionChunk2D *chunk = memnew(CollisionChunk2D);
	chunk->set_position(p_position);
	chunk->set_size(p_size);
	p_parent->add_child(chunk);
	return chunk;
}

static Node2D *_add_level() {
	Node2D *level = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(level);
	return level;
}

TEST_CASE("[SceneTree][CollisionChunk2D] Properties of the node") {
	CollisionChunk2D *chunk = memnew(CollisionChunk2D);
	CHECK(chunk->is_enabled());
	CHECK_FALSE(chunk->is_baking_polygons());
	CHECK(chunk->get_size() == Vector2(1024, 1024));
	CHECK(chunk->get_collider_groups().is_empty());

	TypedArray<StringName> groups;
	groups.push_back(StringName("wood"));
	chunk->set_collider_groups(groups);
	groups.push_back(StringName("stone"));
	CHECK(chunk->get_collider_groups().size() == 1);
	chunk->get_collider_groups().push_back(StringName("stone"));
	CHECK_MESSAGE(chunk->get_collider_groups().size() == 1, "The returned list is a copy.");

	chunk->set_size(Vector2(64, 32));
	ERR_PRINT_OFF;
	chunk->set_size(Vector2(-1, 32));
	CHECK(chunk->get_size() == Vector2(64, 32));
	chunk->set_size(Vector2(64, -1));
	CHECK(chunk->get_size() == Vector2(64, 32));
	CHECK(chunk->get_skip_reason(nullptr) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	ERR_PRINT_ON;

	chunk->bake(); // Outside the tree it does nothing.
	CHECK(chunk->get_skipped_bodies().is_empty());

	memdelete(chunk);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-7: Only static bodies below the parent of the chunk belong to it") {
	Node2D *level = _add_level();
	Node2D *walls = memnew(Node2D);
	level->add_child(walls);
	StaticBody2D *first = _add_wall(walls, Vector2(0, 0));
	StaticBody2D *second = _add_wall(walls, Vector2(20, 0));
	AnimatableBody2D *lift = memnew(AnimatableBody2D);
	_add_box(lift, Vector2());
	walls->add_child(lift);
	Node2D *other_level = _add_level();
	StaticBody2D *foreign = _add_wall(other_level, Vector2(0, 0));

	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(100, 100));
	CHECK_MESSAGE(chunk->get_skip_reason(first) == CollisionChunk2D::SKIP_REASON_OUTSIDE, "Nothing is merged before the first build.");
	_flush();
	CHECK(chunk->get_skip_reason(first) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(second) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(lift) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK(chunk->get_skip_reason(foreign) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK(chunk->get_skipped_bodies().is_empty());

	memdelete(level);
	memdelete(other_level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-7: Areas and moving bodies inside the area of a chunk stay as they are") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	_add_wall(level, Vector2(0, 0));
	_add_wall(level, Vector2(20, 0));
	Area2D *area = memnew(Area2D);
	RigidBody2D *crate = memnew(RigidBody2D);
	CharacterBody2D *player = memnew(CharacterBody2D);
	CollisionObject2D *others[] = { area, crate, player };
	for (int i = 0; i < 3; i++) {
		_add_box(others[i], Vector2());
		others[i]->set_position(Vector2(i * 50, 60));
		level->add_child(others[i]);
	}
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	chunk->connect("baked", callable_mp_static(&_on_baked));
	baked_calls = 0;
	_flush();
	CHECK(baked_calls == 1);
	CHECK(chunk->get_merged_bodies().size() == 2);
	CHECK(chunk->get_skipped_bodies().is_empty());
	CHECK(chunk->get_shape_count() == 1);
	for (const CollisionObject2D *other : others) {
		CHECK_FALSE(other->is_chunk_resting());
		CHECK_FALSE(other->is_shape_owner_disabled(0));
	}
	CHECK(_is_hit(Vector2(1, 61), true));
	CHECK(_is_hit(Vector2(51, 61)));
	CHECK(_is_hit(Vector2(101, 61)));

	crate->set_position(Vector2(50, 120));
	player->set_position(Vector2(100, 120));
	area->set_position(Vector2(0, 120));
	_flush();
	CHECK_MESSAGE(baked_calls == 1, "They are free to move.");
	CHECK(_is_hit(Vector2(1, 121), true));

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-8: The center of the outline in the turned and scaled area decides") {
	Node2D *level = _add_level();
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(100, 0), Vector2(100, 20));
	chunk->set_rotation(Math::PI * 0.5);
	chunk->set_scale(Vector2(2, 1));

	// The area now reaches from (90, -100) to (110, 100).
	StaticBody2D *inside_a = _add_wall(level, Vector2(100, 70));
	StaticBody2D *inside_b = _add_wall(level, Vector2(100, 90));
	StaticBody2D *beside = _add_wall(level, Vector2(130, 0));
	StaticBody2D *below = _add_wall(level, Vector2(100, 105));
	// The position is in the area, the shape is not.
	StaticBody2D *shifted = memnew(StaticBody2D);
	_add_box(shifted, Vector2(40, 0));
	shifted->set_position(Vector2(100, 0));
	level->add_child(shifted);

	_flush();
	CHECK(chunk->get_skip_reason(inside_a) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(inside_b) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(beside) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK_MESSAGE(chunk->get_skip_reason(below) == CollisionChunk2D::SKIP_REASON_OUTSIDE, "A wall is never cut.");
	CHECK(chunk->get_skip_reason(shifted) == CollisionChunk2D::SKIP_REASON_OUTSIDE);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-8: A wall in two areas belongs to the first chunk in the tree") {
	Node2D *level = _add_level();
	CollisionChunk2D *first = _add_chunk(level, Vector2(0, 0), Vector2(100, 100));
	CollisionChunk2D *second = _add_chunk(level, Vector2(50, 0), Vector2(100, 100));
	StaticBody2D *shared_a = _add_wall(level, Vector2(10, 0));
	StaticBody2D *shared_b = _add_wall(level, Vector2(30, 0));
	StaticBody2D *right_a = _add_wall(level, Vector2(65, 0));
	StaticBody2D *right_b = _add_wall(level, Vector2(85, 0));

	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(first->get_skip_reason(shared_b) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(second->get_skip_reason(shared_a) == CollisionChunk2D::SKIP_REASON_OTHER_CHUNK);
	CHECK(second->get_skip_reason(shared_b) == CollisionChunk2D::SKIP_REASON_OTHER_CHUNK);
	CHECK(first->get_skip_reason(right_a) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK(second->get_skip_reason(right_a) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(second->get_skip_reason(right_b) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(second->get_skipped_bodies().size() == 2);

	// The order of the tree decides, also when the second one is built first.
	level->move_child(second, 0);
	first->bake();
	second->bake();
	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk2D::SKIP_REASON_OTHER_CHUNK);
	CHECK(second->get_skip_reason(shared_a) == CollisionChunk2D::SKIP_REASON_NONE);

	// A chunk that is switched off takes no wall.
	second->set_enabled(false);
	first->bake();
	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(second->get_skipped_bodies().is_empty());

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-12: Several calls of bake() build once and take in new walls") {
	Node2D *level = _add_level();
	_add_wall(level, Vector2(0, 0));
	_add_wall(level, Vector2(20, 0));
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(200, 200));
	chunk->connect("baked", callable_mp_static(&_on_baked));

	baked_calls = 0;
	chunk->bake();
	chunk->bake();
	CHECK(baked_calls == 0);
	_flush();
	CHECK_MESSAGE(baked_calls == 1, "The start and both calls build once.");

	StaticBody2D *added = _add_wall(level, Vector2(40, 0));
	_flush();
	CHECK(baked_calls == 1);
	CHECK(chunk->get_skip_reason(added) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	chunk->bake();
	_flush();
	CHECK(baked_calls == 2);
	CHECK(chunk->get_skip_reason(added) == CollisionChunk2D::SKIP_REASON_NONE);

	// A new size waits for the next call.
	chunk->set_size(Vector2(60, 60));
	_flush();
	CHECK(baked_calls == 2);
	CHECK(chunk->get_skip_reason(added) == CollisionChunk2D::SKIP_REASON_NONE);
	chunk->bake();
	_flush();
	CHECK(chunk->get_skip_reason(added) == CollisionChunk2D::SKIP_REASON_OUTSIDE);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-19: An empty area is no error") {
	Node2D *level = _add_level();
	StaticBody2D *wall = _add_wall(level, Vector2(0, 0));
	_add_wall(level, Vector2(20, 0));
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(0, 100));
	chunk->connect("baked", callable_mp_static(&_on_baked));
	baked_calls = 0;

	_flush();
	CHECK_MESSAGE(baked_calls == 1, "The signal also comes when nothing was merged.");
	CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK(chunk->get_skipped_bodies().is_empty());

	chunk->set_size(Vector2(10, 10));
	chunk->set_position(Vector2(500, 500));
	chunk->bake();
	_flush();
	CHECK(baked_calls == 2);
	CHECK(chunk->get_skipped_bodies().is_empty());

	memdelete(level);
}

// A chunk over walls that all fit. The changed one has to stay single, the others are merged.
struct SkipLevel {
	Node2D *level = nullptr;
	StaticBody2D *left = nullptr;
	StaticBody2D *wall = nullptr;
	StaticBody2D *right = nullptr;
	CollisionShape2D *box = nullptr;
	CollisionChunk2D *chunk = nullptr;

	CollisionChunk2D::SkipReason bake() {
		chunk->bake();
		_flush();
		CHECK(chunk->get_skip_reason(left) == CollisionChunk2D::SKIP_REASON_NONE);
		CHECK(chunk->get_skip_reason(right) == CollisionChunk2D::SKIP_REASON_NONE);
		const CollisionChunk2D::SkipReason reason = chunk->get_skip_reason(wall);
		CHECK(chunk->get_skipped_bodies().size() == (reason == CollisionChunk2D::SKIP_REASON_NONE ? 0 : 1));
		return reason;
	}

	CollisionChunk2D::SkipDetail detail() const {
		return chunk->get_skip_detail(wall);
	}

	void set_shape(const Ref<Shape2D> &p_shape) {
		box->set_shape(p_shape);
	}

	CollisionPolygon2D *replace_with_polygon(const Vector<Vector2> &p_polygon) {
		memdelete(box);
		box = nullptr;
		CollisionPolygon2D *polygon = memnew(CollisionPolygon2D);
		polygon->set_polygon(p_polygon);
		wall->add_child(polygon);
		return polygon;
	}

	SkipLevel() {
		level = _add_level();
		left = _add_wall(level, Vector2(-40, 0));
		_add_box(left, Vector2(20, 0));
		wall = _add_wall(level, Vector2(0, 0));
		box = Object::cast_to<CollisionShape2D>(wall->get_child(0));
		right = _add_wall(level, Vector2(20, 0));
		_add_box(right, Vector2(20, 0));
		chunk = _add_chunk(level, Vector2(), Vector2(200, 200));
	}

	~SkipLevel() {
		memdelete(level);
	}
};

// Does nothing, it is only there.
class WallScript final : public Script {
public:
	bool can_instantiate() const override { return false; }
	Ref<Script> get_base_script() const override { return Ref<Script>(); }
	StringName get_global_name() const override { return StringName(); }
	bool inherits_script(const Ref<Script> &p_script) const override { return false; }
	StringName get_instance_base_type() const override { return SNAME("Node"); }
	ScriptInstance *instance_create(Object *p_this) override { return nullptr; }
	bool has_source_code() const override { return false; }
	String get_source_code() const override { return String(); }
	void set_source_code(const String &p_code) override {}
	Error reload(bool p_keep_state = false) override { return OK; }
#ifdef TOOLS_ENABLED
	StringName get_doc_class_name() const override { return StringName(); }
	Vector<DocData::ClassDoc> get_documentation() const override { return Vector<DocData::ClassDoc>(); }
	String get_class_icon_path() const override { return String(); }
#endif // TOOLS_ENABLED
	bool has_method(const StringName &p_method) const override { return false; }
	MethodInfo get_method_info(const StringName &p_method) const override { return MethodInfo(); }
	bool is_tool() const override { return false; }
	bool is_script_valid() const override { return true; }
	bool is_abstract() const override { return false; }
	ScriptLanguage *get_language() const override { return nullptr; }
	bool has_script_signal(const StringName &p_signal) const override { return false; }
	void get_script_signal_list(List<MethodInfo> *r_signals) const override {}
	bool get_property_default_value(const StringName &p_property, Variant &r_value) const override { return false; }
	void get_script_method_list(List<MethodInfo> *r_list) const override {}
	void get_script_property_list(List<PropertyInfo> *r_list) const override {}
	const Variant get_rpc_config() const override { return Variant(); }
};

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-5: A wall that a script may know stays single") {
	SkipLevel test;
	CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);

	SUBCASE("Script") {
		Ref<WallScript> script;
		script.instantiate();
		test.wall->set_script_instance(memnew(PlaceHolderScriptInstance(nullptr, script, test.wall)));
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_SCRIPT);
		test.wall->set_script_instance(nullptr);
		test.box->set_script_instance(memnew(PlaceHolderScriptInstance(nullptr, script, test.box)));
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED, "Also at a shape.");
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_SCRIPT);
	}

	SUBCASE("Metadata") {
		test.wall->set_meta("_edit_lock_", true);
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "Metadata of the editor does not count.");
		test.wall->set_meta("damage", 3);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_METADATA);
		test.wall->remove_meta("damage");
		test.box->set_meta("damage", 3);
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED, "Also at a shape.");
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_METADATA);
	}

	SUBCASE("Node tag") {
		test.wall->set_node_tags(1);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_NODE_TAG);
		test.wall->set_node_tags(0);
		test.box->set_node_tags(4);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
	}

	SUBCASE("Connected signal") {
		test.wall->connect("tree_exiting", callable_mp_static(&_on_baked));
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "Connections of the engine do not count.");
		test.wall->connect("renamed", callable_mp_static(&_on_wall_changed).bind(test.wall, 0));
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "Also not with a bound value.");
		test.wall->connect("visibility_changed", Callable(test.level, "queue_redraw"));
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_SIGNAL);
		test.wall->disconnect("visibility_changed", Callable(test.level, "queue_redraw"));
		test.box->connect("visibility_changed", Callable(test.level, "set_visible").bind(true));
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_SIGNAL);
	}

	SUBCASE("Shape in a group") {
		test.box->add_to_group("_engine");
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "Groups of the engine do not count.");
		test.box->add_to_group("wood");
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_SHAPE_IN_GROUP);
	}

	SUBCASE("Picked with the mouse") {
		test.wall->set_pickable(true);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_PICKABLE);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-31: A wall with a collision exception stays single, whoever asked for it") {
	if (!_has_physics()) {
		return;
	}

	SkipLevel test;
	// Outside the level, the exception still counts.
	Node2D *other_level = _add_level();
	StaticBody2D *other = _add_wall(other_level, Vector2(500, 0));

	SUBCASE("The wall asked") {
		test.wall->add_collision_exception_with(other);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_EXCEPTION);
		test.wall->remove_collision_exception_with(other);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}

	SUBCASE("The other body asked") {
		other->add_collision_exception_with(test.wall);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_EXCEPTION);
	}

	SUBCASE("A joint") {
		PinJoint2D *joint = memnew(PinJoint2D);
		RigidBody2D *lamp = memnew(RigidBody2D);
		_add_box(lamp, Vector2());
		lamp->set_position(Vector2(0, 40));
		other_level->add_child(lamp);
		other_level->add_child(joint);
		joint->set_node_a(joint->get_path_to(test.wall));
		joint->set_node_b(joint->get_path_to(lamp));
		_flush();
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_EXCEPTION);
		joint->set_exclude_nodes_from_collision(false);
		_flush();
		CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "The joint alone is no reason.");
	}

	memdelete(other_level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-6, REQ-20: Round shapes, lines and broken polygons stay single, the others go on") {
	SkipLevel test;

	SUBCASE("Round") {
		Ref<CircleShape2D> circle;
		circle.instantiate();
		test.set_shape(circle);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_ROUND);
	}

	SUBCASE("Line") {
		Ref<SegmentShape2D> segment;
		segment.instantiate();
		test.set_shape(segment);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_LINE);
	}

	SUBCASE("Polygon of segments") {
		CollisionPolygon2D *polygon = test.replace_with_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10) });
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
		polygon->set_build_mode(CollisionPolygon2D::BUILD_SEGMENTS);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_LINE);
	}

	SUBCASE("No shape") {
		test.set_shape(Ref<Shape2D>());
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_NO_SHAPE);
	}

	SUBCASE("Polygon with two points") {
		test.replace_with_polygon({ Vector2(-10, 0), Vector2(10, 0) });
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_NO_SHAPE);
	}

	SUBCASE("Polygon that crosses itself") {
		ERR_PRINT_OFF;
		test.replace_with_polygon({ Vector2(-10, -10), Vector2(10, 10), Vector2(10, -10), Vector2(-10, 10) });
		ERR_PRINT_ON;
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_BROKEN);
	}

	SUBCASE("A hollow polygon that does not cross itself is not broken") {
		test.replace_with_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(5, 10), Vector2(5, -5), Vector2(-10, -5) });
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}

	SUBCASE("Convex shape with a dent") {
		Ref<ConvexPolygonShape2D> convex;
		convex.instantiate();
		ERR_PRINT_OFF; // The shape itself warns about the dent.
		convex->set_points({ Vector2(-10, -10), Vector2(10, -10), Vector2(0, 0), Vector2(10, 10), Vector2(-10, 10) });
		ERR_PRINT_ON;
		test.set_shape(convex);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_BROKEN);
		convex->set_points({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10) });
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-6: One-way, disabled and moving surfaces stay single") {
	SkipLevel test;

	SUBCASE("One-way") {
		test.box->set_one_way_collision(true);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_ONE_WAY);
	}

	SUBCASE("Disabled shape") {
		test.box->set_disabled(true);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_DISABLED);
		test.box->set_disabled(false);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}

	SUBCASE("Body taken out of the physics by its process mode") {
		test.wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_DISABLED);
		test.wall->set_disable_mode(CollisionObject2D::DISABLE_MODE_KEEP_ACTIVE);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}

	SUBCASE("Conveyor belt") {
		test.wall->set_constant_linear_velocity(Vector2(10, 0));
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SURFACE_VELOCITY);
		test.wall->set_constant_linear_velocity(Vector2());
		test.wall->set_constant_angular_velocity(1.0);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SURFACE_VELOCITY);
	}

	SUBCASE("The first reason in the order of the enum counts") {
		test.wall->set_constant_linear_velocity(Vector2(10, 0));
		test.box->set_disabled(true);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_DISABLED);
		test.box->set_one_way_collision(true);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_ONE_WAY);
		Ref<CircleShape2D> circle;
		circle.instantiate();
		test.set_shape(circle);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		test.wall->set_meta("damage", 3);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED);
	}
}

// The body at a point, without a collider if nothing is there.
static PS2DT::ShapeResult _get_hit(const Vector2 &p_point) {
	PS2DT::PointParameters parameters;
	parameters.position = p_point;
	PS2DT::ShapeResult result;
	SceneTree::get_singleton()->get_root()->get_world_2d()->get_direct_space_state()->intersect_point(parameters, &result, 1);
	return result;
}

// Which points of a raster are solid, one character per point.
static String _get_solid_points(const Rect2 &p_rect, real_t p_step) {
	SceneTree::get_singleton()->flush_transform_notifications();
	PhysicsServer2D::get_singleton()->step(0.01);
	String solid;
	for (real_t y = p_rect.position.y; y < p_rect.get_end().y; y += p_step) {
		for (real_t x = p_rect.position.x; x < p_rect.get_end().x; x += p_step) {
			solid += _get_hit(Vector2(x, y)).get_collider() ? "#" : ".";
		}
	}
	return solid;
}

static CollisionPolygon2D *_add_polygon(Node *p_body, const Vector<Vector2> &p_points) {
	CollisionPolygon2D *polygon = memnew(CollisionPolygon2D);
	polygon->set_polygon(p_points);
	p_body->add_child(polygon);
	return polygon;
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-1, REQ-13: Walls side by side become one collider with fewer shapes") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	Vector<StaticBody2D *> walls;
	for (int i = 0; i < 5; i++) {
		walls.push_back(_add_wall(level, Vector2(i * 20, 0)));
	}
	const Rect2 rect(-20.5, -20.5, 130, 41);
	const String before = _get_solid_points(rect, 3.0);
	CHECK(before.contains("#"));
	CHECK(before.contains("."));

	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	CHECK(chunk->get_merged_bodies().is_empty());
	CHECK(chunk->get_shape_count() == 0);
	_flush();
	CHECK(chunk->get_merged_bodies().size() == 5);
	CHECK(chunk->get_shape_count() == 1);
	CHECK(_get_solid_points(rect, 3.0) == before);
	CHECK(_get_hit(Vector2(41, 1)).get_collider() == chunk);
	for (StaticBody2D *wall : walls) {
		CHECK(wall->is_chunk_resting());
		CHECK_FALSE(wall->is_shape_owner_disabled(0));
	}

	SUBCASE("Switched off, every wall has its own collider again") {
		chunk->set_enabled(false);
		CHECK_MESSAGE(chunk->get_merged_bodies().is_empty(), "The list is empty at once.");
		CHECK_MESSAGE(_get_solid_points(rect, 3.0) == before, "Nothing is missing before the build.");
		_flush();
		CHECK(chunk->get_merged_bodies().is_empty());
		CHECK(chunk->get_shape_count() == 0);
		CHECK(_get_solid_points(rect, 3.0) == before);
		CHECK(_get_hit(Vector2(41, 1)).get_collider() == walls[2]);

		chunk->set_enabled(true);
		_flush();
		CHECK(chunk->get_shape_count() == 1);
		CHECK(_get_hit(Vector2(41, 1)).get_collider() == chunk);
	}

	SUBCASE("The same with the chunk deleted") {
		memdelete(chunk);
		CHECK(_get_solid_points(rect, 3.0) == before);
		CHECK(_get_hit(Vector2(41, 1)).get_collider() == walls[2]);
	}

	SUBCASE("The same with the chunk out of the tree") {
		level->remove_child(chunk);
		CHECK(chunk->get_merged_bodies().is_empty());
		CHECK(_get_hit(Vector2(41, 1)).get_collider() == walls[2]);
		level->add_child(chunk);
		_flush();
		CHECK(_get_hit(Vector2(41, 1)).get_collider() == chunk);
	}

	SUBCASE("The collider follows the parent") {
		level->set_position(Vector2(300, 100));
		_flush();
		CHECK(_get_solid_points(Rect2(rect.position + Vector2(300, 100), rect.size), 3.0) == before);
		CHECK_FALSE(_get_solid_points(rect, 3.0).contains("#"));
		CHECK(chunk->get_shape_count() == 1);
	}

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-2: Turned, scaled and mirrored walls keep their outline") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	Node2D *walls = memnew(Node2D);
	level->add_child(walls);
	int expected_shapes = 1;

	SUBCASE("Turned row") {
		walls->set_rotation(0.3);
		for (int i = 0; i < 6; i++) {
			_add_wall(walls, Vector2(i * 20 - 50, 0));
		}
	}

	SUBCASE("Turned row in a scaled level") {
		level->set_scale(Vector2(3, 3));
		walls->set_scale(Vector2(0.3, 0.3));
		walls->set_rotation(-1.1);
		for (int i = 0; i < 6; i++) {
			_add_wall(walls, Vector2(i * 20 - 50, 0));
		}
	}

	SUBCASE("Mirrored next to a wall that is not") {
		_add_wall(walls, Vector2(-20, 0));
		StaticBody2D *mirrored = _add_wall(walls, Vector2(0, 0));
		mirrored->set_scale(Vector2(-1, 1));
		StaticBody2D *wide = _add_wall(walls, Vector2(30, 0));
		wide->set_scale(Vector2(2, -1));
	}

	SUBCASE("Polygons") {
		for (int i = 0; i < 3; i++) {
			StaticBody2D *slope = memnew(StaticBody2D);
			// Two shapes: a corner with a dent.
			_add_polygon(slope, { Vector2(-10, -10), Vector2(10, -10), Vector2(10, 0), Vector2(0, 0), Vector2(0, 10), Vector2(-10, 10) });
			slope->set_position(Vector2(i * 20 - 20, 0));
			slope->set_scale(Vector2(1, i == 1 ? -1 : 1));
			walls->add_child(slope);
			_add_wall(walls, Vector2(i * 20 - 20, -20));
			_add_wall(walls, Vector2(i * 20 - 20, -40));
		}
		expected_shapes = 11; // Of twelve.
	}

	// No point of the raster is closer than 0.05 px to an edge.
	const Rect2 rect(-71.3, -73.8, 143, 143);
	const String before = _get_solid_points(rect, 4.7);
	CHECK(before.contains("#"));
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(chunk->get_skipped_bodies().is_empty());
	CHECK(chunk->get_shape_count() <= expected_shapes);
	CHECK(_get_solid_points(rect, 4.7) == before);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-2: The merged outline is at most 0.05 px off") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	const Transform2D turn(0.4, Vector2(3.337, 7.771));
	for (int i = 0; i < 4; i++) {
		StaticBody2D *wall = _add_wall(level, turn.xform(Vector2(i * 20, 0)));
		wall->set_rotation(0.4);
	}
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(chunk->get_shape_count() == 1);

	PhysicsServer2D::get_singleton()->step(0.01);
	for (real_t x = -9.5; x < 70.0; x += 1.7) {
		CAPTURE(x);
		CHECK(_get_hit(turn.xform(Vector2(x, 9.95))).get_collider() == chunk);
		CHECK(_get_hit(turn.xform(Vector2(x, 10.05))).get_collider() == nullptr);
		CHECK(_get_hit(turn.xform(Vector2(x, -9.95))).get_collider() == chunk);
		CHECK(_get_hit(turn.xform(Vector2(x, -10.05))).get_collider() == nullptr);
	}

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-3: A closed ring stays hollow, also with an island inside") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	// Two rings, one in the other, and one wall in the middle.
	for (int y = -4; y <= 4; y++) {
		for (int x = -4; x <= 4; x++) {
			const int ring = MAX(Math::abs(x), Math::abs(y));
			if (ring == 4 || ring == 2 || ring == 0) {
				_add_wall(level, Vector2(x * 20, y * 20));
			}
		}
	}
	const Rect2 rect(-95.5, -95.5, 191, 191);
	const String before = _get_solid_points(rect, 5.0);

	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(chunk->get_merged_bodies().size() == 49);
	CHECK(chunk->get_shape_count() < 20);
	CHECK(_get_solid_points(rect, 5.0) == before);
	CHECK(_get_hit(Vector2(61, 1)).get_collider() == nullptr);
	CHECK(_get_hit(Vector2(21, 1)).get_collider() == nullptr);
	CHECK(_get_hit(Vector2(1, 1)).get_collider() == chunk);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-4: Walls of different kinds do not mix and keep their values") {
	if (!_has_physics()) {
		return;
	}

	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();
	Node2D *level = _add_level();
	// Six rows of three walls, all touching.
	Ref<PhysicsMaterial> ice;
	ice.instantiate();
	ice->set_friction(0.1);
	ice->set_rough(true);
	Ref<PhysicsMaterial> rubber;
	rubber.instantiate();
	rubber->set_bounce(0.75);
	for (int row = 0; row < 6; row++) {
		for (int i = 0; i < 3; i++) {
			StaticBody2D *wall = _add_wall(level, Vector2(i * 20, row * 20));
			switch (row) {
				case 1: {
					wall->set_collision_layer(6);
				} break;
				case 2: {
					wall->set_collision_mask(5);
				} break;
				case 3: {
					wall->set_collision_priority(2.0);
				} break;
				case 4: {
					wall->set_physics_material_override(ice);
				} break;
				case 5: {
					wall->set_physics_material_override(rubber);
				} break;
			}
		}
	}

	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(chunk->get_shape_count() == 6);
	ps->step(0.01);

	RID rows[6];
	for (int row = 0; row < 6; row++) {
		rows[row] = _get_hit(Vector2(1, row * 20 + 1)).rid;
		CHECK(_get_hit(Vector2(41, row * 20 + 1)).rid == rows[row]);
		CHECK(ps->body_get_collision_layer(rows[row]) == (row == 1 ? 6u : 1u));
		CHECK(ps->body_get_collision_mask(rows[row]) == (row == 2 ? 5u : 1u));
		CHECK(ps->body_get_collision_priority(rows[row]) == doctest::Approx(row == 3 ? 2.0 : 1.0));
		CHECK(double(ps->body_get_param(rows[row], PS2DE::BODY_PARAM_FRICTION)) == doctest::Approx(row == 4 ? -0.1 : 1.0));
		CHECK(double(ps->body_get_param(rows[row], PS2DE::BODY_PARAM_BOUNCE)) == doctest::Approx(row == 5 ? 0.75 : 0.0));
	}

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-18, REQ-21: Where merging saves no shape, the walls stay single") {
	Node2D *level = _add_level();
	StaticBody2D *left = _add_wall(level, Vector2(-100, 0));
	StaticBody2D *right = _add_wall(level, Vector2(100, 0));
	StaticBody2D *lonely = _add_wall(level, Vector2(0, 0));
	lonely->set_collision_layer(2);
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));

	_flush();
	CHECK(chunk->get_skip_reason(left) == CollisionChunk2D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_skip_reason(right) == CollisionChunk2D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_skip_reason(lonely) == CollisionChunk2D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_shape_count() == 0);
	CHECK(chunk->get_merged_bodies().is_empty());
	CHECK_FALSE(left->is_chunk_resting());

	// A neighbor is a gain for its kind only.
	_add_wall(level, Vector2(-80, 0));
	chunk->bake();
	_flush();
	CHECK(chunk->get_skip_reason(left) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(right) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(lonely) == CollisionChunk2D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_shape_count() == 2);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-8, REQ-9: Another chunk takes over a wall without a gap") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	for (int i = 0; i < 4; i++) {
		_add_wall(level, Vector2(i * 20, 0));
	}
	CollisionChunk2D *late = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(late->get_merged_bodies().size() == 4);

	CollisionChunk2D *early = _add_chunk(level, Vector2(), Vector2(60, 60));
	level->move_child(early, 0);
	_flush();
	CHECK(early->get_merged_bodies().size() == 2);
	CHECK(late->get_merged_bodies().size() == 2);
	CHECK(late->get_skipped_bodies().size() == 2);
	PhysicsServer2D::get_singleton()->step(0.01);
	CHECK(_get_hit(Vector2(1, 1)).get_collider() == early);
	CHECK(_get_hit(Vector2(61, 1)).get_collider() == late);

	memdelete(early);
	CHECK(_is_hit(Vector2(1, 1)));

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-9: No wall is missing at the start, also not until the next physics step") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = memnew(Node2D);
	StaticBody2D *walls[5] = {};
	for (int i = 0; i < 5; i++) {
		walls[i] = _add_wall(level, Vector2(i * 20, 0));
	}
	CollisionChunk2D *chunk = nullptr;

	SUBCASE("The level starts with its chunk") {
		chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
		SceneTree::get_singleton()->get_root()->add_child(level);
	}

	SUBCASE("The chunk comes later") {
		SceneTree::get_singleton()->get_root()->add_child(level);
		SceneTree::get_singleton()->flush_transform_notifications();
		PhysicsServer2D::get_singleton()->step(0.01);
		chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
		for (int i = 0; i < 5; i++) {
			CHECK_MESSAGE(_get_hit(Vector2(i * 20 + 1, 1)).get_collider() == walls[i], "Until the build, every wall has its own collider.");
		}
	}

	_flush();
	// No physics step in between.
	CHECK(chunk->get_merged_bodies().size() == 5);
	for (int i = 0; i < 5; i++) {
		CHECK(_get_hit(Vector2(i * 20 + 1, 1)).get_collider() == chunk);
	}

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-14: Pictures and joints of merged walls still work") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	StaticBody2D *wall = _add_wall(level, Vector2(0, 0));
	_add_wall(level, Vector2(20, 0));

	Polygon2D *picture = memnew(Polygon2D);
	picture->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10) });
	picture->set_position(Vector2(3, 4));
	wall->add_child(picture);

	// One lamp hangs on the wall, the other one on nothing.
	RigidBody2D *lamps[2] = {};
	for (int i = 0; i < 2; i++) {
		lamps[i] = memnew(RigidBody2D);
		_add_box(lamps[i], Vector2());
		lamps[i]->set_position(Vector2(i * 300, 60));
		level->add_child(lamps[i]);
	}
	PinJoint2D *joint = memnew(PinJoint2D);
	joint->set_exclude_nodes_from_collision(false); // Else the wall stays single (REQ-31).
	level->add_child(joint);
	joint->set_node_a(joint->get_path_to(wall));
	joint->set_node_b(joint->get_path_to(lamps[0]));

	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
	_flush();
	CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(wall->is_chunk_resting());

	CHECK(picture->is_visible_in_tree());
	CHECK(picture->get_global_position().is_equal_approx(Vector2(3, 4)));

	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();
	for (int i = 0; i < 60; i++) {
		ps->step(1.0 / 60.0);
		ps->flush_queries(); // Moving bodies report their state, else the next step prints an error.
	}
	const Transform2D hanging = ps->body_get_state(lamps[0]->get_rid(), PS2DE::BODY_STATE_TRANSFORM);
	const Transform2D falling = ps->body_get_state(lamps[1]->get_rid(), PS2DE::BODY_STATE_TRANSFORM);
	CHECK_MESSAGE(falling.get_origin().y > 100, "Without a joint, a lamp falls.");
	CHECK_MESSAGE(hanging.get_origin().distance_to(Vector2(0, 60)) < 5, "The joint still holds its lamp.");

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-15: Painted polygons become solid on request") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	StaticBody2D *wall = memnew(StaticBody2D);
	Polygon2D *painted = memnew(Polygon2D);
	painted->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10) });
	painted->set_offset(Vector2(5, 0));
	painted->set_position(Vector2(100, 0));
	wall->add_child(painted);
	level->add_child(wall);
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(100, 0), Vector2(100, 100));

	chunk->bake();
	_flush();
	CHECK_FALSE(chunk->is_baking_polygons());
	CHECK_FALSE(_is_hit(Vector2(100, 0)));

	// The center of the painted outline counts, and one shape is enough.
	chunk->set_bake_polygons(true);
	chunk->bake();
	_flush();
	CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_NONE);
	CHECK(chunk->get_shape_count() == 1);
	CHECK(_is_hit(Vector2(114, 0)));
	CHECK_FALSE(_is_hit(Vector2(94, 0)));

	SUBCASE("Hidden") {
		painted->hide();
		chunk->bake();
		_flush();
		CHECK_FALSE(_is_hit(Vector2(100, 0)));
	}

	SUBCASE("Fewer than three points") {
		painted->set_polygon({ Vector2(-10, -10), Vector2(10, -10) });
		wall->set_position(Vector2(100, 0));
		chunk->bake();
		_flush();
		CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(chunk->get_shape_count() == 0);
	}

	SUBCASE("In a group") {
		painted->add_to_group("wood");
		chunk->bake();
		_flush();
		CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_TAGGED);
		CHECK_FALSE(_is_hit(Vector2(100, 0)));
	}

	SUBCASE("Inner points and single parts") {
		painted->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10), Vector2(0, 5) });
		painted->set_internal_vertex_count(1);
		chunk->bake();
		_flush();
		CHECK(chunk->get_shape_count() == 1);
		CHECK_MESSAGE(_is_hit(Vector2(105, 9)), "An inner point is no corner.");

		painted->set_polygons({ PackedInt32Array({ 0, 1, 4 }) });
		chunk->bake();
		_flush();
		CHECK(_is_hit(Vector2(105, -5)));
		CHECK_FALSE(_is_hit(Vector2(105, 9)));
	}

	SUBCASE("A wall that needs no merging stays single next to it") {
		StaticBody2D *lonely = _add_wall(level, Vector2(140, 40));
		chunk->bake();
		_flush();
		CHECK(chunk->get_skip_reason(lonely) == CollisionChunk2D::SKIP_REASON_NO_GAIN);
		CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_NONE);
		CHECK(_is_hit(Vector2(140, 40)));
	}

	memdelete(level);
}

// Five walls in a row, all merged.
struct ChangeLevel {
	Node2D *level = nullptr;
	StaticBody2D *walls[5] = {};
	CollisionChunk2D *chunk = nullptr;

	// Returns the hit object at the place of a wall.
	Object *hit(int p_wall) const {
		SceneTree::get_singleton()->flush_transform_notifications();
		PhysicsServer2D::get_singleton()->step(0.01);
		return _get_hit(level->to_global(Vector2(p_wall * 20 + 1, 1))).get_collider();
	}

	int count_reason(CollisionChunk2D::SkipReason p_reason) const {
		int count = 0;
		for (const Variant &body : chunk->get_skipped_bodies()) {
			count += chunk->get_skip_reason(Object::cast_to<StaticBody2D>(body)) == p_reason ? 1 : 0;
		}
		return count;
	}

	ChangeLevel() {
		level = _add_level();
		for (int i = 0; i < 5; i++) {
			walls[i] = _add_wall(level, Vector2(i * 20, 0));
		}
		chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
		_flush();
		CHECK(chunk->get_shape_count() == 1);
		chunk->connect("baked", callable_mp_static(&_on_baked));
		baked_calls = 0;
	}

	~ChangeLevel() {
		memdelete(level);
	}
};

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-9, REQ-10: A wall that changes gets its own collider back and leaves nothing behind") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;

	SUBCASE("Moved") {
		test.walls[2]->set_position(Vector2(40, 100));
		SceneTree::get_singleton()->flush_transform_notifications();
		CHECK_MESSAGE(_is_hit(Vector2(41, 101)), "It is solid at once.");
		_flush();
		CHECK(baked_calls == 1);
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.hit(3) == test.chunk);
		CHECK(test.chunk->get_shape_count() == 2);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
		CHECK(test.chunk->get_skip_reason(test.walls[2]) == CollisionChunk2D::SKIP_REASON_CHANGED);

		// It stays out until the next call, also back at its place.
		test.walls[2]->set_position(Vector2(40, 0));
		_flush();
		CHECK(baked_calls == 1);
		CHECK(test.hit(2) == test.walls[2]);
		test.chunk->bake();
		_flush();
		CHECK(test.hit(2) == test.chunk);
		CHECK(test.chunk->get_shape_count() == 1);
		CHECK(test.chunk->get_skipped_bodies().is_empty());
	}

	SUBCASE("Other layer") {
		test.walls[4]->set_collision_layer(2);
		CHECK_FALSE(test.walls[4]->is_chunk_resting());
		_flush();
		CHECK(test.hit(4) == test.walls[4]);
		CHECK(test.hit(3) == test.chunk);
		CHECK(test.count_reason(CollisionChunk2D::SKIP_REASON_CHANGED) == 1);
	}

	SUBCASE("Switched off shape") {
		Object::cast_to<CollisionShape2D>(test.walls[0]->get_child(0))->set_disabled(true);
		_flush();
		CHECK(test.hit(0) == nullptr);
		CHECK(test.hit(1) == test.chunk);
	}

	SUBCASE("Deleted") {
		memdelete(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
		CHECK_MESSAGE(test.chunk->get_skipped_bodies().is_empty(), "Freed bodies are not in the list.");
	}

	SUBCASE("Taken out of the tree and put back") {
		test.level->remove_child(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == nullptr);
		CHECK(test.chunk->get_skipped_bodies().is_empty());
		test.level->add_child(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == test.walls[2]);
		CHECK(baked_calls == 1);
	}

	SUBCASE("Several walls in one frame cause one build") {
		memdelete(test.walls[0]);
		memdelete(test.walls[4]);
		test.walls[2]->set_collision_mask(3);
		_flush();
		CHECK(baked_calls == 1);
		CHECK_MESSAGE(test.chunk->get_shape_count() == 0, "The two walls left do not touch.");
		CHECK(test.count_reason(CollisionChunk2D::SKIP_REASON_NO_GAIN) == 2);
		CHECK(test.hit(1) == test.walls[1]);
		CHECK(test.hit(2) == test.walls[2]);
		CHECK(test.hit(3) == test.walls[3]);
	}

	SUBCASE("A build after a change takes in no new wall and no new size") {
		StaticBody2D *added = _add_wall(test.level, Vector2(100, 0));
		test.chunk->set_size(Vector2(10, 10));
		test.walls[0]->set_collision_layer(2);
		_flush();
		CHECK(test.chunk->get_skip_reason(added) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-11: A wall that moves in every frame causes one build") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	for (int i = 1; i <= 10; i++) {
		test.walls[4]->set_position(Vector2(80, i * 3));
		_flush();
		CHECK(_is_hit(Vector2(81, i * 3 + 1)));
	}
	CHECK(baked_calls == 1);
	CHECK(test.chunk->get_merged_bodies().size() == 4);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-11: A level that moves as a whole builds nothing again") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	for (int i = 1; i <= 10; i++) {
		test.level->set_position(Vector2(i * 1234.567, i * -7.3));
		test.level->set_rotation(i * 0.37);
		_flush();
		CHECK(test.hit(0) == test.chunk);
		CHECK(test.hit(4) == test.chunk);
	}
	CHECK(baked_calls == 0);
	CHECK(test.chunk->get_merged_bodies().size() == 5);

	// One wall moves in the same frame as the level.
	test.level->set_position(Vector2(100, 100));
	test.walls[4]->set_position(Vector2(80, 50));
	_flush();
	CHECK(baked_calls == 1);
	CHECK(test.chunk->get_skip_reason(test.walls[4]) == CollisionChunk2D::SKIP_REASON_CHANGED);
	CHECK(test.chunk->get_merged_bodies().size() == 4);
	CHECK(test.hit(4) == nullptr);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-9: A wall that changes while the level is scaled to 0 leaves all of them solid") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	ERR_PRINT_OFF; // The physics server can not invert such a transform, also without a chunk.
	test.level->set_transform(Transform2D(0, 0, 0, 0, 0, 0));
	_flush();
	CHECK(test.chunk->get_merged_bodies().size() == 5);
	test.walls[0]->set_collision_layer(2);
	_flush();
	ERR_PRINT_ON;
	CHECK(test.chunk->get_merged_bodies().is_empty());
	CHECK(test.count_reason(CollisionChunk2D::SKIP_REASON_CHANGED) == 1);
	CHECK(test.count_reason(CollisionChunk2D::SKIP_REASON_SHAPE) == 4);

	test.level->set_transform(Transform2D());
	_flush();
	for (int i = 0; i < 5; i++) {
		CHECK(test.hit(i) == test.walls[i]);
	}
	test.chunk->bake();
	_flush();
	CHECK(test.hit(2) == test.chunk);
}

TEST_CASE("[SceneTree][CollisionChunk2D] A chunk that leaves and enters with its walls in one frame builds once") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	Window *root = SceneTree::get_singleton()->get_root();
	root->remove_child(test.level);
	root->add_child(test.level);
	_flush();
	CHECK(baked_calls == 1);
	CHECK(test.chunk->get_merged_bodies().size() == 5);
	CHECK(test.chunk->get_skipped_bodies().is_empty());
	CHECK(test.chunk->get_shape_count() == 1);
	CHECK(test.hit(2) == test.chunk);

	// Only the chunk.
	test.level->remove_child(test.chunk);
	test.level->add_child(test.chunk);
	_flush();
	CHECK(baked_calls == 2);
	CHECK(test.chunk->get_merged_bodies().size() == 5);
	CHECK(test.hit(2) == test.chunk);
}

static int entered_calls = 0;
static ObjectID entered_first;
static void (*entered_action)(ChangeLevel &p_test) = nullptr;
static ChangeLevel *entered_level = nullptr;

static void _on_body_entered(Object *p_body) {
	if (entered_calls++ == 0) {
		entered_first = p_body->get_instance_id();
	}
	if (entered_action) {
		void (*action)(ChangeLevel &) = entered_action;
		entered_action = nullptr; // Only once.
		CHECK(PhysicsServer2D::get_singleton()->is_flushing_queries());
		action(*entered_level);
	}
}

// An area over the third wall calls `p_action` from `body_entered`, while the physics server refuses changes.
static void _enter_area(ChangeLevel &p_test, void (*p_action)(ChangeLevel &p_test)) {
	Area2D *area = memnew(Area2D);
	_add_box(area, Vector2());
	area->set_position(Vector2(40, 0));
	area->connect("body_entered", callable_mp_static(&_on_body_entered));
	p_test.level->add_child(area);

	const ObjectID chunk_id = p_test.chunk->get_instance_id();
	entered_calls = 0;
	entered_first = ObjectID();
	entered_action = p_action;
	entered_level = &p_test;
	SceneTree::get_singleton()->flush_transform_notifications();
	PhysicsServer2D::get_singleton()->step(0.01);
	PhysicsServer2D::get_singleton()->flush_queries();
	CHECK_MESSAGE(entered_action == nullptr, "The area reported a body.");
	entered_action = nullptr;
	entered_level = nullptr;
	CHECK(entered_first == chunk_id);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-1: An area reports the chunk, once for all walls") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	_enter_area(test, [](ChangeLevel &p_test) {});
	CHECK(entered_calls == 1);
	CHECK(baked_calls == 0);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-9, REQ-10: No wall stays without collision after a change in a physics callback") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;

	SUBCASE("Wall moved") {
		_enter_area(test, [](ChangeLevel &p_test) {
			p_test.walls[2]->set_position(Vector2(40, 100));
			p_test.walls[2]->force_update_transform();
		});
		CHECK(test.chunk->get_skip_reason(test.walls[2]) == CollisionChunk2D::SKIP_REASON_CHANGED);
		_flush();
		CHECK(baked_calls == 1);
		CHECK(_is_hit(Vector2(41, 101)));
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(3) == test.chunk);
	}

	SUBCASE("Wall freed") {
		_enter_area(test, [](ChangeLevel &p_test) {
			memdelete(p_test.walls[2]);
			p_test.walls[2] = nullptr;
		});
		_flush();
		CHECK(baked_calls == 1);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(3) == test.chunk);
	}

	SUBCASE("Chunk taken out of the tree") {
		_enter_area(test, [](ChangeLevel &p_test) {
			p_test.level->remove_child(p_test.chunk);
		});
		_flush();
		for (int i = 0; i < 5; i++) {
			CHECK(test.hit(i) == test.walls[i]);
		}
		memdelete(test.chunk);
	}

	SUBCASE("Chunk freed") {
		_enter_area(test, [](ChangeLevel &p_test) {
			memdelete(p_test.chunk);
			p_test.chunk = nullptr;
		});
		_flush();
		for (int i = 0; i < 5; i++) {
			CHECK(test.hit(i) == test.walls[i]);
		}
	}

	SUBCASE("Chunk taken out of the tree and put back") {
		_enter_area(test, [](ChangeLevel &p_test) {
			p_test.level->remove_child(p_test.chunk);
			p_test.level->add_child(p_test.chunk);
		});
		_flush();
		CHECK(test.chunk->get_merged_bodies().size() == 5);
		CHECK(test.hit(2) == test.chunk);
		for (const StaticBody2D *wall : test.walls) {
			CHECK(wall->is_chunk_resting());
		}
		// The walls do not hide behind the chunk.
		PhysicsServer2D::get_singleton()->step(0.01);
		PS2DT::PointParameters parameters;
		parameters.position = Vector2(41, 1);
		PS2DT::ShapeResult results[4];
		CHECK(test.level->get_world_2d()->get_direct_space_state()->intersect_point(parameters, results, 4) == 1);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] Chunks in different canvas layers answer only for their own layer") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	CanvasLayer *layer = memnew(CanvasLayer);
	test.level->add_child(layer);
	StaticBody2D *first = _add_wall(layer, Vector2(40, 0));
	_add_wall(layer, Vector2(60, 0));
	CollisionChunk2D *layer_chunk = _add_chunk(layer, Vector2(), Vector2(400, 400));
	test.chunk->bake();
	_flush();
	CHECK(test.chunk->get_merged_bodies().size() == 5);
	CHECK(test.chunk->get_skip_reason(first) == CollisionChunk2D::SKIP_REASON_OUTSIDE);
	CHECK(layer_chunk->get_merged_bodies().size() == 2);

	// The same place in both layers.
	CHECK(test.hit(2) == test.chunk);
	PS2DT::PointParameters parameters;
	parameters.position = Vector2(41, 1);
	parameters.canvas_instance_id = layer->get_instance_id();
	PS2DT::ShapeResult results[4];
	REQUIRE(test.level->get_world_2d()->get_direct_space_state()->intersect_point(parameters, results, 4) == 1);
	CHECK(results[0].get_collider() == layer_chunk);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-10: A painted polygon that changes leaves no invisible wall") {
	if (!_has_physics()) {
		return;
	}

	Node2D *level = _add_level();
	StaticBody2D *wall = memnew(StaticBody2D);
	Polygon2D *painted = memnew(Polygon2D);
	painted->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10) });
	wall->add_child(painted);
	level->add_child(wall);
	StaticBody2D *left = _add_wall(level, Vector2(-40, 0));
	_add_wall(level, Vector2(-20, 0));
	// Grass in front of a wall without `bake_polygons`.
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(200, 200));
	chunk->connect("baked", callable_mp_static(&_on_baked));

	SUBCASE("Only painted ones that count") {
		Polygon2D *grass = memnew(Polygon2D);
		grass->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10) });
		left->add_child(grass);
		_flush();
		baked_calls = 0;
		grass->set_offset(Vector2(3, 0));
		grass->hide();
		_flush();
		CHECK(baked_calls == 0);
		CHECK(chunk->get_skip_reason(left) == CollisionChunk2D::SKIP_REASON_NONE);
	}

	SUBCASE("Solid ones") {
		chunk->set_bake_polygons(true);
		_flush();
		CHECK(_is_hit(Vector2(1, 1)));
		baked_calls = 0;
		level->hide();
		painted->set_offset(Vector2());
		painted->set_color(Color(1, 0, 0));
		_flush();
		CHECK_MESSAGE(baked_calls == 0, "The outline is still the same.");

		bool is_visible = true;
		SUBCASE("Moved") {
			painted->set_position(Vector2(0, 50));
		}
		SUBCASE("Moved with its body") {
			wall->set_position(Vector2(0, 50));
		}
		SUBCASE("Other outline") {
			painted->set_offset(Vector2(0, 50));
		}
		SUBCASE("Hidden") {
			painted->hide();
			is_visible = false;
		}
		SUBCASE("Deleted") {
			memdelete(painted);
			is_visible = false;
		}
		_flush();
		// No physics step in between.
		CHECK_MESSAGE(_get_hit(Vector2(1, 51)).get_collider() == (is_visible ? wall : nullptr), "What is visible is solid at its new place.");
		CHECK(baked_calls == 1);
		CHECK_FALSE(_is_hit(Vector2(1, 1)));
		CHECK(chunk->get_skip_reason(wall) == CollisionChunk2D::SKIP_REASON_CHANGED);
	}

	memdelete(level);
}

// A wall that is only painted, merged by a chunk.
struct PaintedLevel {
	Node2D *level = nullptr;
	StaticBody2D *wall = nullptr;
	Polygon2D *painted = nullptr;
	CollisionChunk2D *chunk = nullptr;

	// Returns the hit object after a step.
	Object *hit(const Vector2 &p_point) const {
		SceneTree::get_singleton()->flush_transform_notifications();
		PhysicsServer2D::get_singleton()->step(0.01);
		return _get_hit(p_point).get_collider();
	}

	PaintedLevel() {
		level = _add_level();
		wall = memnew(StaticBody2D);
		painted = memnew(Polygon2D);
		painted->set_polygon({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10) });
		wall->add_child(painted);
		level->add_child(wall);
		chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
		chunk->set_bake_polygons(true);
		_flush();
		CHECK(hit(Vector2(1, 1)) == chunk);
		chunk->connect("baked", callable_mp_static(&_on_baked));
		baked_calls = 0;
	}

	~PaintedLevel() {
		memdelete(level);
	}
};

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-11: A painted wall that moves in every frame causes one build") {
	if (!_has_physics()) {
		return;
	}

	PaintedLevel test;
	Node2D *moved = nullptr;
	SUBCASE("The body") {
		moved = test.wall;
	}
	SUBCASE("The polygon") {
		moved = test.painted;
	}
	Vector2 place;
	for (int i = 1; i <= 10; i++) {
		moved->set_position(Vector2(0, i * 30));
		_flush();
		CHECK(test.hit(place + Vector2(1, 1)) == nullptr);
		place = Vector2(0, i * 30);
		CHECK(test.hit(place + Vector2(1, 1)) == test.wall);
	}
	CHECK(baked_calls == 1);
	List<uint32_t> owners;
	test.wall->get_shape_owners(&owners);
	CHECK_MESSAGE(owners.is_empty(), "A script sees no new shape.");
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-13: Without its chunk, a painted wall that moved is not solid") {
	if (!_has_physics()) {
		return;
	}

	PaintedLevel test;
	test.wall->set_position(Vector2(0, 50));
	_flush();
	CHECK(test.hit(Vector2(1, 51)) == test.wall);

	SUBCASE("Switched off and on") {
		test.chunk->set_enabled(false);
		_flush();
		CHECK(test.hit(Vector2(1, 51)) == nullptr);
		test.chunk->set_enabled(true);
		_flush();
		CHECK(test.hit(Vector2(1, 51)) == test.chunk);
	}
	SUBCASE("Deleted") {
		memdelete(test.chunk);
		CHECK(test.hit(Vector2(1, 51)) == nullptr);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-15: A painted wall that moved is only solid while its polygon is visible") {
	if (!_has_physics()) {
		return;
	}

	PaintedLevel test;
	test.wall->set_position(Vector2(0, 50));
	_flush();
	test.painted->hide();
	_flush();
	CHECK(test.hit(Vector2(1, 51)) == nullptr);
	test.painted->show();
	_flush();
	CHECK(test.hit(Vector2(1, 51)) == test.wall);
	memdelete(test.painted);
	_flush();
	CHECK(test.hit(Vector2(1, 51)) == nullptr);
	CHECK(baked_calls == 1);
}

TEST_CASE("[SceneTree][CollisionChunk2D] A painted wall that slid out of the area stays solid after bake()") {
	if (!_has_physics()) {
		return;
	}

	PaintedLevel test;
	test.wall->set_position(Vector2(0, 300));
	SUBCASE("Some time before") {
		_flush();
		CHECK(test.hit(Vector2(1, 301)) == test.wall);
	}
	SUBCASE("Right before, so the build comes before the wall reports its new place") {
		test.chunk->bake();
		MessageQueue::get_singleton()->flush();
	}
	for (int i = 0; i < 2; i++) {
		test.chunk->bake();
		_flush();
		CHECK(test.hit(Vector2(1, 301)) == test.wall);
		CHECK(test.hit(Vector2(1, 1)) == nullptr);
	}

	test.wall->set_position(Vector2(0, 50));
	_flush();
	CHECK(test.hit(Vector2(1, 51)) == test.wall);
	test.chunk->bake();
	_flush();
	CHECK_MESSAGE(test.hit(Vector2(1, 51)) == test.chunk, "Back in the area it is merged again.");
}

static TypedArray<StringName> _make_groups(const Vector<String> &p_names) {
	TypedArray<StringName> groups;
	for (const String &name : p_names) {
		groups.push_back(StringName(name));
	}
	return groups;
}

// The hidden colliders of the groups.
static Vector<StaticBody2D *> _get_colliders(const CollisionChunk2D *p_chunk) {
	Vector<StaticBody2D *> colliders;
	for (int i = 0; i < p_chunk->get_child_count(true); i++) {
		StaticBody2D *collider = Object::cast_to<StaticBody2D>(p_chunk->get_child(i, true));
		if (collider) {
			colliders.push_back(collider);
		}
	}
	return colliders;
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-5, REQ-25: A wall in a group that is not listed, or in two listed ones, stays single") {
	SkipLevel test;
	test.wall->add_to_group("wood");
	CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_GROUP, "The list is empty.");
	CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_GROUP_NOT_LISTED);

	test.chunk->set_collider_groups(_make_groups({ "stone" }));
	CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_GROUP);
	CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_GROUP_NOT_LISTED);

	test.wall->add_to_group("stone");
	CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_GROUP, "One group is listed, the other one is not.");
	CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_GROUP_NOT_LISTED);

	test.chunk->set_collider_groups(_make_groups({ "stone", "wood" }));
	CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_GROUP);
	CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_TWO_GROUPS);

	test.wall->set_meta("damage", 3);
	CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_TAGGED, "The first reason counts.");
	test.wall->remove_meta("damage");

	test.wall->remove_from_group("wood");
	test.wall->remove_from_group("stone");
	test.wall->add_to_group("_engine");
	test.level->add_to_group("metal");
	CHECK_MESSAGE(test.bake() == CollisionChunk2D::SKIP_REASON_NONE, "Reserved groups and groups of the parent do not count.");
}

// Two rows of three walls: wood at y = 0, stone at y = 20. A third row without a group at y = 40.
struct GroupLevel {
	Node2D *level = nullptr;
	StaticBody2D *walls[3][3] = {};
	CollisionChunk2D *chunk = nullptr;

	Object *hit(int p_row, int p_column) const {
		SceneTree::get_singleton()->flush_transform_notifications();
		PhysicsServer2D::get_singleton()->step(0.01);
		return _get_hit(level->to_global(Vector2(p_column * 20 + 1, p_row * 20 + 1))).get_collider();
	}

	StaticBody2D *hit_body(int p_row, int p_column) const {
		return Object::cast_to<StaticBody2D>(hit(p_row, p_column));
	}

	GroupLevel() {
		level = _add_level();
		for (int row = 0; row < 3; row++) {
			for (int column = 0; column < 3; column++) {
				walls[row][column] = _add_wall(level, Vector2(column * 20, row * 20));
				if (row < 2) {
					walls[row][column]->add_to_group(row == 0 ? "wood" : "stone");
				}
			}
		}
		chunk = _add_chunk(level, Vector2(), Vector2(400, 400));
		chunk->set_collider_groups(_make_groups({ "wood", "stone" }));
		_flush();
		CHECK(chunk->get_shape_count() == 3);
		CHECK(chunk->get_merged_bodies().size() == 9);
		chunk->connect("baked", callable_mp_static(&_on_baked));
		baked_calls = 0;
	}

	~GroupLevel() {
		memdelete(level);
	}
};

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-13, REQ-24: Each listed group gets a collider that tells the group") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	StaticBody2D *wood = test.hit_body(0, 0);
	StaticBody2D *stone = test.hit_body(1, 0);
	REQUIRE(wood != nullptr);
	REQUIRE(stone != nullptr);
	CHECK(wood->is_in_group("wood"));
	CHECK_FALSE(wood->is_in_group("stone"));
	CHECK(stone->is_in_group("stone"));
	CHECK(test.hit(0, 2) == wood);
	CHECK(test.hit(1, 2) == stone);
	CHECK(test.hit(2, 0) == test.chunk);

	SUBCASE("The colliders are hidden") {
		CHECK(wood->get_parent() == test.chunk);
		CHECK(wood->get_owner() == nullptr);
		CHECK(test.chunk->get_child_count(false) == 0);
		CHECK(_get_colliders(test.chunk).size() == 2);
		CHECK_FALSE(test.chunk->get_merged_bodies().has(wood));
		CHECK(SceneTree::get_singleton()->get_nodes_in_group("wood").has(wood));

		Node *copy = test.chunk->duplicate();
		REQUIRE(copy != nullptr);
		CHECK(copy->get_child_count(true) == 0);
		CHECK(Object::cast_to<CollisionChunk2D>(copy)->get_collider_groups().size() == 2);
		memdelete(copy);
	}

	SUBCASE("They follow the parent, not the chunk") {
		test.level->set_position(Vector2(300, 100));
		CHECK(test.hit(0, 0) == wood);
		test.chunk->set_position(Vector2(50, 50));
		CHECK(test.hit(0, 0) == wood);
		CHECK(baked_calls == 0);
	}

	SUBCASE("A lost wall and bake() keep the same collider") {
		test.walls[0][2]->set_position(Vector2(40, -100));
		_flush();
		CHECK(test.hit(0, 0) == wood);
		CHECK(test.hit(0, 2) == nullptr);
		CHECK(test.chunk->get_skip_reason(test.walls[0][2]) == CollisionChunk2D::SKIP_REASON_CHANGED);

		test.walls[0][2]->set_position(Vector2(40, 0));
		test.chunk->bake();
		_flush();
		CHECK(test.hit(0, 0) == wood);
		CHECK(test.hit(0, 2) == wood);
		CHECK(_get_colliders(test.chunk).size() == 2);
	}

	SUBCASE("A new list waits for bake()") {
		test.chunk->set_collider_groups(_make_groups({ "stone" }));
		_flush();
		CHECK(baked_calls == 0);
		CHECK(test.hit(0, 0) == wood);
		test.chunk->bake();
		_flush();
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		CHECK(test.hit(1, 0) == stone);
		CHECK(_get_colliders(test.chunk).size() == 1);
	}

	SUBCASE("Switched off, every wall has its own collider again") {
		test.chunk->set_enabled(false);
		_flush();
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		CHECK(_get_colliders(test.chunk).is_empty());
	}

	SUBCASE("Taken out of the tree and put back") {
		test.level->remove_child(test.chunk);
		CHECK(_get_colliders(test.chunk).is_empty());
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		test.level->add_child(test.chunk);
		_flush();
		CHECK(_get_colliders(test.chunk).size() == 2);
		REQUIRE(test.hit_body(0, 0) != nullptr);
		CHECK(test.hit_body(0, 0)->get_parent() == test.chunk);
	}

	SUBCASE("Deleted with the chunk") {
		memdelete(test.chunk);
		CHECK(test.hit(0, 0) == test.walls[0][0]);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-26: Walls of one group with other values keep them and still tell the group") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	Ref<PhysicsMaterial> ice;
	ice.instantiate();
	ice->set_friction(0.1);
	for (int column = 0; column < 3; column++) {
		test.walls[1][column]->remove_from_group("stone");
		test.walls[1][column]->add_to_group("wood");
		test.walls[1][column]->set_collision_layer(4);
		test.walls[1][column]->set_collision_mask(2);
		test.walls[1][column]->set_collision_priority(2.0);
		test.walls[1][column]->set_physics_material_override(ice);
	}
	test.chunk->bake();
	_flush();

	StaticBody2D *plain = test.hit_body(0, 0);
	StaticBody2D *slippery = test.hit_body(1, 0);
	REQUIRE(plain != nullptr);
	REQUIRE(slippery != nullptr);
	CHECK(plain != slippery);
	CHECK(plain->get_parent() == test.chunk);
	CHECK(slippery->get_parent() == test.chunk);
	CHECK(plain->is_in_group("wood"));
	CHECK(slippery->is_in_group("wood"));
	CHECK(plain->get_collision_layer() == 1);
	CHECK(plain->get_physics_material_override().is_null());
	CHECK(slippery->get_collision_layer() == 4);
	CHECK(slippery->get_collision_mask() == 2);
	CHECK(slippery->get_collision_priority() == doctest::Approx(2.0));
	CHECK(slippery->get_physics_material_override() == ice);
	CHECK(_get_colliders(test.chunk).size() == 2);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-27: The walls of a group are solid again if a script frees its collider") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	StaticBody2D *wood = test.hit_body(0, 0);
	StaticBody2D *stone = test.hit_body(1, 0);
	REQUIRE(wood != nullptr);
	REQUIRE(wood->get_parent() == test.chunk);

	SUBCASE("Freed") {
		memdelete(wood);
	}
	SUBCASE("Taken away") {
		test.chunk->remove_child(wood); // The chunk frees it.
	}
	_flush();
	CHECK(baked_calls == 1);
	for (int column = 0; column < 3; column++) {
		CHECK(test.hit(0, column) == test.walls[0][column]);
		CHECK(test.chunk->get_skip_reason(test.walls[0][column]) == CollisionChunk2D::SKIP_REASON_CHANGED);
	}
	CHECK(test.hit(1, 0) == stone);
	CHECK(test.hit(2, 0) == test.chunk);
	CHECK(test.chunk->get_shape_count() == 2);

	test.chunk->bake();
	_flush();
	REQUIRE(test.hit_body(0, 0) != nullptr);
	CHECK(test.hit_body(0, 0)->get_parent() == test.chunk);
	CHECK(test.hit_body(0, 0)->is_in_group("wood"));
	CHECK(test.chunk->get_shape_count() == 3);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-27: A painted wall is solid again if a script frees the collider of its group") {
	if (!_has_physics()) {
		return;
	}

	PaintedLevel test;
	test.wall->add_to_group("wood");
	test.chunk->set_collider_groups(_make_groups({ "wood" }));
	test.chunk->bake();
	_flush();
	const Vector<StaticBody2D *> colliders = _get_colliders(test.chunk);
	REQUIRE(colliders.size() == 1);
	CHECK(test.hit(Vector2(1, 1)) == colliders[0]);

	memdelete(colliders[0]);
	_flush();
	CHECK(test.hit(Vector2(1, 1)) == test.wall);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-28: Empty, double and reserved names in the list do no harm") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	test.walls[2][0]->add_to_group("_reserved");
	test.chunk->set_collider_groups(_make_groups({ "", "wood", "_reserved", "wood", "nobody", "stone" }));
	test.chunk->bake();
	_flush();
	CHECK(test.chunk->get_merged_bodies().size() == 9);
	CHECK(test.chunk->get_shape_count() == 3);
	CHECK(_get_colliders(test.chunk).size() == 2);
	REQUIRE(test.hit_body(0, 0) != nullptr);
	CHECK(test.hit_body(0, 0)->is_in_group("wood"));
	CHECK(test.hit(2, 0) == test.chunk);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-29: The first six groups have different colors, then they start again") {
	const Color without_group = CollisionChunk2D::get_group_color(-1);
	CHECK(without_group.a == 1);
	for (int i = 0; i < 6; i++) {
		const Color color = CollisionChunk2D::get_group_color(i);
		CHECK(color.a == 1);
		CHECK_FALSE_MESSAGE(color.is_equal_approx(without_group), "Walls without a group have a color of their own.");
		for (int j = 0; j < i; j++) {
			CHECK_FALSE(color.is_equal_approx(CollisionChunk2D::get_group_color(j)));
		}
		CHECK_MESSAGE(CollisionChunk2D::get_group_color(i + 6) == color, "They start again.");
	}
}

#ifdef DEBUG_ENABLED
TEST_CASE("[SceneTree][CollisionChunk2D] Only a click on the border of the area selects the chunk") {
	CollisionChunk2D *chunk = memnew(CollisionChunk2D);
	chunk->set_size(Vector2(200, 100));
	CHECK(chunk->_edit_is_selected_on_click(Vector2(100, 0), 4));
	CHECK(chunk->_edit_is_selected_on_click(Vector2(-97, 20), 4));
	CHECK(chunk->_edit_is_selected_on_click(Vector2(30, 53), 4));
	CHECK(chunk->_edit_is_selected_on_click(Vector2(103, -53), 4));
	CHECK_FALSE_MESSAGE(chunk->_edit_is_selected_on_click(Vector2(), 4), "The walls inside stay easy to click.");
	CHECK_FALSE(chunk->_edit_is_selected_on_click(Vector2(94, 0), 4));
	CHECK_FALSE(chunk->_edit_is_selected_on_click(Vector2(106, 0), 4));
	CHECK_FALSE(chunk->_edit_is_selected_on_click(Vector2(100, 60), 4));
	memdelete(chunk);
}
#endif // DEBUG_ENABLED

TEST_CASE("[SceneTree][CollisionChunk2D] All chunks of a tree can be built again at once") {
	Node2D *level = _add_level();
	CollisionChunk2D *first = _add_chunk(level, Vector2(), Vector2(100, 100));
	CollisionChunk2D *second = _add_chunk(level, Vector2(200, 0), Vector2(100, 100));
	_flush();
	for (int i = 0; i < 2; i++) {
		_add_wall(level, Vector2(i * 20, 0));
		_add_wall(level, Vector2(200 + i * 20, 0));
	}
	_flush();
	CHECK(first->get_merged_bodies().is_empty());

	CollisionChunk2D::bake_all(SceneTree::get_singleton());
	_flush();
	CHECK(first->get_merged_bodies().size() == 2);
	CHECK(second->get_merged_bodies().size() == 2);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-18: The numbers of each group for the inspector") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	CHECK(test.chunk->get_single_shape_count() == 9);
	CHECK(test.chunk->get_group_wall_count(StringName()) == 3);
	CHECK(test.chunk->get_group_wall_count("wood") == 3);
	CHECK(test.chunk->get_group_shape_count("wood") == 1);
	CHECK(test.chunk->get_group_wall_count("nobody") == 0);
	CHECK(test.chunk->get_group_shape_count("nobody") == 0);

	test.walls[0][0]->set_collision_layer(2);
	_flush();
	CHECK(test.chunk->get_single_shape_count() == 8);
	CHECK(test.chunk->get_group_wall_count("wood") == 2);

	test.chunk->set_enabled(false);
	_flush();
	CHECK(test.chunk->get_single_shape_count() == 0);
	CHECK(test.chunk->get_group_wall_count("stone") == 0);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-19: The chunk warns when no wall is merged") {
	Node2D *level = _add_level();
	CollisionChunk2D *chunk = _add_chunk(level, Vector2(), Vector2(100, 100));
	CHECK_MESSAGE(chunk->get_configuration_warnings().is_empty(), "Nothing is known before the first build.");
	_flush();
	REQUIRE(chunk->get_configuration_warnings().size() == 1);
	CHECK(chunk->get_configuration_warnings()[0].begins_with("No wall is merged."));

	chunk->set_enabled(false);
	_flush();
	CHECK_MESSAGE(chunk->get_configuration_warnings().is_empty(), "Switched off, that is no surprise.");
	chunk->set_enabled(true);

	_add_wall(level, Vector2(0, 0));
	_add_wall(level, Vector2(20, 0));
	chunk->bake();
	_flush();
	CHECK(chunk->get_configuration_warnings().is_empty());

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk2D] REQ-28: The chunk warns about a name in the list that it ignores") {
	CollisionChunk2D *chunk = memnew(CollisionChunk2D);
	chunk->set_collider_groups(_make_groups({ "wood", "stone" }));
	CHECK(chunk->get_configuration_warnings().is_empty());

	for (const String name : { "", "wood", "_reserved" }) {
		chunk->set_collider_groups(_make_groups({ "wood", name }));
		REQUIRE(chunk->get_configuration_warnings().size() == 1);
		CHECK(chunk->get_configuration_warnings()[0].begins_with("Collider Groups has an empty, double or reserved name."));
		chunk->set_enabled(false);
		CHECK_MESSAGE(chunk->get_configuration_warnings().size() == 1, "Also while it is switched off.");
		chunk->set_enabled(true);
	}
	memdelete(chunk);
}

} // namespace TestCollisionChunk2D

#endif // PHYSICS_2D_DISABLED
