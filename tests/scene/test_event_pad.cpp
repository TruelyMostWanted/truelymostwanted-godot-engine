/**************************************************************************/
/*  test_event_pad.cpp                                                    */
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

TEST_FORCE_LINK(test_event_pad)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/input/input_event.h"
#include "core/input/shortcut.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/event_server.h"
#include "scene/gui/event_pad.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/display_server_mock.h"
#include "tests/test_utils.h"

namespace TestEventPad {

// What the listeners heard, in their order.
static PackedStringArray game_log;

static String take_log() {
	const String text = String(" ").join(game_log);
	game_log.clear();
	return text;
}

static Ref<NamedEvent> make_event(const StringName &p_name, const Variant &p_payload = Variant()) {
	Ref<NamedEvent> event;
	event.instantiate();
	event->set_event_name(p_name);
	event->set_payload(p_payload);
	return event;
}

static Ref<NamedEvent> make_say(const String &p_text) {
	return make_event("pad_test/say", p_text);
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

static void _on_say(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	game_log.push_back(p_payload);
}
static void _on_dragon(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	const Pad *pad = Object::cast_to<Pad>(p_sender);
	game_log.push_back(vformat("%s:%s:%d", p_payload, pad ? String(pad->get_name()) : String("none"), pad ? int(Math::round(pad->get_press_velocity() * 127.0f)) : -1));
}
static void _on_dragon_of_one_pad(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	game_log.push_back("one_pad");
}
static void _give_other_events(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Object::cast_to<EventPad>(p_sender)->set_events(make_events({ make_say("other") }));
}
static void _set_other_list(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Object::cast_to<EventPad>(p_sender)->get_events()->set_events(make_events({ make_say("other") })->get_events());
}
static void _clear_list(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Object::cast_to<EventPad>(p_sender)->get_events()->get_events().clear();
}
static void _remove(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Object::cast_to<Node>(p_sender)->queue_free();
}
static void _change_payload(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	Array list = p_payload;
	game_log.push_back(itos(list.size()));
	list.clear();
}
static void _on_signal(const String &p_text) {
	game_log.push_back(p_text);
}
static void _on_toggled(bool p_on) {
	game_log.push_back(p_on ? "signal_on" : "signal_off");
}

// The listeners of the game are there as long as this lives.
struct Game {
	void add(const StringName &p_event, const Callable &p_listener, Object *p_sender = nullptr) {
		EventServer::get_singleton()->add_listener(p_event, p_listener, p_sender);
	}

	Game() {
		game_log.clear();
		EventServer::get_singleton()->finish();
		add("pad_test/say", callable_mp_static(&_on_say));
		add("pad_test/dragon", callable_mp_static(&_on_dragon));
	}
	~Game() {
		EventServer::get_singleton()->finish();
	}
};

struct MessageRecorder {
	ErrorHandlerList handler;
	Vector<String> errors;
	Vector<String> warnings;

	static void _record(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType p_type) {
		const String message = String::utf8(p_message);
		MessageRecorder *self = static_cast<MessageRecorder *>(p_self);
		(p_type == ERR_HANDLER_WARNING ? self->warnings : self->errors).push_back(message.is_empty() ? String::utf8(p_error) : message);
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

static EventPad *make_pad(const Ref<NamedEvents> &p_events, const Ref<NamedEvents> &p_events_when_off = Ref<NamedEvents>(), bool p_toggle = false, const Ref<ButtonGroup> &p_group = Ref<ButtonGroup>()) {
	EventPad *pad = memnew(EventPad);
	pad->set_size(Size2(100, 100));
	pad->set_events(p_events);
	pad->set_events_when_off(p_events_when_off);
	pad->set_toggle_mode(p_toggle);
	pad->set_button_group(p_group);
	SceneTree::get_singleton()->get_root()->add_child(pad);
	return pad;
}

static void send_midi(int p_pitch, int p_velocity) {
	Ref<InputEventMIDI> midi;
	midi.instantiate();
	midi->set_message(MIDIMessage::NOTE_ON);
	midi->set_pitch(p_pitch);
	midi->set_velocity(p_velocity);
	SceneTree::get_singleton()->get_root()->push_input(midi);
}

TEST_CASE("[SceneTree][EventPad] REQ-1: A press sends the events, a new pad has none") {
	Game game;
	EventPad *pad = make_pad(Ref<NamedEvents>());
	CHECK(Object::cast_to<Pad>(pad) != nullptr);
	CHECK(ClassDB::can_instantiate("EventPad"));
	CHECK(Ref<NamedEvents>(pad->get("events")).is_null());
	CHECK(Ref<NamedEvents>(pad->get("events_when_off")).is_null());
	{
		MessageRecorder messages;
		pad->press();
		pad->set_events(make_events({}));
		pad->press();
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.is_empty());
	}
	CHECK(take_log() == "");

	pad->set("events", make_events({ make_say("dragon") }));
	pad->press();
	CHECK(take_log() == "dragon");
	pad->press();
	CHECK(take_log() == "dragon");
	memdelete(pad);
}

TEST_CASE("[SceneTree][EventPad] REQ-2: Pads share a file, a change counts from the next press on") {
	Game game;
	const String path = TestUtils::get_temp_path("event_pad_dragon.tres");
	REQUIRE(ResourceSaver::save(make_events({ make_event("pad_test/dragon", 2), make_say("A dragon appears!") }), path) == OK);
	const Ref<NamedEvents> file = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(file.is_valid());
	REQUIRE(file->get_events().size() == 2);

	EventPad *first = make_pad(file);
	EventPad *second = make_pad(file);
	first->set_name("First");
	second->set_name("Second");
	first->press();
	second->press();
	CHECK(take_log() == "2:First:127 A dragon appears! 2:Second:127 A dragon appears!");

	file->set_events(make_events({ make_say("storm") })->get_events());
	first->press();
	second->press();
	CHECK(take_log() == "storm storm");
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][EventPad] REQ-3, REQ-4, REQ-5, REQ-10: Every event has its own value, one that fails does not stop the others") {
	Game game;
	Node *arena = memnew(Node);
	game.add("pad_test/wrong", Callable(arena, "set_process_priority")); // Takes one value.
	EventPad *pad = make_pad(make_events({ make_say("a"), Ref<NamedEvent>(), make_say("b"), make_event(StringName()), make_event("pad_test/wrong"), make_say("c") }));
	{
		MessageRecorder messages;
		pad->press();
#ifdef DEBUG_ENABLED
		// Only a debug build checks the number of the values of an engine method.
		REQUIRE(messages.errors.size() == 2);
		CHECK(messages.errors[1].contains("pad_test/wrong"));
		CHECK(messages.errors[1].contains("set_process_priority"));
#else
		REQUIRE(messages.errors.size() == 1);
#endif // DEBUG_ENABLED
		CHECK(messages.errors[0] == "The event name must not be empty.");
		pad->press();
#ifdef DEBUG_ENABLED
		CHECK(messages.errors.size() == 4);
#else
		CHECK(messages.errors.size() == 2);
#endif // DEBUG_ENABLED
		CHECK(messages.warnings.is_empty());
	}
	CHECK(take_log() == "a b c a b c");
	memdelete(pad);
	memdelete(arena);
}

TEST_CASE("[SceneTree][EventPad] REQ-6: A listener learns which pad it was and how hard it was hit, and can hear one pad only") {
	Game game;
	const Ref<NamedEvents> dragon = make_events({ make_event("pad_test/dragon", 2) });
	EventPad *pad = make_pad(dragon);
	EventPad *other = make_pad(dragon);
	pad->set_name("Dragon");
	other->set_name("Other");
	pad->set_midi_note(36);
	send_midi(36, 64);
	CHECK(take_log() == "2:Dragon:64");
	pad->press();
	CHECK(take_log() == "2:Dragon:127");

	game.add("pad_test/dragon", callable_mp_static(&_on_dragon_of_one_pad), pad);
	pad->press();
	CHECK(take_log() == "2:Dragon:127 one_pad");
	other->press();
	CHECK(take_log() == "2:Other:127");
	memdelete(pad);
	memdelete(other);
}

TEST_CASE("[SceneTree][EventPad] REQ-7: Nobody listens, or the listener was freed: nothing happens") {
	Game game;
	Node *arena = memnew(Node);
	game.add("pad_test/freed", Callable(arena, "set_process_priority"));
	memdelete(arena);
	EventPad *pad = make_pad(make_events({ make_event("pad_test/nobody"), make_event("pad_test/freed"), make_say("next") }));
	{
		MessageRecorder messages;
		pad->press();
		pad->press();
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.is_empty());
	}
	CHECK(take_log() == "next next");
	memdelete(pad);
}

TEST_CASE("[SceneTree][EventPad] REQ-9: Every press sends the value of the file") {
	Game game;
	game.add("pad_test/list", callable_mp_static(&_change_payload));
	EventPad *pad = make_pad(make_events({ make_event("pad_test/list", Array({ 1, 2, 3 })) }));
	pad->press();
	pad->press();
	CHECK(take_log() == "3 3");
	memdelete(pad);
}

TEST_CASE("[SceneTree][EventPad] REQ-11: On sends the events, off sends others, before the signals") {
	Game game;
	EventPad *storm = make_pad(make_events({ make_say("on") }), make_events({ make_say("off") }), true);
	storm->connect(SceneStringName(toggled), callable_mp_static(&_on_toggled));
	storm->connect(SceneStringName(pressed), callable_mp_static(&_on_signal).bind("signal"));

	storm->press();
	CHECK(storm->is_pressed());
	CHECK(take_log() == "on signal_on signal");
	storm->press();
	CHECK_FALSE(storm->is_pressed());
	CHECK(take_log() == "off signal_off signal");

	storm->set_events_when_off(Ref<NamedEvents>());
	storm->press();
	storm->press();
	CHECK(take_log() == "on signal_on signal signal_off signal");

	// Without toggle_mode only `events` go out.
	storm->set_toggle_mode(false);
	storm->set_events_when_off(make_events({ make_say("off") }));
	storm->press();
	storm->press();
	CHECK(take_log() == "on signal on signal");
	memdelete(storm);
}

TEST_CASE("[SceneTree][EventPad] REQ-12, REQ-13: In a group the old pad goes off first, a lit one sends nothing") {
	Game game;
	Ref<ButtonGroup> music;
	music.instantiate();
	EventPad *calm = make_pad(make_events({ make_say("calm_on") }), make_events({ make_say("calm_off") }), true, music);
	EventPad *battle = make_pad(make_events({ make_say("battle_on") }), make_events({ make_say("battle_off") }), true, music);

	calm->press();
	CHECK(take_log() == "calm_on");
	battle->press();
	CHECK(take_log() == "calm_off battle_on");
	CHECK_FALSE(calm->is_pressed());

	battle->press();
	battle->set_pressed(true);
	CHECK(battle->is_pressed());
	CHECK(take_log() == "");

	calm->set_pressed(true);
	CHECK(take_log() == "battle_off calm_on");

	music->set_allow_unpress(true);
	calm->press();
	CHECK_FALSE(calm->is_pressed());
	CHECK(take_log() == "calm_off");
	memdelete(calm);
	memdelete(battle);
}

TEST_CASE("[SceneTree][EventPad] REQ-14: A pad that is lit at the start or leaves the scene sends nothing") {
	Game game;
	EventPad *calm = memnew(EventPad);
	calm->set_events(make_events({ make_say("on") }));
	calm->set_events_when_off(make_events({ make_say("off") }));
	calm->set_toggle_mode(true);
	calm->set_pressed(true);
	SceneTree::get_singleton()->get_root()->add_child(calm);
	SceneTree::get_singleton()->process(0.01);
	CHECK(calm->is_pressed());
	CHECK(take_log() == "");

	SceneTree::get_singleton()->get_root()->remove_child(calm);
	CHECK(calm->is_pressed());
	calm->press();
	calm->press();
	CHECK(take_log() == "");

	SceneTree::get_singleton()->get_root()->add_child(calm);
	CHECK(take_log() == "");
	calm->press();
	CHECK(take_log() == "off");
	memdelete(calm);
	CHECK(take_log() == "");
}

TEST_CASE("[SceneTree][EventPad] REQ-15: A script presses and switches, also without sending anything") {
	Game game;
	EventPad *storm = make_pad(make_events({ make_say("on") }), make_events({ make_say("off") }), true);
	storm->call("press");
	CHECK(take_log() == "on");
	storm->set("button_pressed", false);
	CHECK(take_log() == "off");
	storm->set("button_pressed", true);
	CHECK(take_log() == "on");

	storm->set_pressed_no_signal(false);
	CHECK_FALSE(storm->is_pressed());
	storm->set_pressed_no_signal(true);
	CHECK(storm->is_pressed());
	CHECK(take_log() == "");
	storm->press();
	CHECK(take_log() == "off");

	storm->set_disabled(true);
	storm->press();
	CHECK(take_log() == "");
	memdelete(storm);
}

TEST_CASE("[SceneTree][EventPad] REQ-16: Mouse, finger, key, gamepad, MIDI and a settings file send the events once") {
	Game game;
	Window *root = SceneTree::get_singleton()->get_root();
	EventPad *pad = make_pad(make_events({ make_say("wave") }));

	SUBCASE("Mouse") {
		SEND_GUI_MOUSE_MOTION_EVENT(Point2(50, 50), MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		CHECK(take_log() == "wave");
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2(500, 500), MouseButtonMask::NONE, Key::NONE);
	}
	SUBCASE("Finger") {
		Ref<InputEventScreenTouch> touch;
		touch.instantiate();
		touch->set_position(Point2(50, 50));
		touch->set_pressed(true);
		root->push_input(touch);
		CHECK(take_log() == "wave");
		touch = touch->duplicate();
		touch->set_pressed(false);
		root->push_input(touch);
	}
	SUBCASE("Key and gamepad, set on the pad or in the file") {
		Ref<InputEventKey> key;
		key.instantiate();
		key->set_physical_keycode(Key::K);
		Ref<InputEventJoypadButton> button;
		button.instantiate();
		button->set_button_index(JoyButton::X);
		Array events;
		events.push_back(key);
		events.push_back(button);
		Ref<Shortcut> shortcut;
		shortcut.instantiate();
		shortcut->set_events(events);
		SUBCASE("Pad") {
			pad->set_shortcut(shortcut);
		}
		SUBCASE("File") {
			Ref<PadConfig> config;
			config.instantiate();
			config->set_shortcut(shortcut);
			config->set_color(Color(1, 0, 0));
			pad->set_pad_config(config);
		}

		Ref<InputEventKey> key_press = key->duplicate();
		key_press->set_pressed(true);
		root->push_input(key_press);
		CHECK(take_log() == "wave");
		root->push_input(Ref<InputEvent>(key->duplicate()));

		Ref<InputEventJoypadButton> button_press = button->duplicate();
		button_press->set_pressed(true);
		root->push_input(button_press);
		CHECK(take_log() == "wave");
		root->push_input(Ref<InputEvent>(button->duplicate()));
	}
	SUBCASE("MIDI") {
		pad->set_midi_note(36);
		send_midi(36, 100);
		CHECK(take_log() == "wave");
		send_midi(37, 100);
	}
	CHECK(take_log() == ""); // Not at the release.
	memdelete(pad);
}

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][EventPad] REQ-17: In the editor no pad sends anything") {
	Game game;
	Engine::get_singleton()->set_editor_hint(true);
	EventPad *dragon = make_pad(make_events({ make_say("dragon") }));
	EventPad *storm = make_pad(make_events({ make_say("on") }), make_events({ make_say("off") }), true);
	dragon->press();
	storm->press();
	storm->press();
	memdelete(dragon);
	memdelete(storm);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(take_log() == "");
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][EventPad] REQ-18: The editor warns about events that are missing, wrong or never sent") {
	ProjectSettings *project = ProjectSettings::get_singleton();
	const Variant old_names = project->get_setting(EventServer::SETTING_NAMES);
	project->set_setting(EventServer::SETTING_NAMES, PackedStringArray());

	EventPad *pad = memnew(EventPad);
	PackedStringArray warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "No events are set: pressing this pad does nothing. Add a NamedEvent to \"events\".");
	pad->set_events(make_events({}));
	CHECK(pad->get_configuration_warnings().size() == 1);

	pad->set_events(make_events({ make_event(StringName()), Ref<NamedEvent>() }));
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "An event has no name. Set \"event_name\".");

	pad->set_events(make_events({ make_event("dragon/appear") }));
	CHECK(pad->get_configuration_warnings().is_empty()); // The project has no list.

	project->set_setting(EventServer::SETTING_NAMES, PackedStringArray({ "dragon/appears" }));
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "The event name \"dragon/appear\" is not declared in the project setting \"application/events/declared_names\".");

	// The same mistake for on and off is one warning.
	pad->set_toggle_mode(true);
	pad->set_events_when_off(make_events({ make_event("dragon/appear") }));
	CHECK(pad->get_configuration_warnings().size() == 1);
	pad->set_events(make_events({ make_event("dragon/appears") }));
	CHECK(pad->get_configuration_warnings().size() == 1);
	pad->set_events_when_off(pad->get_events());
	CHECK(pad->get_configuration_warnings().is_empty());

	pad->set_events(Ref<NamedEvents>()); // Going off still sends something.
	CHECK(pad->get_configuration_warnings().is_empty());
	pad->set_events(pad->get_events_when_off());

	pad->set_toggle_mode(false);
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "\"events_when_off\" is never sent. Turn on \"toggle_mode\".");

	project->set_setting(EventServer::SETTING_NAMES, old_names);
	memdelete(pad);
}

