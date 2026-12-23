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

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/event_server.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "tests/test_tools.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#endif

namespace TestEventServer {

// The linker folds identical functions into one (/OPT:ICF), then their callables are equal: each one counts for itself.
static SafeNumeric<uint32_t> event_calls;
static SafeNumeric<uint32_t> other_event_calls;
static void _on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	event_calls.increment();
}
static void _on_other_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	other_event_calls.increment();
}

class Listener : public Object {
	GDSOFTCLASS(Listener, Object);

public:
	int calls = 0;
	int other_calls = 0;

	void on_event(Object *p_sender, const StringName &p_event, const Variant &p_payload) { calls++; }
	void on_other(Object *p_sender, const StringName &p_event, const Variant &p_payload) { other_calls++; }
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
	static constexpr int MAX_SENDING_CALLS = 1000; // An endless chain fails its test instead of hanging.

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
		if (!to_send.is_empty() && calls <= MAX_SENDING_CALLS) {
			server->emit(this, to_send);
		}
	}

	Callable get_listener() { return callable_mp(this, &Recorder::on_event); }

	Recorder(String *r_log, const String &p_label) :
			log(r_log), label(p_label) {}
};

// Keeps the texts and kinds of all errors and warnings.
struct ErrorTexts {
	ErrorHandlerList handler;
	Vector<String> texts;
	Vector<ErrorHandlerType> types;

	static void _collect(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorTexts *self = static_cast<ErrorTexts *>(p_self);
		self->texts.push_back(p_errorexp && *p_errorexp ? p_errorexp : p_error);
		self->types.push_back(p_type);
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

TEST_CASE("[EventServer] REQ-10: A listener of a GDExtension is not asked after its object is freed") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *first = memnew(Recorder(&log, "1"));
	Object *target = memnew(Object);
	int calls = 0;
	int asked_after_free = 0;
	const Callable listener = Callable(memnew(ExtensionCallable(target, &calls, &asked_after_free)));
	server->add_listener("enemy/defeated", first->get_listener());
	server->add_listener("enemy/defeated", listener);
	ErrorDetector detector;

	server->emit(nullptr, "enemy/defeated");
	CHECK(calls == 1);

	// Freed by the listener before it, then freed before the event.
	first->to_free = target;
	server->emit(nullptr, "enemy/defeated");
	server->emit(nullptr, "enemy/defeated");
	CHECK(log == "111");
	CHECK(calls == 1);
	CHECK_FALSE(server->has_listener("enemy/defeated", listener));
	CHECK_FALSE(server->remove_listener("enemy/defeated", listener));

	// The freed one goes when the list is cleaned.
	for (int i = 0; i < 40; i++) {
		server->add_listener(vformat("test/%d", i), callable_mp_static(&_on_event));
	}
	CHECK(server->get_stored_listener_count() == 41);
	CHECK(asked_after_free == 0);
	CHECK_FALSE(detector.has_error);

	server->finish();
	memdelete(first);
}

// Two callable_mp() of a GDExtension are equal if the new object got the address of the freed one: they do not compare the ID.
class SameAddressCallable : public ExtensionCallable {
	static bool _same_address(const CallableCustom *p_a, const CallableCustom *p_b) { return true; }

public:
	CompareEqualFunc get_compare_equal_func() const override { return _same_address; }

	using ExtensionCallable::ExtensionCallable;
};

TEST_CASE("[EventServer] REQ-8, REQ-9, REQ-10: A new listener at the address of a freed one is another listener") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	Object *freed = memnew(Object);
	Object *enemy = memnew(Object);
	int freed_calls = 0;
	int calls = 0;
	int asked_after_free = 0;
	const Callable freed_listener = Callable(memnew(SameAddressCallable(freed, &freed_calls, &asked_after_free)));
	const Callable listener = Callable(memnew(SameAddressCallable(enemy, &calls, &asked_after_free)));
	const Callable same_listener = Callable(memnew(SameAddressCallable(enemy, &calls, &asked_after_free)));
	REQUIRE(freed_listener == listener);
	REQUIRE(freed_listener.get_object_id() != listener.get_object_id());
	server->add_listener("enemy/defeated", freed_listener);
	server->add_sender_listener(sender, freed_listener);
	memdelete(freed);

	// The entries of the freed one are still stored.
	CHECK(server->get_stored_listener_count() == 2);
	CHECK_FALSE(server->has_listener("enemy/defeated", listener));
	CHECK_FALSE(server->has_sender_listener(sender, listener));
	CHECK_FALSE(server->remove_listener("enemy/defeated", listener));
	CHECK_FALSE(server->remove_sender_listener(sender, listener));
	CHECK(server->get_stored_listener_count() == 2);

	CHECK(server->add_listener("enemy/defeated", listener) == OK);
	CHECK(server->add_sender_listener(sender, listener) == OK);
	CHECK(server->has_listener("enemy/defeated", listener));
	CHECK(server->has_sender_listener(sender, listener));
	server->emit(sender, "enemy/defeated");
	CHECK(calls == 2);

