/**************************************************************************/
/*  input_map_settings_records.cpp                                        */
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

#include "input_map_settings_records.h"

#include "core/input/input_action.h"
#include "core/io/number_text.h"
#include "core/object/class_db.h"

// `Ctrl+Shift+W` into the modifiers (`Ctrl+Shift`) and the input (`W`).
static void _split_modifiers(const String &p_value, String &r_modifiers, String &r_input) {
	const int plus = p_value.rfind_char('+');
	if (plus > 0 && plus < p_value.length() - 1) {
		r_modifiers = p_value.substr(0, plus);
		r_input = p_value.substr(plus + 1);
	} else {
		r_modifiers = String();
		r_input = p_value;
	}
}

/////////////////////////////////////////////////////////////////////////////
// InputMapSettingsEvent.

Ref<InputMapSettingsEvent> InputMapSettingsEvent::from_event(const Ref<InputEvent> &p_event) {
	if (p_event.is_null()) {
		return Ref<InputMapSettingsEvent>();
	}
	// The text form of InputAction has the kind of the event and the input; the record splits it into its fields.
	String text = InputAction::event_to_text(p_event);
	if (text.begins_with("Device")) {
		text = text.substr(text.find_char(':') + 1); // The device is taken from the event below.
	}
	const int colon = text.find_char(':');
	if (colon <= 0) {
		return Ref<InputMapSettingsEvent>();
	}
	const String type = text.substr(0, colon);
	const String value = text.substr(colon + 1);

	Ref<InputMapSettingsEvent> record;
	record.instantiate();
	if (type == "Keyboard" || type == "KeyboardLabel" || type == "KeyboardPrinted") {
		record->device = DEVICE_KEYBOARD;
		record->key_mode = type == "Keyboard" ? KEY_MODE_PHYSICAL : (type == "KeyboardLabel" ? KEY_MODE_LABEL : KEY_MODE_PRINTED);
		_split_modifiers(value, record->modifiers, record->input);
	} else if (type == "Mouse") {
		record->device = DEVICE_MOUSE;
		_split_modifiers(value, record->modifiers, record->input);
	} else if (type == "Gamepad" || type == "GamepadAxis") {
		// The name tells a button (`A`, `LeftStickPress`) from an axis direction (`LeftStickLeft`, `RightTrigger`).
		record->device = DEVICE_GAMEPAD;
		record->input = value;
		if (p_event->get_device() >= 0) {
			record->device_id = itos(p_event->get_device());
		}
	} else {
		return Ref<InputMapSettingsEvent>();
	}
	return record;
}

Ref<InputMapSettingsEvent> InputMapSettingsEvent::from_text(const String &p_text) {
	// Every form InputAction reads: device prefix, `@N` suffix, the names of older files.
	return from_event(InputAction::text_to_event(p_text));
}

int InputMapSettingsEvent::get_device_number() const {
	const int64_t device_number = device_id.is_valid_int() ? NumberText::to_int(device_id) : -1;
	if (device_number >= 0 && device_number <= INT32_MAX) {
		return int(device_number);
	}
	return -1;
}

String InputMapSettingsEvent::_compose_text(const String &p_gamepad_type) const {
	const String with_modifiers = (modifiers.is_empty() ? String() : modifiers + "+") + input;
	switch (device) {
		case DEVICE_KEYBOARD: {
			static const char *key_types[] = { "Keyboard:", "KeyboardLabel:", "KeyboardPrinted:" };
			return String(key_types[int(key_mode)]) + with_modifiers;
		}
		case DEVICE_MOUSE:
			return "Mouse:" + with_modifiers;
		case DEVICE_GAMEPAD:
			return (get_device_number() >= 0 ? vformat("Device%d:", get_device_number()) : String()) + p_gamepad_type + ":" + input;
	}
	return String();
}

Ref<InputEvent> InputMapSettingsEvent::to_event() const {
	if (input.is_empty()) {
		return Ref<InputEvent>();
	}
	if (device != DEVICE_GAMEPAD) {
		return InputAction::text_to_event(_compose_text(String()));
	}
	if (!modifiers.is_empty()) {
		return Ref<InputEvent>(); // A gamepad has no modifiers.
	}
	const Ref<InputEvent> button = InputAction::text_to_event(_compose_text("Gamepad"));
	return button.is_valid() ? button : InputAction::text_to_event(_compose_text("GamepadAxis"));
}

String InputMapSettingsEvent::to_text() const {
	const Ref<InputEvent> event = to_event();
	if (event.is_valid()) {
		return InputAction::event_to_text(event);
	}
	return _compose_text("Gamepad");
}

