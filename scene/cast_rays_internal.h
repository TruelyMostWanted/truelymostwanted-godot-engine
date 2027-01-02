/**************************************************************************/
/*  cast_rays_internal.h                                                  */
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

#include "core/math/math_funcs.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "scene/property_list_helper.h"

// The rays, their results and the signals of RayCast2D and RayCast3D. V is Vector2 or Vector3.
// The node casts the rays: set_result() for each one, then finish_check(), then tell_changes() in the physics frame.
template <typename V>
class CastRaysInternal {
public:
	struct Hit {
		ObjectID collider;
		RID collider_rid;
		V point;
		V normal;
		int shape = 0;
		int face_index = -1; // Only used in 3D.
		bool is_hit = false;

		Object *get_collider() const { return collider.is_valid() ? ObjectDB::get_instance(collider) : nullptr; }
	};

private:
	static constexpr const char *ROW_PREFIX = "cast_ray_";
	static constexpr const char *START_FIELD = "start_position";
	static constexpr const char *TARGET_FIELD = "target_position";

	struct Ray {
		V start;
		V target;
		Hit hit;
		uint64_t told_collider = 0; // What the signals told last, see _get_collider_key().
	};

	Ray first_ray; // Not in the list, so a node with one ray allocates nothing.
	LocalVector<Ray> other_rays;
	V new_target; // The end of a new ray.

	// New rays are added at the end, so the first ones have a result and the last ones wait for the next check.
	uint32_t checked_count = 0;

	// What the whole node answers. It outlives the results of the rays when the node is switched off.
	Hit answer;
	bool colliding = false;

	bool told_any_hit = false;
	bool told_all_hit = false;

	Ray &_get_ray(uint32_t p_ray) { return p_ray == 0 ? first_ray : other_rays[p_ray - 1]; }
	const Ray &_get_ray(uint32_t p_ray) const { return p_ray == 0 ? first_ray : other_rays[p_ray - 1]; }

	// Tells two colliders apart, 0 is a free ray. Only a body without an object is known by its RID.
	uint64_t _get_collider_key(uint32_t p_ray) const {
		if (p_ray >= checked_count) {
			return 0;
		}
		const Hit &hit = _get_ray(p_ray).hit;
		if (!hit.is_hit) {
			return 0;
		}
		return hit.collider.is_valid() ? uint64_t(hit.collider) : MAX(hit.collider_rid.get_id(), uint64_t(1));
	}

	// The same, but an answer to a signal may have freed the collider since the check.
	uint64_t _get_living_collider_key(uint32_t p_ray) const {
		const uint64_t key = _get_collider_key(p_ray);
		if (key != 0) {
			const Hit &hit = _get_ray(p_ray).hit;
			if (hit.collider.is_valid() && !hit.get_collider()) {
				return 0;
			}
		}
		return key;
	}

	bool _is_any_hit() const {
		for (uint32_t i = 0; i < checked_count; i++) {
			if (_get_living_collider_key(i) != 0) {
				return true;
			}
		}
		return false;
	}

	bool _is_all_hit() const {
		for (uint32_t i = 0; i < checked_count; i++) {
			if (_get_living_collider_key(i) == 0) {
				return false;
			}
		}
		return checked_count > 0;
	}

	// The short way out of nearly every frame.
	bool _has_changes() const {
		bool any_hit = false;
		bool all_hit = checked_count > 0;
		for (uint32_t i = 0; i < uint32_t(get_count()); i++) {
			const uint64_t key = _get_collider_key(i);
			if (key != _get_ray(i).told_collider) {
				return true;
			}
			if (i < checked_count) {
				any_hit = any_hit || key != 0;
				all_hit = all_hit && key != 0;
			}
		}
		return any_hit != told_any_hit || all_hit != told_all_hit;
	}

public:
	int get_count() const { return other_rays.size() + 1; }

