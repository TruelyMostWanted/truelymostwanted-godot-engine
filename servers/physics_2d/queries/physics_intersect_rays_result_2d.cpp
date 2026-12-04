/**************************************************************************/
/*  physics_intersect_rays_result_2d.cpp                                  */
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

#include "physics_intersect_rays_result_2d.h"

#include "core/object/class_db.h"

void PhysicsIntersectRaysResult2D::_resize(int p_count) {
	hits.resize(p_count);
	positions.resize(p_count);
	normals.resize(p_count);
	collider_ids.resize(p_count);
	collider_shapes.resize(p_count);
	collider_rids.resize(p_count);
}

void PhysicsIntersectRaysResult2D::_clear() {
	_resize(0);
	hit_count = 0;
}

bool PhysicsIntersectRaysResult2D::is_hit(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, hits.size(), false);
	return hits[p_ray_index] != 0;
}

Vector2 PhysicsIntersectRaysResult2D::get_position(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, positions.size(), Vector2());
	return positions[p_ray_index];
}

Vector2 PhysicsIntersectRaysResult2D::get_normal(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, normals.size(), Vector2());
	return normals[p_ray_index];
}

RID PhysicsIntersectRaysResult2D::get_collider_rid(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, (int)collider_rids.size(), RID());
	return collider_rids[p_ray_index];
}

ObjectID PhysicsIntersectRaysResult2D::get_collider_id(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, collider_ids.size(), ObjectID());
	return ObjectID((uint64_t)collider_ids[p_ray_index]);
}

Object *PhysicsIntersectRaysResult2D::get_collider(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, collider_ids.size(), nullptr);
	ObjectID id((uint64_t)collider_ids[p_ray_index]);
	return id.is_valid() ? ObjectDB::get_instance(id) : nullptr;
}

int PhysicsIntersectRaysResult2D::get_collider_shape(int p_ray_index) const {
	ERR_FAIL_INDEX_V(p_ray_index, collider_shapes.size(), 0);
	return collider_shapes[p_ray_index];
}

void PhysicsIntersectRaysResult2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_hits"), &PhysicsIntersectRaysResult2D::get_hits);
	ClassDB::bind_method(D_METHOD("get_positions"), &PhysicsIntersectRaysResult2D::get_positions);
	ClassDB::bind_method(D_METHOD("get_normals"), &PhysicsIntersectRaysResult2D::get_normals);
	ClassDB::bind_method(D_METHOD("get_collider_ids"), &PhysicsIntersectRaysResult2D::get_collider_ids);
	ClassDB::bind_method(D_METHOD("get_collider_shapes"), &PhysicsIntersectRaysResult2D::get_collider_shapes);
	ClassDB::bind_method(D_METHOD("get_hit_count"), &PhysicsIntersectRaysResult2D::get_hit_count);

	ClassDB::bind_method(D_METHOD("is_hit", "ray_index"), &PhysicsIntersectRaysResult2D::is_hit);
	ClassDB::bind_method(D_METHOD("get_position", "ray_index"), &PhysicsIntersectRaysResult2D::get_position);
	ClassDB::bind_method(D_METHOD("get_normal", "ray_index"), &PhysicsIntersectRaysResult2D::get_normal);
	ClassDB::bind_method(D_METHOD("get_collider_rid", "ray_index"), &PhysicsIntersectRaysResult2D::get_collider_rid);
	ClassDB::bind_method(D_METHOD("get_collider_id", "ray_index"), &PhysicsIntersectRaysResult2D::get_collider_id);
	ClassDB::bind_method(D_METHOD("get_collider", "ray_index"), &PhysicsIntersectRaysResult2D::get_collider);
	ClassDB::bind_method(D_METHOD("get_collider_shape", "ray_index"), &PhysicsIntersectRaysResult2D::get_collider_shape);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "hits"), "", "get_hits");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "positions"), "", "get_positions");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "normals"), "", "get_normals");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT64_ARRAY, "collider_ids"), "", "get_collider_ids");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "collider_shapes"), "", "get_collider_shapes");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hit_count"), "", "get_hit_count");
}
