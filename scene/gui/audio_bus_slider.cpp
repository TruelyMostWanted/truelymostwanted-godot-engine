/**************************************************************************/
/*  audio_bus_slider.cpp                                                  */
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

#include "audio_bus_slider.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"
#include "servers/settings/audio_bus_settings_server.h"

double AudioBusSliderImpl::value_to_db(DisplayMode p_mode, double p_value) {
	if (p_mode == DISPLAY_DECIBEL) {
		return CLAMP(p_value, MIN_DECIBEL, MAX_DECIBEL);
	}
	return p_value <= 0.0 ? MIN_DECIBEL : CLAMP(Math::linear_to_db(p_value / 100.0), MIN_DECIBEL, MAX_DECIBEL);
}

double AudioBusSliderImpl::db_to_value(DisplayMode p_mode, double p_db) {
	if (p_mode == DISPLAY_DECIBEL) {
		return CLAMP(p_db, MIN_DECIBEL, MAX_DECIBEL);
	}
	// 100 % is 0 dB; a bus louder than that shows 100 %.
	return p_db <= MIN_DECIBEL ? 0.0 : CLAMP(Math::db_to_linear(p_db) * 100.0, 0.0, 100.0);
}

void AudioBusSliderImpl::setup(Slider *p_slider, const Callable &p_refresh) {
	slider = p_slider;
	refresh_callable = p_refresh;
	update_range();
}

bool AudioBusSliderImpl::_use_store(const StringName &p_bus_name, bool p_store, bool p_mute) {
	// The settings server takes only the player buses with the value stored; otherwise the bus is written directly.
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	if (!p_store || server == nullptr || !server->is_player_bus(p_bus_name)) {
		return false;
	}
	return p_mute ? server->is_storing_mute() : server->is_storing_volume();
}

bool AudioBusSliderImpl::_is_mute_waiting(const StringName &p_bus_name, int p_bus) {
	const AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	if (server->get_apply_mode() == SettingsServer::APPLY_MODE_IMMEDIATE) {
		return false;
	}
	const bool chosen = server->is_bus_mute(p_bus_name);
	const Ref<AudioBusSettings> applied = server->get_applied_settings();
	if (applied.is_valid()) {
		const Array buses = applied->get_buses();
		for (int i = 0; i < buses.size(); i++) {
			const Ref<AudioBusSetting> bus = buses[i];
			if (bus.is_valid() && StringName(bus->get_bus_name()) == p_bus_name) {
				return bus->is_mute() != chosen;
			}
		}
	}
	// A bus without an applied record: added after the settings were read.
	return AudioServer::get_singleton()->is_bus_mute(p_bus) != chosen;
}

bool AudioBusSliderImpl::read_bus_mute(const StringName &p_bus_name, int p_bus, bool p_store) {
	if (_use_store(p_bus_name, p_store, true) && _is_mute_waiting(p_bus_name, p_bus)) {
		return AudioBusSettingsServer::get_singleton()->is_bus_mute(p_bus_name);
	}
	return AudioServer::get_singleton()->is_bus_mute(p_bus);
}

void AudioBusSliderImpl::write_bus_mute(const StringName &p_bus_name, int p_bus, bool p_mute, bool p_store) {
	if (_use_store(p_bus_name, p_store, true)) {
		AudioBusSettingsServer::get_singleton()->set_bus_mute(p_bus_name, p_mute);
		if (_is_mute_waiting(p_bus_name, p_bus)) {
			return;
		}
	}
	// Also with the settings: they write nothing if they have the value already, but a script changed the bus.
	AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server->is_bus_mute(p_bus) != p_mute) {
		audio_server->set_bus_mute(p_bus, p_mute);
	}
}

void AudioBusSliderImpl::update_range() {
	// A new range clamps the value and emits value_changed; that clamped value must not reach the bus.
	applying = true;
	if (display_mode == DISPLAY_DECIBEL) {
		slider->set_min(MIN_DECIBEL);
		slider->set_max(MAX_DECIBEL);
		slider->set_step(0.1);
	} else {
		slider->set_min(0.0);
		slider->set_max(100.0);
		slider->set_step(1.0);
	}
	applying = false;
}

