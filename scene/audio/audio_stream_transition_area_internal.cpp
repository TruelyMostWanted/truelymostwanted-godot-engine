/**************************************************************************/
/*  audio_stream_transition_area_internal.cpp                             */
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

#include "audio_stream_transition_area_internal.h"

#include "scene/main/node.h"
#include "scene/property_list_helper.h"

static constexpr const char *TRANSITION_AREA_ROW_PREFIXES[] = { "enter_changes/", "exit_changes/" }; // In the order of Event.

PropertyInfo AudioStreamTransitionAreaInternal::_get_field_info(Field p_field) {
	switch (p_field) {
		case FIELD_PLAYER:
			return PropertyInfo(Variant::NODE_PATH, "player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D");
		case FIELD_ACTION:
			return PropertyInfo(Variant::INT, "action", PROPERTY_HINT_ENUM, "Change Stream,Fade Out,Run Command");
		case FIELD_STREAM:
			return PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static());
		case FIELD_TRANSITION:
			return PropertyInfo(Variant::OBJECT, "transition", PROPERTY_HINT_RESOURCE_TYPE, AudioStreamTransition::get_class_static());
		case FIELD_COMMAND:
			return PropertyInfo(Variant::OBJECT, "command", PROPERTY_HINT_RESOURCE_TYPE, AudioCommand::get_class_static());
		case FIELD_MAX:
			break;
	}
	return PropertyInfo();
}

bool AudioStreamTransitionAreaInternal::_is_field_used(Field p_field, Action p_action) {
	switch (p_field) {
		case FIELD_STREAM:
			return p_action == ACTION_CHANGE_STREAM;
		case FIELD_TRANSITION:
			return p_action != ACTION_RUN_COMMAND;
		case FIELD_COMMAND:
			return p_action == ACTION_RUN_COMMAND;
		default:
			return true;
	}
}

// Finds what a name like "enter_changes/0/stream" means.
bool AudioStreamTransitionAreaInternal::_find_field(const StringName &p_name, Event &r_event, int &r_row, Field &r_field) const {
	const String name = p_name;
	for (int event = 0; event < EVENT_MAX; event++) {
		if (!name.begins_with(TRANSITION_AREA_ROW_PREFIXES[event])) {
			continue;
		}
		const String row = name.get_slicec('/', 1);
		if (!row.is_valid_int() || row.to_int() < 0 || row.to_int() >= int(changes[event].size())) {
			return false;
		}
		const String field_name = name.get_slicec('/', 2);
		for (int field = 0; field < FIELD_MAX; field++) {
			if (field_name == _get_field_info(Field(field)).name) {
				r_event = Event(event);
				r_row = row.to_int();
				r_field = Field(field);
				return true;
			}
		}
	}
	return false;
}

int AudioStreamTransitionAreaInternal::_find_row(Event p_event, const NodePath &p_player) const {
	for (uint32_t i = 0; i < changes[p_event].size(); i++) {
		if (changes[p_event][i].player == p_player) {
			return i;
		}
	}
	return -1;
}

// Replaces the change of the same player or adds a row at the end.
void AudioStreamTransitionAreaInternal::_set_change(Event p_event, const Change &p_change) {
	const int row = _find_row(p_event, p_change.player);
	if (row < 0) {
		changes[p_event].push_back(p_change);
	} else {
		changes[p_event][row] = p_change;
	}
	_rows_changed();
}

void AudioStreamTransitionAreaInternal::_rows_changed() {
	node->notify_property_list_changed();
}

// Only for the class reference: the tooltips of the rows. The rows themselves are read and written below.
void AudioStreamTransitionAreaInternal::register_row_documentation(const StringName &p_class, PropertyListHelper *p_helpers) {
	for (int event = 0; event < EVENT_MAX; event++) {
		p_helpers[event].set_prefix(TRANSITION_AREA_ROW_PREFIXES[event]);
		for (int field = 0; field < FIELD_MAX; field++) {
			Variant default_value = Ref<Resource>();
			if (field == FIELD_PLAYER) {
				default_value = NodePath();
			} else if (field == FIELD_ACTION) {
				default_value = int(event == EVENT_EXIT ? ACTION_FADE_OUT : ACTION_CHANGE_STREAM);
			}
			p_helpers[event].register_property(_get_field_info(Field(field)), default_value);
		}
		PropertyListHelper::register_base_helper(p_class, &p_helpers[event]);
	}
}

bool AudioStreamTransitionAreaInternal::set(const StringName &p_name, const Variant &p_value) {
	Event event = EVENT_ENTER;
	int row = 0;
	Field field = FIELD_MAX;
	if (!_find_field(p_name, event, row, field)) {
		return false;
	}

	Change &change = changes[event][row];
	switch (field) {
		case FIELD_PLAYER:
			change.player = p_value;
			break;
		case FIELD_ACTION: {
			const int action = p_value;
			ERR_FAIL_INDEX_V_MSG(action, int(ACTION_MAX), false, vformat("%d is not an action of an area. Nothing was changed.", action));
			if (int(change.action) != action) {
				change.action = Action(action);
				_rows_changed(); // Another action shows other fields.
			}
		} break;
		case FIELD_STREAM:
			change.stream = p_value;
			break;
		case FIELD_TRANSITION:
			change.transition = p_value;
			break;
		case FIELD_COMMAND:
			change.command = p_value;
			break;
		case FIELD_MAX:
			break;
	}
	return true;
}

