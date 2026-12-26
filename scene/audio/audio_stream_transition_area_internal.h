/**************************************************************************/
/*  audio_stream_transition_area_internal.h                               */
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

#include "core/string/node_path.h"
#include "core/templates/local_vector.h"
#include "scene/audio/audio_command.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_transition.h"

class Node;
class PropertyListHelper;

// The rows and the trigger of AudioStreamTransitionArea2D and AudioStreamTransitionArea3D.
class AudioStreamTransitionAreaInternal {
public:
	// Saved in scenes, never renumbered. Both nodes repeat the names, because an enum is bound to one class.
	enum Action {
		ACTION_CHANGE_STREAM,
		ACTION_FADE_OUT,
		ACTION_RUN_COMMAND,
		ACTION_MAX,
	};

	enum Event {
		EVENT_ENTER,
		EVENT_EXIT,
		EVENT_MAX,
	};

	// What an event does to one player: a row in the Inspector.
	struct Change {
		NodePath player;
		Ref<AudioStream> stream;
		Ref<AudioStreamTransition> transition;
		Ref<AudioCommand> command;
		Action action = ACTION_CHANGE_STREAM;
	};

private:
	enum Field {
		FIELD_PLAYER,
		FIELD_ACTION,
		FIELD_STREAM,
		FIELD_TRANSITION,
		FIELD_COMMAND,
		FIELD_MAX,
	};

	Node *node = nullptr; // The area that owns this object.
	LocalVector<Change> changes[EVENT_MAX];
	int required_bodies = 1;
	int inside_bodies = 0;
	int resume_wait_frames = 0; // Physics frames until the check after the area can process again.
	bool entered = false; // The last event was On Enter.

	// Every area whose count changed in this frame, 2D and 3D, so one order holds for both.
	static LocalVector<AudioStreamTransitionAreaInternal *> pending_areas;

	static PropertyInfo _get_field_info(Field p_field);
	static bool _is_field_used(Field p_field, Action p_action);

	bool _find_field(const StringName &p_name, Event &r_event, int &r_row, Field &r_field) const;
	int _find_row(Event p_event, const NodePath &p_player) const;
	void _set_change(Event p_event, const Change &p_change);
	void _set_command(Change &r_change, const Ref<AudioCommand> &p_command);
	void _rows_changed();

	void _queue_update();
	static void _update_pending();
	bool _can_check() const;
	bool _take_event(Event p_event);
	static void _start_event(ObjectID p_area_id, Event p_event, const LocalVector<Change> &p_changes);

	bool _is_player_set(const NodePath &p_player) const;

public:
	static void register_row_documentation(const StringName &p_class, PropertyListHelper *p_helpers);

	bool set(const StringName &p_name, const Variant &p_value);
	bool get(const StringName &p_name, Variant &r_ret) const;
	void get_property_list(List<PropertyInfo> *p_list) const;

	void set_change_count(Event p_event, int p_count);
	int get_change_count(Event p_event) const { return changes[p_event].size(); }
	void swap_changes(Event p_event, int p_a, int p_b);

	void set_stream(Event p_event, const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition);
	void set_fade_out(Event p_event, const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition);
	void set_command(Event p_event, const NodePath &p_player, const Ref<AudioCommand> &p_command);
	void remove_change(Event p_event, const NodePath &p_player);
	Ref<AudioStream> get_stream(Event p_event, const NodePath &p_player) const;

	void set_required_bodies(int p_count);
	int get_required_bodies() const { return required_bodies; }

	void change_inside_bodies(int p_change);
	void notification(int p_what);
	void add_warnings(PackedStringArray &r_warnings) const;
	static bool is_player(const Node *p_node);

	explicit AudioStreamTransitionAreaInternal(Node *p_node);
	~AudioStreamTransitionAreaInternal();
};
