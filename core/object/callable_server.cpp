/**************************************************************************/
/*  callable_server.cpp                                                   */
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

#include "callable_server.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/variant/callable_bind.h"
#include "core/variant/variant_callable.h"

CallableServer *CallableServer::singleton = nullptr;

void CallableServer::register_settings() {
	// The list is only for the editor: suggestions in NamedCall and warnings in CallableButton. Calls work without it.
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, SETTING_NAMES), PackedStringArray());
}

PackedStringArray CallableServer::get_declared_names() {
	const ProjectSettings *project = ProjectSettings::get_singleton();
	if (!project) {
		return PackedStringArray();
	}
	return project->get_setting(SETTING_NAMES, PackedStringArray());
}

bool CallableServer::is_dead(const Callable &p_callable) {
	// First the ID: a callable of a GDExtension keeps it, and its is_valid() may read the freed object.
	const ObjectID id = p_callable.get_object_id();
	if (id.is_valid() && ObjectDB::get_instance(id) == nullptr) {
		return true;
	}
	// A custom callable of the engine reports no object once its object is freed, so only its own check can tell.
	return p_callable.is_custom() && !p_callable.is_valid();
}

bool CallableServer::is_same(const Callable &p_a, const Callable &p_b) {
	return p_a == p_b && p_a.get_object_id() == p_b.get_object_id();
}

int CallableServer::get_missing_argument_count(const Callable &p_callable, int p_count) {
	if (p_callable.is_custom()) {
		CallableCustom *custom = p_callable.get_custom();
		if (CallableCustomBind *bound = dynamic_cast<CallableCustomBind *>(custom)) {
			return get_missing_argument_count(bound->get_callable(), p_count + bound->get_binds().size());
		}
		if (CallableCustomUnbind *unbound = dynamic_cast<CallableCustomUnbind *>(custom)) {
			return get_missing_argument_count(unbound->get_callable(), MAX(0, p_count - unbound->get_unbinds()));
		}
		if (const VariantCallable *built_in = dynamic_cast<VariantCallable *>(custom)) {
			const Variant::Type type = built_in->get_type();
			const StringName method = built_in->get_method();
			if (!Variant::has_builtin_method(type, method) || Variant::is_builtin_method_vararg(type, method)) {
				return 0;
			}
			const int default_count = Variant::get_builtin_method_default_arguments(type, method).size();
			return MAX(0, Variant::get_builtin_method_argument_count(type, method) - default_count - p_count);
		}
		return dynamic_cast<CallableCustomMethodPointerBase *>(custom) ? MAX(0, p_callable.get_argument_count() - p_count) : 0;
	}
	const Object *object = p_callable.get_object();
	const StringName method = p_callable.get_method();
	if (object == nullptr || (object->get_script_instance() && object->get_script_instance()->has_method(method))) {
		return 0;
	}
	const MethodBind *bind = ClassDB::get_method(object->get_class_name(), method);
	if (bind == nullptr || bind->is_vararg()) {
		return 0;
	}
	return MAX(0, bind->get_argument_count() - bind->get_default_argument_count() - p_count);
}

bool CallableServer::_collect(const StringName &p_name, LocalVector<Callable> *r_callables, Callable *r_first, bool &r_warn) {
	r_warn = false;
	bool found = false;
	MutexLock lock(mutex);
	LocalVector<Entry> *list = entries.getptr(p_name);
	if (list) {
		for (uint32_t i = 0; i < list->size();) {
			if (is_dead((*list)[i].callable)) {
				list->remove_at(i);
				continue;
			}
			if (r_callables) {
				r_callables->push_back((*list)[i].callable);
			} else {
				// Only the first live entry is needed: no allocation, one callable copy.
				*r_first = (*list)[i].callable;
				found = true;
				break;
			}
			i++;
		}
		if (list->is_empty()) {
			entries.erase(p_name);
		}
	}
	if (r_callables) {
		found = !r_callables->is_empty();
	}
	if (!found && !warned.has(p_name)) {
		warned.insert(p_name);
		r_warn = true;
	}
	return found;
}

Error CallableServer::_call(const Callable &p_callable, const Array &p_arguments, Variant &r_result) {
	const int argc = p_arguments.size();
	const Variant **argptrs = argc > 0 ? (const Variant **)alloca(sizeof(Variant *) * argc) : nullptr;
	for (int i = 0; i < argc; i++) {
		argptrs[i] = &p_arguments[i];
	}
	Callable::CallError ce;
	const int missing_count = get_missing_argument_count(p_callable, argc);
	if (missing_count > 0) {
		ce.error = Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		ce.expected = argc + missing_count;
	} else {
		p_callable.callp(argptrs, argc, r_result, ce);
	}
	if (ce.error != Callable::CallError::CALL_OK) {
		ERR_PRINT(vformat("CallableServer: %s.", Variant::get_callable_error_text(p_callable, argptrs, argc, ce)));
		r_result = Variant();
		return ERR_INVALID_PARAMETER;
	}
	return OK;
}

int CallableServer::register_callable(const StringName &p_name, const Callable &p_callable, int p_priority) {
	ERR_FAIL_COND_V_MSG(p_name == StringName(), 0, "CallableServer: The name must not be empty.");
	ERR_FAIL_COND_V_MSG(p_callable.is_null(), 0, vformat("CallableServer: Cannot register a null callable under \"%s\".", p_name));
	MutexLock lock(mutex);
	if (const LocalVector<Entry> *existing_list = entries.getptr(p_name)) {
		for (const Entry &existing : *existing_list) {
			ERR_FAIL_COND_V_MSG(is_same(existing.callable, p_callable), 0, vformat("CallableServer: This callable is already registered under \"%s\".", p_name));
		}
	}
	LocalVector<Entry> &list = entries[p_name];
	Entry entry;
	entry.callable = p_callable;
	entry.priority = p_priority;
	entry.id = ++last_id;
	uint32_t index = list.size();
	while (index > 0 && entry < list[index - 1]) {
		index--;
	}
	list.insert(index, entry);
	warned.erase(p_name);
	return entry.id;
}