void AudioBusSliderImpl::enter_tree() {
	AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server != nullptr && !audio_server->is_connected(SNAME("bus_layout_changed"), refresh_callable)) {
		audio_server->connect(SNAME("bus_layout_changed"), refresh_callable);
	}
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	if (server != nullptr && !server->is_connected(SNAME("bus_volume_changed"), refresh_callable.unbind(2))) {
		server->connect(SNAME("bus_volume_changed"), refresh_callable.unbind(2));
	}
	connected = true;
	update_range();
	refresh();
}

void AudioBusSliderImpl::exit_tree() {
	if (!connected) {
		return;
	}
	connected = false;
	AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server != nullptr && audio_server->is_connected(SNAME("bus_layout_changed"), refresh_callable)) {
		audio_server->disconnect(SNAME("bus_layout_changed"), refresh_callable);
	}
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	if (server != nullptr && server->is_connected(SNAME("bus_volume_changed"), refresh_callable.unbind(2))) {
		server->disconnect(SNAME("bus_volume_changed"), refresh_callable.unbind(2));
	}
}

void AudioBusSliderImpl::refresh() {
	AudioServer *audio_server = AudioServer::get_singleton();
	// In the editor the slider neither reads the editor's buses nor rewrites its saved value.
	if (applying || bus_name == StringName() || audio_server == nullptr || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const int bus = audio_server->get_bus_index(bus_name);
	if (bus < 0) {
		return;
	}
	slider->set_value_no_signal(db_to_value(display_mode, audio_server->get_bus_volume_db(bus)));
}

void AudioBusSliderImpl::apply(double p_value) {
	AudioServer *audio_server = AudioServer::get_singleton();
	if (applying || bus_name == StringName() || audio_server == nullptr || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const int bus = audio_server->get_bus_index(bus_name);
	if (bus < 0) {
		return;
	}
	applying = true;
	if (_use_store(bus_name, store, false)) {
		AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
		if (display_mode == DISPLAY_LINEAR) {
			server->set_bus_volume_linear(bus_name, float(p_value / 100.0));
		} else {
			server->set_bus_volume_db(bus_name, float(p_value));
		}
	} else if (display_mode == DISPLAY_LINEAR) {
		audio_server->set_bus_volume_linear(bus, float(p_value / 100.0));
	} else {
		audio_server->set_bus_volume_db(bus, float(p_value));
	}
	if (mute_on_zero) {
		const bool at_zero = p_value <= slider->get_min();
		if (at_zero && !audio_server->is_bus_mute(bus)) {
			write_bus_mute(bus_name, bus, true, store);
			zero_muted = true;
		} else if (!at_zero && zero_muted) {
			write_bus_mute(bus_name, bus, false, store);
			zero_muted = false;
		}
	}
	applying = false;
}

void AudioBusSliderImpl::set_bus_name(const StringName &p_name) {
	if (bus_name == p_name) {
		return;
	}
	bus_name = p_name;
	zero_muted = false;
	refresh();
	slider->update_configuration_warnings();
}

void AudioBusSliderImpl::set_display_mode(DisplayMode p_mode) {
	if (display_mode == p_mode) {
		return;
	}
	display_mode = p_mode;
	update_range();
	refresh();
}

void AudioBusSliderImpl::set_store(bool p_store) {
	store = p_store;
}

void AudioBusSliderImpl::set_mute_on_zero(bool p_enabled) {
	mute_on_zero = p_enabled;
	if (!p_enabled) {
		zero_muted = false;
	}
}

void AudioBusSliderImpl::toggle_mute() {
	AudioServer *audio_server = AudioServer::get_singleton();
	const int bus = audio_server != nullptr ? audio_server->get_bus_index(bus_name) : -1;
	if (bus < 0) {
		return;
	}
	zero_muted = false;
	write_bus_mute(bus_name, bus, !read_bus_mute(bus_name, bus, store), store);
}

PackedStringArray AudioBusSliderImpl::get_warnings() const {
	PackedStringArray warnings;
	AudioServer *audio_server = AudioServer::get_singleton();
	if (bus_name != StringName() && audio_server != nullptr && audio_server->get_bus_index(bus_name) < 0) {
		warnings.push_back(vformat(RTR("The project has no audio bus \"%s\"."), bus_name));
	}
	return warnings;
}

void AudioBusHSlider::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			impl.enter_tree();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			impl.exit_tree();
		} break;
	}
}