	String get_unknown_ray_message(int p_ray) const {
		return vformat("There is no ray %d. The node has %d, counted from 0.", p_ray, get_count());
	}

	void set_count(int p_count) {
		const uint32_t old_size = other_rays.size();
		other_rays.resize(p_count - 1);
		for (uint32_t i = old_size; i < other_rays.size(); i++) {
			other_rays[i].target = new_target;
		}
		checked_count = MIN(checked_count, uint32_t(p_count));
	}

	void add(const V &p_start, const V &p_target) {
		Ray ray;
		ray.start = p_start;
		ray.target = p_target;
		other_rays.push_back(ray);
	}

	// The rays behind it move up with their results and with what was told about them. Needs a second ray.
	void remove(int p_ray) {
		if (p_ray == 0) {
			first_ray = other_rays[0];
			other_rays.remove_at(0);
		} else {
			other_rays.remove_at(p_ray - 1);
		}
		if (uint32_t(p_ray) < checked_count) {
			checked_count--;
		}
	}

	void keep_first() {
		other_rays.reset();
		checked_count = MIN(checked_count, 1u);
	}

	void set_start(int p_ray, const V &p_start) { _get_ray(p_ray).start = p_start; }
	const V &get_start(int p_ray) const { return _get_ray(p_ray).start; }

	void set_target(int p_ray, const V &p_target) { _get_ray(p_ray).target = p_target; }
	const V &get_target(int p_ray) const { return _get_ray(p_ray).target; }

	// Prints an error if no rays can be laid around ray 0.
	bool can_fill(int p_rays_per_side) const {
		ERR_FAIL_COND_V_MSG(p_rays_per_side < 1, false, "There must be at least 1 ray per side. Nothing was changed.");
		ERR_FAIL_COND_V_MSG((first_ray.target - first_ray.start).is_zero_approx(), false, "Ray 0 has no length, so it has no direction. Nothing was changed.");
		return true;
	}

	// The angle from ray to ray, or 0 and an error. In a full circle the last ray does not lie on the first one.
	static real_t get_fan_step(int p_rays_per_side, real_t p_angle) {
		ERR_FAIL_COND_V_MSG(!(p_angle > 0) || p_angle > Math::TAU + CMP_EPSILON, 0, "The angle of a fan must be greater than 0 and not greater than TAU (360 degrees). Nothing was changed.");
		const bool is_full_circle = p_angle > Math::TAU - CMP_EPSILON;
		return p_angle / (2.0 * p_rays_per_side + (is_full_circle ? 1.0 : 0.0));
	}

	void set_result(int p_ray, const Hit &p_hit) { _get_ray(p_ray).hit = p_hit; }

	// Takes the answer of the node from the results: the first ray that hits, in the order of the list.
	void finish_check(bool p_match_all) {
		checked_count = get_count();

		const Hit *first_hit = nullptr;
		bool all_hit = true;
		for (uint32_t i = 0; i < checked_count; i++) {
			const Hit &hit = _get_ray(i).hit;
			if (!hit.is_hit) {
				all_hit = false;
			} else if (!first_hit) {
				first_hit = &hit;
			}
		}

		colliding = first_hit && (all_hit || !p_match_all);
		if (colliding) {
			answer = *first_hit;
			return;
		}

		// The point and the normal stay, with one ray the face too: scripts from before rely on it.
		answer.collider = ObjectID();
		answer.collider_rid = RID();
		answer.shape = 0;
		if (checked_count > 1) {
			answer.face_index = -1;
		}
	}

	// Every ray is free until the next check. The answer of the node stays.
	void forget_results() { checked_count = 0; }

	void switch_off() {
		colliding = false;
		forget_results();
	}

	bool is_colliding() const { return colliding; }
	const Hit &get_answer() const { return answer; }

	// An empty result if the ray hits nothing or was not checked.
	Hit get_hit(int p_ray) const {
		if (uint32_t(p_ray) >= checked_count) {
			return Hit();
		}
		return _get_ray(p_ray).hit;
	}