	// The same object is still the same listener.
	ERR_PRINT_OFF;
	CHECK(server->add_listener("enemy/defeated", same_listener) == ERR_ALREADY_EXISTS);
	CHECK(server->add_sender_listener(sender, same_listener) == ERR_ALREADY_EXISTS);
	ERR_PRINT_ON;

	// Removes the new one, not the entry of the freed one before it.
	CHECK(server->remove_listener("enemy/defeated", same_listener));
	CHECK(server->remove_sender_listener(sender, same_listener));
	CHECK_FALSE(server->has_listener("enemy/defeated", listener));
	CHECK_FALSE(server->has_sender_listener(sender, listener));
	server->emit(sender, "enemy/defeated");
	CHECK(calls == 2);
	CHECK(freed_calls == 0);
	CHECK(asked_after_free == 0);

	server->finish();
	memdelete(enemy);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-15: A freed listener of a GDExtension is invalid input and is not asked") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	Object *target = memnew(Object);
	int calls = 0;
	int asked_after_free = 0;
	const Callable listener = Callable(memnew(ExtensionCallable(target, &calls, &asked_after_free)));
	memdelete(target);
	{
		ErrorTexts errors;
		ERR_PRINT_OFF;
		CHECK(server->add_listener("enemy/defeated", listener) == ERR_INVALID_PARAMETER);
		CHECK(server->add_sender_listener(sender, listener) == ERR_INVALID_PARAMETER);
		ERR_PRINT_ON;
		REQUIRE(errors.texts.size() == 2);
		CHECK(errors.texts[0] == "The listener for \"enemy/defeated\" is not valid.");
		CHECK(errors.texts[1] == "The listener for a sender is not valid.");
	}
	CHECK(server->get_stored_listener_count() == 0);
	CHECK(asked_after_free == 0);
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

// Counts how often its text is built.
class TextRefCounted : public RefCounted {
	GDSOFTCLASS(TextRefCounted, RefCounted);

public:
	int asked = 0;

	virtual String _to_string() override {
		asked++;
		return "Goblin 7";
	}

	// Drops the last reference without deleting the object. So it looks while another thread is about to delete it.
	static TextRefCounted *create_unreferenced() {
		Ref<TextRefCounted> ref = memnew(TextRefCounted);
		TextRefCounted *object = ref.ptr();
		object->reference();
		ref.unref();
		REQUIRE(object->unreference());
		REQUIRE(ObjectDB::get_instance(object->get_instance_id()) == object);
		return object;
	}
};

TEST_CASE("[EventServer] REQ-10: A sender without its last reference counts as freed") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	TextRefCounted *sender = TextRefCounted::create_unreferenced();
	Recorder *by_name = memnew(Recorder(&log, "N"));
	Recorder *by_sender = memnew(Recorder(&log, "S"));
	server->add_listener("test/freed", by_name->get_listener());
	server->add_sender_listener(sender, by_sender->get_listener());
	ErrorDetector detector;

	server->emit(sender, "test/freed");
	CHECK(log == "N");
	CHECK(by_name->last_sender == nullptr);
	CHECK_FALSE(detector.has_error);

	server->finish();
	memdelete(by_name);
	memdelete(by_sender);
	memdelete(sender);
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

TEST_CASE("[EventServer] REQ-13: Two listeners that both send again are stopped with one error") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *first = memnew(Recorder(&log, ""));
	Recorder *second = memnew(Recorder(&log, ""));
	server->add_listener("test/loop", first->get_listener());

	SUBCASE("Two listeners of the event") {
		server->add_listener("test/loop", second->get_listener());
	}
	SUBCASE("A listener and the signal") {
		server->connect("event_emitted", second->get_listener());
	}
	// Twice: a new chain is stopped with its own error.
	for (int i = 0; i < 2; i++) {
		first->calls = 0;
		second->calls = 0;
		first->to_send = "test/loop";
		second->to_send = "test/loop";
		{
			ErrorTexts errors;
			ERR_PRINT_OFF;
			server->emit(nullptr, "test/loop");
			ERR_PRINT_ON;
			// Each of the 64 events reaches both.
			CHECK(first->calls == 64);
			CHECK(second->calls == 64);
			REQUIRE(errors.texts.size() == 1);
			CHECK(errors.texts[0] == TOO_DEEP);
		}

		// The next event is sent as usual.
		first->to_send = StringName();
		second->to_send = StringName();
		ErrorDetector detector;
		server->emit(nullptr, "test/loop");
		CHECK(first->calls == 65);
		CHECK(second->calls == 65);
		CHECK_FALSE(detector.has_error);
	}

	if (server->is_connected("event_emitted", second->get_listener())) {
		server->disconnect("event_emitted", second->get_listener());
	}
	server->finish();
	memdelete(first);
	memdelete(second);
}