PackedStringArray AudioBusHSlider::get_configuration_warnings() const {
	PackedStringArray warnings = HSlider::get_configuration_warnings();
	warnings.append_array(impl.get_warnings());
	return warnings;
}

void AudioBusHSlider::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus_name", "bus_name"), &AudioBusHSlider::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name"), &AudioBusHSlider::get_bus_name);
	ClassDB::bind_method(D_METHOD("set_display_mode", "display_mode"), &AudioBusHSlider::set_display_mode);
	ClassDB::bind_method(D_METHOD("get_display_mode"), &AudioBusHSlider::get_display_mode);
	ClassDB::bind_method(D_METHOD("set_store", "store"), &AudioBusHSlider::set_store);
	ClassDB::bind_method(D_METHOD("is_store"), &AudioBusHSlider::is_store);
	ClassDB::bind_method(D_METHOD("set_mute_on_zero", "enabled"), &AudioBusHSlider::set_mute_on_zero);
	ClassDB::bind_method(D_METHOD("is_mute_on_zero"), &AudioBusHSlider::is_mute_on_zero);
	ClassDB::bind_method(D_METHOD("toggle_mute"), &AudioBusHSlider::toggle_mute);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus_name", PROPERTY_HINT_AUDIO_BUS), "set_bus_name", "get_bus_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "display_mode", PROPERTY_HINT_ENUM, "Linear,Decibel"), "set_display_mode", "get_display_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store"), "set_store", "is_store");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mute_on_zero"), "set_mute_on_zero", "is_mute_on_zero");

	BIND_ENUM_CONSTANT(DISPLAY_LINEAR);
	BIND_ENUM_CONSTANT(DISPLAY_DECIBEL);
}

AudioBusHSlider::AudioBusHSlider() {
	impl.setup(this, callable_mp(this, &AudioBusHSlider::_refresh));
	connect(SceneStringName(value_changed), callable_mp(this, &AudioBusHSlider::_apply_value));
}

void AudioBusVSlider::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			impl.enter_tree();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			impl.exit_tree();
		} break;
	}
}

PackedStringArray AudioBusVSlider::get_configuration_warnings() const {
	PackedStringArray warnings = VSlider::get_configuration_warnings();
	warnings.append_array(impl.get_warnings());
	return warnings;
}

void AudioBusVSlider::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus_name", "bus_name"), &AudioBusVSlider::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name"), &AudioBusVSlider::get_bus_name);
	ClassDB::bind_method(D_METHOD("set_display_mode", "display_mode"), &AudioBusVSlider::set_display_mode);
	ClassDB::bind_method(D_METHOD("get_display_mode"), &AudioBusVSlider::get_display_mode);
	ClassDB::bind_method(D_METHOD("set_store", "store"), &AudioBusVSlider::set_store);
	ClassDB::bind_method(D_METHOD("is_store"), &AudioBusVSlider::is_store);
	ClassDB::bind_method(D_METHOD("set_mute_on_zero", "enabled"), &AudioBusVSlider::set_mute_on_zero);
	ClassDB::bind_method(D_METHOD("is_mute_on_zero"), &AudioBusVSlider::is_mute_on_zero);
	ClassDB::bind_method(D_METHOD("toggle_mute"), &AudioBusVSlider::toggle_mute);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus_name", PROPERTY_HINT_AUDIO_BUS), "set_bus_name", "get_bus_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "display_mode", PROPERTY_HINT_ENUM, "Linear,Decibel"), "set_display_mode", "get_display_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store"), "set_store", "is_store");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mute_on_zero"), "set_mute_on_zero", "is_mute_on_zero");

	BIND_ENUM_CONSTANT(DISPLAY_LINEAR);
	BIND_ENUM_CONSTANT(DISPLAY_DECIBEL);
}

AudioBusVSlider::AudioBusVSlider() {
	impl.setup(this, callable_mp(this, &AudioBusVSlider::_refresh));
	connect(SceneStringName(value_changed), callable_mp(this, &AudioBusVSlider::_apply_value));
}
