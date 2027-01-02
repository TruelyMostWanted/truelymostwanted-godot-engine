/**************************************************************************/
/*  ray_cast_2d.cpp                                                       */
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

#include "ray_cast_2d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/physics/collision_object_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/world_2d.h"
#include "servers/physics_2d/direct_states/physics_direct_space_state_2d.h"
#include "servers/physics_2d/physics_server_2d.h"

void RayCast2D::_queue_debug_redraw() {
	if (is_inside_tree() && (Engine::get_singleton()->is_editor_hint() || PhysicsServer2D::get_singleton()->debug_is_enabled())) {
		queue_redraw();
	}
}

void RayCast2D::_cast_ray_count_changed() {
	_queue_debug_redraw();
	notify_property_list_changed();
}

void RayCast2D::set_target_position(const Vector2 &p_point) {
	cast_rays.set_target(0, p_point);
	_queue_debug_redraw();
}

Vector2 RayCast2D::get_target_position() const {
	return cast_rays.get_target(0);
}

void RayCast2D::set_match_mode(Match p_mode) {
	ERR_FAIL_COND_MSG(p_mode != MATCH_ANY && p_mode != MATCH_ALL, vformat("%d is not a match mode. Nothing was changed.", int(p_mode)));
	match_mode = p_mode;
}

RayCast2D::Match RayCast2D::get_match_mode() const {
	return match_mode;
}

void RayCast2D::set_cast_ray_count(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1, "A ray cast node has at least 1 ray. Nothing was changed.");
	if (p_count == cast_rays.get_count()) {
		return;
	}
	cast_rays.set_count(p_count);
	_cast_ray_count_changed();
}

int RayCast2D::get_cast_ray_count() const {
	return cast_rays.get_count();
}

int RayCast2D::add_cast_ray(const Vector2 &p_start_position, const Vector2 &p_target_position) {
	cast_rays.add(p_start_position, p_target_position);
	const int ray = cast_rays.get_count() - 1;
	_cast_ray_count_changed();
	return ray;
}

void RayCast2D::remove_cast_ray(int p_ray) {
	ERR_FAIL_INDEX_MSG(p_ray, cast_rays.get_count(), cast_rays.get_unknown_ray_message(p_ray));
	ERR_FAIL_COND_MSG(cast_rays.get_count() == 1, "The last ray cannot be removed. Set enabled to false to switch the node off.");
	cast_rays.remove(p_ray);
	_cast_ray_count_changed();
}

void RayCast2D::reset_cast_rays() {
	if (cast_rays.get_count() == 1) {
		return;
	}
	cast_rays.keep_first();
	_cast_ray_count_changed();
}

void RayCast2D::set_cast_ray_start_position(int p_ray, const Vector2 &p_position) {
	ERR_FAIL_INDEX_MSG(p_ray, cast_rays.get_count(), cast_rays.get_unknown_ray_message(p_ray));
	cast_rays.set_start(p_ray, p_position);
	_queue_debug_redraw();
}

Vector2 RayCast2D::get_cast_ray_start_position(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), Vector2(), cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_start(p_ray);
}

void RayCast2D::set_cast_ray_target_position(int p_ray, const Vector2 &p_position) {
	ERR_FAIL_INDEX_MSG(p_ray, cast_rays.get_count(), cast_rays.get_unknown_ray_message(p_ray));
	cast_rays.set_target(p_ray, p_position);
	_queue_debug_redraw();
}

Vector2 RayCast2D::get_cast_ray_target_position(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), Vector2(), cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_target(p_ray);
}

void RayCast2D::set_cast_rays_as_fan(int p_rays_per_side, real_t p_angle) {
	if (!cast_rays.can_fill(p_rays_per_side)) {
		return;
	}
	const real_t step = cast_rays.get_fan_step(p_rays_per_side, p_angle);
	if (step == 0) {
		return;
	}

	const Vector2 start = cast_rays.get_start(0);
	const Vector2 ray = cast_rays.get_target(0) - start;
	cast_rays.keep_first();
	for (int i = -p_rays_per_side; i <= p_rays_per_side; i++) { // Y points down, so a negative angle turns to the left.
		if (i != 0) {
			cast_rays.add(start, start + ray.rotated(i * step));
		}
	}
	_cast_ray_count_changed();
}

