/**************************************************************************/
/*  window_option_button.cpp                                              */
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

#include "window_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

void WindowOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Window titles are not translatable text. Not in the constructor: it reaches the theme too early.
			set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				SceneTree *tree = get_tree();
				tree->connect(SNAME("node_added"), callable_mp(this, &WindowOptionButton::_on_tree_node_changed));
				tree->connect(SNAME("node_removed"), callable_mp(this, &WindowOptionButton::_on_tree_node_changed));
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			SceneTree *tree = get_tree();
			if (tree->is_connected(SNAME("node_added"), callable_mp(this, &WindowOptionButton::_on_tree_node_changed))) {
				tree->disconnect(SNAME("node_added"), callable_mp(this, &WindowOptionButton::_on_tree_node_changed));
				tree->disconnect(SNAME("node_removed"), callable_mp(this, &WindowOptionButton::_on_tree_node_changed));
			}
		} break;
	}
}

void WindowOptionButton::_on_tree_node_changed(Node *p_node) {
	if (Object::cast_to<Window>(p_node) != nullptr && Object::cast_to<Popup>(p_node) == nullptr) {
		_queue_refresh();
	}
}

void WindowOptionButton::_queue_refresh() {
	if (refresh_queued) {
		return;
	}
	refresh_queued = true;
	// Deferred: node_removed is emitted while the window is still in the tree.
	callable_mp(this, &WindowOptionButton::refresh).call_deferred();
}

void WindowOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	emit_signal(SNAME("window_selected"), get_selected_window());
}

void WindowOptionButton::_collect_windows(Node *p_node, LocalVector<Window *> &r_windows) const {
	Window *window = Object::cast_to<Window>(p_node);
	if (window != nullptr && Object::cast_to<Popup>(window) == nullptr && window->is_inside_tree() && !window->is_queued_for_deletion()) {
		r_windows.push_back(window);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_windows(p_node->get_child(i), r_windows);
	}
}

Window *WindowOptionButton::get_selected_window() const {
	const int selected_item = get_selected();
	if (selected_item < 0) {
		return nullptr;
	}
	return Object::cast_to<Window>(ObjectDB::get_instance(ObjectID(uint64_t(get_item_metadata(selected_item)))));
}

void WindowOptionButton::refresh() {
	refresh_queued = false;
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	const Window *previous = get_selected_window();
	LocalVector<Window *> windows;
	_collect_windows(get_tree()->get_root(), windows);
	clear();
	int selected_item = windows.is_empty() ? -1 : 0;
	for (Window *window : windows) {
		const String title = window->get_title();
		add_item(title.is_empty() ? String(window->get_name()) : title);
		set_item_metadata(get_item_count() - 1, uint64_t(window->get_instance_id()));
		if (window == previous) {
			selected_item = get_item_count() - 1;
		}
	}
	select(selected_item);
}

void WindowOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_selected_window"), &WindowOptionButton::get_selected_window);
	ClassDB::bind_method(D_METHOD("refresh"), &WindowOptionButton::refresh);

	ADD_SIGNAL(MethodInfo("window_selected", PropertyInfo(Variant::OBJECT, "window", PROPERTY_HINT_RESOURCE_TYPE, Window::get_class_static())));
}

WindowOptionButton::WindowOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &WindowOptionButton::_on_item_selected));
}
