/**************************************************************************/
/*  callable_server.h                                                     */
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

#pragma once

#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// Calls functions by name: code registers callables under a name, other code calls the name without knowing them.
class CallableServer : public Object {
	GDCLASS(CallableServer, Object);

	static CallableServer *singleton;

	struct Entry {
		Callable callable;
		int priority = 0;
		int id = 0;

		// Lower priority first; on equal priority the earlier registration first.
		bool operator<(const Entry &p_other) const {
			return priority != p_other.priority ? priority < p_other.priority : id < p_other.id;
		}
	};

	mutable Mutex mutex;
	HashMap<StringName, LocalVector<Entry>> entries;
	HashSet<StringName> warned;
	int last_id = 0;

	// Drops the dead callables of a name, then copies all live ones in call order into r_callables,
	// or (r_callables null) only the first into r_first; false for an unknown name.
	bool _collect(const StringName &p_name, LocalVector<Callable> *r_callables, Callable *r_first, bool &r_warn);
	static Error _call(const Callable &p_callable, const Array &p_arguments, Variant &r_result);

protected:
	static void _bind_methods();

public:
	static constexpr const char *SETTING_NAMES = "application/callable_server/declared_call_names";
	// The key of earlier builds: its value moves to SETTING_NAMES when the settings are registered.
	static constexpr const char *SETTING_NAMES_LEGACY = "application/callable_server/names";

	static CallableServer *get_singleton() { return singleton; }
	// True when the object of the callable was freed; such entries are dropped on the next lookup.
	static bool is_dead(const Callable &p_callable);
	static void register_settings();
	// Moves the value of SETTING_NAMES_LEGACY into SETTING_NAMES (when that is empty) and removes the old key.
	static void migrate_legacy_setting();
	// The names declared in the project setting, for Inspector suggestions and warnings.
	static PackedStringArray get_declared_names();
	// Releases every callable before the script languages finish: script callables must not outlive them.
	void finish();

	int register_callable(const StringName &p_name, const Callable &p_callable, int p_priority = 0);
	bool unregister_callable(const StringName &p_name, const Variant &p_id_or_callable);
	int unregister_all(Object *p_object);

	bool has(const StringName &p_name) const;
	TypedArray<Callable> get_callables(const StringName &p_name) const;
	PackedStringArray get_names() const;

	Variant call_named(const StringName &p_name, const Array &p_arguments = Array());
	Array call_all_named(const StringName &p_name, const Array &p_arguments = Array());
	// C++ and NamedCall: calls the first or every callable and reports the first error.
	Error call_checked(const StringName &p_name, const Array &p_arguments, bool p_all, Array &r_results);

	CallableServer();
	~CallableServer();
};