void RayCast2D::set_cast_rays_as_row(int p_rays_per_side, real_t p_distance) {
	if (!cast_rays.can_fill(p_rays_per_side)) {
		return;
	}
	ERR_FAIL_COND_MSG(!(p_distance > 0) || !Math::is_finite(p_distance), "The distance of a row must be greater than 0. Nothing was changed.");

	const Vector2 start = cast_rays.get_start(0);
	const Vector2 target = cast_rays.get_target(0);
	Vector2 axis = (target - start).normalized().orthogonal();
	if (Math::is_zero_approx(axis.x) ? axis.y < 0 : axis.x < 0) {
		axis = -axis; // From left to right, or from top to bottom.
	}
	cast_rays.keep_first();
	for (int i = -p_rays_per_side; i <= p_rays_per_side; i++) {
		if (i != 0) {
			const Vector2 offset = axis * (i * p_distance);
			cast_rays.add(start + offset, target + offset);
		}
	}
	_cast_ray_count_changed();
}

bool RayCast2D::_set(const StringName &p_name, const Variant &p_value) {
	int ray = 0;
	bool is_start = false;
	if (!cast_rays.find_row(p_name, ray, is_start)) {
		return false;
	}
	if (is_start) {
		set_cast_ray_start_position(ray, p_value);
	} else {
		set_cast_ray_target_position(ray, p_value);
	}
	return true;
}

bool RayCast2D::_get(const StringName &p_name, Variant &r_ret) const {
	return cast_rays.get_row(p_name, r_ret);
}

void RayCast2D::_get_property_list(List<PropertyInfo> *p_list) const {
	cast_rays.get_row_list(p_list, "suffix:px");
}

bool RayCast2D::_property_can_revert(const StringName &p_name) const {
	Variant value;
	return cast_rays.get_row_revert(p_name, value);
}

bool RayCast2D::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	return cast_rays.get_row_revert(p_name, r_property);
}

void RayCast2D::set_collision_mask(uint32_t p_mask) {
	collision_mask = p_mask;
}

uint32_t RayCast2D::get_collision_mask() const {
	return collision_mask;
}

void RayCast2D::set_collision_mask_value(int p_layer_number, bool p_value) {
	ERR_FAIL_COND_MSG(p_layer_number < 1, "Collision layer number must be between 1 and 32 inclusive.");
	ERR_FAIL_COND_MSG(p_layer_number > 32, "Collision layer number must be between 1 and 32 inclusive.");
	uint32_t mask = get_collision_mask();
	if (p_value) {
		mask |= 1 << (p_layer_number - 1);
	} else {
		mask &= ~(1 << (p_layer_number - 1));
	}
	set_collision_mask(mask);
}

bool RayCast2D::get_collision_mask_value(int p_layer_number) const {
	ERR_FAIL_COND_V_MSG(p_layer_number < 1, false, "Collision layer number must be between 1 and 32 inclusive.");
	ERR_FAIL_COND_V_MSG(p_layer_number > 32, false, "Collision layer number must be between 1 and 32 inclusive.");
	return get_collision_mask() & (1 << (p_layer_number - 1));
}

bool RayCast2D::is_colliding() const {
	return cast_rays.is_colliding();
}

Object *RayCast2D::get_collider() const {
	return cast_rays.get_answer().get_collider();
}

RID RayCast2D::get_collider_rid() const {
	return cast_rays.get_answer().collider_rid;
}

int RayCast2D::get_collider_shape() const {
	return cast_rays.get_answer().shape;
}

Vector2 RayCast2D::get_collision_point() const {
	return cast_rays.get_answer().point;
}

Vector2 RayCast2D::get_collision_normal() const {
	return cast_rays.get_answer().normal;
}

bool RayCast2D::is_ray_colliding(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), false, cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).is_hit;
}

Object *RayCast2D::get_ray_collider(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), nullptr, cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).get_collider();
}

RID RayCast2D::get_ray_collider_rid(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), RID(), cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).collider_rid;
}

int RayCast2D::get_ray_collider_shape(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), 0, cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).shape;
}

