/**************************************************************************/
/*  input_action_option_button.cpp                                        */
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

#include "input_action_option_button.h"

#include "core/config/engine.h"
#include "core/core_string_names.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/input_icon_server.h"

void InputActionOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Action names are identifiers, not translatable text. Not in the constructor: it reaches the theme too early.
			set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				InputMap::get_singleton()->connect(SNAME("project_settings_loaded"), callable_mp(this, &InputActionOptionButton::_queue_refresh));
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			const Callable queue_refresh = callable_mp(this, &InputActionOptionButton::_queue_refresh);
			if (InputMap::get_singleton()->is_connected(SNAME("project_settings_loaded"), queue_refresh)) {
				InputMap::get_singleton()->disconnect(SNAME("project_settings_loaded"), queue_refresh);
			}
			_watch_layers(false);
		} break;
	}
}

void InputActionOptionButton::_watch_layers(bool p_watch) {
	const Callable queue_refresh = callable_mp(this, &InputActionOptionButton::_queue_refresh);
	for (int layer = 0; layer < 2; layer++) {
		const Ref<InputActions> actions = p_watch ? InputMap::get_singleton()->get_input_actions(InputMap::InputActionLayer(layer)) : Ref<InputActions>();
		if (watched_layers[layer] == actions) {
			continue;
		}
		if (watched_layers[layer].is_valid() && watched_layers[layer]->is_connected(CoreStringName(changed), queue_refresh)) {
			watched_layers[layer]->disconnect(CoreStringName(changed), queue_refresh);
		}
		watched_layers[layer] = actions;
		if (actions.is_valid()) {
			actions->connect(CoreStringName(changed), queue_refresh);
		}
	}
}

void InputActionOptionButton::_queue_refresh() {
	if (refresh_queued) {
		return;
	}
	refresh_queued = true;
	// Several changes in one frame (a whole InputMap reload) rebuild the list once.
	callable_mp(this, &InputActionOptionButton::refresh).call_deferred();
}

void InputActionOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	action = get_item_metadata(p_idx);
	emit_signal(SNAME("action_selected"), action);
}

void InputActionOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void InputActionOptionButton::refresh() {
	refresh_queued = false;
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	_watch_layers(true);
	InputMap *input_map = InputMap::get_singleton();
	InputIconServer *icons = InputIconServer::get_singleton();
	const TypedArray<StringName> actions = input_map->get_actions();
	clear();
	int selected_item = -1;
	for (int i = 0; i < actions.size(); i++) {
		const StringName name = actions[i];
		if (!show_builtin_actions && input_map->is_builtin_action_name(name)) {
			continue;
		}
		add_item(String(name));
		const int idx = get_item_count() - 1;
		set_item_metadata(idx, name);
		const List<Ref<InputEvent>> *events = input_map->action_get_events(name);
		if (icons != nullptr && events != nullptr && !events->is_empty()) {
			const Ref<Texture2D> event_icon = icons->get_icon(events->front()->get());
			if (event_icon.is_valid()) {
				set_item_icon(idx, event_icon);
			}
		}
		if (name == action) {
			selected_item = idx;
		}
	}
	select(selected_item);
	if (selected_item < 0) {
		// No blank button: a stored action that is not listed (removed, or a hidden built-in one) shows its name.
		set_text(action == StringName() ? RTR("Select an action") : String(action));
	}
}

void InputActionOptionButton::set_action(const StringName &p_action) {
	if (action == p_action) {
		return;
	}
	action = p_action;
	_refresh_if_inside_tree();
}

StringName InputActionOptionButton::get_action() const {
	return action;
}

void InputActionOptionButton::set_show_builtin_actions(bool p_show) {
	if (show_builtin_actions != p_show) {
		show_builtin_actions = p_show;
		_refresh_if_inside_tree();
	}
}

bool InputActionOptionButton::is_showing_builtin_actions() const {
	return show_builtin_actions;
}

void InputActionOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_action", "action"), &InputActionOptionButton::set_action);
	ClassDB::bind_method(D_METHOD("get_action"), &InputActionOptionButton::get_action);
	ClassDB::bind_method(D_METHOD("set_show_builtin_actions", "show"), &InputActionOptionButton::set_show_builtin_actions);
	ClassDB::bind_method(D_METHOD("is_showing_builtin_actions"), &InputActionOptionButton::is_showing_builtin_actions);
	ClassDB::bind_method(D_METHOD("refresh"), &InputActionOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "action", PROPERTY_HINT_INPUT_NAME), "set_action", "get_action");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_builtin_actions"), "set_show_builtin_actions", "is_showing_builtin_actions");

	ADD_SIGNAL(MethodInfo("action_selected", PropertyInfo(Variant::STRING_NAME, "action")));
}

InputActionOptionButton::InputActionOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &InputActionOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &InputActionOptionButton::refresh));
}
