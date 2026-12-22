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
#include "core/object/message_queue.h"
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

	static void ask_server(void *p_data) {
		EventServer::get_singleton()->get_stored_listener_count();
		static_cast<ReleaseData *>(p_data)->answered.set();
	}

	// False if this thread holds the lock of the server.
	bool can_other_thread_ask() {
		if (thread.is_started()) {
			thread.wait_to_finish();
		}
		answered.clear();
		thread.start(&ReleaseData::ask_server, this);
		for (int i = 0; i < 2000 && !answered.is_set(); i++) {
			OS::get_singleton()->delay_usec(1000);
		}
		return answered.is_set();
	}
};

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
		data->released++;
		data->released_unlocked += data->can_other_thread_ask() ? 1 : 0;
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

// Writes its label into a log shared by several listeners, then does what the test asks for.
class Recorder : public Object {
	GDSOFTCLASS(Recorder, Object);

	String *log = nullptr;
	String label;

public:
	int calls = 0;
	int calls_on_main_thread = 0;
	Object *last_sender = nullptr;
	StringName last_event;
	Variant last_payload;

	Object *to_free = nullptr;
	Variant *to_change = nullptr;
	Callable to_add;
	Callable to_remove;
	StringName to_send;
	ReleaseData *to_ask = nullptr;
	bool answered = false;

	void on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
		EventServer *server = EventServer::get_singleton();
		*log += label;
		calls++;
		calls_on_main_thread += Thread::is_main_thread() ? 1 : 0;
		last_sender = p_sender;
		last_event = p_event;
		last_payload = p_payload;
		if (to_free) {
			memdelete(to_free);
			to_free = nullptr;
		}
		if (to_change) {
			*to_change = "changed";
		}
		if (to_add.is_valid()) {
			server->add_listener(p_event, to_add);
			to_add = Callable();
		}
		if (to_remove.is_valid()) {
			server->remove_listener(p_event, to_remove);
			to_remove = Callable();
		}
		if (to_ask) {
			answered = to_ask->can_other_thread_ask();
		}
		if (!to_send.is_empty()) {
			server->emit(this, to_send);
		}
	}

	Callable get_listener() { return callable_mp(this, &Recorder::on_event); }

	Recorder(String *r_log, const String &p_label) :
			log(r_log), label(p_label) {}
};

// Keeps the texts of all errors and warnings.
struct ErrorTexts {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _collect(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorTexts *>(p_self)->texts.push_back(p_errorexp && *p_errorexp ? p_errorexp : p_error);
	}

	ErrorTexts() {
		handler.errfunc = _collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorTexts() { remove_error_handler(&handler); }
};

static const char *TOO_DEEP = "The event \"test/loop\" was not sent: 64 events are already running inside each other. Do two listeners send each other's event?";

TEST_CASE("[EventServer] REQ-1: A listener gets the sender, the event and the payload") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *sender = memnew(Object);
	Recorder *first = memnew(Recorder(&log, "1"));
	Recorder *second = memnew(Recorder(&log, "2"));
	server->add_listener("enemy/defeated", first->get_listener());
	server->add_listener("enemy/defeated", second->get_listener());

	ErrorDetector detector;
	server->emit(sender, "enemy/defeated", 10);
	for (const Recorder *recorder : { first, second }) {
		CHECK(recorder->calls == 1);
		CHECK(recorder->last_sender == sender);
		CHECK(recorder->last_event == StringName("enemy/defeated"));
		CHECK(recorder->last_payload == Variant(10));
	}

	// Without a sender and without a payload.
	server->emit(nullptr, "enemy/defeated");
	CHECK(first->calls == 2);
	CHECK(first->last_sender == nullptr);
	CHECK(first->last_payload.get_type() == Variant::NIL);

	// An array is not copied.
	Array gold;
	server->emit(sender, "enemy/defeated", gold);
	Array(first->last_payload).push_back(30);
	CHECK(gold.size() == 1);

	// Every listener gets what was sent, even if one changes the variable of the sender.
	Variant points = 10;
	first->to_change = &points;
	server->emit(sender, "enemy/defeated", points);
	CHECK(points == Variant("changed"));
	CHECK(second->last_payload == Variant(10));
	CHECK_FALSE(detector.has_error);

