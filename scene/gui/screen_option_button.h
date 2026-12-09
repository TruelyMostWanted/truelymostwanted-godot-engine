/**************************************************************************/
/*  screen_option_button.h                                                */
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
#include "servers/display/display_server_enums.h"

// A screen menu (#750): "Primary" (DisplayServer.SCREEN_PRIMARY), then one entry per screen with its size and refresh
// rate. DisplayServer has no screen-change signal: the list is rebuilt when the button enters the tree and when the
// popup opens. With `apply_to_settings` a selection sets WindowSettingsServer.screen and the button follows it.
// In the editor the list stays empty.
class ScreenOptionButton : public OptionButton {
	GDCLASS(ScreenOptionButton, OptionButton);

	int screen = DisplayServerEnums::SCREEN_PRIMARY;
	bool apply_to_settings = false;
	bool connected = false;

	void _on_item_selected(int p_idx);
	void _on_settings_changed(int p_screen);
	void _on_about_to_popup();
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// C++ only. The label of a screen entry: "1: 2560 x 1440 @ 144 Hz".
	static String get_screen_label(int p_screen);

	void set_screen(int p_screen);
	int get_screen() const;
	void set_apply_to_settings(bool p_apply);
	bool is_applying_to_settings() const;

	// Rebuilds the list from the screens of the system.
	void refresh();

	ScreenOptionButton();
};