	// Sends the signals for what is different from what was told last. An answer to a signal may switch the node off,
	// change the list or free a collider, which may also call this again. So each step looks at the state of now.
	void tell_changes(Object *p_node) {
		if (!_has_changes()) {
			return;
		}

		if (!told_any_hit && _is_any_hit()) {
			told_any_hit = true;
			p_node->emit_signal(SNAME("any_hit_started"));
		}
		if (!told_all_hit && _is_all_hit()) {
			told_all_hit = true;
			p_node->emit_signal(SNAME("all_hit_started"));
		}
		for (int i = 0; i < get_count(); i++) {
			const uint64_t key = _get_living_collider_key(i);
			if (key != _get_ray(i).told_collider) {
				_get_ray(i).told_collider = key;
				p_node->emit_signal(SNAME("ray_collider_changed"), i);
			}
		}
		if (told_all_hit && !_is_all_hit()) {
			told_all_hit = false;
			p_node->emit_signal(SNAME("all_hit_ended"));
		}
		if (told_any_hit && !_is_any_hit()) {
			told_any_hit = false;
			p_node->emit_signal(SNAME("any_hit_ended"));
		}
	}

	// Finds the ray and the field of a name like "cast_ray_2/target_position".
	bool find_row(const StringName &p_name, int &r_ray, bool &r_is_start) const {
		const String name = p_name;
		if (!name.begins_with(ROW_PREFIX)) {
			return false;
		}
		const String row = name.trim_prefix(ROW_PREFIX);
		const int slash = row.find_char('/');
		if (slash < 0 || !row.left(slash).is_valid_int()) {
			return false;
		}
		const int ray = row.left(slash).to_int();
		const String field = row.substr(slash + 1);
		if (ray < 0 || ray >= get_count() || (field != START_FIELD && field != TARGET_FIELD)) {
			return false;
		}
		r_ray = ray;
		r_is_start = field == START_FIELD;
		return true;
	}

	bool get_row(const StringName &p_name, Variant &r_ret) const {
		int ray = 0;
		bool is_start = false;
		if (!find_row(p_name, ray, is_start)) {
			return false;
		}
		r_ret = is_start ? get_start(ray) : get_target(ray);
		return true;
	}

	// The end of row 0 is saved as target_position only, so files with one ray stay as they are.
	void get_row_list(List<PropertyInfo> *p_list, const String &p_hint_string) const {
		const Variant::Type type = Variant(V()).get_type();
		for (int i = 0; i < get_count(); i++) {
			const String row = ROW_PREFIX + itos(i) + "/";
			p_list->push_back(PropertyInfo(type, row + START_FIELD, PROPERTY_HINT_NONE, p_hint_string));
			p_list->push_back(PropertyInfo(type, row + TARGET_FIELD, PROPERTY_HINT_NONE, p_hint_string, i == 0 ? PROPERTY_USAGE_EDITOR : PROPERTY_USAGE_DEFAULT));
		}
	}

	// Row 0 exists in every node, so the engine knows its default already.
	bool get_row_revert(const StringName &p_name, Variant &r_ret) const {
		int ray = 0;
		bool is_start = false;
		if (!find_row(p_name, ray, is_start) || ray == 0) {
			return false;
		}
		r_ret = is_start ? V() : new_target;
		return true;
	}

	static void register_row_documentation(const StringName &p_class, PropertyListHelper *p_helper, const V &p_new_target) {
		const Variant::Type type = Variant(V()).get_type();
		p_helper->set_prefix(ROW_PREFIX);
		p_helper->register_property(PropertyInfo(type, START_FIELD), V());
		p_helper->register_property(PropertyInfo(type, TARGET_FIELD), p_new_target);
		PropertyListHelper::register_base_helper(p_class, p_helper);
	}

	explicit CastRaysInternal(const V &p_new_target) :
			new_target(p_new_target) {
		first_ray.target = p_new_target;
	}
};