static SafeNumeric<uint32_t> text_calls;
static SafeNumeric<uint32_t> two_value_calls;
static void _on_text(Object *p_sender, const StringName &p_event, const String &p_payload) {
	text_calls.increment();
}
static void _on_two_values(Object *p_sender, const StringName &p_event) {
	two_value_calls.increment();
}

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
#ifdef DEBUG_ENABLED
	// Only a debug build checks the number and the types of the arguments of a callable_mp.
	REQUIRE(errors.texts.size() == 2);
	CHECK(errors.texts[0].begins_with("A listener of \"boss/health_changed\" failed: '"));
	CHECK(errors.texts[0].ends_with("Cannot convert argument 3 from int to String."));
	CHECK(errors.texts[1].begins_with("A listener of \"boss/health_changed\" failed: '"));
	CHECK(errors.texts[1].ends_with("Method expected 2 argument(s), but called with 3."));
#endif // DEBUG_ENABLED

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

// Its release sends one event from the main thread and nine from another thread.
class SendingReleaseCallable : public ReleaseCallable {
public:
	using ReleaseCallable::ReleaseCallable;
	~SendingReleaseCallable() {
		EventServer::get_singleton()->emit(nullptr, "test/release");
		Thread thread;
		thread.start(&_send_from_thread, nullptr);
		thread.wait_to_finish();
	}
};

TEST_CASE("[EventServer] REQ-13, REQ-16: A stopped chain ends after its listeners are released and keeps events of other threads") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	ReleaseData data;
	Recorder *looping = memnew(Recorder(&log, ""));
	Recorder *late = memnew(Recorder(&log, ""));
	Callable removed(memnew(SendingReleaseCallable(&data, looping->get_instance_id())));
	server->add_listener("test/loop", looping->get_listener());
	server->add_listener("test/loop", removed);
	server->add_listener("test/release", late->get_listener());
	server->add_listener("test/thread", late->get_listener());
	looping->to_send = "test/loop";
	looping->to_remove = removed;
	removed = Callable();

	// The copy of the outermost event holds the last reference.
	ErrorTexts errors;
	ERR_PRINT_OFF;
	server->emit(nullptr, "test/loop");
	ERR_PRINT_ON;
	CHECK(looping->calls == 64);
	CHECK(data.released == 1);
	CHECK(late->calls == 0);
	REQUIRE(errors.texts.size() == 1);
	CHECK(errors.texts[0] == TOO_DEEP);

	MessageQueue::get_main_singleton()->flush();
	CHECK(late->calls == 9);
	server->emit(nullptr, "test/release");
	CHECK(late->calls == 10);
	CHECK(errors.texts.size() == 1);

	data.thread.wait_to_finish();
	server->finish();
	memdelete(looping);
	memdelete(late);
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

// Declares event names in the project. Afterwards the old list is back and the server is empty.
struct DeclaredNames {
	const Variant old_names = ProjectSettings::get_singleton()->get_setting(EventServer::SETTING_NAMES);

	static void set(const PackedStringArray &p_names) { ProjectSettings::get_singleton()->set_setting(EventServer::SETTING_NAMES, p_names); }

	DeclaredNames(const PackedStringArray &p_names) {
		EventServer::get_singleton()->finish();
		set(p_names);
	}
	~DeclaredNames() {
		EventServer::get_singleton()->finish();
		ProjectSettings::get_singleton()->set_setting(EventServer::SETTING_NAMES, old_names);
	}
};

TEST_CASE("[EventServer] REQ-17: The project setting for event names is empty by default") {
	const ProjectSettings *project = ProjectSettings::get_singleton();
	CHECK(String(EventServer::SETTING_NAMES) == "application/events/declared_names");
	REQUIRE(project->has_setting(EventServer::SETTING_NAMES));
	CHECK(project->property_get_revert(EventServer::SETTING_NAMES) == Variant(PackedStringArray()));

	DeclaredNames declared({ "", "enemy/defeated", "", "wave/started" });
	CHECK(EventServer::get_declared_names() == PackedStringArray({ "enemy/defeated", "wave/started" }));
}

