/**************************************************************************/
/*  test_callable_server.cpp                                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_callable_server)

#include "core/config/project_settings.h"
#include "core/config/project_settings_migration.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/named_call.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"

namespace TestCallableServer {

static Array calls_log;

static int _first(int p_value) {
	calls_log.push_back("first");
	return p_value + 1;
}

static int _second(int p_value) {
	calls_log.push_back("second");
	return p_value + 2;
}

static int _third(int p_value) {
	calls_log.push_back("third");
	return p_value + 3;
}

static int _fourth(int p_value) {
	calls_log.push_back("fourth");
	return p_value + 4;
}

static int _plain(int p_value) {
	return p_value + 1;
}

static int _sum(int p_a, int p_b) {
	return p_a + p_b;
}

static int _echo_source(int p_value, Object *p_source) {
	calls_log.push_back(p_source);
	return p_value;
}

static void _register_inside() {
	CallableServer::get_singleton()->register_callable("test/inner", callable_mp_static(&_first));
}

class CallTarget : public Object {
	GDSOFTCLASS(CallTarget, Object);

public:
	int value = 0;
	int add(int p_value) {
		value += p_value;
		return value;
	}
};

static Array _strings(const char *p_a, const char *p_b = nullptr, const char *p_c = nullptr, const char *p_d = nullptr) {
	Array result;
	for (const char *item : { p_a, p_b, p_c, p_d }) {
		if (item) {
			result.push_back(String(item));
		}
	}
	return result;
}

TEST_CASE("[CallableServer] Priority order, first result and all results") {
	CallableServer *server = CallableServer::get_singleton();
	REQUIRE(server);
	calls_log.clear();

	const int id_third = server->register_callable("test/order", callable_mp_static(&_third), 5);
	const int id_second = server->register_callable("test/order", callable_mp_static(&_second), 0);
	const int id_first = server->register_callable("test/order", callable_mp_static(&_first), -10);
	CHECK(id_first > id_second);
	CHECK(id_second > id_third);

	Array args;
	args.push_back(10);
	const Array all = server->call_all_named("test/order", args);
	REQUIRE(all.size() == 3);
	CHECK(int(all[0]) == 11);
	CHECK(int(all[1]) == 12);
	CHECK(int(all[2]) == 13);
	CHECK(calls_log == _strings("first", "second", "third"));

	calls_log.clear();
	CHECK(int(server->call_named("test/order", args)) == 11);
	CHECK(calls_log.size() == 1);

	// The same priority keeps the registration order.
	const int id_tie = server->register_callable("test/order", callable_mp_static(&_fourth), -10);
	calls_log.clear();
	server->call_all_named("test/order", args);
	CHECK(calls_log == _strings("first", "fourth", "second", "third"));

	// The same callable twice under one name is rejected, like Object.connect.
	ERR_PRINT_OFF;
	CHECK(server->register_callable("test/order", callable_mp_static(&_third), 0) == 0);
	ERR_PRINT_ON;
	CHECK(server->get_callables("test/order").size() == 4);

	CHECK(server->has("test/order"));
	CHECK(server->get_callables("test/order").size() == 4);
	CHECK(server->get_names().has("test/order"));

	CHECK(server->unregister_callable("test/order", id_tie));
	CHECK(server->unregister_callable("test/order", callable_mp_static(&_second)));
	CHECK_FALSE(server->unregister_callable("test/order", id_second));
	CHECK(server->unregister_callable("test/order", id_first));
	CHECK(server->unregister_callable("test/order", id_third));
	CHECK_FALSE(server->has("test/order"));
	CHECK_FALSE(server->get_names().has("test/order"));
}

TEST_CASE("[CallableServer] Freed objects drop and unregister_all clears one object") {
	CallableServer *server = CallableServer::get_singleton();
	CallTarget *target = memnew(CallTarget);
	CallTarget *other = memnew(CallTarget);
	server->register_callable("test/target", callable_mp(target, &CallTarget::add));
	server->register_callable("test/target", callable_mp(other, &CallTarget::add));
	server->register_callable("test/target_b", callable_mp(target, &CallTarget::add));

	Array args;
	args.push_back(3);
	CHECK(server->call_all_named("test/target", args).size() == 2);
	CHECK(target->value == 3);
	CHECK(other->value == 3);

	CHECK(server->unregister_all(target) == 2);
	CHECK_FALSE(server->has("test/target_b"));
	CHECK(server->get_callables("test/target").size() == 1);

	memdelete(other);
	CHECK_FALSE(server->has("test/target"));
	CHECK(server->get_callables("test/target").is_empty());
	ERR_PRINT_OFF;
	CHECK(server->call_all_named("test/target", args).is_empty());
	ERR_PRINT_ON;
	memdelete(target);
}

// Like callable_mp() of a GDExtension: it keeps the ID of its object, and is_valid() reads the object.
class ExtensionCallable : public CallableCustom {
	ObjectID object_id;
	int *calls = nullptr;
	int *asked_after_free = nullptr;

	static bool _equal(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a == p_b; }
	static bool _less(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a < p_b; }

public:
	uint32_t hash() const override { return 0; }
	String get_as_text() const override { return "ExtensionCallable"; }
	CompareEqualFunc get_compare_equal_func() const override { return _equal; }
	CompareLessFunc get_compare_less_func() const override { return _less; }
	ObjectID get_object() const override { return object_id; }
	bool is_valid() const override {
		// A real one crashes here when its object is freed.
		*asked_after_free += ObjectDB::get_instance(object_id) ? 0 : 1;
		return true;
	}
	void call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const override {
		(*calls)++;
		r_call_error.error = Callable::CallError::CALL_OK;
	}

	ExtensionCallable(const Object *p_object, int *r_calls, int *r_asked_after_free) :
			object_id(p_object->get_instance_id()), calls(r_calls), asked_after_free(r_asked_after_free) {}
};

TEST_CASE("[CallableServer] A callable of a GDExtension is not asked after its object is freed") {
	CallableServer *server = CallableServer::get_singleton();
	Object *target = memnew(Object);
	int calls = 0;
	int asked_after_free = 0;
	const Callable callable = Callable(memnew(ExtensionCallable(target, &calls, &asked_after_free)));
	server->register_callable("test/extension", callable);
	CHECK_FALSE(CallableServer::is_dead(callable));
	CHECK(server->has("test/extension"));
	CHECK(server->call_all_named("test/extension").size() == 1);
	CHECK(calls == 1);

	memdelete(target);
	CHECK(CallableServer::is_dead(callable));
	CHECK_FALSE(server->has("test/extension"));
	CHECK(server->get_callables("test/extension").is_empty());
	CHECK_FALSE(server->get_names().has("test/extension"));
	ERR_PRINT_OFF;
	CHECK(server->call_all_named("test/extension").is_empty());
	ERR_PRINT_ON;
	CHECK(calls == 1);
	CHECK(asked_after_free == 0);

	// Without an object only is_valid() can tell.
	CHECK_FALSE(CallableServer::is_dead(callable_mp_static(&_first)));
}

// Two callable_mp() of a GDExtension are equal if the new object got the address of the freed one: they do not compare the ID.
class SameAddressCallable : public ExtensionCallable {
	static bool _same_address(const CallableCustom *p_a, const CallableCustom *p_b) { return true; }

public:
	CompareEqualFunc get_compare_equal_func() const override { return _same_address; }

	using ExtensionCallable::ExtensionCallable;
};

TEST_CASE("[CallableServer] A new callable at the address of a freed one is another callable") {
	CallableServer *server = CallableServer::get_singleton();
	Object *freed = memnew(Object);
	Object *target = memnew(Object);
	int freed_calls = 0;
	int calls = 0;
	int asked_after_free = 0;
	const Callable freed_callable = Callable(memnew(SameAddressCallable(freed, &freed_calls, &asked_after_free)));
	const Callable callable = Callable(memnew(SameAddressCallable(target, &calls, &asked_after_free)));
	const Callable same_callable = Callable(memnew(SameAddressCallable(target, &calls, &asked_after_free)));
	REQUIRE(freed_callable == callable);
	REQUIRE(freed_callable.get_object_id() != callable.get_object_id());
	const int freed_id = server->register_callable("test/address", freed_callable);
	memdelete(freed);

	// No call before the end: it would drop the entry of the freed one.
	CHECK_FALSE(server->unregister_callable("test/address", callable));
	CHECK(server->register_callable("test/address", callable) != 0);
	ERR_PRINT_OFF;
	CHECK(server->register_callable("test/address", same_callable) == 0);
	ERR_PRINT_ON;
	CHECK(server->get_callables("test/address").size() == 1);

	// Removes the new one, not the entry of the freed one before it.
	CHECK(server->unregister_callable("test/address", same_callable));
	CHECK_FALSE(server->has("test/address"));
	CHECK(server->unregister_callable("test/address", freed_id));

	CHECK(server->register_callable("test/address", callable) != 0);
	CHECK(server->call_all_named("test/address").size() == 1);
	CHECK(calls == 1);
	CHECK(freed_calls == 0);
	CHECK(asked_after_free == 0);
	CHECK(server->unregister_all(target) == 1);
	memdelete(target);
}

TEST_CASE("[CallableServer] Errors: unknown name, wrong argument count, invalid input") {
	CallableServer *server = CallableServer::get_singleton();
	Array results;
	ERR_PRINT_OFF;
	CHECK(server->call_checked("test/unknown", Array(), true, results) == ERR_UNAVAILABLE);
	CHECK(server->call_named("test/unknown") == Variant());

	server->register_callable("test/sum", callable_mp_static(&_sum));
	CHECK(server->call_checked("test/sum", Array(), false, results) == ERR_INVALID_PARAMETER);
	CHECK(server->register_callable(StringName(), callable_mp_static(&_sum)) == 0);
	CHECK(server->register_callable("test/null", Callable()) == 0);
	CHECK_FALSE(server->unregister_callable("test/sum", "text"));
	ERR_PRINT_ON;

	Array args;
	args.push_back(2);
	args.push_back(5);
	CHECK(int(server->call_named("test/sum", args)) == 7);
	CHECK(server->unregister_callable("test/sum", callable_mp_static(&_sum)));
}

TEST_CASE("[CallableServer] Missing values of engine methods are counted before the call") {
	// The engine counts them itself only in debug builds, so I ask for the number too.
	CallTarget *target = memnew(CallTarget);
	const Callable has_method = Callable(target, "has_method");
	CHECK(CallableServer::get_missing_argument_count(has_method, 0) == 1);
	CHECK(CallableServer::get_missing_argument_count(has_method, 1) == 0);
	CHECK(CallableServer::get_missing_argument_count(has_method.bind("tr"), 0) == 0);
	CHECK(CallableServer::get_missing_argument_count(has_method.unbind(1), 1) == 1);
	CHECK_MESSAGE(CallableServer::get_missing_argument_count(Callable(target, "tr"), 1) == 0, "The second one has a default.");
	CHECK(CallableServer::get_missing_argument_count(callable_mp_static(&_sum), 1) == 1);
	CHECK_MESSAGE(CallableServer::get_missing_argument_count(Callable(target, "call"), 0) == 0, "It takes any number and checks it itself.");

	const Callable slice = Callable::create(Array({ 1, 2, 3 }), "slice"); // A method of a built-in value.
	CHECK(CallableServer::get_missing_argument_count(slice, 0) == 1);
	CHECK(CallableServer::get_missing_argument_count(slice, 1) == 0);

	CallableServer *server = CallableServer::get_singleton();
	server->register_callable("test/missing_value", has_method);
	server->register_callable("test/missing_value", slice);
	Array results;
	ERR_PRINT_OFF;
	CHECK(server->call_checked("test/missing_value", Array(), true, results) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(results == Array({ Variant(), Variant() }));
	CHECK(server->unregister_callable("test/missing_value", has_method));
	CHECK(server->unregister_callable("test/missing_value", slice));
	memdelete(target);
}

TEST_CASE("[CallableServer] A callable may register while it runs") {
	CallableServer *server = CallableServer::get_singleton();
	server->register_callable("test/outer", callable_mp_static(&_register_inside));
	server->call_named("test/outer");
	CHECK(server->has("test/inner"));
	CHECK(server->unregister_callable("test/inner", callable_mp_static(&_first)));
	CHECK(server->unregister_callable("test/outer", callable_mp_static(&_register_inside)));
}

static int snap_id_b = 0;

static void _snap_a() {
	calls_log.push_back("a");
	CallableServer *server = CallableServer::get_singleton();
	server->unregister_callable("test/snap", callable_mp_static(&_snap_a));
	server->unregister_callable("test/snap", snap_id_b);
}

static void _snap_b() {
	calls_log.push_back("b");
}

TEST_CASE("[CallableServer] call_all_named runs on a snapshot while callables unregister") {
	CallableServer *server = CallableServer::get_singleton();
	calls_log.clear();
	server->register_callable("test/snap", callable_mp_static(&_snap_a), 0);
	snap_id_b = server->register_callable("test/snap", callable_mp_static(&_snap_b), 1);

	CHECK(server->call_all_named("test/snap").size() == 2);
	CHECK(calls_log == _strings("a", "b"));
	// Both are gone now: no deadlock, and the name is unknown.
	CHECK_FALSE(server->has("test/snap"));
}

struct ThreadData {
	SafeNumeric<int> done;
	SafeNumeric<int> wrong;
};

static void _worker(void *p_data) {
	ThreadData *data = static_cast<ThreadData *>(p_data);
	CallableServer *server = CallableServer::get_singleton();
	Array args;
	args.push_back(1);
	for (int i = 0; i < 2000; i++) {
		if (int(server->call_named("test/thread", args)) != 2) {
			data->wrong.increment();
		}
		data->done.increment();
	}
}

TEST_CASE("[CallableServer] A worker thread calls while the main thread registers and unregisters") {
	CallableServer *server = CallableServer::get_singleton();
	server->register_callable("test/thread", callable_mp_static(&_plain));
	ThreadData data;
	Thread thread;
	thread.start(&_worker, &data);
	for (int i = 0; i < 2000; i++) {
		const int id = server->register_callable("test/thread_other", callable_mp_static(&_plain));
		server->unregister_callable("test/thread_other", id);
	}
	thread.wait_to_finish();
	CHECK(data.done.get() == 2000);
	CHECK(data.wrong.get() == 0);
	CHECK(server->unregister_callable("test/thread", callable_mp_static(&_plain)));
	CHECK_FALSE(server->has("test/thread_other"));
}

TEST_CASE("[NamedCall] Runs with stored arguments, mode and source") {
	CallableServer *server = CallableServer::get_singleton();
	calls_log.clear();
	server->register_callable("test/named", callable_mp_static(&_first));
	server->register_callable("test/named", callable_mp_static(&_second));

	Ref<NamedCall> call;
	call.instantiate();
	CHECK(call->get_mode() == NamedCall::CALL_ALL);
	CHECK_FALSE(call->is_appending_source());
	call->set_call_name("test/named");
	Array args;
	args.push_back(1);
	call->set_arguments(args);
	CHECK(call->run() == OK);
	CHECK(calls_log == _strings("first", "second"));

	calls_log.clear();
	call->set_mode(NamedCall::CALL_FIRST);
	CHECK(call->run() == OK);
	CHECK(calls_log == _strings("first"));

	Ref<NamedCall> with_source;
	with_source.instantiate();
	with_source->set_call_name("test/source");
	with_source->set_arguments(args);
	with_source->set_append_source(true);
	server->register_callable("test/source", callable_mp_static(&_echo_source));

	Ref<NamedCalls> calls;
	calls.instantiate();
	TypedArray<NamedCall> list;
	list.push_back(call);
	list.push_back(with_source);
	calls->set_calls(list);
	calls_log.clear();
	Object *source = memnew(Object);
	CHECK(calls->run(source) == OK);
	REQUIRE(calls_log.size() == 2);
	const Object *logged = calls_log[1];
	CHECK(logged == source);
	CHECK(with_source->get_arguments().size() == 1); // The source is not stored.
	memdelete(source);
	calls_log.clear();

	Ref<NamedCall> missing;
	missing.instantiate();
	missing->set_call_name("test/missing");
	ERR_PRINT_OFF;
	CHECK(missing->run() == ERR_UNAVAILABLE);
	ERR_PRINT_ON;

	CHECK(server->unregister_callable("test/named", callable_mp_static(&_first)));
	CHECK(server->unregister_callable("test/named", callable_mp_static(&_second)));
	CHECK(server->unregister_callable("test/source", callable_mp_static(&_echo_source)));
}

// The key of earlier builds; ProjectSettingsMigration moves it to CallableServer::SETTING_NAMES.
static constexpr const char *LEGACY_NAMES = "application/callable_server/names";

TEST_CASE("[CallableServer] A project of an earlier build keeps its declared names") {
	ProjectSettings *project = ProjectSettings::get_singleton();
	const Variant old_new = project->get_setting(CallableServer::SETTING_NAMES);
	const bool had_legacy = project->has_setting(LEGACY_NAMES);
	const Variant old_legacy = had_legacy ? project->get_setting(LEGACY_NAMES) : Variant();

	// Like a loaded project.godot: the new key has its registered default, the old key holds the names.
	project->set_setting(CallableServer::SETTING_NAMES, PackedStringArray());
	project->set_setting(LEGACY_NAMES, PackedStringArray({ "old/name" }));
	ProjectSettingsMigration::migrate(project);
	CHECK(CallableServer::get_declared_names() == PackedStringArray({ "old/name" }));
	CHECK_FALSE(project->has_setting(LEGACY_NAMES));

	// A project with both keys keeps the new one; the old key is removed.
	project->set_setting(CallableServer::SETTING_NAMES, PackedStringArray({ "new/name" }));
	project->set_setting(LEGACY_NAMES, PackedStringArray({ "old/name" }));
	ProjectSettingsMigration::migrate(project);
	CHECK(CallableServer::get_declared_names() == PackedStringArray({ "new/name" }));
	CHECK_FALSE(project->has_setting(LEGACY_NAMES));

	project->set_setting(CallableServer::SETTING_NAMES, old_new);
	if (had_legacy) {
		project->set_setting(LEGACY_NAMES, old_legacy);
	}
}

} // namespace TestCallableServer
