/**************************************************************************/
/*  test_box_joiner_3d.cpp                                                */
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

TEST_FORCE_LINK(test_box_joiner_3d)

#ifndef PHYSICS_3D_DISABLED

#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "scene/3d/physics/area_3d.h"
#include "scene/3d/physics/box_joiner_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/physics_material.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"

#ifndef NAVIGATION_3D_DISABLED
#include "scene/resources/3d/navigation_mesh_source_geometry_data_3d.h"
#include "scene/resources/navigation_mesh.h"
#endif // NAVIGATION_3D_DISABLED

namespace TestBoxJoiner3D {

using Boxes = LocalVector<BoxJoiner3D::Box>;

static BoxJoiner3D::Box _box(const Vector3 &p_position, const Vector3 &p_size = Vector3(1, 1, 1), const Basis &p_basis = Basis()) {
	BoxJoiner3D::Box box;
	box.transform = Transform3D(p_basis, p_position);
	box.size = p_size;
	CHECK(BoxJoiner3D::normalize(box));
	return box;
}

static Boxes _join(const Boxes &p_boxes) {
	Boxes joined;
	LocalVector<uint32_t> targets;
	BoxJoiner3D::join(p_boxes, joined, targets);
	REQUIRE(targets.size() == p_boxes.size());
	for (const uint32_t target : targets) {
		REQUIRE(target < joined.size());
	}
	return joined;
}

static bool _has_point(const Boxes &p_boxes, const Vector3 &p_point, real_t p_grow = 0) {
	for (const BoxJoiner3D::Box &box : p_boxes) {
		const Vector3 distance = box.transform.basis.xform_inv(p_point - box.transform.origin).abs() - box.size * 0.5;
		if (distance[distance.max_axis_index()] <= p_grow) {
			return true;
		}
	}
	return false;
}

static double _get_volume(const Boxes &p_boxes) {
	double volume = 0;
	for (const BoxJoiner3D::Box &box : p_boxes) {
		volume += double(box.size.x) * box.size.y * box.size.z;
	}
	return volume;
}

// 1,000 points: what was solid before is solid after, and what was empty stays empty. At most 1 mm off.
static void _check_same_space(const Boxes &p_before, const Boxes &p_after) {
	AABB space(p_before[0].transform.origin, Vector3());
	for (const BoxJoiner3D::Box &box : p_before) {
		space.expand_to(box.transform.origin + box.size);
		space.expand_to(box.transform.origin - box.size);
	}
	RandomPCG random(961);
	int wrong = 0;
	for (int i = 0; i < 1000; i++) {
		const Vector3 point = space.position + space.size * Vector3(random.randf(), random.randf(), random.randf());
		if (_has_point(p_before, point) && !_has_point(p_after, point, 0.0011)) {
			wrong++;
		}
		if (_has_point(p_after, point) && !_has_point(p_before, point, 0.0011)) {
			wrong++;
		}
	}
	CHECK(wrong == 0);
}

TEST_CASE("[BoxJoiner3D] REQ-1 Boxes side by side become larger boxes") {
	Boxes boxes;
	SUBCASE("A closed floor becomes one box") {
		for (int x = 0; x < 12; x++) {
			for (int z = 0; z < 8; z++) {
				boxes.push_back(_box(Vector3(x * 2, 0, z * 2), Vector3(2, 0.5, 2)));
			}
		}
		const Boxes joined = _join(boxes);
		REQUIRE(joined.size() == 1);
		CHECK(joined[0].size.is_equal_approx(Vector3(24, 0.5, 16)));
		CHECK(joined[0].transform.origin.is_equal_approx(Vector3(11, 0, 7)));
		_check_same_space(boxes, joined);
	}
	SUBCASE("Floor and wall become two boxes") {
		for (int x = 0; x < 6; x++) {
			for (int z = 0; z < 6; z++) {
				boxes.push_back(_box(Vector3(x, 0, z)));
			}
			boxes.push_back(_box(Vector3(x, 1, 0)));
			boxes.push_back(_box(Vector3(x, 2, 0)));
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() == 2);
		CHECK(_get_volume(joined) == doctest::Approx(48.0));
		_check_same_space(boxes, joined);
	}
	SUBCASE("Rows of different length become a larger box in a second pass") {
		boxes.push_back(_box(Vector3(0, 0, 0), Vector3(1, 1, 1)));
		boxes.push_back(_box(Vector3(0, 0, 1), Vector3(1, 1, 1)));
		boxes.push_back(_box(Vector3(1.5, 0, 0.5), Vector3(2, 1, 2)));
		CHECK(_join(boxes).size() == 1);
	}
	SUBCASE("A box inside another one and a double one disappear") {
		boxes.push_back(_box(Vector3(1, 1, 1), Vector3(1, 1, 1)));
		boxes.push_back(_box(Vector3(), Vector3(8, 8, 8)));
		boxes.push_back(_box(Vector3(), Vector3(8, 8, 8)));
		const Boxes joined = _join(boxes);
		REQUIRE(joined.size() == 1);
		CHECK(joined[0].size.is_equal_approx(Vector3(8, 8, 8)));
	}
	SUBCASE("Nothing in, nothing out") {
		CHECK(_join(boxes).is_empty());
	}
}

TEST_CASE("[BoxJoiner3D] REQ-1 Every box knows the larger one it went into") {
	Boxes boxes;
	boxes.push_back(_box(Vector3(0, 0, 0)));
	boxes.push_back(_box(Vector3(5, 0, 0)));
	boxes.push_back(_box(Vector3(1, 0, 0)));
	boxes.push_back(_box(Vector3(0.5, 0, 0), Vector3(0.5, 0.5, 0.5)));
	Boxes joined;
	LocalVector<uint32_t> targets;
	BoxJoiner3D::join(boxes, joined, targets);
	REQUIRE(joined.size() == 2);
	REQUIRE(targets.size() == 4);
	CHECK(targets[0] == targets[2]);
	CHECK(targets[0] == targets[3]);
	CHECK(targets[0] != targets[1]);
	CHECK_MESSAGE(joined[targets[1]].transform == boxes[1].transform, "A box that stays alone does not change.");
}

TEST_CASE("[BoxJoiner3D] REQ-2 Turned, scaled and mirrored boxes fill the same space") {
	Boxes boxes;
	const Basis turned = Basis::from_euler(Vector3(0.3, 0.7, -0.2));
	SUBCASE("A turned row, every other box turned by another 90 degrees") {
		for (int i = 0; i < 10; i++) {
			const bool is_other = i % 2 == 1;
			const Basis basis = is_other ? turned * Basis(Vector3(0, 1, 0), Math::PI / 2) : turned;
			boxes.push_back(_box(turned.xform(Vector3(i * 2, 0, 0)), is_other ? Vector3(3, 1, 2) : Vector3(2, 1, 3), basis));
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() == 1);
		CHECK(_get_volume(joined) == doctest::Approx(60.0));
		_check_same_space(boxes, joined);
	}
	SUBCASE("Scaled boxes have their real size") {
		boxes.push_back(_box(Vector3(0, 0, 0), Vector3(1, 1, 1), Basis::from_scale(Vector3(2, 1, 1))));
		boxes.push_back(_box(Vector3(1.5, 0, 0)));
		const Boxes joined = _join(boxes);
		REQUIRE(joined.size() == 1);
		CHECK(joined[0].size.is_equal_approx(Vector3(3, 1, 1)));
	}
	SUBCASE("Mirrored boxes") {
		boxes.push_back(_box(turned.xform(Vector3(0, 0, 0)), Vector3(1, 2, 3), turned * Basis::from_scale(Vector3(-1, 1, 1))));
		boxes.push_back(_box(turned.xform(Vector3(1, 0, 0)), Vector3(1, 2, 3), turned));
		const Boxes joined = _join(boxes);
		REQUIRE(joined.size() == 1);
		CHECK(joined[0].transform.basis.determinant() > 0);
		_check_same_space(boxes, joined);
	}
	SUBCASE("Far away from the origin") {
		const Vector3 far_away(3000, 100, -2000);
		for (int i = 0; i < 20; i++) {
			boxes.push_back(_box(far_away + turned.xform(Vector3(i, 0, 0)), Vector3(1, 1, 1), turned));
		}
		CHECK(_join(boxes).size() == 1);
	}
	SUBCASE("Another rotation is not joined") {
		boxes.push_back(_box(Vector3(0, 0, 0)));
		boxes.push_back(_box(Vector3(1, 0, 0), Vector3(1, 1, 1), Basis(Vector3(0, 1, 0), 0.01)));
		CHECK(_join(boxes).size() == 2);
	}
	SUBCASE("Many small steps do not become a large one") {
		for (int i = 0; i < 50; i++) {
			boxes.push_back(_box(Vector3(i, i * 0.0009, 0)));
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() < 50);
		_check_same_space(boxes, joined);
	}
	SUBCASE("A random heap") {
		RandomPCG random(7);
		for (int i = 0; i < 400; i++) {
			boxes.push_back(_box(turned.xform(Vector3(random.rand(8), random.rand(8), random.rand(8))), Vector3(1, 1, 1), turned));
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() < 200);
		_check_same_space(boxes, joined);
		_check_same_space(joined, _join(joined));
	}
}

TEST_CASE("[BoxJoiner3D] REQ-2 A skewed or flat box is no box") {
	BoxJoiner3D::Box box;
	box.size = Vector3(1, 1, 1);
	box.transform.basis = Basis(Vector3(1, 0, 0), Vector3(0.5, 1, 0), Vector3(0, 0, 1));
	CHECK_FALSE(BoxJoiner3D::normalize(box));
	box.transform.basis = Basis::from_scale(Vector3(1, 0, 1));
	CHECK_FALSE(BoxJoiner3D::normalize(box));
	box.transform.basis = Basis();
	box.size = Vector3(1, 0, 1);
	CHECK_FALSE(BoxJoiner3D::normalize(box));
	box.size = Vector3(1, 2, 3);
	CHECK(BoxJoiner3D::normalize(box));
	CHECK(box.size.is_equal_approx(Vector3(1, 2, 3)));
}

TEST_CASE("[BoxJoiner3D] REQ-3 Gaps up to 1 mm are closed, larger ones, windows and rooms stay empty") {
	Boxes boxes;
	SUBCASE("Gap of 1 mm") {
		boxes.push_back(_box(Vector3(0, 0, 0)));
		boxes.push_back(_box(Vector3(1.001, 0, 0)));
		CHECK(_join(boxes).size() == 1);
	}
	SUBCASE("Gap of 2 mm") {
		boxes.push_back(_box(Vector3(0, 0, 0)));
		boxes.push_back(_box(Vector3(1.002, 0, 0)));
		CHECK(_join(boxes).size() == 2);
	}
	SUBCASE("Other size at the seam") {
		boxes.push_back(_box(Vector3(0, 0, 0)));
		boxes.push_back(_box(Vector3(1, 0, 0), Vector3(1, 1.01, 1)));
		CHECK(_join(boxes).size() == 2);
	}
	SUBCASE("A wall with a window") {
		for (int x = 0; x < 5; x++) {
			for (int y = 0; y < 5; y++) {
				if (x != 2 || y != 2) {
					boxes.push_back(_box(Vector3(x, y, 0)));
				}
			}
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() < 24);
		CHECK_FALSE(_has_point(joined, Vector3(2, 2, 0)));
		CHECK(_get_volume(joined) == doctest::Approx(24.0));
	}
	SUBCASE("A closed room") {
		for (int x = 0; x < 5; x++) {
			for (int y = 0; y < 5; y++) {
				for (int z = 0; z < 5; z++) {
					if (x == 0 || x == 4 || y == 0 || y == 4 || z == 0 || z == 4) {
						boxes.push_back(_box(Vector3(x, y, z)));
					}
				}
			}
		}
		const Boxes joined = _join(boxes);
		CHECK(joined.size() <= 10);
		CHECK_FALSE(_has_point(joined, Vector3(2, 2, 2)));
		CHECK_FALSE(_has_point(joined, Vector3(1, 1, 1)));
		CHECK(_get_volume(joined) == doctest::Approx(98.0));
	}
}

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
	if (Object::cast_to<PhysicsServer3DDummy>(PhysicsServer3D::get_singleton())) {
		MESSAGE("Not tested: this build has no 3D physics server.");
		return false;
	}
	return true;
}

