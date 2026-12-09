/**************************************************************************/
/*  window_option_button.h                                                */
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

class Window;

// A window menu (#750): the root window, then every Window node of the running scene tree (popups excluded), by
// title or name. The list follows SceneTree.node_added and node_removed for windows (rebuilt once per frame).
// Selecting an entry emits `window_selected`. In the editor the list stays empty.
class WindowOptionButton : public OptionButton {
	GDCLASS(WindowOptionButton, OptionButton);

	bool refresh_queued = false;

	void _on_item_selected(int p_idx);
	void _on_tree_node_changed(Node *p_node);
	void _queue_refresh();
	void _collect_windows(Node *p_node, LocalVector<Window *> &r_windows) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The window of the selected entry, or null.
	Window *get_selected_window() const;

	// Rebuilds the list from the scene tree.
	void refresh();

	WindowOptionButton();
};
