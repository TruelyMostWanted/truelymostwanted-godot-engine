/**************************************************************************/
/*  graphics_preset_option_button.cpp                                     */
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

#include "graphics_preset_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "servers/settings/graphics_preset_settings_server.h"

void GraphicsPresetOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			GraphicsPresetSettingsServer *settings = GraphicsPresetSettingsServer::get_singleton();
			if (settings != nullptr && !connected && !Engine::get_singleton()->is_editor_hint()) {
				settings->connect(SNAME("preset_changed"), callable_mp(this, &GraphicsPresetOptionButton::_on_settings_changed));
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			GraphicsPresetSettingsServer *settings = GraphicsPresetSettingsServer::get_singleton();
			if (settings != nullptr && connected) {
				settings->disconnect(SNAME("preset_changed"), callable_mp(this, &GraphicsPresetOptionButton::_on_settings_changed));
			}
			connected = false;
		} break;
	}
}

void GraphicsPresetOptionButton::_on_settings_changed(const String &p_preset) {
	if (apply_to_settings && p_preset != preset) {
		preset = p_preset;
		refresh();
	}
}

void GraphicsPresetOptionButton::_on_about_to_popup() {
	refresh();
}

void GraphicsPresetOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	preset = get_item_metadata(p_idx);
	GraphicsPresetSettingsServer *settings = GraphicsPresetSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		// "Custom" is the state after a single change; there is nothing to apply.
		if (preset != GraphicsPresetSettingsServer::get_custom_preset_name()) {
			settings->apply_preset(preset);
			preset = settings->get_current_preset();
			refresh();
		}
	}
	emit_signal(SNAME("preset_selected"), preset);
}

void GraphicsPresetOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void GraphicsPresetOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const GraphicsPresetSettingsServer *settings = GraphicsPresetSettingsServer::get_singleton();
	PackedStringArray names;
	if (settings != nullptr) {
		if (apply_to_settings) {
			preset = settings->get_current_preset();
		}
		names = settings->get_preset_names();
	}
	names.push_back(GraphicsPresetSettingsServer::get_custom_preset_name());
	// A stored preset that no longer exists stays visible instead of silently becoming another one.
	if (!preset.is_empty() && !names.has(preset)) {
		names.push_back(preset);
	}
	clear();
	for (const String &name : names) {
		add_item(atr(name));
		set_item_metadata(get_item_count() - 1, name);
	}
	select(names.find(preset));
}

void GraphicsPresetOptionButton::set_preset(const String &p_preset) {
	if (preset == p_preset) {
		return;
	}
	preset = p_preset;
	_refresh_if_inside_tree();
}

String GraphicsPresetOptionButton::get_preset() const {
	return preset;
}

void GraphicsPresetOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool GraphicsPresetOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void GraphicsPresetOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &GraphicsPresetOptionButton::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset"), &GraphicsPresetOptionButton::get_preset);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &GraphicsPresetOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &GraphicsPresetOptionButton::is_applying_to_settings);
	ClassDB::bind_method(D_METHOD("refresh"), &GraphicsPresetOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "preset"), "set_preset", "get_preset");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("preset_selected", PropertyInfo(Variant::STRING, "preset")));
}

GraphicsPresetOptionButton::GraphicsPresetOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &GraphicsPresetOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &GraphicsPresetOptionButton::_on_about_to_popup));
}
