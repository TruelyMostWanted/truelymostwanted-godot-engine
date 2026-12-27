/**************************************************************************/
/*  test_collision_chunk_3d.cpp                                           */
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

TEST_FORCE_LINK(test_collision_chunk_3d)

#ifndef PHYSICS_3D_DISABLED

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "scene/3d/physics/animatable_body_3d.h"
#include "scene/3d/physics/area_3d.h"
#include "scene/3d/physics/character_body_3d.h"
#include "scene/3d/physics/collision_chunk_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/joints/pin_joint_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/physics_material.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"

namespace TestCollisionChunk3D {

static int baked_calls = 0;

static void _on_baked() {
	baked_calls++;
}

static void _on_bound(int p_value) {
}

// Hits and physics parameters need a real physics server.
static bool _has_physics() {
	if (Object::cast_to<PhysicsServer3DDummy>(PhysicsServer3D::get_singleton())) {
		MESSAGE("Not tested: this build has no 3D physics server.");
		return false;
	}
	return true;
}

// Runs the queued builds as before a physics step.
static void _flush() {
	SceneTree::get_singleton()->flush_transform_notifications();
	MessageQueue::get_singleton()->flush();
}

static CollisionShape3D *_add_box(CollisionObject3D *p_parent, const Vector3 &p_position) {
	Ref<BoxShape3D> shape;
	shape.instantiate();
	CollisionShape3D *box = memnew(CollisionShape3D);
	box->set_shape(shape);
	box->set_position(p_position);
	p_parent->add_child(box);
	return box;
}

// A cube of 1 m.
static StaticBody3D *_add_wall(Node *p_parent, const Vector3 &p_position) {
	StaticBody3D *wall = memnew(StaticBody3D);
	_add_box(wall, Vector3());
	wall->set_position(p_position);
	p_parent->add_child(wall);
	return wall;
}

static CollisionChunk3D *_add_chunk(Node *p_parent, const Vector3 &p_position, const Vector3 &p_size) {
	CollisionChunk3D *chunk = memnew(CollisionChunk3D);
	chunk->set_position(p_position);
	chunk->set_size(p_size);
	p_parent->add_child(chunk);
	return chunk;
}

static Node3D *_add_level() {
	Node3D *level = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(level);
	return level;
}

// A step hands changed shapes over to the space.
static void _step() {
	SceneTree::get_singleton()->flush_transform_notifications();
	PhysicsServer3D::get_singleton()->flush_queries(); // As in the main loop. Otherwise moving bodies report the last step twice.
	PhysicsServer3D::get_singleton()->step(0.01);
}

// The body at a point, without a collider if nothing is there.
static PS3DT::ShapeResult _get_hit(const Vector3 &p_point, bool p_areas = false) {
	_step();
	PS3DT::PointParameters parameters;
	parameters.position = p_point;
	parameters.collide_with_bodies = !p_areas;
	parameters.collide_with_areas = p_areas;
	PS3DT::ShapeResult result;
	SceneTree::get_singleton()->get_root()->get_world_3d()->get_direct_space_state()->intersect_point(parameters, &result, 1);
	return result;
}

static Object *_get_collider(const Vector3 &p_point, bool p_areas = false) {
	return _get_hit(p_point, p_areas).get_collider();
}

// Which points along X are solid, one character per point.
// A point exactly on the seam of two single walls is in neither of them, so no point may be there.
static String _get_solid_points(const Vector3 &p_from, int p_count, real_t p_step = 0.3) {
	String solid;
	for (int i = 0; i < p_count; i++) {
		solid += _get_collider(p_from + Vector3(i * p_step, 0, 0)) ? "#" : ".";
	}
	return solid;
}

TEST_CASE("[SceneTree][CollisionChunk3D] Properties of the node") {
	CollisionChunk3D *chunk = memnew(CollisionChunk3D);
	CHECK(chunk->is_enabled());
	CHECK(chunk->get_size() == Vector3(20, 20, 20));
	CHECK(chunk->get_collider_groups().is_empty());

	TypedArray<StringName> groups;
	groups.push_back(StringName("wood"));
	chunk->set_collider_groups(groups);
	groups.push_back(StringName("stone"));
	CHECK(chunk->get_collider_groups().size() == 1);
	chunk->get_collider_groups().push_back(StringName("stone"));
	CHECK_MESSAGE(chunk->get_collider_groups().size() == 1, "The returned list is a copy.");

	chunk->set_size(Vector3(6, 3, 2));
	ERR_PRINT_OFF;
	chunk->set_size(Vector3(-1, 3, 2));
	CHECK(chunk->get_size() == Vector3(6, 3, 2));
	chunk->set_size(Vector3(6, 3, -1));
	CHECK(chunk->get_size() == Vector3(6, 3, 2));
	CHECK(chunk->get_skip_reason(nullptr) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	ERR_PRINT_ON;

	chunk->bake(); // Outside the tree it does nothing.
	CHECK(chunk->get_skipped_bodies().is_empty());
	CHECK(chunk->get_merged_bodies().is_empty());
	CHECK(chunk->get_shape_count() == 0);

	memdelete(chunk);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-4 Walls of different kinds do not mix and keep their values") {
	if (!_has_physics()) {
		return;
	}

	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	Node3D *level = _add_level();
	Ref<PhysicsMaterial> ice;
	ice.instantiate();
	ice->set_friction(0.1);
	ice->set_rough(true);
	Ref<PhysicsMaterial> rubber;
	rubber.instantiate();
	rubber->set_bounce(0.75);
	// Rows of three walls, all touching. The first one has the default values.
	const int row_count = 9;
	for (int row = 0; row < row_count; row++) {
		for (int i = 0; i < 3; i++) {
			StaticBody3D *wall = _add_wall(level, Vector3(i, 0, row));
			const Ref<Shape3D> shape = Object::cast_to<CollisionShape3D>(wall->get_child(0))->get_shape();
			switch (row) {
				case 1: {
					wall->set_collision_layer(6);
				} break;
				case 2: {
					wall->set_collision_mask(5);
				} break;
				case 3: {
					wall->set_collision_priority(2.0);
				} break;
				case 4: {
					wall->set_physics_material_override(ice);
				} break;
				case 5: {
					wall->set_physics_material_override(rubber);
				} break;
				case 6: {
					shape->set_margin(0.125);
				} break;
				case 7: {
					shape->set_custom_solver_bias(0.5);
				} break;
				case 8: {
					wall->set_ray_pickable(false);
				} break;
			}
		}
	}

	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(40, 40, 40));
	_flush();
	CHECK(chunk->get_merged_bodies().size() == row_count * 3);
	CHECK(chunk->get_shape_count() == row_count);

	HashSet<RID> rows;
	for (int row = 0; row < row_count; row++) {
		const PS3DT::ShapeResult hit = _get_hit(Vector3(0.1, 0.1, row + 0.1));
		REQUIRE(hit.get_collider() == chunk);
		CHECK(_get_hit(Vector3(2.1, 0.1, row + 0.1)).rid == hit.rid);
		CHECK(ps->body_get_shape_count(hit.rid) == 1);
		CHECK(ps->body_get_collision_layer(hit.rid) == (row == 1 ? 6u : 1u));
		CHECK(ps->body_get_collision_mask(hit.rid) == (row == 2 ? 5u : 1u));
		CHECK(ps->body_get_collision_priority(hit.rid) == doctest::Approx(row == 3 ? 2.0 : 1.0));
		CHECK(double(ps->body_get_param(hit.rid, PS3DE::BODY_PARAM_FRICTION)) == doctest::Approx(row == 4 ? -0.1 : 1.0));
		CHECK(double(ps->body_get_param(hit.rid, PS3DE::BODY_PARAM_BOUNCE)) == doctest::Approx(row == 5 ? 0.75 : 0.0));
		CHECK(ps->shape_get_custom_solver_bias(ps->body_get_shape(hit.rid, 0)) == doctest::Approx(row == 7 ? 0.5 : 0.0));
		rows.insert(hit.rid);
	}
	CHECK_MESSAGE(rows.size() == row_count, "Every kind has a body of its own.");

	memdelete(level);
}

// A chunk over walls that all fit. The changed one has to stay single, the others are merged.
struct SkipLevel {
	Node3D *level = nullptr;
	StaticBody3D *left = nullptr;
	StaticBody3D *wall = nullptr;
	StaticBody3D *right = nullptr;
	CollisionShape3D *box = nullptr;
	CollisionChunk3D *chunk = nullptr;

