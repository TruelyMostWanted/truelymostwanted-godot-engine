/**************************************************************************/
/*  cheat_code.cpp                                                        */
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

#include "cheat_code.h"

#include "core/object/class_db.h"

// CheatStep.

void CheatStep::set_key(const Ref<InputEventKey> &p_key) {
	key = p_key;
	emit_changed();
}

void CheatStep::set_mouse_button(const Ref<InputEventMouseButton> &p_mouse_button) {
	mouse_button = p_mouse_button;
	emit_changed();
}

void CheatStep::set_joypad_button(const Ref<InputEventJoypadButton> &p_joypad_button) {
	joypad_button = p_joypad_button;
	emit_changed();
}

void CheatStep::set_joypad_motion(const Ref<InputEventJoypadMotion> &p_joypad_motion) {
	joypad_motion = p_joypad_motion;
	emit_changed();
}

int CheatStep::get_kind_mask() const {
	return (key.is_valid() ? KIND_BIT_KEY : 0) | (mouse_button.is_valid() ? KIND_BIT_MOUSE_BUTTON : 0) |
			(joypad_button.is_valid() ? KIND_BIT_JOYPAD_BUTTON : 0) | (joypad_motion.is_valid() ? KIND_BIT_JOYPAD_MOTION : 0);
}

Ref<InputEvent> CheatStep::get_event_of_kind(const Ref<InputEvent> &p_event, int &r_kind_bit) const {
	r_kind_bit = 0;
	if (Object::cast_to<InputEventKey>(p_event.ptr())) {
		r_kind_bit = KIND_BIT_KEY;
		return key;
	}
	if (Object::cast_to<InputEventMouseButton>(p_event.ptr())) {
		r_kind_bit = KIND_BIT_MOUSE_BUTTON;
		return mouse_button;
	}
	if (Object::cast_to<InputEventJoypadButton>(p_event.ptr())) {
		r_kind_bit = KIND_BIT_JOYPAD_BUTTON;
		return joypad_button;
	}
	if (Object::cast_to<InputEventJoypadMotion>(p_event.ptr())) {
		r_kind_bit = KIND_BIT_JOYPAD_MOTION;
		return joypad_motion;
	}
	return Ref<InputEvent>();
}

bool CheatStep::matches_event(const Ref<InputEvent> &p_event, uint32_t p_ignored_modifiers, int p_motion_direction) const {
	int kind_bit = 0;
	const Ref<InputEvent> field = get_event_of_kind(p_event, kind_bit);
	if (field.is_null()) {
		return false;
	}
	if (kind_bit == KIND_BIT_JOYPAD_MOTION) {
		const InputEventJoypadMotion *motion = Object::cast_to<InputEventJoypadMotion>(p_event.ptr());
		const int direction = p_motion_direction != 0 ? p_motion_direction : (motion->get_axis_value() < 0 ? -1 : 1);
		return joypad_motion->get_axis() == motion->get_axis() && (joypad_motion->get_axis_value() < 0) == (direction < 0);
	}
	if (!field->is_match(p_event, false)) {
		return false;
	}
	const InputEventWithModifiers *mods = Object::cast_to<InputEventWithModifiers>(p_event.ptr());
	const InputEventWithModifiers *field_mods = Object::cast_to<InputEventWithModifiers>(field.ptr());
	if (!mods || !field_mods) {
		return true;
	}
	const uint32_t keep = ~p_ignored_modifiers;
	return ((uint32_t)(KeyModifierMask)mods->get_modifiers_mask() & keep) == ((uint32_t)(KeyModifierMask)field_mods->get_modifiers_mask() & keep);
}

Dictionary CheatStep::to_dictionary() const {
	Dictionary dictionary;
	if (key.is_valid()) {
		dictionary["key"] = key;
	}
	if (mouse_button.is_valid()) {
		dictionary["mouse_button"] = mouse_button;
	}
	if (joypad_button.is_valid()) {
		dictionary["joypad_button"] = joypad_button;
	}
	if (joypad_motion.is_valid()) {
		dictionary["joypad_motion"] = joypad_motion;
	}
	return dictionary;
}

Ref<CheatStep> CheatStep::from_dictionary(const Dictionary &p_dictionary) {
	Ref<CheatStep> step;
	step.instantiate();
	step->key = p_dictionary.get("key", Variant());
	step->mouse_button = p_dictionary.get("mouse_button", Variant());
	step->joypad_button = p_dictionary.get("joypad_button", Variant());
	step->joypad_motion = p_dictionary.get("joypad_motion", Variant());
	return step;
}

void CheatStep::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_key", "key"), &CheatStep::set_key);
	ClassDB::bind_method(D_METHOD("get_key"), &CheatStep::get_key);
	ClassDB::bind_method(D_METHOD("set_mouse_button", "mouse_button"), &CheatStep::set_mouse_button);
	ClassDB::bind_method(D_METHOD("get_mouse_button"), &CheatStep::get_mouse_button);
	ClassDB::bind_method(D_METHOD("set_joypad_button", "joypad_button"), &CheatStep::set_joypad_button);
	ClassDB::bind_method(D_METHOD("get_joypad_button"), &CheatStep::get_joypad_button);
	ClassDB::bind_method(D_METHOD("set_joypad_motion", "joypad_motion"), &CheatStep::set_joypad_motion);
	ClassDB::bind_method(D_METHOD("get_joypad_motion"), &CheatStep::get_joypad_motion);
	ClassDB::bind_method(D_METHOD("matches", "event"), &CheatStep::matches);
	ClassDB::bind_method(D_METHOD("is_empty"), &CheatStep::is_empty);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "key", PROPERTY_HINT_RESOURCE_TYPE, InputEventKey::get_class_static()), "set_key", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mouse_button", PROPERTY_HINT_RESOURCE_TYPE, InputEventMouseButton::get_class_static()), "set_mouse_button", "get_mouse_button");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "joypad_button", PROPERTY_HINT_RESOURCE_TYPE, InputEventJoypadButton::get_class_static()), "set_joypad_button", "get_joypad_button");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "joypad_motion", PROPERTY_HINT_RESOURCE_TYPE, InputEventJoypadMotion::get_class_static()), "set_joypad_motion", "get_joypad_motion");
}