#ifdef DEBUG_ENABLED
TEST_CASE("[EventServer] REQ-17: A name outside the declared names gives one warning, the event still arrives") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared({ "boss/health_changed", "enemy/defeated", "player/healed", "quest/advanced", "wave/started" });
	String log;
	Recorder *first = memnew(Recorder(&log, "1"));
	Recorder *second = memnew(Recorder(&log, "2"));
	ErrorTexts errors;

	CHECK(server->add_listener("enemy/defeated", first->get_listener()) == OK);
	server->emit(nullptr, "enemy/defeated", 10);
	CHECK(first->calls == 1);
	CHECK(errors.texts.is_empty());

	// Nobody can send or hear anything by asking or removing, so these stay silent.
	CHECK_FALSE(server->has_listener("enemy/defated", first->get_listener()));
	CHECK_FALSE(server->remove_listener("enemy/defated", first->get_listener()));
	CHECK(errors.texts.is_empty());

	ERR_PRINT_OFF;
	server->emit(nullptr, "enemy/defated", 10);
	ERR_PRINT_ON;
	REQUIRE(errors.texts.size() == 1);
	CHECK(errors.texts[0] == "The event \"enemy/defated\" is not in application/events/declared_names. Did you mean \"enemy/defeated\"?");
	CHECK(errors.types[0] == ERR_HANDLER_WARNING);

	// Both methods share the one warning.
	CHECK(server->add_listener("enemy/defated", first->get_listener()) == OK);
	CHECK(server->add_listener("enemy/defated", second->get_listener()) == OK);
	server->emit(nullptr, "enemy/defated", 20);
	CHECK(errors.texts.size() == 1);
	CHECK(first->calls == 2);
	CHECK(second->calls == 1);
	CHECK(second->last_event == StringName("enemy/defated"));
	CHECK(second->last_payload == Variant(20));

	// The other way round: the listener comes first.
	ERR_PRINT_OFF;
	CHECK(server->add_listener("wave/starts", first->get_listener()) == OK);
	ERR_PRINT_ON;
	REQUIRE(errors.texts.size() == 2);
	CHECK(errors.texts[1] == "The event \"wave/starts\" is not in application/events/declared_names. Did you mean \"wave/started\"?");
	CHECK(errors.types[1] == ERR_HANDLER_WARNING);
	server->emit(nullptr, "wave/starts");
	CHECK(first->calls == 3);
	CHECK(errors.texts.size() == 2);

	server->finish();
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[EventServer] REQ-17: Only a similar name is suggested") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared({ "abc" });
	ErrorTexts errors;
	ERR_PRINT_OFF;
	server->emit(nullptr, "abxy"); // Similarity 0.4: one common pair of letters, 2 * 1 / (2 + 3).
	server->emit(nullptr, "abxyz"); // 0.33.
	server->emit(nullptr, "quest"); // 0.
	ERR_PRINT_ON;
	REQUIRE(errors.texts.size() == 3);
	CHECK(errors.texts[0] == "The event \"abxy\" is not in application/events/declared_names. Did you mean \"abc\"?");
	CHECK(errors.texts[1] == "The event \"abxyz\" is not in application/events/declared_names.");
	CHECK(errors.texts[2] == "The event \"quest\" is not in application/events/declared_names.");
}

TEST_CASE("[EventServer] REQ-17: Without declared names nothing is checked, a changed list counts at once") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared(PackedStringArray{});
	const Callable listener = callable_mp_static(&_on_event);
	ErrorTexts errors;
	server->emit(nullptr, "enemy/defated");
	CHECK(server->add_listener("enemy/defated", listener) == OK);
	DeclaredNames::set({ "", "" });
	server->emit(nullptr, "enemy/defated");
	DeclaredNames::set({ "", "enemy/defated" });
	server->emit(nullptr, "enemy/defated");
	CHECK(errors.texts.is_empty());

	ERR_PRINT_OFF;
	DeclaredNames::set({ "", "enemy/defeated" });
	server->emit(nullptr, "enemy/defated");
	CHECK(errors.texts.size() == 1);

	// A name that is declared now gives no warning.
	DeclaredNames::set({ "wave/started" });
	server->emit(nullptr, "wave/started");
	CHECK(errors.texts.size() == 1);
	ERR_PRINT_ON;
}

TEST_CASE("[EventServer] REQ-17: Invalid input gives only its error, no warning about the name") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared({ "enemy/defeated" });
	ErrorTexts errors;
	ERR_PRINT_OFF;
	server->emit(nullptr, StringName());
	CHECK(server->add_listener(StringName(), callable_mp_static(&_on_event)) == ERR_INVALID_PARAMETER);
	CHECK(server->add_listener("enemy/defated", Callable()) == ERR_INVALID_PARAMETER);
	REQUIRE(errors.types.size() == 3);
	for (const ErrorHandlerType type : errors.types) {
		CHECK(type == ERR_HANDLER_ERROR);
	}

	// So the name still has its warning.
	CHECK(server->add_listener("enemy/defated", callable_mp_static(&_on_event)) == OK);
	ERR_PRINT_ON;
	REQUIRE(errors.types.size() == 4);
	CHECK(errors.types[3] == ERR_HANDLER_WARNING);
}

TEST_CASE("[EventServer] REQ-17: An event from another thread gives its warning there, and only one") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared({ "enemy/defeated" });
	String log;
	Object *sender = memnew(Object);
	Recorder *recorder = memnew(Recorder(&log, ""));
	server->add_sender_listener(sender, recorder->get_listener());

	ErrorTexts errors;
	ERR_PRINT_OFF;
	Thread thread;
	thread.start(&_send_from_thread, sender);
	thread.wait_to_finish();
	CHECK(errors.texts.size() == 1); // Before the main thread sends it on.
	MessageQueue::get_main_singleton()->flush();
	ERR_PRINT_ON;
	CHECK(recorder->calls == 9);
	REQUIRE(errors.texts.size() == 1);
	CHECK(errors.texts[0] == "The event \"test/thread\" is not in application/events/declared_names.");

	server->finish();
	memdelete(recorder);
	memdelete(sender);
}

// Stands for a logger in a script that runs with the warning: another thread must get the lock.
struct WarningLockCheck {
	ErrorHandlerList handler;
	ReleaseData data;
	int warnings = 0;
	int unlocked = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		WarningLockCheck *self = static_cast<WarningLockCheck *>(p_self);
		self->warnings++;
		self->unlocked += self->data.can_other_thread_ask() ? 1 : 0;
	}

	WarningLockCheck() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~WarningLockCheck() {
		remove_error_handler(&handler);
		if (data.thread.is_started()) {
			data.thread.wait_to_finish();
		}
	}
};