static CollisionShape3D *_add_box(CollisionObject3D *p_parent, const Vector3 &p_position) {
	Ref<BoxShape3D> shape;
	shape.instantiate();
	CollisionShape3D *box = memnew(CollisionShape3D);
	box->set_shape(shape);
	box->set_position(p_position);
	p_parent->add_child(box);
	return box;
}

static bool _is_hit(const Vector3 &p_point) {
	SceneTree::get_singleton()->flush_transform_notifications();
	// A step hands changed shapes over to the space.
	PhysicsServer3D::get_singleton()->step(0.01);

	PhysicsDirectSpaceState3D *space = SceneTree::get_singleton()->get_root()->get_world_3d()->get_direct_space_state();
	REQUIRE(space != nullptr);
	PS3DT::PointParameters parameters;
	parameters.position = p_point;
	PS3DT::ShapeResult result;
	return space->intersect_point(parameters, &result, 1) > 0;
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-10 A resting wall is not hit until the end of the rest") {
	if (!_has_physics()) {
		return;
	}

	StaticBody3D *wall = memnew(StaticBody3D);
	CollisionShape3D *box = _add_box(wall, Vector3());
	SceneTree::get_singleton()->get_root()->add_child(wall);
	CHECK_FALSE(wall->is_chunk_resting());
	CHECK(_is_hit(Vector3()));

	SUBCASE("Resting") {
		wall->set_chunk_hook(_make_hook());
		CHECK(wall->is_chunk_resting());
		CHECK_FALSE(_is_hit(Vector3()));

		// New and switched shapes rest too.
		_add_box(wall, Vector3(5, 0, 0));
		box->set_disabled(true);
		box->set_disabled(false);
		CHECK_FALSE(_is_hit(Vector3()));
		CHECK_FALSE(_is_hit(Vector3(5, 0, 0)));

		box->set_disabled(true);
		wall->set_chunk_hook(Callable());
		CHECK_FALSE(wall->is_chunk_resting());
		CHECK_FALSE_MESSAGE(_is_hit(Vector3()), "A shape that the game switched off stays off.");
		CHECK(_is_hit(Vector3(5, 0, 0)));
		box->set_disabled(false);
		CHECK(_is_hit(Vector3()));
	}
	SUBCASE("Only watched, as in the editor") {
		wall->set_chunk_hook(_make_hook(), false);
		CHECK(wall->has_chunk_hook());
		CHECK_FALSE(wall->is_chunk_resting());
		CHECK(_is_hit(Vector3()));
	}
	SUBCASE("The chunk was freed") {
		Node3D *chunk = memnew(Node3D);
		const Callable hook = Callable(chunk, "show");
		wall->set_chunk_hook(hook);
		memdelete(chunk);
		CHECK(wall->is_chunk_resting());
		wall->set_collision_layer(2); // Must not call the freed object.
		wall->set_chunk_hook(hook);
		CHECK_FALSE(wall->is_chunk_resting());
		CHECK(_is_hit(Vector3()));
	}

	memdelete(wall);
}

