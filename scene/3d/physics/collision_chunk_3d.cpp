/**************************************************************************/
/*  collision_chunk_3d.cpp                                                */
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

#include "collision_chunk_3d.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/physics/animatable_body_3d.h"
#include "scene/3d/physics/joints/joint_3d.h"
#include "scene/3d/physics/soft_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/mesh.h"
#include "scene/resources/physics_material.h"
#include "scene/scene_string_names.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

// All chunks of a scene tree. `SceneTree` keeps them in the order of the tree.
static const char *COLLISION_CHUNKS_GROUP = "_collision_chunks_3d";

// Jolt builds the whole body again for every shape that comes or goes. From this number on, the body leaves the space for it.
static const uint32_t MAX_CHANGES_IN_SPACE = 64;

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

static void _add_exceptions(const RID &p_body, const List<RID> &p_others, HashSet<RID> &r_exceptions) {
	if (!p_others.is_empty()) {
		r_exceptions.insert(p_body);
	}
	for (const RID &other : p_others) {
		r_exceptions.insert(other);
	}
}

// All bodies that another one passes through. The server stores it only at the body that asked for it, but it counts for both.
static void _find_exceptions(const Node *p_node, HashSet<RID> &r_exceptions) {
	const PhysicsBody3D *body = Object::cast_to<PhysicsBody3D>(p_node);
	const SoftBody3D *soft_body = body ? nullptr : Object::cast_to<SoftBody3D>(p_node);
	const Joint3D *joint = body || soft_body ? nullptr : Object::cast_to<Joint3D>(p_node);
	if (body) {
		List<RID> others;
		PhysicsServer3D::get_singleton()->body_get_collision_exceptions(body->get_rid(), &others);
		_add_exceptions(body->get_rid(), others, r_exceptions);
	} else if (soft_body) {
		List<RID> others;
		PhysicsServer3D::get_singleton()->soft_body_get_collision_exceptions(soft_body->get_physics_rid(), &others);
		_add_exceptions(soft_body->get_physics_rid(), others, r_exceptions);
	} else if (joint && joint->get_exclude_nodes_from_collision()) {
		// Only Godot Physics makes exceptions of it.
		const PhysicsBody3D *body_a = Object::cast_to<PhysicsBody3D>(joint->get_node_or_null(joint->get_node_a()));
		const PhysicsBody3D *body_b = Object::cast_to<PhysicsBody3D>(joint->get_node_or_null(joint->get_node_b()));
		if (body_a && body_b) {
			r_exceptions.insert(body_a->get_rid());
			r_exceptions.insert(body_b->get_rid());
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_find_exceptions(p_node->get_child(i), r_exceptions);
	}
}

static Vector3i _get_cell(const BoxJoiner3D::Box &p_box) {
	return Vector3i((p_box.transform.origin * 100).round());
}

// The numbers can differ a little, because the first wall gives the rotation of a larger box.
static bool _is_same_box(const BoxJoiner3D::Box &p_a, const BoxJoiner3D::Box &p_b) {
	const real_t tolerance = 0.0001;
	if (p_a.transform.origin.distance_to(p_b.transform.origin) > tolerance || (p_a.size - p_b.size).length() > tolerance) {
		return false;
	}
	const real_t half = p_a.size[p_a.size.max_axis_index()] * real_t(0.5);
	for (int i = 0; i < 3; i++) {
		if (p_a.transform.basis.get_column(i).distance_to(p_b.transform.basis.get_column(i)) * half > tolerance) {
			return false;
		}
	}
	return true;
}

uint32_t CollisionChunk3D::ChunkBodyKey::hash(const ChunkBodyKey &p_key) {
	uint32_t h = hash_murmur3_one_32(p_key.collision_layer);
	h = hash_murmur3_one_32(p_key.collision_mask, h);
	h = hash_murmur3_one_real(p_key.collision_priority, h);
	h = hash_murmur3_one_real(p_key.friction, h);
	h = hash_murmur3_one_real(p_key.bounce, h);
	h = hash_murmur3_one_real(p_key.margin, h);
	h = hash_murmur3_one_real(p_key.solver_bias, h);
	h = hash_murmur3_one_32(p_key.ray_pickable, h);
	h = hash_murmur3_one_32(p_key.group.hash(), h);
	return hash_fmix32(h);
}

bool CollisionChunk3D::ChunkBodyKey::operator==(const ChunkBodyKey &p_key) const {
	return collision_layer == p_key.collision_layer && collision_mask == p_key.collision_mask && collision_priority == p_key.collision_priority && friction == p_key.friction && bounce == p_key.bounce && margin == p_key.margin && solver_bias == p_key.solver_bias && ray_pickable == p_key.ray_pickable && group == p_key.group;
}

// The center of the box around all shapes.
Vector3 CollisionChunk3D::_get_body_center(const StaticBody3D *p_body, const List<uint32_t> &p_owners) {
	// Most walls have a single box.
	if (p_owners.size() == 1 && p_body->shape_owner_get_shape_count(p_owners.front()->get()) == 1) {
		const uint32_t owner = p_owners.front()->get();
		if (Object::cast_to<BoxShape3D>(p_body->shape_owner_get_shape(owner, 0).ptr())) {
			return p_body->get_global_transform().xform(p_body->shape_owner_get_transform(owner).origin);
		}
	}

	AABB bounds;
	bool is_first = true;
	const auto expand = [&](const Vector3 &p_point) {
		if (is_first) {
			bounds.position = p_point;
			is_first = false;
		} else {
			bounds.expand_to(p_point);
		}
	};

	for (const uint32_t owner : p_owners) {
		const Transform3D shape_transform = p_body->shape_owner_get_transform(owner);
		for (int i = 0; i < p_body->shape_owner_get_shape_count(owner); i++) {
			const Ref<Shape3D> shape = p_body->shape_owner_get_shape(owner, i);
			const BoxShape3D *box = Object::cast_to<BoxShape3D>(shape.ptr());
			if (box) {
				const AABB local(box->get_size() * real_t(-0.5), box->get_size());
				for (int j = 0; j < 8; j++) {
					expand(shape_transform.xform(local.get_endpoint(j)));
				}
				continue;
			}
			for (const Vector3 &point : shape->get_debug_mesh_lines()) {
				expand(shape_transform.xform(point));
			}
		}
	}
	return p_body->get_global_transform().xform(bounds.get_center());
}

Transform3D CollisionChunk3D::_get_frame(const Transform3D &p_transform) {
	Transform3D result(Basis(), p_transform.origin);
	const real_t determinant = p_transform.basis.determinant();
	if (!Math::is_zero_approx(determinant)) {
		result.basis = p_transform.basis.orthonormalized();
		if (determinant < 0) {
			result.basis = result.basis * real_t(-1.0);
		}
	}
	return result;
}

bool CollisionChunk3D::_has_ignored_group() const {
	for (int i = 0; i < collider_groups.size(); i++) {
		const StringName group = collider_groups[i];
		if (group.is_empty() || String(group).begins_with("_") || collider_groups.find(group) != i) {
			return true;
		}
	}
	return false;
}

bool CollisionChunk3D::_is_area_empty() const {
	return size.x <= 0 || size.y <= 0 || size.z <= 0 || Math::is_zero_approx(get_global_transform().basis.determinant());
}

bool CollisionChunk3D::_has_body(const StaticBody3D *p_body, const Vector3 &p_center) const {
	if (!enabled || !is_inside_tree() || _is_area_empty()) {
		return false;
	}
	const Node *parent = get_parent();
	if (!parent || !parent->is_ancestor_of(p_body)) {
		return false;
	}
	// In another world, the same position is another place.
	if (p_body->get_world_3d() != get_world_3d()) {
		return false;
	}
	return AABB(size * real_t(-0.5), size).has_point(get_global_transform().affine_inverse().xform(p_center));
}

bool CollisionChunk3D::_is_taken_before(const StaticBody3D *p_body, const Vector3 &p_center, const Vector<Node *> &p_chunks) const {
	for (const Node *node : p_chunks) {
		if (node == this) {
			return false;
		}
		const CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(node);
		if (chunk && chunk->_has_body(p_body, p_center)) {
			return true;
		}
	}
	return false;
}

Node *CollisionChunk3D::_get_scene_root() const {
#ifdef TOOLS_ENABLED
	// Not the nodes of the editor itself.
	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root()) {
		return get_tree()->get_edited_scene_root();
	}
#endif // TOOLS_ENABLED
	return get_tree()->get_root();
}

