/**************************************************************************/
/*  test_callable_pad.cpp                                                 */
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

TEST_FORCE_LINK(test_callable_pad)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/input/input_event.h"
#include "core/input/shortcut.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"
#include "core/templates/pair.h"
#include "scene/gui/callable_button.h"
#include "scene/gui/callable_pad.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/display_server_mock.h"

namespace TestCallablePad {

// What the functions of the game did, in their order.
static PackedStringArray game_log;

static String take_log() {
	const String text = String(" ").join(game_log);
	game_log.clear();
	return text;
}

static Ref<NamedCall> make_call(const StringName &p_name, const Variant &p_argument = Variant(), bool p_append_source = false) {
	Ref<NamedCall> call;
	call.instantiate();
	call->set_call_name(p_name);
	if (p_argument.get_type() != Variant::NIL) {
		Array arguments;
		arguments.push_back(p_argument);
		call->set_arguments(arguments);
	}
	call->set_append_source(p_append_source);
	return call;
}

static Ref<NamedCall> make_say(const String &p_text) {
	return make_call("pad_test/say", p_text);
}

static Ref<NamedCalls> make_calls(const Vector<Ref<NamedCall>> &p_calls) {
	TypedArray<NamedCall> list;
	for (const Ref<NamedCall> &call : p_calls) {
		list.push_back(call);
	}
	Ref<NamedCalls> calls;
	calls.instantiate();
	calls->set_calls(list);
	return calls;
}

static void _say(const String &p_text) {
	game_log.push_back(p_text);
}
static void _wave(int p_enemies, Object *p_source) {
	const Pad *pad = Object::cast_to<Pad>(p_source);
	game_log.push_back(vformat("%d:%s:%d", p_enemies, pad ? String(pad->get_name()) : String("none"), pad ? int(Math::round(pad->get_press_velocity() * 127.0f)) : -1));
}
static void _give_other_calls(Object *p_source) {
	Object::cast_to<CallablePad>(p_source)->set_calls(make_calls({ make_say("other") }));
}
static void _set_other_list(Object *p_source) {
	Object::cast_to<CallablePad>(p_source)->get_calls()->set_calls(make_calls({ make_say("other") })->get_calls());
}
static void _clear_list(Object *p_source) {
	Object::cast_to<CallablePad>(p_source)->get_calls()->get_calls().clear();
}
static void _remove(Object *p_source) {
	Object::cast_to<Node>(p_source)->queue_free();
}
static void _on_toggled(bool p_on) {
	game_log.push_back(p_on ? "signal_on" : "signal_off");
}

// The functions of the game have their names as long as this lives.
struct Game {
	Vector<Pair<StringName, int64_t>> entries;

	void add(const StringName &p_name, const Callable &p_callable) {
		entries.push_back({ p_name, CallableServer::get_singleton()->register_callable(p_name, p_callable) });
	}

