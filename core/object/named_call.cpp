/**************************************************************************/
/*  named_call.cpp                                                        */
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

#include "named_call.h"

#include "core/config/engine.h"
#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"

void NamedCall::set_call_name(const StringName &p_name) {
	if (call_name == p_name) {
		return;
	}
	call_name = p_name;
	emit_changed();
}

StringName NamedCall::get_call_name() const {
	return call_name;
}

void NamedCall::set_arguments(const Array &p_arguments) {
	arguments = p_arguments;
	emit_changed();
}

Array NamedCall::get_arguments() const {
	return arguments;
}

void NamedCall::set_mode(CallMode p_mode) {
	if (mode == p_mode) {
		return;
	}
	mode = p_mode;
	emit_changed();
}

NamedCall::CallMode NamedCall::get_mode() const {
	return mode;
}

void NamedCall::set_append_source(bool p_append_source) {
	if (append_source == p_append_source) {
		return;
	}
	append_source = p_append_source;
	emit_changed();
}

bool NamedCall::is_appending_source() const {
	return append_source;
}

Error NamedCall::run(Object *p_source) const {
	CallableServer *server = CallableServer::get_singleton();
	ERR_FAIL_NULL_V(server, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V_MSG(call_name == StringName(), ERR_INVALID_PARAMETER, "NamedCall: The call name is empty.");
	Array call_arguments = arguments;
	if (append_source) {
		call_arguments = arguments.duplicate();
		call_arguments.push_back(p_source);
	}
	Array results;
	return server->call_checked(call_name, call_arguments, mode == CALL_ALL, results);
}

void NamedCall::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint() || p_property.name != "call_name") {
		return;
	}
	const PackedStringArray names = CallableServer::get_declared_names();
	if (!names.is_empty()) {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = String(",").join(names);
	}
}

void NamedCall::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_call_name", "call_name"), &NamedCall::set_call_name);
	ClassDB::bind_method(D_METHOD("get_call_name"), &NamedCall::get_call_name);
	ClassDB::bind_method(D_METHOD("set_arguments", "arguments"), &NamedCall::set_arguments);
	ClassDB::bind_method(D_METHOD("get_arguments"), &NamedCall::get_arguments);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &NamedCall::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &NamedCall::get_mode);
	ClassDB::bind_method(D_METHOD("set_append_source", "enabled"), &NamedCall::set_append_source);
	ClassDB::bind_method(D_METHOD("is_appending_source"), &NamedCall::is_appending_source);
	ClassDB::bind_method(D_METHOD("run", "source"), &NamedCall::run, DEFVAL(Variant()));

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "call_name"), "set_call_name", "get_call_name");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "arguments"), "set_arguments", "get_arguments");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "All,First"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "append_source"), "set_append_source", "is_appending_source");

	BIND_ENUM_CONSTANT(CALL_ALL);
	BIND_ENUM_CONSTANT(CALL_FIRST);
}

void NamedCalls::set_calls(const TypedArray<NamedCall> &p_calls) {
	const Callable changed = callable_mp((Resource *)this, &Resource::emit_changed);
	for (const Variant &old : calls) {
		const Ref<NamedCall> call = old;
		if (call.is_valid() && call->is_connected(CoreStringName(changed), changed)) {
			call->disconnect(CoreStringName(changed), changed);
		}
	}
	calls = p_calls;
	for (const Variant &item : calls) {
		const Ref<NamedCall> call = item;
		if (call.is_valid() && !call->is_connected(CoreStringName(changed), changed)) {
			call->connect(CoreStringName(changed), changed);
		}
	}
	emit_changed();
}

TypedArray<NamedCall> NamedCalls::get_calls() const {
	return calls;
}

Error NamedCalls::run(Object *p_source) const {
	Error err = OK;
	const Array running = calls.duplicate(); // A function may change the list, that counts from the next run on.
	for (const Variant &item : running) {
		const Ref<NamedCall> call = item;
		if (call.is_null()) {
			continue;
		}
		const Error call_err = call->run(p_source);
		if (err == OK) {
			err = call_err;
		}
	}
	return err;
}

void NamedCalls::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_calls", "calls"), &NamedCalls::set_calls);
	ClassDB::bind_method(D_METHOD("get_calls"), &NamedCalls::get_calls);
	ClassDB::bind_method(D_METHOD("run", "source"), &NamedCalls::run, DEFVAL(Variant()));

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "calls", PROPERTY_HINT_ARRAY_TYPE, NamedCall::get_class_static()), "set_calls", "get_calls");
}
