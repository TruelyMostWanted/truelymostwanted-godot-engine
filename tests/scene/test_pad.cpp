/**************************************************************************/
/*  test_pad.cpp                                                          */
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

TEST_FORCE_LINK(test_pad)

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/input/input_event.h"
#include "core/input/shortcut.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation.h"
#include "core/string/translation_domain.h"
#include "core/string/translation_server.h"
#include "scene/gui/label.h"
#include "scene/gui/pad.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/scene_string_names.h"
#include "tests/display_server_mock.h"

namespace TestPad {

// Every `pressed`, `toggled` and group signal of the pads under test, with the strength at that moment.
struct Hit {
	String signal;
	Object *pad = nullptr;
	float velocity = 0.0f;
};
static Vector<Hit> hits;

static void _record(const String &p_signal, Object *p_pad) {
	hits.push_back({ p_signal, p_pad, Object::cast_to<Pad>(p_pad)->get_press_velocity() });
}
static void _on_pressed(Object *p_pad) {
	_record("pressed", p_pad);
}
static void _on_toggled(bool p_on, Object *p_pad) {
	_record(p_on ? "on" : "off", p_pad);
}
static void _on_group_pressed(Object *p_pad) {
	_record("group", p_pad);
}
static void _press_again(Object *p_pad) {
	if (hits.size() == 1) {
		Object::cast_to<Pad>(p_pad)->press();
	}
}

template <typename T = Pad>
static T *make_pad(const Point2 &p_position = Point2()) {
	T *pad = memnew(T);
	pad->set_position(p_position);
	pad->set_size(Size2(100, 100));
	SceneTree::get_singleton()->get_root()->add_child(pad);
	pad->connect(SceneStringName(pressed), callable_mp_static(&_on_pressed).bind(pad));
	pad->connect(SceneStringName(toggled), callable_mp_static(&_on_toggled).bind(pad));
	hits.clear();
	return pad;
}

static void send_midi(int p_pitch, int p_velocity, int p_channel = 0, MIDIMessage p_message = MIDIMessage::NOTE_ON) {
	Ref<InputEventMIDI> midi;
	midi.instantiate();
	midi->set_message(p_message);
	midi->set_pitch(p_pitch);
	midi->set_velocity(p_velocity);
	midi->set_channel(p_channel);
	SceneTree::get_singleton()->get_root()->push_input(midi);
}

static void send_touch(const Point2 &p_position, int p_index, bool p_pressed) {
	Ref<InputEventScreenTouch> touch;
	touch.instantiate();
	touch->set_position(p_position);
	touch->set_index(p_index);
	touch->set_pressed(p_pressed);
	SceneTree::get_singleton()->get_root()->push_input(touch);
}

static void send_key(Key p_key, bool p_pressed, bool p_echo = false) {
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_physical_keycode(p_key);
	key->set_pressed(p_pressed);
	key->set_echo(p_echo);
	SceneTree::get_singleton()->get_root()->push_input(key);
}

static void send_joypad_button(JoyButton p_button, bool p_pressed) {
	Ref<InputEventJoypadButton> button;
	button.instantiate();
	button->set_button_index(p_button);
	button->set_pressed(p_pressed);
	SceneTree::get_singleton()->get_root()->push_input(button);
}

// Key K and the gamepad button X.
static Ref<Shortcut> make_shortcut() {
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
	return shortcut;
}

struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void _record_error(void *p_self, const char *, const char *, int, const char *, const char *p_message, bool, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_ERROR) {
			static_cast<ErrorRecorder *>(p_self)->messages.push_back(String::utf8(p_message));
		}
	}

	ErrorRecorder() {
		handler.errfunc = _record_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[SceneTree][Pad] REQ-10: A new pad is a button with the documented defaults") {
	Pad *pad = memnew(Pad);
	CHECK(Object::cast_to<Button>(pad) != nullptr);
	CHECK(ClassDB::can_instantiate("Pad"));
	CHECK(pad->get("action_mode") == Variant(int(BaseButton::ACTION_MODE_BUTTON_PRESS)));
	CHECK(pad->get("color") == Variant(Color(0.45, 0.45, 0.5, 1)));
	CHECK(pad->get("midi_note") == Variant(-1));
	CHECK(pad->get("midi_channel") == Variant(-1));
	CHECK(double(pad->call("get_press_velocity")) == doctest::Approx(1.0));
	CHECK(ClassDB::get_integer_constant("Pad", "MIDI_CHANNEL_ANY") == -1);
	CHECK(ClassDB::get_integer_constant("Pad", "MIDI_NOTE_NONE") == -1);

	pad->set("color", Color(1, 0.39, 0.28, 0.5));
	CHECK(pad->get_color() == Color(1, 0.39, 0.28, 0.5));
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-1: The mouse presses a pad on press, not on release") {
	Pad *pad = make_pad();
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(50, 50), MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
	CHECK(hits.size() == 1);
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	CHECK(hits.size() == 1);
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(500, 500), MouseButtonMask::NONE, Key::NONE);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-2: Two fingers press two pads at the same time") {
	Pad *kick = make_pad();
	Pad *snare = make_pad(Point2(200, 0));

	send_touch(Point2(50, 50), 0, true);
	send_touch(Point2(250, 50), 1, true);
	REQUIRE(hits.size() == 2);
	CHECK(hits[0].pad == kick);
	CHECK(hits[1].pad == snare);
	CHECK(kick->is_pressed());
	CHECK(snare->is_pressed());

	send_touch(Point2(50, 50), 0, false);
	CHECK_FALSE(kick->is_pressed());
	CHECK(snare->is_pressed());
	send_touch(Point2(250, 50), 1, false);
	CHECK_FALSE(snare->is_pressed());
	CHECK(hits.size() == 2);

	memdelete(kick);
	memdelete(snare);
}

