/**************************************************************************/
/*  test_named_event.cpp                                                  */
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

#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_named_event)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/event_server.h"
#include "core/object/named_event.h"

namespace TestNamedEvent {

// What the listeners heard, in their order.
static PackedStringArray heard;
static Variant last_payload;
static Object *freed_by_listener = nullptr;
static Ref<NamedEvents> changed_by_listener;

static String take_heard() {
	const String text = String(" ").join(heard);
	heard.clear();
	return text;
}

static void _hear(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	heard.push_back(vformat("%s=%s", p_event, p_payload.stringify()));
	last_payload = p_payload;
}
static void _hear_second(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	heard.push_back(vformat("second:%s", p_event));
}
static void _hear_sender(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	heard.push_back(p_sender ? p_sender->get_class() : String("nobody"));
}
static void _change_payload(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Variant shared = p_payload;
	bool valid = false;
	bool out_of_bounds = false;
	if (shared.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = shared;
		Array(dictionary["loot"]).push_back("changed");
		dictionary.erase("gold");
	} else {
		shared.set_indexed(0, "changed", valid, out_of_bounds);
		CHECK(valid);
	}
}
static void _free_sender(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	if (freed_by_listener) {
		memdelete(freed_by_listener);
		freed_by_listener = nullptr;
	}
}
static void _clear_list(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	changed_by_listener->get_events().clear();
}

struct Listeners {
	Listeners() {
		heard.clear();
		EventServer::get_singleton()->finish();
	}
	~Listeners() {
		EventServer::get_singleton()->finish();
		last_payload = Variant();
	}
	void add(const StringName &p_event, const Callable &p_listener) {
		EventServer::get_singleton()->add_listener(p_event, p_listener);
	}
};

struct MessageRecorder {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void _record(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		const String message = String::utf8(p_message);
		static_cast<MessageRecorder *>(p_self)->messages.push_back(message.is_empty() ? String::utf8(p_error) : message);
	}

	MessageRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~MessageRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static Ref<NamedEvent> make_event(const StringName &p_name, const Variant &p_payload = Variant()) {
	Ref<NamedEvent> event;
	event.instantiate();
	event->set_event_name(p_name);
	event->set_payload(p_payload);
	return event;
}

static Ref<NamedEvents> make_events(const Vector<Ref<NamedEvent>> &p_events) {
	TypedArray<NamedEvent> list;
	for (const Ref<NamedEvent> &event : p_events) {
		list.push_back(event);
	}
	Ref<NamedEvents> events;
	events.instantiate();
	events->set_events(list);
	return events;
}

TEST_CASE("[NamedEvent] REQ-3: An event has a name and one value of any type, or none") {
	Listeners listeners;
	listeners.add("test/event", callable_mp_static(&_hear));
	Ref<NamedEvent> event;
	event.instantiate();
	CHECK(event->get("event_name") == Variant(StringName()));
	CHECK(event->get("payload") == Variant());

	event->set("event_name", "test/event");
	event->emit();
	CHECK(take_heard() == "test/event=<null>");
	event->set("payload", 2);
	event->emit();
	CHECK(take_heard() == "test/event=2");
	event->set_payload("text");
	event->call("emit");
	CHECK(take_heard() == "test/event=text");
	event->set_payload(Vector2(1, 2));
	event->emit();
	CHECK(last_payload == Variant(Vector2(1, 2)));

	// A resource is not copied.
	Ref<Resource> resource;
	resource.instantiate();
	event->set_payload(resource);
	event->emit();
	CHECK(last_payload == Variant(resource));
}

TEST_CASE("[NamedEvent] REQ-4: Events go out in their order, each one to all its listeners before the next") {
	Listeners listeners;
	listeners.add("test/a", callable_mp_static(&_hear));
	listeners.add("test/a", callable_mp_static(&_hear_second));
	listeners.add("test/b", callable_mp_static(&_hear));

	make_events({ make_event("test/a", 1), make_event("test/b", 2) })->emit();
	CHECK(take_heard() == "test/a=1 second:test/a test/b=2");
	make_events({ make_event("test/b", 2), make_event("test/a", 1) })->emit();
	CHECK(take_heard() == "test/b=2 test/a=1 second:test/a");
}

TEST_CASE("[NamedEvent] REQ-4: An event that fails does not stop the others") {
	Listeners listeners;
	Object *object = memnew(Object);
	listeners.add("test/wrong", Callable(object, "is_blocking_signals")); // Takes no values.
	listeners.add("test/a", callable_mp_static(&_hear));
	const Ref<NamedEvents> events = make_events({ make_event("test/a", 1), make_event("test/wrong"), Ref<NamedEvent>(), make_event(StringName()), make_event("test/a", 2) });
	{
		MessageRecorder recorder;
		events->emit();
#ifdef DEBUG_ENABLED
		// Only a debug build checks the number of the values of an engine method.
		REQUIRE(recorder.messages.size() == 2);
		CHECK(recorder.messages[0].contains("test/wrong"));
		CHECK(recorder.messages[0].contains("is_blocking_signals"));
#else
		REQUIRE(recorder.messages.size() == 1);
#endif // DEBUG_ENABLED
		CHECK(recorder.messages[recorder.messages.size() - 1] == "The event name must not be empty.");
	}
	CHECK(take_heard() == "test/a=1 test/a=2");
	memdelete(object);
}

TEST_CASE("[NamedEvent] REQ-5: The same event can be there twice, with different values") {
	Listeners listeners;
	listeners.add("test/spawn", callable_mp_static(&_hear));
	const Ref<NamedEvent> goblin = make_event("test/spawn", "goblin");
	make_events({ goblin, make_event("test/spawn", "troll"), goblin })->emit();
	CHECK(take_heard() == "test/spawn=goblin test/spawn=troll test/spawn=goblin");
}

TEST_CASE("[NamedEvent] REQ-7: Nobody listens, or the listener was freed: nothing happens") {
	Listeners listeners;
	Object *object = memnew(Object);
	listeners.add("test/freed", Callable(object, "is_blocking_signals"));
	memdelete(object);
	MessageRecorder recorder;
	make_events({ make_event("test/nobody", 1), make_event("test/freed", 1) })->emit();
	make_events({})->emit();
	CHECK(recorder.messages.is_empty());
}

TEST_CASE("[NamedEvent] REQ-9: A listener that changes its value does not change the file") {
	Listeners listeners;
	listeners.add("test/event", callable_mp_static(&_hear));
	listeners.add("test/event", callable_mp_static(&_change_payload));
	Variant payload;
	SUBCASE("Array") {
		payload = Array({ "first", "second" });
	}
	SUBCASE("Packed array") {
		payload = PackedStringArray({ "first", "second" });
	}
	SUBCASE("Dictionary with a list inside") {
		Array loot;
		loot.push_back("sword");
		Dictionary dictionary;
		dictionary["gold"] = 5;
		dictionary["loot"] = loot;
		payload = dictionary;
	}
	const String original = payload.stringify();
	const Ref<NamedEvent> event = make_event("test/event", payload);
	event->emit();
	event->emit();
	CHECK(take_heard() == vformat("test/event=%s test/event=%s", original, original));
	CHECK(event->get_payload().stringify() == original);
}

TEST_CASE("[NamedEvent] REQ-10: An event without a name gives an error and is not sent") {
	Listeners listeners;
	const Callable all = callable_mp_static(&_hear);
	EventServer::get_singleton()->connect("event_emitted", all);
	{
		MessageRecorder recorder;
		make_event(StringName(), 1)->emit();
		REQUIRE(recorder.messages.size() == 1);
		CHECK(recorder.messages[0] == "The event name must not be empty.");
	}
	CHECK(take_heard() == "");
	EventServer::get_singleton()->disconnect("event_emitted", all);
}

TEST_CASE("[NamedEvent] REQ-20: A listener changes the list or frees the sender, the rest still goes out") {
	Listeners listeners;
	listeners.add("test/clear", callable_mp_static(&_clear_list));
	listeners.add("test/free", callable_mp_static(&_free_sender));
	listeners.add("test/who", callable_mp_static(&_hear_sender));
	const Ref<NamedEvents> events = make_events({ make_event("test/who"), make_event("test/clear"), make_event("test/free"), make_event("test/who") });
	changed_by_listener = events;
	freed_by_listener = memnew(Object);
	events->emit(freed_by_listener);
	CHECK(freed_by_listener == nullptr);
	CHECK(take_heard() == "Object nobody");
	events->emit();
	CHECK(take_heard() == "");
	changed_by_listener.unref();
}

TEST_CASE("[NamedEvent] REQ-21: A script or a signal sends the events of a file, with or without a sender") {
	Listeners listeners;
	listeners.add("test/who", callable_mp_static(&_hear_sender));
	const Ref<NamedEvents> events = make_events({ make_event("test/who") });
	Object *timer = memnew(Object);
	events->call("emit");
	CHECK(take_heard() == "nobody");
	events->call("emit", timer);
	CHECK(take_heard() == "Object");
	Ref<NamedEvent>(events->get_events()[0])->call("emit", timer);
	CHECK(take_heard() == "Object");

	timer->add_user_signal(MethodInfo("timeout"));
	timer->connect("timeout", Callable(*events, "emit"));
	timer->emit_signal("timeout");
	CHECK(take_heard() == "nobody");
	memdelete(timer);
}

TEST_CASE("[NamedEvent] A change in an event emits `changed` of its file") {
	const Ref<NamedEvent> event = make_event("test/a", 1);
	const Ref<NamedEvents> events = make_events({ event, event });
	SIGNAL_WATCH(events.ptr(), "changed");
	const Array once = { {} };
	event->set_event_name("test/b");
	SIGNAL_CHECK("changed", once);
	event->set_event_name("test/b"); // The same name again.
	SIGNAL_CHECK_FALSE("changed");
	event->set_payload(2);
	SIGNAL_CHECK("changed", once);

	events->set_events(TypedArray<NamedEvent>());
	SIGNAL_DISCARD("changed");
	event->set_payload(3); // It is not in the file any more.
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(events.ptr(), "changed");
}

#ifdef TOOLS_ENABLED
TEST_CASE("[NamedEvent] The inspector offers the names of the project's list") {
	ProjectSettings *project = ProjectSettings::get_singleton();
	const Variant old_names = project->get_setting(EventServer::SETTING_NAMES);
	const auto get_hint = []() {
		List<PropertyInfo> properties;
		make_event("test/a")->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (property.name == "event_name") {
				return vformat("%d:%s", int(property.hint), property.hint_string);
			}
		}
		return String();
	};
	Engine::get_singleton()->set_editor_hint(true);
	project->set_setting(EventServer::SETTING_NAMES, PackedStringArray());
	const String without_list = get_hint();
	project->set_setting(EventServer::SETTING_NAMES, PackedStringArray({ "dragon/appears", "", "storm/started" }));
	const String with_list = get_hint();
	project->set_setting(EventServer::SETTING_NAMES, old_names);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(without_list == vformat("%d:", int(PROPERTY_HINT_NONE)));
	CHECK(with_list == vformat("%d:dragon/appears,storm/started", int(PROPERTY_HINT_ENUM_SUGGESTION)));
}
#endif // TOOLS_ENABLED

} // namespace TestNamedEvent
