/**************************************************************************/
/*  physics_direct_space_state_3d.cpp                                     */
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

#include "physics_direct_space_state_3d.h"

#include "core/object/class_db.h"
#include "core/variant/typed_array.h"

Dictionary PhysicsDirectSpaceState3D::_intersect_ray(RequiredParam<PhysicsRayQueryParameters3D> p_ray_query) {
	EXTRACT_PARAM_OR_FAIL_V(ray_query, p_ray_query, Dictionary());

	PS3DT::RayResult result;
	bool res = intersect_ray(ray_query->get_parameters(), result);

	if (!res) {
		return Dictionary();
	}

	Dictionary d;
	d["position"] = result.position;
	d["normal"] = result.normal;
	d["face_index"] = result.face_index;
	d["collider_id"] = result.collider_id;
	d["collider"] = result.get_collider();
	d["shape"] = result.shape;
	d["rid"] = result.rid;

	return d;
}

TypedArray<Dictionary> PhysicsDirectSpaceState3D::_intersect_point(RequiredParam<PhysicsPointQueryParameters3D> p_point_query, int p_max_results) {
	EXTRACT_PARAM_OR_FAIL_V(point_query, p_point_query, TypedArray<Dictionary>());

	Vector<PS3DT::ShapeResult> ret;
	ret.resize(p_max_results);

	int rc = intersect_point(point_query->get_parameters(), ret.ptrw(), ret.size());

	if (rc == 0) {
		return TypedArray<Dictionary>();
	}

	TypedArray<Dictionary> r;
	r.resize(rc);
	for (int i = 0; i < rc; i++) {
		Dictionary d;
		d["rid"] = ret[i].rid;
		d["collider_id"] = ret[i].collider_id;
		d["collider"] = ret[i].get_collider();
		d["shape"] = ret[i].shape;
		r[i] = d;
	}
	return r;
}

TypedArray<Dictionary> PhysicsDirectSpaceState3D::_intersect_shape(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, int p_max_results) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, TypedArray<Dictionary>());

	Vector<PS3DT::ShapeResult> sr;
	sr.resize(p_max_results);
	int rc = intersect_shape(shape_query->get_parameters(), sr.ptrw(), sr.size());
	TypedArray<Dictionary> ret;
	ret.resize(rc);
	for (int i = 0; i < rc; i++) {
		Dictionary d;
		d["rid"] = sr[i].rid;
		d["collider_id"] = sr[i].collider_id;
		d["collider"] = sr[i].get_collider();
		d["shape"] = sr[i].shape;
		ret[i] = d;
	}

	return ret;
}

Vector<real_t> PhysicsDirectSpaceState3D::_cast_motion(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, Vector<real_t>());

	real_t closest_safe = 1.0f, closest_unsafe = 1.0f;
	bool res = cast_motion(shape_query->get_parameters(), closest_safe, closest_unsafe);
	if (!res) {
		return Vector<real_t>();
	}
	Vector<real_t> ret;
	ret.resize(2);
	ret.write[0] = closest_safe;
	ret.write[1] = closest_unsafe;
	return ret;
}

TypedArray<Vector3> PhysicsDirectSpaceState3D::_collide_shape(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, int p_max_results) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, TypedArray<Vector3>());

	Vector<Vector3> ret;
	ret.resize(p_max_results * 2);
	int rc = 0;
	bool res = collide_shape(shape_query->get_parameters(), ret.ptrw(), p_max_results, rc);
	if (!res) {
		return TypedArray<Vector3>();
	}
	TypedArray<Vector3> r;
	r.resize(rc * 2);
	for (int i = 0; i < rc * 2; i++) {
		r[i] = ret[i];
	}
	return r;
}

Dictionary PhysicsDirectSpaceState3D::_get_rest_info(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, Dictionary());

	PS3DT::ShapeRestInfo sri;

	bool res = rest_info(shape_query->get_parameters(), &sri);
	Dictionary r;
	if (!res) {
		return r;
	}

	r["point"] = sri.point;
	r["normal"] = sri.normal;
	r["rid"] = sri.rid;
	r["collider_id"] = sri.collider_id;
	r["shape"] = sri.shape;
	r["linear_velocity"] = sri.linear_velocity;

	return r;
}