TEST_CASE("[SceneTree][Pad] REQ-3: A key and a gamepad button press a pad once") {
	Pad *pad = make_pad();
	pad->set_shortcut(make_shortcut());

	send_key(Key::K, true);
	CHECK(hits.size() == 1);
	send_key(Key::K, true, true); // Held.
	send_key(Key::K, true, true);
	send_key(Key::K, false);
	CHECK(hits.size() == 1);

	send_joypad_button(JoyButton::X, true);
	CHECK(hits.size() == 2);
	send_joypad_button(JoyButton::X, false);
	CHECK(hits.size() == 2);

	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-3: Key, MIDI note and press() light the pad for a moment") {
	Pad *pad = make_pad(Point2(200, 200));
	pad->set_shortcut(make_shortcut());
	pad->set_midi_note(36);
	CHECK(pad->get_draw_mode() == BaseButton::DRAW_NORMAL);

	SUBCASE("Key") {
		send_key(Key::K, true);
		CHECK(pad->get_draw_mode() == BaseButton::DRAW_HOVER_PRESSED);
	}
	SUBCASE("MIDI note") {
		send_midi(36, 100);
		CHECK(pad->get_draw_mode() == BaseButton::DRAW_HOVER_PRESSED);
	}
	SUBCASE("press()") {
		pad->call("press");
		CHECK(pad->get_draw_mode() == BaseButton::DRAW_HOVER_PRESSED);
	}
	SUBCASE("Without shortcut_feedback") {
		pad->set_shortcut_feedback(false);
		send_key(Key::K, true);
		send_midi(36, 100);
		pad->press();
		CHECK(hits.size() == 3);
		CHECK(pad->get_draw_mode() == BaseButton::DRAW_NORMAL);
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] Other buttons light up by their shortcut only, as before") {
	Button *button = memnew(Button);
	button->set_position(Point2(200, 200));
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->set_shortcut(make_shortcut());

	button->press();
	CHECK(button->get_draw_mode() == BaseButton::DRAW_NORMAL);
	send_key(Key::K, true);
	CHECK(button->get_draw_mode() == BaseButton::DRAW_HOVER_PRESSED);
	memdelete(button);
}

TEST_CASE("[SceneTree][Pad] REQ-4, REQ-26: A MIDI note presses every pad that has it, no MIDI device is open") {
	Pad *any = make_pad();
	Pad *tenth = make_pad(Point2(200, 0));
	Pad *silent = make_pad(Point2(400, 0));
	any->set_midi_note(36);
	tenth->set_midi_note(36);
	tenth->set_midi_channel(9);
	CHECK_FALSE(silent->is_processing_input());

	send_midi(36, 100, 9);
	CHECK(hits.size() == 2);
	hits.clear();

	send_midi(36, 100, 0);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].pad == any);
	hits.clear();

	send_midi(37, 100, 9);
	CHECK(hits.is_empty());

	// The lowest and the highest numbers are valid notes and channels.
	any->set_midi_note(0);
	tenth->set_midi_note(127);
	tenth->set_midi_channel(0);
	send_midi(0, 100, 15);
	send_midi(127, 100, 0);
	REQUIRE(hits.size() == 2);
	CHECK(hits[0].pad == any);
	CHECK(hits[1].pad == tenth);
	hits.clear();

	any->set_midi_note(Pad::MIDI_NOTE_NONE);
	send_midi(0, 100);
	CHECK(hits.is_empty());

	memdelete(any);
	memdelete(tenth);
	memdelete(silent);
}

