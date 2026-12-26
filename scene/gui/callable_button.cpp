/**************************************************************************/
/*  callable_button.cpp                                                   */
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

#include "callable_button.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"

void CallableButton::_calls_changed() {
	update_configuration_warnings();
}

void CallableButton::_notification(int p_what) {
	// The warnings depend on the declared names in the project settings: refresh them while the editor edits those.
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Callable changed = callable_mp(this, &CallableButton::_calls_changed);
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

void CallableButton::pressed() {
	// In the editor a pressed button runs nothing: the registered callables belong to the running game.
	if (calls.is_null() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	calls->run(this);
}

void CallableButton::set_calls(const Ref<NamedCalls> &p_calls) {
	if (calls == p_calls) {
		return;
	}
	const Callable changed = callable_mp(this, &CallableButton::_calls_changed);
	if (calls.is_valid()) {
		calls->disconnect(CoreStringName(changed), changed);
	}
	calls = p_calls;
	if (calls.is_valid()) {
		calls->connect(CoreStringName(changed), changed);
	}
	update_configuration_warnings();
}

Ref<NamedCalls> CallableButton::get_calls() const {
	return calls;
}

PackedStringArray CallableButton::get_call_warnings(const Ref<NamedCalls> &p_calls) {
	PackedStringArray warnings;
	if (p_calls.is_null()) {
		return warnings;
	}
	const PackedStringArray declared = CallableServer::get_declared_names();
	for (const Variant &item : p_calls->get_calls()) {
		const Ref<NamedCall> call = item;
		if (call.is_null() || call->get_call_name() == StringName()) {
			warnings.push_back(RTR("A call has no name. Set \"call_name\" to a name registered in the CallableServer."));
			continue;
		}
		const String call_name = call->get_call_name();
		if (!declared.is_empty() && !declared.has(call_name)) {
			warnings.push_back(vformat(RTR("The call name \"%s\" is not declared in the project setting \"%s\"."), call_name, CallableServer::SETTING_NAMES));
		}
	}
	return warnings;
}

PackedStringArray CallableButton::get_configuration_warnings() const {
	PackedStringArray warnings = Button::get_configuration_warnings();
	if (calls.is_null() || calls->get_calls().is_empty()) {
		warnings.push_back(RTR("No calls are set: pressing this button does nothing. Add a NamedCall to \"calls\"."));
		return warnings;
	}
	warnings.append_array(get_call_warnings(calls));
	return warnings;
}

void CallableButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_calls", "calls"), &CallableButton::set_calls);
	ClassDB::bind_method(D_METHOD("get_calls"), &CallableButton::get_calls);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "calls", PROPERTY_HINT_RESOURCE_TYPE, NamedCalls::get_class_static()), "set_calls", "get_calls");
}