Vector2 RayCast2D::get_ray_collision_point(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), Vector2(), cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).point;
}

Vector2 RayCast2D::get_ray_collision_normal(int p_ray) const {
	ERR_FAIL_INDEX_V_MSG(p_ray, cast_rays.get_count(), Vector2(), cast_rays.get_unknown_ray_message(p_ray));
	return cast_rays.get_hit(p_ray).normal;
}

void RayCast2D::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	queue_redraw();
	if (is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
		set_physics_process_internal(p_enabled);
	}
	if (!p_enabled) {
		cast_rays.switch_off();
		cast_rays.tell_changes(this);
	}
}

bool RayCast2D::is_enabled() const {
	return enabled;
}

void RayCast2D::set_exclude_parent_body(bool p_exclude_parent_body) {
	if (exclude_parent_body == p_exclude_parent_body) {
		return;
	}

	exclude_parent_body = p_exclude_parent_body;

	if (!is_inside_tree()) {
		return;
	}

	if (Object::cast_to<CollisionObject2D>(get_parent())) {
		if (exclude_parent_body) {
			exclude.insert(Object::cast_to<CollisionObject2D>(get_parent())->get_rid());
		} else {
			exclude.erase(Object::cast_to<CollisionObject2D>(get_parent())->get_rid());
		}
	}
}

bool RayCast2D::get_exclude_parent_body() const {
	return exclude_parent_body;
}

void RayCast2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (enabled && !Engine::get_singleton()->is_editor_hint()) {
				set_physics_process_internal(true);
			} else {
				set_physics_process_internal(false);
			}

			if (Object::cast_to<CollisionObject2D>(get_parent())) {
				if (exclude_parent_body) {
					exclude.insert(Object::cast_to<CollisionObject2D>(get_parent())->get_rid());
				} else {
					exclude.erase(Object::cast_to<CollisionObject2D>(get_parent())->get_rid());
				}
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (enabled) {
				set_physics_process_internal(false);
			}
			cast_rays.forget_results();
			cast_rays.tell_changes(this);
			cast_rays.forget_results(); // An answer may have called force_raycast_update().
		} break;

		case NOTIFICATION_DRAW: {
			ERR_FAIL_COND(!is_inside_tree());
			if (!Engine::get_singleton()->is_editor_hint() && !PhysicsServer2D::get_singleton()->debug_is_enabled()) {
				break;
			}
			_draw_debug_shape();
		} break;

		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!enabled) {
				break;
			}
			_update_raycast_state();
			cast_rays.tell_changes(this);
		} break;
	}
}

void RayCast2D::_update_raycast_state() {
	Ref<World2D> w2d = get_world_2d();
	ERR_FAIL_COND(w2d.is_null());

	PhysicsDirectSpaceState2D *dss = PhysicsServer2D::get_singleton()->space_get_direct_state(w2d->get_space());
	ERR_FAIL_NULL(dss);

	Transform2D gt = get_global_transform();

	PS2DT::RayParameters ray_params;
	ray_params.exclude = exclude;
	ray_params.collision_mask = collision_mask;
	ray_params.collide_with_bodies = collide_with_bodies;
	ray_params.collide_with_areas = collide_with_areas;
	ray_params.hit_from_inside = hit_from_inside;

	const bool prev_collision_state = cast_rays.is_colliding();
	const int ray_count = cast_rays.get_count();
	for (int i = 0; i < ray_count; i++) {
		const Vector2 from = cast_rays.get_start(i);
		Vector2 to = cast_rays.get_target(i);
		if (to == from) {
			to += Vector2(0, 0.01);
		}
		ray_params.from = gt.xform(from);
		ray_params.to = gt.xform(to);

		CastRaysInternal<Vector2>::Hit hit;
		PS2DT::RayResult rr;
		if (dss->intersect_ray(ray_params, rr)) {
			hit.is_hit = true;
			hit.collider = rr.collider_id;
			hit.collider_rid = rr.rid;
			hit.point = rr.position;
			hit.normal = rr.normal;
			hit.shape = rr.shape;
		}
		cast_rays.set_result(i, hit);
	}
	cast_rays.finish_check(match_mode == MATCH_ALL);

	// With several rays a ring moves with each hit.
	if (prev_collision_state != cast_rays.is_colliding() || (ray_count > 1 && PhysicsServer2D::get_singleton()->debug_is_enabled())) {
		queue_redraw();
	}
}