TEST_CASE("[SceneTree][Pad] REQ-5: A MIDI note that ends presses nothing") {
	Pad *pad = make_pad();
	pad->set_midi_note(36);

	send_midi(36, 64, 0, MIDIMessage::NOTE_OFF);
	send_midi(36, 0); // The end of a note, sent as a hit.
	send_midi(36, 64, 0, MIDIMessage::AFTERTOUCH);
	CHECK(hits.is_empty());
	CHECK(pad->get_press_velocity() == doctest::Approx(1.0));

	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-6: The strength is the one of the last press") {
	Pad *pad = make_pad();
	pad->set_midi_note(36);
	pad->set_shortcut(make_shortcut());
	CHECK(pad->get_press_velocity() == doctest::Approx(1.0));

	send_midi(36, 64);
	CHECK(pad->get_press_velocity() == doctest::Approx(64.0 / 127.0));
	send_midi(36, 1);
	CHECK(pad->get_press_velocity() == doctest::Approx(1.0 / 127.0));
	send_midi(36, 127);
	CHECK(pad->get_press_velocity() == doctest::Approx(1.0));

	SUBCASE("press()") {
		send_midi(36, 64);
		pad->press();
		CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
	}
	SUBCASE("Key") {
		send_midi(36, 64);
		send_key(Key::K, true);
		CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
	}
	SUBCASE("Mouse") {
		send_midi(36, 64);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2(50, 50), MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2(500, 500), MouseButtonMask::NONE, Key::NONE);
	}
	SUBCASE("Finger") {
		send_midi(36, 64);
		send_touch(Point2(50, 50), 0, true);
		send_touch(Point2(50, 50), 0, false);
		CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
	}
	SUBCASE("Finger with toggle_mode") {
		pad->set_toggle_mode(true);
		send_midi(36, 64);
		send_touch(Point2(50, 50), 0, true);
		send_touch(Point2(50, 50), 0, false);
		CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-6: The strength is set before the signals") {
	Pad *pad = make_pad();
	pad->set_midi_note(36);

	SUBCASE("pressed, toggled and the signal of the group") {
		Ref<ButtonGroup> group;
		group.instantiate();
		group->connect(SceneStringName(pressed), callable_mp_static(&_on_group_pressed));
		pad->set_toggle_mode(true);
		pad->set_button_group(group);
		send_midi(36, 64);
		REQUIRE(hits.size() == 3);
		CHECK(hits[0].signal == "group");
		CHECK(hits[1].signal == "on");
		CHECK(hits[2].signal == "pressed");
		for (const Hit &hit : hits) {
			CHECK(hit.velocity == doctest::Approx(64.0 / 127.0));
		}
	}
	SUBCASE("press() inside of a MIDI hit counts as full strength") {
		pad->connect(SceneStringName(pressed), callable_mp_static(&_press_again).bind(pad));
		send_midi(36, 64);
		REQUIRE(hits.size() == 2);
		CHECK(hits[0].velocity == doctest::Approx(64.0 / 127.0));
		CHECK(hits[1].velocity == doctest::Approx(1.0));
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-7: A hidden or disabled pad does not react to keys and notes") {
	Pad *pad = make_pad();
	pad->set_midi_note(36);
	pad->set_shortcut(make_shortcut());

	pad->hide();
	send_midi(36, 64);
	send_key(Key::K, true);
	CHECK(hits.is_empty());
	pad->show();

	pad->set_disabled(true);
	send_midi(36, 64);
	send_key(Key::K, true);
	pad->press();
	send_touch(Point2(50, 50), 0, true);
	send_touch(Point2(50, 50), 0, false);
	CHECK(hits.is_empty());
	CHECK(pad->get_press_velocity() == doctest::Approx(1.0));
	pad->set_disabled(false);

	// A second page of pads with the same note: only the visible one reacts.
	Pad *second = make_pad(Point2(200, 0));
	second->set_midi_note(36);
	pad->hide();
	send_midi(36, 64);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].pad == second);

	memdelete(pad);
	memdelete(second);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Pad] REQ-22: In the editor a pad does not react to MIDI") {
	Pad *pad = make_pad();
	pad->set_midi_note(36);

	Engine::get_singleton()->set_editor_hint(true);
	send_midi(36, 100);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(hits.is_empty());

	send_midi(36, 100);
	CHECK(hits.size() == 1);
	memdelete(pad);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Pad] REQ-33: A wrong MIDI note or channel gives an error and the old value stays") {
	Pad *pad = memnew(Pad);
	pad->set_midi_note(36);
	pad->set_midi_channel(9);
	{
		ErrorRecorder errors;
		pad->set_midi_note(128);
		pad->set_midi_note(-2);
		pad->set_midi_channel(16);
		pad->set_midi_channel(-2);
		REQUIRE(errors.messages.size() == 4);
		CHECK(errors.messages[0] == "The MIDI note 128 is not between 0 and 127. Use -1 for none.");
		CHECK(errors.messages[1] == "The MIDI note -2 is not between 0 and 127. Use -1 for none.");
		CHECK(errors.messages[2] == "The MIDI channel 16 is not between 0 and 15. Use -1 for any.");
		CHECK(errors.messages[3] == "The MIDI channel -2 is not between 0 and 15. Use -1 for any.");
	}
	CHECK(pad->get_midi_note() == 36);
	CHECK(pad->get_midi_channel() == 9);

	pad->set_midi_note(Pad::MIDI_NOTE_NONE);
	pad->set_midi_channel(Pad::MIDI_CHANNEL_ANY);
	CHECK(pad->get_midi_note() == -1);
	CHECK(pad->get_midi_channel() == -1);
	memdelete(pad);
}

