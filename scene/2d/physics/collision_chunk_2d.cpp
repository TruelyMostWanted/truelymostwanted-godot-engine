/**************************************************************************/
/*  collision_chunk_2d.cpp                                                */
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

#include "collision_chunk_2d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/variant/typed_array.h"
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/world_2d.h"

// All chunks of a scene tree. `SceneTree` keeps them in the order of the tree.
static const char *COLLISION_CHUNKS_GROUP = "_collision_chunks_2d";

Vector2 CollisionChunk2D::_get_body_center(const StaticBody2D *p_body) {
	Rect2 rect;
	bool is_first = true;
	const auto expand = [&](const Vector2 &p_point) {
		if (is_first) {
			rect.position = p_point;
			is_first = false;
		} else {
			rect.expand_to(p_point);
		}
	};

	List<uint32_t> owners;
	const_cast<StaticBody2D *>(p_body)->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Transform2D transform = p_body->shape_owner_get_transform(owner);

		// A broken polygon has no shapes, but still a place.
		const CollisionPolygon2D *polygon = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(owner));
		if (polygon) {
			for (const Vector2 &point : polygon->get_polygon()) {
				expand(transform.xform(point));
			}
			continue;
		}

		for (int i = 0; i < p_body->shape_owner_get_shape_count(owner); i++) {
			const Rect2 shape_rect = p_body->shape_owner_get_shape(owner, i)->get_rect();
			expand(transform.xform(shape_rect.position));
			expand(transform.xform(shape_rect.get_end()));
			expand(transform.xform(Vector2(shape_rect.position.x, shape_rect.get_end().y)));
			expand(transform.xform(Vector2(shape_rect.get_end().x, shape_rect.position.y)));
		}
	}

	return p_body->get_global_transform().xform(rect.get_center());
}

bool CollisionChunk2D::_is_area_empty() const {
	return size.x <= 0 || size.y <= 0 || Math::is_zero_approx(get_global_transform().determinant());
}

bool CollisionChunk2D::_has_body(const StaticBody2D *p_body, const Vector2 &p_center) const {
	if (!enabled || !is_inside_tree() || _is_area_empty()) {
		return false;
	}
	const Node *parent = get_parent();
	if (!parent || !parent->is_ancestor_of(p_body)) {
		return false;
	}
	// In another world or canvas, the same position is another place.
	if (p_body->get_world_2d() != get_world_2d() || p_body->get_canvas_layer_instance_id() != get_canvas_layer_instance_id()) {
		return false;
	}
	return Rect2(size * -0.5, size).has_point(get_global_transform().affine_inverse().xform(p_center));
}

bool CollisionChunk2D::_is_taken_before(const StaticBody2D *p_body, const Vector2 &p_center, const Vector<Node *> &p_chunks) const {
	for (const Node *node : p_chunks) {
		if (node == this) {
			return false;
		}
		const CollisionChunk2D *chunk = Object::cast_to<CollisionChunk2D>(node);
		if (chunk && chunk->_has_body(p_body, p_center)) {
			return true;
		}
	}
	return false;
}

void CollisionChunk2D::_find_bodies(Node *p_parent, const Vector<Node *> &p_chunks) {
	for (int i = 0; i < p_parent->get_child_count(); i++) {
		Node *child = p_parent->get_child(i);
		_find_bodies(child, p_chunks);

		const StaticBody2D *body = Object::cast_to<StaticBody2D>(child);
		if (!body || Object::cast_to<AnimatableBody2D>(body)) {
			continue;
		}
		if (body->get_internal_mode() != INTERNAL_MODE_DISABLED && Object::cast_to<CollisionChunk2D>(p_parent)) {
			continue; // The collider of a group.
		}
		const Vector2 center = _get_body_center(body);
		if (!_has_body(body, center)) {
			continue;
		}
		if (_is_taken_before(body, center, p_chunks)) {
			skipped.insert(body->get_instance_id(), SKIP_REASON_OTHER_CHUNK);
			continue;
		}
		merged.insert(body->get_instance_id());
	}
}

void CollisionChunk2D::_deferred_bake() {
	if (!dirty || !is_inside_tree()) {
		return;
	}
	dirty = false;

	merged.clear();
	skipped.clear();
	if (enabled && !_is_area_empty() && get_parent()) {
		_find_bodies(get_parent(), get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP));
	}

	emit_signal(SNAME("baked"));
}

void CollisionChunk2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_to_group(COLLISION_CHUNKS_GROUP);
			bake();
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (Engine::get_singleton()->is_editor_hint()) {
				bake();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_from_group(COLLISION_CHUNKS_GROUP);
			merged.clear();
			skipped.clear();
			dirty = false;
		} break;
	}
}

void CollisionChunk2D::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	bake();
}

bool CollisionChunk2D::is_enabled() const {
	return enabled;
}

void CollisionChunk2D::set_size(const Vector2 &p_size) {
	ERR_FAIL_COND_MSG(!p_size.is_finite() || p_size.x < 0 || p_size.y < 0, "The size of a CollisionChunk2D can't be negative.");
	if (size == p_size) {
		return;
	}
	size = p_size;
	// In the game, a new size waits for `bake()`.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
}

Vector2 CollisionChunk2D::get_size() const {
	return size;
}

void CollisionChunk2D::bake() {
	if (dirty || !is_inside_tree()) {
		return;
	}
	dirty = true;
	// The deferred calls run before the next physics step.
	callable_mp(this, &CollisionChunk2D::_deferred_bake).call_deferred();
}

CollisionChunk2D::SkipReason CollisionChunk2D::get_skip_reason(const StaticBody2D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_REASON_OUTSIDE);
	if (merged.has(p_body->get_instance_id())) {
		return SKIP_REASON_NONE;
	}
	const SkipReason *reason = skipped.getptr(p_body->get_instance_id());
	return reason ? *reason : SKIP_REASON_OUTSIDE;
}

TypedArray<StaticBody2D> CollisionChunk2D::get_skipped_bodies() const {
	TypedArray<StaticBody2D> bodies;
	for (const KeyValue<ObjectID, SkipReason> &E : skipped) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body) {
			bodies.push_back(body);
		}
	}
	return bodies;
}

void CollisionChunk2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &CollisionChunk2D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &CollisionChunk2D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &CollisionChunk2D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &CollisionChunk2D::get_size);

	ClassDB::bind_method(D_METHOD("bake"), &CollisionChunk2D::bake);
	ClassDB::bind_method(D_METHOD("get_skip_reason", "body"), &CollisionChunk2D::get_skip_reason);
	ClassDB::bind_method(D_METHOD("get_skipped_bodies"), &CollisionChunk2D::get_skipped_bodies);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:px"), "set_size", "get_size");

	ADD_SIGNAL(MethodInfo("baked"));

	BIND_ENUM_CONSTANT(SKIP_REASON_NONE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OUTSIDE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OTHER_CHUNK);
	BIND_ENUM_CONSTANT(SKIP_REASON_TAGGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SHAPE);
	BIND_ENUM_CONSTANT(SKIP_REASON_ONE_WAY);
	BIND_ENUM_CONSTANT(SKIP_REASON_DISABLED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SURFACE_VELOCITY);
	BIND_ENUM_CONSTANT(SKIP_REASON_CHANGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_NO_GAIN);
	BIND_ENUM_CONSTANT(SKIP_REASON_GROUP);
}

CollisionChunk2D::CollisionChunk2D() {
	set_notify_transform(true);
}
