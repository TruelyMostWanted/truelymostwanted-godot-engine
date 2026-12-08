/**************************************************************************/
/*  test_physics_intersect_rays.cpp                                       */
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

TEST_FORCE_LINK(test_physics_intersect_rays)

#ifndef PHYSICS_2D_DISABLED
#include "servers/physics_2d/direct_states/physics_direct_space_state_2d.h"
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"
#endif // PHYSICS_3D_DISABLED

namespace TestPhysicsIntersectRays {

#ifndef PHYSICS_2D_DISABLED

// Hits every ray whose from.x >= 0. Records whether RID 5 was excluded for each call.
class MockSpace2D : public PhysicsDirectSpaceState2D {
public:
	Vector<bool> excluded_five;
	int calls = 0;

	bool intersect_ray(const PS2DT::RayParameters &p_parameters, PS2DT::RayResult &r_result) override {
		calls++;
		excluded_five.push_back(p_parameters.exclude.has(RID::from_uint64(5)));
		if (p_parameters.from.x < 0) {
			return false;
		}
		r_result.position = p_parameters.to;
		r_result.normal = Vector2(0, -1);
		r_result.rid = RID::from_uint64(100 + (uint64_t)p_parameters.from.x);
		r_result.collider_id = ObjectID((uint64_t)(1000 + (int)p_parameters.from.x));
		r_result.shape = 2;
		return true;
	}
	int intersect_point(const PS2DT::PointParameters &, PS2DT::ShapeResult *, int) override { return 0; }
	int intersect_shape(const PS2DT::ShapeParameters &, PS2DT::ShapeResult *, int) override { return 0; }
	bool cast_motion(const PS2DT::ShapeParameters &, real_t &, real_t &) override { return false; }
	bool collide_shape(const PS2DT::ShapeParameters &, Vector2 *, int, int &) override { return false; }
	bool rest_info(const PS2DT::ShapeParameters &, PS2DT::ShapeRestInfo *) override { return false; }
};

static int run_2d(MockSpace2D &p_space, const PackedVector2Array &p_from, const PackedVector2Array &p_to, Ref<PhysicsIntersectRaysResult2D> p_result, const TypedArray<RID> &p_per_ray = TypedArray<RID>()) {
	Ref<PhysicsRayQueryParameters2D> query;
	query.instantiate();
	return p_space.call("intersect_rays_into", query, p_from, p_to, p_result, p_per_ray);
}

TEST_CASE("[Servers][Physics2D] intersect_rays_into fills hits and miss values") {
	MockSpace2D space;
	Ref<PhysicsIntersectRaysResult2D> result;
	result.instantiate();

	PackedVector2Array from = { Vector2(1, 0), Vector2(-1, 0), Vector2(3, 0) };
	PackedVector2Array to = { Vector2(1, 5), Vector2(-1, 5), Vector2(3, 5) };
	CHECK(run_2d(space, from, to, result) == 2);

	CHECK(result->get_hit_count() == 2);
	CHECK(result->get_hits().size() == 3);
	CHECK(result->is_hit(0));
	CHECK_FALSE(result->is_hit(1));
	CHECK(result->get_position(0) == Vector2(1, 5));
	CHECK(result->get_position(1) == Vector2());
	CHECK(result->get_normal(2) == Vector2(0, -1));
	CHECK(result->get_collider_ids()[0] == 1001);
	CHECK(result->get_collider_ids()[1] == 0);
	CHECK(result->get_collider_rid(2) == RID::from_uint64(103));
	CHECK(result->get_collider_rid(1) == RID());
	CHECK(result->get_collider_shapes()[2] == 2);
	CHECK(result->get_collider_shapes()[1] == 0);
}

TEST_CASE("[Servers][Physics2D] intersect_rays_into with zero rays and reuse with another count") {
	MockSpace2D space;
	Ref<PhysicsIntersectRaysResult2D> result;
	result.instantiate();

	PackedVector2Array from = { Vector2(1, 0), Vector2(2, 0), Vector2(3, 0) };
	CHECK(run_2d(space, from, from, result) == 3);
	CHECK(result->get_hits().size() == 3);

	CHECK(run_2d(space, PackedVector2Array(), PackedVector2Array(), result) == 0);
	CHECK(result->get_hits().size() == 0);
	CHECK(result->get_positions().size() == 0);
	CHECK(result->get_hit_count() == 0);

	PackedVector2Array one = { Vector2(4, 0) };
	CHECK(run_2d(space, one, one, result) == 1);
	CHECK(result->get_hits().size() == 1);
	CHECK(result->get_collider_ids()[0] == 1004);
}

TEST_CASE("[Servers][Physics2D] intersect_rays_into clears the result on a size mismatch") {
	MockSpace2D space;
	Ref<PhysicsIntersectRaysResult2D> result;
	result.instantiate();

	PackedVector2Array from = { Vector2(1, 0), Vector2(2, 0) };
	CHECK(run_2d(space, from, from, result) == 2);

	PackedVector2Array short_to = { Vector2(1, 0) };
	TypedArray<RID> per_ray;
	per_ray.push_back(RID::from_uint64(9));

	ERR_PRINT_OFF;
	CHECK(run_2d(space, from, short_to, result) == 0);
	CHECK(result->get_hits().size() == 0);
	CHECK(result->get_hit_count() == 0);

	CHECK(run_2d(space, from, from, result) == 2);
	CHECK(run_2d(space, from, from, result, per_ray) == 0);
	ERR_PRINT_ON;
	CHECK(result->get_hits().size() == 0);
	CHECK(result->get_hit_count() == 0);
}

TEST_CASE("[Servers][Physics2D] intersect_rays_into reports an out-of-range ray index") {
	MockSpace2D space;
	Ref<PhysicsIntersectRaysResult2D> result;
	result.instantiate();

	PackedVector2Array from = { Vector2(1, 0) };
	CHECK(run_2d(space, from, from, result) == 1);

	ERR_PRINT_OFF;
	CHECK_FALSE(result->is_hit(1));
	CHECK_FALSE(result->is_hit(-1));
	CHECK(result->get_position(5) == Vector2());
	CHECK(result->get_collider_rid(5) == RID());
	ERR_PRINT_ON;
}

TEST_CASE("[Servers][Physics2D] intersect_rays_into per-ray exclusion keeps a shared RID") {
	MockSpace2D space;
	Ref<PhysicsIntersectRaysResult2D> result;
	result.instantiate();

	Ref<PhysicsRayQueryParameters2D> query;
	query.instantiate();
	TypedArray<RID> shared;
	shared.push_back(RID::from_uint64(5));
	query->set_exclude(shared);

	PackedVector2Array from = { Vector2(1, 0), Vector2(2, 0), Vector2(3, 0) };
	TypedArray<RID> per_ray;
	per_ray.push_back(RID::from_uint64(7));
	per_ray.push_back(RID::from_uint64(5)); // Already in the shared set: must stay for ray 2.
	per_ray.push_back(RID());

	int hits = space.call("intersect_rays_into", query, from, from, result, per_ray);
	CHECK(hits == 3);
	REQUIRE(space.excluded_five.size() == 3);
	CHECK(space.excluded_five[0]);
	CHECK(space.excluded_five[1]);
	CHECK(space.excluded_five[2]);
	CHECK(query->get_parameters().exclude.size() == 1); // The query object is not modified.
}

#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED

class MockSpace3D : public PhysicsDirectSpaceState3D {
public:
	bool intersect_ray(const PS3DT::RayParameters &p_parameters, PS3DT::RayResult &r_result) override {
		if (p_parameters.from.x < 0) {
			return false;
		}
		r_result.position = p_parameters.to;
		r_result.normal = Vector3(0, 1, 0);
		r_result.rid = RID::from_uint64(100 + (uint64_t)p_parameters.from.x);
		r_result.collider_id = ObjectID((uint64_t)(1000 + (int)p_parameters.from.x));
		r_result.shape = 3;
		r_result.face_index = 7;
		return true;
	}
	int intersect_point(const PS3DT::PointParameters &, PS3DT::ShapeResult *, int) override { return 0; }
	int intersect_shape(const PS3DT::ShapeParameters &, PS3DT::ShapeResult *, int) override { return 0; }
	bool cast_motion(const PS3DT::ShapeParameters &, real_t &, real_t &, PS3DT::ShapeRestInfo *) override { return false; }
	bool collide_shape(const PS3DT::ShapeParameters &, Vector3 *, int, int &) override { return false; }
	bool rest_info(const PS3DT::ShapeParameters &, PS3DT::ShapeRestInfo *) override { return false; }
	Vector3 get_closest_point_to_object_volume(RID, const Vector3) const override { return Vector3(); }
};

TEST_CASE("[Servers][Physics3D] intersect_rays_into fills hits, face indices and miss values") {
	MockSpace3D space;
	Ref<PhysicsIntersectRaysResult3D> result;
	result.instantiate();
	Ref<PhysicsRayQueryParameters3D> query;
	query.instantiate();

	PackedVector3Array from = { Vector3(1, 0, 0), Vector3(-1, 0, 0) };
	PackedVector3Array to = { Vector3(1, 5, 0), Vector3(-1, 5, 0) };
	int hits = space.call("intersect_rays_into", query, from, to, result, TypedArray<RID>());
	CHECK(hits == 1);
	CHECK(result->get_hit_count() == 1);
	CHECK(result->is_hit(0));
	CHECK_FALSE(result->is_hit(1));
	CHECK(result->get_position(0) == Vector3(1, 5, 0));
	CHECK(result->get_position(1) == Vector3());
	CHECK(result->get_collider_shapes()[0] == 3);
	CHECK(result->get_collider_face_indices()[0] == 7);
	CHECK(result->get_collider_face_indices()[1] == -1);
}

#endif // PHYSICS_3D_DISABLED

} // namespace TestPhysicsIntersectRays