// An own kind of pad that opens the protected values: what the pad shows and draws, not what it stores.
class ProbePad : public Pad {
public:
	using Pad::_get_accessibility_name; // Without an own accessibility name: the text that is shown.
	using Pad::_get_used_color;
	using Pad::_get_used_icon;
};

static Ref<Texture2D> make_icon(int p_size) {
	Ref<PlaceholderTexture2D> icon;
	icon.instantiate();
	icon->set_size(Size2(p_size, p_size));
	return icon;
}

static Ref<Shortcut> make_key_shortcut(Key p_key, const String &p_name = String()) {
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_physical_keycode(p_key);
	Array events;
	events.push_back(key);
	Ref<Shortcut> shortcut;
	shortcut.instantiate();
	shortcut->set_name(p_name);
	shortcut->set_events(events);
	return shortcut;
}

// The number of presses that one key or MIDI hit causes.
static int count_key_hits(Key p_key) {
	hits.clear();
	send_key(p_key, true);
	send_key(p_key, false);
	return hits.size();
}
static int count_midi_hits(int p_pitch, int p_channel) {
	hits.clear();
	send_midi(p_pitch, 100, p_channel);
	return hits.size();
}

// A file with all six values: "Rain", a 64 px icon, blue, key K or gamepad X, note 39 on channel 9.
static Ref<PadConfig> make_full_config() {
	Ref<PadConfig> config;
	config.instantiate();
	config->set_text("Rain");
	config->set_icon(make_icon(64));
	config->set_color(Color(0.27, 0.51, 0.71, 1));
	config->set_shortcut(make_shortcut());
	config->set_midi_note(39);
	config->set_midi_channel(9);
	return config;
}