Transform3D CollisionChunk3D::_get_parent_transform() const {
	const Node3D *parent = Object::cast_to<Node3D>(get_parent());
	return parent ? parent->get_global_transform() : Transform3D();
}

CollisionChunk3D::SkipDetail CollisionChunk3D::_find_tag(const Node *p_node, bool p_with_groups) {
	if (p_node->get_script_instance()) {
		return SKIP_DETAIL_SCRIPT;
	}

	List<StringName> metadata;
	p_node->get_meta_list(&metadata);
	for (const StringName &meta : metadata) {
		if (!String(meta).begins_with("_")) {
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

	if (p_with_groups) {
		List<Node::GroupInfo> groups;
		p_node->get_groups(&groups);
		for (const Node::GroupInfo &group : groups) {
			if (!String(group.name).begins_with("_")) {
				return SKIP_DETAIL_SHAPE_IN_GROUP;
			}
		}
	}

	return SKIP_DETAIL_NONE;
}

// Empty, double and reserved names in the list never match, because reserved groups of the body do not count.
CollisionChunk3D::Skip CollisionChunk3D::_check_groups(const StaticBody3D *p_body, StringName &r_group) const {
	List<Node::GroupInfo> groups;
	p_body->get_groups(&groups);
	int listed_count = 0;
	bool has_other = false;
	for (const Node::GroupInfo &group : groups) {
		if (String(group.name).begins_with("_")) {
			continue;
		}
		if (collider_groups.has(group.name)) {
			listed_count++;
			r_group = group.name;
		} else {
			has_other = true;
		}
	}
	if (listed_count > 1) {
		return { SKIP_REASON_GROUP, SKIP_DETAIL_TWO_GROUPS };
	}
	if (has_other) {
		return { SKIP_REASON_GROUP, SKIP_DETAIL_GROUP_NOT_LISTED };
	}
	return Skip();
}

// The boxes of a body with its values. Every shape has to be a box.
CollisionChunk3D::SkipDetail CollisionChunk3D::_get_wall(const StaticBody3D *p_body, const List<uint32_t> &p_owners, const StringName &p_group, Wall &r_wall) const {
	if (Math::is_zero_approx(parent_transform.basis.determinant())) {
		return SKIP_DETAIL_BROKEN;
	}
	const Transform3D global_transform = p_body->get_global_transform();
	r_wall.place = to_parent * global_transform;
	r_wall.boxes.clear();

	WallBox wall_box;
	ChunkBodyKey &key = wall_box.key;
	key.group = p_group;
	key.collision_layer = p_body->get_collision_layer();
	key.collision_mask = p_body->get_collision_mask();
	key.collision_priority = p_body->get_collision_priority();
	const Ref<PhysicsMaterial> physics_material = p_body->get_physics_material_override();
	key.friction = physics_material.is_valid() ? physics_material->computed_friction() : real_t(1.0);
	key.bounce = physics_material.is_valid() ? physics_material->computed_bounce() : real_t(0.0);
	key.ray_pickable = p_body->is_ray_pickable() && p_body->is_visible_in_tree();

	const Transform3D body_transform = to_frame * global_transform;
	SkipDetail detail = SKIP_DETAIL_NONE;
	for (const uint32_t owner : p_owners) {
		for (int i = 0; i < p_body->shape_owner_get_shape_count(owner); i++) {
			const Ref<Shape3D> shape = p_body->shape_owner_get_shape(owner, i);
			const BoxShape3D *box_shape = Object::cast_to<BoxShape3D>(shape.ptr());
			if (!box_shape) {
				return SKIP_DETAIL_NO_BOX;
			}
			wall_box.box.transform = body_transform * p_body->shape_owner_get_transform(owner);
			wall_box.box.size = box_shape->get_size();
			if (!BoxJoiner3D::normalize(wall_box.box)) {
				detail = SKIP_DETAIL_BROKEN;
				continue;
			}
			key.margin = box_shape->get_margin();
			key.solver_bias = box_shape->get_custom_solver_bias();
			r_wall.boxes.push_back(wall_box);
		}
	}
	return detail == SKIP_DETAIL_NONE && r_wall.boxes.is_empty() ? SKIP_DETAIL_NO_SHAPE : detail;
}

// The first reason in the order of `SkipReason` counts. `r_wall` is only valid without a reason.
CollisionChunk3D::Skip CollisionChunk3D::_check_body(const StaticBody3D *p_body, const List<uint32_t> &p_owners, const HashSet<RID> &p_exceptions, Wall &r_wall) const {
	SkipDetail detail = _find_tag(p_body, false);
	if (detail != SKIP_DETAIL_NONE) {
		return { SKIP_REASON_TAGGED, detail };
	}
	if (p_exceptions.has(p_body->get_rid())) {
		return { SKIP_REASON_TAGGED, SKIP_DETAIL_EXCEPTION };
	}

	bool is_disabled = !p_body->is_enabled() && p_body->get_disable_mode() == CollisionObject3D::DISABLE_MODE_REMOVE;
	for (const uint32_t owner : p_owners) {
		is_disabled = is_disabled || p_body->is_shape_owner_disabled(owner);
		const Node *node = Object::cast_to<Node>(p_body->shape_owner_get_owner(owner));
		// A script can also add shapes to the body itself.
		if (!node || node == p_body) {
			continue;
		}
		detail = _find_tag(node, true);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_TAGGED, detail };
		}
	}

	StringName group;
	const Skip group_skip = _check_groups(p_body, group);
	detail = _get_wall(p_body, p_owners, group, r_wall);
	if (detail != SKIP_DETAIL_NONE) {
		return { SKIP_REASON_SHAPE, detail };
	}
	if (is_disabled) {
		return { SKIP_REASON_DISABLED, SKIP_DETAIL_NONE };
	}
	if (p_body->get_constant_linear_velocity() != Vector3() || p_body->get_constant_angular_velocity() != Vector3()) {
		return { SKIP_REASON_SURFACE_VELOCITY, SKIP_DETAIL_NONE };
	}
	return group_skip;
}

