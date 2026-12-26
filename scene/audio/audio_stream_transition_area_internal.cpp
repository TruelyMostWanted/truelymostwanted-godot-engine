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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/property_list_helper.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

static constexpr const char *TRANSITION_AREA_ROW_PREFIXES[] = { "enter_changes/", "exit_changes/" }; // In the order of Event.
static constexpr const char *TRANSITION_AREA_EVENT_NAMES[] = { "On Enter", "On Exit" };

LocalVector<AudioStreamTransitionAreaInternal *> AudioStreamTransitionAreaInternal::pending_areas;

// Runs the change if the node is a player of this class. A signal of the player may free it, so it is not used afterwards.
template <typename T>
static bool _transition_area_change_player(Node *p_node, const AudioStreamTransitionAreaInternal::Change &p_change) {
	T *player = Object::cast_to<T>(p_node);
	if (!player) {
		return false;
	}
	switch (p_change.action) {
		case AudioStreamTransitionAreaInternal::ACTION_CHANGE_STREAM:
			player->transition_to(p_change.stream, p_change.transition);
			break;
		case AudioStreamTransitionAreaInternal::ACTION_FADE_OUT:
			if (p_change.transition.is_null()) {
				player->fade_out(1.0f);
			} else {
				const bool is_cut = p_change.transition->get_mode() == AudioStreamTransition::MODE_CUT;
				player->fade_out(is_cut ? 0.0f : p_change.transition->get_fade_out_duration(), p_change.transition->get_curve());
			}
			break;
		case AudioStreamTransitionAreaInternal::ACTION_RUN_COMMAND:
			player->execute(p_change.command); // It prints its own error.
			break;
		case AudioStreamTransitionAreaInternal::ACTION_MAX:
			break;
	}
	return true;
}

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
	int row = _find_row(p_event, p_change.player);
	if (row < 0) {
		row = changes[p_event].size();
		changes[p_event].push_back(Change());
	}
	Change &change = changes[p_event][row];
	_set_command(change, p_change.command);
	change = p_change;
	_rows_changed();
}

void AudioStreamTransitionAreaInternal::_set_command(Change &r_change, const Ref<AudioCommand> &p_command) {
#ifdef TOOLS_ENABLED
	// The warning about a command that no player runs. Several rows may name the same command.
	const Callable update_warnings = callable_mp(node, &Node::update_configuration_warnings);
	if (r_change.command.is_valid() && r_change.command->is_connected(CoreStringName(changed), update_warnings)) {
		r_change.command->disconnect(CoreStringName(changed), update_warnings);
	}
	if (p_command.is_valid() && Engine::get_singleton()->is_editor_hint()) {
		p_command->connect(CoreStringName(changed), update_warnings, Object::CONNECT_REFERENCE_COUNTED);
	}
#endif // TOOLS_ENABLED

	r_change.command = p_command;
}

void AudioStreamTransitionAreaInternal::_rows_changed() {
	node->notify_property_list_changed();
	node->update_configuration_warnings();
}

void AudioStreamTransitionAreaInternal::_queue_update() {
	if (pending_areas.has(this)) {
		return;
	}
	if (pending_areas.is_empty()) {
		callable_mp_static(&AudioStreamTransitionAreaInternal::_update_pending).call_deferred();
	}
	pending_areas.push_back(this);
}

void AudioStreamTransitionAreaInternal::_update_pending() {
	struct TreeOrder {
		bool operator()(const AudioStreamTransitionAreaInternal *p_a, const AudioStreamTransitionAreaInternal *p_b) const {
			return p_b->node->is_greater_than(p_a->node);
		}
	};
	struct Start {
		ObjectID area_id;
		Event event = EVENT_ENTER;
		LocalVector<Change> changes;
	};

	LocalVector<AudioStreamTransitionAreaInternal *> areas;
	for (AudioStreamTransitionAreaInternal *area : pending_areas) {
		if (area->_can_check()) {
			areas.push_back(area);
		}
	}
	pending_areas.reset();
	areas.sort_custom<TreeOrder>();

	// Exits from the bottom of the tree to the top, then enters from the top to the bottom: the last call to a player wins.
	LocalVector<Start> starts;
	for (uint32_t i = areas.size(); i > 0; i--) {
		AudioStreamTransitionAreaInternal *area = areas[i - 1];
		if (area->_take_event(EVENT_EXIT)) {
			starts.push_back({ area->node->get_instance_id(), EVENT_EXIT, LocalVector<Change>(area->changes[EVENT_EXIT]) });
		}
	}
	for (AudioStreamTransitionAreaInternal *area : areas) {
		if (area->_take_event(EVENT_ENTER)) {
			starts.push_back({ area->node->get_instance_id(), EVENT_ENTER, LocalVector<Change>(area->changes[EVENT_ENTER]) });
		}
	}

	for (const Start &start : starts) {
		_start_event(start.area_id, start.event, start.changes);
	}
}

bool AudioStreamTransitionAreaInternal::_can_check() const {
	return resume_wait_frames == 0 && node->can_process(); // False outside the tree, too.
}

// Returns true once when the count has reached or left the required number.
bool AudioStreamTransitionAreaInternal::_take_event(Event p_event) {
	const bool reached = inside_bodies >= required_bodies;
	if (reached == entered || reached != (p_event == EVENT_ENTER)) {
		return false;
	}
	entered = reached;
	return true;
}

