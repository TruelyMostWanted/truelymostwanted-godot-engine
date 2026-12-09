/**************************************************************************/
/*  input_device_option_button.h                                          */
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

#include "scene/gui/option_button.h"

// An input device menu (#750): "Any device", "Keyboard", "Mouse" and the connected gamepads. Keyboard and mouse are
// one entry each with device 0, as InputEvent reports them. The list is rebuilt when the button enters the tree, on
// Input.joy_connection_changed and when the popup opens. With `apply_to_settings` a selection sets
// InputSettingsServer.first_player_device_id and the button follows it. In the editor the list stays empty.
class InputDeviceOptionButton : public OptionButton {
	GDCLASS(InputDeviceOptionButton, OptionButton);

public:
	static constexpr int DEVICE_ANY = -1;

private:
	int device = DEVICE_ANY;
	bool show_keyboard = true;
	bool show_mouse = true;
	bool show_joypads = true;
	bool show_any = true;
	bool apply_to_settings = false;
	bool connected = false;
	int first_joypad_item = -1;

	void _on_item_selected(int p_idx);
	void _on_settings_changed(int p_device);
	void _on_joy_connection_changed(int p_device, bool p_connected);
	void _on_about_to_popup();
	void _add_entry(const String &p_label, int p_device);
	void _select_device_item();
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_device(int p_device);
	int get_device() const;
	void set_show_keyboard(bool p_show);
	bool is_showing_keyboard() const;
	void set_show_mouse(bool p_show);
	bool is_showing_mouse() const;
	void set_show_joypads(bool p_show);
	bool is_showing_joypads() const;
	void set_show_any(bool p_show);
	bool is_showing_any() const;
	void set_apply_to_settings(bool p_apply);
	bool is_applying_to_settings() const;

	// Rebuilds the list from the connected devices.
	void refresh();

	InputDeviceOptionButton();
};
