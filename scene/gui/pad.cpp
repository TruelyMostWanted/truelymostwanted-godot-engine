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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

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

void Pad::_pad_config_changed() {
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

	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_note", PROPERTY_HINT_RANGE, "-1,127,1"), "set_midi_note", "get_midi_note");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_channel", PROPERTY_HINT_RANGE, "-1,15,1"), "set_midi_channel", "get_midi_channel");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "pad_config", PROPERTY_HINT_RESOURCE_TYPE, PadConfig::get_class_static()), "set_pad_config", "get_pad_config");

	BIND_CONSTANT(MIDI_CHANNEL_ANY);
	BIND_CONSTANT(MIDI_NOTE_NONE);
}

Pad::Pad() {
	set_action_mode(ACTION_MODE_BUTTON_PRESS);
}
