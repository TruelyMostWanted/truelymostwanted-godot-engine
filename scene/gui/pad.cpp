/**************************************************************************/
/*  pad.cpp                                                               */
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

#include "pad.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/style_box_texture.h"
#include "scene/theme/theme_db.h"
#include "scene/theme/theme_owner.h"

void Pad::input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMIDI> midi = p_event;
	const int note = _get_used_midi_note();
	if (midi.is_null() || note == MIDI_NOTE_NONE || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	// Some devices send the end of a note as a hit with strength 0.
	if (midi->get_message() != MIDIMessage::NOTE_ON || midi->get_velocity() <= 0) {
		return;
	}
	const int channel = _get_used_midi_channel();
	if (midi->get_pitch() != note || (channel != MIDI_CHANNEL_ANY && midi->get_channel() != channel)) {
		return;
	}
	if (is_disabled() || !is_visible_in_tree()) {
		return;
	}

	// The event is not accepted: every pad with this note is pressed.
	next_velocity = MIN(midi->get_velocity() / 127.0f, 1.0f);
	press();
}

void Pad::_press_begins() {
	press_velocity = next_velocity;
	next_velocity = 1.0f;
}

void Pad::_start_press_feedback() {
	if (is_shortcut_feedback() && is_inside_tree() && in_shortcut_feedback) {
		// The timer runs. It gets the new end when it is over, a restart on each press of a quick roll costs more.
		light_end = OS::get_singleton()->get_ticks_usec() + uint64_t(GLOBAL_GET_CACHED(double, "gui/timers/button_shortcut_feedback_highlight_time") * 1000000.0);
		return;
	}
	if (shortcut_feedback_timer && !shortcut_feedback_timer->is_inside_tree()) {
		return; // The pad is just entering the tree. Without the timer it would stay lit.
	}
	Button::_start_press_feedback();
	if (shortcut_feedback_timer && !shortcut_feedback_timer->is_inside_tree()) {
		in_shortcut_feedback = false; // The timer could not be added: a child pressed the pad while both enter the tree.
	}
}

void Pad::_shortcut_feedback_timeout() {
	if (light_end != 0) {
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		if (now < light_end) {
			shortcut_feedback_timer->start((light_end - now) / 1000000.0);
			return;
		}
		light_end = 0;
		shortcut_feedback_timer->set_wait_time(GLOBAL_GET_CACHED(double, "gui/timers/button_shortcut_feedback_highlight_time"));
	}
	Button::_shortcut_feedback_timeout();
}

void Pad::press() {
	if (is_disabled()) {
		return;
	}
	Button::press();
	_start_press_feedback();
}

void Pad::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	queue_redraw();
}

void Pad::set_midi_note(int p_midi_note) {
	ERR_FAIL_COND_MSG(p_midi_note < -1 || p_midi_note > 127, vformat("The MIDI note %d is not between 0 and 127. Use -1 for none.", p_midi_note));
	midi_note = p_midi_note;
	// Without a note, only an own `_input()` of a script needs the events.
	set_process_input(_get_used_midi_note() != MIDI_NOTE_NONE || GDVIRTUAL_IS_OVERRIDDEN(_input));
}

void Pad::set_midi_channel(int p_midi_channel) {
	ERR_FAIL_COND_MSG(p_midi_channel < -1 || p_midi_channel > 15, vformat("The MIDI channel %d is not between 0 and 15. Use -1 for any.", p_midi_channel));
	midi_channel = p_midi_channel;
}

void Pad::set_pad_config(const Ref<PadConfig> &p_pad_config) {
	if (pad_config == p_pad_config) {
		return;
	}
	if (pad_config.is_valid()) {
		pad_config->disconnect_changed(callable_mp(this, &Pad::_pad_config_changed));
	}
	pad_config = p_pad_config;
	if (pad_config.is_valid()) {
		pad_config->connect_changed(callable_mp(this, &Pad::_pad_config_changed));
	}
	_pad_config_changed();
}

