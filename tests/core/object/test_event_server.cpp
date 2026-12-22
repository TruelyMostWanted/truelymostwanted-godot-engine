/**************************************************************************/
/*  test_event_server.cpp                                                 */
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

TEST_FORCE_LINK(test_event_server)

#include "core/object/callable_mp.h"
#include "core/object/event_server.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "tests/test_tools.h"

namespace TestEventServer {

static void _on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {}
static void _on_other_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {}

class Listener : public Object {
	GDSOFTCLASS(Listener, Object);

public:
	void on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {}
	void on_other(Object *p_sender, const StringName &p_event, const Variant &p_payload) {}
};

TEST_CASE("[EventServer] REQ-8: The same listener twice is an error and changes nothing") {
	EventServer *server = EventServer::get_singleton();
	REQUIRE(server);
	server->finish();
	Object *sender = memnew(Object);
	Object *other_sender = memnew(Object);
	const Callable listener = callable_mp_static(&_on_event);

	CHECK(server->add_listener("enemy/defeated", listener) == OK);
	CHECK(server->add_listener("enemy/defeated", listener, sender) == OK);
	CHECK(server->add_sender_listener(sender, listener) == OK);
	CHECK(server->get_stored_listener_count() == 3);

	ERR_PRINT_OFF;
	CHECK(server->add_listener("enemy/defeated", listener) == ERR_ALREADY_EXISTS);
	CHECK(server->add_listener("enemy/defeated", listener, sender) == ERR_ALREADY_EXISTS);
	CHECK(server->add_sender_listener(sender, listener) == ERR_ALREADY_EXISTS);
	ERR_PRINT_ON;
	CHECK(server->get_stored_listener_count() == 3);

	// Another event or another sender is not the same.
	CHECK(server->add_listener("wave/started", listener) == OK);
	CHECK(server->add_listener("enemy/defeated", listener, other_sender) == OK);
	CHECK(server->add_sender_listener(other_sender, listener) == OK);
	CHECK(server->get_stored_listener_count() == 6);

	server->finish();
	CHECK(server->get_stored_listener_count() == 0);
	memdelete(sender);
	memdelete(other_sender);
}

TEST_CASE("[EventServer] REQ-9: Ask for a listener and remove one") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	Listener *target = memnew(Listener);
	const Callable listener = callable_mp(target, &Listener::on_event);
	const Callable other = callable_mp(target, &Listener::on_other);

	CHECK_FALSE(server->has_listener("enemy/defeated", listener));
	server->add_listener("enemy/defeated", listener);
	CHECK(server->has_listener("enemy/defeated", listener));
	CHECK_FALSE(server->has_listener("enemy/defeated", listener, sender));
	CHECK_FALSE(server->has_listener("enemy/defeated", other));
	CHECK_FALSE(server->has_listener("wave/started", listener));
	CHECK_FALSE(server->has_sender_listener(sender, listener));

	server->add_listener("enemy/defeated", listener, sender);
	server->add_sender_listener(sender, listener);
	CHECK(server->has_listener("enemy/defeated", listener, sender));
	CHECK(server->has_sender_listener(sender, listener));
	CHECK_FALSE(server->has_sender_listener(target, listener));

	CHECK_FALSE(server->remove_listener("enemy/defeated", other));
	CHECK_FALSE(server->remove_listener("wave/started", listener));
	CHECK(server->remove_listener("enemy/defeated", listener, sender));
	CHECK_FALSE(server->remove_listener("enemy/defeated", listener, sender));
	CHECK(server->has_listener("enemy/defeated", listener));
	CHECK(server->remove_listener("enemy/defeated", listener));
	CHECK_FALSE(server->has_listener("enemy/defeated", listener));
	CHECK(server->remove_sender_listener(sender, listener));
	CHECK_FALSE(server->remove_sender_listener(sender, listener));
	CHECK(server->get_stored_listener_count() == 0);
	memdelete(sender);
	memdelete(target);
}

