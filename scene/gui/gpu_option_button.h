/**************************************************************************/
/*  gpu_option_button.h                                                   */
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

// A GPU menu (#750): "Automatic", then the adapters of the RenderingDevice (Forward+ and Mobile renderers). On the
// Compatibility renderer and on the Web the adapter list is not known: the button lists only "Automatic" and is
// disabled. The choice takes effect on the next start: with `apply_to_settings` it is stored as
// WindowSettings.gpu_index, which Main reads before the RenderingDevice exists (the --gpu-index argument wins).
class GPUOptionButton : public OptionButton {
	GDCLASS(GPUOptionButton, OptionButton);

public:
	static constexpr int GPU_INDEX_AUTOMATIC = -1;

private:
	int gpu_index = GPU_INDEX_AUTOMATIC;
	bool apply_to_settings = false;
	bool connected = false;

	void _on_item_selected(int p_idx);
	void _on_settings_changed(int p_index);
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The adapter names in index order; empty without a RenderingDevice (Compatibility, Web, headless).
	static PackedStringArray get_adapter_names();

	void set_gpu_index(int p_index);
	int get_gpu_index() const;
	void set_apply_to_settings(bool p_apply);
	bool is_applying_to_settings() const;

	// Rebuilds the list.
	void refresh();

	GPUOptionButton();
};