// Runs for every node below the parent of the chunk, so what is the same for all of them is in `p_search`.
void CollisionChunk3D::_find_walls(Node *p_parent, const Search &p_search, Walls &r_walls) {
	const int child_count = p_parent->get_child_count();
	for (int i = 0; i < child_count; i++) {
		Node *child = p_parent->get_child(i);
		_find_walls(child, p_search, r_walls);

		StaticBody3D *body = Object::cast_to<StaticBody3D>(Object::cast_to<PhysicsBody3D>(child)); // The first cast is the faster one.
		if (!body || Object::cast_to<AnimatableBody3D>(body)) {
			continue;
		}
		if (body->get_internal_mode() != INTERNAL_MODE_DISABLED && Object::cast_to<CollisionChunk3D>(p_parent)) {
			continue; // The collider of a group.
		}
		List<uint32_t> owners;
		body->get_shape_owners(&owners);
		const Vector3 center = _get_body_center(body, owners);
		// The same as `_has_body()`.
		if (!p_search.area.has_point(p_search.to_area.xform(center))) {
			continue;
		}
		if (body->get_viewport() != get_viewport() && body->get_world_3d() != get_world_3d()) {
			continue;
		}
		if (_is_taken_before(body, center, p_search.chunks)) {
			skipped.insert(body->get_instance_id(), { SKIP_REASON_OTHER_CHUNK, SKIP_DETAIL_NONE });
			continue;
		}
		Wall wall;
		const Skip skip = _check_body(body, owners, p_search.exceptions, wall);
		if (skip.reason != SKIP_REASON_NONE) {
			skipped.insert(body->get_instance_id(), skip);
			continue;
		}
		r_walls.insert(body->get_instance_id(), Wall())->value = std::move(wall);
	}
}

// Joins the boxes of all walls. A wall without a box that was joined with another one stays single.
void CollisionChunk3D::_merge(Walls &&p_walls) {
	struct Kind {
		LocalVector<Box> boxes;
		LocalVector<uint32_t> walls; // Of the boxes, by their place in `p_walls`.
		LocalVector<Box> joined;
		LocalVector<uint32_t> targets; // Of the boxes in `joined`.
	};
	HashMap<ChunkBodyKey, Kind, ChunkBodyKey> kinds;
	uint32_t wall_count = 0;
	const ChunkBodyKey *last_key = nullptr;
	Kind *last_kind = nullptr;
	for (const KeyValue<ObjectID, Wall> &E : p_walls) {
		for (const WallBox &wall_box : E.value.boxes) {
			// Mostly the kind of the wall before.
			if (!last_key || !(*last_key == wall_box.key)) {
				last_key = &wall_box.key;
				last_kind = &kinds[wall_box.key];
			}
			last_kind->boxes.push_back(wall_box.box);
			last_kind->walls.push_back(wall_count);
		}
		wall_count++;
	}

	LocalVector<bool> has_gain;
	has_gain.resize(wall_count);
	for (bool &wall_has_gain : has_gain) {
		wall_has_gain = false;
	}
	for (KeyValue<ChunkBodyKey, Kind> &E : kinds) {
		Kind &kind = E.value;
		BoxJoiner3D::join(kind.boxes, kind.joined, kind.targets);
		LocalVector<uint32_t> box_counts;
		box_counts.resize(kind.joined.size());
		for (uint32_t &box_count : box_counts) {
			box_count = 0;
		}
		for (const uint32_t target : kind.targets) {
			box_counts[target]++;
		}
		for (uint32_t i = 0; i < kind.targets.size(); i++) {
			if (box_counts[kind.targets[i]] > 1) {
				has_gain[kind.walls[i]] = true;
			}
		}
	}

	merged = std::move(p_walls);
	LocalVector<ObjectID> wall_ids;
	wall_ids.reserve(wall_count);
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		wall_ids.push_back(E.key);
	}
	for (uint32_t i = 0; i < wall_count; i++) {
		if (!has_gain[i]) {
			merged.erase(wall_ids[i]);
			skipped.insert(wall_ids[i], { SKIP_REASON_NO_GAIN, SKIP_DETAIL_NONE });
		}
	}

	for (ChunkBody &E : bodies) {
		E.is_used = false;
	}
	for (const KeyValue<ChunkBodyKey, Kind> &E : kinds) {
		const Kind &kind = E.value;
		LocalVector<bool> is_used;
		is_used.resize(kind.joined.size());
		for (bool &box_is_used : is_used) {
			box_is_used = false;
		}
		const StaticBody3D *wall = nullptr; // One of the merged ones.
		for (uint32_t i = 0; i < kind.targets.size(); i++) {
			if (has_gain[kind.walls[i]]) {
				is_used[kind.targets[i]] = true;
				if (!wall) {
					wall = ObjectDB::get_instance<StaticBody3D>(wall_ids[kind.walls[i]]);
				}
			}
		}
		LocalVector<Box> boxes;
		for (uint32_t i = 0; i < kind.joined.size(); i++) {
			if (is_used[i]) {
				boxes.push_back(kind.joined[i]);
			}
		}
		if (!boxes.is_empty()) {
			_set_boxes(E.key, boxes, wall);
		}
	}
}

