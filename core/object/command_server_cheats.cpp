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

CommandServer::CheatStepKeys CommandServer::_cheat_step_keys(const Ref<CheatStep> &p_step) {
	CheatStepKeys result;
	if (p_step.is_null()) {
		return result;
	}
	// A recorded key matches like InputEventKey::is_match(): the label alone, else the keycode, else the physical key.
	const Ref<InputEventKey> key = p_step->get_key();
	if (key.is_valid()) {
		if (key->get_keycode() == Key::NONE && key->get_physical_keycode() == Key::NONE && key->get_key_label() != Key::NONE) {
			result.keys[0] = _cheat_key(CHEAT_KEY_LABEL, (uint64_t)key->get_key_label());
		} else if (key->get_keycode() != Key::NONE) {
			result.keys[0] = _cheat_key(CHEAT_KEY_KEYCODE, (uint64_t)key->get_keycode());
		} else if (key->get_physical_keycode() != Key::NONE) {
			result.keys[0] = _cheat_key(CHEAT_KEY_PHYSICAL, (uint64_t)key->get_physical_keycode());
			result.location = key->get_location();
		}
		result.modifiers[0] = (uint32_t)(KeyModifierMask)key->get_modifiers_mask();
	}
	const Ref<InputEventMouseButton> mouse_button = p_step->get_mouse_button();
	if (mouse_button.is_valid()) {
		result.keys[1] = _cheat_key(CHEAT_KEY_MOUSE_BUTTON, (uint64_t)mouse_button->get_button_index());
		result.modifiers[1] = (uint32_t)(KeyModifierMask)mouse_button->get_modifiers_mask();
	}
	const Ref<InputEventJoypadButton> joypad_button = p_step->get_joypad_button();
	if (joypad_button.is_valid()) {
		result.keys[2] = _cheat_key(CHEAT_KEY_JOYPAD_BUTTON, (uint64_t)joypad_button->get_button_index());
	}
	const Ref<InputEventJoypadMotion> joypad_motion = p_step->get_joypad_motion();
	if (joypad_motion.is_valid()) {
		result.keys[3] = _cheat_key(CHEAT_KEY_JOYPAD_MOTION, (uint64_t)joypad_motion->get_axis() * 2 + (joypad_motion->get_axis_value() < 0 ? 1 : 0));
	}
	for (int kind = 0; kind < 4; kind++) {
		result.kind_mask |= result.keys[kind] != 0 ? (1 << kind) : 0;
	}
	return result;
}

bool CommandServer::_cheat_event(const Ref<InputEvent> &p_event, int p_motion_direction, CheatEvent &r_event) {
	if (const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr())) {
		r_event.kind = 0;
		if (key->get_keycode() != Key::NONE) {
			r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_KEYCODE, (uint64_t)key->get_keycode());
		}
		if (key->get_physical_keycode() != Key::NONE) {
			r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_PHYSICAL, (uint64_t)key->get_physical_keycode());
		}
		if (key->get_key_label() != Key::NONE) {
			r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_LABEL, (uint64_t)key->get_key_label());
		}
		r_event.modifiers = (uint32_t)(KeyModifierMask)key->get_modifiers_mask();
		r_event.location = key->get_location();
	} else if (const InputEventMouseButton *mouse_button = Object::cast_to<InputEventMouseButton>(p_event.ptr())) {
		r_event.kind = 1;
		r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_MOUSE_BUTTON, (uint64_t)mouse_button->get_button_index());
		r_event.modifiers = (uint32_t)(KeyModifierMask)mouse_button->get_modifiers_mask();
	} else if (const InputEventJoypadButton *joypad_button = Object::cast_to<InputEventJoypadButton>(p_event.ptr())) {
		r_event.kind = 2;
		r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_JOYPAD_BUTTON, (uint64_t)joypad_button->get_button_index());
	} else if (const InputEventJoypadMotion *joypad_motion = Object::cast_to<InputEventJoypadMotion>(p_event.ptr())) {
		r_event.kind = 3;
		r_event.keys[r_event.key_count++] = _cheat_key(CHEAT_KEY_JOYPAD_MOTION, (uint64_t)joypad_motion->get_axis() * 2 + (p_motion_direction < 0 ? 1 : 0));
	}
	return r_event.key_count > 0;
}

