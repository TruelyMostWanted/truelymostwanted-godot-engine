/**************************************************************************/
/*  audio_bus_mute_button.cpp                                             */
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

#include "audio_bus_mute_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/audio_bus_slider.h"
#include "scene/main/scene_tree.h"
#include "scene/theme/theme_db.h"
#include "servers/audio/audio_server.h"

void AudioBusMuteButton::_update_icon() {
	// Without toggle_mode, is_pressed() is the finger on the button, not a state.
	icon_muted = is_toggle_mode() && is_pressed();
	set_button_icon(icon_muted ? theme_cache.muted : theme_cache.unmuted);
}

void AudioBusMuteButton::_refresh() {
	if (is_toggle_mode()) {
		bool muted = false;
		const AudioServer *audio_server = AudioServer::get_singleton();
		// The buses of the editor are not the ones of the game.
		if (audio_server != nullptr && !Engine::get_singleton()->is_editor_hint()) {
			const int bus = audio_server->get_bus_index(bus_name);
			muted = bus >= 0 && AudioBusSliderImpl::read_bus_mute(bus_name, bus, store);
		}
		set_pressed_no_signal(muted);
	}
	if (icon_muted != (is_toggle_mode() && is_pressed())) {
		_update_icon();
	}
}

void AudioBusMuteButton::toggled(bool p_pressed) {
	// Outside the tree nothing is written: a scene must not mute a bus while it loads.
	const AudioServer *audio_server = AudioServer::get_singleton();
	if (is_inside_tree() && audio_server != nullptr && !Engine::get_singleton()->is_editor_hint()) {
		const int bus = audio_server->get_bus_index(bus_name);
		if (bus >= 0) {
			AudioBusSliderImpl::write_bus_mute(bus_name, bus, p_pressed, store);
		} else {
			ERR_PRINT(vformat("There is no audio bus \"%s\", so the button \"%s\" does nothing.", bus_name, get_name()));
		}
	}
	_refresh();
}

void AudioBusMuteButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (Engine::get_singleton()->is_editor_hint()) {
				// The warning about a missing bus follows the Audio dock.
				AudioServer *audio_server = AudioServer::get_singleton();
				if (audio_server != nullptr) {
					const Callable update_warnings = callable_mp(static_cast<Node *>(this), &Node::update_configuration_warnings);
					audio_server->connect(SNAME("bus_layout_changed"), update_warnings);
					audio_server->connect(SNAME("bus_renamed"), update_warnings.unbind(3));
				}
			} else {
				// Not the processing of the node: that stops while the game is paused.
				get_tree()->connect(SNAME("process_frame"), callable_mp(this, &AudioBusMuteButton::_refresh));
			}
			_refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			const Callable refresh = callable_mp(this, &AudioBusMuteButton::_refresh);
			if (get_tree()->is_connected(SNAME("process_frame"), refresh)) {
				get_tree()->disconnect(SNAME("process_frame"), refresh);
			}
			AudioServer *audio_server = AudioServer::get_singleton();
			const Callable update_warnings = callable_mp(static_cast<Node *>(this), &Node::update_configuration_warnings);
			if (audio_server != nullptr && audio_server->is_connected(SNAME("bus_layout_changed"), update_warnings)) {
				audio_server->disconnect(SNAME("bus_layout_changed"), update_warnings);
				audio_server->disconnect(SNAME("bus_renamed"), update_warnings.unbind(3));
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_update_icon();
		} break;
	}
}

void AudioBusMuteButton::_validate_property(PropertyInfo &p_property) const {
	// Both belong to the bus: nothing to edit, nothing to save.
	if (p_property.name == "button_pressed" || p_property.name == "icon") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

String AudioBusMuteButton::_get_accessibility_name() const {
	if (!get_text().is_empty() || !get_accessibility_name().is_empty()) {
		return Button::_get_accessibility_name();
	}
	const String tooltip = get_tooltip_text();
	const String name = tooltip.is_empty() ? vformat(atr(ETR("Mute %s")), atr(bus_name)).strip_edges() : atr(tooltip);
	return name + Control::_get_accessibility_name(); // Only the place in the container, if it has one.
}

PackedStringArray AudioBusMuteButton::get_configuration_warnings() const {
	PackedStringArray warnings = Button::get_configuration_warnings();
	const AudioServer *audio_server = AudioServer::get_singleton();
	if (bus_name == StringName()) {
		warnings.push_back(RTR("No audio bus is set, so the button does nothing."));
	} else if (audio_server != nullptr && audio_server->get_bus_index(bus_name) < 0) {
		warnings.push_back(vformat(RTR("The project has no audio bus \"%s\"."), bus_name));
	}
	return warnings;
}

void AudioBusMuteButton::set_bus_name(const StringName &p_name) {
	if (bus_name == p_name) {
		return;
	}
	bus_name = p_name;
	_refresh();
	queue_accessibility_update();
	update_configuration_warnings();
}

void AudioBusMuteButton::set_store(bool p_store) {
	store = p_store;
}

void AudioBusMuteButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus_name", "bus_name"), &AudioBusMuteButton::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name"), &AudioBusMuteButton::get_bus_name);
	ClassDB::bind_method(D_METHOD("set_store", "store"), &AudioBusMuteButton::set_store);
	ClassDB::bind_method(D_METHOD("is_store"), &AudioBusMuteButton::is_store);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus_name", PROPERTY_HINT_AUDIO_BUS), "set_bus_name", "get_bus_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store"), "set_store", "is_store");

	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, AudioBusMuteButton, muted);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, AudioBusMuteButton, unmuted);
}

AudioBusMuteButton::AudioBusMuteButton() {
	set_toggle_mode(true);
}
