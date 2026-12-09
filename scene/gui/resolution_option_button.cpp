/**************************************************************************/
/*  resolution_option_button.cpp                                          */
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

#include "resolution_option_button.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "servers/display/display_server.h"
#include "servers/settings/window_settings_server.h"

// The built-in list when `resolutions` is empty: common 16:9 and 16:10 sizes.
static const Vector2i BUILTIN_RESOLUTIONS[] = {
	Vector2i(1280, 720),
	Vector2i(1280, 800),
	Vector2i(1366, 768),
	Vector2i(1600, 900),
	Vector2i(1680, 1050),
	Vector2i(1920, 1080),
	Vector2i(1920, 1200),
	Vector2i(2560, 1440),
	Vector2i(2560, 1600),
	Vector2i(3840, 2160),
};

// True if `p_size` is one of the sizes on offer (own or built-in), not only listed because it is stored.
static bool _is_offered(const PackedVector2Array &p_resolutions, const Vector2i &p_size) {
	if (p_resolutions.is_empty()) {
		for (const Vector2i &size : BUILTIN_RESOLUTIONS) {
			if (size == p_size) {
				return true;
			}
		}
		return false;
	}
	for (const Vector2 &size : p_resolutions) {
		if (Vector2i(size) == p_size) {
			return true;
		}
	}
	return false;
}

LocalVector<Vector2i> ResolutionOptionButton::get_listed_resolutions() const {
	LocalVector<Vector2i> sizes;
	if (resolutions.is_empty()) {
		for (const Vector2i &size : BUILTIN_RESOLUTIONS) {
			sizes.push_back(size);
		}
	} else {
		for (const Vector2 &size : resolutions) {
			sizes.push_back(Vector2i(size));
		}
	}

	const DisplayServer *display_server = DisplayServer::get_singleton();
	Size2i screen_size;
	if (display_server != nullptr && display_server->get_screen_count() > 0) {
		const int resolved = screen >= display_server->get_screen_count() ? int(DisplayServerEnums::SCREEN_PRIMARY) : screen;
		screen_size = display_server->screen_get_size(resolved);
	}
	LocalVector<Vector2i> listed;
	for (const Vector2i &size : sizes) {
		const bool fits = screen_size.width <= 0 || (size.x <= screen_size.width && size.y <= screen_size.height);
		if (fits && size.x > 0 && size.y > 0 && !listed.has(size)) {
			listed.push_back(size);
		}
	}
	if (include_current && display_server != nullptr) {
		const Vector2i window_size = display_server->window_get_size(DisplayServerEnums::MAIN_WINDOW_ID);
		if (window_size.x > 0 && window_size.y > 0 && !listed.has(window_size)) {
			listed.push_back(window_size);
		}
	}
	// A stored resolution that is not in the list stays visible instead of silently becoming another one.
	if (resolution.x > 0 && resolution.y > 0 && !listed.has(resolution)) {
		listed.push_back(resolution);
	}
	listed.sort();
	return listed;
}

void ResolutionOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && !connected && !Engine::get_singleton()->is_editor_hint()) {
				settings->connect(SNAME("window_size_changed"), callable_mp(this, &ResolutionOptionButton::_on_resolution_changed));
				settings->connect(SNAME("screen_changed"), callable_mp(this, &ResolutionOptionButton::_on_screen_changed));
				connected = true;
			}
			refresh();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
			if (settings != nullptr && connected) {
				settings->disconnect(SNAME("window_size_changed"), callable_mp(this, &ResolutionOptionButton::_on_resolution_changed));
				settings->disconnect(SNAME("screen_changed"), callable_mp(this, &ResolutionOptionButton::_on_screen_changed));
			}
			connected = false;
		} break;
	}
}

void ResolutionOptionButton::_on_resolution_changed(const Vector2i &p_size) {
	if (apply_to_settings && p_size != resolution) {
		resolution = p_size;
		refresh();
	}
}

void ResolutionOptionButton::_on_screen_changed(int p_screen) {
	if (apply_to_settings && p_screen != screen) {
		screen = p_screen;
		refresh();
	}
}

void ResolutionOptionButton::_on_about_to_popup() {
	refresh();
}

void ResolutionOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	resolution = get_item_metadata(p_idx);
	WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		settings->set_window_size(resolution);
		resolution = settings->get_window_size();
		refresh();
	}
	emit_signal(SNAME("resolution_selected"), resolution);
}

void ResolutionOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void ResolutionOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	if (apply_to_settings && settings != nullptr) {
		resolution = settings->get_window_size();
		screen = settings->get_screen();
	}
	// Nothing stored yet: show the size the window has now instead of an empty selection.
	Vector2i shown = resolution;
	const DisplayServer *display_server = DisplayServer::get_singleton();
	if ((shown.x <= 0 || shown.y <= 0) && include_current && display_server != nullptr) {
		shown = display_server->window_get_size(DisplayServerEnums::MAIN_WINDOW_ID);
	}
	clear();
	int selected_item = -1;
	for (const Vector2i &size : get_listed_resolutions()) {
		const String size_text = vformat(String(U"%d \u00D7 %d"), size.x, size.y);
		const bool custom = size == resolution && !_is_offered(resolutions, size);
		add_item(custom ? vformat(RTR("Custom (%s)"), size_text) : size_text);
		set_item_metadata(get_item_count() - 1, size);
		if (size == shown) {
			selected_item = get_item_count() - 1;
		}
	}
	select(selected_item);
	if (selected_item < 0) {
		set_text(RTR("Select a resolution"));
	}
}

void ResolutionOptionButton::set_resolution(const Vector2i &p_resolution) {
	if (resolution == p_resolution) {
		return;
	}
	resolution = p_resolution;
	_refresh_if_inside_tree();
}

Vector2i ResolutionOptionButton::get_resolution() const {
	return resolution;
}

void ResolutionOptionButton::set_screen(int p_screen) {
	ERR_FAIL_COND_MSG(p_screen < DisplayServerEnums::SCREEN_PRIMARY, "The screen must be SCREEN_PRIMARY or a screen index.");
	if (screen == p_screen) {
		return;
	}
	screen = p_screen;
	_refresh_if_inside_tree();
}

int ResolutionOptionButton::get_screen() const {
	return screen;
}

void ResolutionOptionButton::set_resolutions(const PackedVector2Array &p_resolutions) {
	resolutions = p_resolutions;
	_refresh_if_inside_tree();
}

PackedVector2Array ResolutionOptionButton::get_resolutions() const {
	return resolutions;
}

void ResolutionOptionButton::set_include_current(bool p_include) {
	if (include_current != p_include) {
		include_current = p_include;
		_refresh_if_inside_tree();
	}
}

bool ResolutionOptionButton::is_including_current() const {
	return include_current;
}

void ResolutionOptionButton::set_apply_to_settings(bool p_apply) {
	if (apply_to_settings != p_apply) {
		apply_to_settings = p_apply;
		_refresh_if_inside_tree();
	}
}

bool ResolutionOptionButton::is_applying_to_settings() const {
	return apply_to_settings;
}

void ResolutionOptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_resolution", "resolution"), &ResolutionOptionButton::set_resolution);
	ClassDB::bind_method(D_METHOD("get_resolution"), &ResolutionOptionButton::get_resolution);
	ClassDB::bind_method(D_METHOD("set_screen", "screen"), &ResolutionOptionButton::set_screen);
	ClassDB::bind_method(D_METHOD("get_screen"), &ResolutionOptionButton::get_screen);
	ClassDB::bind_method(D_METHOD("set_resolutions", "resolutions"), &ResolutionOptionButton::set_resolutions);
	ClassDB::bind_method(D_METHOD("get_resolutions"), &ResolutionOptionButton::get_resolutions);
	ClassDB::bind_method(D_METHOD("set_include_current", "include"), &ResolutionOptionButton::set_include_current);
	ClassDB::bind_method(D_METHOD("is_including_current"), &ResolutionOptionButton::is_including_current);
	ClassDB::bind_method(D_METHOD("set_apply_to_settings", "apply"), &ResolutionOptionButton::set_apply_to_settings);
	ClassDB::bind_method(D_METHOD("is_applying_to_settings"), &ResolutionOptionButton::is_applying_to_settings);
	ClassDB::bind_method(D_METHOD("refresh"), &ResolutionOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "resolution", PROPERTY_HINT_NONE, "suffix:px"), "set_resolution", "get_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "screen", PROPERTY_HINT_RANGE, "-2,16,1,or_greater"), "set_screen", "get_screen");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "resolutions"), "set_resolutions", "get_resolutions");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "include_current"), "set_include_current", "is_including_current");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "apply_to_settings"), "set_apply_to_settings", "is_applying_to_settings");

	ADD_SIGNAL(MethodInfo("resolution_selected", PropertyInfo(Variant::VECTOR2I, "size")));
}

ResolutionOptionButton::ResolutionOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &ResolutionOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &ResolutionOptionButton::_on_about_to_popup));
}