TEST_CASE("[EventServer] No lock is held while a warning about a name is printed") {
	EventServer *server = EventServer::get_singleton();
	DeclaredNames declared({ "enemy/defeated" });
	WarningLockCheck check;
	ERR_PRINT_OFF;
	server->emit(nullptr, "enemy/defated");
	CHECK(check.warnings == 1);
	CHECK(check.unlocked == 1);
	server->add_listener("enemy/defeatet", callable_mp_static(&_on_event));
	ERR_PRINT_ON;
	CHECK(check.warnings == 2);
	CHECK(check.unlocked == 2);
}

// Stands for the editor: collects the packets of the game. The game has a debugger as long as it lives.
class FakeDebugger : public EngineDebugger {
	Vector<String> messages;
	Vector<Array> packets;

public:
	virtual void send_message(const String &p_msg, const Array &p_data) override {
		messages.push_back(p_msg);
		packets.push_back(p_data);
	}
	virtual void send_error(const String &p_func, const String &p_file, int p_line, const String &p_err, const String &p_descr, bool p_editor_notify, ErrorHandlerType p_type) override {}
	virtual void debug(bool p_can_continue = true, bool p_is_error_breakpoint = false) override {}

	// True if the game took the message.
	bool send_to_game(const String &p_message, const Array &p_args) {
		bool captured = true;
		CHECK(capture_parse("event_server", p_message, p_args, captured) == OK);
		return captured;
	}

	void set_recording(bool p_enabled) {
		const Array args = { p_enabled };
		CHECK(send_to_game("record", args));
	}

	// Ends the frame: the records it sent and the number left out. -1 if there was no packet.
	Array end_frame(int &r_left_out) {
		EventServer::get_singleton()->flush_records();
		r_left_out = -1;
		Array rows;
		CHECK(packets.size() <= 1);
		if (packets.size() == 1) {
			CHECK(messages[0] == "event_server:batch");
			CHECK(packets[0].size() == 2);
			rows = packets[0][0];
			r_left_out = packets[0][1];
		}
		messages.clear();
		packets.clear();
		return rows;
	}

	FakeDebugger() {
		singleton = this;
		script_debugger = memnew(ScriptDebugger);
	}
};

enum RecordField {
	FIELD_TIME,
	FIELD_SENDER_ID,
	FIELD_EVENT,
	FIELD_SENDER_TEXT,
	FIELD_PAYLOAD_TEXT,
	FIELD_LISTENER_COUNT,
	FIELD_MAX,
};

static Variant _get_field(const Array &p_rows, int p_row, RecordField p_field) {
	const Array row = p_rows[p_row];
	return row[p_field];
}

// Like a script with _to_string(), which may do anything while its text is built.
class TextObject : public Object {
	GDSOFTCLASS(TextObject, Object);

public:
	int asked = 0;
	StringName to_send;
	Object *to_free = nullptr;
	Variant *to_change = nullptr;
	FakeDebugger *to_stop = nullptr;

	virtual String _to_string() override {
		asked++;
		if (!to_send.is_empty()) {
			EventServer::get_singleton()->emit(this, to_send);
		}
		if (to_free) {
			memdelete(to_free);
			to_free = nullptr;
		}
		if (to_change) {
			*to_change = "changed";
		}
		if (to_stop) {
			to_stop->set_recording(false);
		}
		return "Goblin 7";
	}
};

TEST_CASE("[EventServer] REQ-20: Without Record nothing is built or sent") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	TextObject *sender = memnew(TextObject);
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		server->emit(sender, "enemy/defeated", sender);
		CHECK(debugger.end_frame(left_out).is_empty());
		CHECK(left_out == -1);
		CHECK(sender->asked == 0);

		// With Record on, a frame without events sends nothing either.
		debugger.set_recording(true);
		debugger.end_frame(left_out);
		CHECK(left_out == -1);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-20: A record has every field of the data model") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	TextObject *goblin = memnew(TextObject);
	Object *plain = memnew(Object);
	server->add_listener("enemy/defeated", callable_mp_static(&_on_event));
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		const uint64_t before = OS::get_singleton()->get_ticks_usec();
		server->emit(goblin, "enemy/defeated", 10);
		const uint64_t after = OS::get_singleton()->get_ticks_usec();
		server->emit(nullptr, "wave/started");
		server->emit(plain, "wave/started", "third");
		const Array rows = debugger.end_frame(left_out);
		CHECK(left_out == 0);
		REQUIRE(rows.size() == 3);

		const Array first = rows[0];
		REQUIRE(first.size() == FIELD_MAX);
		CHECK(first[FIELD_TIME].get_type() == Variant::INT);
		CHECK(first[FIELD_SENDER_ID].get_type() == Variant::INT);
		CHECK(first[FIELD_EVENT].get_type() == Variant::STRING_NAME);
		CHECK(first[FIELD_SENDER_TEXT].get_type() == Variant::STRING);
		CHECK(first[FIELD_PAYLOAD_TEXT].get_type() == Variant::STRING);
		CHECK(first[FIELD_LISTENER_COUNT].get_type() == Variant::INT);
		CHECK(uint64_t(first[FIELD_TIME]) >= before);
		CHECK(uint64_t(first[FIELD_TIME]) <= after);
		CHECK(uint64_t(first[FIELD_SENDER_ID]) == uint64_t(goblin->get_instance_id()));
		CHECK(StringName(first[FIELD_EVENT]) == StringName("enemy/defeated"));
		CHECK(String(first[FIELD_SENDER_TEXT]) == "Goblin 7");
		CHECK(String(first[FIELD_PAYLOAD_TEXT]) == "10");
		CHECK(int(first[FIELD_LISTENER_COUNT]) == 1);

		// No sender, no payload, no listener.
		CHECK(uint64_t(_get_field(rows, 1, FIELD_SENDER_ID)) == 0);
		CHECK(String(_get_field(rows, 1, FIELD_SENDER_TEXT)).is_empty());
		CHECK(String(_get_field(rows, 1, FIELD_PAYLOAD_TEXT)) == "<null>");
		CHECK(int(_get_field(rows, 1, FIELD_LISTENER_COUNT)) == 0);

		CHECK(String(_get_field(rows, 2, FIELD_SENDER_TEXT)) == vformat("<Object#%d>", plain->get_instance_id()));
		CHECK(String(_get_field(rows, 2, FIELD_PAYLOAD_TEXT)) == "third");
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(goblin);
	memdelete(plain);
}