	CollisionChunk3D::SkipReason bake() {
		chunk->bake();
		_flush();
		CHECK(chunk->get_skip_reason(left) == CollisionChunk3D::SKIP_REASON_NONE);
		CHECK(chunk->get_skip_reason(right) == CollisionChunk3D::SKIP_REASON_NONE);
		const CollisionChunk3D::SkipReason reason = chunk->get_skip_reason(wall);
		CHECK(wall->is_chunk_resting() == (reason == CollisionChunk3D::SKIP_REASON_NONE));
		CHECK(chunk->get_skipped_bodies().size() == (reason == CollisionChunk3D::SKIP_REASON_NONE ? 0 : 1));
		return reason;
	}

	CollisionChunk3D::SkipDetail detail() const {
		return chunk->get_skip_detail(wall);
	}

	SkipLevel() {
		level = _add_level();
		left = _add_wall(level, Vector3(-2, 0, 0));
		_add_box(left, Vector3(1, 0, 0));
		wall = _add_wall(level, Vector3());
		box = Object::cast_to<CollisionShape3D>(wall->get_child(0));
		right = _add_wall(level, Vector3(1, 0, 0));
		_add_box(right, Vector3(1, 0, 0));
		chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
	}

	~SkipLevel() {
		memdelete(level);
	}
};

// Does nothing, it is only there.
class WallScript final : public Script {
public:
	bool can_instantiate() const override { return false; }
	Ref<Script> get_base_script() const override { return Ref<Script>(); }
	StringName get_global_name() const override { return StringName(); }
	bool inherits_script(const Ref<Script> &p_script) const override { return false; }
	StringName get_instance_base_type() const override { return SNAME("Node"); }
	ScriptInstance *instance_create(Object *p_this) override { return nullptr; }
	bool has_source_code() const override { return false; }
	String get_source_code() const override { return String(); }
	void set_source_code(const String &p_code) override {}
	Error reload(bool p_keep_state = false) override { return OK; }
#ifdef TOOLS_ENABLED
	StringName get_doc_class_name() const override { return StringName(); }
	Vector<DocData::ClassDoc> get_documentation() const override { return Vector<DocData::ClassDoc>(); }
	String get_class_icon_path() const override { return String(); }
#endif // TOOLS_ENABLED
	bool has_method(const StringName &p_method) const override { return false; }
	MethodInfo get_method_info(const StringName &p_method) const override { return MethodInfo(); }
	bool is_tool() const override { return false; }
	bool is_script_valid() const override { return true; }
	bool is_abstract() const override { return false; }
	ScriptLanguage *get_language() const override { return nullptr; }
	bool has_script_signal(const StringName &p_signal) const override { return false; }
	void get_script_signal_list(List<MethodInfo> *r_signals) const override {}
	bool get_property_default_value(const StringName &p_property, Variant &r_value) const override { return false; }
	void get_script_method_list(List<MethodInfo> *r_list) const override {}
	void get_script_property_list(List<PropertyInfo> *r_list) const override {}
	const Variant get_rpc_config() const override { return Variant(); }
};

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-5 A wall that a script may know stays single") {
	SkipLevel test;
	CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_NONE);

	SUBCASE("Script") {
		Ref<WallScript> script;
		script.instantiate();
		test.wall->set_script_instance(memnew(PlaceHolderScriptInstance(nullptr, script, test.wall)));
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_SCRIPT);
		test.wall->set_script_instance(nullptr);
		test.box->set_script_instance(memnew(PlaceHolderScriptInstance(nullptr, script, test.box)));
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED, "Also at a shape.");
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_SCRIPT);
	}

	SUBCASE("Metadata") {
		test.wall->set_meta("_edit_lock_", true);
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "Metadata of the editor does not count.");
		test.wall->set_meta("damage", 3);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_METADATA);
		test.wall->remove_meta("damage");
		test.box->set_meta("damage", 3);
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED, "Also at a shape.");
	}

	SUBCASE("Node tag") {
		test.wall->set_node_tags(1);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_NODE_TAG);
		test.wall->set_node_tags(0);
		test.box->set_node_tags(4);
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED, "Also at a shape.");
	}

	SUBCASE("Connected signal") {
		test.wall->connect("renamed", callable_mp_static(&_on_baked));
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "Connections of the engine do not count.");
		test.wall->connect("renamed", callable_mp_static(&_on_bound).bind(1));
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "Also not with a bound value.");
		const Callable script_callable = Callable(test.level, "set_visible").bind(true);
		test.wall->connect("visibility_changed", script_callable);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_SIGNAL);
		test.wall->disconnect("visibility_changed", script_callable);
		test.box->connect("visibility_changed", script_callable);
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED, "Also at a shape.");
	}

	SUBCASE("Shape in a group") {
		test.box->add_to_group("_engine");
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "Groups of the engine do not count.");
		test.box->add_to_group("wood");
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_SHAPE_IN_GROUP);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-6 A wall with a collision exception stays single, whoever asked for it") {
	if (!_has_physics()) {
		return;
	}

	SkipLevel test;
	// Outside the level, the exception still counts.
	Node3D *other_level = _add_level();
	StaticBody3D *other = _add_wall(other_level, Vector3(50, 0, 0));

	SUBCASE("The wall asked") {
		test.wall->add_collision_exception_with(other);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_EXCEPTION);
		test.wall->remove_collision_exception_with(other);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_NONE);
	}

	SUBCASE("The other body asked") {
		other->add_collision_exception_with(test.wall);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_EXCEPTION);
	}

	SUBCASE("A joint") {
		RigidBody3D *door = memnew(RigidBody3D);
		_add_box(door, Vector3());
		door->set_position(Vector3(0, 0, 3));
		other_level->add_child(door);
		PinJoint3D *joint = memnew(PinJoint3D);
		other_level->add_child(joint);
		joint->set_node_a(joint->get_path_to(test.wall));
		joint->set_node_b(joint->get_path_to(door));
		_flush();
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_EXCEPTION);
		joint->set_exclude_nodes_from_collision(false);
		_flush();
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "The joint alone is no reason.");
	}

	memdelete(other_level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-7 Other shapes, conveyor belts and switched-off shapes stay single") {
	SkipLevel test;

	SUBCASE("Not a box") {
		Ref<SphereShape3D> sphere;
		sphere.instantiate();
		test.box->set_shape(sphere);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_NO_BOX);
	}

	SUBCASE("A box and another shape") {
		Ref<SphereShape3D> sphere;
		sphere.instantiate();
		_add_box(test.wall, Vector3())->set_shape(sphere);
		CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE, "A wall is merged as a whole or not at all.");
	}

	SUBCASE("No shape") {
		test.box->set_shape(Ref<Shape3D>());
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_NO_SHAPE);
	}

	SUBCASE("Skewed") {
		test.wall->set_transform(Transform3D(Basis(Vector3(1, 0, 0), Vector3(0.5, 1, 0), Vector3(0, 0, 1)), Vector3()));
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_BROKEN);
	}

	SUBCASE("Flat") {
		Ref<BoxShape3D> flat;
		flat.instantiate();
		flat->set_size(Vector3(1, 0, 1));
		test.box->set_shape(flat);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE);
		CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_BROKEN);
	}

	SUBCASE("Switched-off shape") {
		test.box->set_disabled(true);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_DISABLED);
		test.box->set_disabled(false);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_NONE);
	}

	SUBCASE("Body taken out of the physics by its process mode") {
		test.wall->set_process_mode(Node::PROCESS_MODE_DISABLED);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_DISABLED);
		test.wall->set_disable_mode(CollisionObject3D::DISABLE_MODE_KEEP_ACTIVE);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_NONE);
	}

	SUBCASE("Conveyor belt") {
		test.wall->set_constant_linear_velocity(Vector3(1, 0, 0));
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SURFACE_VELOCITY);
		test.wall->set_constant_linear_velocity(Vector3());
		test.wall->set_constant_angular_velocity(Vector3(0, 1, 0));
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SURFACE_VELOCITY);
	}

	SUBCASE("The first reason in the order of the enum counts") {
		test.wall->set_constant_linear_velocity(Vector3(1, 0, 0));
		test.box->set_disabled(true);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_DISABLED);
		Ref<SphereShape3D> sphere;
		sphere.instantiate();
		test.box->set_shape(sphere);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_SHAPE);
		test.wall->set_meta("damage", 3);
		CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-8 Areas and moving bodies are never touched") {
	if (!_has_physics()) {
		return;
	}

	Node3D *level = _add_level();
	_add_wall(level, Vector3(0, 0, 0));
	_add_wall(level, Vector3(1, 0, 0));
	Area3D *area = memnew(Area3D);
	RigidBody3D *crate = memnew(RigidBody3D);
	CharacterBody3D *player = memnew(CharacterBody3D);
	AnimatableBody3D *lift = memnew(AnimatableBody3D);
	CollisionObject3D *others[] = { area, crate, player, lift };
	for (int i = 0; i < 4; i++) {
		_add_box(others[i], Vector3());
		others[i]->set_position(Vector3(i * 3, 0, 3));
		level->add_child(others[i]);
	}
	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(30, 30, 30));
	chunk->connect("baked", callable_mp_static(&_on_baked));
	baked_calls = 0;
	_flush();
	CHECK(baked_calls == 1);
	CHECK(chunk->get_merged_bodies().size() == 2);
	CHECK(chunk->get_skipped_bodies().is_empty());
	CHECK(chunk->get_skip_reason(lift) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	for (const CollisionObject3D *other : others) {
		CHECK_FALSE(other->has_chunk_hook());
		CHECK_FALSE(other->is_shape_owner_disabled(0));
	}
	CHECK(_get_collider(Vector3(0.1, 0.1, 3.1), true) == area);
	CHECK(_get_collider(Vector3(3.1, 0.1, 3.1)) == crate);
	CHECK(_get_collider(Vector3(6.1, 0.1, 3.1)) == player);
	CHECK(_get_collider(Vector3(9.1, 0.1, 3.1)) == lift);

	area->set_position(Vector3(0, 0, 6));
	player->set_position(Vector3(6, 0, 6));
	_flush();
	CHECK_MESSAGE(baked_calls == 1, "They are free to move.");
	CHECK(_get_collider(Vector3(0.1, 0.1, 6.1), true) == area);
	CHECK(_get_collider(Vector3(6.1, 0.1, 6.1)) == player);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-9 Only static bodies below the parent of the chunk belong to it") {
	Node3D *level = _add_level();
	Node3D *walls = memnew(Node3D);
	level->add_child(walls);
	StaticBody3D *first = _add_wall(walls, Vector3(0, 0, 0));
	StaticBody3D *second = _add_wall(walls, Vector3(1, 0, 0));
	Node3D *other_level = _add_level();
	StaticBody3D *foreign = _add_wall(other_level, Vector3(0, 0, 0));

	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(10, 10, 10));
	CHECK_MESSAGE(chunk->get_skip_reason(first) == CollisionChunk3D::SKIP_REASON_OUTSIDE, "Nothing is merged before the first build.");
	_flush();
	CHECK(chunk->get_skip_reason(first) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(second) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(foreign) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	CHECK(chunk->get_skipped_bodies().is_empty());

	memdelete(level);
	memdelete(other_level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-9 The center of the box around the shapes decides, also in a turned area") {
	Node3D *level = _add_level();
	CollisionChunk3D *chunk = _add_chunk(level, Vector3(10, 0, 0), Vector3(10, 2, 2));
	chunk->set_rotation(Vector3(0, 0, Math::PI * 0.5));
	chunk->set_scale(Vector3(2, 1, 1));

	// The area now reaches from (9, -10, -1) to (11, 10, 1).
	StaticBody3D *inside_a = _add_wall(level, Vector3(10, 8.7, 0));
	StaticBody3D *inside_b = _add_wall(level, Vector3(10, 9.7, 0));
	StaticBody3D *beside = _add_wall(level, Vector3(13, 0, 0));
	StaticBody3D *above = _add_wall(level, Vector3(10, 10.3, 0));
	// The position is in the area, the shape is not.
	StaticBody3D *shifted = memnew(StaticBody3D);
	_add_box(shifted, Vector3(4, 0, 0));
	shifted->set_position(Vector3(10, 0, 0));
	level->add_child(shifted);

	_flush();
	CHECK(chunk->get_skip_reason(inside_a) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(inside_b) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(beside) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	CHECK_MESSAGE(chunk->get_skip_reason(above) == CollisionChunk3D::SKIP_REASON_OUTSIDE, "A wall is never cut.");
	CHECK(chunk->get_skip_reason(shifted) == CollisionChunk3D::SKIP_REASON_OUTSIDE);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-9 A wall in two areas belongs to the first chunk in the tree") {
	Node3D *level = _add_level();
	CollisionChunk3D *first = _add_chunk(level, Vector3(0, 0, 0), Vector3(10, 10, 10));
	CollisionChunk3D *second = _add_chunk(level, Vector3(5, 0, 0), Vector3(10, 10, 10));
	StaticBody3D *shared_a = _add_wall(level, Vector3(1, 0, 0));
	StaticBody3D *shared_b = _add_wall(level, Vector3(2, 0, 0));
	StaticBody3D *right_a = _add_wall(level, Vector3(6.5, 0, 0));
	StaticBody3D *right_b = _add_wall(level, Vector3(7.5, 0, 0));

	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(first->get_skip_reason(shared_b) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(second->get_skip_reason(shared_a) == CollisionChunk3D::SKIP_REASON_OTHER_CHUNK);
	CHECK(second->get_skip_reason(shared_b) == CollisionChunk3D::SKIP_REASON_OTHER_CHUNK);
	CHECK(first->get_skip_reason(right_a) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	CHECK(second->get_skip_reason(right_a) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(second->get_skip_reason(right_b) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(second->get_skipped_bodies().size() == 2);

	// The order of the tree decides, not the order of the builds.
	level->move_child(second, 0);
	first->bake();
	second->bake();
	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk3D::SKIP_REASON_OTHER_CHUNK);
	CHECK(second->get_skip_reason(shared_a) == CollisionChunk3D::SKIP_REASON_NONE);

	// A chunk that is switched off takes no wall.
	second->set_enabled(false);
	first->bake();
	_flush();
	CHECK(first->get_skip_reason(shared_a) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(second->get_skipped_bodies().is_empty());

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-10 No wall is missing at the start and when another chunk takes over") {
	if (!_has_physics()) {
		return;
	}

	Node3D *level = _add_level();
	for (int i = 0; i < 4; i++) {
		_add_wall(level, Vector3(i, 0, 0));
	}
	const Vector3 from(-0.75, 0.1, 0.1); // Never on a seam or an end of the walls.
	const String before = _get_solid_points(from, 17);
	CHECK(before.contains("#"));
	CHECK(before.contains("."));

	CollisionChunk3D *late = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
	CHECK_MESSAGE(_get_solid_points(from, 17) == before, "The single walls are solid until the build.");
	_flush();
	CHECK(late->get_merged_bodies().size() == 4);
	CHECK(_get_solid_points(from, 17) == before);

	CollisionChunk3D *early = _add_chunk(level, Vector3(), Vector3(3, 3, 3));
	level->move_child(early, 0);
	CHECK(_get_solid_points(from, 17) == before);
	_flush();
	CHECK(early->get_merged_bodies().size() == 2);
	CHECK(late->get_merged_bodies().size() == 2);
	CHECK(late->get_skipped_bodies().size() == 2);
	CHECK(_get_solid_points(from, 17) == before);
	CHECK(_get_collider(Vector3(0.1, 0.1, 0.1)) == early);
	CHECK(_get_collider(Vector3(3.1, 0.1, 0.1)) == late);

	memdelete(early);
	CHECK(_get_solid_points(from, 17) == before);

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-14 Switched off or deleted, every wall has its own collider again") {
	if (!_has_physics()) {
		return;
	}

	Node3D *level = _add_level();
	Vector<StaticBody3D *> walls;
	for (int i = 0; i < 5; i++) {
		walls.push_back(_add_wall(level, Vector3(i, 0, 0)));
	}
	const Vector3 from(-0.75, 0.1, 0.1); // Never on a seam or an end of the walls.
	const Vector3 middle(2.1, 0.1, 0.1);
	const String before = _get_solid_points(from, 20);

	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
	_flush();
	CHECK(chunk->get_merged_bodies().size() == 5);
	CHECK(chunk->get_shape_count() == 1);
	CHECK(_get_collider(middle) == chunk);
	CHECK(_get_solid_points(from, 20) == before);
	for (const StaticBody3D *wall : walls) {
		CHECK(wall->is_chunk_resting());
		CHECK_FALSE(wall->is_shape_owner_disabled(0));
	}

	SUBCASE("Switched off and on") {
		chunk->set_enabled(false);
		CHECK_MESSAGE(chunk->get_merged_bodies().is_empty(), "The list is empty at once.");
		CHECK_MESSAGE(_get_solid_points(from, 20) == before, "Nothing is missing before the build.");
		_flush();
		CHECK(chunk->get_shape_count() == 0);
		CHECK(_get_solid_points(from, 20) == before);
		CHECK(_get_collider(middle) == walls[2]);

		chunk->set_enabled(true);
		_flush();
		CHECK(chunk->get_shape_count() == 1);
		CHECK(_get_collider(middle) == chunk);
	}

	SUBCASE("Deleted") {
		memdelete(chunk);
		CHECK(_get_solid_points(from, 20) == before);
		CHECK(_get_collider(middle) == walls[2]);
		CHECK_FALSE(walls[2]->has_chunk_hook());
	}

	SUBCASE("Taken out of the tree and put back") {
		level->remove_child(chunk);
		CHECK(chunk->get_merged_bodies().is_empty());
		CHECK(_get_collider(middle) == walls[2]);
		level->add_child(chunk);
		_flush();
		CHECK(_get_collider(middle) == chunk);
	}

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-15 Clicks hit merged walls as before, hidden ones let them through") {
	if (!_has_physics()) {
		return;
	}

	Node3D *level = _add_level();
	Vector<StaticBody3D *> walls;
	for (int i = 0; i < 4; i++) {
		walls.push_back(_add_wall(level, Vector3(i, 0, 0)));
	}
	const auto pick = [](real_t p_x) {
		_step();
		PS3DT::RayParameters parameters;
		parameters.from = Vector3(p_x, 5, 0.1);
		parameters.to = Vector3(p_x, -5, 0.1);
		parameters.pick_ray = true;
		PS3DT::RayResult result;
		return SceneTree::get_singleton()->get_root()->get_world_3d()->get_direct_space_state()->intersect_ray(parameters, result);
	};
	walls[2]->set_visible(false);
	walls[3]->set_ray_pickable(false);
	CHECK(pick(0.1));
	CHECK_FALSE(pick(2.1));
	CHECK_FALSE(pick(3.1));

	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
	_flush();
	CHECK(chunk->get_merged_bodies().size() == 4);
	CHECK(chunk->get_shape_count() == 2);
	CHECK(pick(0.1));
	CHECK(pick(1.1));
	CHECK_FALSE(pick(2.1));
	CHECK_FALSE(pick(3.1));
	CHECK_MESSAGE(_get_collider(Vector3(2.1, 0.1, 0.1)) == chunk, "Hidden walls are solid.");

	// Showing a wall only changes its kind.
	walls[2]->set_visible(true);
	_flush();
	CHECK(chunk->get_skip_reason(walls[2]) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(pick(2.1));

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-18 The chunk tells its shapes and which walls stayed out") {
	Node3D *level = _add_level();
	for (int x = 0; x < 6; x++) {
		for (int z = 0; z < 4; z++) {
			_add_wall(level, Vector3(x, 0, z));
		}
	}
	StaticBody3D *tagged = _add_wall(level, Vector3(0, 3, 0));
	tagged->set_meta("damage", 3);
	StaticBody3D *lonely = _add_wall(level, Vector3(0, 6, 0));
	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(30, 30, 30));
	CHECK(chunk->get_merged_bodies().is_empty());

	_flush();
	CHECK(chunk->get_merged_bodies().size() == 24);
	CHECK(chunk->get_shape_count() == 1);
	const TypedArray<StaticBody3D> skipped = chunk->get_skipped_bodies();
	CHECK(skipped.size() == 2);
	CHECK(skipped.has(tagged));
	CHECK(skipped.has(lonely));
	CHECK(chunk->get_skip_reason(tagged) == CollisionChunk3D::SKIP_REASON_TAGGED);
	CHECK(chunk->get_skip_reason(lonely) == CollisionChunk3D::SKIP_REASON_NO_GAIN);

	memdelete(tagged);
	CHECK_MESSAGE(chunk->get_skipped_bodies().size() == 1, "Freed bodies are not in the list.");

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-19 An empty area is no error, and the chunk warns when no wall is merged") {
	Node3D *level = _add_level();
	StaticBody3D *wall = _add_wall(level, Vector3(0, 0, 0));
	_add_wall(level, Vector3(1, 0, 0));
	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(10, 0, 10));
	chunk->connect("baked", callable_mp_static(&_on_baked));
	baked_calls = 0;
	CHECK_MESSAGE(chunk->get_configuration_warnings().is_empty(), "Nothing is known before the first build.");

	_flush();
	CHECK_MESSAGE(baked_calls == 1, "The signal also comes when nothing was merged.");
	CHECK(chunk->get_skip_reason(wall) == CollisionChunk3D::SKIP_REASON_OUTSIDE);
	CHECK(chunk->get_skipped_bodies().is_empty());
	REQUIRE(chunk->get_configuration_warnings().size() == 1);
	CHECK(chunk->get_configuration_warnings()[0].begins_with("No wall is merged."));

	chunk->set_enabled(false);
	_flush();
	CHECK_MESSAGE(chunk->get_configuration_warnings().is_empty(), "Switched off, that is no surprise.");
	chunk->set_enabled(true);
	chunk->set_size(Vector3(10, 10, 10));
	chunk->set_position(Vector3(50, 50, 50));
	chunk->bake();
	_flush();
	CHECK(chunk->get_skipped_bodies().is_empty());
	CHECK(chunk->get_configuration_warnings().size() == 1);

	chunk->set_position(Vector3());
	chunk->bake();
	_flush();
	CHECK(chunk->get_skip_reason(wall) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_configuration_warnings().is_empty());

	memdelete(level);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-20 A wall that cannot be joined with another one stays single") {
	Node3D *level = _add_level();
	StaticBody3D *left = _add_wall(level, Vector3(-5, 0, 0));
	StaticBody3D *right = _add_wall(level, Vector3(5, 0, 0));
	StaticBody3D *lonely = _add_wall(level, Vector3(-4, 0, 0));
	lonely->set_collision_layer(2);
	CollisionChunk3D *chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));

	_flush();
	CHECK(chunk->get_skip_reason(left) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_skip_reason(right) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_skip_reason(lonely) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_shape_count() == 0);
	CHECK(chunk->get_merged_bodies().is_empty());
	CHECK_FALSE(left->has_chunk_hook());

	// A neighbor is a gain only for the walls it can be joined with.
	_add_wall(level, Vector3(-6, 0, 0));
	chunk->bake();
	_flush();
	CHECK(chunk->get_skip_reason(left) == CollisionChunk3D::SKIP_REASON_NONE);
	CHECK(chunk->get_skip_reason(right) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_skip_reason(lonely) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(chunk->get_shape_count() == 1);

	memdelete(level);
}

// Five walls in a row, all merged.
struct ChangeLevel {
	Node3D *level = nullptr;
	StaticBody3D *walls[5] = {};
	CollisionChunk3D *chunk = nullptr;

	// Returns the hit object at the place of a wall.
	Object *hit(int p_wall) const {
		SceneTree::get_singleton()->flush_transform_notifications();
		return _get_collider(level->to_global(Vector3(p_wall + 0.1, 0.1, 0.1)));
	}

	int count_reason(CollisionChunk3D::SkipReason p_reason) const {
		int count = 0;
		for (const Variant &body : chunk->get_skipped_bodies()) {
			count += chunk->get_skip_reason(Object::cast_to<StaticBody3D>(body)) == p_reason ? 1 : 0;
		}
		return count;
	}

	ChangeLevel() {
		level = _add_level();
		for (int i = 0; i < 5; i++) {
			walls[i] = _add_wall(level, Vector3(i, 0, 0));
		}
		chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
		_flush();
		CHECK(chunk->get_shape_count() == 1);
		chunk->connect("baked", callable_mp_static(&_on_baked));
		baked_calls = 0;
	}

	~ChangeLevel() {
		memdelete(level);
	}
};

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-11 A wall that changes gets its own collider back and leaves nothing behind") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;

	SUBCASE("Moved") {
		test.walls[2]->set_position(Vector3(2, 5, 0));
		CHECK_MESSAGE(_get_collider(Vector3(2.1, 5.1, 0.1)) == test.walls[2], "It is solid at once, before the build.");
		_flush();
		CHECK(baked_calls == 1);
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.hit(3) == test.chunk);
		CHECK(test.chunk->get_shape_count() == 2);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
		CHECK(test.chunk->get_skip_reason(test.walls[2]) == CollisionChunk3D::SKIP_REASON_CHANGED);
	}

	SUBCASE("Other layer") {
		test.walls[4]->set_collision_layer(2);
		CHECK_FALSE(test.walls[4]->is_chunk_resting());
		_flush();
		CHECK(test.hit(4) == test.walls[4]);
		CHECK(test.hit(3) == test.chunk);
		CHECK(test.count_reason(CollisionChunk3D::SKIP_REASON_CHANGED) == 1);
	}

	SUBCASE("Larger box") {
		const Ref<BoxShape3D> box = Object::cast_to<CollisionShape3D>(test.walls[4]->get_child(0))->get_shape();
		box->set_size(Vector3(1, 5, 1));
		_flush();
		CHECK(_get_collider(Vector3(4.1, 2.1, 0.1)) == test.walls[4]);
		CHECK(test.hit(3) == test.chunk);
	}

	SUBCASE("Switched off shape") {
		Object::cast_to<CollisionShape3D>(test.walls[0]->get_child(0))->set_disabled(true);
		_flush();
		CHECK(test.hit(0) == nullptr);
		CHECK(test.hit(1) == test.chunk);
	}

	SUBCASE("Deleted") {
		memdelete(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == nullptr);
		CHECK(test.hit(1) == test.chunk);
		CHECK(test.chunk->get_merged_bodies().size() == 4);
		CHECK_MESSAGE(test.chunk->get_skipped_bodies().is_empty(), "Freed bodies are not in the list.");
	}

	SUBCASE("Taken out of the tree and put back") {
		test.level->remove_child(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == nullptr);
		test.level->add_child(test.walls[2]);
		_flush();
		CHECK(test.hit(2) == test.walls[2]);
		CHECK(baked_calls == 1);
	}

	SUBCASE("Without a neighbor, the walls left are single again") {
		memdelete(test.walls[0]);
		memdelete(test.walls[4]);
		test.walls[2]->set_collision_mask(3);
		_flush();
		CHECK_MESSAGE(baked_calls == 1, "Several walls in one frame cause one build.");
		CHECK(test.chunk->get_shape_count() == 0);
		CHECK(test.count_reason(CollisionChunk3D::SKIP_REASON_NO_GAIN) == 2);
		CHECK(test.hit(1) == test.walls[1]);
		CHECK(test.hit(2) == test.walls[2]);
		CHECK(test.hit(3) == test.walls[3]);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-12 A wall that moves in every frame causes one build") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	for (int i = 1; i <= 10; i++) {
		test.walls[4]->set_position(Vector3(4, i * 0.2, 0));
		_flush();
		CHECK(_get_collider(Vector3(4.1, i * 0.2 + 0.1, 0.1)) == test.walls[4]);
	}
	CHECK(baked_calls == 1);
	CHECK(test.chunk->get_merged_bodies().size() == 4);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-12 A level that moves as a whole builds nothing again") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	for (int i = 1; i <= 10; i++) {
		test.level->set_position(Vector3(i * 12.34, i * -7.3, i));
		test.level->set_rotation(Vector3(0, i * 0.37, 0.2));
		_flush();
		CHECK(test.hit(0) == test.chunk);
		CHECK(test.hit(4) == test.chunk);
	}
	CHECK(baked_calls == 0);
	CHECK(test.chunk->get_merged_bodies().size() == 5);

	// One wall moves in the same frame as the level.
	test.level->set_position(Vector3(10, 10, 10));
	test.walls[4]->set_position(Vector3(4, 5, 0));
	_flush();
	CHECK(baked_calls == 1);
	CHECK(test.chunk->get_skip_reason(test.walls[4]) == CollisionChunk3D::SKIP_REASON_CHANGED);
	CHECK(test.chunk->get_merged_bodies().size() == 4);
	CHECK(test.hit(4) == nullptr);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-2 REQ-11 A level that moves and changes in the same frame keeps its boxes at the walls") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	test.level->set_position(Vector3(10, 0, 0));

	SUBCASE("Two walls are hidden") {
		test.walls[0]->hide();
		test.walls[1]->hide();
		_flush();
		CHECK(baked_calls == 1);
		CHECK_MESSAGE(test.chunk->get_shape_count() == 2, "Hidden walls are another kind.");
	}
	SUBCASE("The level is hidden") {
		test.level->hide();
		_flush();
		CHECK(baked_calls == 1);
		CHECK(test.chunk->get_shape_count() == 1);
	}
	SUBCASE("A shape gets another debug color") {
		Object::cast_to<CollisionShape3D>(test.walls[2]->get_child(0))->get_shape()->set_debug_color(Color(1, 0, 0));
		_flush();
		CHECK(baked_calls == 0);
		CHECK(test.chunk->get_shape_count() == 1);
	}

	CHECK(test.chunk->get_merged_bodies().size() == 5);
	CHECK(test.chunk->get_skipped_bodies().is_empty());
	for (int i = 0; i < 5; i++) {
		CHECK(test.hit(i) == test.chunk);
	}
	CHECK_MESSAGE(_get_collider(Vector3(0.1, 0.1, 0.1)) == nullptr, "Nothing is left at the old place.");
	CHECK_MESSAGE(_get_collider(Vector3(20.1, 0.1, 0.1)) == nullptr, "The movement does not count twice.");
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-13 bake() takes in new walls, changed walls and a new size") {
	if (!_has_physics()) {
		return;
	}

	ChangeLevel test;
	StaticBody3D *added = _add_wall(test.level, Vector3(5, 0, 0));
	test.walls[2]->set_position(Vector3(2, 5, 0));
	_flush();
	test.walls[2]->set_position(Vector3(2, 0, 0));
	_flush();
	CHECK_MESSAGE(baked_calls == 1, "It stays out, also back at its place.");
	CHECK(test.hit(2) == test.walls[2]);
	CHECK(test.chunk->get_skip_reason(added) == CollisionChunk3D::SKIP_REASON_OUTSIDE);

	test.chunk->bake();
	test.chunk->bake();
	_flush();
	CHECK_MESSAGE(baked_calls == 2, "Several calls in one frame build once.");
	CHECK(test.chunk->get_merged_bodies().size() == 6);
	CHECK(test.chunk->get_shape_count() == 1);
	CHECK(test.chunk->get_skipped_bodies().is_empty());
	CHECK(test.hit(2) == test.chunk);
	CHECK(test.hit(5) == test.chunk);

	test.chunk->set_size(Vector3(5, 5, 5));
	_flush();
	CHECK_MESSAGE(baked_calls == 2, "A new size waits for the next call.");
	test.chunk->bake();
	_flush();
	CHECK(test.chunk->get_merged_bodies().size() == 3);
	CHECK(test.hit(5) == added);
}

static TypedArray<StringName> _make_groups(const Vector<String> &p_names) {
	TypedArray<StringName> groups;
	for (const String &name : p_names) {
		groups.push_back(StringName(name));
	}
	return groups;
}

// The hidden colliders of the groups.
static Vector<StaticBody3D *> _get_colliders(const Node *p_chunk) {
	Vector<StaticBody3D *> colliders;
	for (int i = 0; i < p_chunk->get_child_count(true); i++) {
		StaticBody3D *collider = Object::cast_to<StaticBody3D>(p_chunk->get_child(i, true));
		if (collider) {
			colliders.push_back(collider);
		}
	}
	return colliders;
}

// Three rows of three walls that all touch: wood at z = 0, stone at z = 1, and z = 2 without a group.
struct GroupLevel {
	Node3D *level = nullptr;
	StaticBody3D *walls[3][3] = {};
	CollisionChunk3D *chunk = nullptr;

	Object *hit(int p_row, int p_column) const {
		SceneTree::get_singleton()->flush_transform_notifications();
		return _get_collider(level->to_global(Vector3(p_column + 0.1, 0.1, p_row + 0.1)));
	}

	StaticBody3D *hit_body(int p_row, int p_column) const {
		return Object::cast_to<StaticBody3D>(hit(p_row, p_column));
	}

	GroupLevel() {
		level = _add_level();
		for (int row = 0; row < 3; row++) {
			for (int column = 0; column < 3; column++) {
				walls[row][column] = _add_wall(level, Vector3(column, 0, row));
				if (row < 2) {
					walls[row][column]->add_to_group(row == 0 ? "wood" : "stone");
				}
			}
		}
		chunk = _add_chunk(level, Vector3(), Vector3(20, 20, 20));
		chunk->set_collider_groups(_make_groups({ "wood", "stone" }));
		_flush();
		CHECK(chunk->get_shape_count() == 3);
		CHECK(chunk->get_merged_bodies().size() == 9);
		chunk->connect("baked", callable_mp_static(&_on_baked));
		baked_calls = 0;
	}

	~GroupLevel() {
		memdelete(level);
	}
};

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-16 The hidden colliders are neither saved nor duplicated") {
	GroupLevel test;
	CHECK(_get_colliders(test.chunk).size() == 2);
	CHECK(test.chunk->get_child_count(false) == 0);

	test.chunk->set_owner(test.level);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(test.level) == OK);
	CHECK_MESSAGE(scene->get_state()->get_node_count() == 2, "The level and the chunk.");

	Node *copy = test.chunk->duplicate();
	REQUIRE(copy != nullptr);
	CHECK(_get_colliders(copy).is_empty());
	memdelete(copy);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-25 Each listed group gets a collider that tells the group") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	StaticBody3D *wood = test.hit_body(0, 0);
	StaticBody3D *stone = test.hit_body(1, 0);
	REQUIRE(wood != nullptr);
	REQUIRE(stone != nullptr);
	CHECK(wood->get_parent() == test.chunk);
	CHECK(wood->is_in_group("wood"));
	CHECK_FALSE(wood->is_in_group("stone"));
	CHECK(stone->get_parent() == test.chunk);
	CHECK(stone->is_in_group("stone"));
	CHECK(test.hit(0, 2) == wood);
	CHECK(test.hit(1, 2) == stone);
	CHECK(test.hit(2, 0) == test.chunk);

	SUBCASE("They follow the parent, not the chunk") {
		test.level->set_position(Vector3(30, 10, 0));
		CHECK(test.hit(0, 0) == wood);
		test.chunk->set_position(Vector3(5, 5, 5));
		CHECK(test.hit(0, 0) == wood);
		CHECK(baked_calls == 0);
	}

	SUBCASE("A lost wall and bake() keep the same collider") {
		test.walls[0][2]->set_position(Vector3(2, 5, 0));
		_flush();
		CHECK(test.hit(0, 0) == wood);
		CHECK(test.hit(0, 2) == nullptr);
		CHECK(test.chunk->get_skip_reason(test.walls[0][2]) == CollisionChunk3D::SKIP_REASON_CHANGED);

		test.walls[0][2]->set_position(Vector3(2, 0, 0));
		test.chunk->bake();
		_flush();
		CHECK(test.hit(0, 2) == wood);
		CHECK(_get_colliders(test.chunk).size() == 2);
	}

	SUBCASE("A new list waits for bake()") {
		test.chunk->set_collider_groups(_make_groups({ "stone" }));
		_flush();
		CHECK(baked_calls == 0);
		CHECK(test.hit(0, 0) == wood);
		test.chunk->bake();
		_flush();
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		CHECK(test.hit(1, 0) == stone);
		CHECK(_get_colliders(test.chunk).size() == 1);
	}

	SUBCASE("Switched off, every wall has its own collider again") {
		test.chunk->set_enabled(false);
		_flush();
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		CHECK(_get_colliders(test.chunk).is_empty());
	}

	SUBCASE("Taken out of the tree and put back") {
		test.level->remove_child(test.chunk);
		CHECK(_get_colliders(test.chunk).is_empty());
		CHECK(test.hit(0, 0) == test.walls[0][0]);
		test.level->add_child(test.chunk);
		_flush();
		CHECK(_get_colliders(test.chunk).size() == 2);
		REQUIRE(test.hit_body(0, 0) != nullptr);
		CHECK(test.hit_body(0, 0)->get_parent() == test.chunk);
	}

	SUBCASE("Deleted with the chunk") {
		memdelete(test.chunk);
		CHECK(test.hit(0, 0) == test.walls[0][0]);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-26 A wall in a group that is not listed, or in two listed ones, stays single") {
	SkipLevel test;
	test.wall->add_to_group("wood");
	CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_GROUP, "The list is empty.");
	CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_GROUP_NOT_LISTED);

	test.wall->add_to_group("stone");
	test.chunk->set_collider_groups(_make_groups({ "stone" }));
	CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_GROUP, "One group is listed, the other one is not.");
	CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_GROUP_NOT_LISTED);

	test.chunk->set_collider_groups(_make_groups({ "stone", "wood" }));
	CHECK(test.bake() == CollisionChunk3D::SKIP_REASON_GROUP);
	CHECK(test.detail() == CollisionChunk3D::SKIP_DETAIL_TWO_GROUPS);

	test.wall->set_meta("damage", 3);
	CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_TAGGED, "The first reason counts.");
	test.wall->remove_meta("damage");

	test.wall->remove_from_group("wood");
	test.wall->remove_from_group("stone");
	test.wall->add_to_group("_engine");
	test.level->add_to_group("metal");
	CHECK_MESSAGE(test.bake() == CollisionChunk3D::SKIP_REASON_NONE, "Reserved groups and groups of the parent do not count.");
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-27 Walls of one group with other values keep them and still tell the group") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	Ref<PhysicsMaterial> ice;
	ice.instantiate();
	ice->set_friction(0.1);
	for (StaticBody3D *wall : test.walls[1]) {
		wall->remove_from_group("stone");
		wall->add_to_group("wood");
		wall->set_collision_layer(4);
		wall->set_collision_mask(2);
		wall->set_collision_priority(2.0);
		wall->set_physics_material_override(ice);
	}
	test.chunk->bake();
	_flush();

	StaticBody3D *plain = test.hit_body(0, 0);
	StaticBody3D *slippery = test.hit_body(1, 0);
	REQUIRE(plain != nullptr);
	REQUIRE(slippery != nullptr);
	CHECK(plain != slippery);
	CHECK(plain->get_parent() == test.chunk);
	CHECK(slippery->get_parent() == test.chunk);
	CHECK(plain->is_in_group("wood"));
	CHECK(slippery->is_in_group("wood"));
	CHECK(plain->get_collision_layer() == 1);
	CHECK(plain->get_physics_material_override().is_null());
	CHECK(slippery->get_collision_layer() == 4);
	CHECK(slippery->get_collision_mask() == 2);
	CHECK(slippery->get_collision_priority() == doctest::Approx(2.0));
	CHECK(slippery->get_physics_material_override() == ice);
	CHECK(_get_colliders(test.chunk).size() == 2);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-28 The walls of a group are solid again if a script frees its collider") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	StaticBody3D *wood = test.hit_body(0, 0);
	StaticBody3D *stone = test.hit_body(1, 0);
	REQUIRE(wood != nullptr);
	REQUIRE(wood->get_parent() == test.chunk);

	SUBCASE("Freed") {
		memdelete(wood);
	}
	SUBCASE("Taken away") {
		test.chunk->remove_child(wood); // The chunk frees it.
	}
	_flush();
	CHECK(baked_calls == 1);
	for (int column = 0; column < 3; column++) {
		CHECK(test.hit(0, column) == test.walls[0][column]);
		CHECK(test.chunk->get_skip_reason(test.walls[0][column]) == CollisionChunk3D::SKIP_REASON_CHANGED);
	}
	CHECK(test.hit(1, 0) == stone);
	CHECK(test.hit(2, 0) == test.chunk);
	CHECK(test.chunk->get_shape_count() == 2);

	test.chunk->bake();
	_flush();
	REQUIRE(test.hit_body(0, 0) != nullptr);
	CHECK(test.hit_body(0, 0)->get_parent() == test.chunk);
	CHECK(test.hit_body(0, 0)->is_in_group("wood"));
	CHECK(test.chunk->get_shape_count() == 3);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-29 Empty, double and reserved names in the list do no harm") {
	GroupLevel test;
	CHECK(test.chunk->get_configuration_warnings().is_empty());
	test.walls[2][0]->add_to_group("_reserved");
	const Vector<Vector<String>> lists = { { "", "wood", "stone" }, { "wood", "stone", "wood" }, { "wood", "_reserved", "stone" } };
	for (const Vector<String> &list : lists) {
		test.chunk->set_collider_groups(_make_groups(list));
		test.chunk->bake();
		_flush();
		CHECK(test.chunk->get_merged_bodies().size() == 9);
		CHECK(test.chunk->get_shape_count() == 3);
		CHECK(_get_colliders(test.chunk).size() == 2);
		REQUIRE(test.chunk->get_configuration_warnings().size() == 1);
		CHECK(test.chunk->get_configuration_warnings()[0].begins_with("Collider Groups has"));
	}

	test.chunk->set_collider_groups(_make_groups({ "wood", "stone", "nobody" }));
	test.chunk->bake();
	_flush();
	CHECK_MESSAGE(test.chunk->get_configuration_warnings().is_empty(), "A group without walls is no mistake.");
	CHECK(test.chunk->get_merged_bodies().size() == 9);
}