bool AudioStreamTransitionAreaInternal::get(const StringName &p_name, Variant &r_ret) const {
	Event event = EVENT_ENTER;
	int row = 0;
	Field field = FIELD_MAX;
	if (!_find_field(p_name, event, row, field)) {
		return false;
	}

	const Change &change = changes[event][row];
	switch (field) {
		case FIELD_PLAYER:
			r_ret = change.player;
			break;
		case FIELD_ACTION:
			r_ret = int(change.action);
			break;
		case FIELD_STREAM:
			r_ret = change.stream;
			break;
		case FIELD_TRANSITION:
			r_ret = change.transition;
			break;
		case FIELD_COMMAND:
			r_ret = change.command;
			break;
		case FIELD_MAX:
			break;
	}
	return true;
}

void AudioStreamTransitionAreaInternal::get_property_list(List<PropertyInfo> *p_list) const {
	for (int event = 0; event < EVENT_MAX; event++) {
		for (uint32_t row = 0; row < changes[event].size(); row++) {
			for (int field = 0; field < FIELD_MAX; field++) {
				PropertyInfo info = _get_field_info(Field(field));
				info.name = TRANSITION_AREA_ROW_PREFIXES[event] + itos(row) + "/" + info.name;
				if (!_is_field_used(Field(field), changes[event][row].action)) {
					info.usage = PROPERTY_USAGE_NO_EDITOR; // Hidden, but kept and saved.
				}
				p_list->push_back(info);
			}
		}
	}
}

void AudioStreamTransitionAreaInternal::set_change_count(Event p_event, int p_count) {
	ERR_FAIL_COND_MSG(p_count < 0, vformat("An area cannot have %d changes. Nothing was changed.", p_count));
	const int old_count = changes[p_event].size();
	if (p_count == old_count) {
		return;
	}
	changes[p_event].resize(p_count);
	for (int i = old_count; i < p_count; i++) {
		changes[p_event][i].action = p_event == EVENT_EXIT ? ACTION_FADE_OUT : ACTION_CHANGE_STREAM;
	}
	_rows_changed();
}

// The Inspector moves, inserts and removes rows with it. Its undo of a removal names one row too many, that one is skipped.
void AudioStreamTransitionAreaInternal::swap_changes(Event p_event, int p_a, int p_b) {
	const int count = changes[p_event].size();
	if (p_a < 0 || p_b < 0 || p_a >= count || p_b >= count) {
		return;
	}
	SWAP(changes[p_event][p_a], changes[p_event][p_b]);
	_rows_changed();
}

void AudioStreamTransitionAreaInternal::set_stream(Event p_event, const NodePath &p_player, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	ERR_FAIL_COND_MSG(p_player.is_empty(), "The path of the player is empty. Nothing was changed.");
	ERR_FAIL_COND_MSG(p_stream.is_null(), "The stream is null. Nothing was changed. To make the player silent, set a fade out.");
	Change change;
	change.player = p_player;
	change.stream = p_stream;
	change.transition = p_transition;
	_set_change(p_event, change);
}

void AudioStreamTransitionAreaInternal::set_fade_out(Event p_event, const NodePath &p_player, const Ref<AudioStreamTransition> &p_transition) {
	ERR_FAIL_COND_MSG(p_player.is_empty(), "The path of the player is empty. Nothing was changed.");
	Change change;
	change.player = p_player;
	change.transition = p_transition;
	change.action = ACTION_FADE_OUT;
	_set_change(p_event, change);
}

void AudioStreamTransitionAreaInternal::set_command(Event p_event, const NodePath &p_player, const Ref<AudioCommand> &p_command) {
	ERR_FAIL_COND_MSG(p_player.is_empty(), "The path of the player is empty. Nothing was changed.");
	ERR_FAIL_COND_MSG(p_command.is_null(), "The audio command is null. Nothing was changed.");
	Change change;
	change.player = p_player;
	change.command = p_command;
	change.action = ACTION_RUN_COMMAND;
	_set_change(p_event, change);
}

void AudioStreamTransitionAreaInternal::remove_change(Event p_event, const NodePath &p_player) {
	const int row = _find_row(p_event, p_player);
	if (row < 0) {
		return;
	}
	changes[p_event].remove_at(row);
	_rows_changed();
}

Ref<AudioStream> AudioStreamTransitionAreaInternal::get_stream(Event p_event, const NodePath &p_player) const {
	const int row = _find_row(p_event, p_player);
	// A row of another action may still hold a stream that is not used.
	if (row < 0 || changes[p_event][row].action != ACTION_CHANGE_STREAM) {
		return Ref<AudioStream>();
	}
	return changes[p_event][row].stream;
}

void AudioStreamTransitionAreaInternal::set_required_bodies(int p_count) {
	required_bodies = MAX(1, p_count);
}

AudioStreamTransitionAreaInternal::AudioStreamTransitionAreaInternal(Node *p_node) :
		node(p_node) {
}
