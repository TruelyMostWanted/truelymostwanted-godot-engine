/**************************************************************************/
/*  audio_device_option_button.cpp                                        */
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

#include "audio_device_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/variant/binder_common.h"
#include "scene/gui/popup_menu.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "servers/settings/audio_device_settings_server.h"

static const char *DEFAULT_DEVICE = "Default";

PackedStringArray AudioDeviceOptionButton::get_system_devices(Kind p_kind) {
	PackedStringArray devices;
	devices.push_back(DEFAULT_DEVICE);
	// Without an audio driver (headless tests) only the default exists.
	if (AudioServer::get_singleton() == nullptr || AudioDriver::get_singleton() == nullptr) {
		return devices;
	}
	const PackedStringArray reported = p_kind == KIND_INPUT ? AudioServer::get_singleton()->get_input_device_list() : AudioServer::get_singleton()->get_output_device_list();
	for (const String &name : reported) {
		if (!name.is_empty() && !devices.has(name)) {
			devices.push_back(name);
		}
	}
	return devices;
}

void AudioDeviceOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Device names are not translatable text. Not in the constructor: it reaches the theme before the
			// cache of the base class exists.
			set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			AudioDeviceSettingsServer *settings = AudioDeviceSettingsServer::get_singleton();
			if (settings != nullptr && !connected && !Engine::get_singleton()->is_editor_hint()) {
				settings->connect(SNAME("output_device_changed"), callable_mp(this, &AudioDeviceOptionButton::_on_settings_changed).bind(int(KIND_OUTPUT)));
				settings->connect(SNAME("input_device_changed"), callable_mp(this, &AudioDeviceOptionButton::_on_settings_changed).bind(int(KIND_INPUT)));
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			AudioDeviceSettingsServer *settings = AudioDeviceSettingsServer::get_singleton();
			if (settings != nullptr && connected) {
				settings->disconnect(SNAME("output_device_changed"), callable_mp(this, &AudioDeviceOptionButton::_on_settings_changed).bind(int(KIND_OUTPUT)));
				settings->disconnect(SNAME("input_device_changed"), callable_mp(this, &AudioDeviceOptionButton::_on_settings_changed).bind(int(KIND_INPUT)));
			}
			connected = false;
		} break;
	}
}

void AudioDeviceOptionButton::_on_settings_changed(const String &p_device, int p_kind) {
	if (apply_to_settings && p_kind == int(kind) && p_device != device) {
		device = p_device;
		refresh();
	}
}

void AudioDeviceOptionButton::_on_about_to_popup() {
	refresh();
}

void AudioDeviceOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	device = get_item_metadata(p_idx);
	AudioDeviceSettingsServer *settings = AudioDeviceSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		// The settings refuse names that the driver does not know: the button shows what is active.
		if (kind == KIND_INPUT) {
			settings->set_input_device(device);
			device = settings->get_input_device();
		} else {
			settings->set_output_device(device);
			device = settings->get_output_device();
		}
		refresh();
	}
	emit_signal(SNAME("device_selected"), device);
}

void AudioDeviceOptionButton::_select_device_item() {
	select(get_devices().find(device));
}

void AudioDeviceOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void AudioDeviceOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const AudioDeviceSettingsServer *settings = AudioDeviceSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		device = kind == KIND_INPUT ? settings->get_input_device() : settings->get_output_device();
	}
	PackedStringArray devices = get_system_devices(kind);
	// A stored device that is not plugged in stays visible instead of silently becoming "Default".
	if (!device.is_empty() && !devices.has(device)) {
		devices.push_back(device);
	}
	clear();
	for (const String &name : devices) {
		add_item(name);
		set_item_metadata(get_item_count() - 1, name);
	}
	_select_device_item();
}

PackedStringArray AudioDeviceOptionButton::get_devices() const {
	PackedStringArray devices;
	for (int idx = 0; idx < get_item_count(); idx++) {
		devices.push_back(get_item_metadata(idx));
	}
	return devices;
}

void AudioDeviceOptionButton::set_device_kind(Kind p_kind) {
	if (kind != p_kind) {
		kind = p_kind;
		_refresh_if_inside_tree();
	}
}

AudioDeviceOptionButton::Kind AudioDeviceOptionButton::get_device_kind() const {
	return kind;
}

void AudioDeviceOptionButton::set_device(const String &p_device) {
	const String name = p_device.is_empty() ? String(DEFAULT_DEVICE) : p_device;
	if (device == name) {
		return;
	}
	device = name;
	if (get_devices().has(device)) {
		_select_device_item();
	} else {
		_refresh_if_inside_tree();
	}
}

String AudioDeviceOptionButton::get_device() const {
	return device;
}

void AudioDeviceOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool AudioDeviceOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void AudioDeviceOptionButton::_bind_methods() {
	ClassDB::bind_static_method("AudioDeviceOptionButton", D_METHOD("get_system_devices", "kind"), &AudioDeviceOptionButton::get_system_devices);

	ClassDB::bind_method(D_METHOD("set_device_kind", "kind"), &AudioDeviceOptionButton::set_device_kind);
	ClassDB::bind_method(D_METHOD("get_device_kind"), &AudioDeviceOptionButton::get_device_kind);
	ClassDB::bind_method(D_METHOD("set_device", "device"), &AudioDeviceOptionButton::set_device);
	ClassDB::bind_method(D_METHOD("get_device"), &AudioDeviceOptionButton::get_device);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &AudioDeviceOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &AudioDeviceOptionButton::is_applying_to_settings);

	ClassDB::bind_method(D_METHOD("refresh"), &AudioDeviceOptionButton::refresh);
	ClassDB::bind_method(D_METHOD("get_devices"), &AudioDeviceOptionButton::get_devices);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "device_kind", PROPERTY_HINT_ENUM, "Output,Input"), "set_device_kind", "get_device_kind");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "device"), "set_device", "get_device");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("device_selected", PropertyInfo(Variant::STRING, "device")));

	BIND_ENUM_CONSTANT(KIND_OUTPUT);
	BIND_ENUM_CONSTANT(KIND_INPUT);
}

AudioDeviceOptionButton::AudioDeviceOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &AudioDeviceOptionButton::_on_item_selected));
	PopupMenu *popup = get_popup();
	popup->connect(SNAME("about_to_popup"), callable_mp(this, &AudioDeviceOptionButton::_on_about_to_popup));
	popup->set_search_bar_enabled(true);
	popup->set_search_bar_min_item_count(SEARCH_MIN_ITEM_COUNT);
}
