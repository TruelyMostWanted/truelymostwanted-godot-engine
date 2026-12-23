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
#include "scene/main/window.h"
#include "scene/resources/2d/concave_polygon_shape_2d.h"
#include "scene/resources/2d/convex_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/2d/segment_shape_2d.h"
#include "scene/resources/2d/separation_ray_shape_2d.h"
#include "scene/resources/2d/world_boundary_shape_2d.h"
#include "scene/resources/world_2d.h"
#include "servers/physics_2d/physics_server_2d.h"

// All chunks of a scene tree. `SceneTree` keeps them in the order of the tree.
static const char *COLLISION_CHUNKS_GROUP = "_collision_chunks_2d";

static real_t _get_area(const Vector<Vector2> &p_polygon) {
	real_t area = 0;
	for (int i = 0; i < p_polygon.size(); i++) {
		// Relative to the first point, so that a place far away does not cost precision.
		area += (p_polygon[i] - p_polygon[0]).cross(p_polygon[(i + 1) % p_polygon.size()] - p_polygon[0]);
	}
	return Math::abs(area * real_t(0.5));
}

static bool _is_crossing_itself(const Vector<Vector2> &p_polygon) {
	const int size = p_polygon.size();
	const Vector2 *points = p_polygon.ptr();
	for (int i = 0; i < size; i++) {
		const Vector2 &a = points[i];
		const Vector2 &b = points[(i + 1) % size];
		for (int j = i + 2; j < size; j++) {
			if (i == 0 && j == size - 1) {
				continue; // The last edge is a neighbor of the first one.
			}
			const Vector2 &c = points[j];
			const Vector2 &d = points[(j + 1) % size];
			if ((b - a).cross(c - a) * (b - a).cross(d - a) < 0 && (d - c).cross(a - c) * (d - c).cross(b - c) < 0) {
				return true;
			}
		}
	}
	return false;
}

static bool _is_convex(const Vector<Vector2> &p_polygon) {
	const int size = p_polygon.size();
	real_t side = 0;
	for (int i = 0; i < size; i++) {
		const Vector2 &corner = p_polygon[(i + 1) % size];
		const real_t cross = (corner - p_polygon[i]).cross(p_polygon[(i + 2) % size] - corner);
		if (Math::is_zero_approx(cross)) {
			continue;
		}
		if (side * cross < 0) {
			return false;
		}
		side = cross;
	}
	return side != 0 && !_is_crossing_itself(p_polygon);
}

// The engine itself connects signals with `callable_mp()`, for example for a joint or the Scene dock.
static bool _is_engine_callable(const Callable &p_callable) {
	const Callable *callable = &p_callable;
	while (callable && callable->is_custom()) {
		const CallableCustom *custom = callable->get_custom();
		if (dynamic_cast<const CallableCustomMethodPointerBase *>(custom)) {
			return true;
		}
		callable = custom->get_base_comparator(); // The callable inside `bind()` and `unbind()`.
	}
	return false;
}

// The server stores an exception only at the body that asked for it, but it counts for both.
static void _find_exceptions(const Node *p_node, HashSet<RID> &r_exceptions) {
	const PhysicsBody2D *body = Object::cast_to<PhysicsBody2D>(p_node);
	if (body) {
		List<RID> others;
		PhysicsServer2D::get_singleton()->body_get_collision_exceptions(body->get_rid(), &others);
		if (!others.is_empty()) {
			r_exceptions.insert(body->get_rid());
		}
		for (const RID &other : others) {
			r_exceptions.insert(other);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_find_exceptions(p_node->get_child(i), r_exceptions);
	}
}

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

Node *CollisionChunk2D::_get_scene_root() const {
#ifdef TOOLS_ENABLED
	// Not the nodes of the editor itself.
	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root()) {
		return get_tree()->get_edited_scene_root();
	}
#endif // TOOLS_ENABLED
	return get_tree()->get_root();
}

CollisionChunk2D::SkipDetail CollisionChunk2D::_find_tag(const Node *p_node) {
	if (!p_node->get_script().is_null()) {
		return SKIP_DETAIL_SCRIPT;
	}

	List<StringName> metadata;
	p_node->get_meta_list(&metadata);
	for (const StringName &name : metadata) {
		if (!String(name).begins_with("_")) {
			return SKIP_DETAIL_METADATA;
		}
	}

	if (p_node->get_node_tags() != 0) {
		return SKIP_DETAIL_NODE_TAG;
	}

	List<Connection> connections;
	p_node->get_all_signal_connections(&connections);
	for (const Connection &connection : connections) {
		if (!_is_engine_callable(connection.callable)) {
			return SKIP_DETAIL_SIGNAL;
		}
	}

	return SKIP_DETAIL_NONE;
}

