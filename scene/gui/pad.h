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

	struct ThemeCache {
		Ref<StyleBox> panel;
	} theme_cache;

	enum LookColor {
		LOOK_FONT,
		LOOK_ICON,
		LOOK_COLOR_MAX,
	};

	// What the pad itself or a theme for pads sets for one state. All else comes from `panel` and the color of the pad.
	struct StateLook {
		Ref<StyleBox> box; // Drawn without tint.
		Color colors[LOOK_COLOR_MAX];
		bool has_color[LOOK_COLOR_MAX] = {};
	};
	static constexpr int LOOK_FOCUS = DRAW_HOVER_PRESSED + 1; // Only colors, `Button` draws the box on top.
	StateLook looks[LOOK_FOCUS + 1]; // By `DrawMode`.

	// Copies of `panel` by `DrawMode`, made when a state is drawn first. "Hover pressed" looks like "pressed".
	mutable Ref<StyleBox> tinted_panels[DRAW_HOVER_PRESSED];
	mutable Color tinted_color;

	uint64_t light_end = 0; // In microseconds, only set if the pad was pressed again while it is lit.

	PackedStringArray config_fields; // The properties that `pad_config` sets, gray in the inspector.

	PackedStringArray _get_config_fields() const;
	void _pad_config_changed();
	Color _get_tint(DrawMode p_mode) const;
	Ref<StyleBox> _get_tinted_panel(DrawMode p_mode) const;
	Color _get_look_color(LookColor p_which, const Color &p_theme_color) const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual void _press_begins() override;
	virtual void _start_press_feedback() override;
	virtual void _shortcut_feedback_timeout() override;
	virtual bool _takes_shortcut_if_disabled() const override { return false; } // Another page of pads can have the same key.
	virtual String _get_translated_text(const String &p_text) const override;
	virtual Ref<Texture2D> _get_used_icon() const override;
	virtual Ref<Shortcut> _get_used_shortcut() const override;
	virtual void _update_theme_item_cache() override;
	virtual Ref<StyleBox> _get_current_stylebox() const override;
	virtual Color _get_used_font_color(const Color &p_theme_color) const override { return _get_look_color(LOOK_FONT, p_theme_color); }
	virtual Color _get_used_icon_color(const Color &p_theme_color) const override { return _get_look_color(LOOK_ICON, p_theme_color); }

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