bool CommandServer::_cheat_step_matches(const CheatStepKeys &p_step, const CheatEvent &p_event, uint32_t p_ignored_modifiers) {
	const uint64_t key = p_step.keys[p_event.kind];
	if (key == 0 || ((p_step.modifiers[p_event.kind] ^ p_event.modifiers) & ~p_ignored_modifiers) != 0) {
		return false;
	}
	if (p_step.location != KeyLocation::UNSPECIFIED && p_step.location != p_event.location) {
		return false;
	}
	for (int i = 0; i < p_event.key_count; i++) {
		if (p_event.keys[i] == key) {
			return true;
		}
	}
	return false;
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
	cheat_code_count.store(cheat_codes.size());
	cheat_index_dirty.store(true);
	project_cheats_loaded.store(true);
}

bool CommandServer::_same_cheat_keys(const CheatStepKeys &p_a, const CheatStepKeys &p_b) {
	for (int kind = 0; kind < 4; kind++) {
		if (p_a.keys[kind] != p_b.keys[kind] || p_a.modifiers[kind] != p_b.modifiers[kind]) {
			return false;
		}
	}
	return p_a.location == p_b.location && p_a.kind_mask == p_b.kind_mask;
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
		// A rebuild keeps the pressed holds, and the progress of a code whose steps did not change.
		LocalVector<CheatState> old_states(cheat_states);
		cheat_states.clear();
		cheat_index.clear();
		cheats_in_progress = 0;
		for (const Ref<CheatCode> &code : cheat_codes) {
			new_watched.push_back(code);
			CheatState state;
			state.code = code;
			state.once = code->is_once();
			const TypedArray<CheatStep> steps = code->get_steps();
			for (const Variant &value : steps) {
				const Ref<CheatStep> step = value;
				if (step.is_null()) {
					continue;
				}
				new_watched.push_back(step);
				const CheatStepKeys keys = _cheat_step_keys(step);
				if (keys.kind_mask != 0) {
					state.steps.push_back(keys);
				}
			}
			const Ref<CheatStep> hold = code->get_hold();
			if (hold.is_valid()) {
				new_watched.push_back(hold);
				state.hold = _cheat_step_keys(hold);
				const Ref<InputEventKey> hold_key = hold->get_key();
				if (hold_key.is_valid()) {
					state.hold_modifiers = _modifier_of_key(hold_key->get_keycode()) | _modifier_of_key(hold_key->get_physical_keycode()) | state.hold.modifiers[0];
				}
			}
			if (state.steps.is_empty()) {
				continue;
			}
			state.step_usec = uint64_t(code->get_step_time() * 1000000.0);
			for (const CheatState &old : old_states) {
				if (old.code != code) {
					continue;
				}
				if (_same_cheat_keys(old.hold, state.hold)) {
					state.hold_pressed = old.hold_pressed;
				}
				bool same_steps = old.steps.size() == state.steps.size();
				for (uint32_t i = 0; same_steps && i < state.steps.size(); i++) {
					same_steps = _same_cheat_keys(old.steps[i], state.steps[i]);
				}
				if (same_steps && state.hold_pressed == old.hold_pressed) {
					state.progress = old.progress;
					state.last_usec = old.last_usec;
				}
				break;
			}
			if (state.progress > 0) {
				cheats_in_progress++;
			}
			const uint32_t index = cheat_states.size();
			LocalVector<const CheatStepKeys *> all_keys;
			for (const CheatStepKeys &keys : state.steps) {
				all_keys.push_back(&keys);
			}
			all_keys.push_back(&state.hold);
			for (const CheatStepKeys *keys : all_keys) {
				for (int kind = 0; kind < 4; kind++) {
					if (keys->keys[kind] == 0) {
						continue;
					}
					LocalVector<uint32_t> &codes = cheat_index[keys->keys[kind]];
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
	cheat_code_count.store(cheat_codes.size());
	cheat_index_dirty.store(true);
}

void CommandServer::remove_cheat_code(const Ref<CheatCode> &p_code) {
	MutexLock lock(mutex);
	if (cheat_codes.erase(p_code)) {
		cheats_fired.erase(p_code->get_instance_id());
		cheat_code_count.store(cheat_codes.size());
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

bool CommandServer::has_cheat_codes() {
	if (!project_cheats_loaded.load()) {
		_load_project_cheat_codes();
	}
	return cheat_code_count.load() > 0;
}

void CommandServer::reset_cheat_input() {
	MutexLock lock(mutex);
	for (CheatState &state : cheat_states) {
		state.hold_pressed = 0;
		state.progress = 0;
	}
	cheats_in_progress = 0;
	joypad_directions.clear();
}

bool CommandServer::process_cheat_input(const Ref<InputEvent> &p_event, uint64_t p_now_usec, bool p_skip) {
	if (p_event.is_null() || !has_cheat_codes()) {
		return false;
	}
	if (cheat_index_dirty.load()) {
		_update_cheat_index();
	}

	// A key, mouse button or joypad button is one edge; a joypad stick gives none, one (press or release) or two
	// (release of one direction, press of the other), see below.
	CheatEdge edges[2];
	int edge_count = 0;
	const InputEventJoypadMotion *motion = Object::cast_to<InputEventJoypadMotion>(p_event.ptr());
	LocalVector<Ref<CheatCode>> matched;
	{
		MutexLock lock(mutex);
		if (motion) {
			// A stick presses a direction at 0.5 of its range and releases it below 0.3; a flip to the other side
			// releases the first direction before it presses the second.
			const float value = motion->get_axis_value();
			int &previous = joypad_directions[(uint32_t(motion->get_device() & 0xFFFF) << 8) | uint32_t(motion->get_axis())];
			int direction = previous;
			if (previous != 0 && value * float(previous) < 0.3f) {
				direction = 0;
			}
			if (direction == 0 && Math::abs(value) >= 0.5f) {
				direction = value > 0 ? 1 : -1;
			}
			if (direction == previous) {
				return false;
			}
			if (previous != 0 && _cheat_event(p_event, previous, edges[edge_count].event)) {
				edges[edge_count++].pressed = false;
			}
			if (direction != 0 && _cheat_event(p_event, direction, edges[edge_count].event)) {
				edges[edge_count++].pressed = true;
			}
			previous = direction;
		} else {
			if (p_event->is_echo()) {
				return false;
			}
			if (_cheat_event(p_event, 0, edges[0].event)) {
				edges[edge_count++].pressed = p_event->is_pressed();
			}
		}
		if (edge_count == 0) {
			return false; // Mouse motion, touch, actions: never part of a code.
		}
		const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
		const bool modifier_only = key && _modifier_of_key(key->get_keycode()) != 0;
		const uint64_t now_usec = p_now_usec != 0 ? p_now_usec : OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < edge_count; i++) {
			_process_cheat_edge(edges[i], modifier_only, now_usec, p_skip, matched);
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

// Runs with `mutex` locked.
void CommandServer::_process_cheat_edge(const CheatEdge &p_edge, bool p_modifier_only, uint64_t p_now_usec, bool p_skip, LocalVector<Ref<CheatCode>> &r_matched) {
	const CheatEvent &event = p_edge.event;
	const bool pressed = p_edge.pressed;
	if (p_skip && pressed) {
		// A press while a text field or the console has the input breaks every sequence; it is not counted.
		if (cheats_in_progress > 0) {
			for (CheatState &state : cheat_states) {
				_reset_cheat(state);
			}
		}
		return;
	}
	// Codes to look at: all while one is in progress (a wrong press resets it), else the ones using this event.
	cheat_visit.clear();
	if (cheats_in_progress > 0) {
		for (uint32_t i = 0; i < cheat_states.size(); i++) {
			cheat_visit.push_back(i);
		}
	} else {
		for (int i = 0; i < event.key_count; i++) {
			const LocalVector<uint32_t> *codes = cheat_index.getptr(event.keys[i]);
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
	const int kind_bit = 1 << event.kind;
	for (uint32_t index : cheat_visit) {
		CheatState &state = cheat_states[index];
		if (state.once && cheats_fired.has(state.code->get_instance_id())) {
			continue;
		}
		// The hold step: every kind it has must stay pressed; a release resets the code.
		if (state.hold.kind_mask != 0 && _cheat_step_matches(state.hold, event, ~0u)) {
			if (pressed) {
				state.hold_pressed |= kind_bit;
			} else {
				state.hold_pressed &= ~kind_bit;
				_reset_cheat(state);
			}
			continue;
		}
		if (!pressed) {
			continue;
		}
		if (state.hold_pressed != state.hold.kind_mask) {
			_reset_cheat(state);
			continue;
		}
		if (state.progress > 0 && state.step_usec > 0 && p_now_usec >= state.last_usec && p_now_usec - state.last_usec > state.step_usec) {
			_reset_cheat(state);
		}
		if (!_cheat_step_matches(state.steps[state.progress], event, state.hold_modifiers)) {
			if (state.progress == 0 || p_modifier_only) {
				continue;
			}
			// A wrong press starts again at step 0: it counts as the first step if it is one, with no fallback to a
			// shorter partial match.
			_reset_cheat(state);
			if (!_cheat_step_matches(state.steps[0], event, state.hold_modifiers)) {
				continue;
			}
		}
		if (state.progress == 0) {
			cheats_in_progress++;
		}
		state.progress++;
		state.last_usec = p_now_usec;
		if (state.progress == state.steps.size()) {
			_reset_cheat(state);
			r_matched.push_back(state.code);
			if (state.once) {
				cheats_fired.insert(state.code->get_instance_id());
			}
		}
	}
}