	server->finish();
	memdelete(first);
	memdelete(second);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-2: Nobody listens: nothing happens") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	ErrorDetector detector;
	server->emit(sender, "enemy/defeated", 10);
	server->emit(nullptr, "enemy/defeated");
	CHECK_FALSE(detector.has_error);
	CHECK(server->get_stored_listener_count() == 0);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-3, REQ-4, REQ-5: Listen by name, by sender, or by both") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *boss = memnew(Object);
	Object *troll = memnew(Object);
	Recorder *by_name = memnew(Recorder(&log, "N"));
	Recorder *by_sender = memnew(Recorder(&log, "S"));
	Recorder *by_both = memnew(Recorder(&log, "B"));
	server->add_listener("health/changed", by_name->get_listener());
	server->add_sender_listener(boss, by_sender->get_listener());
	server->add_listener("health/changed", by_both->get_listener(), boss);

	server->emit(boss, "health/changed");
	CHECK(log == "NSB");
	log = "";
	server->emit(troll, "health/changed");
	CHECK(log == "N");
	log = "";
	server->emit(nullptr, "health/changed");
	CHECK(log == "N");
	log = "";
	server->emit(boss, "boss/angry");
	CHECK(log == "S");
	log = "";
	server->emit(troll, "boss/angry");
	CHECK(log == "");

	// The same function by name and by sender is called twice.
	server->add_sender_listener(boss, by_name->get_listener());
	server->emit(boss, "health/changed");
	CHECK(log == "NSBN");

	server->finish();
	memdelete(by_name);
	memdelete(by_sender);
	memdelete(by_both);
	memdelete(boss);
	memdelete(troll);
}

TEST_CASE("[EventServer] REQ-6, REQ-7: Listeners are called in the order they were added, the signal comes last") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *sender = memnew(Object);
	Recorder *recorders[5];
	for (int i = 0; i < 5; i++) {
		recorders[i] = memnew(Recorder(&log, itos(i)));
	}
	Recorder *all = memnew(Recorder(&log, "*"));
	server->connect("event_emitted", all->get_listener());
	server->add_sender_listener(sender, recorders[0]->get_listener());
	server->add_listener("wave/started", recorders[1]->get_listener());
	server->add_listener("wave/started", recorders[2]->get_listener(), sender);
	server->add_sender_listener(sender, recorders[3]->get_listener());
	server->add_listener("wave/started", recorders[4]->get_listener());

	server->emit(sender, "wave/started", 3);
	CHECK(log == "01234*");
	CHECK(all->last_sender == sender);
	CHECK(all->last_event == StringName("wave/started"));
	CHECK(all->last_payload == Variant(3));

	// Added again: now the last one.
	server->remove_listener("wave/started", recorders[1]->get_listener());
	server->add_listener("wave/started", recorders[1]->get_listener());
	log = "";
	server->emit(sender, "wave/started");
	CHECK(log == "02341*");

	// The signal also reports what nobody listens to.
	log = "";
	server->emit(nullptr, "test/unheard");
	CHECK(log == "*");
	CHECK(all->last_event == StringName("test/unheard"));

	server->disconnect("event_emitted", all->get_listener());
	server->finish();
	for (Recorder *recorder : recorders) {
		memdelete(recorder);
	}
	memdelete(all);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-10: Freed listeners and freed senders do no harm") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *sender = memnew(Object);
	Recorder *first = memnew(Recorder(&log, "1"));
	Recorder *second = memnew(Recorder(&log, "2"));
	Recorder *third = memnew(Recorder(&log, "3"));
	Recorder *all = memnew(Recorder(&log, "*"));
	server->connect("event_emitted", all->get_listener());
	server->add_listener("test/freed", first->get_listener());
	server->add_listener("test/freed", second->get_listener());
	server->add_listener("test/freed", third->get_listener());
	server->add_sender_listener(sender, third->get_listener());
	ErrorDetector detector;

	// The first one frees the second one before its turn.
	first->to_free = second;
	server->emit(sender, "test/freed");
	CHECK(log == "133*");
	log = "";
	server->emit(sender, "test/freed");
	CHECK(log == "133*");

	// The first one frees the sender: the next ones get null.
	log = "";
	first->to_free = sender;
	server->emit(sender, "test/freed");
	CHECK(log == "133*");
	CHECK(third->last_sender == nullptr);
	CHECK(all->last_sender == nullptr);

	// A sender that was freed before counts as null, not as the one somebody waits for.
	Object *detached = memnew(Object);
	server->add_sender_listener(detached, first->get_listener());
	detached->detach_from_objectdb();
	log = "";
	server->emit(detached, "test/freed");
	CHECK(log == "13*");
	CHECK(third->last_sender == nullptr);
	CHECK_FALSE(detector.has_error);

	server->disconnect("event_emitted", all->get_listener());
	server->finish();
	memdelete(detached);
	memdelete(first);
	memdelete(third);
	memdelete(all);
}