TEST_CASE("[SceneTree][Pad] REQ-27: A pad without a file works with its own values") {
	ProbePad *pad = make_pad<ProbePad>();
	const Ref<Texture2D> icon = make_icon(32);
	pad->set_text("Own");
	pad->set_button_icon(icon);
	pad->set_color(Color(1, 0, 0, 1));
	pad->set_shortcut(make_key_shortcut(Key::J));
	pad->set_midi_note(36);
	pad->set_midi_channel(2);

	CHECK(pad->get("pad_config") == Variant(Ref<PadConfig>()));
	CHECK(pad->_get_accessibility_name() == "Own");
	CHECK(pad->_get_used_icon() == icon);
	CHECK(pad->_get_used_color() == Color(1, 0, 0, 1));
	CHECK(count_key_hits(Key::J) == 1);
	CHECK(count_midi_hits(36, 2) == 1);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-27: All settings of a pad can stand in a file") {
	ProbePad *pad = make_pad<ProbePad>();
	const Ref<PadConfig> rain = make_full_config();
	pad->set("pad_config", rain);

	CHECK(pad->get_pad_config() == rain);
	CHECK(pad->_get_accessibility_name() == "Rain");
	CHECK(pad->_get_used_icon() == rain->get_icon());
	CHECK(pad->_get_used_color() == Color(0.27, 0.51, 0.71, 1));
	CHECK(count_key_hits(Key::K) == 1);
	CHECK(count_midi_hits(39, 9) == 1);
	CHECK(count_midi_hits(39, 0) == 0);

	// The icon and the text of the file count for the minimum size.
	Pad *own = make_pad<Pad>(Point2(200, 0));
	own->set_text("Rain");
	own->set_button_icon(rain->get_icon());
	CHECK(pad->get_minimum_size() == own->get_minimum_size());
	CHECK(pad->get_minimum_size().height >= 64);

	memdelete(pad);
	memdelete(own);
}

TEST_CASE("[SceneTree][Pad] REQ-27: The tooltip shows the key of the file") {
	Pad *pad = make_pad();
	const Ref<Shortcut> shortcut = make_key_shortcut(Key::K, "Rain key");
	Ref<PadConfig> rain;
	rain.instantiate();
	rain->set_shortcut(shortcut);
	pad->set_pad_config(rain);

	Control *tooltip = pad->make_custom_tooltip("");
	REQUIRE(Object::cast_to<Label>(tooltip) != nullptr);
	CHECK(Object::cast_to<Label>(tooltip)->get_text() == "Rain key (" + shortcut->get_as_text() + ")");
	memdelete(tooltip);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-28: A change in a shared file shows on all its pads") {
	ProbePad *forest = make_pad<ProbePad>();
	ProbePad *harbor = make_pad<ProbePad>(Point2(200, 0));
	Ref<PadConfig> rain;
	rain.instantiate();
	forest->set_pad_config(rain);
	harbor->set_pad_config(rain);
	CHECK_FALSE(forest->is_processing_input());

	rain->set_text("Rain");
	CHECK(forest->get_combined_minimum_size().height < 64);
	CHECK(harbor->get_combined_minimum_size().height < 64);
	rain->set_icon(make_icon(64));
	CHECK(forest->get_combined_minimum_size().height >= 64);
	CHECK(harbor->get_combined_minimum_size().height >= 64);
	rain->set_color(Color(0.1, 0.1, 0.44, 1));
	rain->set_midi_note(39);
	for (ProbePad *pad : { forest, harbor }) {
		CHECK(pad->_get_accessibility_name() == "Rain");
		CHECK(pad->_get_used_icon() == rain->get_icon());
		CHECK(pad->_get_used_color() == Color(0.1, 0.1, 0.44, 1));
	}
	CHECK(count_midi_hits(39, 0) == 2);

	rain->set_midi_channel(9);
	CHECK(count_midi_hits(39, 0) == 0);
	CHECK(count_midi_hits(39, 9) == 2);

	rain->set_midi_note(-1);
	CHECK_FALSE(forest->is_processing_input());

	memdelete(forest);
	memdelete(harbor);
}

TEST_CASE("[SceneTree][Pad] REQ-28: A texture that changes inside the file shows on all its pads") {
	Pad *forest = make_pad();
	Pad *harbor = make_pad(Point2(200, 0));
	const Ref<PlaceholderTexture2D> icon = make_icon(32);
	Ref<PadConfig> rain;
	rain.instantiate();
	rain->set_icon(icon);
	forest->set_pad_config(rain);
	harbor->set_pad_config(rain);
	CHECK(forest->get_combined_minimum_size().height < 64);
	CHECK(harbor->get_combined_minimum_size().height < 64);

	icon->set_size(Size2(64, 64));
	CHECK(forest->get_combined_minimum_size().height >= 64);
	CHECK(harbor->get_combined_minimum_size().height >= 64);

	rain->set_icon(make_icon(16));
	CHECK_FALSE(icon->has_connections("changed")); // The file lets go of the old texture.

	memdelete(forest);
	memdelete(harbor);
}