bool PhysicsDirectSpaceState3D::_intersect_ray_into(RequiredParam<PhysicsRayQueryParameters3D> p_ray_query, RequiredParam<PhysicsIntersectRayResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(ray_query, p_ray_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	return intersect_ray(ray_query->get_parameters(), result->result);
}

bool PhysicsDirectSpaceState3D::_intersect_point_into(RequiredParam<PhysicsPointQueryParameters3D> p_point_query, RequiredParam<PhysicsIntersectPointResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(point_query, p_point_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	result->intersection_count = intersect_point(point_query->get_parameters(), result->result.ptr(), result->get_max_intersections());

	return result->intersection_count > 0;
}

bool PhysicsDirectSpaceState3D::_intersect_shape_into(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, RequiredParam<PhysicsIntersectShapeResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	result->intersection_count = intersect_shape(shape_query->get_parameters(), result->result.ptr(), result->get_max_intersections());

	return result->intersection_count > 0;
}

bool PhysicsDirectSpaceState3D::_cast_motion_into(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, RequiredParam<PhysicsCastMotionResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	result->safe_fraction = 1.0;
	result->unsafe_fraction = 1.0;

	return cast_motion(shape_query->get_parameters(), result->safe_fraction, result->unsafe_fraction) && result->safe_fraction < 1.0;
}

bool PhysicsDirectSpaceState3D::_collide_shape_into(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, RequiredParam<PhysicsCollideShapeResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	return collide_shape(shape_query->get_parameters(), result->result.ptr(), result->get_max_collisions(), result->collision_count);
}

bool PhysicsDirectSpaceState3D::_get_rest_info_into(RequiredParam<PhysicsShapeQueryParameters3D> p_shape_query, RequiredParam<PhysicsGetRestInfoResult3D> p_result) {
	EXTRACT_PARAM_OR_FAIL_V(shape_query, p_shape_query, false);
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, false);

	return rest_info(shape_query->get_parameters(), &result->result);
}

int PhysicsDirectSpaceState3D::_intersect_rays_into(RequiredParam<PhysicsRayQueryParameters3D> p_ray_query, const PackedVector3Array &p_from, const PackedVector3Array &p_to, RequiredParam<PhysicsIntersectRaysResult3D> p_result, const TypedArray<RID> &p_exclude_per_ray) {
	EXTRACT_PARAM_OR_FAIL_V(result, p_result, 0);
	if (unlikely(p_ray_query._is_null_dont_use())) {
		result->_clear(); // A failed query leaves no stale rows.
	}
	EXTRACT_PARAM_OR_FAIL_V(ray_query, p_ray_query, 0);

	const int count = p_from.size();
	const bool use_per_ray = !p_exclude_per_ray.is_empty();
	if (p_to.size() != count || (use_per_ray && p_exclude_per_ray.size() != count)) {
		result->_clear();
		ERR_FAIL_V_MSG(0, "intersect_rays_into(): 'from' and 'to' need the same size, and 'exclude_per_ray' must be empty or have the same size.");
	}

	result->_resize(count);
	result->hit_count = 0;
	if (count == 0) {
		return 0;
	}

	// The raw pointers below stay valid because intersect_ray() never touches the result.
	// One copy of the parameters per batch; from, to and the per-ray RID change per ray.
	PS3DT::RayParameters params = ray_query->get_parameters();
	uint8_t *hits = result->hits.ptrw();
	Vector3 *positions = result->positions.ptrw();
	Vector3 *normals = result->normals.ptrw();
	int64_t *collider_ids = result->collider_ids.ptrw();
	int32_t *shapes = result->collider_shapes.ptrw();
	int32_t *faces = result->collider_face_indices.ptrw();
	RID *rids = result->collider_rids.ptr();
	const Vector3 *from = p_from.ptr();
	const Vector3 *to = p_to.ptr();

	int hit_count = 0;
	for (int i = 0; i < count; i++) {
		params.from = from[i];
		params.to = to[i];

		RID per_ray;
		bool added = false;
		if (use_per_ray) {
			per_ray = p_exclude_per_ray[i];
			added = per_ray.is_valid() && !params.exclude.has(per_ray);
			if (added) {
				params.exclude.insert(per_ray);
			}
		}

		PS3DT::RayResult r; // Fresh per ray: backends leave it untouched on a miss.
		const bool hit = intersect_ray(params, r);
		if (hit) {
			hits[i] = 1;
			positions[i] = r.position;
			normals[i] = r.normal;
			collider_ids[i] = (int64_t)r.collider_id;
			shapes[i] = r.shape;
			faces[i] = r.face_index;
			rids[i] = r.rid;
			hit_count++;
		} else {
			hits[i] = 0;
			positions[i] = Vector3();
			normals[i] = Vector3();
			collider_ids[i] = 0;
			shapes[i] = 0;
			faces[i] = -1;
			rids[i] = RID();
		}

		if (added) {
			params.exclude.erase(per_ray); // Never erase a RID of the shared set.
		}
	}

	result->hit_count = hit_count;
	return hit_count;
}

PhysicsDirectSpaceState3D::PhysicsDirectSpaceState3D() {
}

void PhysicsDirectSpaceState3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("intersect_ray", "parameters"), &PhysicsDirectSpaceState3D::_intersect_ray);
	ClassDB::bind_method(D_METHOD("intersect_point", "parameters", "max_results"), &PhysicsDirectSpaceState3D::_intersect_point, DEFVAL(32));
	ClassDB::bind_method(D_METHOD("intersect_shape", "parameters", "max_results"), &PhysicsDirectSpaceState3D::_intersect_shape, DEFVAL(32));
	ClassDB::bind_method(D_METHOD("cast_motion", "parameters"), &PhysicsDirectSpaceState3D::_cast_motion);
	ClassDB::bind_method(D_METHOD("collide_shape", "parameters", "max_results"), &PhysicsDirectSpaceState3D::_collide_shape, DEFVAL(32));
	ClassDB::bind_method(D_METHOD("get_rest_info", "parameters"), &PhysicsDirectSpaceState3D::_get_rest_info);

	ClassDB::bind_method(D_METHOD("intersect_ray_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_intersect_ray_into);
	ClassDB::bind_method(D_METHOD("intersect_point_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_intersect_point_into);
	ClassDB::bind_method(D_METHOD("intersect_shape_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_intersect_shape_into);
	ClassDB::bind_method(D_METHOD("cast_motion_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_cast_motion_into);
	ClassDB::bind_method(D_METHOD("collide_shape_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_collide_shape_into);
	ClassDB::bind_method(D_METHOD("get_rest_info_into", "parameters", "result"), &PhysicsDirectSpaceState3D::_get_rest_info_into);
	ClassDB::bind_method(D_METHOD("intersect_rays_into", "parameters", "from", "to", "result", "exclude_per_ray"), &PhysicsDirectSpaceState3D::_intersect_rays_into, DEFVAL(TypedArray<RID>()));
}
