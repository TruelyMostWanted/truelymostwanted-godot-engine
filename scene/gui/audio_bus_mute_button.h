/**************************************************************************/
/*  audio_bus_mute_button.h                                               */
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
#include "scene/scene_string_names.h"

// A Button that mutes one audio bus and shows if it is muted (#953): pressed = muted.
class AudioBusMuteButton : public Button {
	GDCLASS(AudioBusMuteButton, Button);

	StringName bus_name = SceneStringName(Master);
	bool store = true;
	bool icon_muted = false; // The state that `icon` shows.
	float icon_scale = 1.0; // The size of `icon`, compared to the theme icon.

	struct ThemeCache {
		Ref<Texture2D> muted;
		Ref<Texture2D> unmuted;
	} theme_cache;

	const Ref<Texture2D> &_get_state_icon() const;
	float _get_icon_scale() const;
	void _update_icon();
	// Shows the state of the bus, without a signal.
	void _refresh();

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual void toggled(bool p_pressed) override;
	virtual String _get_accessibility_name() const override;

public:
	PackedStringArray get_configuration_warnings() const override;

	void set_bus_name(const StringName &p_name);
	StringName get_bus_name() const { return bus_name; }
	void set_store(bool p_store);
	bool is_store() const { return store; }

	AudioBusMuteButton();
};
