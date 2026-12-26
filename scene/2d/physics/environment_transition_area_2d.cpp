/**************************************************************************/
/*  environment_transition_area_2d.cpp                                    */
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

#include "environment_transition_area_2d.h"

#ifndef _3D_DISABLED

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/physics/character_body_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/2d/concave_polygon_shape_2d.h"

bool EnvironmentTransitionArea2D::_is_counted(Node *p_body) {
	return Object::cast_to<CharacterBody2D>(p_body) || Object::cast_to<RigidBody2D>(p_body);
}

void EnvironmentTransitionArea2D::_body_entered(Node *p_body) {
	if (_is_counted(p_body)) {
		internal.change_inside_bodies(1);
	}
}

void EnvironmentTransitionArea2D::_body_exited(Node *p_body) {
	if (_is_counted(p_body)) {
		internal.change_inside_bodies(-1);
	}
}

#ifdef TOOLS_ENABLED
void EnvironmentTransitionArea2D::_node_warning_changed(Node *p_node) {
	if (p_node->get_parent() == this) {
		update_configuration_warnings(); // The shape of a child may be hollow now.
	}
}
#endif // TOOLS_ENABLED

void EnvironmentTransitionArea2D::_notification(int p_what) {
	internal.notification(p_what);

#ifdef TOOLS_ENABLED
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (is_part_of_edited_scene()) {
				get_tree()->connect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &EnvironmentTransitionArea2D::_node_warning_changed));
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			const Callable warning_changed = callable_mp(this, &EnvironmentTransitionArea2D::_node_warning_changed);
			if (get_tree()->is_connected(SceneStringName(node_configuration_warning_changed), warning_changed)) {
				get_tree()->disconnect(SceneStringName(node_configuration_warning_changed), warning_changed);
			}
		} break;
	}
#endif // TOOLS_ENABLED
}

void EnvironmentTransitionArea2D::set_enter_environment(const Ref<Environment> &p_environment) {
	internal.set_environment(EnvironmentTransitionAreaInternal::EVENT_ENTER, p_environment);
}

Ref<Environment> EnvironmentTransitionArea2D::get_enter_environment() const {
	return internal.get_environment(EnvironmentTransitionAreaInternal::EVENT_ENTER);
}

void EnvironmentTransitionArea2D::set_enter_transition(const Ref<EnvironmentTransition> &p_transition) {
	internal.set_transition(EnvironmentTransitionAreaInternal::EVENT_ENTER, p_transition);
}

Ref<EnvironmentTransition> EnvironmentTransitionArea2D::get_enter_transition() const {
	return internal.get_transition(EnvironmentTransitionAreaInternal::EVENT_ENTER);
}

void EnvironmentTransitionArea2D::set_exit_environment(const Ref<Environment> &p_environment) {
	internal.set_environment(EnvironmentTransitionAreaInternal::EVENT_EXIT, p_environment);
}

Ref<Environment> EnvironmentTransitionArea2D::get_exit_environment() const {
	return internal.get_environment(EnvironmentTransitionAreaInternal::EVENT_EXIT);
}

void EnvironmentTransitionArea2D::set_exit_transition(const Ref<EnvironmentTransition> &p_transition) {
	internal.set_transition(EnvironmentTransitionAreaInternal::EVENT_EXIT, p_transition);
}

Ref<EnvironmentTransition> EnvironmentTransitionArea2D::get_exit_transition() const {
	return internal.get_transition(EnvironmentTransitionAreaInternal::EVENT_EXIT);
}

void EnvironmentTransitionArea2D::set_required_bodies(int p_count) {
	internal.set_required_bodies(p_count);
}

int EnvironmentTransitionArea2D::get_required_bodies() const {
	return internal.get_required_bodies();
}