PackedStringArray Pad::_get_config_fields() const {
	PackedStringArray fields;
	if (pad_config.is_null()) {
		return fields;
	}
	if (!pad_config->get_text().is_empty()) {
		fields.push_back("text");
	}
	if (pad_config->get_icon().is_valid()) {
		fields.push_back("icon");
	}
	if (pad_config->get_shortcut().is_valid()) {
		fields.push_back("shortcut");
	}
	if (pad_config->get_color().a > 0) {
		fields.push_back("color");
	}
	if (pad_config->get_midi_note() != MIDI_NOTE_NONE) {
		fields.push_back("midi_note");
	}
	if (pad_config->get_midi_channel() != MIDI_CHANNEL_ANY) {
		fields.push_back("midi_channel");
	}
	return fields;
}

void Pad::_validate_property(PropertyInfo &p_property) const {
	if (config_fields.has(p_property.name)) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY;
	}
}

void Pad::_pad_config_changed() {
	const PackedStringArray fields = _get_config_fields();
	if (fields != config_fields) { // Not for each new value, the inspector is built again.
		config_fields = fields;
		notify_property_list_changed();
	}
	set_text(get_text()); // Takes the text of the file, or the own one again.
	set_process_input(_get_used_midi_note() != MIDI_NOTE_NONE || GDVIRTUAL_IS_OVERRIDDEN(_input));
	set_process_shortcut_input(_get_used_shortcut().is_valid() || GDVIRTUAL_IS_OVERRIDDEN(_shortcut_input));
	queue_accessibility_update();
	queue_redraw();
	update_minimum_size();
}

String Pad::_get_translated_text(const String &p_text) const {
	if (pad_config.is_valid() && !pad_config->get_text().is_empty()) {
		return Button::_get_translated_text(pad_config->get_text());
	}
	return Button::_get_translated_text(p_text);
}

Ref<Texture2D> Pad::_get_used_icon() const {
	if (pad_config.is_valid() && pad_config->get_icon().is_valid()) {
		return pad_config->get_icon();
	}
	return Button::_get_used_icon();
}

Ref<Shortcut> Pad::_get_used_shortcut() const {
	if (pad_config.is_valid() && pad_config->get_shortcut().is_valid()) {
		return pad_config->get_shortcut();
	}
	return Button::_get_used_shortcut();
}

Color Pad::_get_used_color() const {
	if (pad_config.is_valid() && pad_config->get_color().a > 0) {
		return pad_config->get_color();
	}
	return color;
}

int Pad::_get_used_midi_note() const {
	if (pad_config.is_valid() && pad_config->get_midi_note() != MIDI_NOTE_NONE) {
		return pad_config->get_midi_note();
	}
	return midi_note;
}

int Pad::_get_used_midi_channel() const {
	if (pad_config.is_valid() && pad_config->get_midi_channel() != MIDI_CHANNEL_ANY) {
		return pad_config->get_midi_channel();
	}
	return midi_channel;
}