// CheatCode.

void CheatCode::set_code_name(const String &p_name) {
	code_name = p_name;
	emit_changed();
}

void CheatCode::set_hold(const Ref<CheatStep> &p_hold) {
	hold = p_hold;
	emit_changed();
}

void CheatCode::set_steps(const TypedArray<CheatStep> &p_steps) {
	steps = p_steps;
	emit_changed();
}

void CheatCode::set_step_time(double p_seconds) {
	step_time = MAX(p_seconds, 0.0);
	emit_changed();
}

void CheatCode::set_command_line(const String &p_command_line) {
	command_line = p_command_line;
	emit_changed();
}

void CheatCode::set_once(bool p_once) {
	once = p_once;
	emit_changed();
}

Key CheatCode::get_key_for_char(char32_t p_char) {
	// The Key values of printable ASCII are the characters themselves (Key::A = 'A', Key::KEY_0 = '0').
	if (p_char >= 'a' && p_char <= 'z') {
		return Key(p_char - ('a' - 'A'));
	}
	if (p_char >= 0x20 && p_char <= 0x7E) {
		return Key(p_char);
	}
	return Key::NONE;
}

void CheatCode::fill_keys_from_name() {
	TypedArray<CheatStep> filled;
	for (int i = 0; i < code_name.length(); i++) {
		const Key keycode = get_key_for_char(code_name[i]);
		if (keycode == Key::NONE) {
			continue;
		}
		Ref<CheatStep> step = filled.size() < steps.size() ? Ref<CheatStep>(steps[filled.size()]) : Ref<CheatStep>();
		if (step.is_null()) {
			step.instantiate();
		}
		Ref<InputEventKey> key_event;
		key_event.instantiate();
		key_event->set_keycode(keycode);
		step->set_key(key_event);
		filled.push_back(step);
	}
	set_steps(filled);
}

Dictionary CheatCode::to_dictionary() const {
	Dictionary dictionary;
	if (hold.is_valid() && !hold->is_empty()) {
		dictionary["hold"] = hold->to_dictionary();
	}
	Array step_dictionaries;
	for (const Variant &step : steps) {
		const Ref<CheatStep> cheat_step = step;
		step_dictionaries.push_back(cheat_step.is_valid() ? cheat_step->to_dictionary() : Dictionary());
	}
	dictionary["steps"] = step_dictionaries;
	dictionary["step_time"] = step_time;
	dictionary["command_line"] = command_line;
	dictionary["once"] = once;
	return dictionary;
}

Ref<CheatCode> CheatCode::from_dictionary(const String &p_name, const Dictionary &p_dictionary) {
	Ref<CheatCode> code;
	code.instantiate();
	code->code_name = p_name;
	const Variant hold_value = p_dictionary.get("hold", Variant());
	if (hold_value.get_type() == Variant::DICTIONARY) {
		code->hold = CheatStep::from_dictionary(hold_value);
	}
	const Array step_dictionaries = p_dictionary.get("steps", Array());
	for (const Variant &step : step_dictionaries) {
		code->steps.push_back(CheatStep::from_dictionary(step));
	}
	code->step_time = MAX(double(p_dictionary.get("step_time", 1.0)), 0.0);
	code->command_line = p_dictionary.get("command_line", String());
	code->once = p_dictionary.get("once", false);
	return code;
}

void CheatCode::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_code_name", "name"), &CheatCode::set_code_name);
	ClassDB::bind_method(D_METHOD("get_code_name"), &CheatCode::get_code_name);
	ClassDB::bind_method(D_METHOD("set_hold", "hold"), &CheatCode::set_hold);
	ClassDB::bind_method(D_METHOD("get_hold"), &CheatCode::get_hold);
	ClassDB::bind_method(D_METHOD("set_steps", "steps"), &CheatCode::set_steps);
	ClassDB::bind_method(D_METHOD("get_steps"), &CheatCode::get_steps);
	ClassDB::bind_method(D_METHOD("set_step_time", "seconds"), &CheatCode::set_step_time);
	ClassDB::bind_method(D_METHOD("get_step_time"), &CheatCode::get_step_time);
	ClassDB::bind_method(D_METHOD("set_command_line", "command_line"), &CheatCode::set_command_line);
	ClassDB::bind_method(D_METHOD("get_command_line"), &CheatCode::get_command_line);
	ClassDB::bind_method(D_METHOD("set_once", "once"), &CheatCode::set_once);
	ClassDB::bind_method(D_METHOD("is_once"), &CheatCode::is_once);
	ClassDB::bind_method(D_METHOD("fill_keys_from_name"), &CheatCode::fill_keys_from_name);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "set_code_name", "get_code_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hold", PROPERTY_HINT_RESOURCE_TYPE, CheatStep::get_class_static()), "set_hold", "get_hold");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "steps", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT(CheatStep::get_class_static())), "set_steps", "get_steps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "step_time", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_step_time", "get_step_time");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "command_line"), "set_command_line", "get_command_line");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "once"), "set_once", "is_once");
}
