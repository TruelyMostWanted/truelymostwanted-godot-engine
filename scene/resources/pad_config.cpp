/**************************************************************************/
/*  pad_config.cpp                                                        */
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

#include "pad_config.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void PadConfig::set_text(const String &p_text) {
	if (text == p_text) {
		return;
	}
	text = p_text;
	emit_changed();
}

void PadConfig::set_icon(const Ref<Texture2D> &p_icon) {
	if (icon == p_icon) {
		return;
	}
	// A texture that changes inside, such as to a new size, is a change of the config as well.
	if (icon.is_valid()) {
		icon->disconnect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	icon = p_icon;
	if (icon.is_valid()) {
		icon->connect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	emit_changed();
}

void PadConfig::set_shortcut(const Ref<Shortcut> &p_shortcut) {
	if (shortcut == p_shortcut) {
		return;
	}
	// New events inside the shortcut are a change of the config as well.
	if (shortcut.is_valid()) {
		shortcut->disconnect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	shortcut = p_shortcut;
	if (shortcut.is_valid()) {
		shortcut->connect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	emit_changed();
}

void PadConfig::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	emit_changed();
}

void PadConfig::set_midi_note(int p_midi_note) {
	ERR_FAIL_COND_MSG(p_midi_note < -1 || p_midi_note > 127, vformat("The MIDI note %d is not between 0 and 127. Use -1 for none.", p_midi_note));
	if (midi_note == p_midi_note) {
		return;
	}
	midi_note = p_midi_note;
	emit_changed();
}

void PadConfig::set_midi_channel(int p_midi_channel) {
	ERR_FAIL_COND_MSG(p_midi_channel < -1 || p_midi_channel > 15, vformat("The MIDI channel %d is not between 0 and 15. Use -1 for any.", p_midi_channel));
	if (midi_channel == p_midi_channel) {
		return;
	}
	midi_channel = p_midi_channel;
	emit_changed();
}

TypedArray<PackedStringArray> PadConfig::get_translatable_strings() const {
	TypedArray<PackedStringArray> result;
	if (!text.is_empty()) {
		result.push_back(PackedStringArray({ text }));
	}
	return result;
}

String PadConfig::get_midi_note_hint(const String &p_empty) {
	static const char *note_names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
	String hint = p_empty + ":-1";
	for (int i = 0; i < 128; i++) {
		hint += vformat(",%d (%s%d)", i, note_names[i % 12], i / 12 - 1); // 60 is C4.
	}
	return hint;
}

String PadConfig::get_midi_channel_hint(const String &p_empty) {
	String hint = p_empty + ":-1";
	for (int i = 0; i < 16; i++) {
		hint += "," + itos(i);
	}
	return hint;
}

void PadConfig::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_text", "text"), &PadConfig::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &PadConfig::get_text);
	ClassDB::bind_method(D_METHOD("set_icon", "icon"), &PadConfig::set_icon);
	ClassDB::bind_method(D_METHOD("get_icon"), &PadConfig::get_icon);
	ClassDB::bind_method(D_METHOD("set_shortcut", "shortcut"), &PadConfig::set_shortcut);
	ClassDB::bind_method(D_METHOD("get_shortcut"), &PadConfig::get_shortcut);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &PadConfig::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &PadConfig::get_color);
	ClassDB::bind_method(D_METHOD("set_midi_note", "midi_note"), &PadConfig::set_midi_note);
	ClassDB::bind_method(D_METHOD("get_midi_note"), &PadConfig::get_midi_note);
	ClassDB::bind_method(D_METHOD("set_midi_channel", "midi_channel"), &PadConfig::set_midi_channel);
	ClassDB::bind_method(D_METHOD("get_midi_channel"), &PadConfig::get_midi_channel);

	ClassDB::bind_method(D_METHOD("get_translatable_strings"), &PadConfig::get_translatable_strings);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "icon", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_icon", "get_icon");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shortcut", PROPERTY_HINT_RESOURCE_TYPE, Shortcut::get_class_static()), "set_shortcut", "get_shortcut");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_note", PROPERTY_HINT_ENUM, get_midi_note_hint("From Pad")), "set_midi_note", "get_midi_note");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "midi_channel", PROPERTY_HINT_ENUM, get_midi_channel_hint("From Pad")), "set_midi_channel", "get_midi_channel");
}