void Pad::_update_theme_item_cache() {
	Button::_update_theme_item_cache();

	// `Control` also finds what a theme sets for `Button`. That is for normal buttons, so the pad looks up its own types only.
	ThemeOwner *owner = _get_theme_owner();
	Vector<StringName> all_types;
	owner->get_theme_type_dependencies(this, StringName(), all_types);
	Vector<StringName> types;
	for (const StringName &type : all_types) {
		if (type == get_class_static() || !ClassDB::is_parent_class(get_class_static(), type)) {
			types.push_back(type);
		}
	}

	const auto find_box = [&](const StringName &p_name) -> Ref<StyleBox> {
		if (has_theme_stylebox_override(p_name)) {
			return get_theme_stylebox(p_name);
		}
		if (owner->has_theme_item_in_types(Theme::DATA_TYPE_STYLEBOX, p_name, types)) {
			return owner->get_theme_item_in_types(Theme::DATA_TYPE_STYLEBOX, p_name, types);
		}
		return Ref<StyleBox>();
	};
	const auto find_color = [&](const StringName &p_name, StateLook &r_look, LookColor p_which) {
		r_look.has_color[p_which] = true;
		if (has_theme_color_override(p_name)) {
			r_look.colors[p_which] = get_theme_color(p_name);
		} else if (owner->has_theme_item_in_types(Theme::DATA_TYPE_COLOR, p_name, types)) {
			r_look.colors[p_which] = owner->get_theme_item_in_types(Theme::DATA_TYPE_COLOR, p_name, types);
		} else {
			r_look.has_color[p_which] = false;
		}
	};

	const Ref<StyleBox> panel = find_box(SceneStringName(panel));
	if (panel.is_valid()) {
		theme_cache.panel = panel;
	}
	for (Ref<StyleBox> &tinted_panel : tinted_panels) {
		tinted_panel.unref();
	}

	static const struct {
		const char *box;
		const char *box_mirrored;
		const char *font_color;
		const char *icon_color;
	} items[LOOK_FOCUS + 1] = {
		{ "normal", "normal_mirrored", "font_color", "icon_normal_color" },
		{ "pressed", "pressed_mirrored", "font_pressed_color", "icon_pressed_color" },
		{ "hover", "hover_mirrored", "font_hover_color", "icon_hover_color" },
		{ "disabled", "disabled_mirrored", "font_disabled_color", "icon_disabled_color" },
		{ "hover_pressed", "hover_pressed_mirrored", "font_hover_pressed_color", "icon_hover_pressed_color" },
		{ nullptr, nullptr, "font_focus_color", "icon_focus_color" },
	};
	const bool rtl = is_layout_rtl();
	for (int i = 0; i <= LOOK_FOCUS; i++) {
		StateLook &look = looks[i];
		look.box.unref();
		if (items[i].box) {
			if (rtl) {
				look.box = find_box(items[i].box_mirrored);
			}
			if (look.box.is_null()) {
				look.box = find_box(items[i].box);
			}
		}
		find_color(items[i].font_color, look, LOOK_FONT);
		find_color(items[i].icon_color, look, LOOK_ICON);
	}

	// A pressed pad under the mouse looks pressed, a pad in focus as at rest, if nothing else is set.
	const auto fall_back = [&](int p_mode, int p_to) {
		if (p_mode != LOOK_FOCUS && looks[p_mode].box.is_null()) {
			looks[p_mode].box = looks[p_to].box;
		}
		for (int i = 0; i < LOOK_COLOR_MAX; i++) {
			if (!looks[p_mode].has_color[i]) {
				looks[p_mode].colors[i] = looks[p_to].colors[i];
				looks[p_mode].has_color[i] = looks[p_to].has_color[i];
			}
		}
	};
	fall_back(DRAW_HOVER_PRESSED, DRAW_PRESSED);
	fall_back(LOOK_FOCUS, DRAW_NORMAL);

	Vector<Ref<StyleBox>> boxes;
	for (int i = 0; i < LOOK_FOCUS; i++) {
		boxes.push_back(looks[i].box.is_valid() ? looks[i].box : theme_cache.panel);
	}
	_set_largest_styleboxes(boxes);
}

Color Pad::_get_tint(DrawMode p_mode) const {
	const Color used_color = _get_used_color();
	float brightness = 1.0f;
	float opacity = 1.0f;
	switch (p_mode) {
		case DRAW_NORMAL: {
			brightness = 0.55f;
		} break;
		case DRAW_HOVER: {
			brightness = 0.72f;
		} break;
		case DRAW_DISABLED: {
			brightness = 0.55f;
			opacity = 0.4f;
		} break;
		case DRAW_PRESSED:
		case DRAW_HOVER_PRESSED: {
		} break;
	}
	return Color(used_color.r * brightness, used_color.g * brightness, used_color.b * brightness, used_color.a * opacity);
}

