/**************************************************************************/
/*  environment_transition_area_internal.cpp                              */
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

#include "environment_transition_area_internal.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "scene/3d/world_environment.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"

LocalVector<EnvironmentTransitionAreaInternal *> EnvironmentTransitionAreaInternal::pending_areas;

void EnvironmentTransitionAreaInternal::_queue_update() {
	if (pending_areas.has(this)) {
		return;
	}
	if (pending_areas.is_empty()) {
		callable_mp_static(&EnvironmentTransitionAreaInternal::_update_pending).call_deferred();
	}
	pending_areas.push_back(this);
}

void EnvironmentTransitionAreaInternal::_update_pending() {
	struct TreeOrder {
		bool operator()(const EnvironmentTransitionAreaInternal *p_a, const EnvironmentTransitionAreaInternal *p_b) const {
			return p_b->node->is_greater_than(p_a->node);
		}
	};
	struct Start {
		ObjectID area;
		Event event;
	};

	LocalVector<EnvironmentTransitionAreaInternal *> areas;
	for (EnvironmentTransitionAreaInternal *area : pending_areas) {
		if (area->_can_check()) {
			areas.push_back(area);
		}
	}
	pending_areas.reset();
	areas.sort_custom<TreeOrder>();

	// Exits from the bottom of the tree to the top, then enters from the top to the bottom: the last one decides the look.
	LocalVector<Start> starts;
	for (uint32_t i = areas.size(); i > 0; i--) {
		if (areas[i - 1]->_take_event(EVENT_EXIT)) {
			starts.push_back({ areas[i - 1]->node->get_instance_id(), areas[i - 1]->events[EVENT_EXIT] });
		}
	}
	for (EnvironmentTransitionAreaInternal *area : areas) {
		if (area->_take_event(EVENT_ENTER)) {
			starts.push_back({ area->node->get_instance_id(), area->events[EVENT_ENTER] });
		}
	}

	for (const Start &start : starts) {
		// A script that hears of an added node may have removed an area meanwhile.
		const Node *area = ObjectDB::get_instance<Node>(start.area);
		if (area && area->is_inside_tree()) {
			_start_event(area, start.event);
		}
	}
}

bool EnvironmentTransitionAreaInternal::_can_check() const {
	return resume_wait_frames == 0 && node->can_process(); // False outside the tree, too.
}

// Returns true once when the count has reached or left the required number.
bool EnvironmentTransitionAreaInternal::_take_event(int p_event) {
	const bool reached = inside_bodies >= required_bodies;
	if (reached == entered || reached != (p_event == EVENT_ENTER)) {
		return false;
	}
	entered = reached;
	return true;
}

WorldEnvironment *EnvironmentTransitionAreaInternal::_find_or_add_world_environment(const Node *p_area) {
	SceneTree *tree = p_area->get_tree();
	const Ref<World3D> world_3d = p_area->get_viewport()->find_world_3d();
	WorldEnvironment *world_environment = Object::cast_to<WorldEnvironment>(tree->get_first_node_in_group("_world_environment_" + itos(world_3d->get_scenario().get_id())));
	if (world_environment) {
		return world_environment;
	}

	// The current scene, unless the area is in a viewport with a world of its own.
	Node *home = tree->get_current_scene();
	if (!home || !home->is_inside_tree() || home->get_viewport()->find_world_3d() != world_3d) {
		home = p_area->get_viewport();
	}
	world_environment = memnew(WorldEnvironment);
	home->add_child(world_environment, false, Node::INTERNAL_MODE_BACK);
	return world_environment;
}

void EnvironmentTransitionAreaInternal::_start_event(const Node *p_area, const Event &p_event) {
	if (p_event.environment.is_valid()) {
		_find_or_add_world_environment(p_area)->transition_to(p_event.environment, p_event.transition);
	}
}

void EnvironmentTransitionAreaInternal::set_environment(int p_event, const Ref<Environment> &p_environment) {
	Ref<Environment> &environment = events[p_event].environment;
	if (environment == p_environment) {
		return;
	}

#ifdef TOOLS_ENABLED
	// The warning about the background mode. Both events may name the same environment.
	const Callable update_warnings = callable_mp(node, &Node::update_configuration_warnings);
	if (environment.is_valid() && environment->is_connected(CoreStringName(property_list_changed), update_warnings)) {
		environment->disconnect(CoreStringName(property_list_changed), update_warnings);
	}
	if (p_environment.is_valid() && Engine::get_singleton()->is_editor_hint()) {
		p_environment->connect(CoreStringName(property_list_changed), update_warnings, Object::CONNECT_REFERENCE_COUNTED);
	}
#endif // TOOLS_ENABLED

	environment = p_environment;
	node->update_configuration_warnings();
}

void EnvironmentTransitionAreaInternal::set_required_bodies(int p_count) {
	required_bodies = MAX(1, p_count);
	if (!_can_check()) {
		return; // It counts at the next check.
	}
	for (int i = 0; i < EVENT_MAX; i++) {
		if (_take_event(i)) {
			_start_event(node, events[i]);
			return;
		}
	}
}

void EnvironmentTransitionAreaInternal::change_inside_bodies(int p_change) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	inside_bodies += p_change;
	_queue_update();
}

void EnvironmentTransitionAreaInternal::notification(int p_what) {
	switch (p_what) {
		case Node::NOTIFICATION_ENTER_TREE: {
			// The physics server reports the bodies inside again.
			pending_areas.erase(this);
			inside_bodies = 0;
			entered = false;
			resume_wait_frames = 0;
			node->set_physics_process_internal(false);
		} break;

		case Node::NOTIFICATION_UNPAUSED:
		case Node::NOTIFICATION_UNSUSPENDED:
		case Node::NOTIFICATION_ENABLED: {
			// A switched off area forgets its bodies: they are back after two physics frames.
			if (node->is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
				resume_wait_frames = 2;
				node->set_physics_process_internal(true);
			}
		} break;

		case Node::NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			// Only processed during this wait. In a pause the physics servers stand still and report no body.
			if (node->get_tree()->is_paused()) {
				break;
			}
			resume_wait_frames--;
			if (resume_wait_frames <= 0) {
				resume_wait_frames = 0;
				node->set_physics_process_internal(false);
				_queue_update();
			}
		} break;
	}
}

void EnvironmentTransitionAreaInternal::add_warnings(PackedStringArray &r_warnings) const {
	if (events[EVENT_ENTER].environment.is_null() && events[EVENT_EXIT].environment.is_null()) {
		r_warnings.push_back(RTR("On Enter and On Exit have no Environment, so this area changes nothing. Set an Environment in one of them."));
	}
}

EnvironmentTransitionAreaInternal::EnvironmentTransitionAreaInternal(Node *p_node) :
		node(p_node) {
}

EnvironmentTransitionAreaInternal::~EnvironmentTransitionAreaInternal() {
	pending_areas.erase(this);
}