TEST_CASE("[EventServer] REQ-9: Remove every listener of one object") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Listener *enemy = memnew(Listener);
	Listener *other = memnew(Listener);
	server->add_listener("enemy/defeated", callable_mp(other, &Listener::on_event), enemy);
	server->add_listener("enemy/defeated", callable_mp(enemy, &Listener::on_event));
	server->add_listener("enemy/defeated", callable_mp(enemy, &Listener::on_other));
	server->add_listener("wave/started", callable_mp(enemy, &Listener::on_event), other);
	server->add_listener("wave/started", Callable(enemy, "get_class"));
	server->add_sender_listener(other, callable_mp(enemy, &Listener::on_event));
	server->add_sender_listener(enemy, callable_mp(other, &Listener::on_event));
	server->add_listener("wave/started", callable_mp_static(&_on_event));

	CHECK(server->remove_all_listeners(enemy) == 5);
	CHECK(server->remove_all_listeners(enemy) == 0);
	CHECK(server->get_stored_listener_count() == 3);
	// The listeners of others that wait for the object as a sender stay.
	CHECK(server->has_listener("enemy/defeated", callable_mp(other, &Listener::on_event), enemy));
	CHECK(server->has_sender_listener(enemy, callable_mp(other, &Listener::on_event)));
	CHECK(server->has_listener("wave/started", callable_mp_static(&_on_event)));

	server->finish();
	memdelete(enemy);
	memdelete(other);
}

TEST_CASE("[EventServer] REQ-11: A freed listener is not found and freed entries do not pile up") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	Listener *alive = memnew(Listener);
	const Callable alive_listener = callable_mp(alive, &Listener::on_event);

	Listener *freed = memnew(Listener);
	const Callable freed_listener = callable_mp(freed, &Listener::on_event);
	const Callable freed_method = Callable(freed, "get_class");
	server->add_listener("enemy/defeated", freed_listener);
	server->add_listener("enemy/defeated", freed_method);
	server->add_sender_listener(sender, freed_listener);
	memdelete(freed);
	CHECK_FALSE(server->has_listener("enemy/defeated", freed_listener));
	CHECK_FALSE(server->has_listener("enemy/defeated", freed_method));
	CHECK_FALSE(server->has_sender_listener(sender, freed_listener));
	CHECK_FALSE(server->remove_listener("enemy/defeated", freed_listener));
	CHECK_FALSE(server->remove_sender_listener(sender, freed_listener));

	// 50 listeners stay, 1,000 enemies come and go.
	for (int i = 0; i < 50; i++) {
		CHECK(server->add_listener(vformat("alive/%d", i), alive_listener) == OK);
	}
	CHECK(server->add_sender_listener(sender, alive_listener) == OK);
	int kind = 0;
	SUBCASE("Freed listeners of one event") {
		kind = 0;
	}
	SUBCASE("Freed listeners, one event each") {
		kind = 1;
	}
	SUBCASE("Freed senders of one event") {
		kind = 2;
	}
	SUBCASE("Freed senders, every event") {
		kind = 3;
	}
	for (int i = 0; i < 1000; i++) {
		Listener *enemy = memnew(Listener);
		const Callable listener = callable_mp(enemy, &Listener::on_event);
		Error err = FAILED;
		switch (kind) {
			case 0: {
				err = server->add_listener("enemy/defeated", listener);
			} break;
			case 1: {
				err = server->add_listener(vformat("enemy/%d", i), listener);
			} break;
			case 2: {
				err = server->add_listener("enemy/defeated", alive_listener, enemy);
			} break;
			case 3: {
				err = server->add_sender_listener(enemy, alive_listener);
			} break;
		}
		CHECK(err == OK);
		memdelete(enemy);
	}
	// At most twice the 51 that stay, plus the smallest size that is cleaned.
	CHECK(server->get_stored_listener_count() <= 51 * 2 + 32);
	for (int i = 0; i < 50; i++) {
		CHECK(server->has_listener(vformat("alive/%d", i), alive_listener));
	}
	CHECK(server->has_sender_listener(sender, alive_listener));

	server->finish();
	memdelete(sender);
	memdelete(alive);
}