void CollisionChunk3D::_create_body(ChunkBody &r_body) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	r_body.body = ps->body_create();
	ps->body_set_mode(r_body.body, PS3DE::BODY_MODE_STATIC);
	ps->body_set_state(r_body.body, PS3DE::BODY_STATE_TRANSFORM, frame);
	ps->body_attach_object_instance_id(r_body.body, get_instance_id());
	ps->body_set_collision_layer(r_body.body, r_body.key.collision_layer);
	ps->body_set_collision_mask(r_body.body, r_body.key.collision_mask);
	ps->body_set_collision_priority(r_body.body, r_body.key.collision_priority);
	ps->body_set_param(r_body.body, PS3DE::BODY_PARAM_FRICTION, r_body.key.friction);
	ps->body_set_param(r_body.body, PS3DE::BODY_PARAM_BOUNCE, r_body.key.bounce);
	ps->body_set_ray_pickable(r_body.body, r_body.key.ray_pickable);
}

// A hit returns this node, so a script can ask it for the group. Without an owner, it is neither saved nor duplicated.
StaticBody3D *CollisionChunk3D::_create_collider(ChunkBody &r_body) {
	StaticBody3D *collider = memnew(StaticBody3D);
	collider->set_collision_layer(r_body.key.collision_layer);
	collider->set_collision_mask(r_body.key.collision_mask);
	collider->set_collision_priority(r_body.key.collision_priority);
	collider->set_ray_pickable(r_body.key.ray_pickable);
	// The colliders without a group do not depend on the process mode either.
	collider->set_disable_mode(CollisionObject3D::DISABLE_MODE_KEEP_ACTIVE);
	collider->add_to_group(r_body.key.group);
	// It follows the parent of the chunk, not the chunk.
	collider->set_as_top_level(true);
	collider->set_transform(frame);
	r_body.collider = collider->get_instance_id();
	r_body.body = collider->get_rid();
	return collider;
}

// Returns `nullptr` without a group, and if a script freed the node or took it away.
StaticBody3D *CollisionChunk3D::_get_collider(const ChunkBody &p_body) const {
	StaticBody3D *collider = p_body.collider.is_valid() ? ObjectDB::get_instance<StaticBody3D>(p_body.collider) : nullptr;
	return collider && collider->get_parent() == this && collider->get_internal_mode() == INTERNAL_MODE_BACK ? collider : nullptr;
}

void CollisionChunk3D::_add_shape(ChunkBody &r_body, const Box &p_box) {
	ChunkShape chunk_shape;
	chunk_shape.box = p_box;
	if (r_body.body.is_valid()) {
		chunk_shape.shape.instantiate();
		chunk_shape.shape->set_size(p_box.size);
		chunk_shape.shape->set_margin(r_body.key.margin);
		chunk_shape.shape->set_custom_solver_bias(r_body.key.solver_bias);
		// For "Visible Collision Shapes", as in the editor. The default is transparent.
		chunk_shape.shape->set_debug_color(get_group_color(r_body.key.group.is_empty() ? -1 : collider_groups.find(r_body.key.group)));
		StaticBody3D *collider = ObjectDB::get_instance<StaticBody3D>(r_body.collider);
		if (collider) {
			// Every box has its own rotation, so it needs its own owner.
			chunk_shape.shape_owner = collider->create_shape_owner(collider);
			collider->shape_owner_set_transform(chunk_shape.shape_owner, p_box.transform);
			collider->shape_owner_add_shape(chunk_shape.shape_owner, chunk_shape.shape);
		} else {
			PhysicsServer3D::get_singleton()->body_add_shape(r_body.body, chunk_shape.shape->get_rid(), p_box.transform);
		}
	}
	r_body.shapes.push_back(chunk_shape);
}

void CollisionChunk3D::_remove_shape(ChunkBody &r_body, uint32_t p_index) {
	StaticBody3D *collider = ObjectDB::get_instance<StaticBody3D>(r_body.collider);
	if (collider) {
		collider->remove_shape_owner(r_body.shapes[p_index].shape_owner);
	} else if (r_body.body.is_valid()) {
		PhysicsServer3D::get_singleton()->body_remove_shape(r_body.body, p_index);
	}
	_clear_debug_shape(r_body.shapes[p_index]);
	r_body.shapes.remove_at(p_index);
}

