/**************************************************************************/
/*  command_server_cheats.cpp                                             */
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

// Cheat codes of the CommandServer (#647): registry, the event index and the matcher.

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/command_server.h"
#include "core/os/os.h"

// Event keys of the cheat index: the kind in the top byte, the code below. A key event has up to three (keycode,
// physical keycode, label); a stored key adds all it has, so the lookup finds it whichever way it was recorded.
enum CheatKeyKind : uint64_t {
	CHEAT_KEY_KEYCODE = 1,
	CHEAT_KEY_PHYSICAL = 2,
	CHEAT_KEY_LABEL = 3,
	CHEAT_KEY_MOUSE_BUTTON = 4,
	CHEAT_KEY_JOYPAD_BUTTON = 5,
	CHEAT_KEY_JOYPAD_MOTION = 6,
};

static constexpr uint64_t _cheat_key(CheatKeyKind p_kind, uint64_t p_code) {
	return (uint64_t(p_kind) << 56) | p_code;
}

static uint32_t _modifier_of_key(Key p_keycode) {
	switch (p_keycode) {
		case Key::SHIFT:
			return (uint32_t)KeyModifierMask::SHIFT;
		case Key::CTRL:
			return (uint32_t)KeyModifierMask::CTRL;
		case Key::ALT:
			return (uint32_t)KeyModifierMask::ALT;
		case Key::META:
			return (uint32_t)KeyModifierMask::META;
		default:
			return 0;
	}
}

int CommandServer::_cheat_event_keys(const Ref<InputEvent> &p_event, int p_motion_direction, uint64_t *r_keys) {
	if (const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr())) {
		int count = 0;
		if (key->get_keycode() != Key::NONE) {
			r_keys[count++] = _cheat_key(CHEAT_KEY_KEYCODE, (uint64_t)key->get_keycode());
		}
		if (key->get_physical_keycode() != Key::NONE) {
			r_keys[count++] = _cheat_key(CHEAT_KEY_PHYSICAL, (uint64_t)key->get_physical_keycode());
		}
		if (key->get_key_label() != Key::NONE) {
			r_keys[count++] = _cheat_key(CHEAT_KEY_LABEL, (uint64_t)key->get_key_label());
		}
		return count;
	}
	if (const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr())) {
		r_keys[0] = _cheat_key(CHEAT_KEY_MOUSE_BUTTON, (uint64_t)button->get_button_index());
		return 1;
	}
	if (const InputEventJoypadButton *button = Object::cast_to<InputEventJoypadButton>(p_event.ptr())) {
		r_keys[0] = _cheat_key(CHEAT_KEY_JOYPAD_BUTTON, (uint64_t)button->get_button_index());
		return 1;
	}
	if (const InputEventJoypadMotion *motion = Object::cast_to<InputEventJoypadMotion>(p_event.ptr())) {
		const int direction = p_motion_direction != 0 ? p_motion_direction : (motion->get_axis_value() < 0 ? -1 : 1);
		r_keys[0] = _cheat_key(CHEAT_KEY_JOYPAD_MOTION, (uint64_t)motion->get_axis() * 2 + (direction < 0 ? 1 : 0));
		return 1;
	}
	return 0;
}

void CommandServer::_mark_cheats_dirty() {
	MutexLock lock(mutex);
	cheat_index_dirty.store(true);
}

void CommandServer::_load_project_cheat_codes() {
	LocalVector<Ref<CheatCode>> loaded;
	{
		MutexLock lock(mutex);
		if (project_cheats_loaded.load()) {
			return;
		}
		project_cheats_loaded.store(true);
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings) {
		return;
	}
	List<PropertyInfo> properties;
	settings->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (!property.name.begins_with(CheatCode::SETTING_PREFIX)) {
			continue;
		}
		const Variant value = settings->get_setting(property.name);
		if (value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		loaded.push_back(CheatCode::from_dictionary(property.name.trim_prefix(CheatCode::SETTING_PREFIX), value));
	}
	MutexLock lock(mutex);
	for (const Ref<CheatCode> &code : loaded) {
		bool taken = false;
		for (const Ref<CheatCode> &existing : cheat_codes) {
			taken = taken || existing->get_code_name() == code->get_code_name();
		}
		if (!taken) {
			cheat_codes.push_back(code);
		}
	}
	cheat_index_dirty.store(true);
}

void CommandServer::_reset_cheat(CheatState &r_state) {
	if (r_state.progress > 0) {
		r_state.progress = 0;
		cheats_in_progress--;
	}
}

