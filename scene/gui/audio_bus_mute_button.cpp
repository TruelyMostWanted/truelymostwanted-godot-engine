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
#include "scene/resources/dpi_texture.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"
#include "servers/audio/audio_server.h"

const Ref<Texture2D> &AudioBusMuteButton::_get_state_icon() const {
	return icon_muted ? theme_cache.muted : theme_cache.unmuted;
}

// How much larger than the theme icon Button draws it with `expand_icon`. Only an SVG can be drawn again.
float AudioBusMuteButton::_get_icon_scale() const {
	const Ref<DPITexture> svg_icon = _get_state_icon();
	if (!is_expand_icon() || svg_icon.is_null()) {
		return 1.0;
	}
	const Size2 icon_size = svg_icon->get_size();
	if (icon_size.width <= 0.0 || icon_size.height <= 0.0) {
		return 1.0;
	}
	// The same room as in the drawing code of Button.
	const Size2 style_size = get_theme_constant(SNAME("align_to_largest_stylebox")) ? _get_largest_stylebox_size() : _get_current_stylebox()->get_minimum_size();
	Size2 room = get_size() - style_size;
	const float text_width = get_minimum_size_for_text_and_icon(String(), Ref<Texture2D>()).width - style_size.width;
	if (get_icon_alignment() != HORIZONTAL_ALIGNMENT_CENTER && text_width > 0.0) {
		room.width -= text_width + MAX(0, get_theme_constant(SNAME("h_separation")));
	}
	if (get_vertical_icon_alignment() != VERTICAL_ALIGNMENT_CENTER && !get_text().is_empty()) {
		room.height -= get_theme_font(SceneStringName(font))->get_height(get_theme_font_size(SceneStringName(font_size)));
	}
	const Size2 shown = _fit_icon_size(icon_size * MIN(room.width / icon_size.width, room.height / icon_size.height)).round();
	return shown.width > 0.0 ? shown.width / icon_size.width : 1.0;
}

void AudioBusMuteButton::_update_icon() {
	// Without toggle_mode, is_pressed() is the finger on the button, not a state.
	icon_muted = is_toggle_mode() && is_pressed();
	icon_scale = _get_icon_scale();
	const Ref<DPITexture> svg_icon = _get_state_icon();
	if (icon_scale == 1.0f || svg_icon.is_null()) {
		set_button_icon(_get_state_icon());
		return;
	}
	// Stretching the small picture would be blurry. This one has more pixels, but counts as large as the theme icon.
	Ref<DPITexture> sharp_icon = DPITexture::create_from_string(svg_icon->get_source(), svg_icon->get_base_scale() * icon_scale, svg_icon->get_saturation(), svg_icon->get_color_map());
	sharp_icon->set_fix_alpha_border(svg_icon->get_fix_alpha_border());
	sharp_icon->set_premult_alpha(svg_icon->get_premult_alpha());
	sharp_icon->set_size_override(svg_icon->get_size());
	set_button_icon(sharp_icon);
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

void AudioBusMuteButton::gui_input(const Ref<InputEvent> &p_event) {
	Button::gui_input(p_event);

	const Ref<InputEventJoypadButton> joypad_button = p_event;
	if (joypad_button.is_valid() && joypad_button->get_button_index() == JoyButton::A) {
		// By default, `ui_accept` has no button of a gamepad. With A in it, BaseButton has already handled the event.
		if (!p_event->is_action(SNAME("ui_accept"), true)) {
			on_action_event(p_event);
		}
		accept_event(); // A `shortcut` on A must not switch again.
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

		case NOTIFICATION_DRAW: {
			// Everything that changes the size of the picture draws the button. A new icon while drawing would not be drawn.
			if (!Math::is_equal_approx(icon_scale, _get_icon_scale())) {
				callable_mp(this, &AudioBusMuteButton::_update_icon).call_deferred();
			}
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
	ClassDB::bind_method(D_METHOD("set_bus_name", "value"), &AudioBusMuteButton::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name"), &AudioBusMuteButton::get_bus_name);
	ClassDB::bind_method(D_METHOD("set_store", "value"), &AudioBusMuteButton::set_store);
	ClassDB::bind_method(D_METHOD("is_store"), &AudioBusMuteButton::is_store);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus_name", PROPERTY_HINT_AUDIO_BUS), "set_bus_name", "get_bus_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store"), "set_store", "is_store");

	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, AudioBusMuteButton, muted);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, AudioBusMuteButton, unmuted);
}

AudioBusMuteButton::AudioBusMuteButton() {
	set_toggle_mode(true);
}