TEST_CASE("[SceneTree][EventServer] REQ-20: A node in the tree is recorded with its path") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Node *arena = memnew(Node);
	arena->set_name("Arena");
	Node *inside = memnew(Node);
	inside->set_name("Goblin");
	arena->add_child(inside);
	SceneTree::get_singleton()->get_root()->add_child(arena);
	Node *outside = memnew(Node);
	outside->set_name("Ghost");
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(inside, "enemy/defeated");
		server->emit(outside, "enemy/defeated");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(String(_get_field(rows, 0, FIELD_SENDER_TEXT)) == "Goblin (/root/Arena/Goblin)");
		CHECK(String(_get_field(rows, 1, FIELD_SENDER_TEXT)) == vformat("Ghost:<Node#%d>", outside->get_instance_id()));
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(arena);
	memdelete(outside);
}

TEST_CASE("[EventServer] REQ-20: A record keeps 200 characters of the payload") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	const String fits = String("a").repeat(199) + "b";
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(nullptr, "test/text", fits);
		server->emit(nullptr, "test/text", fits + "c");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(String(_get_field(rows, 0, FIELD_PAYLOAD_TEXT)) == fits);
		CHECK(String(_get_field(rows, 1, FIELD_PAYLOAD_TEXT)) == fits);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[EventServer] REQ-20: A frame has at most 200 records and the number left out") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	TextObject *sender = memnew(TextObject);
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		for (int i = 0; i < 200; i++) {
			server->emit(sender, "test/many", i);
		}
		CHECK(debugger.end_frame(left_out).size() == 200);
		CHECK(left_out == 0);

		sender->asked = 0;
		for (int i = 0; i < 205; i++) {
			server->emit(sender, "test/many", i);
		}
		const Array rows = debugger.end_frame(left_out);
		CHECK(left_out == 5);
		CHECK(sender->asked == 200); // No text for the others.
		REQUIRE(rows.size() == 200);
		CHECK(String(_get_field(rows, 0, FIELD_PAYLOAD_TEXT)) == "0");
		CHECK(String(_get_field(rows, 199, FIELD_PAYLOAD_TEXT)) == "199");

		// The next frame starts from zero.
		debugger.end_frame(left_out);
		CHECK(left_out == -1);
		server->emit(sender, "test/many");
		CHECK(debugger.end_frame(left_out).size() == 1);
		CHECK(left_out == 0);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-20: A record counts the listeners that are called, without the signal") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *sender = memnew(Object);
	Listener *freed = memnew(Listener);
	const Callable signal_listener = callable_mp_static(&_on_other_event);
	server->connect("event_emitted", signal_listener);
	server->add_listener("enemy/defeated", callable_mp_static(&_on_event));
	server->add_sender_listener(sender, callable_mp_static(&_on_event));
	server->add_listener("enemy/defeated", callable_mp(freed, &Listener::on_event));
	server->add_listener("wave/started", callable_mp(freed, &Listener::on_event));
	memdelete(freed);
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(sender, "enemy/defeated");
		server->emit(nullptr, "wave/started");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(int(_get_field(rows, 0, FIELD_LISTENER_COUNT)) == 2);
		CHECK(int(_get_field(rows, 1, FIELD_LISTENER_COUNT)) == 0);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	server->disconnect("event_emitted", signal_listener);
	memdelete(sender);
}