	Game() {
		game_log.clear();
		add("pad_test/say", callable_mp_static(&_say));
		add("pad_test/wave", callable_mp_static(&_wave));
	}
	~Game() {
		for (const Pair<StringName, int64_t> &entry : entries) {
			CallableServer::get_singleton()->unregister_callable(entry.first, entry.second);
		}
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

static CallablePad *make_pad(const Ref<NamedCalls> &p_calls, const Ref<NamedCalls> &p_calls_when_off = Ref<NamedCalls>(), bool p_toggle = false, const Ref<ButtonGroup> &p_group = Ref<ButtonGroup>()) {
	CallablePad *pad = memnew(CallablePad);
	pad->set_size(Size2(100, 100));
	pad->set_calls(p_calls);
	pad->set_calls_when_off(p_calls_when_off);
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

TEST_CASE("[SceneTree][CallablePad] REQ-1: A press calls the function, a new pad has no calls") {
	Game game;
	CallablePad *pad = make_pad(Ref<NamedCalls>());
	CHECK(Object::cast_to<Pad>(pad) != nullptr);
	CHECK(ClassDB::can_instantiate("CallablePad"));
	for (const StringName &property : { StringName("calls"), StringName("calls_when_off") }) {
		bool valid = false;
		const Variant value = pad->get(property, &valid);
		CHECK(valid);
		CHECK(value.is_null()); // An empty `Ref` is a null object, not `Variant()`.
	}
	{
		MessageRecorder messages;
		pad->press();
		pad->set_calls(make_calls({}));
		pad->press();
		CHECK(messages.errors.is_empty());
		CHECK(messages.warnings.is_empty());
	}
	CHECK(take_log() == "");

	pad->set("calls", make_calls({ make_say("wave") }));
	pad->press();
	CHECK(take_log() == "wave");
	pad->press();
	CHECK(take_log() == "wave");
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] REQ-2: Pads and buttons share a file, a change counts from the next press on") {
	Game game;
	const Ref<NamedCalls> file = make_calls({ make_say("wave") });
	CallablePad *first = make_pad(file);
	CallablePad *second = make_pad(file);
	CallableButton *button = memnew(CallableButton);
	button->set_calls(file);
	SceneTree::get_singleton()->get_root()->add_child(button);

	first->press();
	second->press();
	button->press();
	CHECK(take_log() == "wave wave wave");

	file->set_calls(make_calls({ make_say("storm") })->get_calls());
	first->press();
	second->press();
	CHECK(take_log() == "storm storm");
	memdelete(first);
	memdelete(second);
	memdelete(button);
}

TEST_CASE("[SceneTree][CallablePad] REQ-3, REQ-4: Every call has its own values, one that fails does not stop the others") {
	Game game;
	CallablePad *pad = make_pad(make_calls({ make_say("a"), Ref<NamedCall>(), make_say("b"), make_call(StringName()), make_call("pad_test/nobody"), make_say("c") }));
	{
		MessageRecorder messages;
		pad->press();
		CHECK(messages.errors.size() == 1); // The call without a name.
		CHECK(messages.warnings.size() == 1); // The name without a function.
		pad->press();
		CHECK(messages.errors.size() == 2);
	}
	CHECK(take_log() == "a b c a b c");
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] REQ-5: The function gets the pad and how hard it was hit") {
	Game game;
	CallablePad *pad = make_pad(make_calls({ make_call("pad_test/wave", 2, true) }));
	pad->set_name("NextWave");
	pad->set_midi_note(36);
	send_midi(36, 64);
	CHECK(take_log() == "2:NextWave:64");
	pad->press();
	CHECK(take_log() == "2:NextWave:127");
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] REQ-6, REQ-7: A missing function gives one warning and works as soon as it is there") {
	Game game;
	CallablePad *pad = make_pad(make_calls({ make_call("pad_test/later", "later"), make_say("next") }));
	{
		MessageRecorder messages;
		pad->press();
		pad->press();
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0].contains("pad_test/later"));
		CHECK(messages.errors.is_empty());
	}
	CHECK(take_log() == "next next");

	game.add("pad_test/later", callable_mp_static(&_say));
	pad->press();
	CHECK(take_log() == "later next");

	// The same if the object of the function is gone.
	Node *arena = memnew(Node);
	game.add("pad_test/arena", Callable(arena, "is_inside_tree"));
	pad->set_calls(make_calls({ make_call("pad_test/arena"), make_say("next") }));
	{
		MessageRecorder messages;
		pad->press();
		CHECK(messages.warnings.is_empty());
		memdelete(arena);
		pad->press();
		pad->press();
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0].contains("pad_test/arena"));
		CHECK(messages.errors.is_empty());
	}
	CHECK(take_log() == "next next next");
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] REQ-8: Wrong values give an error on each press, with the function and the reason") {
	Game game;
	Node *arena = memnew(Node);
	game.add("pad_test/priority", Callable(arena, "set_process_priority"));
	const Ref<NamedCall> too_many = make_call("pad_test/priority", 1);
	Array two_values;
	two_values.push_back(1);
	two_values.push_back(2);
	too_many->set_arguments(two_values);

	CallablePad *pad = make_pad(make_calls({ make_call("pad_test/priority"), too_many, make_say("next") }));
#ifdef DEBUG_ENABLED
	// Only a debug build checks the number and the types of the values of an engine method.
	{
		MessageRecorder messages;
		pad->press();
		REQUIRE(messages.errors.size() == 2);
		CHECK(messages.errors[0].contains("set_process_priority"));
		CHECK(messages.errors[0].contains("expected 1 argument(s), but called with 0"));
		CHECK(messages.errors[1].contains("expected 1 argument(s), but called with 2"));
		pad->press();
		CHECK(messages.errors.size() == 4);
	}
	CHECK(take_log() == "next next");

	pad->set_calls(make_calls({ make_call("pad_test/priority", "high"), make_say("next") }));
	{
		MessageRecorder messages;
		pad->press();
		REQUIRE(messages.errors.size() == 1);
		CHECK(messages.errors[0].contains("Cannot convert argument 1 from String to int"));
	}
	CHECK(take_log() == "next");