CollisionChunk2D::SkipDetail CollisionChunk2D::_check_shapes(StaticBody2D *p_body, uint32_t p_owner, int &r_shape_count) {
	const int count = p_body->shape_owner_get_shape_count(p_owner);
	const bool is_flat = Math::is_zero_approx((p_body->get_global_transform() * p_body->shape_owner_get_transform(p_owner)).determinant());

	const CollisionPolygon2D *polygon_node = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(p_owner));
	if (polygon_node) {
		if (polygon_node->get_build_mode() == CollisionPolygon2D::BUILD_SEGMENTS) {
			return SKIP_DETAIL_LINE;
		}
		const Vector<Vector2> polygon = polygon_node->get_polygon();
		if (polygon.size() < 3) {
			return SKIP_DETAIL_NONE; // It never had a shape.
		}
		real_t shapes_area = 0;
		for (int i = 0; i < count; i++) {
			const Ref<ConvexPolygonShape2D> convex = p_body->shape_owner_get_shape(p_owner, i);
			if (convex.is_valid()) {
				shapes_area += _get_area(convex->get_points());
			}
		}
		// The shapes have to cover the outline, else merging would change the wall.
		const real_t area = _get_area(polygon);
		if (is_flat || Math::is_zero_approx(area) || Math::abs(shapes_area - area) > area * real_t(0.001) || _is_crossing_itself(polygon)) {
			return SKIP_DETAIL_BROKEN;
		}
		r_shape_count += count;
		return SKIP_DETAIL_NONE;
	}

	for (int i = 0; i < count; i++) {
		const Ref<Shape2D> shape = p_body->shape_owner_get_shape(p_owner, i);
		const RectangleShape2D *rectangle = Object::cast_to<RectangleShape2D>(shape.ptr());
		const ConvexPolygonShape2D *convex = Object::cast_to<ConvexPolygonShape2D>(shape.ptr());
		if (rectangle) {
			if (is_flat || rectangle->get_size().x <= 0 || rectangle->get_size().y <= 0) {
				return SKIP_DETAIL_BROKEN;
			}
		} else if (convex) {
			if (convex->get_points().size() < 3) {
				continue;
			}
			if (is_flat || !_is_convex(convex->get_points())) {
				return SKIP_DETAIL_BROKEN;
			}
		} else if (Object::cast_to<ConcavePolygonShape2D>(shape.ptr()) || Object::cast_to<SegmentShape2D>(shape.ptr()) || Object::cast_to<SeparationRayShape2D>(shape.ptr()) || Object::cast_to<WorldBoundaryShape2D>(shape.ptr())) {
			return SKIP_DETAIL_LINE;
		} else {
			return SKIP_DETAIL_ROUND;
		}
		r_shape_count++;
	}
	return SKIP_DETAIL_NONE;
}

// The first reason in the order of `SkipReason` counts.
CollisionChunk2D::Skip CollisionChunk2D::_check_body(StaticBody2D *p_body, const HashSet<RID> &p_exceptions) {
	SkipDetail detail = _find_tag(p_body);
	if (detail != SKIP_DETAIL_NONE) {
		return { SKIP_REASON_TAGGED, detail };
	}
	if (p_exceptions.has(p_body->get_rid())) {
		return { SKIP_REASON_TAGGED, SKIP_DETAIL_EXCEPTION };
	}
	if (p_body->is_pickable()) {
		return { SKIP_REASON_TAGGED, SKIP_DETAIL_PICKABLE };
	}

	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Node *node = Object::cast_to<Node>(p_body->shape_owner_get_owner(owner));
		// A script can also add shapes to the body itself.
		if (!node || node == p_body) {
			continue;
		}
		detail = _find_tag(node);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_TAGGED, detail };
		}
		List<Node::GroupInfo> groups;
		node->get_groups(&groups);
		for (const Node::GroupInfo &group : groups) {
			if (!String(group.name).begins_with("_")) {
				return { SKIP_REASON_TAGGED, SKIP_DETAIL_SHAPE_IN_GROUP };
			}
		}
	}

	int shape_count = 0;
	bool is_one_way = false;
	bool is_disabled = !p_body->is_enabled() && p_body->get_disable_mode() == CollisionObject2D::DISABLE_MODE_REMOVE;
	for (const uint32_t owner : owners) {
		detail = _check_shapes(p_body, owner, shape_count);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_SHAPE, detail };
		}
		is_one_way = is_one_way || p_body->is_shape_owner_one_way_collision_enabled(owner);
		is_disabled = is_disabled || p_body->is_shape_owner_disabled(owner);
	}
	if (shape_count == 0) {
		return { SKIP_REASON_SHAPE, SKIP_DETAIL_NO_SHAPE };
	}
	if (is_one_way) {
		return { SKIP_REASON_ONE_WAY, SKIP_DETAIL_NONE };
	}
	if (is_disabled) {
		return { SKIP_REASON_DISABLED, SKIP_DETAIL_NONE };
	}
	if (p_body->get_constant_linear_velocity() != Vector2() || p_body->get_constant_angular_velocity() != 0) {
		return { SKIP_REASON_SURFACE_VELOCITY, SKIP_DETAIL_NONE };
	}
	return Skip();
}

void CollisionChunk2D::_find_bodies(Node *p_parent, const Vector<Node *> &p_chunks, const HashSet<RID> &p_exceptions) {
	for (int i = 0; i < p_parent->get_child_count(); i++) {
		Node *child = p_parent->get_child(i);
		_find_bodies(child, p_chunks, p_exceptions);

		StaticBody2D *body = Object::cast_to<StaticBody2D>(child);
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
			skipped.insert(body->get_instance_id(), { SKIP_REASON_OTHER_CHUNK, SKIP_DETAIL_NONE });
			continue;
		}
		const Skip skip = _check_body(body, p_exceptions);
		if (skip.reason != SKIP_REASON_NONE) {
			skipped.insert(body->get_instance_id(), skip);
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
		HashSet<RID> exceptions;
		_find_exceptions(_get_scene_root(), exceptions);
		_find_bodies(get_parent(), get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP), exceptions);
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
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->reason : SKIP_REASON_OUTSIDE;
}

CollisionChunk2D::SkipDetail CollisionChunk2D::get_skip_detail(const StaticBody2D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_DETAIL_NONE);
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->detail : SKIP_DETAIL_NONE;
}

TypedArray<StaticBody2D> CollisionChunk2D::get_skipped_bodies() const {
	TypedArray<StaticBody2D> bodies;
	for (const KeyValue<ObjectID, Skip> &E : skipped) {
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
