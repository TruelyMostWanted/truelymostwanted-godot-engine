/**************************************************************************/
/*  pad.h                                                                 */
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

#include "scene/gui/button.h"
#include "scene/resources/pad_config.h"

// A colored button that reacts on press, also to a MIDI note, and knows how hard it was hit (#929).
class Pad : public Button {
	GDCLASS(Pad, Button);

public:
	enum {
		MIDI_CHANNEL_ANY = -1,
		MIDI_NOTE_NONE = -1,
	};

private:
	Color color = Color(0.45, 0.45, 0.5, 1);
	int32_t midi_note = MIDI_NOTE_NONE;
	int32_t midi_channel = MIDI_CHANNEL_ANY;
	float press_velocity = 1.0f;
	float next_velocity = 1.0f; // Strength of the MIDI hit that is about to press the pad, else 1.0.
	Ref<PadConfig> pad_config;

	void _pad_config_changed();

protected:
	static void _bind_methods();
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual void _press_begins() override;
	virtual String _get_translated_text(const String &p_text) const override;
	virtual Ref<Texture2D> _get_used_icon() const override;
	virtual Ref<Shortcut> _get_used_shortcut() const override;

	// The value of `pad_config` if it is set there, else the own one.
	Color _get_used_color() const;
	int _get_used_midi_note() const;
	int _get_used_midi_channel() const;

public:
	virtual void press() override;

	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_midi_note(int p_midi_note);
	int get_midi_note() const { return midi_note; }
	void set_midi_channel(int p_midi_channel);
	int get_midi_channel() const { return midi_channel; }
	void set_pad_config(const Ref<PadConfig> &p_pad_config);
	Ref<PadConfig> get_pad_config() const { return pad_config; }

	float get_press_velocity() const { return press_velocity; }

	Pad();
};