TEST_CASE("[EventServer] REQ-15: Invalid input gives an error and changes nothing") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *object = memnew(Object);
	const Callable listener = callable_mp_static(&_on_event);
	const Callable missing(object, "missing_method");

	ERR_PRINT_OFF;
	CHECK(server->add_listener(StringName(), listener) == ERR_INVALID_PARAMETER);
	CHECK(server->add_listener("enemy/defeated", Callable()) == ERR_INVALID_PARAMETER);
	CHECK(server->add_listener("enemy/defeated", missing) == ERR_INVALID_PARAMETER);
	CHECK(server->add_sender_listener(nullptr, listener) == ERR_INVALID_PARAMETER);
	CHECK(server->add_sender_listener(object, Callable()) == ERR_INVALID_PARAMETER);
	CHECK(server->add_sender_listener(object, missing) == ERR_INVALID_PARAMETER);
	CHECK(server->remove_all_listeners(nullptr) == 0);
	ERR_PRINT_ON;
	CHECK(server->get_stored_listener_count() == 0);

	// Asking and removing: false, without an error.
	ErrorDetector detector;
	CHECK_FALSE(server->has_listener(StringName(), listener));
	CHECK_FALSE(server->has_listener("enemy/defeated", Callable()));
	CHECK_FALSE(server->has_listener("enemy/defeated", missing));
	CHECK_FALSE(server->has_sender_listener(nullptr, listener));
	CHECK_FALSE(server->has_sender_listener(object, Callable()));
	CHECK_FALSE(server->remove_listener(StringName(), listener));
	CHECK_FALSE(server->remove_listener("enemy/defeated", Callable()));
	CHECK_FALSE(server->remove_sender_listener(nullptr, listener));
	CHECK_FALSE(server->remove_sender_listener(object, Callable()));
	CHECK_FALSE(detector.has_error);
	memdelete(object);
}

TEST_CASE("[EventServer] REQ-15: A freed sender is invalid input, not every sender") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	// Its id is 0, like the id of a freed object. A freed one cannot be passed here: that reads freed memory.
	Object *detached = memnew(Object);
	detached->detach_from_objectdb();
	const Callable listener = callable_mp_static(&_on_event);
	const Callable other = callable_mp_static(&_on_other_event);
	REQUIRE(server->add_listener("enemy/defeated", listener) == OK);

	ERR_PRINT_OFF;
	CHECK(server->add_listener("enemy/defeated", other, detached) == ERR_INVALID_PARAMETER);
	CHECK(server->add_sender_listener(detached, other) == ERR_INVALID_PARAMETER);
	CHECK(server->remove_all_listeners(detached) == 0);
	ERR_PRINT_ON;
	CHECK(server->get_stored_listener_count() == 1);

	ErrorDetector detector;
	CHECK_FALSE(server->has_listener("enemy/defeated", listener, detached));
	CHECK_FALSE(server->has_sender_listener(detached, other));
	CHECK_FALSE(server->remove_listener("enemy/defeated", listener, detached));
	CHECK_FALSE(server->remove_sender_listener(detached, other));
	CHECK_FALSE(detector.has_error);
	CHECK(server->has_listener("enemy/defeated", listener));

	server->finish();
	memdelete(detached);
}

TEST_CASE("[EventServer] REQ-15: A freed sender that still holds its ID is invalid input") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	// GCC and Clang may drop the write of ID 0 in ~Object: destroy in place and put the old bytes back.
	alignas(Object) uint8_t memory[sizeof(Object)];
	uint8_t bytes[sizeof(Object)];
	Object *freed = memnew_placement(memory, Object);
	memcpy(bytes, memory, sizeof(Object));
	REQUIRE(predelete_handler(freed));
	freed->~Object();
	memcpy(memory, bytes, sizeof(Object));
	REQUIRE(freed->get_instance_id().is_valid());

	ERR_PRINT_OFF;
	CHECK(server->add_listener("enemy/defeated", callable_mp_static(&_on_event), freed) == ERR_INVALID_PARAMETER);
	CHECK(server->add_sender_listener(freed, callable_mp_static(&_on_event)) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(server->get_stored_listener_count() == 0);
	server->finish();
}