// The only box of a group, as the 3D view draws it.
static AABB _get_group_bounds(const CollisionChunk3D *p_chunk, const StringName &p_group) {
	const LocalVector<BoxJoiner3D::Box> boxes = p_chunk->get_group_boxes(p_group);
	CHECK(boxes.size() == 1);
	return boxes.size() == 1 ? boxes[0].transform.xform(AABB(boxes[0].size * real_t(-0.5), boxes[0].size)) : AABB();
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-18 REQ-30 The editor gets the numbers of every group") {
	GroupLevel test;
	CHECK(test.chunk->get_single_shape_count() == 9);
	for (const StringName &group : { StringName("wood"), StringName("stone"), StringName() }) {
		CHECK(test.chunk->get_group_wall_count(group) == 3);
		CHECK(test.chunk->get_group_shape_count(group) == 1);
	}
	CHECK_MESSAGE(test.chunk->get_group_wall_count("nobody") == 0, "A listed name without walls.");
	CHECK(test.chunk->get_group_shape_count("nobody") == 0);
	CHECK(test.chunk->get_group_boxes("nobody").is_empty());

	// The third row becomes stone of another kind, so stone has two colliders.
	for (StaticBody3D *wall : test.walls[2]) {
		wall->add_to_group("stone");
		wall->set_collision_layer(4);
	}
	test.chunk->bake();
	_flush();
	CHECK(test.chunk->get_group_wall_count("stone") == 6);
	CHECK(test.chunk->get_group_shape_count("stone") == 2);
	CHECK(test.chunk->get_group_boxes("stone").size() == 2);
	CHECK(test.chunk->get_group_wall_count(StringName()) == 0);
	CHECK(test.chunk->get_group_shape_count(StringName()) == 0);

	// Alone with its layer, the wall stays single.
	test.walls[0][2]->set_collision_layer(8);
	test.chunk->bake();
	_flush();
	CHECK(test.chunk->get_skip_reason(test.walls[0][2]) == CollisionChunk3D::SKIP_REASON_NO_GAIN);
	CHECK(test.chunk->get_group_wall_count("wood") == 2);
	CHECK(test.chunk->get_single_shape_count() == 8);

	test.chunk->set_enabled(false);
	_flush();
	CHECK(test.chunk->get_single_shape_count() == 0);
	CHECK(test.chunk->get_group_wall_count("wood") == 0);
	CHECK(test.chunk->get_group_shape_count("wood") == 0);
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-17 REQ-30 The 3D view gets the merged boxes where the walls are") {
	GroupLevel test;
	CHECK(_get_group_bounds(test.chunk, "wood").is_equal_approx(AABB(Vector3(-0.5, -0.5, -0.5), Vector3(3, 1, 1))));
	CHECK(_get_group_bounds(test.chunk, "stone").is_equal_approx(AABB(Vector3(-0.5, -0.5, 0.5), Vector3(3, 1, 1))));
	CHECK(_get_group_bounds(test.chunk, StringName()).is_equal_approx(AABB(Vector3(-0.5, -0.5, 1.5), Vector3(3, 1, 1))));

	test.level->set_position(Vector3(30, 10, 0));
	_flush();
	CHECK(_get_group_bounds(test.chunk, "stone").is_equal_approx(AABB(Vector3(29.5, 9.5, 0.5), Vector3(3, 1, 1))));

	test.level->set_scale(Vector3(2, 2, 2));
	_flush();
	CHECK_MESSAGE(_get_group_bounds(test.chunk, "stone").is_equal_approx(AABB(Vector3(29, 9, 1), Vector3(6, 2, 2))), "The boxes have their real size.");
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-30 The first eight groups and the walls without a group have different colors") {
	HashSet<Color> colors;
	for (int i = -1; i < 8; i++) {
		colors.insert(CollisionChunk3D::get_group_color(i));
	}
	CHECK(colors.size() == 9);
	CHECK_MESSAGE(CollisionChunk3D::get_group_color(8) == CollisionChunk3D::get_group_color(0), "Then they repeat.");
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-30 The merged shapes of the running game have the color of their group") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	const StringName groups[] = { StringName(), "wood", "stone" };
	for (int i = 0; i < 3; i++) {
		const LocalVector<Color> colors = test.chunk->get_group_debug_colors(groups[i]);
		REQUIRE(colors.size() == 1);
		CHECK(colors[0] == CollisionChunk3D::get_group_color(i - 1));
		CHECK_MESSAGE(colors[0].a > 0, "Not transparent.");
	}
}

