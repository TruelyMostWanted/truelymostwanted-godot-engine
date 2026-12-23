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
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/area_2d.h"
#include "scene/2d/physics/collision_chunk_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/joints/pin_joint_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/2d/physics/static_body_2d.h"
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
	CHECK(chunk->get_size() == Vector2(1024, 1024));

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

TEST_CASE("[SceneTree][CollisionChunk2D] Only static bodies below the parent of the chunk belong to it") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] The center of the outline in the turned and scaled area decides") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] A wall in two areas belongs to the first chunk in the tree") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] Several calls of bake() build once and take in new walls") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] An empty area is no error") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] A wall that a script may know stays single") {
	SkipLevel test;
	CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);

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
		test.wall->connect("renamed", callable_mp_static(&_on_wall_changed).bind(test.wall));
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

TEST_CASE("[SceneTree][CollisionChunk2D] A wall with a collision exception stays single, whoever asked for it") {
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

TEST_CASE("[SceneTree][CollisionChunk2D] Round shapes, lines and broken polygons stay single, the others go on") {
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
		convex->set_points({ Vector2(-10, -10), Vector2(10, -10), Vector2(0, 0), Vector2(10, 10), Vector2(-10, 10) });
		test.set_shape(convex);
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk2D::SKIP_DETAIL_BROKEN);
		convex->set_points({ Vector2(-10, -10), Vector2(10, -10), Vector2(10, 10), Vector2(-10, 10) });
		CHECK(test.bake() == CollisionChunk2D::SKIP_REASON_NONE);
	}
}

TEST_CASE("[SceneTree][CollisionChunk2D] One-way, disabled and moving surfaces stay single") {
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

} // namespace TestCollisionChunk2D

#endif // PHYSICS_2D_DISABLED