// The same body goes on and keeps the boxes that did not change, so an area does not report that it left and came back.
// `p_wall`: one of the merged walls. The hidden node of a group gets its material.
void CollisionChunk3D::_set_boxes(const ChunkBodyKey &p_key, const LocalVector<Box> &p_boxes, const StaticBody3D *p_wall) {
	ChunkBody *chunk_body = nullptr;
	for (ChunkBody &E : bodies) {
		if (E.key == p_key) {
			chunk_body = &E;
			break;
		}
	}
	const bool is_new = !chunk_body;
	if (is_new) {
		bodies.push_back(ChunkBody());
		chunk_body = &bodies[bodies.size() - 1];
		chunk_body->key = p_key;
		// The editor needs no node, a hit is only asked for its group in the game.
		if (!Engine::get_singleton()->is_editor_hint()) {
			if (p_key.group.is_empty()) {
				_create_body(*chunk_body);
			} else {
				_create_collider(*chunk_body);
			}
		}
	}
	chunk_body->is_used = true;
	StaticBody3D *collider = ObjectDB::get_instance<StaticBody3D>(chunk_body->collider);
	if (collider && p_wall && collider->get_physics_material_override() != p_wall->get_physics_material_override()) {
		collider->set_physics_material_override(p_wall->get_physics_material_override());
	}

	HashMap<Vector3i, LocalVector<uint32_t>> old_shapes; // By their place.
	LocalVector<bool> is_kept;
	for (uint32_t i = 0; i < chunk_body->shapes.size(); i++) {
		old_shapes[_get_cell(chunk_body->shapes[i].box)].push_back(i);
		is_kept.push_back(false);
	}
	LocalVector<Box> added;
	for (const Box &box : p_boxes) {
		const LocalVector<uint32_t> *found = old_shapes.getptr(_get_cell(box));
		bool is_found = false;
		for (uint32_t i = 0; found && !is_found && i < found->size(); i++) {
			const uint32_t index = (*found)[i];
			if (!is_kept[index] && _is_same_box(chunk_body->shapes[index].box, box)) {
				is_kept[index] = true;
				is_found = true;
			}
		}
		if (!is_found) {
			added.push_back(box);
		}
	}

	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	const uint32_t change_count = added.size() + chunk_body->shapes.size() - (p_boxes.size() - added.size());
	const bool is_outside = is_new || change_count > MAX_CHANGES_IN_SPACE;
	if (is_outside && !is_new && chunk_body->body.is_valid()) {
		ps->body_set_space(chunk_body->body, RID());
	}
	for (uint32_t i = is_kept.size(); i > 0; i--) {
		if (!is_kept[i - 1]) {
			_remove_shape(*chunk_body, i - 1);
		}
	}
	for (const Box &box : added) {
		_add_shape(*chunk_body, box);
	}
	if (is_new && collider) {
		// It enters the space with all its shapes. Last, because a script may hear of the new node.
		add_child(collider, false, INTERNAL_MODE_BACK);
		collider->connect(SceneStringName(tree_exiting), callable_mp(this, &CollisionChunk3D::_queue_build));
		collider->connect(SceneStringName(visibility_changed), callable_mp(this, &CollisionChunk3D::_update_collider_picking));
	} else if (is_outside && chunk_body->body.is_valid()) {
		ps->body_set_space(chunk_body->body, get_world_3d()->get_space());
	}
}

void CollisionChunk3D::_free_body(ChunkBody &p_body) {
	for (ChunkShape &shape : p_body.shapes) {
		_clear_debug_shape(shape);
	}
	if (p_body.collider.is_valid()) {
		StaticBody3D *collider = ObjectDB::get_instance<StaticBody3D>(p_body.collider);
		if (collider) {
			const Callable on_exiting = callable_mp(this, &CollisionChunk3D::_queue_build);
			if (collider->is_connected(SceneStringName(tree_exiting), on_exiting)) {
				collider->disconnect(SceneStringName(tree_exiting), on_exiting);
			}
			// Out of the tree it is no longer solid.
			if (collider->get_parent() == this) {
				remove_child(collider);
			}
			collider->queue_free();
		}
		return;
	}
	if (p_body.body.is_valid()) {
		PhysicsServer3D::get_singleton()->free_rid(p_body.body);
	}
}

void CollisionChunk3D::_free_unused_bodies() {
	LocalVector<ChunkBody> unused;
	for (uint32_t i = bodies.size(); i > 0; i--) {
		if (!bodies[i - 1].is_used) {
			unused.push_back(bodies[i - 1]);
			bodies.remove_at(i - 1);
		}
	}
	for (ChunkBody &E : unused) {
		_free_body(E);
	}
}

// The walls of a group whose node is gone are solid again by themselves, until `bake()`.
void CollisionChunk3D::_release_lost_colliders() {
	LocalVector<ObjectID> lost_walls;
	for (ChunkBody &E : bodies) {
		E.is_used = E.collider.is_null() || _get_collider(E);
		if (E.is_used) {
			continue;
		}
		for (const KeyValue<ObjectID, Wall> &F : merged) {
			for (const WallBox &wall_box : F.value.boxes) {
				if (wall_box.key == E.key) {
					lost_walls.push_back(F.key);
					break;
				}
			}
		}
	}
	for (const ObjectID &id : lost_walls) {
		if (!merged.erase(id)) {
			continue; // It had boxes of two kinds.
		}
		skipped.insert(id, { SKIP_REASON_CHANGED, SKIP_DETAIL_NONE });
		StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(id);
		if (body) {
			_release_body(body);
		}
	}
	_free_unused_bodies();
}

// A hidden chunk does not hide its walls, so clicks still hit them.
void CollisionChunk3D::_update_collider_picking() {
	for (const ChunkBody &E : bodies) {
		if (_get_collider(E)) {
			PhysicsServer3D::get_singleton()->body_set_ray_pickable(E.body, E.key.ray_pickable);
		}
	}
}

// "Visible Collision Shapes" shows the merged boxes instead of the walls.
void CollisionChunk3D::_update_debug_shapes() {
	const bool is_shown = is_inside_tree() && PhysicsServer3D::get_singleton()->debug_is_enabled() && !Engine::get_singleton()->is_editor_hint();
	for (ChunkBody &E : bodies) {
		if (E.collider.is_valid()) {
			continue;
		}
		for (ChunkShape &chunk_shape : E.shapes) {
			if (!is_shown || chunk_shape.shape.is_null()) {
				_clear_debug_shape(chunk_shape);
				continue;
			}
			RenderingServer *rs = RenderingServer::get_singleton();
			if (chunk_shape.debug_instance.is_null()) {
				chunk_shape.debug_instance = rs->instance_create2(chunk_shape.shape->get_debug_mesh()->get_rid(), get_world_3d()->get_scenario());
			}
			rs->instance_set_transform(chunk_shape.debug_instance, frame * chunk_shape.box.transform);
		}
	}
}

void CollisionChunk3D::_clear_debug_shape(ChunkShape &r_shape) {
	if (r_shape.debug_instance.is_valid()) {
		RenderingServer::get_singleton()->free_rid(r_shape.debug_instance);
		r_shape.debug_instance = RID();
	}
}