bool CallableServer::unregister_callable(const StringName &p_name, const Variant &p_id_or_callable) {
	const bool by_id = p_id_or_callable.get_type() == Variant::INT;
	ERR_FAIL_COND_V_MSG(!by_id && p_id_or_callable.get_type() != Variant::CALLABLE, false, "CallableServer: unregister_callable() takes the id returned by register_callable() or the callable.");
	const int id = by_id ? int(p_id_or_callable) : 0;
	const Callable callable = by_id ? Callable() : Callable(p_id_or_callable);
	MutexLock lock(mutex);
	LocalVector<Entry> *list = entries.getptr(p_name);
	if (!list) {
		return false;
	}
	bool removed = false;
	for (uint32_t i = 0; i < list->size(); i++) {
		if (by_id ? (*list)[i].id == id : is_same((*list)[i].callable, callable)) {
			list->remove_at(i);
			removed = true;
			break;
		}
	}
	if (list->is_empty()) {
		entries.erase(p_name);
	}
	return removed;
}

int CallableServer::unregister_all(Object *p_object) {
	ERR_FAIL_NULL_V(p_object, 0);
	const ObjectID object_id = p_object->get_instance_id();
	int removed = 0;
	LocalVector<StringName> emptied;
	MutexLock lock(mutex);
	for (KeyValue<StringName, LocalVector<Entry>> &kv : entries) {
		for (uint32_t i = 0; i < kv.value.size();) {
			if (kv.value[i].callable.get_object_id() == object_id) {
				kv.value.remove_at(i);
				removed++;
				continue;
			}
			i++;
		}
		if (kv.value.is_empty()) {
			emptied.push_back(kv.key);
		}
	}
	for (const StringName &name : emptied) {
		entries.erase(name);
	}
	return removed;
}

bool CallableServer::has(const StringName &p_name) const {
	MutexLock lock(mutex);
	const LocalVector<Entry> *list = entries.getptr(p_name);
	if (!list) {
		return false;
	}
	for (const Entry &entry : *list) {
		if (!is_dead(entry.callable)) {
			return true;
		}
	}
	return false;
}

TypedArray<Callable> CallableServer::get_callables(const StringName &p_name) const {
	TypedArray<Callable> result;
	MutexLock lock(mutex);
	const LocalVector<Entry> *list = entries.getptr(p_name);
	if (list) {
		for (const Entry &entry : *list) {
			if (!is_dead(entry.callable)) {
				result.push_back(entry.callable);
			}
		}
	}
	return result;
}

PackedStringArray CallableServer::get_names() const {
	PackedStringArray result;
	{
		MutexLock lock(mutex);
		for (const KeyValue<StringName, LocalVector<Entry>> &kv : entries) {
			for (const Entry &entry : kv.value) {
				if (!is_dead(entry.callable)) {
					result.push_back(kv.key);
					break;
				}
			}
		}
	}
	result.sort();
	return result;
}

Error CallableServer::call_checked(const StringName &p_name, const Array &p_arguments, bool p_all, Array &r_results) {
	LocalVector<Callable> callables;
	bool warn = false;
	if (!_collect(p_name, &callables, nullptr, warn)) {
		if (warn) {
			WARN_PRINT(vformat("CallableServer: No callable is registered under \"%s\".", p_name));
		}
		return ERR_UNAVAILABLE;
	}
	Error err = OK;
	for (const Callable &callable : callables) {
		Variant result;
		const Error call_err = _call(callable, p_arguments, result);
		if (err == OK) {
			err = call_err;
		}
		r_results.push_back(result);
		if (!p_all) {
			break;
		}
	}
	return err;
}

Variant CallableServer::call_named(const StringName &p_name, const Array &p_arguments) {
	Callable callable;
	bool warn = false;
	if (!_collect(p_name, nullptr, &callable, warn)) {
		if (warn) {
			WARN_PRINT(vformat("CallableServer: No callable is registered under \"%s\".", p_name));
		}
		return Variant();
	}
	Variant result;
	_call(callable, p_arguments, result);
	return result;
}

Array CallableServer::call_all_named(const StringName &p_name, const Array &p_arguments) {
	Array results;
	call_checked(p_name, p_arguments, true, results);
	return results;
}

void CallableServer::finish() {
	MutexLock lock(mutex);
	entries.clear();
	warned.clear();
}

void CallableServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_callable", "name", "callable", "priority"), &CallableServer::register_callable, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("unregister_callable", "name", "id_or_callable"), &CallableServer::unregister_callable);
	ClassDB::bind_method(D_METHOD("unregister_all", "object"), &CallableServer::unregister_all);
	ClassDB::bind_method(D_METHOD("has", "name"), &CallableServer::has);
	ClassDB::bind_method(D_METHOD("get_callables", "name"), &CallableServer::get_callables);
	ClassDB::bind_method(D_METHOD("get_names"), &CallableServer::get_names);
	ClassDB::bind_method(D_METHOD("call_named", "name", "arguments"), &CallableServer::call_named, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("call_all_named", "name", "arguments"), &CallableServer::call_all_named, DEFVAL(Array()));
}

CallableServer::CallableServer() {
	singleton = this;
}

CallableServer::~CallableServer() {
	finish();
	singleton = nullptr;
}
