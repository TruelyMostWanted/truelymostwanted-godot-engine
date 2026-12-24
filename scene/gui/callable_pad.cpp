/**************************************************************************/
/*  callable_pad.cpp                                                      */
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

#include "callable_pad.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/callable_button.h"

void CallablePad::_notification(int p_what) {
	// The warnings depend on the declared names in the project settings, as in `CallableButton`.
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Callable changed = callable_mp(this, &CallablePad::_calls_changed);
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (settings && !settings->is_connected(SNAME("settings_changed"), changed)) {
				settings->connect(SNAME("settings_changed"), changed);
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (settings && settings->is_connected(SNAME("settings_changed"), changed)) {
				settings->disconnect(SNAME("settings_changed"), changed);
			}
		} break;
	}
}

void CallablePad::_calls_changed() {
	update_configuration_warnings();
}

void CallablePad::_run(const Ref<NamedCalls> &p_calls) {
	const Ref<NamedCalls> running = p_calls; // A function may give the pad other calls.
	if (running.is_null() || !is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	running->run(this);
}

void CallablePad::pressed() {
	if (!is_toggle_mode()) {
		_run(calls);
	}
}

void CallablePad::toggled(bool p_pressed) {
	if (!p_pressed) {
		_run(calls_when_off);
	} else if (!_is_press_repeated()) { // A lit pad of a group that is pressed again stays lit.
		_run(calls);
	}
}

void CallablePad::_set_calls(Ref<NamedCalls> &r_calls, const Ref<NamedCalls> &p_new_calls) {
	if (r_calls == p_new_calls) {
		return;
	}
	// Counted, because both properties can have the same file.
	const Callable changed = callable_mp(this, &CallablePad::_calls_changed);
	if (r_calls.is_valid()) {
		r_calls->disconnect_changed(changed);
	}
	r_calls = p_new_calls;
	if (r_calls.is_valid()) {
		r_calls->connect_changed(changed, CONNECT_REFERENCE_COUNTED);
	}
	update_configuration_warnings();
}

void CallablePad::set_calls(const Ref<NamedCalls> &p_calls) {
	_set_calls(calls, p_calls);
}

void CallablePad::set_calls_when_off(const Ref<NamedCalls> &p_calls_when_off) {
	_set_calls(calls_when_off, p_calls_when_off);
}

PackedStringArray CallablePad::get_configuration_warnings() const {
	PackedStringArray warnings = Pad::get_configuration_warnings();

	const bool has_calls = calls.is_valid() && !calls->get_calls().is_empty();
	const bool has_calls_when_off = calls_when_off.is_valid() && !calls_when_off->get_calls().is_empty();
	if (!has_calls && !(is_toggle_mode() && has_calls_when_off)) {
		warnings.push_back(RTR("No calls are set: pressing this pad does nothing. Add a NamedCall to \"calls\"."));
	}
	if (has_calls_when_off && !is_toggle_mode()) {
		warnings.push_back(RTR("\"calls_when_off\" never runs. Turn on \"toggle_mode\"."));
	}

	// On and off often call the same function, one warning is enough.
	PackedStringArray call_warnings = CallableButton::get_call_warnings(calls);
	call_warnings.append_array(CallableButton::get_call_warnings(calls_when_off));
	for (const String &warning : call_warnings) {
		if (!warnings.has(warning)) {
			warnings.push_back(warning);
		}
	}
	return warnings;
}

void CallablePad::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_calls", "calls"), &CallablePad::set_calls);
	ClassDB::bind_method(D_METHOD("get_calls"), &CallablePad::get_calls);
	ClassDB::bind_method(D_METHOD("set_calls_when_off", "calls_when_off"), &CallablePad::set_calls_when_off);
	ClassDB::bind_method(D_METHOD("get_calls_when_off"), &CallablePad::get_calls_when_off);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "calls", PROPERTY_HINT_RESOURCE_TYPE, NamedCalls::get_class_static()), "set_calls", "get_calls");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "calls_when_off", PROPERTY_HINT_RESOURCE_TYPE, NamedCalls::get_class_static()), "set_calls_when_off", "get_calls_when_off");
}