#endif // DEBUG_ENABLED
	memdelete(pad);
	memdelete(arena);
}

TEST_CASE("[SceneTree][CallablePad] REQ-9: On runs the calls, off runs others, before the signals") {
	Game game;
	CallablePad *fog = make_pad(make_calls({ make_say("on") }), make_calls({ make_say("off") }), true);
	fog->connect(SceneStringName(toggled), callable_mp_static(&_on_toggled));
	fog->connect(SceneStringName(pressed), callable_mp_static(&_say).bind("signal"));

	fog->press();
	CHECK(fog->is_pressed());
	CHECK(take_log() == "on signal_on signal");
	fog->press();
	CHECK_FALSE(fog->is_pressed());
	CHECK(take_log() == "off signal_off signal");

	fog->set_calls_when_off(Ref<NamedCalls>());
	fog->press();
	fog->press();
	CHECK(take_log() == "on signal_on signal signal_off signal");

	// Without toggle_mode only `calls` run.
	fog->set_toggle_mode(false);
	fog->set_calls_when_off(make_calls({ make_say("off") }));
	fog->press();
	fog->press();
	CHECK(take_log() == "on signal on signal");
	memdelete(fog);
}

TEST_CASE("[SceneTree][CallablePad] REQ-10, REQ-11: In a group the old pad goes off first, a lit one calls nothing") {
	Game game;
	Ref<ButtonGroup> weather;
	weather.instantiate();
	CallablePad *sun = make_pad(make_calls({ make_say("sun_on") }), make_calls({ make_say("sun_off") }), true, weather);
	CallablePad *rain = make_pad(make_calls({ make_say("rain_on") }), make_calls({ make_say("rain_off") }), true, weather);

	sun->press();
	CHECK(take_log() == "sun_on");
	rain->press();
	CHECK(take_log() == "sun_off rain_on");
	CHECK_FALSE(sun->is_pressed());

	rain->press();
	rain->set_pressed(true);
	CHECK(rain->is_pressed());
	CHECK(take_log() == "");

	sun->set_pressed(true);
	CHECK(take_log() == "rain_off sun_on");

	weather->set_allow_unpress(true);
	sun->press();
	CHECK_FALSE(sun->is_pressed());
	CHECK(take_log() == "sun_off");
	memdelete(sun);
	memdelete(rain);
}

TEST_CASE("[SceneTree][CallablePad] REQ-12: A pad that is lit at the start or leaves the scene calls nothing") {
	Game game;
	CallablePad *sun = memnew(CallablePad);
	sun->set_calls(make_calls({ make_say("on") }));
	sun->set_calls_when_off(make_calls({ make_say("off") }));
	sun->set_toggle_mode(true);
	sun->set_pressed(true);
	SceneTree::get_singleton()->get_root()->add_child(sun);
	SceneTree::get_singleton()->process(0.01);
	CHECK(sun->is_pressed());
	CHECK(take_log() == "");

	SceneTree::get_singleton()->get_root()->remove_child(sun);
	CHECK(sun->is_pressed());
	sun->press();
	sun->press();
	CHECK(take_log() == "");

	SceneTree::get_singleton()->get_root()->add_child(sun);
	CHECK(take_log() == "");
	sun->press();
	CHECK(take_log() == "off");
	memdelete(sun);
	CHECK(take_log() == "");
}

TEST_CASE("[SceneTree][CallablePad] REQ-13: A script presses and switches, also without calling anything") {
	Game game;
	CallablePad *fog = make_pad(make_calls({ make_say("on") }), make_calls({ make_say("off") }), true);
	fog->call("press");
	CHECK(take_log() == "on");
	fog->set("button_pressed", false);
	CHECK(take_log() == "off");
	fog->set("button_pressed", true);
	CHECK(take_log() == "on");

	fog->set_pressed_no_signal(false);
	CHECK_FALSE(fog->is_pressed());
	fog->set_pressed_no_signal(true);
	CHECK(fog->is_pressed());
	CHECK(take_log() == "");
	fog->press();
	CHECK(take_log() == "off");

	fog->set_disabled(true);
	fog->press();
	CHECK(take_log() == "");
	memdelete(fog);
}