void CollisionChunk3D::_follow_parent() {
	const Transform3D new_transform = _get_parent_transform();
	if (parent_transform == new_transform) {
		return;
	}
	const Basis old_scale = frame.basis.transposed() * parent_transform.basis;
	parent_transform = new_transform;
	frame = _get_frame(parent_transform);
	to_frame = frame.affine_inverse();
	// Scaled to 0, it has no inverse. `_get_wall()` stops before it needs one.
	to_parent = Math::is_zero_approx(parent_transform.basis.determinant()) ? Transform3D() : parent_transform.affine_inverse();
	if (!old_scale.is_equal_approx(frame.basis.transposed() * parent_transform.basis)) {
		has_old_boxes = true;
		if (!merged.is_empty()) {
			_queue_build();
		}
	}
	for (const ChunkBody &E : bodies) {
		StaticBody3D *collider = _get_collider(E);
		if (collider) {
			collider->set_transform(frame);
		}
		// The node may tell the server only in the next frame, that is too late for the next step.
		if (E.body.is_valid() && (collider || E.collider.is_null())) {
			PhysicsServer3D::get_singleton()->body_set_state(E.body, PS3DE::BODY_STATE_TRANSFORM, frame);
		}
	}
	_update_debug_shapes();
}

// The shapes of a merged body rest. Another chunk that had it gives it up.
void CollisionChunk3D::_take_body(StaticBody3D *p_body, const Vector<Node *> &p_chunks) {
	if (p_body->has_chunk_hook()) {
		for (Node *node : p_chunks) {
			CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(node);
			if (chunk && chunk != this) {
				chunk->_drop_body(p_body->get_instance_id(), { SKIP_REASON_OTHER_CHUNK, SKIP_DETAIL_NONE });
			}
		}
	}
	// In the editor, the walls stay solid, because it places nodes on them.
	p_body->set_chunk_hook(body_hook, !Engine::get_singleton()->is_editor_hint());
}

// The chunk is built again without it. Only `bake()` takes it in again.
void CollisionChunk3D::_drop_body(ObjectID p_body, const Skip &p_skip) {
	if (merged.erase(p_body)) {
		skipped.insert(p_body, p_skip);
		_queue_build();
	}
}

// The shapes of a wall no longer rest.
void CollisionChunk3D::_release_body(StaticBody3D *p_body) {
	if (PhysicsServer3D::get_singleton()->is_flushing_queries()) {
		// The physics server refuses it now. Static, because the chunk may be gone by then.
		callable_mp_static(&CollisionChunk3D::_release_late_body).call_deferred(p_body->get_instance_id());
	} else {
		p_body->set_chunk_hook(Callable());
	}
}

void CollisionChunk3D::_release_late_body(ObjectID p_body) {
	StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(p_body);
	if (!body) {
		return;
	}
	if (body->is_inside_tree()) {
		// A build may have taken it in again since then.
		for (const Node *node : body->get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP)) {
			const CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(node);
			if (chunk && chunk->merged.has(p_body)) {
				return;
			}
		}
	}
	body->set_chunk_hook(Callable());
}

void CollisionChunk3D::_release_all() {
	for (ChunkBody &E : bodies) {
		_free_body(E);
	}
	bodies.clear();
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
		if (body) {
			_release_body(body);
		}
	}
	merged.clear();
	skipped.clear();
	dirty = false;
	has_old_boxes = false;
	is_build_queued = false;
	is_built = false;
#ifdef TOOLS_ENABLED
	shown_warnings.clear();
#endif // TOOLS_ENABLED
}

// A level that moves as a whole does not move its walls against the parent of the chunk.
bool CollisionChunk3D::_is_in_place(const StaticBody3D *p_body, const Transform3D &p_place) const {
	const Transform3D expected = parent_transform * p_place;
	const Transform3D actual = p_body->get_global_transform();
	// Far away from the origin, the numbers are less exact.
	const real_t tolerance = real_t(0.0005) + real_t(0.000001) * MAX(expected.origin.length(), parent_transform.origin.length());
	if (expected.origin.distance_to(actual.origin) > tolerance) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		const Vector3 axis = expected.basis.get_column(i);
		if (axis.distance_to(actual.basis.get_column(i)) > real_t(0.00001) * MAX(real_t(1.0), axis.length())) {
			return false;
		}
	}
	return true;
}

void CollisionChunk3D::_on_body_changed(Object *p_body, int p_change) {
	StaticBody3D *body = Object::cast_to<StaticBody3D>(p_body);
	Wall *wall = body ? merged.getptr(body->get_instance_id()) : nullptr;
	if (!wall) {
		return;
	}
	// The wall may hear of a moved parent before the chunk does. A new shape or visibility is even reported before any movement.
	if (p_change == CollisionObject3D::CHUNK_CHANGE_TRANSFORM) {
		_follow_parent();
		if (_is_in_place(body, wall->place)) {
			return;
		}
	}
	if (p_change == CollisionObject3D::CHUNK_CHANGE_SHAPE || p_change == CollisionObject3D::CHUNK_CHANGE_VISIBILITY) {
		_follow_parent();
		List<uint32_t> owners;
		body->get_shape_owners(&owners);
		Wall now;
		const bool is_wall = _get_wall(body, owners, wall->boxes[0].key.group, now) == SKIP_DETAIL_NONE && now.boxes.size() == wall->boxes.size();
		bool is_same = is_wall;
		for (uint32_t i = 0; is_same && i < now.boxes.size(); i++) {
			is_same = now.boxes[i].key == wall->boxes[i].key && _is_same_box(now.boxes[i].box, wall->boxes[i].box);
		}
		if (is_same) {
			return; // For example only the color of the shape.
		}
		if (is_wall && p_change == CollisionObject3D::CHUNK_CHANGE_VISIBILITY) {
			// Hidden walls are solid too, but the mouse goes through them. So they only change their kind.
			wall->boxes = now.boxes;
			_queue_build();
			return;
		}
	}

	// In the editor, no wall stays out.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
		return;
	}

	_release_body(body);
	_drop_body(body->get_instance_id(), { SKIP_REASON_CHANGED, SKIP_DETAIL_NONE });
}

