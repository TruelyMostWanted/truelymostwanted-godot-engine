/**************************************************************************/
/*  flow_scene_nodes.h                                                    */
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

#include "flow_graph.h"

#include "scene/resources/cutscene.h"

// Plays an animation of FlowGraphPlayer.animation_player and continues when it ends (wait_until_finished), or
// at once. Not skippable: a building block for doors, puzzles and the game's own state machines. Without an
// animation player the node waits and the game handles `node_waiting`.
class FlowAnimationNode : public FlowNode {
	GDCLASS(FlowAnimationNode, FlowNode);

	StringName animation;
	bool wait_until_finished = true;

protected:
	static void _bind_methods();
	TypedArray<FlowPort> _create_input_ports() const override;
	TypedArray<FlowPort> _create_output_ports() const override;
	String _get_default_category() const override { return "Scene"; }
	PackedStringArray _get_default_inline_properties() const override;
	PackedStringArray _get_default_configuration_warnings() const override;
	FlowGraphPlayback::EnterResult _default_enter(FlowGraphPlayback *p_playback) const override;

public:
	void set_animation(const StringName &p_animation);
	StringName get_animation() const { return animation; }
	void set_wait_until_finished(bool p_wait);
	bool is_wait_until_finished() const { return wait_until_finished; }
};

// Plays a Cutscene on FlowGraphPlayer.cutscene_player and waits until it finished (played or skipped). Without a
// cutscene player the node waits and the game handles `node_waiting`.
class FlowCutsceneNode : public FlowNode {
	GDCLASS(FlowCutsceneNode, FlowNode);

	Ref<Cutscene> cutscene;

protected:
	static void _bind_methods();
	TypedArray<FlowPort> _create_input_ports() const override;
	TypedArray<FlowPort> _create_output_ports() const override;
	String _get_default_category() const override { return "Scene"; }
	PackedStringArray _get_default_inline_properties() const override;
	PackedStringArray _get_default_configuration_warnings() const override;
	FlowGraphPlayback::EnterResult _default_enter(FlowGraphPlayback *p_playback) const override { return FlowGraphPlayback::ENTER_RESULT_WAIT; }

public:
	void set_cutscene(const Ref<Cutscene> &p_cutscene);
	Ref<Cutscene> get_cutscene() const { return cutscene; }
};
