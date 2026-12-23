/**************************************************************************/
/*  pad_config.h                                                          */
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

#pragma once

#include "core/input/shortcut.h"
#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/resources/texture.h"

// Settings of a pad in a file (#929): how it looks and what presses it. An empty value means "not set":
// the pad uses its own.
class PadConfig : public Resource {
	GDCLASS(PadConfig, Resource);

	String text;
	Ref<Texture2D> icon;
	Ref<Shortcut> shortcut;
	Color color = Color(0, 0, 0, 0);
	int32_t midi_note = -1;
	int32_t midi_channel = -1;

protected:
	static void _bind_methods();

public:
	void set_text(const String &p_text);
	String get_text() const { return text; }
	void set_icon(const Ref<Texture2D> &p_icon);
	Ref<Texture2D> get_icon() const { return icon; }
	void set_shortcut(const Ref<Shortcut> &p_shortcut);
	Ref<Shortcut> get_shortcut() const { return shortcut; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_midi_note(int p_midi_note);
	int get_midi_note() const { return midi_note; }
	void set_midi_channel(int p_midi_channel);
	int get_midi_channel() const { return midi_channel; }

	TypedArray<PackedStringArray> get_translatable_strings() const;

	// The lists of the inspector for `PROPERTY_HINT_ENUM`, `p_empty` is the text for -1.
	static String get_midi_note_hint(const String &p_empty);
	static String get_midi_channel_hint(const String &p_empty);
};