void CollisionChunk3D::_queue_build() {
	if (is_build_queued || !is_inside_tree()) {
		return;
	}
	is_build_queued = true;
	// The deferred calls run before the next physics step.
	callable_mp(this, &CollisionChunk3D::_deferred_build).call_deferred();
}

void CollisionChunk3D::_deferred_build() {
	if (!is_build_queued || !is_inside_tree()) {
		return;
	}

	const bool is_full = dirty;
	dirty = false;
	_follow_parent();
	is_build_queued = false;
	_release_lost_colliders();
	if (is_full) {
		_build_all();
	} else {
		_build_changed();
	}
	is_built = true;
	_update_collider_picking();
	_update_debug_shapes();
	update_gizmos();
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		const PackedStringArray warnings = get_configuration_warnings();
		if (warnings != shown_warnings) {
			shown_warnings = warnings;
			update_configuration_warnings();
		}
	}
#endif // TOOLS_ENABLED

	emit_signal(SNAME("baked"));
}

void CollisionChunk3D::_build_all() {
	HashSet<ObjectID> old_merged;
	old_merged.reserve(merged.size());
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		old_merged.insert(E.key);
	}
	skipped.clear();
	has_old_boxes = false;

	const Vector<Node *> chunks = get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP);
	Walls walls;
	if (enabled && !_is_area_empty() && get_parent()) {
		HashSet<RID> exceptions;
		_find_exceptions(_get_scene_root(), exceptions);
		const Search search = { chunks, exceptions, AABB(size * real_t(-0.5), size), get_global_transform().affine_inverse() };
		_find_walls(get_parent(), search, walls);
	}
	_merge(std::move(walls));

	// In the same step in which the chunk takes over, so no wall is ever missing.
	LocalVector<ObjectID> gone;
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		if (old_merged.has(E.key)) {
			continue;
		}
		StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
		if (body && body->is_inside_tree()) {
			_take_body(body, chunks);
		} else {
			gone.push_back(E.key);
		}
	}
	// A script freed them or took them away when it heard of the new collider of a group. Their boxes have to go too.
	for (const ObjectID &id : gone) {
		merged.erase(id);
		_queue_build();
	}
	for (const ObjectID &id : old_merged) {
		StaticBody3D *body = merged.has(id) ? nullptr : ObjectDB::get_instance<StaticBody3D>(id);
		if (body) {
			_release_body(body);
		}
	}
	_free_unused_bodies();
}

// Only the walls that are still merged count. New ones, a new size and new groups wait for `bake()`.
void CollisionChunk3D::_build_changed() {
	LocalVector<ObjectID> gone;
	for (const KeyValue<ObjectID, Skip> &E : skipped) {
		const StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
		if (!body || !body->is_inside_tree()) {
			gone.push_back(E.key);
		}
	}
	for (const ObjectID &id : gone) {
		skipped.erase(id);
	}

	const Walls old_merged(merged);
	Walls walls(merged);
	if (has_old_boxes) {
		has_old_boxes = false;
		walls.clear();
		for (const KeyValue<ObjectID, Wall> &E : old_merged) {
			StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
			List<uint32_t> owners;
			if (body) {
				body->get_shape_owners(&owners);
			}
			Wall wall;
			const SkipDetail detail = body ? _get_wall(body, owners, E.value.boxes[0].key.group, wall) : SKIP_DETAIL_NO_SHAPE;
			if (detail == SKIP_DETAIL_NONE) {
				walls.insert(E.key, wall);
			} else {
				skipped.insert(E.key, { SKIP_REASON_SHAPE, detail }); // For example scaled to 0.
			}
		}
	}
	_merge(std::move(walls));
	for (const KeyValue<ObjectID, Wall> &E : old_merged) {
		StaticBody3D *body = merged.has(E.key) ? nullptr : ObjectDB::get_instance<StaticBody3D>(E.key);
		if (body) {
			_release_body(body); // Without the lost wall, merging saves nothing.
		}
	}
	_free_unused_bodies();
}

void CollisionChunk3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_to_group(COLLISION_CHUNKS_GROUP);
		} break;

		case NOTIFICATION_ENTER_WORLD: {
			// Also when the viewport gets another world.
			for (ChunkBody &E : bodies) {
				for (ChunkShape &shape : E.shapes) {
					_clear_debug_shape(shape);
				}
				if (E.body.is_valid() && E.collider.is_null()) {
					PhysicsServer3D::get_singleton()->body_set_space(E.body, get_world_3d()->get_space());
				}
			}
			bake();
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			_follow_parent();
			if (Engine::get_singleton()->is_editor_hint()) {
				bake();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_from_group(COLLISION_CHUNKS_GROUP);
			_release_all();
		} break;
	}
}

void CollisionChunk3D::set_collider_groups(const TypedArray<StringName> &p_groups) {
	if (collider_groups == p_groups) {
		return;
	}
	collider_groups = TypedArray<StringName>(p_groups.duplicate());
	// In the game, new groups wait for `bake()`.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
	update_configuration_warnings();
}

TypedArray<StringName> CollisionChunk3D::get_collider_groups() const {
	return TypedArray<StringName>(collider_groups.duplicate());
}

void CollisionChunk3D::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	bake();
	update_gizmos();
}

bool CollisionChunk3D::is_enabled() const {
	return enabled;
}

void CollisionChunk3D::set_size(const Vector3 &p_size) {
	ERR_FAIL_COND_MSG(!p_size.is_finite() || p_size.x < 0 || p_size.y < 0 || p_size.z < 0, "The size of a CollisionChunk3D can't be negative.");
	if (size == p_size) {
		return;
	}
	size = p_size;
	// In the game, a new size waits for `bake()`.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
	update_gizmos();
}

Vector3 CollisionChunk3D::get_size() const {
	return size;
}

void CollisionChunk3D::bake() {
	if (is_inside_tree()) {
		dirty = true;
		_queue_build();
	}
}

TypedArray<StaticBody3D> CollisionChunk3D::get_merged_bodies() const {
	TypedArray<StaticBody3D> merged_bodies;
	if (!enabled) {
		return merged_bodies; // The next build gives the walls back.
	}
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
		if (body) {
			merged_bodies.push_back(body);
		}
	}
	return merged_bodies;
}

int CollisionChunk3D::get_shape_count() const {
	int count = 0;
	for (const ChunkBody &E : bodies) {
		count += E.shapes.size();
	}
	return count;
}