void RayCast2D::_draw_debug_ray(const Vector2 &p_start, const Vector2 &p_target, const Color &p_color, bool p_dashed) {
	// Draw an arrow indicating where the ray is pointing to.
	const real_t max_arrow_size = 6;
	const real_t line_width = 1.4;
	const real_t max_dash_size = 3;
	const Vector2 ray = p_target - p_start;
	bool no_line = ray.length() < line_width;
	real_t arrow_size = CLAMP(ray.length() * 2 / 3, line_width, max_arrow_size);

	if (no_line) {
		arrow_size = ray.length();
	} else {
		const Vector2 line_end = p_target - ray.normalized() * arrow_size;
		if (p_dashed) {
			draw_dashed_line(p_start, line_end, p_color, line_width, MIN(p_start.distance_to(line_end) / 3, max_dash_size)); // A short line has gaps too.
		} else {
			draw_line(p_start, line_end, p_color, line_width);
		}
	}

	Transform2D xf(ray.angle(), p_start);
	xf.translate_local(Vector2(no_line ? 0 : ray.length() - arrow_size, 0));

	Vector<Vector2> pts = {
		xf.xform(Vector2(arrow_size, 0)),
		xf.xform(Vector2(0, 0.5 * arrow_size)),
		xf.xform(Vector2(0, -0.5 * arrow_size))
	};

	Vector<Color> cols = { p_color, p_color, p_color };

	draw_primitive(pts, cols, Vector<Vector2>());
}

void RayCast2D::_draw_debug_shape() {
	const Color hit_color = Color(1.0, 0.01, 0);
	const real_t ring_radius = 2;
	const real_t ring_hole_radius = 1.2;

	const Transform2D gt = get_global_transform();
	const bool has_several_rays = cast_rays.get_count() > 1;
	for (int i = 0; i < cast_rays.get_count(); i++) {
		const CastRaysInternal<Vector2>::Hit hit = cast_rays.get_hit(i);
		const bool is_hit = has_several_rays ? hit.is_hit && enabled : cast_rays.is_colliding();
		Color draw_col = is_hit ? hit_color : get_tree()->get_debug_collisions_color();
		if (!enabled) {
			const float g = draw_col.get_v();
			draw_col.r = g;
			draw_col.g = g;
			draw_col.b = g;
		}
		_draw_debug_ray(cast_rays.get_start(i), cast_rays.get_target(i), draw_col, has_several_rays && !enabled);

		// A scale of 0 has no way back from the global point.
		if (has_several_rays && is_hit && gt.determinant() != 0) {
			const Vector2 point = gt.affine_inverse().xform(hit.point);
			draw_circle(point, ring_radius, hit_color);
			draw_circle(point, ring_hole_radius, Color(0, 0, 0));
		}
	}
}

void RayCast2D::force_raycast_update() {
	_update_raycast_state();
}

void RayCast2D::add_exception_rid(const RID &p_rid) {
	exclude.insert(p_rid);
}

void RayCast2D::add_exception(RequiredParam<const CollisionObject2D> p_node) {
	EXTRACT_PARAM_OR_FAIL_MSG(node, p_node, "The passed Node must be an instance of CollisionObject2D.");
	add_exception_rid(node->get_rid());
}

void RayCast2D::remove_exception_rid(const RID &p_rid) {
	exclude.erase(p_rid);
}

void RayCast2D::remove_exception(RequiredParam<const CollisionObject2D> p_node) {
	EXTRACT_PARAM_OR_FAIL_MSG(node, p_node, "The passed Node must be an instance of CollisionObject2D.");
	remove_exception_rid(node->get_rid());
}

void RayCast2D::clear_exceptions() {
	exclude.clear();

	if (exclude_parent_body && is_inside_tree()) {
		CollisionObject2D *parent = Object::cast_to<CollisionObject2D>(get_parent());
		if (parent) {
			exclude.insert(parent->get_rid());
		}
	}
}

void RayCast2D::set_collide_with_areas(bool p_enabled) {
	collide_with_areas = p_enabled;
}

