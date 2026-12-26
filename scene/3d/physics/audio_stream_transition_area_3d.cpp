/**************************************************************************/
/*  audio_stream_transition_area_3d.cpp                                   */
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

#include "audio_stream_transition_area_3d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/physics/character_body_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"

bool AudioStreamTransitionArea3D::_is_counted(Node *p_body) {
	return Object::cast_to<CharacterBody3D>(p_body) || Object::cast_to<RigidBody3D>(p_body);
}

void AudioStreamTransitionArea3D::_body_entered(Node *p_body) {
	if (_is_counted(p_body)) {
		internal->change_inside_bodies(1);
	}
}

void AudioStreamTransitionArea3D::_body_exited(Node *p_body) {
	if (_is_counted(p_body)) {
		internal->change_inside_bodies(-1);
	}
}

#ifdef TOOLS_ENABLED
void AudioStreamTransitionArea3D::_node_warning_changed(Node *p_node) {
	if (p_node->get_parent() == this) {
		update_configuration_warnings(); // The shape of a child may be hollow now.
	}
}

void AudioStreamTransitionArea3D::_node_added_or_removed(Node *p_node) {
	if (AudioStreamTransitionAreaInternal::is_player(p_node)) {
		callable_mp((Node *)this, &Node::update_configuration_warnings).call_deferred(); // A removed player is still in the tree now.
	}
}

void AudioStreamTransitionArea3D::_swap_enter_changes(int p_a, int p_b) {
	internal->swap_changes(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_a, p_b);
}

void AudioStreamTransitionArea3D::_swap_exit_changes(int p_a, int p_b) {
	internal->swap_changes(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_a, p_b);
}
#endif // TOOLS_ENABLED

void AudioStreamTransitionArea3D::_notification(int p_what) {
	internal->notification(p_what);

#ifdef TOOLS_ENABLED
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (is_part_of_edited_scene()) {
				get_tree()->connect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &AudioStreamTransitionArea3D::_node_warning_changed));
				get_tree()->connect("node_added", callable_mp(this, &AudioStreamTransitionArea3D::_node_added_or_removed));
				get_tree()->connect("node_removed", callable_mp(this, &AudioStreamTransitionArea3D::_node_added_or_removed));
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			const Callable warning_changed = callable_mp(this, &AudioStreamTransitionArea3D::_node_warning_changed);
			if (get_tree()->is_connected(SceneStringName(node_configuration_warning_changed), warning_changed)) {
				get_tree()->disconnect(SceneStringName(node_configuration_warning_changed), warning_changed);
				get_tree()->disconnect("node_added", callable_mp(this, &AudioStreamTransitionArea3D::_node_added_or_removed));
				get_tree()->disconnect("node_removed", callable_mp(this, &AudioStreamTransitionArea3D::_node_added_or_removed));
			}
		} break;
	}
#endif // TOOLS_ENABLED
}

bool AudioStreamTransitionArea3D::_set(const StringName &p_name, const Variant &p_value) {
	return internal->set(p_name, p_value);
}

bool AudioStreamTransitionArea3D::_get(const StringName &p_name, Variant &r_ret) const {
	return internal->get(p_name, r_ret);
}

void AudioStreamTransitionArea3D::_get_property_list(List<PropertyInfo> *p_list) const {
	internal->get_property_list(p_list);
}

void AudioStreamTransitionArea3D::set_enter_change_count(int p_count) {
	internal->set_change_count(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_count);
}

int AudioStreamTransitionArea3D::get_enter_change_count() const {
	return internal->get_change_count(AudioStreamTransitionAreaInternal::EVENT_ENTER);
}

void AudioStreamTransitionArea3D::set_enter_change(const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	internal->set_stream(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_player, p_stream, p_transition);
}

void AudioStreamTransitionArea3D::set_enter_fade_out(const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition) {
	internal->set_fade_out(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_player, p_transition);
}

void AudioStreamTransitionArea3D::set_enter_command(const NodePath &p_player, const Ref<AudioCommand> &p_command) {
	internal->set_command(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_player, p_command);
}

void AudioStreamTransitionArea3D::remove_enter_change(const NodePath &p_player) {
	internal->remove_change(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_player);
}

Ref<AudioStream> AudioStreamTransitionArea3D::get_enter_change_stream(const NodePath &p_player) const {
	return internal->get_stream(AudioStreamTransitionAreaInternal::EVENT_ENTER, p_player);
}

void AudioStreamTransitionArea3D::set_exit_change_count(int p_count) {
	internal->set_change_count(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_count);
}

int AudioStreamTransitionArea3D::get_exit_change_count() const {
	return internal->get_change_count(AudioStreamTransitionAreaInternal::EVENT_EXIT);
}

void AudioStreamTransitionArea3D::set_exit_change(const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	internal->set_stream(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_player, p_stream, p_transition);
}

void AudioStreamTransitionArea3D::set_exit_fade_out(const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition) {
	internal->set_fade_out(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_player, p_transition);
}

void AudioStreamTransitionArea3D::set_exit_command(const NodePath &p_player, const Ref<AudioCommand> &p_command) {
	internal->set_command(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_player, p_command);
}

void AudioStreamTransitionArea3D::remove_exit_change(const NodePath &p_player) {
	internal->remove_change(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_player);
}

Ref<AudioStream> AudioStreamTransitionArea3D::get_exit_change_stream(const NodePath &p_player) const {
	return internal->get_stream(AudioStreamTransitionAreaInternal::EVENT_EXIT, p_player);
}

void AudioStreamTransitionArea3D::set_required_bodies(int p_count) {
	internal->set_required_bodies(p_count);
}

