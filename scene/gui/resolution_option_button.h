/**************************************************************************/
/*  resolution_option_button.h                                            */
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

#include "core/templates/local_vector.h"
#include "scene/gui/option_button.h"
#include "servers/display/display_server_enums.h"

// A resolution menu (#750): `resolutions` (empty: a built-in list from 1280 x 720 to 3840 x 2160) without the sizes
// larger than `screen`, plus the current window size with `include_current`. The list is rebuilt when the button
// enters the tree and when the popup opens. With `apply_to_settings` a selection sets WindowSettingsServer.window_size,
// and `resolution` and `screen` follow WindowSettings. In the editor the list stays empty.
class ResolutionOptionButton : public OptionButton {
	GDCLASS(ResolutionOptionButton, OptionButton);

	Vector2i resolution;
	int screen = DisplayServerEnums::SCREEN_PRIMARY;
	PackedVector2Array resolutions;
	bool include_current = true;
	bool apply_to_settings = false;
	bool connected = false;

	void _on_item_selected(int p_idx);
	void _on_resolution_changed(const Vector2i &p_size);
	void _on_screen_changed(int p_screen);
	void _on_about_to_popup();
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// C++ only. The sizes `refresh()` lists, smallest first.
	LocalVector<Vector2i> get_listed_resolutions() const;

	void set_resolution(const Vector2i &p_resolution);
	Vector2i get_resolution() const;
	void set_screen(int p_screen);
	int get_screen() const;
	void set_resolutions(const PackedVector2Array &p_resolutions);
	PackedVector2Array get_resolutions() const;
	void set_include_current(bool p_include);
	bool is_including_current() const;
	void set_apply_to_settings(bool p_apply);
	bool is_applying_to_settings() const;

	// Rebuilds the list.
	void refresh();

	ResolutionOptionButton();
};