bool RayCast2D::is_collide_with_areas_enabled() const {
	return collide_with_areas;
}

void RayCast2D::set_collide_with_bodies(bool p_enabled) {
	collide_with_bodies = p_enabled;
}

bool RayCast2D::is_collide_with_bodies_enabled() const {
	return collide_with_bodies;
}

void RayCast2D::set_hit_from_inside(bool p_enabled) {
	hit_from_inside = p_enabled;
}

bool RayCast2D::is_hit_from_inside_enabled() const {
	return hit_from_inside;
}

void RayCast2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &RayCast2D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &RayCast2D::is_enabled);

	ClassDB::bind_method(D_METHOD("set_target_position", "local_point"), &RayCast2D::set_target_position);
	ClassDB::bind_method(D_METHOD("get_target_position"), &RayCast2D::get_target_position);

	ClassDB::bind_method(D_METHOD("set_match_mode", "mode"), &RayCast2D::set_match_mode);
	ClassDB::bind_method(D_METHOD("get_match_mode"), &RayCast2D::get_match_mode);

	ClassDB::bind_method(D_METHOD("set_cast_ray_count", "count"), &RayCast2D::set_cast_ray_count);
	ClassDB::bind_method(D_METHOD("get_cast_ray_count"), &RayCast2D::get_cast_ray_count);

	ClassDB::bind_method(D_METHOD("add_cast_ray", "start_position", "target_position"), &RayCast2D::add_cast_ray);
	ClassDB::bind_method(D_METHOD("remove_cast_ray", "ray"), &RayCast2D::remove_cast_ray);
	ClassDB::bind_method(D_METHOD("reset_cast_rays"), &RayCast2D::reset_cast_rays);

	ClassDB::bind_method(D_METHOD("set_cast_ray_start_position", "ray", "position"), &RayCast2D::set_cast_ray_start_position);
	ClassDB::bind_method(D_METHOD("get_cast_ray_start_position", "ray"), &RayCast2D::get_cast_ray_start_position);
	ClassDB::bind_method(D_METHOD("set_cast_ray_target_position", "ray", "position"), &RayCast2D::set_cast_ray_target_position);
	ClassDB::bind_method(D_METHOD("get_cast_ray_target_position", "ray"), &RayCast2D::get_cast_ray_target_position);

	ClassDB::bind_method(D_METHOD("set_cast_rays_as_fan", "rays_per_side", "angle"), &RayCast2D::set_cast_rays_as_fan);
	ClassDB::bind_method(D_METHOD("set_cast_rays_as_row", "rays_per_side", "distance"), &RayCast2D::set_cast_rays_as_row);

	ClassDB::bind_method(D_METHOD("is_colliding"), &RayCast2D::is_colliding);
	ClassDB::bind_method(D_METHOD("force_raycast_update"), &RayCast2D::force_raycast_update);

	ClassDB::bind_method(D_METHOD("get_collider"), &RayCast2D::get_collider);
	ClassDB::bind_method(D_METHOD("get_collider_rid"), &RayCast2D::get_collider_rid);
	ClassDB::bind_method(D_METHOD("get_collider_shape"), &RayCast2D::get_collider_shape);
	ClassDB::bind_method(D_METHOD("get_collision_point"), &RayCast2D::get_collision_point);
	ClassDB::bind_method(D_METHOD("get_collision_normal"), &RayCast2D::get_collision_normal);

	ClassDB::bind_method(D_METHOD("is_ray_colliding", "ray"), &RayCast2D::is_ray_colliding);
	ClassDB::bind_method(D_METHOD("get_ray_collider", "ray"), &RayCast2D::get_ray_collider);
	ClassDB::bind_method(D_METHOD("get_ray_collider_rid", "ray"), &RayCast2D::get_ray_collider_rid);
	ClassDB::bind_method(D_METHOD("get_ray_collider_shape", "ray"), &RayCast2D::get_ray_collider_shape);
	ClassDB::bind_method(D_METHOD("get_ray_collision_point", "ray"), &RayCast2D::get_ray_collision_point);
	ClassDB::bind_method(D_METHOD("get_ray_collision_normal", "ray"), &RayCast2D::get_ray_collision_normal);

	ClassDB::bind_method(D_METHOD("add_exception_rid", "rid"), &RayCast2D::add_exception_rid);
	ClassDB::bind_method(D_METHOD("add_exception", "node"), &RayCast2D::add_exception);

	ClassDB::bind_method(D_METHOD("remove_exception_rid", "rid"), &RayCast2D::remove_exception_rid);
	ClassDB::bind_method(D_METHOD("remove_exception", "node"), &RayCast2D::remove_exception);

	ClassDB::bind_method(D_METHOD("clear_exceptions"), &RayCast2D::clear_exceptions);

	ClassDB::bind_method(D_METHOD("set_collision_mask", "mask"), &RayCast2D::set_collision_mask);
	ClassDB::bind_method(D_METHOD("get_collision_mask"), &RayCast2D::get_collision_mask);

	ClassDB::bind_method(D_METHOD("set_collision_mask_value", "layer_number", "value"), &RayCast2D::set_collision_mask_value);
	ClassDB::bind_method(D_METHOD("get_collision_mask_value", "layer_number"), &RayCast2D::get_collision_mask_value);

	ClassDB::bind_method(D_METHOD("set_exclude_parent_body", "mask"), &RayCast2D::set_exclude_parent_body);
	ClassDB::bind_method(D_METHOD("get_exclude_parent_body"), &RayCast2D::get_exclude_parent_body);

	ClassDB::bind_method(D_METHOD("set_collide_with_areas", "enable"), &RayCast2D::set_collide_with_areas);
	ClassDB::bind_method(D_METHOD("is_collide_with_areas_enabled"), &RayCast2D::is_collide_with_areas_enabled);

	ClassDB::bind_method(D_METHOD("set_collide_with_bodies", "enable"), &RayCast2D::set_collide_with_bodies);
	ClassDB::bind_method(D_METHOD("is_collide_with_bodies_enabled"), &RayCast2D::is_collide_with_bodies_enabled);

	ClassDB::bind_method(D_METHOD("set_hit_from_inside", "enable"), &RayCast2D::set_hit_from_inside);
	ClassDB::bind_method(D_METHOD("is_hit_from_inside_enabled"), &RayCast2D::is_hit_from_inside_enabled);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "exclude_parent"), "set_exclude_parent_body", "get_exclude_parent_body");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "target_position", PROPERTY_HINT_NONE, "suffix:px"), "set_target_position", "get_target_position");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "match_mode", PROPERTY_HINT_ENUM, "Any,All"), "set_match_mode", "get_match_mode");
	ADD_ARRAY_COUNT("Cast Rays", "cast_ray_count", "set_cast_ray_count", "get_cast_ray_count", "cast_ray_,numbered"); // The rows come from _get_property_list().
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_mask", PROPERTY_HINT_LAYERS_2D_PHYSICS), "set_collision_mask", "get_collision_mask");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hit_from_inside"), "set_hit_from_inside", "is_hit_from_inside_enabled");

	ADD_GROUP("Collide With", "collide_with");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collide_with_areas"), "set_collide_with_areas", "is_collide_with_areas_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collide_with_bodies"), "set_collide_with_bodies", "is_collide_with_bodies_enabled");

	ADD_SIGNAL(MethodInfo("any_hit_started"));
	ADD_SIGNAL(MethodInfo("any_hit_ended"));
	ADD_SIGNAL(MethodInfo("all_hit_started"));
	ADD_SIGNAL(MethodInfo("all_hit_ended"));
	ADD_SIGNAL(MethodInfo("ray_collider_changed", PropertyInfo(Variant::INT, "ray")));

	BIND_ENUM_CONSTANT(MATCH_ANY);
	BIND_ENUM_CONSTANT(MATCH_ALL);

	CastRaysInternal<Vector2>::register_row_documentation(get_class_static(), &row_documentation, DEFAULT_TARGET_POSITION);
}

RayCast2D::RayCast2D() {
	set_hide_clip_children(true);

#ifdef DEBUG_ENABLED
	PhysicsServer2D::get_singleton()->connect("_debug_changed", callable_mp((CanvasItem *)this, &CanvasItem::queue_redraw));
#endif
}
