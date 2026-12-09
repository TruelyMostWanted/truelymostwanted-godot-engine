/**************************************************************************/
/*  physics_intersect_rays_result_3d.h                                    */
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

#pragma once

#include "core/object/ref_counted.h"
#include "servers/physics_3d/physics_server_3d_types.h"

// Result of PhysicsDirectSpaceState3D::intersect_rays_into(): one packed array per field, entry i belongs to ray i.
class PhysicsIntersectRaysResult3D : public RefCounted {
	GDCLASS(PhysicsIntersectRaysResult3D, RefCounted);

	friend class PhysicsDirectSpaceState3D;

	PackedByteArray hits;
	PackedVector3Array positions;
	PackedVector3Array normals;
	PackedInt64Array collider_ids;
	PackedInt32Array collider_shapes;
	PackedInt32Array collider_face_indices;
	LocalVector<RID> collider_rids;
	int hit_count = 0;

	void _resize(int p_count);
	void _clear();

protected:
	static void _bind_methods();

public:
	PackedByteArray get_hits() const { return hits; }
	PackedVector3Array get_positions() const { return positions; }
	PackedVector3Array get_normals() const { return normals; }
	PackedInt64Array get_collider_ids() const { return collider_ids; }
	PackedInt32Array get_collider_shapes() const { return collider_shapes; }
	PackedInt32Array get_collider_face_indices() const { return collider_face_indices; }
	int get_hit_count() const { return hit_count; }

	bool is_hit(int p_ray_index) const;
	Vector3 get_position(int p_ray_index) const;
	Vector3 get_normal(int p_ray_index) const;
	RID get_collider_rid(int p_ray_index) const;
	ObjectID get_collider_id(int p_ray_index) const;
	Object *get_collider(int p_ray_index) const;
	int get_collider_shape(int p_ray_index) const;
	int get_collider_face_index(int p_ray_index) const;
};
