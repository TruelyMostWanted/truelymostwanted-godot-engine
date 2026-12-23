/**************************************************************************/
/*  application_server.cpp                                                */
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

#include "application_server.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "servers/display/display_server.h"

ApplicationServer *ApplicationServer::singleton = nullptr;

ApplicationServer *ApplicationServer::get_singleton() {
	return singleton;
}

// One signal per round. The target is worked out again after each one, because a handler may report something itself.
void ApplicationServer::_update() {
	bool left = false;
	while (true) {
		const bool background = (application_paused && !picture_in_picture) || windows_hidden;
		const bool focus = focus_reported && !background;
		if (in_focus && !focus) {
			in_focus = false;
			left = true;
			emit_signal(SNAME("focus_exited"));
		} else if (!in_background && background) {
			in_background = true;
			left = true;
			emit_signal(SNAME("background_entered"));
		} else if (in_background && !background) {
			in_background = false;
			emit_signal(SNAME("background_exited"));
		} else if (!in_focus && focus) {
			in_focus = true;
			emit_signal(SNAME("focus_entered"));
		} else {
			break;
		}
	}
	if (left && SceneTree::get_singleton()) {
		SceneTree::get_singleton()->save_on_suspend();
	}
}

bool ApplicationServer::is_application_in_background() const {
	return in_background;
}

void ApplicationServer::start() {
	application_paused = false;
	picture_in_picture = false;
	window_was_visible = DisplayServer::get_singleton() && DisplayServer::get_singleton()->can_any_window_draw();
	windows_hidden = false;
	focus_reported = true;
	in_background = false;
	in_focus = true;
}

void ApplicationServer::set_application_paused(bool p_paused) {
	if (Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		return;
	}
	application_paused = p_paused;
	_update();
}

void ApplicationServer::set_picture_in_picture(bool p_enabled) {
	if (Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		return;
	}
	picture_in_picture = p_enabled;
	_update();
}

void ApplicationServer::set_windows_visible(bool p_visible) {
	if (Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		return;
	}
	window_was_visible = window_was_visible || p_visible;
	windows_hidden = window_was_visible && !p_visible;
	_update();
}

void ApplicationServer::set_focus_reported(bool p_focused) {
	if (Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		return;
	}
	focus_reported = p_focused;
	_update();
}

void ApplicationServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_application_in_background"), &ApplicationServer::is_application_in_background);

	ADD_SIGNAL(MethodInfo("background_entered"));
	ADD_SIGNAL(MethodInfo("background_exited"));
	ADD_SIGNAL(MethodInfo("focus_entered"));
	ADD_SIGNAL(MethodInfo("focus_exited"));
}

ApplicationServer::ApplicationServer() {
	singleton = this;
}

ApplicationServer::~ApplicationServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