TEST_CASE("[EventServer] REQ-20: A record does not ask or count a freed listener of a GDExtension") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	Object *target = memnew(Object);
	int calls = 0;
	int asked_after_free = 0;
	server->add_listener("enemy/defeated", callable_mp_static(&_on_event));
	server->add_listener("enemy/defeated", Callable(memnew(ExtensionCallable(target, &calls, &asked_after_free))));
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(nullptr, "enemy/defeated");
		memdelete(target);
		server->emit(nullptr, "enemy/defeated");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(int(_get_field(rows, 0, FIELD_LISTENER_COUNT)) == 2);
		CHECK(int(_get_field(rows, 1, FIELD_LISTENER_COUNT)) == 1);
		server->finish();
	}
	CHECK(calls == 1);
	CHECK(asked_after_free == 0);
	CHECK_FALSE(detector.has_error);
}

static void _add_to_array(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Array(p_payload).push_back(30);
}

static void _send_one_from_thread(void *p_sender) {
	EventServer::get_singleton()->emit(static_cast<Object *>(p_sender), "test/thread", 1);
}

TEST_CASE("[EventServer] REQ-20: An event is recorded once, before its listeners run") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *recorder = memnew(Recorder(&log, ""));
	recorder->to_send = "wave/started";
	server->add_listener("enemy/defeated", recorder->get_listener());
	server->add_listener("item/sold", callable_mp_static(&_add_to_array));
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(nullptr, "enemy/defeated");
		Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(StringName(_get_field(rows, 0, FIELD_EVENT)) == StringName("enemy/defeated"));
		CHECK(StringName(_get_field(rows, 1, FIELD_EVENT)) == StringName("wave/started"));

		Array gold = { 10 };
		server->emit(nullptr, "item/sold", gold);
		CHECK(gold.size() == 2);
		rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 1);
		CHECK(String(_get_field(rows, 0, FIELD_PAYLOAD_TEXT)) == "[10]");

		Thread thread;
		thread.start(&_send_one_from_thread, recorder);
		thread.wait_to_finish();
		debugger.end_frame(left_out);
		CHECK(left_out == -1);
		const uint64_t arrival = OS::get_singleton()->get_ticks_usec();
		MessageQueue::get_main_singleton()->flush();
		rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 1);
		CHECK(StringName(_get_field(rows, 0, FIELD_EVENT)) == StringName("test/thread"));
		CHECK(uint64_t(_get_field(rows, 0, FIELD_SENDER_ID)) == uint64_t(recorder->get_instance_id()));
		CHECK(uint64_t(_get_field(rows, 0, FIELD_TIME)) >= arrival);
		CHECK(left_out == 0);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(recorder);
}

TEST_CASE("[EventServer] REQ-13, REQ-20: Events refused in a stopped chain are not recorded") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	Recorder *first = memnew(Recorder(&log, ""));
	Recorder *second = memnew(Recorder(&log, ""));
	first->to_send = "test/loop";
	second->to_send = "test/loop";
	server->add_listener("test/loop", first->get_listener());
	server->add_listener("test/loop", second->get_listener());
	int left_out = 0;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		ERR_PRINT_OFF;
		server->emit(nullptr, "test/loop");
		ERR_PRINT_ON;
		CHECK(debugger.end_frame(left_out).size() == 64);
		CHECK(left_out == 0);
		server->finish();
	}
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[EventServer] REQ-20: The text of a sender or a payload may run any code") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	String log;
	TextObject *goblin = memnew(TextObject);
	Recorder *recorder = memnew(Recorder(&log, ""));
	server->add_listener("enemy/defeated", recorder->get_listener());
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);

		SUBCASE("It sends an event of the same object") {
			goblin->to_send = "enemy/defeated";
			server->emit(goblin, "enemy/defeated");
			CHECK(goblin->asked == 1);
			CHECK(recorder->calls == 2); // Both arrive, only one has a record.
			CHECK(debugger.end_frame(left_out).size() == 1);
			CHECK(left_out == 1);
		}
		SUBCASE("It frees the sender") {
			Object *sender = memnew(Object);
			const ObjectID sender_id = sender->get_instance_id();
			goblin->to_free = sender;
			server->emit(sender, "enemy/defeated", goblin);
			CHECK(recorder->calls == 1);
			CHECK(recorder->last_sender == nullptr);
			const Array rows = debugger.end_frame(left_out);
			REQUIRE(rows.size() == 1);
			CHECK(uint64_t(_get_field(rows, 0, FIELD_SENDER_ID)) == uint64_t(sender_id));
			CHECK(String(_get_field(rows, 0, FIELD_SENDER_TEXT)) == vformat("<Object#%d>", sender_id));
			CHECK(String(_get_field(rows, 0, FIELD_PAYLOAD_TEXT)) == "Goblin 7");
			CHECK(left_out == 0);
		}
		SUBCASE("It changes the variable that was sent") {
			Variant points = 10;
			goblin->to_change = &points;
			server->emit(goblin, "enemy/defeated", points);
			CHECK(points == Variant("changed"));
			CHECK(recorder->last_payload == Variant(10));
			const Array rows = debugger.end_frame(left_out);
			REQUIRE(rows.size() == 1);
			CHECK(String(_get_field(rows, 0, FIELD_PAYLOAD_TEXT)) == "10");
			CHECK(left_out == 0);
		}
		SUBCASE("It stops the recording") {
			server->emit(nullptr, "enemy/defeated");
			goblin->to_stop = &debugger;
			server->emit(goblin, "enemy/defeated");
			CHECK(recorder->calls == 2);
			const Array rows = debugger.end_frame(left_out);
			REQUIRE(rows.size() == 1); // Only the event before it.
			CHECK(uint64_t(_get_field(rows, 0, FIELD_SENDER_ID)) == 0);
			CHECK(left_out == 0);
		}
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(goblin);
	memdelete(recorder);
}

