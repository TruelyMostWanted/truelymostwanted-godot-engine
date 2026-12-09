/**************************************************************************/
/*  screen_option_button.cpp                                              */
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

#include "screen_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "servers/display/display_server.h"
#include "servers/settings/window_settings_server.h"

String ScreenOptionButton::get_screen_label(int p_screen) {
	const DisplayServer *display_server = DisplayServer::get_singleton();
	String label = itos(p_screen + 1);
	if (display_server == nullptr || p_screen < 0 || p_screen >= display_server->get_screen_count()) {
		return label;
	}
	const Size2i size = display_server->screen_get_size(p_screen);
	label += vformat(String(U": %d \u00D7 %d"), size.width, size.height);
	const float refresh_rate = display_server->screen_get_refresh_rate(p_screen);
	if (refresh_rate > 0.0f) {
		label += vformat(" @ %d Hz", int(Math::round(refresh_rate)));
	}
	return label;
}

void ScreenOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && !connected && !Engine::get_singleton()->is_editor_hint()) {
				settings->connect(SNAME("screen_changed"), callable_mp(this, &ScreenOptionButton::_on_settings_changed));
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && connected) {
				settings->disconnect(SNAME("screen_changed"), callable_mp(this, &ScreenOptionButton::_on_settings_changed));
			}
			connected = false;
		} break;
	}
}

void ScreenOptionButton::_on_settings_changed(int p_screen) {
	if (apply_to_settings && p_screen != screen) {
		screen = p_screen;
		refresh();
	}
}

void ScreenOptionButton::_on_about_to_popup() {
	refresh();
}

void ScreenOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	screen = get_item_metadata(p_idx);
	WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		settings->set_screen(screen);
		screen = settings->get_screen();
		refresh();
	}
	emit_signal(SNAME("screen_selected"), screen);
}

void ScreenOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void ScreenOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		screen = settings->get_screen();
	}
	clear();
	add_item(atr(TTRC("Primary")));
	set_item_metadata(0, int(DisplayServerEnums::SCREEN_PRIMARY));
	const DisplayServer *display_server = DisplayServer::get_singleton();
	const int screen_count = display_server != nullptr ? display_server->get_screen_count() : 0;
	for (int i = 0; i < screen_count; i++) {
		add_item(get_screen_label(i));
		set_item_metadata(get_item_count() - 1, i);
	}
	// A stored screen that is not connected stays visible instead of silently becoming another screen.
	if (screen >= screen_count) {
		add_item(get_screen_label(screen));
		set_item_metadata(get_item_count() - 1, screen);
	}
	int selected_item = -1;
	for (int idx = 0; idx < get_item_count(); idx++) {
		if (int(get_item_metadata(idx)) == screen) {
			selected_item = idx;
			break;
		}
	}
	select(selected_item);
}

void ScreenOptionButton::set_screen(int p_screen) {
	ERR_FAIL_COND_MSG(p_screen < DisplayServerEnums::SCREEN_PRIMARY, "The screen must be SCREEN_PRIMARY or a screen index.");
	if (screen == p_screen) {
		return;
	}
	screen = p_screen;
	_refresh_if_inside_tree();
}

int ScreenOptionButton::get_screen() const {
	return screen;
}

void ScreenOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool ScreenOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void ScreenOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_screen", "screen"), &ScreenOptionButton::set_screen);
	ClassDB::bind_method(D_METHOD("get_screen"), &ScreenOptionButton::get_screen);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &ScreenOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &ScreenOptionButton::is_applying_to_settings);
	ClassDB::bind_method(D_METHOD("refresh"), &ScreenOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "screen", PROPERTY_HINT_RANGE, "-2,16,1,or_greater"), "set_screen", "get_screen");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("screen_selected", PropertyInfo(Variant::INT, "screen")));
}

ScreenOptionButton::ScreenOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &ScreenOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &ScreenOptionButton::_on_about_to_popup));
}