void InputMapSettingsEvent::set_device(Device p_device) {
	ERR_FAIL_INDEX(int(p_device), int(DEVICE_GAMEPAD) + 1);
	device = p_device;
}

InputMapSettingsEvent::Device InputMapSettingsEvent::get_device() const {
	return device;
}

void InputMapSettingsEvent::set_input(const String &p_input) {
	input = p_input;
}

String InputMapSettingsEvent::get_input() const {
	return input;
}

void InputMapSettingsEvent::set_modifiers(const String &p_modifiers) {
	modifiers = p_modifiers;
}

String InputMapSettingsEvent::get_modifiers() const {
	return modifiers;
}

void InputMapSettingsEvent::set_key_mode(KeyMode p_key_mode) {
	ERR_FAIL_INDEX(int(p_key_mode), int(KEY_MODE_PRINTED) + 1);
	key_mode = p_key_mode;
}

InputMapSettingsEvent::KeyMode InputMapSettingsEvent::get_key_mode() const {
	return key_mode;
}

void InputMapSettingsEvent::set_device_id(const String &p_device_id) {
	device_id = p_device_id;
}

String InputMapSettingsEvent::get_device_id() const {
	return device_id;
}

void InputMapSettingsEvent::_bind_methods() {
	ClassDB::bind_static_method("InputMapSettingsEvent", D_METHOD("from_event", "event"), &InputMapSettingsEvent::from_event);
	ClassDB::bind_static_method("InputMapSettingsEvent", D_METHOD("from_text", "text"), &InputMapSettingsEvent::from_text);
	ClassDB::bind_method(D_METHOD("to_event"), &InputMapSettingsEvent::to_event);
	ClassDB::bind_method(D_METHOD("to_text"), &InputMapSettingsEvent::to_text);

	ClassDB::bind_method(D_METHOD("set_device", "device"), &InputMapSettingsEvent::set_device);
	ClassDB::bind_method(D_METHOD("get_device"), &InputMapSettingsEvent::get_device);
	ClassDB::bind_method(D_METHOD("set_input", "input"), &InputMapSettingsEvent::set_input);
	ClassDB::bind_method(D_METHOD("get_input"), &InputMapSettingsEvent::get_input);
	ClassDB::bind_method(D_METHOD("set_modifiers", "modifiers"), &InputMapSettingsEvent::set_modifiers);
	ClassDB::bind_method(D_METHOD("get_modifiers"), &InputMapSettingsEvent::get_modifiers);
	ClassDB::bind_method(D_METHOD("set_key_mode", "key_mode"), &InputMapSettingsEvent::set_key_mode);
	ClassDB::bind_method(D_METHOD("get_key_mode"), &InputMapSettingsEvent::get_key_mode);
	ClassDB::bind_method(D_METHOD("set_device_id", "device_id"), &InputMapSettingsEvent::set_device_id);
	ClassDB::bind_method(D_METHOD("get_device_id"), &InputMapSettingsEvent::get_device_id);

	// The field names of the file.
	ADD_PROPERTY(PropertyInfo(Variant::INT, "device", PROPERTY_HINT_ENUM, "Keyboard,Mouse,Gamepad"), "set_device", "get_device");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "input"), "set_input", "get_input");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "modifiers"), "set_modifiers", "get_modifiers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "key_mode", PROPERTY_HINT_ENUM, "Physical,Label,Printed"), "set_key_mode", "get_key_mode");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "device_id"), "set_device_id", "get_device_id");

	BIND_ENUM_CONSTANT(DEVICE_KEYBOARD);
	BIND_ENUM_CONSTANT(DEVICE_MOUSE);
	BIND_ENUM_CONSTANT(DEVICE_GAMEPAD);
	BIND_ENUM_CONSTANT(KEY_MODE_PHYSICAL);
	BIND_ENUM_CONSTANT(KEY_MODE_LABEL);
	BIND_ENUM_CONSTANT(KEY_MODE_PRINTED);
}

/////////////////////////////////////////////////////////////////////////////
// InputMapSettingsAction and InputMapSettingsActions.

void InputMapSettingsAction::set_action(const StringName &p_action) {
	action = p_action;
}

StringName InputMapSettingsAction::get_action() const {
	return action;
}

void InputMapSettingsAction::set_deadzone(float p_deadzone) {
	deadzone = p_deadzone;
}

float InputMapSettingsAction::get_deadzone() const {
	return deadzone;
}

void InputMapSettingsAction::set_layer(Layer p_layer) {
	ERR_FAIL_INDEX(int(p_layer), int(LAYER_CUSTOM) + 1);
	layer = p_layer;
}

InputMapSettingsAction::Layer InputMapSettingsAction::get_layer() const {
	return layer;
}