struct ThreadData {
	Listener *target = nullptr;
	Object *sender = nullptr;
	SafeNumeric<int> wrong;
};

static void _worker(void *p_data) {
	ThreadData *data = static_cast<ThreadData *>(p_data);
	EventServer *server = EventServer::get_singleton();
	const Callable listener = callable_mp(data->target, &Listener::on_event);
	const Callable other = callable_mp(data->target, &Listener::on_other);
	for (int i = 0; i < 1000; i++) {
		bool ok = server->add_listener("test/thread", listener) == OK;
		ok = server->add_sender_listener(data->sender, listener) == OK && ok;
		ok = server->has_listener("test/thread", listener) && ok;
		ok = server->remove_listener("test/thread", listener) && ok;
		ok = server->add_listener("test/thread", other) == OK && ok;
		ok = server->remove_all_listeners(data->target) == 2 && ok;
		if (!ok) {
			data->wrong.increment();
		}
	}
}

TEST_CASE("[EventServer] Several threads add and remove at the same time") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	constexpr int THREADS = 4;
	Object *sender = memnew(Object);
	ThreadData data[THREADS];
	Thread threads[THREADS];
	for (int i = 0; i < THREADS; i++) {
		data[i].target = memnew(Listener);
		data[i].sender = sender;
		threads[i].start(&_worker, &data[i]);
	}
	for (int i = 0; i < THREADS; i++) {
		threads[i].wait_to_finish();
		CHECK(data[i].wrong.get() == 0);
		memdelete(data[i].target);
	}
	CHECK(server->get_stored_listener_count() == 0);
	memdelete(sender);
}

struct ReleaseData {
	Thread thread;
	SafeFlag answered;
	int released = 0;
	int released_unlocked = 0;
};

static void _ask_server(void *p_data) {
	EventServer::get_singleton()->get_stored_listener_count();
	static_cast<ReleaseData *>(p_data)->answered.set();
}

// Its destructor stands for script code that runs when the last reference goes: another thread must get the lock.
class ReleaseCallable : public CallableCustom {
	ReleaseData *data = nullptr;
	ObjectID object_id;

	static bool _equal(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a == p_b; }
	static bool _less(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a < p_b; }

public:
	uint32_t hash() const override { return 0; }
	String get_as_text() const override { return "ReleaseCallable"; }
	CompareEqualFunc get_compare_equal_func() const override { return _equal; }
	CompareLessFunc get_compare_less_func() const override { return _less; }
	ObjectID get_object() const override { return object_id; }
	void call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const override {
		r_call_error.error = Callable::CallError::CALL_OK;
	}

	ReleaseCallable(ReleaseData *p_data, ObjectID p_object_id) :
			data(p_data), object_id(p_object_id) {}
	~ReleaseCallable() {
		if (data->thread.is_started()) {
			data->thread.wait_to_finish();
		}
		data->answered.clear();
		data->thread.start(&_ask_server, data);
		for (int i = 0; i < 2000 && !data->answered.is_set(); i++) {
			OS::get_singleton()->delay_usec(1000);
		}
		data->released++;
		data->released_unlocked += data->answered.is_set() ? 1 : 0;
	}
};

TEST_CASE("[EventServer] No callable is released while the lock is held") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	ReleaseData data;
	Object *object = memnew(Object);
	const ObjectID id = object->get_instance_id();

	server->add_listener("test/release", Callable(memnew(ReleaseCallable(&data, id))));
	server->remove_all_listeners(object);
	CHECK(data.released == 1);
	server->add_sender_listener(object, Callable(memnew(ReleaseCallable(&data, id))));
	server->finish();
	CHECK(data.released == 2);

	// The freed one goes when the list is cleaned.
	server->add_listener("test/release", Callable(memnew(ReleaseCallable(&data, id))));
	memdelete(object);
	for (int i = 0; i < 40; i++) {
		server->add_listener(vformat("test/%d", i), callable_mp_static(&_on_event));
	}
	CHECK(data.released == 3);
	CHECK(data.released_unlocked == 3);
	data.thread.wait_to_finish();
	server->finish();
}

} // namespace TestEventServer
