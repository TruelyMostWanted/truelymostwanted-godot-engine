/**************************************************************************/
/*  input_device_option_button.cpp                                        */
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

#include "input_device_option_button.h"

#include "core/config/engine.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/input_icon_server.h"
#include "servers/settings/input_settings_server.h"

void InputDeviceOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (!connected && !Engine::get_singleton()->is_editor_hint()) {
				Input::get_singleton()->connect(SNAME("joy_connection_changed"), callable_mp(this, &InputDeviceOptionButton::_on_joy_connection_changed));
				InputSettingsServer *settings = InputSettingsServer::get_singleton();
				if (settings != nullptr) {
					settings->connect(SNAME("first_player_device_id_changed"), callable_mp(this, &InputDeviceOptionButton::_on_settings_changed));
				}
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (connected) {
				Input::get_singleton()->disconnect(SNAME("joy_connection_changed"), callable_mp(this, &InputDeviceOptionButton::_on_joy_connection_changed));
				InputSettingsServer *settings = InputSettingsServer::get_singleton();
				if (settings != nullptr) {
					settings->disconnect(SNAME("first_player_device_id_changed"), callable_mp(this, &InputDeviceOptionButton::_on_settings_changed));
				}
			}
			connected = false;
		} break;
	}
}

void InputDeviceOptionButton::_on_settings_changed(int p_device) {
	if (apply_to_settings && p_device != device) {
		device = p_device;
		refresh();
	}
}

void InputDeviceOptionButton::_on_joy_connection_changed(int p_device, bool p_connected) {
	refresh();
}

void InputDeviceOptionButton::_on_about_to_popup() {
	refresh();
}

void InputDeviceOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	device = get_item_metadata(p_idx);
	InputSettingsServer *settings = InputSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		settings->set_first_player_device_id(device);
		device = settings->get_first_player_device_id();
		_select_device_item();
	}
	emit_signal(SNAME("device_selected"), device);
}

void InputDeviceOptionButton::_add_entry(const String &p_label, int p_device) {
	add_item(p_label);
	set_item_metadata(get_item_count() - 1, p_device);
}

void InputDeviceOptionButton::_select_device_item() {
	// Keyboard, mouse and the first gamepad all report device 0: keep a matching selection, else prefer the gamepad.
	const int selected = get_selected();
	if (selected >= 0 && int(get_item_metadata(selected)) == device) {
		return;
	}
	int found = -1;
	for (int idx = get_item_count() - 1; idx >= 0; idx--) {
		if (int(get_item_metadata(idx)) != device) {
			continue;
		}
		found = idx;
		if (first_joypad_item >= 0 && idx >= first_joypad_item) {
			break;
		}
	}
	select(found);
}

void InputDeviceOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void InputDeviceOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const InputSettingsServer *settings = InputSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		device = settings->get_first_player_device_id();
	}
	const int previous = get_selected();
	const Variant previous_device = previous >= 0 ? get_item_metadata(previous) : Variant();
	const String previous_label = previous >= 0 ? get_item_text(previous) : String();

	clear();
	first_joypad_item = -1;
	if (show_any) {
		_add_entry(atr(TTRC("Any device")), DEVICE_ANY);
	}
	if (show_keyboard) {
		_add_entry(atr(TTRC("Keyboard")), 0);
	}
	if (show_mouse) {
		_add_entry(atr(TTRC("Mouse")), 0);
	}
	bool listed = device == DEVICE_ANY ? show_any : false;
	if (show_joypads) {
		first_joypad_item = get_item_count();
		Input *input = Input::get_singleton();
		InputIconServer *icons = InputIconServer::get_singleton();
		const TypedArray<int> joypads = input->get_connected_joypads();
		for (int i = 0; i < joypads.size(); i++) {
			const int joypad = joypads[i];
			const String name = input->get_joy_name(joypad);
			_add_entry(name.is_empty() ? vformat(atr(TTRC("Gamepad %d")), joypad + 1) : name, joypad);
			if (icons != nullptr) {
				Ref<InputEventJoypadButton> button;
				button.instantiate();
				button->set_device(joypad);
				button->set_button_index(JoyButton::A);
				const Ref<Texture2D> button_icon = icons->get_icon(button);
				if (button_icon.is_valid()) {
					set_item_icon(get_item_count() - 1, button_icon);
				}
			}
			listed = listed || joypad == device;
		}
	}
	listed = listed || (device == 0 && (show_keyboard || show_mouse));
	// A stored gamepad that is not connected stays visible instead of silently becoming another device.
	if (!listed) {
		_add_entry(device == DEVICE_ANY ? atr(TTRC("Any device")) : vformat(atr(TTRC("Gamepad %d")), device + 1), device);
	}
	// Keep keyboard or mouse selected if they were (all report device 0).
	for (int idx = 0; idx < get_item_count() && previous >= 0; idx++) {
		if (get_item_metadata(idx) == previous_device && get_item_text(idx) == previous_label) {
			select(idx);
			break;
		}
	}
	_select_device_item();
}

