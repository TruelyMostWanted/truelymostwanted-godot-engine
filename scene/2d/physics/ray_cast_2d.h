/**************************************************************************/
/*  ray_cast_2d.h                                                         */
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

#include "scene/2d/node_2d.h"
#include "scene/cast_rays_internal.h"

class CollisionObject2D;

class RayCast2D : public Node2D {
	GDCLASS(RayCast2D, Node2D);

public:
	enum Match {
		MATCH_ANY,
		MATCH_ALL,
	};

private:
	static constexpr Vector2 DEFAULT_TARGET_POSITION = Vector2(0, 50);

	static inline PropertyListHelper row_documentation;

	bool enabled = true;
	Match match_mode = MATCH_ANY;
	CastRaysInternal<Vector2> cast_rays = CastRaysInternal<Vector2>(DEFAULT_TARGET_POSITION);
	HashSet<RID> exclude;
	uint32_t collision_mask = 1;
	bool exclude_parent_body = true;

	bool collide_with_areas = false;
	bool collide_with_bodies = true;

	bool hit_from_inside = false;

	void _queue_debug_redraw();
	void _cast_ray_count_changed();
	void _draw_debug_ray(const Vector2 &p_start, const Vector2 &p_target, const Color &p_color, bool p_dashed);
	void _draw_debug_shape();

protected:
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	void _notification(int p_what);
	void _update_raycast_state();
	static void _bind_methods();

public:
	void set_collide_with_areas(bool p_clip);
	bool is_collide_with_areas_enabled() const;

	void set_collide_with_bodies(bool p_clip);
	bool is_collide_with_bodies_enabled() const;

	void set_hit_from_inside(bool p_enable);
	bool is_hit_from_inside_enabled() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_target_position(const Vector2 &p_point);
	Vector2 get_target_position() const;

	void set_match_mode(Match p_mode);
	Match get_match_mode() const;

	void set_cast_ray_count(int p_count);
	int get_cast_ray_count() const;

	int add_cast_ray(const Vector2 &p_start_position, const Vector2 &p_target_position);
	void remove_cast_ray(int p_ray);
	void reset_cast_rays();

	void set_cast_ray_start_position(int p_ray, const Vector2 &p_position);
	Vector2 get_cast_ray_start_position(int p_ray) const;
	void set_cast_ray_target_position(int p_ray, const Vector2 &p_position);
	Vector2 get_cast_ray_target_position(int p_ray) const;

	void set_cast_rays_as_fan(int p_rays_per_side, real_t p_angle);
	void set_cast_rays_as_row(int p_rays_per_side, real_t p_distance);

	void set_collision_mask(uint32_t p_mask);
	uint32_t get_collision_mask() const;

	void set_collision_mask_value(int p_layer_number, bool p_value);
	bool get_collision_mask_value(int p_layer_number) const;

	void set_exclude_parent_body(bool p_exclude_parent_body);
	bool get_exclude_parent_body() const;

	void force_raycast_update();

	bool is_colliding() const;
	Object *get_collider() const;
	RID get_collider_rid() const;
	int get_collider_shape() const;
	Vector2 get_collision_point() const;
	Vector2 get_collision_normal() const;

	bool is_ray_colliding(int p_ray) const;
	Object *get_ray_collider(int p_ray) const;
	RID get_ray_collider_rid(int p_ray) const;
	int get_ray_collider_shape(int p_ray) const;
	Vector2 get_ray_collision_point(int p_ray) const;
	Vector2 get_ray_collision_normal(int p_ray) const;

	void add_exception_rid(const RID &p_rid);
	void add_exception(RequiredParam<const CollisionObject2D> p_node);
	void remove_exception_rid(const RID &p_rid);
	void remove_exception(RequiredParam<const CollisionObject2D> p_node);
	void clear_exceptions();

	RayCast2D();
};

VARIANT_ENUM_CAST(RayCast2D::Match);