PackedStringArray EnvironmentTransitionArea2D::get_configuration_warnings() const {
	PackedStringArray warnings = Area2D::get_configuration_warnings();
	internal.add_warnings(warnings);

	const String event_names[EnvironmentTransitionAreaInternal::EVENT_MAX] = { RTR("On Enter"), RTR("On Exit") };
	const char *background_names[Environment::BG_MAX] = { "Clear Color", "Custom Color", "Sky", "Canvas", "Keep", "Camera Feed" }; // As in the inspector.
	for (int i = 0; i < EnvironmentTransitionAreaInternal::EVENT_MAX; i++) {
		const Ref<Environment> environment = internal.get_environment(i);
		if (environment.is_valid() && environment->get_background() != Environment::BG_CANVAS) {
			warnings.push_back(vformat(RTR("%s: the Environment has the background mode %s. In 2D an Environment only shows with the mode Canvas."), event_names[i], background_names[environment->get_background()]));
		}
	}

	for (int i = 0; i < get_child_count(); i++) {
		const CollisionShape2D *shape_node = Object::cast_to<CollisionShape2D>(get_child(i));
		if (shape_node && Ref<ConcavePolygonShape2D>(shape_node->get_shape()).is_valid()) {
			warnings.push_back(vformat(RTR("The shape of \"%s\" is a ConcavePolygonShape2D. It is hollow: only its edges are found, not a body in the middle. Use a CollisionPolygon2D in the build mode Solids or a RectangleShape2D instead."), shape_node->get_name()));
		}

		const CollisionPolygon2D *polygon_node = Object::cast_to<CollisionPolygon2D>(get_child(i));
		if (polygon_node && polygon_node->get_build_mode() == CollisionPolygon2D::BUILD_SEGMENTS) {
			warnings.push_back(vformat(RTR("\"%s\" is a CollisionPolygon2D in the build mode Segments. It is hollow: only its edges are found, not a body in the middle. Set Build Mode to Solids."), polygon_node->get_name()));
		}
	}
	return warnings;
}

void EnvironmentTransitionArea2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enter_environment", "value"), &EnvironmentTransitionArea2D::set_enter_environment);
	ClassDB::bind_method(D_METHOD("get_enter_environment"), &EnvironmentTransitionArea2D::get_enter_environment);
	ClassDB::bind_method(D_METHOD("set_enter_transition", "value"), &EnvironmentTransitionArea2D::set_enter_transition);
	ClassDB::bind_method(D_METHOD("get_enter_transition"), &EnvironmentTransitionArea2D::get_enter_transition);
	ClassDB::bind_method(D_METHOD("set_exit_environment", "value"), &EnvironmentTransitionArea2D::set_exit_environment);
	ClassDB::bind_method(D_METHOD("get_exit_environment"), &EnvironmentTransitionArea2D::get_exit_environment);
	ClassDB::bind_method(D_METHOD("set_exit_transition", "value"), &EnvironmentTransitionArea2D::set_exit_transition);
	ClassDB::bind_method(D_METHOD("get_exit_transition"), &EnvironmentTransitionArea2D::get_exit_transition);
	ClassDB::bind_method(D_METHOD("set_required_bodies", "value"), &EnvironmentTransitionArea2D::set_required_bodies);
	ClassDB::bind_method(D_METHOD("get_required_bodies"), &EnvironmentTransitionArea2D::get_required_bodies);

	// The third part of the prefix: these two groups have no arrow and are always open.
	ADD_GROUP("On Enter", "enter_,0,unfoldable");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "enter_environment", PROPERTY_HINT_RESOURCE_TYPE, Environment::get_class_static()), "set_enter_environment", "get_enter_environment");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "enter_transition", PROPERTY_HINT_RESOURCE_TYPE, EnvironmentTransition::get_class_static()), "set_enter_transition", "get_enter_transition");
	ADD_GROUP("On Exit", "exit_,0,unfoldable");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "exit_environment", PROPERTY_HINT_RESOURCE_TYPE, Environment::get_class_static()), "set_exit_environment", "get_exit_environment");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "exit_transition", PROPERTY_HINT_RESOURCE_TYPE, EnvironmentTransition::get_class_static()), "set_exit_transition", "get_exit_transition");
	ADD_GROUP("Trigger", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "required_bodies", PROPERTY_HINT_RANGE, "1,16,1,or_greater"), "set_required_bodies", "get_required_bodies");
}

EnvironmentTransitionArea2D::EnvironmentTransitionArea2D() {
	connect(SceneStringName(body_entered), callable_mp(this, &EnvironmentTransitionArea2D::_body_entered));
	connect(SceneStringName(body_exited), callable_mp(this, &EnvironmentTransitionArea2D::_body_exited));
}

#endif // _3D_DISABLED
