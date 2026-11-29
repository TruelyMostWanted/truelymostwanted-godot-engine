/**************************************************************************/
/*  test_flow_graph_cutscene.h                                            */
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

#include "../flow_graph_player.h"
#include "../flow_scene_nodes.h"

#include "core/object/message_queue.h"
#include "scene/animation/animation_player.h"
#include "scene/main/cutscene_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation_library.h"
#include "tests/test_macros.h"

namespace TestFlowGraphCutscene {

// Start -> p_node -> End.
static Ref<FlowGraph> _make_graph(const Ref<FlowNode> &p_node, int &r_id) {
	Ref<FlowGraph> graph;
	graph.instantiate();
	const int start = graph->add_node(memnew(FlowStartNode));
	r_id = graph->add_node(p_node->is_in_graph() ? Ref<FlowNode>(p_node->duplicate()) : p_node); // A node belongs to one graph.
	const int end = graph->add_node(memnew(FlowEndNode));
	CHECK(graph->connect_nodes(start, "out", r_id, "in") == OK);
	CHECK(graph->connect_nodes(r_id, "out", end, "in") == OK);
	return graph;
}

static AnimationPlayer *_make_animation_player(Node *p_parent) {
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("Animation");
	p_parent->add_child(player);
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(1.0);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("door", animation);
	player->add_animation_library("", library);
	return player;
}

TEST_CASE("[FlowGraphCutscene] Node defaults, ports and warnings") {
	Ref<FlowAnimationNode> animation;
	animation.instantiate();
	CHECK(animation->is_wait_until_finished());
	CHECK(animation->get_category() == "Scene");
	CHECK(animation->get_configuration_warnings().size() == 1);
	animation->set_animation("door");
	CHECK(animation->get_configuration_warnings().is_empty());
	CHECK(animation->get_output_ports().size() == 1);

	Ref<FlowCutsceneNode> cutscene_node;
	cutscene_node.instantiate();
	CHECK(cutscene_node->get_configuration_warnings().size() == 1);
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene_node->set_cutscene(cutscene);
	CHECK(cutscene_node->get_configuration_warnings().size() == 1); // The cutscene's own validation.
	cutscene->set_animation("intro");
	CHECK(cutscene_node->get_configuration_warnings().is_empty());

	// Without players the nodes wait like lines; a FlowAnimationNode that does not wait goes on at once.
	int id = 0;
	Ref<FlowGraphPlayback> playback;
	playback.instantiate();
	CHECK(playback->start(_make_graph(cutscene_node, id)) == OK);
	CHECK(playback->is_waiting());
	CHECK(playback->get_current_node_id() == id);
	CHECK(playback->start(_make_graph(animation, id)) == OK);
	CHECK(playback->is_waiting());
	animation->set_wait_until_finished(false);
	CHECK(playback->start(_make_graph(animation, id)) == OK);
	CHECK_FALSE(playback->is_playing());
}

TEST_CASE("[SceneTree][FlowGraphCutscene] FlowGraphPlayer plays animations and cutscenes and goes on at their end") {
	Window *root = SceneTree::get_singleton()->get_root().ptr();
	Node *stage = memnew(Node);
	root->add_child(stage);
	AnimationPlayer *animation_player = _make_animation_player(stage);
	CutscenePlayer *cutscenes = memnew(CutscenePlayer);
	cutscenes->set_name("Cutscenes");
	cutscenes->set_animation_player(NodePath("../Animation"));
	stage->add_child(cutscenes);
	FlowGraphPlayer *player = memnew(FlowGraphPlayer);
	stage->add_child(player);
	player->set_animation_player(NodePath("../Animation"));
	player->set_cutscene_player(NodePath("../Cutscenes"));
	CHECK(player->get_animation_player() == NodePath("../Animation"));
	CHECK(player->get_cutscene_player() == NodePath("../Cutscenes"));

	// FlowAnimationNode: plays, and the graph goes on when the animation ends.
	Ref<FlowAnimationNode> door;
	door.instantiate();
	door->set_animation("door");
	int id = 0;
	player->set_graph(_make_graph(door, id));
	CHECK(player->play() == OK);
	CHECK(player->get_playback()->get_current_node_id() == id);
	CHECK(animation_player->is_playing());
	CHECK(animation_player->get_current_animation() == StringName("door"));
	animation_player->advance(1.5);
	CHECK_FALSE(player->is_playing()); // animation_finished advanced the graph to its end.

	// wait_until_finished off: the animation starts on node_entered and the graph goes on at once.
	door->set_wait_until_finished(false);
	CHECK(player->play() == OK);
	CHECK_FALSE(player->is_playing());
	CHECK(animation_player->is_playing());
	CHECK(animation_player->get_current_animation() == StringName("door"));
	animation_player->stop();

	// FlowCutsceneNode: plays on the cutscene player; skipping finishes it and the graph goes on.
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_animation("door");
	Ref<FlowCutsceneNode> cutscene_node;
	cutscene_node.instantiate();
	cutscene_node->set_cutscene(cutscene);
	player->set_graph(_make_graph(cutscene_node, id));
	CHECK(player->play() == OK);
	CHECK(cutscenes->is_playing());
	CHECK(cutscenes->get_cutscene() == cutscene);
	cutscenes->skip();
	CHECK_FALSE(cutscenes->is_playing());
	CHECK_FALSE(player->is_playing());

	// Leaving the node early stops the cutscene.
	CHECK(player->play() == OK);
	CHECK(cutscenes->is_playing());
	player->stop();
	CHECK_FALSE(cutscenes->is_playing());

	// A cutscene that cannot play does not hold the graph: it goes on in the next frame.
	cutscene->set_animation("missing");
	ERR_PRINT_OFF;
	CHECK(player->play() == OK);
	ERR_PRINT_ON;
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(player->is_playing());

	memdelete(stage);
}

} // namespace TestFlowGraphCutscene
