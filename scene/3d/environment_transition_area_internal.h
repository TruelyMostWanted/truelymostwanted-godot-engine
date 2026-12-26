/**************************************************************************/
/*  environment_transition_area_internal.h                                */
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

#include "core/templates/local_vector.h"
#include "scene/resources/environment.h"
#include "scene/resources/environment_transition.h"

class Node;
class WorldEnvironment;

// The fields and the trigger of EnvironmentTransitionArea2D and EnvironmentTransitionArea3D, a member of each.
struct EnvironmentTransitionAreaInternal {
	enum {
		EVENT_ENTER,
		EVENT_EXIT,
		EVENT_MAX,
	};

	struct Event {
		Ref<Environment> environment;
		Ref<EnvironmentTransition> transition;
	};

private:
	Node *node = nullptr; // The area that holds this struct.
	Event events[EVENT_MAX];
	int32_t required_bodies = 1;
	int32_t inside_bodies = 0;
	int32_t resume_wait_frames = 0; // Physics frames until the check after the area can process again.
	bool entered = false; // The last event was On Enter.

	// Every area whose count changed in this frame, 2D and 3D, so one order holds for both.
	static LocalVector<EnvironmentTransitionAreaInternal *> pending_areas;

	void _queue_update();
	static void _update_pending();

	bool _can_check() const;
	bool _take_event(int p_event);
	static WorldEnvironment *_find_or_add_world_environment(const Node *p_area);
	static void _start_event(const Node *p_area, const Event &p_event);

public:
	void set_environment(int p_event, const Ref<Environment> &p_environment);
	Ref<Environment> get_environment(int p_event) const { return events[p_event].environment; }

	void set_transition(int p_event, const Ref<EnvironmentTransition> &p_transition) { events[p_event].transition = p_transition; }
	Ref<EnvironmentTransition> get_transition(int p_event) const { return events[p_event].transition; }

	void set_required_bodies(int p_count);
	int get_required_bodies() const { return required_bodies; }

	void change_inside_bodies(int p_change);
	void notification(int p_what);
	void add_warnings(PackedStringArray &r_warnings) const;

	explicit EnvironmentTransitionAreaInternal(Node *p_node);
	~EnvironmentTransitionAreaInternal();
};