TEST_CASE("[SceneTree][EventPad] Both properties can have the same file, the pad lets go of an old one") {
	Game game;
	const Ref<NamedEvents> file = make_events({ make_say("both") });
	EventPad *pad;
	{
		MessageRecorder messages;
		pad = make_pad(file, file, true);
		pad->press();
		pad->press();
		CHECK(take_log() == "both both");

		pad->set_events(Ref<NamedEvents>());
		CHECK(file->has_connections("changed"));
		pad->set_events_when_off(Ref<NamedEvents>());
		CHECK_FALSE(file->has_connections("changed"));
		CHECK(messages.errors.is_empty());
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][EventPad] REQ-20: A listener changes the events or removes the pad, the rest of them still go out") {
	Game game;
	game.add("pad_test/give_other_events", callable_mp_static(&_give_other_events));
	game.add("pad_test/set_other_list", callable_mp_static(&_set_other_list));
	game.add("pad_test/clear_list", callable_mp_static(&_clear_list));
	game.add("pad_test/remove", callable_mp_static(&_remove));

	String change;
	String next_press;
	SUBCASE("Another file") {
		change = "pad_test/give_other_events";
		next_press = "other";
	}
	SUBCASE("Another list in the file") {
		change = "pad_test/set_other_list";
		next_press = "other";
	}
	SUBCASE("The list is cleared") {
		change = "pad_test/clear_list";
	}
	SUBCASE("The pad is removed") {
		change = "pad_test/remove";
	}

	EventPad *pad = make_pad(make_events({ make_say("a"), make_event(change), make_say("b"), make_say("c") }));
	const ObjectID id = pad->get_instance_id();
	pad->press();
	CHECK(take_log() == "a b c");
	if (change == "pad_test/remove") {
		SceneTree::get_singleton()->process(0.01);
		CHECK(ObjectDB::get_instance(id) == nullptr);
	} else {
		pad->press();
		CHECK(take_log() == next_press);
		memdelete(pad);
	}
}

TEST_CASE("[SceneTree][EventPad] REQ-21: A signal of a pad sends the events of another sender") {
	Game game;
	Pad *pad = memnew(Pad);
	EventPad *boss = memnew(EventPad);
	boss->set_name("Boss");
	SceneTree::get_singleton()->get_root()->add_child(pad);
	const Ref<NamedEvents> dragon = make_events({ make_event("pad_test/dragon", 1) });
	pad->connect(SceneStringName(pressed), Callable(*dragon, "emit").bind(boss));
	pad->press();
	CHECK(take_log() == "1:Boss:127");
	memdelete(pad);
	memdelete(boss);
}

} // namespace TestEventPad