void InputMapSettingsAction::set_input_events(const TypedArray<InputMapSettingsEvent> &p_input_events) {
	input_events = p_input_events;
	emit_changed();
}

TypedArray<InputMapSettingsEvent> InputMapSettingsAction::get_input_events() const {
	return input_events;
}

void InputMapSettingsAction::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_action", "action"), &InputMapSettingsAction::set_action);
	ClassDB::bind_method(D_METHOD("get_action"), &InputMapSettingsAction::get_action);
	ClassDB::bind_method(D_METHOD("set_deadzone", "deadzone"), &InputMapSettingsAction::set_deadzone);
	ClassDB::bind_method(D_METHOD("get_deadzone"), &InputMapSettingsAction::get_deadzone);
	ClassDB::bind_method(D_METHOD("set_layer", "layer"), &InputMapSettingsAction::set_layer);
	ClassDB::bind_method(D_METHOD("get_layer"), &InputMapSettingsAction::get_layer);
	ClassDB::bind_method(D_METHOD("set_input_events", "input_events"), &InputMapSettingsAction::set_input_events);
	ClassDB::bind_method(D_METHOD("get_input_events"), &InputMapSettingsAction::get_input_events);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "action"), "set_action", "get_action");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "deadzone", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_deadzone", "get_deadzone");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layer", PROPERTY_HINT_ENUM, "BuiltIn,Custom"), "set_layer", "get_layer");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "input_events", PROPERTY_HINT_ARRAY_TYPE, "InputMapSettingsEvent"), "set_input_events", "get_input_events");

	BIND_ENUM_CONSTANT(LAYER_BUILT_IN);
	BIND_ENUM_CONSTANT(LAYER_CUSTOM);
}

void InputMapSettingsActions::set_actions(const TypedArray<InputMapSettingsAction> &p_actions) {
	actions = p_actions;
	emit_changed();
}

TypedArray<InputMapSettingsAction> InputMapSettingsActions::get_actions() const {
	return actions;
}

void InputMapSettingsActions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_actions", "actions"), &InputMapSettingsActions::set_actions);
	ClassDB::bind_method(D_METHOD("get_actions"), &InputMapSettingsActions::get_actions);

	// The name of InputActions.actions, the list property of the settings.
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "actions", PROPERTY_HINT_ARRAY_TYPE, "InputMapSettingsAction"), "set_actions", "get_actions");
}

/////////////////////////////////////////////////////////////////////////////
// InputMapSettingEvent and InputMapSettingEvents (CSV).

void InputMapSettingEvent::set_action(const StringName &p_action) {
	action = p_action;
}

StringName InputMapSettingEvent::get_action() const {
	return action;
}

void InputMapSettingEvent::set_index(int p_index) {
	index = p_index;
}

int InputMapSettingEvent::get_index() const {
	return index;
}

void InputMapSettingEvent::set_device(InputMapSettingsEvent::Device p_device) {
	ERR_FAIL_INDEX(int(p_device), int(InputMapSettingsEvent::DEVICE_GAMEPAD) + 1);
	device = p_device;
}

InputMapSettingsEvent::Device InputMapSettingEvent::get_device() const {
	return device;
}

void InputMapSettingEvent::set_input(const String &p_input) {
	input = p_input;
}

String InputMapSettingEvent::get_input() const {
	return input;
}

void InputMapSettingEvent::set_modifiers(const String &p_modifiers) {
	modifiers = p_modifiers;
}

String InputMapSettingEvent::get_modifiers() const {
	return modifiers;
}

void InputMapSettingEvent::set_key_mode(InputMapSettingsEvent::KeyMode p_key_mode) {
	ERR_FAIL_INDEX(int(p_key_mode), int(InputMapSettingsEvent::KEY_MODE_PRINTED) + 1);
	key_mode = p_key_mode;
}

InputMapSettingsEvent::KeyMode InputMapSettingEvent::get_key_mode() const {
	return key_mode;
}

void InputMapSettingEvent::set_device_id(const String &p_device_id) {
	device_id = p_device_id;
}

String InputMapSettingEvent::get_device_id() const {
	return device_id;
}

void InputMapSettingEvent::set_deadzone(float p_deadzone) {
	deadzone = p_deadzone;
}

float InputMapSettingEvent::get_deadzone() const {
	return deadzone;
}