TEST_CASE("[EventServer] REQ-12: A listener sends, adds and removes during an event") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *first = memnew(Recorder(&log, "1"));
	Recorder *second = memnew(Recorder(&log, "2"));
	Recorder *added = memnew(Recorder(&log, "A"));
	Recorder *inner = memnew(Recorder(&log, "I"));
	server->add_listener("test/outer", first->get_listener());
	server->add_listener("test/outer", second->get_listener());
	server->add_listener("test/inner", inner->get_listener());

	// The inner event runs before the next listener. The added one waits, the removed one still hears it.
	first->to_send = "test/inner";
	first->to_add = added->get_listener();
	first->to_remove = second->get_listener();
	server->emit(nullptr, "test/outer");
	CHECK(log == "1I2");
	CHECK(inner->last_sender == first);
	log = "";
	server->emit(nullptr, "test/outer");
	CHECK(log == "1IA");

	server->finish();
	memdelete(first);
	memdelete(second);
	memdelete(added);
	memdelete(inner);
}

TEST_CASE("[EventServer] REQ-13: Events that cause each other are stopped with an error") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	CHECK(EventServer::MAX_EMIT_DEPTH == 64);
	String log;
	Recorder *looping = memnew(Recorder(&log, ""));
	looping->to_send = "test/loop";

	SUBCASE("A listener sends its own event") {
		server->add_listener("test/loop", looping->get_listener());
	}
	SUBCASE("The signal sends an event") {
		server->connect("event_emitted", looping->get_listener());
	}
	// Twice: the count goes back to 0.
	for (int i = 1; i <= 2; i++) {
		ErrorTexts errors;
		ERR_PRINT_OFF;
		server->emit(nullptr, "test/loop");
		ERR_PRINT_ON;
		CHECK(looping->calls == 64 * i);
		REQUIRE(errors.texts.size() == 1);
		CHECK(errors.texts[0] == TOO_DEEP);
	}
	if (server->is_connected("event_emitted", looping->get_listener())) {
		server->disconnect("event_emitted", looping->get_listener());
	}
	server->finish();

	// 64 events inside each other are allowed.
	LocalVector<Recorder *> chain;
	for (int i = 0; i < 64; i++) {
		chain.push_back(memnew(Recorder(&log, "x")));
		server->add_listener(vformat("chain/%d", i), chain[i]->get_listener());
		if (i < 63) {
			chain[i]->to_send = vformat("chain/%d", i + 1);
		}
	}
	ErrorDetector detector;
	log = "";
	server->emit(nullptr, "chain/0");
	CHECK(log.length() == 64);
	CHECK_FALSE(detector.has_error);

	server->finish();
	for (Recorder *recorder : chain) {
		memdelete(recorder);
	}
	memdelete(looping);
}

static void _on_text(Object *p_sender, const StringName &p_event, const String &p_payload) {}
static void _on_two_values(Object *p_sender, const StringName &p_event) {}

TEST_CASE("[EventServer] REQ-14: A listener that does not fit gives an error, the others still hear the event") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *first = memnew(Recorder(&log, "1"));
	Recorder *last = memnew(Recorder(&log, "2"));
	server->add_listener("boss/health_changed", first->get_listener());
	server->add_listener("boss/health_changed", callable_mp_static(&_on_text));
	server->add_listener("boss/health_changed", callable_mp_static(&_on_two_values));
	server->add_listener("boss/health_changed", last->get_listener());

	ErrorTexts errors;
	ERR_PRINT_OFF;
	server->emit(nullptr, "boss/health_changed", 40);
	ERR_PRINT_ON;
	CHECK(log == "12");
	REQUIRE(errors.texts.size() == 2);
	CHECK(errors.texts[0].begins_with("A listener of \"boss/health_changed\" failed: '"));
	CHECK(errors.texts[0].ends_with("Cannot convert argument 3 from int to String."));
	CHECK(errors.texts[1].begins_with("A listener of \"boss/health_changed\" failed: '"));
	CHECK(errors.texts[1].ends_with("Method expected 2 argument(s), but called with 3."));

	server->finish();
	memdelete(first);
	memdelete(last);
}