void CommandServer::_update_cheat_index() {
	LocalVector<Ref<Resource>> old_watched;
	LocalVector<Ref<Resource>> new_watched;
	{
		MutexLock lock(mutex);
		if (!cheat_index_dirty.load()) {
			return;
		}
		cheat_index_dirty.store(false);
		cheat_states.clear();
		cheat_index.clear();
		cheats_in_progress = 0;
		uint64_t keys[3];
		for (const Ref<CheatCode> &code : cheat_codes) {
			new_watched.push_back(code);
			CheatState state;
			state.code = code;
			const TypedArray<CheatStep> steps = code->get_steps();
			for (const Variant &value : steps) {
				const Ref<CheatStep> step = value;
				if (step.is_valid()) {
					new_watched.push_back(step);
					if (!step->is_empty()) {
						state.steps.push_back(step);
					}
				}
			}
			state.hold = code->get_hold();
			if (state.hold.is_valid()) {
				new_watched.push_back(state.hold);
				state.hold_required = state.hold->get_kind_mask();
				const Ref<InputEventKey> hold_key = state.hold->get_key();
				if (hold_key.is_valid()) {
					state.hold_modifiers = _modifier_of_key(hold_key->get_keycode()) | _modifier_of_key(hold_key->get_physical_keycode()) | (uint32_t)(KeyModifierMask)hold_key->get_modifiers_mask();
				}
			}
			if (state.steps.is_empty()) {
				continue;
			}
			state.step_usec = uint64_t(code->get_step_time() * 1000000.0);
			const uint32_t index = cheat_states.size();
			LocalVector<Ref<InputEvent>> events;
			for (const Ref<CheatStep> &step : state.steps) {
				events.push_back(step->get_key());
				events.push_back(step->get_mouse_button());
				events.push_back(step->get_joypad_button());
				events.push_back(step->get_joypad_motion());
			}
			if (state.hold.is_valid()) {
				events.push_back(state.hold->get_key());
				events.push_back(state.hold->get_mouse_button());
				events.push_back(state.hold->get_joypad_button());
				events.push_back(state.hold->get_joypad_motion());
			}
			for (const Ref<InputEvent> &event : events) {
				if (event.is_null()) {
					continue;
				}
				const int count = _cheat_event_keys(event, 0, keys);
				for (int i = 0; i < count; i++) {
					LocalVector<uint32_t> &codes = cheat_index[keys[i]];
					if (codes.is_empty() || codes[codes.size() - 1] != index) {
						codes.push_back(index);
					}
				}
			}
			cheat_states.push_back(state);
		}
		old_watched = cheat_watched;
		cheat_watched = new_watched;
	}
	// Connections outside the lock.
	const Callable dirty = callable_mp(this, &CommandServer::_mark_cheats_dirty);
	for (const Ref<Resource> &resource : old_watched) {
		if (resource->is_connected(CoreStringName(changed), dirty)) {
			resource->disconnect(CoreStringName(changed), dirty);
		}
	}
	for (const Ref<Resource> &resource : new_watched) {
		if (!resource->is_connected(CoreStringName(changed), dirty)) {
			resource->connect(CoreStringName(changed), dirty);
		}
	}
}

void CommandServer::add_cheat_code(const Ref<CheatCode> &p_code) {
	ERR_FAIL_COND_MSG(p_code.is_null(), "CommandServer: Cannot add a null CheatCode.");
	_load_project_cheat_codes();
	MutexLock lock(mutex);
	for (uint32_t i = 0; i < cheat_codes.size(); i++) {
		if (cheat_codes[i] == p_code || (!p_code->get_code_name().is_empty() && cheat_codes[i]->get_code_name() == p_code->get_code_name())) {
			cheats_fired.erase(cheat_codes[i]->get_instance_id());
			cheat_codes.remove_at(i);
			break;
		}
	}
	cheats_fired.erase(p_code->get_instance_id());
	cheat_codes.push_back(p_code);
	cheat_index_dirty.store(true);
}

void CommandServer::remove_cheat_code(const Ref<CheatCode> &p_code) {
	MutexLock lock(mutex);
	if (cheat_codes.erase(p_code)) {
		cheats_fired.erase(p_code->get_instance_id());
		cheat_index_dirty.store(true);
	}
}

TypedArray<CheatCode> CommandServer::get_cheat_codes() {
	_load_project_cheat_codes();
	TypedArray<CheatCode> result;
	MutexLock lock(mutex);
	for (const Ref<CheatCode> &code : cheat_codes) {
		result.push_back(code);
	}
	return result;
}