Ref<StyleBox> Pad::_get_tinted_panel(DrawMode p_mode) const {
	const Color used_color = _get_used_color();
	if (tinted_color != used_color) {
		for (Ref<StyleBox> &tinted_panel : tinted_panels) {
			tinted_panel.unref();
		}
		tinted_color = used_color;
	}

	const DrawMode mode = p_mode == DRAW_HOVER_PRESSED ? DRAW_PRESSED : p_mode;
	Ref<StyleBox> &tinted_panel = tinted_panels[mode];
	if (tinted_panel.is_valid()) {
		return tinted_panel;
	}

	const Color tint = _get_tint(mode);
	const Ref<StyleBoxFlat> flat_box = theme_cache.panel;
	const Ref<StyleBoxTexture> texture_box = theme_cache.panel;
	const Ref<StyleBoxLine> line_box = theme_cache.panel;
	if (flat_box.is_valid()) {
		const Ref<StyleBoxFlat> copy = flat_box->duplicate();
		copy->set_bg_color(flat_box->get_bg_color() * tint);
		copy->set_shadow_color(flat_box->get_shadow_color() * tint);
		// The border is lighter while the pad is lit, also for people who see colors badly.
		const Color light(1, 1, 1, tint.a);
		copy->set_border_color(flat_box->get_border_color() * (mode == DRAW_PRESSED ? tint.lerp(light, 0.55f) : tint));
		tinted_panel = copy;
	} else if (texture_box.is_valid()) {
		const Ref<StyleBoxTexture> copy = texture_box->duplicate();
		copy->set_modulate(texture_box->get_modulate() * tint);
		tinted_panel = copy;
	} else if (line_box.is_valid()) {
		const Ref<StyleBoxLine> copy = line_box->duplicate();
		copy->set_color(line_box->get_color() * tint);
		tinted_panel = copy;
	} else {
		tinted_panel = theme_cache.panel; // An empty box, or one with an own `_draw()`.
	}
	return tinted_panel;
}

Ref<StyleBox> Pad::_get_current_stylebox() const {
	const DrawMode mode = get_draw_mode();
	return looks[mode].box.is_valid() ? looks[mode].box : _get_tinted_panel(mode);
}

Color Pad::_get_look_color(LookColor p_which, const Color &p_theme_color) const {
	const DrawMode mode = get_draw_mode();
	const StateLook &look = looks[mode == DRAW_NORMAL && has_focus(true) ? LOOK_FOCUS : (int)mode];
	if (look.has_color[p_which]) {
		return look.colors[p_which];
	}
	// The pad does not know how other boxes look.
	if (is_flat() || looks[mode].box.is_valid() || Object::cast_to<StyleBoxEmpty>(*theme_cache.panel)) {
		return p_theme_color;
	}

	const Ref<StyleBox> box = _get_tinted_panel(mode);
	const Ref<StyleBoxFlat> flat_box = box;
	const Ref<StyleBoxTexture> texture_box = box;
	const Ref<StyleBoxLine> line_box = box;
	Color back = _get_tint(mode);
	if (flat_box.is_valid()) {
		back = flat_box->get_bg_color();
	} else if (texture_box.is_valid()) {
		back = texture_box->get_modulate(); // The picture itself counts as white.
	} else if (line_box.is_valid()) {
		back = line_box->get_color();
	}
	const float shade = back.get_luminance() > 0.56f ? 0.0f : 1.0f;
	return Color(shade, shade, shade, mode == DRAW_DISABLED ? 0.4f : 1.0f);
}

void Pad::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_color", "color"), &Pad::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &Pad::get_color);
	ClassDB::bind_method(D_METHOD("set_midi_note", "midi_note"), &Pad::set_midi_note);
	ClassDB::bind_method(D_METHOD("get_midi_note"), &Pad::get_midi_note);
	ClassDB::bind_method(D_METHOD("set_midi_channel", "midi_channel"), &Pad::set_midi_channel);
	ClassDB::bind_method(D_METHOD("get_midi_channel"), &Pad::get_midi_channel);
	ClassDB::bind_method(D_METHOD("set_pad_config", "pad_config"), &Pad::set_pad_config);
	ClassDB::bind_method(D_METHOD("get_pad_config"), &Pad::get_pad_config);

	ClassDB::bind_method(D_METHOD("get_press_velocity"), &Pad::get_press_velocity);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "pad_config", PROPERTY_HINT_RESOURCE_TYPE, PadConfig::get_class_static()), "set_pad_config", "get_pad_config");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_note", PROPERTY_HINT_ENUM, PadConfig::get_midi_note_hint("None")), "set_midi_note", "get_midi_note");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_channel", PROPERTY_HINT_ENUM, PadConfig::get_midi_channel_hint("Any")), "set_midi_channel", "get_midi_channel");

	BIND_CONSTANT(MIDI_CHANNEL_ANY);
	BIND_CONSTANT(MIDI_NOTE_NONE);

	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, Pad, panel);
}

Pad::Pad() {
	set_action_mode(ACTION_MODE_BUTTON_PRESS);
}