TEST_CASE("[EventServer] REQ-15: An event with an empty name is not sent") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *sender = memnew(Object);
	Recorder *recorder = memnew(Recorder(&log, "1"));
	server->add_sender_listener(sender, recorder->get_listener());
	server->connect("event_emitted", recorder->get_listener());

	ErrorTexts errors;
	ERR_PRINT_OFF;
	server->emit(sender, StringName(), 10);
	ERR_PRINT_ON;
	CHECK(recorder->calls == 0);
	REQUIRE(errors.texts.size() == 1);
	CHECK(errors.texts[0] == "The event name must not be empty.");

	server->disconnect("event_emitted", recorder->get_listener());
	server->finish();
	memdelete(recorder);
	memdelete(sender);
}

static void _send_from_thread(void *p_sender) {
	// Like a thread of the WorkerThreadPool: its own queue must not get the events.
	CallQueue own_queue;
	MessageQueue::set_thread_singleton_override(&own_queue);
	for (int i = 0; i < 9; i++) {
		EventServer::get_singleton()->emit(static_cast<Object *>(p_sender), "test/thread", i);
	}
	MessageQueue::set_thread_singleton_override(nullptr);
}

class PayloadRecorder : public Object {
	GDSOFTCLASS(PayloadRecorder, Object);

public:
	String payloads;
	void on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) { payloads += String(p_payload); }
};

TEST_CASE("[EventServer] REQ-16: An event from another thread arrives on the main thread, in order") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Object *sender = memnew(Object);
	PayloadRecorder *payloads = memnew(PayloadRecorder);
	Recorder *every = memnew(Recorder(&log, ""));
	Recorder *only_sender = memnew(Recorder(&log, ""));
	server->add_listener("test/thread", callable_mp(payloads, &PayloadRecorder::on_event));
	server->add_listener("test/thread", every->get_listener());
	server->add_sender_listener(sender, only_sender->get_listener());

	ErrorDetector detector;
	Thread thread;
	thread.start(&_send_from_thread, sender);
	thread.wait_to_finish();
	CHECK(every->calls == 0);
	MessageQueue::get_main_singleton()->flush();
	CHECK(payloads->payloads == "012345678");
	CHECK(every->calls == 9);
	CHECK(every->calls_on_main_thread == 9);
	CHECK(every->last_sender == sender);
	CHECK(only_sender->calls == 9);

	// The sender is freed before the end of the frame.
	thread.start(&_send_from_thread, sender);
	thread.wait_to_finish();
	memdelete(sender);
	MessageQueue::get_main_singleton()->flush();
	CHECK(every->calls == 18);
	CHECK(every->last_sender == nullptr);
	CHECK(only_sender->calls == 9);
	CHECK_FALSE(detector.has_error);

	server->finish();
	memdelete(payloads);
	memdelete(every);
	memdelete(only_sender);
}

TEST_CASE("[EventServer] No lock is held while a listener runs or is released by an event") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	ReleaseData data;
	Recorder *first = memnew(Recorder(&log, "1"));
	Callable removed(memnew(ReleaseCallable(&data, first->get_instance_id())));
	server->add_listener("test/lock", first->get_listener());
	server->add_listener("test/lock", removed);
	first->to_ask = &data;
	first->to_remove = removed;
	removed = Callable();
	CHECK(data.released == 0);

	// The copy of the event holds the last reference.
	server->emit(nullptr, "test/lock");
	CHECK(first->answered);
	CHECK(server->get_stored_listener_count() == 1);
	CHECK(data.released == 1);
	CHECK(data.released_unlocked == 1);

	data.thread.wait_to_finish();
	server->finish();
	memdelete(first);
}

} // namespace TestEventServer