int AudioStreamTransitionArea3D::get_required_bodies() const {
	return internal->get_required_bodies();
}

PackedStringArray AudioStreamTransitionArea3D::get_configuration_warnings() const {
	PackedStringArray warnings;
	internal->add_warnings(warnings);
	warnings.append_array(Area3D::get_configuration_warnings());

	for (int i = 0; i < get_child_count(); i++) {
		const CollisionShape3D *shape_node = Object::cast_to<CollisionShape3D>(get_child(i));
		if (shape_node && Ref<ConcavePolygonShape3D>(shape_node->get_shape()).is_valid()) {
			warnings.push_back(vformat(RTR("The shape of \"%s\" is a ConcavePolygonShape3D. It is hollow: only its surface is found, not a body in the middle. Use a CollisionPolygon3D or a BoxShape3D instead."), shape_node->get_name()));
		}
	}
	return warnings;
}

void AudioStreamTransitionArea3D::_bind_methods() {
#ifdef TOOLS_ENABLED
	ClassDB::bind_method(D_METHOD("_swap_enter_changes", "a", "b"), &AudioStreamTransitionArea3D::_swap_enter_changes);
	ClassDB::bind_method(D_METHOD("_swap_exit_changes", "a", "b"), &AudioStreamTransitionArea3D::_swap_exit_changes);
#endif // TOOLS_ENABLED

	ClassDB::bind_method(D_METHOD("set_enter_change_count", "value"), &AudioStreamTransitionArea3D::set_enter_change_count);
	ClassDB::bind_method(D_METHOD("get_enter_change_count"), &AudioStreamTransitionArea3D::get_enter_change_count);
	ClassDB::bind_method(D_METHOD("set_enter_change", "player", "stream", "transition"), &AudioStreamTransitionArea3D::set_enter_change, DEFVAL(Ref<AudioStreamTransition>()));
	ClassDB::bind_method(D_METHOD("set_enter_fade_out", "player", "transition"), &AudioStreamTransitionArea3D::set_enter_fade_out, DEFVAL(Ref<AudioStreamTransition>()));
	ClassDB::bind_method(D_METHOD("set_enter_command", "player", "command"), &AudioStreamTransitionArea3D::set_enter_command);
	ClassDB::bind_method(D_METHOD("remove_enter_change", "player"), &AudioStreamTransitionArea3D::remove_enter_change);
	ClassDB::bind_method(D_METHOD("get_enter_change_stream", "player"), &AudioStreamTransitionArea3D::get_enter_change_stream);
	ClassDB::bind_method(D_METHOD("set_exit_change_count", "value"), &AudioStreamTransitionArea3D::set_exit_change_count);
	ClassDB::bind_method(D_METHOD("get_exit_change_count"), &AudioStreamTransitionArea3D::get_exit_change_count);
	ClassDB::bind_method(D_METHOD("set_exit_change", "player", "stream", "transition"), &AudioStreamTransitionArea3D::set_exit_change, DEFVAL(Ref<AudioStreamTransition>()));
	ClassDB::bind_method(D_METHOD("set_exit_fade_out", "player", "transition"), &AudioStreamTransitionArea3D::set_exit_fade_out, DEFVAL(Ref<AudioStreamTransition>()));
	ClassDB::bind_method(D_METHOD("set_exit_command", "player", "command"), &AudioStreamTransitionArea3D::set_exit_command);
	ClassDB::bind_method(D_METHOD("remove_exit_change", "player"), &AudioStreamTransitionArea3D::remove_exit_change);
	ClassDB::bind_method(D_METHOD("get_exit_change_stream", "player"), &AudioStreamTransitionArea3D::get_exit_change_stream);
	ClassDB::bind_method(D_METHOD("set_required_bodies", "value"), &AudioStreamTransitionArea3D::set_required_bodies);
	ClassDB::bind_method(D_METHOD("get_required_bodies"), &AudioStreamTransitionArea3D::get_required_bodies);

	// The fields of the rows come from _get_property_list(). Both arrays have no arrow and are always open.
	const String array_options = ",unfoldable,add_button_text=" + String(TTRC("Add Player")) + ",swap_method=";
	ADD_PROPERTY(PropertyInfo(Variant::INT, "enter_change_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_ARRAY, "On Enter,enter_changes/" + array_options + "_swap_enter_changes"), "set_enter_change_count", "get_enter_change_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "exit_change_count", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_ARRAY, "On Exit,exit_changes/" + array_options + "_swap_exit_changes"), "set_exit_change_count", "get_exit_change_count");
	ADD_GROUP("Trigger", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "required_bodies", PROPERTY_HINT_RANGE, "1,16,1,or_greater"), "set_required_bodies", "get_required_bodies");

	BIND_ENUM_CONSTANT(ACTION_CHANGE_STREAM);
	BIND_ENUM_CONSTANT(ACTION_FADE_OUT);
	BIND_ENUM_CONSTANT(ACTION_RUN_COMMAND);

	AudioStreamTransitionAreaInternal::register_row_documentation(get_class_static(), row_documentation);
}

AudioStreamTransitionArea3D::AudioStreamTransitionArea3D() {
	internal = memnew(AudioStreamTransitionAreaInternal(this));
	connect(SceneStringName(body_entered), callable_mp(this, &AudioStreamTransitionArea3D::_body_entered));
	connect(SceneStringName(body_exited), callable_mp(this, &AudioStreamTransitionArea3D::_body_exited));
}

AudioStreamTransitionArea3D::~AudioStreamTransitionArea3D() {
	memdelete(internal);
}