TEST_CASE("[SceneTree][CallablePad] REQ-14: Mouse, finger, key, gamepad, MIDI and a settings file call the function once") {
	Game game;
	Window *root = SceneTree::get_singleton()->get_root();
	CallablePad *pad = make_pad(make_calls({ make_say("wave") }));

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
TEST_CASE("[SceneTree][CallablePad] REQ-15: In the editor no pad calls anything") {
	Game game;
	Engine::get_singleton()->set_editor_hint(true);
	CallablePad *wave = make_pad(make_calls({ make_say("wave") }));
	CallablePad *fog = make_pad(make_calls({ make_say("on") }), make_calls({ make_say("off") }), true);
	wave->press();
	fog->press();
	fog->press();
	memdelete(wave);
	memdelete(fog);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(take_log() == "");
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][CallablePad] REQ-16: The editor warns about calls that are missing, wrong or never run") {
	ProjectSettings *project = ProjectSettings::get_singleton();
	const Variant old_names = project->get_setting(CallableServer::SETTING_NAMES);
	project->set_setting(CallableServer::SETTING_NAMES, PackedStringArray());

	CallablePad *pad = memnew(CallablePad);
	PackedStringArray warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "No calls are set: pressing this pad does nothing. Add a NamedCall to \"calls\".");
	pad->set_calls(make_calls({}));
	CHECK(pad->get_configuration_warnings().size() == 1);

	pad->set_calls(make_calls({ make_call(StringName()) }));
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].begins_with("A call has no name."));

	const Ref<NamedCalls> gold = make_calls({ make_call("shop/ad_gold") });
	pad->set_calls(gold);
	CHECK(pad->get_configuration_warnings().is_empty()); // The project has no list.

	project->set_setting(CallableServer::SETTING_NAMES, PackedStringArray({ "shop/add_gold" }));
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].contains("\"shop/ad_gold\" is not declared"));

	// The same mistake for on and off is one warning.
	pad->set_toggle_mode(true);
	pad->set_calls_when_off(make_calls({ make_call("shop/ad_gold") }));
	CHECK(pad->get_configuration_warnings().size() == 1);
	pad->set_calls(make_calls({ make_call("shop/add_gold") }));
	CHECK(pad->get_configuration_warnings().size() == 1);
	pad->set_calls_when_off(pad->get_calls());
	CHECK(pad->get_configuration_warnings().is_empty());

	pad->set_calls(Ref<NamedCalls>()); // Going off still does something.
	CHECK(pad->get_configuration_warnings().is_empty());
	pad->set_calls(pad->get_calls_when_off());

	pad->set_toggle_mode(false);
	warnings = pad->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "\"calls_when_off\" never runs. Turn on \"toggle_mode\".");

	project->set_setting(CallableServer::SETTING_NAMES, old_names);
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] Both properties can have the same file, the pad lets go of an old one") {
	Game game;
	const Ref<NamedCalls> file = make_calls({ make_say("both") });
	CallablePad *pad;
	{
		MessageRecorder messages;
		pad = make_pad(file, file, true);
		pad->press();
		pad->press();
		CHECK(take_log() == "both both");

		pad->set_calls(Ref<NamedCalls>());
		CHECK(file->has_connections("changed"));
		pad->set_calls_when_off(Ref<NamedCalls>());
		CHECK_FALSE(file->has_connections("changed"));
		CHECK(messages.errors.is_empty());
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][CallablePad] REQ-18: A function changes the calls or removes the pad, the rest of the calls still run") {
	Game game;
	game.add("pad_test/give_other_calls", callable_mp_static(&_give_other_calls));
	game.add("pad_test/set_other_list", callable_mp_static(&_set_other_list));
	game.add("pad_test/clear_list", callable_mp_static(&_clear_list));
	game.add("pad_test/remove", callable_mp_static(&_remove));

	String change;
	String next_press;
	SUBCASE("Another file") {
		change = "pad_test/give_other_calls";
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

	CallablePad *pad = make_pad(make_calls({ make_say("a"), make_call(change, Variant(), true), make_say("b"), make_say("c") }));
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

} // namespace TestCallablePad