// Takes a copy of the rows. A script that hears of a changed player may change or free the area and other players.
void AudioStreamTransitionAreaInternal::_start_event(ObjectID p_area_id, Event p_event, const LocalVector<Change> &p_changes) {
	for (uint32_t i = 0; i < p_changes.size(); i++) {
		const Node *area = ObjectDB::get_instance<Node>(p_area_id);
		if (!area || !area->is_inside_tree()) {
			return;
		}

		const Change &change = p_changes[i];
		Node *player = change.player.is_empty() ? nullptr : area->get_node_or_null(change.player);
		String missing;
		if (!is_player(player)) {
			missing = change.player.is_empty() ? String("no player is set") : vformat("there is no audio player at '%s'", String(change.player));
		} else if (change.action == ACTION_CHANGE_STREAM && change.stream.is_null()) {
			missing = "no stream is set";
		} else if (change.action == ACTION_RUN_COMMAND && change.command.is_null()) {
			missing = "no command is set";
		}
		if (!missing.is_empty()) {
			ERR_PRINT(vformat("The area '%s', %s, row %d: %s. The row was skipped.", String(area->get_path()), TRANSITION_AREA_EVENT_NAMES[p_event], i + 1, missing));
			continue;
		}

		if (_transition_area_change_player<AudioStreamPlayer>(player, change)) {
			continue;
		}
#ifndef _2D_DISABLED
		if (_transition_area_change_player<AudioStreamPlayer2D>(player, change)) {
			continue;
		}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
		_transition_area_change_player<AudioStreamPlayer3D>(player, change);
#endif // _3D_DISABLED
	}
}

bool AudioStreamTransitionAreaInternal::is_player(const Node *p_node) {
	if (Object::cast_to<AudioStreamPlayer>(p_node)) {
		return true;
	}
#ifndef _2D_DISABLED
	if (Object::cast_to<AudioStreamPlayer2D>(p_node)) {
		return true;
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (Object::cast_to<AudioStreamPlayer3D>(p_node)) {
		return true;
	}
#endif // _3D_DISABLED
	return false;
}

// For the warnings. An autoload is not in the edited scene, so its path is only compared with the project settings.
bool AudioStreamTransitionAreaInternal::_is_player_set(const NodePath &p_player) const {
	if (p_player.is_empty()) {
		return false;
	}
	if (p_player.is_absolute()) {
		return p_player.get_name_count() >= 2 && p_player.get_name(0) == SNAME("root") && ProjectSettings::get_singleton()->has_autoload(p_player.get_name(1));
	}
	return is_player(node->get_node_or_null(p_player));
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
			node->update_configuration_warnings();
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
			node->update_configuration_warnings();
			break;
		case FIELD_TRANSITION:
			change.transition = p_value;
			break;
		case FIELD_COMMAND:
			_set_command(change, p_value);
			node->update_configuration_warnings();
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
	for (int i = p_count; i < old_count; i++) {
		_set_command(changes[p_event][i], Ref<AudioCommand>());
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
	_set_command(changes[p_event][row], Ref<AudioCommand>());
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
	if (!_can_check()) {
		return; // It counts at the next check.
	}
	for (const Event event : { EVENT_ENTER, EVENT_EXIT }) {
		if (_take_event(event)) {
			const LocalVector<Change> rows(changes[event]);
			_start_event(node->get_instance_id(), event, rows);
			return; // The area may be freed now.
		}
	}
}

void AudioStreamTransitionAreaInternal::change_inside_bodies(int p_change) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	inside_bodies += p_change;
	_queue_update();
}

void AudioStreamTransitionAreaInternal::notification(int p_what) {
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

void AudioStreamTransitionAreaInternal::add_warnings(PackedStringArray &r_warnings) const {
	if (changes[EVENT_ENTER].is_empty() && changes[EVENT_EXIT].is_empty()) {
		r_warnings.push_back(RTR("On Enter and On Exit have no rows, so this area changes nothing. Add a player to one of them."));
	}

	const String event_names[EVENT_MAX] = { RTR("On Enter"), RTR("On Exit") };
	for (int event = 0; event < EVENT_MAX; event++) {
		for (uint32_t i = 0; i < changes[event].size(); i++) {
			const Change &change = changes[event][i];
			if (!_is_player_set(change.player)) {
				r_warnings.push_back(vformat(RTR("%s, row %d: no player is set."), event_names[event], i + 1));
			}
			if (change.action == ACTION_CHANGE_STREAM && change.stream.is_null()) {
				r_warnings.push_back(vformat(RTR("%s, row %d: no stream is set."), event_names[event], i + 1));
			}
			if (change.action != ACTION_RUN_COMMAND) {
				continue;
			}
			if (change.command.is_null()) {
				r_warnings.push_back(vformat(RTR("%s, row %d: no command is set."), event_names[event], i + 1));
			} else if (!(AudioCommand::get_command_places(change.command->get_command()) & AudioCommand::PLACE_PLAYER)) {
				r_warnings.push_back(vformat(RTR("%s, row %d: the command \"%s\" does not work on an audio player. Choose another command."), event_names[event], i + 1, AudioCommand::get_command_label(change.command->get_command())));
			}
		}
	}
}

AudioStreamTransitionAreaInternal::AudioStreamTransitionAreaInternal(Node *p_node) :
		node(p_node) {
}

AudioStreamTransitionAreaInternal::~AudioStreamTransitionAreaInternal() {
	pending_areas.erase(this);
}