bool CommandServer::process_cheat_input(const Ref<InputEvent> &p_event, uint64_t p_now_usec, bool p_skip) {
	if (p_event.is_null()) {
		return false;
	}
	if (!project_cheats_loaded.load()) {
		_load_project_cheat_codes();
	}
	if (cheat_index_dirty.load()) {
		_update_cheat_index();
	}

	// Pressed or released: a joypad stick counts when it crosses half of its range, once per direction.
	bool pressed = p_event->is_pressed();
	int motion_direction = 0;
	if (const InputEventJoypadMotion *motion = Object::cast_to<InputEventJoypadMotion>(p_event.ptr())) {
		const float value = motion->get_axis_value();
		const int direction = value >= 0.5f ? 1 : (value <= -0.5f ? -1 : 0);
		int &previous = joypad_directions[(uint32_t(motion->get_device() & 0xFFFF) << 8) | uint32_t(motion->get_axis())];
		if (direction == previous) {
			return false;
		}
		// A release (back to the middle) is reported in the direction that was pressed.
		motion_direction = direction != 0 ? direction : previous;
		pressed = direction != 0;
		previous = direction;
	} else if (p_event->is_echo()) {
		return false;
	}

	uint64_t keys[3];
	const int key_count = _cheat_event_keys(p_event, motion_direction, keys);
	if (key_count == 0) {
		return false; // Mouse motion, touch, actions: never part of a code.
	}
	LocalVector<Ref<CheatCode>> matched;
	{
		MutexLock lock(mutex);
		// Codes to look at: all while one is in progress (a wrong press resets it), else the ones using this event.
		cheat_visit.clear();
		if (cheats_in_progress > 0) {
			for (uint32_t i = 0; i < cheat_states.size(); i++) {
				cheat_visit.push_back(i);
			}
		} else {
			for (int i = 0; i < key_count; i++) {
				const LocalVector<uint32_t> *codes = cheat_index.getptr(keys[i]);
				if (!codes) {
					continue;
				}
				for (uint32_t index : *codes) {
					if (!cheat_visit.has(index)) {
						cheat_visit.push_back(index);
					}
				}
			}
		}
		if (cheat_visit.is_empty() || p_skip) {
			return false;
		}
		const uint64_t now_usec = p_now_usec != 0 ? p_now_usec : OS::get_singleton()->get_ticks_usec();
		const InputEventKey *key_event = Object::cast_to<InputEventKey>(p_event.ptr());
		const bool modifier_only = key_event && _modifier_of_key(key_event->get_keycode()) != 0;

		for (uint32_t index : cheat_visit) {
			CheatState &state = cheat_states[index];
			if (state.code->is_once() && cheats_fired.has(state.code->get_instance_id())) {
				continue;
			}
			// The hold step: every kind it has must stay pressed; a release resets the code.
			if (state.hold_required != 0 && state.hold->matches_event(p_event, ~0u, motion_direction)) {
				int hold_bit = 0;
				state.hold->get_event_of_kind(p_event, hold_bit);
				if (pressed) {
					state.hold_pressed |= hold_bit;
				} else {
					state.hold_pressed &= ~hold_bit;
					_reset_cheat(state);
				}
				continue;
			}
			if (!pressed) {
				continue;
			}
			if (state.hold_pressed != state.hold_required) {
				_reset_cheat(state);
				continue;
			}
			if (state.progress > 0 && state.step_usec > 0 && now_usec - state.last_usec > state.step_usec) {
				_reset_cheat(state);
			}
			if (!state.steps[state.progress]->matches_event(p_event, state.hold_modifiers, motion_direction)) {
				if (state.progress == 0 || modifier_only) {
					continue;
				}
				// A wrong press resets; it may be the first step again.
				_reset_cheat(state);
				if (!state.steps[0]->matches_event(p_event, state.hold_modifiers, motion_direction)) {
					continue;
				}
			}
			if (state.progress == 0) {
				cheats_in_progress++;
			}
			state.progress++;
			state.last_usec = now_usec;
			if (state.progress == state.steps.size()) {
				_reset_cheat(state);
				matched.push_back(state.code);
				if (state.code->is_once()) {
					cheats_fired.insert(state.code->get_instance_id());
				}
			}
		}
	}
	// Commands run outside the lock: they may add or remove cheat codes.
	for (const Ref<CheatCode> &code : matched) {
		const String line = code->get_command_line();
		const Ref<CommandResult> result = line.strip_edges().is_empty() ? CommandResult::create(OK, String()) : run(line, false);
		emit_signal(SNAME("cheat_code_matched"), code, result);
	}
	return !matched.is_empty();
}