TEST_CASE("[SceneTree][Pad] REQ-28: A key that the file gets later presses the pad") {
	Pad *pad = make_pad();
	Ref<PadConfig> rain;
	rain.instantiate();
	pad->set_pad_config(rain);
	CHECK(count_key_hits(Key::K) == 0);

	const Ref<Shortcut> shortcut = make_key_shortcut(Key::K);
	rain->set_shortcut(shortcut);
	CHECK(count_key_hits(Key::K) == 1);

	// New events inside the shortcut of the file count too.
	shortcut->set_events(make_key_shortcut(Key::L)->get_events());
	CHECK(count_key_hits(Key::K) == 0);
	CHECK(count_key_hits(Key::L) == 1);

	rain->set_shortcut(Ref<Shortcut>());
	CHECK(count_key_hits(Key::L) == 0);
	CHECK_FALSE(pad->is_processing_shortcut_input());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-28: The pad lets go of the old file, a new one does not press or release it") {
	ProbePad *pad = make_pad<ProbePad>();
	pad->set_toggle_mode(true);
	const Ref<PadConfig> rain = make_full_config();
	Ref<PadConfig> wind;
	wind.instantiate();
	wind->set_text("Wind");

	const bool was_on = GENERATE(false, true);
	pad->set_pressed(was_on);
	hits.clear();

	pad->set_pad_config(rain);
	CHECK(pad->is_pressed() == was_on);
	pad->set_pad_config(wind);
	CHECK(pad->is_pressed() == was_on);
	CHECK_FALSE(rain->has_connections("changed"));
	CHECK(pad->_get_accessibility_name() == "Wind");
	CHECK_FALSE(pad->is_processing_input());
	rain->set_text("Storm");
	CHECK(pad->_get_accessibility_name() == "Wind");

	pad->set_pad_config(Ref<PadConfig>());
	CHECK(pad->is_pressed() == was_on);
	CHECK_FALSE(wind->has_connections("changed"));
	CHECK(hits.is_empty());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-29: The file wins, what is empty in it comes from the pad") {
	ProbePad *pad = make_pad<ProbePad>();
	const Ref<Texture2D> icon = make_icon(32);
	const Ref<Shortcut> shortcut = make_key_shortcut(Key::J);
	pad->set_text("Own");
	pad->set_button_icon(icon);
	pad->set_color(Color(1, 0, 0, 1));
	pad->set_shortcut(shortcut);
	pad->set_midi_note(36);
	pad->set_midi_channel(2);

	Ref<PadConfig> look;
	look.instantiate();
	pad->set_pad_config(look);
	// A file without any value changes nothing, and a color with alpha 0 is not set.
	look->set_color(Color(0, 1, 0, 0));
	CHECK(pad->_get_accessibility_name() == "Own");
	CHECK(pad->_get_used_icon() == icon);
	CHECK(pad->_get_used_color() == Color(1, 0, 0, 1));
	CHECK(count_key_hits(Key::J) == 1);
	CHECK(count_midi_hits(36, 2) == 1);

	look->set_color(Color(0, 0, 1, 1));
	look->set_midi_note(0); // The lowest note and channel are values too.
	CHECK(pad->_get_used_color() == Color(0, 0, 1, 1));
	CHECK(pad->_get_accessibility_name() == "Own");
	CHECK(count_midi_hits(0, 2) == 1); // The channel of the pad.
	CHECK(count_midi_hits(36, 2) == 0);
	look->set_midi_channel(0);
	CHECK(count_midi_hits(0, 0) == 1);
	CHECK(count_midi_hits(0, 2) == 0);

	// The getters keep the own values.
	CHECK(pad->get_text() == "Own");
	CHECK(pad->get_button_icon() == icon);
	CHECK(pad->get_color() == Color(1, 0, 0, 1));
	CHECK(pad->get_shortcut() == shortcut);
	CHECK(pad->get_midi_note() == 36);
	CHECK(pad->get_midi_channel() == 2);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-29: A file works on a pad that has no values of its own") {
	ProbePad *pad = make_pad<ProbePad>();
	pad->set_pad_config(make_full_config());

	// Setting nothing on the pad leaves the key and the note of the file.
	pad->set_midi_note(36);
	pad->set_midi_note(Pad::MIDI_NOTE_NONE);
	pad->set_shortcut(make_key_shortcut(Key::J));
	pad->set_shortcut(Ref<Shortcut>());
	CHECK(count_midi_hits(39, 9) == 1);
	CHECK(count_key_hits(Key::K) == 1);
	CHECK(count_key_hits(Key::J) == 0);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-29: A shortcut without events in the file counts as set") {
	Pad *pad = make_pad();
	pad->set_shortcut(make_key_shortcut(Key::J));
	Ref<Shortcut> empty;
	empty.instantiate();
	Ref<PadConfig> look;
	look.instantiate();
	look->set_shortcut(empty);
	pad->set_pad_config(look);
	CHECK(count_key_hits(Key::J) == 0);

	look->set_shortcut(Ref<Shortcut>());
	CHECK(count_key_hits(Key::J) == 1);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-31: Without the file the pad has its own values, also those set meanwhile") {
	ProbePad *pad = make_pad<ProbePad>();
	const Ref<PadConfig> rain = make_full_config();
	pad->set_pad_config(rain);

	const Ref<Texture2D> icon = make_icon(32);
	pad->set_text("New");
	pad->set_button_icon(icon);
	pad->set_color(Color(1, 0, 0, 1));
	pad->set_shortcut(make_key_shortcut(Key::J));
	pad->set_midi_note(50);
	pad->set_midi_channel(3);
	// While the file is set, its values count.
	CHECK(pad->_get_accessibility_name() == "Rain");
	CHECK(pad->_get_used_icon() == rain->get_icon());
	CHECK(count_key_hits(Key::J) == 0);
	CHECK(count_midi_hits(50, 3) == 0);

	pad->set_pad_config(Ref<PadConfig>());
	CHECK(pad->_get_accessibility_name() == "New");
	CHECK(pad->_get_used_icon() == icon);
	CHECK(pad->_get_used_color() == Color(1, 0, 0, 1));
	CHECK(count_key_hits(Key::J) == 1);
	CHECK(count_key_hits(Key::K) == 0);
	CHECK(count_midi_hits(50, 3) == 1);
	CHECK(count_midi_hits(39, 9) == 0);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Pad] REQ-32: The file does not say what a pad does, every kind of pad can use it") {
	Pad *loop = make_pad();
	ProbePad *hit = make_pad<ProbePad>(Point2(200, 0));
	loop->set_toggle_mode(true);
	const Ref<PadConfig> rain = make_full_config();
	loop->set_pad_config(rain);
	hit->set_pad_config(rain);

	CHECK(loop->is_toggle_mode());
	CHECK_FALSE(hit->is_toggle_mode());
	CHECK(loop->get_action_mode() == BaseButton::ACTION_MODE_BUTTON_PRESS);
	CHECK(hit->_get_accessibility_name() == "Rain");

	hits.clear();
	send_midi(39, 100, 9);
	int loop_presses = 0;
	int hit_presses = 0;
	for (const Hit &entry : hits) {
		if (entry.signal == "pressed") {
			loop_presses += entry.pad == loop ? 1 : 0;
			hit_presses += entry.pad == hit ? 1 : 0;
		}
	}
	CHECK(loop_presses == 1);
	CHECK(hit_presses == 1);
	CHECK(loop->is_pressed());
	CHECK_FALSE(hit->is_pressed());
	memdelete(loop);
	memdelete(hit);
}

TEST_CASE("[SceneTree][Pad] REQ-34: A text of the file is translated as the pad translates its own") {
	TranslationServer *translation_server = TranslationServer::get_singleton();
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("Rain", "Regen");
	translation_server->get_main_domain()->add_translation(german);
	const String locale = translation_server->get_locale();
	translation_server->set_locale("de");

	ProbePad *pad = make_pad<ProbePad>();
	Ref<PadConfig> rain;
	rain.instantiate();
	rain->set_text("Rain");
	pad->set_pad_config(rain);
	CHECK(pad->_get_accessibility_name() == "Regen");

	pad->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	CHECK(pad->_get_accessibility_name() == "Rain");
	pad->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_ALWAYS);
	CHECK(pad->_get_accessibility_name() == "Regen");

	translation_server->set_locale("en");
	pad->propagate_notification(Node::NOTIFICATION_TRANSLATION_CHANGED);
	CHECK(pad->_get_accessibility_name() == "Rain");
	CHECK(rain->get_text() == "Rain");

	memdelete(pad);
	translation_server->get_main_domain()->remove_translation(german);
	translation_server->set_locale(locale);
}

} // namespace TestPad