void InputDeviceOptionButton::set_device(int p_device) {
	ERR_FAIL_COND_MSG(p_device < DEVICE_ANY, "The device must be DEVICE_ANY (-1) or a device id.");
	if (device == p_device) {
		return;
	}
	device = p_device;
	_refresh_if_inside_tree();
}

int InputDeviceOptionButton::get_device() const {
	return device;
}

void InputDeviceOptionButton::set_show_keyboard(bool p_show) {
	if (show_keyboard != p_show) {
		show_keyboard = p_show;
		_refresh_if_inside_tree();
	}
}

bool InputDeviceOptionButton::is_showing_keyboard() const {
	return show_keyboard;
}

void InputDeviceOptionButton::set_show_mouse(bool p_show) {
	if (show_mouse != p_show) {
		show_mouse = p_show;
		_refresh_if_inside_tree();
	}
}

bool InputDeviceOptionButton::is_showing_mouse() const {
	return show_mouse;
}

void InputDeviceOptionButton::set_show_joypads(bool p_show) {
	if (show_joypads != p_show) {
		show_joypads = p_show;
		_refresh_if_inside_tree();
	}
}

bool InputDeviceOptionButton::is_showing_joypads() const {
	return show_joypads;
}

void InputDeviceOptionButton::set_show_any(bool p_show) {
	if (show_any != p_show) {
		show_any = p_show;
		_refresh_if_inside_tree();
	}
}

bool InputDeviceOptionButton::is_showing_any() const {
	return show_any;
}

void InputDeviceOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool InputDeviceOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void InputDeviceOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_device", "device"), &InputDeviceOptionButton::set_device);
	ClassDB::bind_method(D_METHOD("get_device"), &InputDeviceOptionButton::get_device);
	ClassDB::bind_method(D_METHOD("set_show_keyboard", "show"), &InputDeviceOptionButton::set_show_keyboard);
	ClassDB::bind_method(D_METHOD("is_showing_keyboard"), &InputDeviceOptionButton::is_showing_keyboard);
	ClassDB::bind_method(D_METHOD("set_show_mouse", "show"), &InputDeviceOptionButton::set_show_mouse);
	ClassDB::bind_method(D_METHOD("is_showing_mouse"), &InputDeviceOptionButton::is_showing_mouse);
	ClassDB::bind_method(D_METHOD("set_show_joypads", "show"), &InputDeviceOptionButton::set_show_joypads);
	ClassDB::bind_method(D_METHOD("is_showing_joypads"), &InputDeviceOptionButton::is_showing_joypads);
	ClassDB::bind_method(D_METHOD("set_show_any", "show"), &InputDeviceOptionButton::set_show_any);
	ClassDB::bind_method(D_METHOD("is_showing_any"), &InputDeviceOptionButton::is_showing_any);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &InputDeviceOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &InputDeviceOptionButton::is_applying_to_settings);
	ClassDB::bind_method(D_METHOD("refresh"), &InputDeviceOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "device", PROPERTY_HINT_RANGE, "-1,16,1,or_greater"), "set_device", "get_device");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_keyboard"), "set_show_keyboard", "is_showing_keyboard");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_mouse"), "set_show_mouse", "is_showing_mouse");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_joypads"), "set_show_joypads", "is_showing_joypads");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_any"), "set_show_any", "is_showing_any");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("device_selected", PropertyInfo(Variant::INT, "device")));

	BIND_CONSTANT(DEVICE_ANY);
}

InputDeviceOptionButton::InputDeviceOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &InputDeviceOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &InputDeviceOptionButton::_on_about_to_popup));
}