void InputMapSettingEvent::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_action", "action"), &InputMapSettingEvent::set_action);
	ClassDB::bind_method(D_METHOD("get_action"), &InputMapSettingEvent::get_action);
	ClassDB::bind_method(D_METHOD("set_index", "index"), &InputMapSettingEvent::set_index);
	ClassDB::bind_method(D_METHOD("get_index"), &InputMapSettingEvent::get_index);
	ClassDB::bind_method(D_METHOD("set_device", "device"), &InputMapSettingEvent::set_device);
	ClassDB::bind_method(D_METHOD("get_device"), &InputMapSettingEvent::get_device);
	ClassDB::bind_method(D_METHOD("set_input", "input"), &InputMapSettingEvent::set_input);
	ClassDB::bind_method(D_METHOD("get_input"), &InputMapSettingEvent::get_input);
	ClassDB::bind_method(D_METHOD("set_modifiers", "modifiers"), &InputMapSettingEvent::set_modifiers);
	ClassDB::bind_method(D_METHOD("get_modifiers"), &InputMapSettingEvent::get_modifiers);
	ClassDB::bind_method(D_METHOD("set_key_mode", "key_mode"), &InputMapSettingEvent::set_key_mode);
	ClassDB::bind_method(D_METHOD("get_key_mode"), &InputMapSettingEvent::get_key_mode);
	ClassDB::bind_method(D_METHOD("set_device_id", "device_id"), &InputMapSettingEvent::set_device_id);
	ClassDB::bind_method(D_METHOD("get_device_id"), &InputMapSettingEvent::get_device_id);
	ClassDB::bind_method(D_METHOD("set_deadzone", "deadzone"), &InputMapSettingEvent::set_deadzone);
	ClassDB::bind_method(D_METHOD("get_deadzone"), &InputMapSettingEvent::get_deadzone);

	// The column names of the CSV file, in this order.
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "action"), "set_action", "get_action");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "index"), "set_index", "get_index");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "device", PROPERTY_HINT_ENUM, "Keyboard,Mouse,Gamepad"), "set_device", "get_device");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "input"), "set_input", "get_input");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "modifiers"), "set_modifiers", "get_modifiers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "key_mode", PROPERTY_HINT_ENUM, "Physical,Label,Printed"), "set_key_mode", "get_key_mode");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "device_id"), "set_device_id", "get_device_id");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "deadzone", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_deadzone", "get_deadzone");
}

void InputMapSettingEvents::set_actions(const TypedArray<InputMapSettingEvent> &p_actions) {
	actions = p_actions;
	emit_changed();
}

TypedArray<InputMapSettingEvent> InputMapSettingEvents::get_actions() const {
	return actions;
}

void InputMapSettingEvents::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_actions", "actions"), &InputMapSettingEvents::set_actions);
	ClassDB::bind_method(D_METHOD("get_actions"), &InputMapSettingEvents::get_actions);

	// The name of InputActions.actions, the list property of the settings.
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "actions", PROPERTY_HINT_ARRAY_TYPE, "InputMapSettingEvent"), "set_actions", "get_actions");
}

/////////////////////////////////////////////////////////////////////////////
// InputMapSetting and InputMapSettings (version 2 files, read only).

void InputMapSetting::set_action(const StringName &p_action) {
	action = p_action;
}

StringName InputMapSetting::get_action() const {
	return action;
}

void InputMapSetting::set_deadzone(float p_deadzone) {
	deadzone = p_deadzone;
}

float InputMapSetting::get_deadzone() const {
	return deadzone;
}

void InputMapSetting::set_bindings(const String &p_bindings) {
	bindings = p_bindings;
}

String InputMapSetting::get_bindings() const {
	return bindings;
}

void InputMapSetting::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_action", "action"), &InputMapSetting::set_action);
	ClassDB::bind_method(D_METHOD("get_action"), &InputMapSetting::get_action);
	ClassDB::bind_method(D_METHOD("set_deadzone", "deadzone"), &InputMapSetting::set_deadzone);
	ClassDB::bind_method(D_METHOD("get_deadzone"), &InputMapSetting::get_deadzone);
	ClassDB::bind_method(D_METHOD("set_bindings", "bindings"), &InputMapSetting::set_bindings);
	ClassDB::bind_method(D_METHOD("get_bindings"), &InputMapSetting::get_bindings);

	// The column names of the version 2 CSV file.
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "action"), "set_action", "get_action");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "deadzone", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_deadzone", "get_deadzone");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bindings"), "set_bindings", "get_bindings");
}

void InputMapSettings::set_actions(const TypedArray<InputMapSetting> &p_actions) {
	actions = p_actions;
	emit_changed();
}

TypedArray<InputMapSetting> InputMapSettings::get_actions() const {
	return actions;
}

void InputMapSettings::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_actions", "actions"), &InputMapSettings::set_actions);
	ClassDB::bind_method(D_METHOD("get_actions"), &InputMapSettings::get_actions);

	// The name of InputActions.actions, the list property of the settings.
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "actions", PROPERTY_HINT_ARRAY_TYPE, "InputMapSetting"), "set_actions", "get_actions");
}
