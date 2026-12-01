/**************************************************************************/
/*  flow_scene_nodes.cpp                                                  */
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

#include "flow_scene_nodes.h"

#include "core/object/class_db.h"

static TypedArray<FlowPort> _scene_flow_port(const char *p_name) {
	TypedArray<FlowPort> ports;
	ports.push_back(FlowPort::create_flow(StringName(p_name)));
	return ports;
}

// FlowAnimationNode.

TypedArray<FlowPort> FlowAnimationNode::_create_input_ports() const {
	return _scene_flow_port("in");
}

TypedArray<FlowPort> FlowAnimationNode::_create_output_ports() const {
	return _scene_flow_port("out");
}

PackedStringArray FlowAnimationNode::_get_default_inline_properties() const {
	return PackedStringArray({ "animation" });
}

PackedStringArray FlowAnimationNode::_get_default_configuration_warnings() const {
	PackedStringArray warnings;
	if (animation == StringName()) {
		warnings.push_back(RTR("No animation: set the name of an animation of FlowGraphPlayer.animation_player."));
	}
	return warnings;
}

FlowGraphPlayback::EnterResult FlowAnimationNode::_default_enter(FlowGraphPlayback *p_playback) const {
	return wait_until_finished ? FlowGraphPlayback::ENTER_RESULT_WAIT : FlowGraphPlayback::ENTER_RESULT_CONTINUE;
}

void FlowAnimationNode::set_animation(const StringName &p_animation) {
	animation = p_animation;
	emit_changed();
}

void FlowAnimationNode::set_wait_until_finished(bool p_wait) {
	wait_until_finished = p_wait;
	emit_changed();
}

void FlowAnimationNode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_animation", "animation"), &FlowAnimationNode::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &FlowAnimationNode::get_animation);
	ClassDB::bind_method(D_METHOD("set_wait_until_finished", "wait"), &FlowAnimationNode::set_wait_until_finished);
	ClassDB::bind_method(D_METHOD("is_wait_until_finished"), &FlowAnimationNode::is_wait_until_finished);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wait_until_finished"), "set_wait_until_finished", "is_wait_until_finished");
}

// FlowCutsceneNode.

TypedArray<FlowPort> FlowCutsceneNode::_create_input_ports() const {
	return _scene_flow_port("in");
}

TypedArray<FlowPort> FlowCutsceneNode::_create_output_ports() const {
	return _scene_flow_port("out");
}

PackedStringArray FlowCutsceneNode::_get_default_inline_properties() const {
	return PackedStringArray({ "cutscene" });
}

PackedStringArray FlowCutsceneNode::_get_default_configuration_warnings() const {
	if (cutscene.is_null()) {
		return PackedStringArray({ RTR("No cutscene: the node only waits.") });
	}
	return cutscene->validate();
}

void FlowCutsceneNode::set_cutscene(const Ref<Cutscene> &p_cutscene) {
	cutscene = p_cutscene;
	emit_changed();
}

void FlowCutsceneNode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cutscene", "cutscene"), &FlowCutsceneNode::set_cutscene);
	ClassDB::bind_method(D_METHOD("get_cutscene"), &FlowCutsceneNode::get_cutscene);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "cutscene", PROPERTY_HINT_RESOURCE_TYPE, "Cutscene"), "set_cutscene", "get_cutscene");
}
