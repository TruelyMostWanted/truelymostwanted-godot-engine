/**************************************************************************/
/*  scene_instantiation.h                                                 */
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

#include "core/templates/hash_map.h"
#include "core/templates/list.h"
#include "core/templates/local_vector.h"
#include "scene/resources/packed_scene.h"

// Truely (#489): the loop state of `SceneState::_instantiate()`. `PackedScene.instantiate()` runs all nodes in
// one go; `LoadRequest.add_scene()` starts it with `start()` and builds a few nodes per `step()` over several
// frames. Internal: not bound.
class SceneInstantiation {
	friend class SceneState;

	// Loop state, shared by `SceneState::_instantiate_nodes()` and `_instantiate_finish()`.
	SceneState::GenEditState edit_state = SceneState::GEN_EDIT_STATE_DISABLED;
	Node **ret_nodes = nullptr;
	int next = 0; // Index of the next node to build.
	bool gen_node_path_cache = false;
	bool deep_search_warned = false;
	List<Node *> stray_instances; // Nodes where instantiation failed (because something is missing).
	HashMap<Node *, HashMap<Ref<Resource>, Ref<Resource>>> resources_local_to_scenes; // Record the mappings in sub-scenes.
	LocalVector<SceneState::DeferredNodePathProperties> deferred_node_paths;

	// Stepped only: the built nodes belong to the instantiation until `finish()` returns the root.
	Ref<PackedScene> scene;
	Ref<SceneState> state; // The state from `start()`: a scene reloaded meanwhile does not mix two states.
	LocalVector<Node *> nodes;
	bool failed = false;
	bool finished = false;

public:
	bool start(const Ref<PackedScene> &p_scene);
	// Builds the next `p_count` nodes. Returns false on failure.
	bool step(int p_count = 1);
	bool is_built() const { return scene.is_valid() && next >= int(nodes.size()); }
	// After the last node: resolves node paths and connections, as `PackedScene.instantiate()` does. The caller owns the root.
	Node *finish();
	int get_built_count() const { return next; }
	int get_node_count() const { return int(nodes.size()); }

	~SceneInstantiation();
};
