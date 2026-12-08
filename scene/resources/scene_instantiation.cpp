/**************************************************************************/
/*  scene_instantiation.cpp                                               */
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

#include "scene_instantiation.h"

bool SceneInstantiation::start(const Ref<PackedScene> &p_scene) {
	ERR_FAIL_COND_V(scene.is_valid(), false);
	ERR_FAIL_COND_V(p_scene.is_null() || p_scene->get_state().is_null(), false);
	const int count = p_scene->get_state()->get_node_count();
	ERR_FAIL_COND_V_MSG(count == 0, false, vformat("Failed to instantiate scene \"%s\", node count is 0. Make sure the PackedScene resource is valid.", p_scene->get_path()));
	scene = p_scene;
	state = p_scene->get_state();
	nodes.resize_initialized(count);
	ret_nodes = nodes.ptr();
	return true;
}

bool SceneInstantiation::step(int p_count) {
	ERR_FAIL_COND_V(scene.is_null() || failed || finished, false);
	// A state changed in place (reloaded from its file) no longer matches the nodes built so far.
	ERR_FAIL_COND_V_MSG(state->get_node_count() != int(nodes.size()), false, vformat("The scene \"%s\" changed while its nodes were built.", scene->get_path()));
	if (next < int(nodes.size())) {
		failed = state->_instantiate_nodes(*this, MAX(p_count, 1)) == nullptr;
	}
	return !failed;
}

Node *SceneInstantiation::finish() {
	ERR_FAIL_COND_V(!is_built() || failed || finished, nullptr);
	Node *root = state->_instantiate_finish(*this, nullptr);
	if (!root) {
		failed = true;
		return nullptr;
	}
	// As `PackedScene::_instantiate()` does without an edit state.
	if (!scene->is_built_in()) {
		root->set_scene_file_path(scene->get_path());
	}
	root->notification(Node::NOTIFICATION_SCENE_INSTANTIATED);
	finished = true;
	return root;
}

SceneInstantiation::~SceneInstantiation() {
	if (scene.is_null() || finished) {
		return; // `PackedScene.instantiate()` keeps its behavior; a finished root belongs to the caller.
	}
	// Canceled or failed: the nodes built so far hang below the root, except the stray ones.
	while (!stray_instances.is_empty()) {
		memdelete(stray_instances.front()->get());
		stray_instances.pop_front();
	}
	if (ret_nodes[0]) {
		memdelete(ret_nodes[0]);
	}
}