static void _release_wall(Object *p_body, int p_change) {
	StaticBody3D *wall = Object::cast_to<StaticBody3D>(p_body);
	wall->set_chunk_hook(Callable());
}

static int _count_owners(CollisionObject3D *p_body) {
	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	return owners.size();
}

TEST_CASE("[SceneTree][CollisionChunk3D] A chunk lets go of a wall in the middle of a change") {
	StaticBody3D *wall = memnew(StaticBody3D);
	Ref<BoxShape3D> shape;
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
		wall->set_position(Vector3(5, 0, 0));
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

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-15 Resting changes no property and no navigation mesh") {
	StaticBody3D *wall = memnew(StaticBody3D);
	CollisionShape3D *box = _add_box(wall, Vector3());
	wall->set_collision_layer(5);
	wall->set_collision_mask(6);
	SceneTree::get_singleton()->get_root()->add_child(wall);
	wall->set_chunk_hook(_make_hook());

	CHECK(wall->get_collision_layer() == 5);
	CHECK(wall->get_collision_mask() == 6);
	CHECK(wall->is_ray_pickable());
	CHECK_FALSE(box->is_disabled());
	CHECK_FALSE(wall->is_shape_owner_disabled(0));
	CHECK(wall->shape_owner_get_shape(0, 0) == box->get_shape());
	CHECK(_take_calls() == 0);

#ifndef NAVIGATION_3D_DISABLED
	Ref<NavigationMesh> navigation_mesh;
	navigation_mesh.instantiate();
	navigation_mesh->set_parsed_geometry_type(NavigationMesh::PARSED_GEOMETRY_STATIC_COLLIDERS);
	Ref<NavigationMeshSourceGeometryData3D> geometry;
	geometry.instantiate();
	StaticBody3D::navmesh_parse_source_geometry(navigation_mesh, geometry, wall);
	CHECK(geometry->has_data());
#endif // NAVIGATION_3D_DISABLED

	memdelete(wall);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-11 Every change of a watched wall calls the hook, the same value does not") {
	if (!_has_physics()) {
		return;
	}

	Window *root = SceneTree::get_singleton()->get_root();
	Node3D *level = memnew(Node3D);
	StaticBody3D *wall = memnew(StaticBody3D);
	CollisionShape3D *box = _add_box(wall, Vector3());
	level->add_child(wall);
	root->add_child(level);
	SceneTree::get_singleton()->flush_transform_notifications();
	wall->set_chunk_hook(_make_hook());
	CHECK(_take_calls() == 0);

	SUBCASE("Layer, mask, priority and picking") {
		wall->set_collision_layer(4);
		CHECK(_take_calls() == 1);
		CHECK(hook_body == wall);
		CHECK(hook_change == CollisionObject3D::CHUNK_CHANGE_PROPERTY);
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

		wall->set_ray_pickable(false);
		CHECK(_take_calls() == 1);
		wall->set_ray_pickable(false);
		CHECK(_take_calls() == 0);
	}

	SUBCASE("Shapes") {
		box->set_disabled(true);
		CHECK(_take_calls() == 1);
		box->set_disabled(true);
		CHECK(_take_calls() == 0);

		box->set_position(Vector3(5, 0, 0));
		CHECK(_take_calls() == 1);
		box->set_position(Vector3(5, 0, 0));
		CHECK(_take_calls() == 0);

		Ref<BoxShape3D> shape = box->get_shape();
		shape->set_size(Vector3(4, 1, 1));
		CHECK(_take_calls() > 0);
		CHECK(hook_change == CollisionObject3D::CHUNK_CHANGE_SHAPE);
		shape->set_margin(0.01);
		CHECK(_take_calls() > 0);
		shape->set_margin(0.01);
		CHECK(_take_calls() == 0);
		shape->set_custom_solver_bias(0.5);
		CHECK(_take_calls() > 0);

		Ref<BoxShape3D> other;
		other.instantiate();
		box->set_shape(other);
		CHECK(_take_calls() > 0);
		box->set_shape(other);
		CHECK(_take_calls() == 0);
		shape->set_size(Vector3(6, 1, 1));
		CHECK_MESSAGE(_take_calls() == 0, "The old shape no longer belongs to the wall.");

		CollisionShape3D *added = _add_box(wall, Vector3());
		CHECK(_take_calls() > 0);
		memdelete(added);
		CHECK(_take_calls() > 0);
	}

	SUBCASE("Transform, also of a parent") {
		wall->set_position(Vector3(5, 0, 0));
		CHECK(_take_calls() == 1);
		wall->set_position(Vector3(5, 0, 0));
		CHECK(_take_calls() == 0);

		level->set_position(Vector3(0, 5, 0));
		CHECK(_take_calls() == 1);
		CHECK(hook_change == CollisionObject3D::CHUNK_CHANGE_TRANSFORM);
	}

	SUBCASE("Visibility") {
		level->hide();
		CHECK(_take_calls() == 1);
		CHECK(hook_change == CollisionObject3D::CHUNK_CHANGE_VISIBILITY);
	}

	SUBCASE("Physics material") {
		Ref<PhysicsMaterial> material;
		material.instantiate();
		wall->set_physics_material_override(material);
		CHECK_MESSAGE(_take_calls() == 0, "It has the values that a body without a material has.");
		material->set_friction(0.5);
		CHECK(_take_calls() == 1);
		material->set_friction(0.5);
		CHECK(_take_calls() == 0);
		material->set_bounce(0.5);
		CHECK(_take_calls() == 1);
		wall->set_physics_material_override(Ref<PhysicsMaterial>());
		CHECK(_take_calls() == 1);
	}

	SUBCASE("Constant velocity") {
		wall->set_constant_linear_velocity(Vector3(1, 0, 0));
		CHECK(_take_calls() == 1);
		wall->set_constant_linear_velocity(Vector3(1, 0, 0));
		CHECK(_take_calls() == 0);
		wall->set_constant_angular_velocity(Vector3(1, 0, 0));
		CHECK(_take_calls() == 1);
	}

	SUBCASE("Leaving the tree") {
		level->remove_child(wall);
		CHECK(_take_calls() > 0);
		level->add_child(wall);
	}

	SUBCASE("Being disabled") {
		wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(_take_calls() == 1);
	}

	SUBCASE("No call after the end of the rest") {
		wall->set_chunk_hook(Callable());
		wall->set_collision_layer(8);
		wall->set_position(Vector3(3, 0, 0));
		Ref<BoxShape3D> shape = box->get_shape();
		shape->set_size(Vector3(2, 2, 2));
		CHECK(_take_calls() == 0);
	}

	memdelete(level);
}

} // namespace TestBoxJoiner3D

#endif // PHYSICS_3D_DISABLED