TEST_CASE("[EventServer] REQ-20: The text of a sender without its last reference is not read") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	TextRefCounted *sender = TextRefCounted::create_unreferenced();
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		debugger.set_recording(true);
		server->emit(sender, "enemy/defeated");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 1);
		CHECK(uint64_t(_get_field(rows, 0, FIELD_SENDER_ID)) == 0);
		CHECK(String(_get_field(rows, 0, FIELD_SENDER_TEXT)).is_empty());
		CHECK(sender->asked == 0);
		server->finish();
	}
	CHECK_FALSE(detector.has_error);
	memdelete(sender);
}

TEST_CASE("[EventServer] The debugger messages named \"events\" are free for the game") {
	CHECK(EngineDebugger::has_capture("event_server"));
	CHECK_FALSE(EngineDebugger::has_capture("events"));
}

TEST_CASE("[EventServer] REQ-20: Record is switched on and off by the debugger") {
	EventServer *server = EventServer::get_singleton();
	server->finish();
	int left_out = 0;
	ErrorDetector detector;
	{
		FakeDebugger debugger;
		// Anything but one bool is not taken and changes nothing.
		const Array on = { true };
		const Array number = { 1 };
		const Array text = { "true" };
		const Array two = { true, true };
		CHECK_FALSE(debugger.send_to_game("record", Array()));
		CHECK_FALSE(debugger.send_to_game("record", number));
		CHECK_FALSE(debugger.send_to_game("record", text));
		CHECK_FALSE(debugger.send_to_game("record", two));
		CHECK_FALSE(debugger.send_to_game("event_server:record", on));
		CHECK_FALSE(debugger.send_to_game("batch", on));
		server->emit(nullptr, "test/a");
		debugger.end_frame(left_out);
		CHECK(left_out == -1);

		// Twice changes nothing. A stop still sends what was recorded in this frame.
		debugger.set_recording(true);
		server->emit(nullptr, "test/a");
		debugger.set_recording(true);
		server->emit(nullptr, "test/b");
		debugger.set_recording(false);
		server->emit(nullptr, "test/c");
		const Array rows = debugger.end_frame(left_out);
		REQUIRE(rows.size() == 2);
		CHECK(StringName(_get_field(rows, 0, FIELD_EVENT)) == StringName("test/a"));
		CHECK(StringName(_get_field(rows, 1, FIELD_EVENT)) == StringName("test/b"));
		CHECK(left_out == 0);

		// The end of the game drops the records, the number left out and Record itself.
		debugger.set_recording(true);
		for (int i = 0; i < 201; i++) {
			server->emit(nullptr, "test/a");
		}
		server->finish();
		server->emit(nullptr, "test/a");
		debugger.end_frame(left_out);
		CHECK(left_out == -1);
		debugger.set_recording(true);
		server->emit(nullptr, "test/a");
	}
	// Without a debugger the list is only emptied.
	server->flush_records();
	{
		FakeDebugger debugger;
		debugger.end_frame(left_out);
		CHECK(left_out == -1);
	}
	server->finish();
	CHECK_FALSE(detector.has_error);
}
#endif // DEBUG_ENABLED

#ifdef TOOLS_ENABLED
static PackedStringArray _get_options(const StringName &p_function, int p_index) {
	List<String> options;
	EventServer::get_singleton()->get_argument_options(p_function, p_index, &options);
	PackedStringArray result;
	for (const String &option : options) {
		result.push_back(option);
	}
	return result;
}

TEST_CASE("[EventServer] REQ-18: The declared names are suggested for every event parameter") {
	DeclaredNames declared({ "enemy/defeated", "", "wave/started" });
	// With quotes: the script editor drops the others.
	const PackedStringArray names = { "\"enemy/defeated\"", "\"wave/started\"" };
	CHECK(_get_options("emit", 1) == names);
	CHECK(_get_options("add_listener", 0) == names);
	CHECK(_get_options("has_listener", 0) == names);
	CHECK(_get_options("remove_listener", 0) == names);

	// The other parameters are no event names.
	CHECK(_get_options("emit", 0).is_empty());
	CHECK(_get_options("emit", 2).is_empty());
	CHECK(_get_options("add_listener", 1).is_empty());
	CHECK(_get_options("add_sender_listener", 0).is_empty());
	CHECK(_get_options("connect", 0).has("\"event_emitted\""));

	DeclaredNames::set({ "" });
	CHECK(_get_options("emit", 1).is_empty());
	DeclaredNames::set({});
	CHECK(_get_options("emit", 1).is_empty());
	CHECK(_get_options("add_listener", 0).is_empty());
}
#endif // TOOLS_ENABLED

} // namespace TestEventServer