CollisionChunk3D::SkipReason CollisionChunk3D::get_skip_reason(const StaticBody3D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_REASON_OUTSIDE);
	if (merged.has(p_body->get_instance_id())) {
		return SKIP_REASON_NONE;
	}
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->reason : SKIP_REASON_OUTSIDE;
}

CollisionChunk3D::SkipDetail CollisionChunk3D::get_skip_detail(const StaticBody3D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_DETAIL_NONE);
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->detail : SKIP_DETAIL_NONE;
}

TypedArray<StaticBody3D> CollisionChunk3D::get_skipped_bodies() const {
	TypedArray<StaticBody3D> skipped_bodies;
	for (const KeyValue<ObjectID, Skip> &E : skipped) {
		StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(E.key);
		if (body) {
			skipped_bodies.push_back(body);
		}
	}
	return skipped_bodies;
}

Color CollisionChunk3D::get_group_color(int p_index) {
	if (p_index < 0) {
		return Color::hex(0x4ade80ff);
	}
	static constexpr uint32_t colors[] = { 0xc084fcff, 0xfacc15ff, 0x60a5faff, 0xf472b6ff, 0x22d3eeff, 0xf87171ff, 0x2dd4bfff, 0xe5e7ebff };
	return Color::hex(colors[p_index % std_size(colors)]);
}

void CollisionChunk3D::bake_all(SceneTree *p_tree) {
	for (Node *node : p_tree->get_nodes_in_group(COLLISION_CHUNKS_GROUP)) {
		CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(node);
		if (chunk) {
			chunk->bake();
		}
	}
}

int CollisionChunk3D::get_single_shape_count() const {
	int count = 0;
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		count += E.value.boxes.size();
	}
	return count;
}

int CollisionChunk3D::get_group_wall_count(const StringName &p_group) const {
	int count = 0;
	for (const KeyValue<ObjectID, Wall> &E : merged) {
		count += E.value.boxes[0].key.group == p_group ? 1 : 0;
	}
	return count;
}

int CollisionChunk3D::get_group_shape_count(const StringName &p_group) const {
	int count = 0;
	for (const ChunkBody &E : bodies) {
		count += E.key.group == p_group ? E.shapes.size() : 0;
	}
	return count;
}

LocalVector<BoxJoiner3D::Box> CollisionChunk3D::get_group_boxes(const StringName &p_group) const {
	LocalVector<Box> boxes;
	for (const ChunkBody &E : bodies) {
		if (E.key.group != p_group) {
			continue;
		}
		for (const ChunkShape &shape : E.shapes) {
			boxes.push_back({ frame * shape.box.transform, shape.box.size });
		}
	}
	return boxes;
}

LocalVector<Color> CollisionChunk3D::get_group_debug_colors(const StringName &p_group) const {
	LocalVector<Color> colors;
	for (const ChunkBody &E : bodies) {
		if (E.key.group != p_group) {
			continue;
		}
		for (const ChunkShape &shape : E.shapes) {
			if (shape.shape.is_valid()) {
				colors.push_back(shape.shape->get_debug_color());
			}
		}
	}
	return colors;
}

PackedStringArray CollisionChunk3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	if (enabled && is_built && merged.is_empty()) {
		warnings.push_back(RTR("No wall is merged. Move the area over static bodies with box shapes that are below the parent of this node."));
	}
	if (_has_ignored_group()) {
		warnings.push_back(RTR("Collider Groups has an empty, double or reserved name. It is ignored."));
	}
	return warnings;
}

void CollisionChunk3D::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint() || p_property.name != "collider_groups") {
		return;
	}
	// The inspector suggests the global groups of the project.
	Vector<String> names;
	for (const KeyValue<StringName, String> &E : ProjectSettings::get_singleton()->get_global_groups_list()) {
		const String name = E.key;
		if (!name.is_empty() && !name.begins_with("_") && !name.contains_char(',')) {
			names.push_back(name);
		}
	}
	if (!names.is_empty()) {
		names.sort();
		p_property.hint_string = vformat("%d/%d:%s", Variant::STRING_NAME, PROPERTY_HINT_ENUM_SUGGESTION, String(",").join(names));
	}
}

void CollisionChunk3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_collider_groups", "groups"), &CollisionChunk3D::set_collider_groups);
	ClassDB::bind_method(D_METHOD("get_collider_groups"), &CollisionChunk3D::get_collider_groups);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &CollisionChunk3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &CollisionChunk3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &CollisionChunk3D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &CollisionChunk3D::get_size);

	ClassDB::bind_method(D_METHOD("bake"), &CollisionChunk3D::bake);
	ClassDB::bind_method(D_METHOD("get_merged_bodies"), &CollisionChunk3D::get_merged_bodies);
	ClassDB::bind_method(D_METHOD("get_shape_count"), &CollisionChunk3D::get_shape_count);
	ClassDB::bind_method(D_METHOD("get_skip_reason", "body"), &CollisionChunk3D::get_skip_reason);
	ClassDB::bind_method(D_METHOD("get_skipped_bodies"), &CollisionChunk3D::get_skipped_bodies);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "size", PROPERTY_HINT_NONE, "suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "collider_groups", PROPERTY_HINT_ARRAY_TYPE, "StringName"), "set_collider_groups", "get_collider_groups");

	ADD_SIGNAL(MethodInfo("baked"));

	BIND_ENUM_CONSTANT(SKIP_REASON_NONE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OUTSIDE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OTHER_CHUNK);
	BIND_ENUM_CONSTANT(SKIP_REASON_TAGGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SHAPE);
	BIND_ENUM_CONSTANT(SKIP_REASON_DISABLED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SURFACE_VELOCITY);
	BIND_ENUM_CONSTANT(SKIP_REASON_CHANGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_NO_GAIN);
	BIND_ENUM_CONSTANT(SKIP_REASON_GROUP);
}

CollisionChunk3D::CollisionChunk3D() {
	body_hook = callable_mp(this, &CollisionChunk3D::_on_body_changed);
	set_notify_transform(true);
	PhysicsServer3D::get_singleton()->connect("_debug_changed", callable_mp(this, &CollisionChunk3D::_update_debug_shapes));
}