static ObjectID wall_to_lose;
static bool is_wall_freed = false;

// The first new node is the hidden collider of a group, in the middle of the build.
static void _on_node_added(Node *p_node) {
	StaticBody3D *wall = ObjectDB::get_instance<StaticBody3D>(wall_to_lose);
	wall_to_lose = ObjectID();
	if (!wall) {
		return;
	}
	if (is_wall_freed) {
		memdelete(wall);
	} else {
		wall->get_parent()->remove_child(wall);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-11 A wall that a script takes away during the build is left out") {
	if (!_has_physics()) {
		return;
	}

	GroupLevel test;
	test.chunk->set_enabled(false);
	_flush();
	REQUIRE(_get_colliders(test.chunk).is_empty());
	StaticBody3D *wall = test.walls[0][2];
	wall_to_lose = wall->get_instance_id();

	SUBCASE("Freed") {
		is_wall_freed = true;
	}
	SUBCASE("Taken out of the tree") {
		is_wall_freed = false;
	}

	SceneTree::get_singleton()->connect("node_added", callable_mp_static(&_on_node_added));
	test.chunk->set_enabled(true);
	_flush();
	SceneTree::get_singleton()->disconnect("node_added", callable_mp_static(&_on_node_added));
	CHECK_MESSAGE(wall_to_lose.is_null(), "The script ran during the build.");

	CHECK(test.chunk->get_merged_bodies().size() == 8);
	CHECK(test.chunk->get_shape_count() == 3);
	CHECK_MESSAGE(test.hit(0, 2) == nullptr, "No invisible wall is left.");
	REQUIRE(test.hit_body(0, 0) != nullptr);
	CHECK(test.hit_body(0, 0)->is_in_group("wood"));
	CHECK(test.hit(2, 2) == test.chunk);

	if (!is_wall_freed) {
		memdelete(wall);
	}
}

// Merged, broken, baked again, in a group and switched off.
static void _check_walls(const String &p_space_class) {
	if (!_has_physics()) {
		return;
	}
	const PhysicsDirectSpaceState3D *space = SceneTree::get_singleton()->get_root()->get_world_3d()->get_direct_space_state();
	REQUIRE(space != nullptr);
	REQUIRE_MESSAGE(space->get_class() == p_space_class, "The test runs with the other physics engine.");

	ChangeLevel test;
	for (int i = 0; i < 5; i++) {
		CHECK(test.hit(i) == test.chunk);
	}
	CHECK(test.hit(5) == nullptr);

	test.walls[2]->set_position(Vector3(2, 5, 0));
	_flush();
	CHECK(_get_collider(Vector3(2.1, 5.1, 0.1)) == test.walls[2]);
	CHECK_MESSAGE(test.hit(2) == nullptr, "No invisible wall is left.");
	CHECK(test.hit(1) == test.chunk);
	CHECK(test.hit(3) == test.chunk);
	CHECK(test.chunk->get_shape_count() == 2);

	test.walls[2]->set_position(Vector3(2, 0, 0));
	test.chunk->bake();
	_flush();
	CHECK(test.hit(2) == test.chunk);
	CHECK(test.chunk->get_shape_count() == 1);

	TypedArray<StringName> groups;
	groups.push_back(StringName("wood"));
	test.chunk->set_collider_groups(groups);
	test.walls[0]->add_to_group("wood");
	test.walls[1]->add_to_group("wood");
	test.chunk->bake();
	_flush();
	const Node *wood = Object::cast_to<Node>(test.hit(0));
	REQUIRE(wood != nullptr);
	CHECK(wood->get_parent() == test.chunk);
	CHECK(wood->is_in_group("wood"));
	CHECK(test.hit(1) == wood);
	CHECK(test.hit(2) == test.chunk);
	CHECK(test.chunk->get_shape_count() == 2);

	test.chunk->set_enabled(false);
	_flush();
	for (int i = 0; i < 5; i++) {
		CHECK(test.hit(i) == test.walls[i]);
	}
}

TEST_CASE("[SceneTree][CollisionChunk3D] REQ-22 The walls are solid with Godot Physics") {
	_check_walls("GodotPhysicsDirectSpaceState3D");
}

TEST_CASE("[SceneTree][CollisionChunk3D][Jolt] REQ-22 The walls are solid with Jolt Physics") {
	_check_walls("JoltPhysicsDirectSpaceState3D");
}

} // namespace TestCollisionChunk3D

#endif // PHYSICS_3D_DISABLED
