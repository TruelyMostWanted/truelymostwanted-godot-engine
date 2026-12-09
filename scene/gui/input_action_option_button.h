/**************************************************************************/
/*  input_action_option_button.h                                          */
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

#include "core/input/input_actions.h"
#include "scene/gui/option_button.h"

// An input action menu (#750): the actions of the InputMap, Godot's built-in `ui_*` actions only with
// `show_builtin_actions`. Each entry shows the InputIconServer icon of the first event of its action when a set has
// one. The list follows the `changed` signal of both action layers and InputMap.project_settings_loaded.
// Selecting an entry emits `action_selected`. In the editor the list stays empty.
class InputActionOptionButton : public OptionButton {
	GDCLASS(InputActionOptionButton, OptionButton);

	StringName action;
	bool show_builtin_actions = false;
	bool refresh_queued = false;
	Ref<InputActions> watched_layers[2];

	void _on_item_selected(int p_idx);
	void _queue_refresh();
	void _watch_layers(bool p_watch);
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_action(const StringName &p_action);
	StringName get_action() const;
	void set_show_builtin_actions(bool p_show);
	bool is_showing_builtin_actions() const;

	// Rebuilds the list from the InputMap.
	void refresh();

	InputActionOptionButton();
};
