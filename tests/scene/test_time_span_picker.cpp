/**************************************************************************/
/*  test_time_span_picker.cpp                                             */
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

TEST_FORCE_LINK(test_time_span_picker)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/keyboard.h"
#include "core/string/translation_server.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/popup.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/time_span_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestTimeSpanPicker {

struct TestField {
	PickerNumberField *field = memnew(PickerNumberField);
	Timer *timer = Object::cast_to<Timer>(field->get_child(0, true));
	Button *up = Object::cast_to<Button>(field->get_child(0, false));
	SpinBox *value = Object::cast_to<SpinBox>(field->get_child(1, false));
	LineEdit *line_edit = value->get_line_edit();
	Button *down = Object::cast_to<Button>(field->get_child(2, false));
	Label *unit = Object::cast_to<Label>(field->get_child(3, false));
};

// Two fields side by side, `a` and `b`, with 25 minutes. Like the picker, this answers every report with a number.
struct TestFields {
	TestField a, b;
	HBoxContainer *box = memnew(HBoxContainer);
	static inline String reports;
	static inline int64_t answer; // The number that answers a typed one, like a carry-over. -1: the typed one.
	static inline int64_t last_number; // The up arrow is gray from here on.

	static void _submitted(int64_t p_number, PickerNumberField *p_field) {
		reports += vformat("%s=%d ", p_field->get_name(), p_number);
		p_field->set_number(answer >= 0 ? answer : p_number);
	}
	static void _stepped(int p_direction, PickerNumberField *p_field) {
		reports += String(p_field->get_name()) + (p_direction == 1 ? "+ " : "- ");
		p_field->set_number(p_field->get_number() + p_direction);
		p_field->set_can_step(p_field->get_number() < last_number, true);
	}
	static void _accepted(PickerNumberField *p_field) { reports += String(p_field->get_name()) + "! "; }

	TestFields() {
		reports = String();
		answer = -1;
		last_number = 1000;
		for (PickerNumberField *field : { a.field, b.field }) {
			field->set_name(field == a.field ? "a" : "b");
			field->set_unit("Minutes", "Minutes", "One minute more", "One minute less");
			field->set_unit_font_size(13); // As in the theme of the picker.
			field->set_number(25);
			field->connect("number_submitted", callable_mp_static(&_submitted).bind(field));
			field->connect("stepped", callable_mp_static(&_stepped).bind(field));
			field->connect("accepted", callable_mp_static(&_accepted).bind(field));
			box->add_child(field);
		}
		SceneTree::get_singleton()->get_root()->add_child(box);
		for (int i = 0; i < 4; i++) { // By default these actions have only keys.
			InputMap::get_singleton()->action_add_event(pad_actions[i], _pad_button(i, false));
		}
		InputMap::get_singleton()->action_add_event("ui_up", _pad_stick(-1.0));
		act("");
	}
	~TestFields() { memdelete(box); }

	static constexpr const char *pad_actions[4] = { "ui_accept", "ui_cancel", "ui_up", "ui_down" };
	static Ref<InputEvent> _pad_button(int p_index, bool p_pressed) {
		static constexpr JoyButton buttons[4] = { JoyButton::A, JoyButton::B, JoyButton::DPAD_UP, JoyButton::DPAD_DOWN };
		Ref<InputEventJoypadButton> event;
		event.instantiate();
		event->set_button_index(buttons[p_index]);
		event->set_pressed(p_pressed);
		return event;
	}
	static Ref<InputEvent> _pad_stick(float p_value) {
		Ref<InputEventJoypadMotion> event;
		event.instantiate();
		event->set_axis(JoyAxis::LEFT_Y);
		event->set_axis_value(p_value);
		return event;
	}
	static void _key(Key p_key) {
		SEND_GUI_KEY_EVENT(p_key);
		SEND_GUI_KEY_UP_EVENT(p_key);
	}
	static void _press(const Control *p_control, MouseButton p_button = MouseButton::LEFT) {
		const Point2 position = p_control->get_global_rect().get_center();
		SEND_GUI_MOUSE_MOTION_EVENT(position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(position, p_button, mouse_button_to_mask(p_button), Key::NONE);
	}
	static void _release(MouseButton p_button = MouseButton::LEFT) {
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(DisplayServer::get_singleton()->mouse_get_position(), p_button, MouseButtonMask::NONE, Key::NONE);
	}

	// Does what the player does, word by word; play() returns the reports: `a=90` submitted, `a+` `a-` stepped, `a!` accepted.
	// `a` focus, `a+` `a-` `a#` click an arrow or the number, `hold` the up arrow, `tick` of the timer, `wheel+`, `pad0` to
	// `pad3` buttons as in `pad_actions`, `stick-0.7`, `cut` the whole text, `Enter` and other names of keys. Everything
	// else is typed.
	void act(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const TestField &target = word[0] == 'b' ? b : a;
			if (word == "a" || word == "b") {
				target.field->focus_number();
			} else if (word.length() == 2 && (word[0] == 'a' || word[0] == 'b')) {
				_press(word[1] == '+' ? (Control *)target.up : (word[1] == '-' ? (Control *)target.down : target.line_edit));
				_release();
			} else if (word == "hold") {
				_press(a.up);
			} else if (word == "release") {
				_release();
			} else if (word == "tick") {
				a.timer->emit_signal("timeout");
			} else if (word.begins_with("wheel")) {
				const MouseButton wheel = word.ends_with("+") ? MouseButton::WHEEL_UP : MouseButton::WHEEL_DOWN;
				_press(a.value, wheel);
				_release(wheel);
			} else if (word.begins_with("pad")) {
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', true));
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', false));
			} else if (word.begins_with("stick")) {
				_SEND_DISPLAYSERVER_EVENT(_pad_stick(word.trim_prefix("stick").to_float()));
			} else if (word == "cut") {
				SEND_GUI_ACTION("ui_text_select_all");
				SEND_GUI_ACTION("ui_cut");
			} else if (is_ascii_upper_case(word[0])) {
				_key(find_keycode(word));
			} else {
				for (int i = 0; i < word.length(); i++) {
					_key(Key(word[i]));
				}
			}
			MessageQueue::get_singleton()->flush();
		}
		SceneTree::get_singleton()->process(0); // SpinBox reads its text one call later.
		MessageQueue::get_singleton()->flush();
	}
	String play(const String &p_words) {
		act(p_words);
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}
};

static float _get_text_width(const Control *p_control, const String &p_text) {
	return p_control->get_theme_font("font")->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, p_control->get_theme_font_size("font_size")).width;
}

TEST_CASE("[SceneTree][PickerNumberField] Heights, positions and icons as in the mockup") {
	TestFields fields;
	const TestField &a = fields.a;
	const float expected[2][5] = { { 24, 24, 55, 79, 97 }, { 44, 44, 75, 119, 137 } }; // Arrow, y of Value, Down, Unit, whole field.
	for (const float *row : expected) {
		a.field->set_buttons_height(row[0]);
		fields.b.field->set_buttons_height(row[0]);
		fields.act("");
		CHECK(a.up->get_rect() == Rect2(0, 0, a.field->get_size().width, row[0]));
		CHECK(a.value->get_rect() == Rect2(0, row[1], a.field->get_size().width, 31));
		CHECK(a.down->get_rect() == Rect2(0, row[2], a.field->get_size().width, row[0]));
		CHECK(a.unit->get_rect() == Rect2(0, row[3], a.field->get_size().width, 18));
		CHECK(a.field->get_combined_minimum_size().height == row[4]);
	}
	a.field->set_buttons_height(-1); // Only the icon.
	CHECK(a.up->get_combined_minimum_size().height == 8);
	CHECK(a.up->get_button_icon() == a.field->get_theme_icon("up", "SpinBox"));
	CHECK(a.down->get_button_icon() == a.field->get_theme_icon("down", "SpinBox"));
	CHECK(a.value->get_theme_icon("up_disabled")->get_size() == Size2()); // Nothing behind the number.
	CHECK(a.line_edit->get_size() == a.value->get_size());
}

TEST_CASE("[SceneTree][PickerNumberField] Arrows have a box only under the mouse") {
	TestFields fields;
	for (const Button *arrow : { fields.a.up, fields.a.down }) {
		for (const char *state : { "normal", "disabled" }) {
			CAPTURE(state);
			CHECK(Ref<StyleBoxEmpty>(arrow->get_theme_stylebox(state)).is_valid());
		}
		for (const char *state : { "hover", "pressed" }) {
			CAPTURE(state);
			const Ref<StyleBoxFlat> style = arrow->get_theme_stylebox(state);
			const Ref<StyleBoxFlat> button_style = fields.a.field->get_theme_stylebox(state, "Button");
			REQUIRE(style.is_valid());
			REQUIRE(button_style.is_valid());
			CHECK(style->get_bg_color() == button_style->get_bg_color());
			CHECK(style->get_minimum_size() == Size2(4, 0));
		}
	}
}

TEST_CASE("[SceneTree][PickerNumberField] Without a name") {
	TestFields fields;
	const TestField &a = fields.a;
	CHECK(a.line_edit->get_tooltip_text() == "");
	a.field->set_unit("Millisec.", "Milliseconds", "", "");
	a.field->set_name_visible(false);
	fields.act("");
	CHECK_FALSE(a.unit->is_visible());
	CHECK(a.field->get_combined_minimum_size() == Size2(48, 79));
	CHECK(a.line_edit->get_tooltip_text() == "Milliseconds");
	CHECK(a.value->get_accessibility_name() == "Milliseconds");
	a.field->set_name_visible(true);
	fields.act("");
	CHECK(a.field->get_combined_minimum_size() == Size2(56, 97));
	CHECK(a.line_edit->get_tooltip_text() == "");
}

TEST_CASE("[SceneTree][PickerNumberField] Width of numbers and units") {
	TestFields fields;
	const TestField &a = fields.a;
	const float margins = a.line_edit->get_theme_stylebox("normal")->get_minimum_size().width;
	const float width = 56; // As in the mockup: five fields fit a screen of 360 px.
	CHECK(a.field->get_size().width == width);
	a.field->set_max_number(999);
	CHECK(a.field->get_combined_minimum_size().width == width);
	a.field->set_max_number(99999999999);
	CHECK(a.field->get_combined_minimum_size().width == Math::ceil(_get_text_width(a.line_edit, "88888888888") + margins + 1)); // 1: the caret.
	a.field->set_max_number(59);
	CHECK(a.unit->get_tooltip_text() == "");
	a.field->set_unit("Millisec.", "Milliseconds", "", "");
	CHECK(a.field->get_combined_minimum_size().width == width);
	CHECK(a.unit->get_tooltip_text() == "Milliseconds");

	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("Minutes", "Sekunden");
	german->add_message("Millisec.", "Millisekunden");
	TranslationServer::get_singleton()->add_translation(german);
	TranslationServer::get_singleton()->set_locale("de");
	fields.act("");
	const float seconds_width = Math::ceil(_get_text_width(fields.b.unit, "Sekunden"));
	MESSAGE("Width, picture | font: Sekunden 63 | ", seconds_width, ", Millisekunden 59 | ", a.field->get_size().width);
	CHECK(fields.b.field->get_size().width == MAX(width, seconds_width));
	CHECK(a.field->get_size().width == MAX(width, 59));
	CHECK(a.unit->get_text_overrun_behavior() == TextServer::OVERRUN_TRIM_ELLIPSIS);
	TranslationServer::get_singleton()->set_locale("en");
	TranslationServer::get_singleton()->remove_translation(german);
}

TEST_CASE("[SceneTree][PickerNumberField] Typed numbers") {
	TestFields fields;
	ErrorDetector errors;
	CHECK(fields.play("a 90") == "");
	CHECK(fields.play("Enter") == "a=90 a!");
	CHECK(fields.play("Enter 7 Tab") == "a=7");
	CHECK(fields.play("41 a#") == "b=41");
	CHECK(fields.play("7 Enter") == "a!");
	CHECK(fields.play("a+ Enter 9 Enter") == "a+ a=9 a!");

	// 90 minutes are 1 hour and 30 minutes: the answer of the picker is not overwritten.
	TestFields::answer = 30;
	for (const char *leave : { "Enter", "Tab", "b#", "b+" }) {
		fields.a.field->set_number(25);
		CHECK(fields.play(String("b a 90 ") + leave).begins_with("a=90"));
		CHECK(fields.a.line_edit->get_text() == "30");
		CHECK(fields.a.value->get_value() == 30);
		CHECK(fields.a.field->get_number() == 30);
	}
	for (const char *text : { "x", "-5", "1.5", "2*30", "+5", "Backspace" }) {
		CAPTURE(text);
		CHECK(fields.play(vformat("b a %s Tab", text)) == "");
		CHECK(fields.a.line_edit->get_text() == "30");
		CHECK(fields.play(vformat("a %s Enter", text)) == "a!"); // The key is still reported.
	}
	CHECK(fields.play("b a " + String("9").repeat(30) + " Tab") == "a=999999999999999999");

	// Esc, also if it closes a popup before the field hears of it. A setter keeps a half typed text.
	CHECK(fields.play("a 90 Escape") == "");
	CHECK(fields.a.line_edit->get_text() == "30");
	fields.act("b a 90");
	Input::get_singleton()->action_press("ui_cancel");
	fields.a.line_edit->release_focus();
	Input::get_singleton()->action_release("ui_cancel");
	CHECK(fields.a.line_edit->get_text() == "30");
	fields.act("a 9");
	fields.a.field->set_number(30);
	CHECK(fields.a.line_edit->get_text() == "9");
	fields.a.field->set_number(31);
	CHECK(fields.a.line_edit->get_text() == "31");
	CHECK(fields.play("") == "");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][PickerNumberField] A text changed without typing is no number either") {
	TestFields fields;
	const TestField &a = fields.a;
	ErrorDetector errors;
	for (const char *start : { "b a- a+", "b a pad0" }) { // LineEdit cuts also while it is not typing.
		CAPTURE(start);
		fields.act(String(start) + " cut");
		CHECK_FALSE(a.line_edit->is_editing());
		CHECK(a.line_edit->get_text() == "");
		TestFields::reports = String();
		CHECK(fields.play("Tab") == "");
		CHECK(a.line_edit->get_text() == "25");
		CHECK(a.field->get_number() == 25);
		CHECK_FALSE(a.line_edit->has_selection());
	}
	for (const char *start : { "b a- a+ cut Escape", "b a pad0 cut Escape", "b a pad0 cut pad1" }) {
		CAPTURE(start);
		fields.act(start);
		CHECK(a.line_edit->has_focus());
		CHECK(a.line_edit->get_text() == "25");
		CHECK_FALSE(a.line_edit->has_selection());
	}
	fields.act("b a- a+");
	TestFields::reports = String();
	a.line_edit->set_text("40"); // As a screen reader does.
	CHECK(fields.play("Tab") == "a=40");
	fields.act("a- a+");
	TestFields::reports = String();
	a.line_edit->set_text("90");
	CHECK(fields.play("Escape Tab") == "");
	CHECK(a.line_edit->get_text() == "40");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][PickerNumberField] Hidden while an arrow is held") {
	TestFields fields;
	for (Control *hidden : { (Control *)fields.a.field, (Control *)fields.box }) {
		CHECK(fields.play("hold Escape") == "a+"); // No control takes the key, the game hides its menu.
		CHECK_FALSE(SceneTree::get_singleton()->get_root()->is_input_handled());
		hidden->hide();
		CHECK(fields.play("") == "");
		CHECK(fields.a.timer->is_stopped());
		hidden->show();
		CHECK(fields.play("release") == "");
		fields.a.up->press(); // The click of a screen reader still counts.
		CHECK(fields.play("a+") == "a+ a+");
	}
}

static void _remove_box(int64_t p_number, Control *p_box) {
	p_box->get_parent()->remove_child(p_box);
}
static void _hide_box(int64_t p_number, Control *p_box) {
	p_box->hide();
}

TEST_CASE("[SceneTree][PickerNumberField] A script removes or hides the picker in the signal of a typed number") {
	for (const bool remove : { true, false }) {
		CAPTURE(remove);
		for (const char *words : { "a 90 a+", "a 90 Up", "b 90 a+" }) { // The last one leaves another field.
			CAPTURE(words);
			TestFields fields;
			ErrorDetector errors;
			const Callable change = callable_mp_static(remove ? &_remove_box : &_hide_box).bind(fields.box);
			fields.a.field->connect("number_submitted", change);
			fields.b.field->connect("number_submitted", change);
			CHECK(fields.play(words) == (words[0] == 'a' ? "a=90" : "b=90")); // No step after it.
			CHECK(fields.a.timer->is_stopped());
			CHECK_FALSE(errors.has_error);
		}
	}
}

TEST_CASE("[SceneTree][PickerNumberField] Removed while the player types") {
	TestFields fields;
	Window *root = SceneTree::get_singleton()->get_root();
	fields.act("a 90");
	root->remove_child(fields.box);
	root->add_child(fields.box);
	CHECK(fields.play("") == "a=90");
	CHECK_FALSE(fields.a.line_edit->is_editing());
	CHECK(fields.play("wheel+") == ""); // A list around it scrolls.
}

TEST_CASE("[SceneTree][PickerNumberField] Steps with keys, arrows, wheel and screen reader") {
	TestFields fields;
	const TestField &a = fields.a;
	CHECK(fields.play("a Up Down Down") == "a+ a- a-");
	CHECK(fields.play("90 Up") == "a=90 a+");
	CHECK(fields.play("9 Up 5 Enter") == "a=9 a+ a=5 a!"); // The longer 10 is selected as a whole.
	CHECK(fields.play("Tab Up Tab Up") == "b+ a+");
	CHECK(fields.play("90 b+") == "a=90 b+");
	CHECK(fields.play("a 40 a-") == "a=40 a-");

	CHECK(fields.play("b a+") == "a+");
	CHECK(a.line_edit->has_focus());
	CHECK_FALSE(a.line_edit->is_editing());
	CHECK_FALSE(a.line_edit->has_selection());
	CHECK(a.timer->is_stopped());
	CHECK(a.timer->is_ignoring_time_scale());
	CHECK(fields.play("hold") == "a+");
	CHECK(a.timer->get_wait_time() == 0.6);
	CHECK(fields.play("tick tick") == "a+ a+");
	CHECK(a.timer->get_wait_time() == 0.075);
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(500, 500), MouseButtonMask::LEFT, Key::NONE); // Outside it waits.
	CHECK(fields.play("tick release") == "");
	CHECK(a.timer->is_stopped());
	TestFields::last_number = 44; // From 43: gray on the first step, then on the second.
	CHECK(fields.play("hold") == "a+");
	CHECK(a.timer->is_stopped());
	CHECK(fields.play("release a- a- hold tick") == "a- a- a+ a+");
	CHECK(a.timer->is_stopped());
	CHECK(fields.play("release a Up") == "");
	TestFields::last_number = 1000;
	CHECK(fields.play("a- hold") == "a- a+");
	CHECK_FALSE(a.timer->is_stopped());
	fields.box->propagate_notification(Control::NOTIFICATION_SCROLL_BEGIN);
	CHECK(a.timer->is_stopped());

	fields.act("release");
	CHECK(fields.play("hold") == "a+"); // Hidden while held, like a popup that closes.
	a.field->hide();
	CHECK(fields.play("release") == "");
	a.field->show();
	fields.act("b");
	a.field->set_number(0);
	CHECK(fields.play("wheel+") == ""); // A list around it scrolls.
	CHECK(fields.play("a wheel+ wheel-") == "a+ a-");
	a.value->set_value(-1); // Minus of a screen reader, at 0 it takes one from the hours.
	CHECK(fields.play("") == "a-");
	a.field->set_number(5);
	a.up->press();
	a.value->set_value(7);
	CHECK(fields.play("") == "a+ a+");
	CHECK(a.value->get_value() == 7);
	CHECK(a.value->get_accessibility_name() == "Minutes");
	CHECK(a.up->get_accessibility_name() == "One minute more");
	CHECK(a.down->get_tooltip_text() == "One minute less");
}

TEST_CASE("[SceneTree][PickerNumberField] Gamepad in a page and in a popup") {
	TestFields fields;
	CHECK(fields.play("a pad2 pad3") == ""); // Leaves the field.
	CHECK(fields.play("a pad0 pad2 pad2 pad3") == "a+ a+ a-");
	CHECK(fields.a.line_edit->get_selected_text() == "26");
	CHECK(fields.play("pad0 pad2") == "a!");
	CHECK(fields.play("a pad0 pad2 pad1 pad2") == "a+"); // B keeps the number.
	CHECK(fields.a.field->get_number() == 27);
	CHECK(fields.play("a pad0 b a pad2") == "");
	CHECK(fields.play("a pad0 stick-0.7 stick-0.8 stick-1.0") == "a+");
	CHECK(fields.play("tick stick0.0 tick") == "a+");
	CHECK(fields.a.timer->is_stopped());

	for (const char *end : { "pad0", "pad1", "Escape" }) { // Ends the repeat of a held stick too.
		CHECK(fields.play(vformat("b a pad0 stick-1.0 %s tick stick0.0", end)) == (String(end) == "pad0" ? "a+ a!" : "a+"));
	}

	fields.a.field->set_instant_keys(true);
	CHECK(fields.play("b a pad2 pad3 pad0 90 Enter 12 pad0") == "a+ a- a! a=90 a! a=12 a!");
	CHECK(fields.play("a+ Escape Enter") == "a+ a!");
}

TEST_CASE("[SceneTree][PickerNumberField] Not editable") {
	TestFields fields;
	const TestField &a = fields.a;
	fields.act("a 90");
	a.field->set_editable(false);
	CHECK(fields.play("a a# a+ Up") == "");
	CHECK(a.line_edit->get_text() == "25");
	CHECK_FALSE(a.line_edit->has_focus());
	CHECK_FALSE(a.line_edit->is_editable());
	CHECK(a.up->is_disabled());
	CHECK(a.unit->get_self_modulate() == Color(1, 1, 1, 0.5));
	a.field->set_can_step(true, false);
	a.field->set_editable(true);
	CHECK_FALSE(a.up->is_disabled());
	CHECK(a.down->is_disabled());
	a.field->hide();
	CHECK(fields.play("a Up") == "");
}

// A picker in the window. The player's actions go to the inner nodes, as with a mouse and a keyboard.
struct TestPicker {
	TimeSpanPicker *picker = memnew(TimeSpanPicker);
	static inline String reports; // Every emitted duration.

	static void _value_changed(const TimeSpan &p_value) { reports += p_value.to_text() + " "; }
	static void _accept() { reports += "! "; }

	TestPicker() {
		reports = String();
		picker->connect("value_changed", callable_mp_static(&_value_changed));
		SceneTree::get_singleton()->get_root()->add_child(picker);
		update();
	}
	~TestPicker() { memdelete(picker); }

	static HBoxContainer *get_box(const TimeSpanPicker *p_picker) { return Object::cast_to<HBoxContainer>(p_picker->get_child(0, true)); }
	TestField get_field(int p_index) const { return TestField{ Object::cast_to<PickerNumberField>(get_box(picker)->get_child(p_index + 1)) }; }
	Control *get_sign_box() const { return Object::cast_to<Control>(get_box(picker)->get_child(0)); }
	Button *get_sign() const { return Object::cast_to<Button>(get_sign_box()->get_child(1)); }
	Label *get_limit() const { return Object::cast_to<Label>(picker->get_child(1, true)); }
	// The line below the fields, empty while it is hidden.
	String get_line() const {
		CHECK(get_limit()->is_visible() == picker->is_limit_shown());
		return get_limit()->is_visible() ? get_limit()->get_text() : String();
	}
	void update() const {
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0);
		MessageQueue::get_singleton()->flush();
	}

	void set_limits(const TimeSpan &p_min, const TimeSpan &p_max, const TimeSpan &p_value) const {
		picker->set_min_value(p_min);
		picker->set_max_value(p_max);
		picker->set_value(p_value);
		update(); // The minus button may have come or gone.
	}
	// One letter per visible field: d, h, m, s and x for the milliseconds.
	void show_fields(const String &p_letters) const {
		picker->set_days_visible(p_letters.contains_char('d'));
		picker->set_hours_visible(p_letters.contains_char('h'));
		picker->set_minutes_visible(p_letters.contains_char('m'));
		picker->set_seconds_visible(p_letters.contains_char('s'));
		picker->set_milliseconds_visible(p_letters.contains_char('x'));
		update();
	}

	// `m` focus, `m+` `m-` `m#` click an arrow or the number, `sign` clicks the minus button, `pad0` is A of a gamepad,
	// `Enter` and other names of keys. Everything else is typed. Returns the reports, `!` for the accept callback.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("dhmsx").find_char(word[0]);
			if (word == "sign") {
				TestFields::_press(get_sign());
				TestFields::_release();
			} else if (word == "pad0") {
				_SEND_DISPLAYSERVER_EVENT(TestFields::_pad_button(0, true));
				_SEND_DISPLAYSERVER_EVENT(TestFields::_pad_button(0, false));
			} else if (index >= 0 && word.length() == 1) {
				const TestField target = get_field(index);
				if (target.line_edit->has_focus() && !target.line_edit->is_editing()) {
					target.line_edit->release_focus(); // Enter ended the typing, only a new focus starts it again.
				}
				target.field->focus_number();
			} else if (index >= 0 && word.length() == 2) {
				const TestField target = get_field(index);
				TestFields::_press(word[1] == '+' ? (Control *)target.up : (word[1] == '-' ? (Control *)target.down : target.line_edit));
				TestFields::_release();
			} else if (is_ascii_upper_case(word[0])) {
				TestFields::_key(find_keycode(word));
			} else {
				for (int i = 0; i < word.length(); i++) {
					TestFields::_key(Key(word[i]));
				}
			}
			MessageQueue::get_singleton()->flush();
		}
		update();
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}

	// The texts of the visible fields.
	String get_numbers() const {
		String text;
		for (int i = 0; i < 5; i++) {
			if (get_field(i).field->is_visible()) {
				text += get_field(i).line_edit->get_text() + " ";
			}
		}
		return text.strip_edges();
	}
	// The arrows of the visible fields, first all above, then all below: `x` can be pressed, `.` is gray.
	String get_arrows() const {
		String above, below;
		for (int i = 0; i < 5; i++) {
			if (get_field(i).field->is_visible()) {
				above += get_field(i).up->is_disabled() ? "." : "x";
				below += get_field(i).down->is_disabled() ? "." : "x";
			}
		}
		return above + " " + below;
	}
	// The position and the width of every visible field.
	String get_places() const {
		String text;
		for (int i = 0; i < 5; i++) {
			const PickerNumberField *field = get_field(i).field;
			if (field->is_visible()) {
				text += vformat("%d:%d ", int(field->get_global_position().x), int(field->get_size().width));
			}
		}
		return text.strip_edges();
	}
	String get_text() const { return picker->get_value().to_text(); }
};

static const TimeSpan MINUTES_25 = TimeSpan(0, 0, 25, 0, 0);

TEST_CASE("[SceneTree][TimeSpanPicker] Sizes as in the mockup") {
	TestPicker test;
	CHECK(test.picker->get_combined_minimum_size() == Size2(296, 97));
	CHECK(test.get_places() == "0:56 60:56 120:56 180:56 240:56");
	const char *names[5] = { "Days", "Hours", "Minutes", "Seconds", "Milliseconds" };
	CHECK(TestPicker::get_box(test.picker)->get_name() == StringName("Fields"));
	for (int i = 0; i < 5; i++) {
		CHECK(test.get_field(i).field->get_name() == StringName(names[i]));
	}
	test.show_fields("hm");
	CHECK(test.picker->get_combined_minimum_size() == Size2(116, 97));
	CHECK(test.get_places() == "0:56 60:56");
	test.show_fields("m");
	// The default limit of 999 days is 1439999 minutes, too wide for 56 px.
	const LineEdit *minutes = test.get_field(2).line_edit;
	const float margins = minutes->get_theme_stylebox("normal")->get_minimum_size().width;
	CHECK(test.picker->get_combined_minimum_size() == Size2(Math::ceil(_get_text_width(minutes, "8888888") + margins + 1), 97)); // 1: the caret.
	test.picker->set_max_value(TimeSpan(1, 0, 0, 0, 0)); // 1440 minutes.
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(56, 97));
	test.picker->set_size(Size2(500, 200)); // The fields stay on the left and keep their width.
	test.update();
	CHECK(test.get_places() == "0:56");
}

TEST_CASE("[SceneTree][TimeSpanPicker] Theme: height of the arrows") {
	TestPicker test;
	CHECK(test.picker->get_theme_constant("buttons_height") == 24);
	test.picker->add_theme_constant_override("buttons_height", 44);
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(296, 137));
	test.picker->add_theme_constant_override("buttons_height", -1); // As high as the icon needs.
	test.update();
	CHECK(test.get_field(0).up->get_size().height == 8);
	test.picker->remove_theme_constant_override("buttons_height");
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(296, 97));
}

TEST_CASE("[SceneTree][TimeSpanPicker] Theme: size of the names") {
	TestPicker test;
	CHECK(test.picker->get_theme_font_size("unit_font_size") == 13);
	for (int i = 0; i < 5; i++) {
		CHECK(test.get_field(i).unit->get_theme_font_size("font_size") == 13);
	}
	test.picker->add_theme_font_size_override("unit_font_size", 16);
	test.update();
	CHECK(test.get_field(4).unit->get_theme_font_size("font_size") == 16);
	CHECK(test.picker->get_combined_minimum_size().height == 102); // The names are 23 high instead of 18.
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-19: one number field per unit") {
	TestPicker test;
	CHECK(test.picker->get_value() == TimeSpan());
	CHECK(test.picker->get_min_value() == TimeSpan());
	CHECK(test.picker->get_max_value() == TimeSpan(999, 23, 59, 59, 999));
	CHECK(test.picker->is_editable());
	CHECK(test.picker->are_days_visible());
	CHECK(test.picker->are_hours_visible());
	CHECK(test.picker->are_minutes_visible());
	CHECK(test.picker->are_seconds_visible());
	CHECK(test.picker->are_milliseconds_visible());
	CHECK(test.get_numbers() == "0 0 0 0 0");
	CHECK(test.play("m 25 Enter") == "00:25:00");
	CHECK(test.picker->get_value() == MINUTES_25);
	CHECK(test.get_numbers() == "0 0 25 0 0");
	test.picker->set_value(TimeSpan(2, 3, 4, 5, 6));
	CHECK(test.get_numbers() == "2 3 4 5 6");
	CHECK(test.play("d+ h- x+") == "3.03:04:05.006000 3.02:04:05.006000 3.02:04:05.007000");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-19: focus of the first field") {
	TestPicker test;
	test.picker->focus_first_field();
	CHECK(test.get_field(0).line_edit->has_focus());
	test.show_fields("ms");
	test.picker->focus_first_field();
	CHECK(test.get_field(2).line_edit->has_focus());

	ErrorDetector errors;
	test.get_field(2).line_edit->release_focus();
	const Viewport *root = SceneTree::get_singleton()->get_root();
	test.picker->set_editable(false);
	test.picker->focus_first_field();
	CHECK(root->gui_get_focus_owner() == nullptr);
	test.picker->set_editable(true);
	test.picker->hide();
	test.picker->focus_first_field();
	CHECK(root->gui_get_focus_owner() == nullptr);
	test.picker->show();
	test.show_fields("");
	test.picker->focus_first_field();
	CHECK(root->gui_get_focus_owner() == nullptr);
	TimeSpanPicker *outside = memnew(TimeSpanPicker);
	outside->focus_first_field();
	memdelete(outside);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-20: too large a number carries over") {
	TestPicker test;
	CHECK(test.play("m 90 Enter") == "01:30:00");
	CHECK(test.get_numbers() == "0 1 30 0 0");
	CHECK(test.play("m 90 Tab") == "02:30:00"); // The hour stays.
	CHECK(test.get_numbers() == "0 2 30 0 0");
	test.picker->set_value(TimeSpan(0, 0, 59, 0, 0));
	CHECK(test.play("m+") == "01:00:00");
	CHECK(test.get_numbers() == "0 1 0 0 0");
	CHECK(test.play("m-") == "00:59:00");
	test.picker->set_value(TimeSpan(0, 23, 59, 59, 999));
	CHECK(test.play("x+") == "1.00:00:00");
	CHECK(test.get_numbers() == "1 0 0 0 0");
	test.picker->set_value(MINUTES_25);
	CHECK(test.play("s-") == "00:24:59"); // Borrows from the minutes.
	CHECK(test.get_numbers() == "0 0 24 59 0");
	CHECK(test.play("s Up") == "00:25:00");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-21: hidden fields") {
	TestPicker test;
	test.picker->set_value(TimeSpan(0, 1, 30, 0, 0));
	test.show_fields("hm");
	CHECK(test.get_numbers() == "1 30");
	CHECK(test.get_arrows() == "xx xx");
	test.show_fields("m");
	CHECK(test.get_numbers() == "90");
	CHECK(test.get_arrows() == "x x");
	test.show_fields("hs");
	CHECK(test.get_numbers() == "1 1800");
	CHECK(test.get_arrows() == "xx xx");
	CHECK(test.play("s 3600 Enter") == "02:00:00");
	CHECK(test.get_numbers() == "2 0");
	test.show_fields("m");
	CHECK(test.play("m 90 Enter") == "01:30:00");
	CHECK(test.get_numbers() == "90");
	CHECK(test.picker->are_minutes_visible());
	CHECK_FALSE(test.picker->are_days_visible());
	CHECK_FALSE(test.picker->are_hours_visible());
	CHECK_FALSE(test.picker->are_seconds_visible());
	CHECK_FALSE(test.picker->are_milliseconds_visible());

	CHECK(test.picker->get_configuration_warnings().size() == 0);
	test.show_fields("");
	CHECK(test.picker->get_configuration_warnings().size() == 1);
	CHECK(test.get_text() == "01:30:00");
	test.show_fields("dhmsx");
	CHECK(test.get_numbers() == "0 1 30 0 0");
	CHECK(test.picker->get_configuration_warnings().size() == 0);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-21: a rest that no field shows") {
	TestPicker test;
	test.picker->set_value(TimeSpan::from_microseconds(2400));
	CHECK(test.picker->get_value().total_microseconds == 2400);
	CHECK(test.get_numbers() == "0 0 0 0 2");
	CHECK(test.play("x+") == "00:00:00.003000");
	test.picker->set_value(TimeSpan::from_microseconds(2400));
	CHECK(test.play("x-") == "00:00:00.001000");

	test.show_fields("dhm");
	test.picker->set_value(TimeSpan(0, 0, 25, 30, 0));
	CHECK(test.get_text() == "00:25:30");
	CHECK(test.get_numbers() == "0 0 25");
	CHECK(test.play("m+") == "00:26:00");
	test.picker->set_value(TimeSpan(0, 0, 25, 30, 0));
	CHECK(test.play("h 1 Enter") == "01:25:00");
	test.picker->set_value(TimeSpan(0, 0, 0, 30, 0));
	CHECK(test.get_arrows() == "xxx ...");

	// A limit is reached exactly, also if the fields cannot show all of it.
	test.show_fields("m");
	test.picker->set_max_value(TimeSpan(0, 1, 30, 30, 0));
	CHECK(test.play("m 100 Enter") == "01:30:30");
	CHECK(test.get_numbers() == "90");
	CHECK(test.get_arrows() == ". x");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: arrows at the limits") {
	TestPicker test;
	CHECK(test.get_arrows() == "xxxxx .....");
	test.picker->set_value(MINUTES_25);
	CHECK(test.get_arrows() == "xxxxx ..xxx");
	test.picker->set_editable(false);
	CHECK(test.get_arrows() == "..... .....");
	test.picker->set_editable(true);
	CHECK(test.get_arrows() == "xxxxx ..xxx");

	const TimeSpan hours_2 = TimeSpan(0, 2, 0, 0, 0);
	test.set_limits(TimeSpan(), hours_2, MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_numbers() == "0 2 0 0 0");
	CHECK(test.get_arrows() == "..... .xxxx");
	test.picker->set_value(TimeSpan(0, 1, 59, 30, 0)); // A step never jumps to the limit.
	CHECK(test.get_arrows() == "...xx .xxxx");
	CHECK(test.play("m+ m Up") == "");
	CHECK(test.get_text() == "01:59:30");

	const TimeSpan minute = TimeSpan(0, 0, 1, 0, 0);
	test.set_limits(minute, TimeSpan(999, 23, 59, 59, 999), MINUTES_25);
	CHECK(test.play("m 0 Enter") == "00:01:00");
	CHECK(test.get_numbers() == "0 0 1 0 0");
	CHECK(test.get_arrows() == "xxxxx .....");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: numbers too large for a duration") {
	TestPicker test;
	ErrorDetector errors;
	const String digits = String("9").repeat(18);
	CHECK(test.play("d " + digits + " Enter") == "999.23:59:59.999000");
	CHECK(test.get_numbers() == "999 23 59 59 999");
	test.set_limits(TimeSpan(), TimeSpan::from_microseconds(INT64_MAX), TimeSpan(0, 1, 0, 0, 0));
	CHECK(test.play("d " + digits + " Enter") == "106751991.04:00:54.775807");
	CHECK(test.picker->get_value().total_microseconds == INT64_MAX);
	CHECK(test.get_arrows() == "..... xxxxx");
	test.picker->set_value(TimeSpan(106751991, 0, 0, 0, 0)); // Each number fits, their sum does not.
	CHECK(test.play("h 23 Enter") == "106751991.04:00:54.775807");
	CHECK(test.picker->get_value().total_microseconds == INT64_MAX);

	test.set_limits(TimeSpan::from_microseconds(INT64_MIN), TimeSpan(), TimeSpan::from_microseconds(INT64_MIN));
	CHECK(test.picker->get_value().total_microseconds == INT64_MIN);
	CHECK(test.get_numbers().begins_with("106751991 "));
	CHECK(test.get_arrows() == "..... xxxxx");
	test.picker->set_value(TimeSpan(0, -1, 0, 0, 0));
	CHECK(test.play("d " + digits + " Enter") == "-106751991.04:00:54.775808");
	CHECK(test.picker->get_value().total_microseconds == INT64_MIN);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: limits set by a script") {
	TestPicker test;
	ErrorDetector errors;
	const TimeSpan hour = TimeSpan(0, 1, 0, 0, 0);
	const TimeSpan hours_2 = TimeSpan(0, 2, 0, 0, 0);
	test.set_limits(hour, hours_2, TimeSpan(0, 3, 0, 0, 0));
	CHECK(test.picker->get_value() == hours_2);
	test.picker->set_value(TimeSpan());
	CHECK(test.picker->get_value() == hour);
	CHECK(test.get_numbers() == "0 1 0 0 0");
	test.picker->set_max_value(MINUTES_25); // Below the shortest one.
	CHECK(test.picker->get_max_value() == hour);
	CHECK(test.picker->get_min_value() == hour);
	test.picker->set_min_value(hours_2); // Above the longest one.
	CHECK(test.picker->get_min_value() == hours_2);
	CHECK(test.picker->get_max_value() == hours_2);
	CHECK(test.picker->get_value() == hours_2);
	CHECK(test.get_numbers() == "0 2 0 0 0");
	CHECK(test.get_arrows() == "..... .....");
	CHECK(test.play("") == "");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: the width fits the largest number") {
	TestPicker test;
	const double all[5] = { 999, 23, 59, 59, 999 };
	for (int i = 0; i < 5; i++) {
		CHECK(test.get_field(i).value->get_max() == all[i]);
	}
	test.show_fields("hs");
	CHECK(test.get_field(1).value->get_max() == 23999);
	CHECK(test.get_field(3).value->get_max() == 3599);
	test.picker->set_max_value(TimeSpan(0, 0, 2, 0, 0));
	CHECK(test.get_field(1).value->get_max() == 0);
	CHECK(test.get_field(3).value->get_max() == 120);
	test.picker->set_min_value(TimeSpan(0, -5, 0, 0, 0)); // Longer than the upper limit.
	CHECK(test.get_field(1).value->get_max() == 5);
	CHECK(test.get_field(3).value->get_max() == 3599);

	test.set_limits(TimeSpan(), TimeSpan(999, 23, 59, 59, 999), TimeSpan());
	test.show_fields("x");
	const float width = test.picker->get_combined_minimum_size().width;
	CHECK(width >= _get_text_width(test.get_field(4).line_edit, "86399999999"));
	CHECK(test.play("x 86399999999 Enter") == "999.23:59:59.999000");
	CHECK(test.picker->get_combined_minimum_size().width == width); // Nothing moves.
	test.show_fields("sx");
	CHECK(test.get_field(4).field->get_combined_minimum_size().width == 56);
}

TEST_CASE("[SceneTree][TimeSpanPicker] A negative duration keeps its sign") {
	TestPicker test;
	test.set_limits(TimeSpan(0, -5, 0, 0, 0), TimeSpan(0, 5, 0, 0, 0), TimeSpan(0, -2, 0, 0, 0));
	CHECK(test.get_numbers() == "0 2 0 0 0");
	CHECK(test.get_arrows() == ".xxxx .xxxx");
	CHECK(test.play("h+") == "-03:00:00"); // The number the player sees goes up.
	CHECK(test.play("h 1 Enter") == "-01:00:00");
	CHECK(test.play("m 90 Enter") == "-02:30:00");
	CHECK(test.play("h 9 Enter") == "-05:00:00");
	CHECK(test.get_arrows() == "..... .xxxx");
}

static void _set_minutes_10(const TimeSpan &p_value, TimeSpanPicker *p_picker) {
	p_picker->set_value(TimeSpan(0, 0, 10, 0, 0));
}
static void _hide_minutes(const TimeSpan &p_value, TimeSpanPicker *p_picker) {
	p_picker->set_minutes_visible(false);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-24: value_changed only for the player") {
	TestPicker test;
	CHECK(test.play("m+") == "00:01:00");
	CHECK(test.play("m 25 Enter") == "00:25:00");
	CHECK(test.play("m 26 Tab") == "00:26:00");
	CHECK(test.play("m 27 h#") == "00:27:00");
	CHECK(test.play("m 90 s+") == "01:30:00 01:30:01"); // The typed number counts before the arrow.

	test.picker->set_value(MINUTES_25);
	test.picker->set_min_value(TimeSpan(0, 1, 0, 0, 0));
	test.picker->set_min_value(TimeSpan());
	test.picker->set_max_value(MINUTES_25);
	test.picker->set_editable(false);
	test.picker->set_editable(true);
	test.show_fields("ms");
	test.show_fields("dhmsx");
	CHECK(test.play("") == "");
	CHECK(test.get_text() == "00:25:00");
	CHECK(test.play("m 180 Enter") == ""); // Already at the limit.
	CHECK(test.get_numbers() == "0 0 25 0 0");
	ErrorDetector errors;
	for (const char *text : { "abc", "-5", "1.5", "Backspace" }) {
		CAPTURE(text);
		CHECK(test.play(vformat("m %s Tab", text)) == "");
		CHECK(test.get_numbers() == "0 0 25 0 0");
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-24: a script changes the picker while the player types or in the signal") {
	TestPicker test;
	test.picker->set_value(MINUTES_25);
	CHECK(test.play("m 90") == "");
	test.picker->set_minutes_visible(false); // Takes the focus from the field, the open number is lost.
	CHECK(test.play("") == "");
	CHECK(test.get_text() == "00:25:00");
	test.picker->set_minutes_visible(true);
	CHECK(test.get_numbers() == "0 0 25 0 0");

	const Callable set_value = callable_mp_static(&_set_minutes_10).bind(test.picker);
	test.picker->connect("value_changed", set_value);
	CHECK(test.play("m 90 Enter") == "01:30:00");
	CHECK(test.get_text() == "00:10:00");
	CHECK(test.get_numbers() == "0 0 10 0 0");
	CHECK(test.play("m+") == "00:11:00");
	CHECK(test.get_numbers() == "0 0 10 0 0");
	test.picker->disconnect("value_changed", set_value);

	test.picker->connect("value_changed", callable_mp_static(&_hide_minutes).bind(test.picker));
	CHECK(test.play("m+") == "00:11:00");
	CHECK(test.get_numbers() == "0 0 660 0");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-28: switched off") {
	TestPicker test;
	test.picker->set_value(MINUTES_25);
	CHECK(test.play("m 90") == "");
	test.picker->set_editable(false);
	CHECK_FALSE(test.picker->is_editable());
	CHECK(test.play("m m# m+ m- Up") == "");
	CHECK(test.get_numbers() == "0 0 25 0 0");
	for (int i = 0; i < 5; i++) {
		CHECK_FALSE(test.get_field(i).line_edit->is_editable());
		CHECK_FALSE(test.get_field(i).line_edit->has_focus());
	}
	test.picker->set_value(TimeSpan(0, 1, 0, 0, 0));
	CHECK(test.get_numbers() == "0 1 0 0 0");
	CHECK(test.get_arrows() == "..... .....");
	test.picker->set_editable(true);
	CHECK(test.play("m+") == "01:01:00");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-30, REQ-31: names and tooltips") {
	TestPicker test;
	const char *expected[5][4] = {
		{ "Days", "Days", "One day more", "One day less" },
		{ "Hours", "Hours", "One hour more", "One hour less" },
		{ "Minutes", "Minutes", "One minute more", "One minute less" },
		{ "Seconds", "Seconds", "One second more", "One second less" },
		{ "Millisec.", "Milliseconds", "One millisecond more", "One millisecond less" },
	};
	for (int i = 0; i < 5; i++) {
		const TestField field = test.get_field(i);
		CHECK(field.unit->get_text() == expected[i][0]);
		CHECK(field.value->get_accessibility_name() == expected[i][1]);
		CHECK(field.up->get_tooltip_text() == expected[i][2]);
		CHECK(field.down->get_tooltip_text() == expected[i][3]);
	}
	CHECK(test.get_field(4).unit->get_tooltip_text() == "Milliseconds");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-30: German and Arabic") {
	TestPicker test;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	const char *keys[5] = { "Days", "Hours", "Minutes", "Seconds", "Millisec." };
	const char *german_names[5] = { "Tage", "Stunden", "Minuten", "Sekunden", "Millisekunden" }; // codespell:ignore tage
	const char *arabic_names[5] = { "أيام", "ساعات", "دقائق", "ثوان", "م ث" };
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	Ref<Translation> arabic;
	arabic.instantiate();
	arabic->set_locale("ar");
	for (int i = 0; i < 5; i++) {
		german->add_message(keys[i], german_names[i]);
		arabic->add_message(keys[i], String::utf8(arabic_names[i]));
	}
	translation_server->add_translation(german);
	translation_server->add_translation(arabic);

	translation_server->set_locale("de");
	test.update();
	const int seconds_width = MAX(56, int(Math::ceil(_get_text_width(test.get_field(3).unit, "Sekunden")))); // About 63, the font decides.
	CHECK(test.get_places() == vformat("0:56 60:56 120:56 180:%d %d:59", seconds_width, 184 + seconds_width));
	CHECK(test.picker->get_combined_minimum_size().width == 243 + seconds_width);

	translation_server->set_locale("ar");
	test.picker->set_size(Size2(480, 97)); // Wider than the fields: they stay on the left.
	test.update();
	CHECK(test.picker->is_layout_rtl());
	float right = test.picker->get_global_position().x - 4; // The window mirrors the place of the picker, not its fields.
	for (int i = 0; i < 5; i++) {
		const PickerNumberField *field = test.get_field(i).field;
		CHECK(field->atr(keys[i]) == String::utf8(arabic_names[i]));
		CHECK(field->get_global_position().x == right + 4);
		right = field->get_global_position().x + field->get_size().width;
	}

	translation_server->set_locale(old_locale);
	translation_server->remove_translation(german);
	translation_server->remove_translation(arabic);
}

TEST_CASE("[SceneTree][TimeSpanPicker] Saved in a scene and duplicated") {
	const TimeSpan rows[2][3] = {
		{ TimeSpan(1200, 0, 0, 0, 0), TimeSpan(2000, 0, 0, 0, 0), TimeSpan(1500, 0, 0, 0, 0) },
		{ TimeSpan(0, -5, 0, 0, 0), TimeSpan(0, -2, 0, 0, 0), TimeSpan(0, -3, 0, 0, 0) },
	};
	for (const TimeSpan *row : rows) {
		TimeSpanPicker *picker = memnew(TimeSpanPicker);
		picker->set_name("Picker");
		picker->set_min_value(row[0]);
		picker->set_max_value(row[1]);
		picker->set_value(row[2]);
		picker->set_days_visible(false);
		picker->set_editable(false);
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(picker) == OK);
		CHECK(scene->get_state()->get_node_count() == 1);
		for (Node *node : { scene->instantiate(), picker->duplicate() }) {
			TimeSpanPicker *copy = Object::cast_to<TimeSpanPicker>(node);
			REQUIRE(copy != nullptr);
			CHECK(copy->get_min_value() == row[0]);
			CHECK(copy->get_max_value() == row[1]);
			CHECK(copy->get_value() == row[2]);
			CHECK_FALSE(copy->are_days_visible());
			CHECK(copy->are_hours_visible());
			CHECK_FALSE(copy->is_editable());
			CHECK(copy->get_child_count(true) == 2); // `Fields` and `Limit`.
			CHECK(TestPicker::get_box(copy)->get_child_count(true) == 6); // `Sign` in its column and the fields.
			CHECK(Object::cast_to<Control>(TestPicker::get_box(copy)->get_child(0))->is_visible() == (row[0] < TimeSpan()));
			memdelete(copy);
		}
		memdelete(picker);
	}
}

static const TimeSpan HOUR = TimeSpan(0, 1, 0, 0, 0);
static const TimeSpan HOURS_2 = TimeSpan(0, 2, 0, 0, 0);
static const TimeSpan HOURS_5 = TimeSpan(0, 5, 0, 0, 0);
static const TimeSpan MINUS_HOUR = TimeSpan(0, -1, 0, 0, 0);
static const TimeSpan MINUS_HOURS_2 = TimeSpan(0, -2, 0, 0, 0);
static const TimeSpan MINUS_HOURS_5 = TimeSpan(0, -5, 0, 0, 0);

TEST_CASE("[SceneTree][TimeSpanPicker] Sizes of the minus button and the limit line as in the mockup") {
	TestPicker test;
	const Button *sign = test.get_sign();
	const Label *limit = test.get_limit();
	CHECK(sign->get_name() == StringName("Sign"));
	CHECK(limit->get_name() == StringName("Limit"));

	test.set_limits(TimeSpan(), HOURS_2, MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.picker->get_combined_minimum_size() == Size2(296, 124));
	CHECK(limit->get_position() == Point2(0, 101));
	CHECK(limit->get_size().height == 23);
	CHECK(limit->get_horizontal_alignment() == HORIZONTAL_ALIGNMENT_LEFT);
	CHECK(test.get_places() == "0:56 60:56 120:56 180:56 240:56");

	test.set_limits(MINUS_HOURS_2, HOURS_2, MINUS_HOURS_2);
	CHECK(test.picker->get_combined_minimum_size() == Size2(328, 97));
	CHECK(sign->get_global_rect() == Rect2(test.picker->get_global_position() + Point2(0, 24), Size2(28, 31)));
	CHECK(test.get_places() == "32:56 92:56 152:56 212:56 272:56");
	test.picker->add_theme_constant_override("buttons_height", 44);
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(328, 137));
	CHECK(sign->get_global_position().y == test.picker->get_global_position().y + 44);
	test.picker->add_theme_constant_override("buttons_height", -1); // The arrows are 8 high, as their icon needs.
	test.update();
	CHECK(sign->get_global_position().y == test.picker->get_global_position().y + 8);
	CHECK(sign->get_global_position().y == test.get_field(0).value->get_global_position().y);
	test.picker->remove_theme_constant_override("buttons_height");
	test.picker->set_min_value(TimeSpan());
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(296, 97));
	CHECK(test.get_places() == "0:56 60:56 120:56 180:56 240:56");
}

TEST_CASE("[SceneTree][TimeSpanPicker] Theme: the minus that is on") {
	TestPicker test;
	const Button *sign = test.get_sign();
	const Ref<StyleBoxFlat> style = test.picker->get_theme_stylebox("sign_pressed");
	const Color color = test.picker->get_theme_color("sign_pressed_font_color");
	REQUIRE(style.is_valid());
	CHECK(style->get_bg_color() == Color(0.875, 0.875, 0.875));
	CHECK(color == Color(0.1, 0.1, 0.1));

	test.set_limits(MINUS_HOURS_2, HOURS_2, MINUS_HOURS_2);
	CHECK(sign->is_pressed());
	for (const char *state : { "pressed", "hover_pressed" }) {
		CAPTURE(state);
		CHECK(sign->get_theme_stylebox(state) == style);
	}
	CHECK(sign->get_theme_color("font_pressed_color") == color);
	CHECK(sign->get_theme_color("font_hover_pressed_color") == color);
	CHECK(sign->get_theme_stylebox("normal") == test.picker->get_theme_stylebox("normal", "Button"));
	CHECK(sign->get_theme_stylebox("disabled") == test.picker->get_theme_stylebox("disabled", "Button"));

	test.picker->set_editable(false); // On and gray: the same color, half transparent.
	const Ref<StyleBoxFlat> dimmed = sign->get_theme_stylebox("disabled");
	REQUIRE(dimmed.is_valid());
	CHECK(dimmed->get_bg_color() == style->get_bg_color() * Color(1, 1, 1, 0.5));
	CHECK(sign->get_theme_color("font_disabled_color") == color * Color(1, 1, 1, 0.54));
	test.picker->set_value(HOURS_2);
	CHECK(sign->get_theme_stylebox("disabled") == test.picker->get_theme_stylebox("disabled", "Button"));

	Ref<StyleBoxFlat> own_style;
	own_style.instantiate();
	test.picker->add_theme_style_override("sign_pressed", own_style);
	test.picker->add_theme_color_override("sign_pressed_font_color", Color(1, 0, 0));
	CHECK(sign->get_theme_stylebox("pressed") == own_style);
	CHECK(sign->get_theme_color("font_pressed_color") == Color(1, 0, 0));
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-23: the minus button is there only with a shortest duration below zero") {
	TestPicker test;
	const Button *sign = test.get_sign();
	CHECK_FALSE(sign->is_visible_in_tree());
	test.set_limits(MINUS_HOURS_2, HOURS_2, TimeSpan());
	CHECK(sign->is_visible_in_tree());
	CHECK(sign->get_text() == String::utf8("\xE2\x88\x92"));
	CHECK(sign->get_tooltip_text() == "Make the duration negative");
	CHECK(sign->get_accessibility_name() == "Make the duration negative");
	CHECK_FALSE(sign->is_disabled());
	CHECK_FALSE(sign->is_pressed());
	CHECK(sign->get_focus_mode() == Control::FOCUS_ALL);
	test.picker->focus_first_field(); // Never the button.
	CHECK(test.get_field(0).line_edit->has_focus());

	test.picker->set_editable(false);
	CHECK(sign->is_disabled());
	CHECK(sign->get_focus_mode() == Control::FOCUS_NONE);
	CHECK(test.play("sign") == "");
	CHECK_FALSE(sign->is_pressed());
	test.picker->set_editable(true);
	CHECK_FALSE(sign->is_disabled());
	CHECK(sign->get_focus_mode() == Control::FOCUS_ALL);
	test.show_fields("");
	CHECK_FALSE(sign->is_visible_in_tree());
	test.show_fields("dhmsx");
	CHECK(sign->is_visible_in_tree());
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-23: every number is negative if the longest duration is not above zero") {
	TestPicker test;
	const Button *sign = test.get_sign();
	test.set_limits(MINUS_HOURS_2, TimeSpan(), TimeSpan());
	CHECK(sign->is_visible_in_tree());
	CHECK(sign->is_disabled());
	CHECK(sign->is_pressed());
	CHECK(sign->get_focus_mode() == Control::FOCUS_NONE);
	CHECK(test.get_arrows() == ".xxxx .....");
	CHECK(test.play("sign") == "");
	CHECK(sign->is_pressed());
	CHECK(test.play("m 1 Enter") == "-00:01:00");
	CHECK(test.play("m-") == "00:00:00");
	CHECK(test.play("m+") == "-00:01:00");

	test.set_limits(MINUS_HOURS_2, MINUS_HOUR, MINUS_HOUR);
	CHECK(sign->is_disabled());
	CHECK(sign->is_pressed());
	CHECK(test.get_arrows() == ".xxxx .....");
	CHECK(test.play("m 1 Enter") == "-01:01:00");
	CHECK(test.play("h 0 Enter") == "-01:00:00");
	CHECK(test.get_line() == "Longest: -01:00:00");

	test.set_limits(TimeSpan(), TimeSpan(), TimeSpan());
	CHECK(test.picker->get_max_value() == TimeSpan());
	CHECK_FALSE(sign->is_visible_in_tree());
	CHECK(test.play("m 2 Enter") == "");
	CHECK(test.get_line() == "Longest: 00:00:00");
}

static void _write_back(const TimeSpan &p_value, TimeSpanPicker *p_picker) {
	p_picker->set_value(p_value);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-23: at zero the button remembers the minus") {
	TestPicker test;
	const Button *sign = test.get_sign();
	test.set_limits(MINUS_HOURS_5, HOURS_5, TimeSpan());
	CHECK(test.play("sign") == "");
	CHECK(sign->is_pressed());
	CHECK(test.get_line() == "");
	CHECK(test.get_text() == "00:00:00");
	CHECK(test.play("h 2 Enter") == "-02:00:00");
	test.picker->set_value(TimeSpan());
	CHECK_FALSE(sign->is_pressed());
	CHECK(test.play("sign h+") == "-01:00:00");
	test.picker->set_value(TimeSpan());
	CHECK(test.play("sign sign h+") == "01:00:00");
	CHECK_FALSE(sign->is_pressed());

	// The player ends at zero, also if a script writes the value back.
	const Callable write_back = callable_mp_static(&_write_back).bind(test.picker);
	for (int i = 0; i < 2; i++) {
		CAPTURE(i);
		test.picker->set_value(MINUS_HOURS_2);
		CHECK(sign->is_pressed());
		CHECK(test.play("h 0 Enter m 30 Enter") == "00:00:00 -00:30:00");
		if (i == 0) {
			test.picker->connect("value_changed", write_back);
		}
	}
	test.picker->disconnect("value_changed", write_back);

	test.picker->set_value(TimeSpan());
	CHECK(test.play("sign") == "");
	test.picker->set_value(TimeSpan()); // The same value changes nothing.
	CHECK(sign->is_pressed());
	test.picker->set_value(HOUR);
	CHECK_FALSE(sign->is_pressed());
	CHECK(test.play("sign") == "-01:00:00");
	CHECK(test.play("sign") == "01:00:00");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-23: arrows change the number the player sees") {
	TestPicker test;
	const TimeSpan hours_12 = TimeSpan(0, 12, 0, 0, 0);
	test.set_limits(TimeSpan(0, -12, 0, 0, 0), hours_12, MINUS_HOURS_2);
	CHECK(test.get_numbers() == "0 2 0 0 0"); // As in the mockup.
	CHECK(test.get_arrows() == ".xxxx .xxxx");
	CHECK(test.get_sign()->is_pressed());
	CHECK(test.play("h+") == "-03:00:00");
	test.picker->set_value(MINUS_HOURS_2);
	CHECK(test.play("h-") == "-01:00:00");
	CHECK(test.play("h-") == "00:00:00");
	CHECK(test.get_arrows() == ".xxxx ....."); // Never crosses zero.
	CHECK(test.play("h+") == "-01:00:00");

	// At zero, up counts towards the limit of the sign.
	test.set_limits(MINUS_HOUR, HOURS_2, TimeSpan());
	CHECK(test.play("h+") == "01:00:00");
	CHECK(test.get_arrows() == ".xxxx .xxxx");
	test.picker->set_value(TimeSpan());
	CHECK(test.play("sign") == "");
	CHECK(test.get_arrows() == ".xxxx .....");
	CHECK(test.play("h+") == "-01:00:00");
	CHECK(test.get_arrows() == "..... .xxxx");
	test.set_limits(MINUS_HOUR, TimeSpan(2, 0, 0, 0, 0), TimeSpan());
	CHECK(test.get_arrows() == "xxxxx .....");
	CHECK(test.play("sign") == "");
	CHECK(test.get_arrows() == ".xxxx .....");
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-23: a switch of the sign beyond a limit") {
	TestPicker test;
	ErrorDetector errors;
	test.set_limits(MINUS_HOUR, HOURS_2, HOURS_2);
	CHECK(test.play("sign") == "-01:00:00");
	CHECK(test.get_line() == "Shortest: -01:00:00");
	CHECK(test.play("sign") == "01:00:00"); // Within the limits again.
	CHECK(test.get_line() == "");
	test.set_limits(MINUS_HOURS_2, HOUR, MINUS_HOURS_2);
	CHECK(test.play("sign") == "01:00:00");
	CHECK(test.get_line() == "Longest: 01:00:00");

	const TimeSpan shortest = TimeSpan::from_microseconds(INT64_MIN);
	test.set_limits(shortest, TimeSpan::from_microseconds(INT64_MAX), shortest);
	CHECK(test.play("sign") == "106751991.04:00:54.775807");
	CHECK(test.picker->get_value().total_microseconds == INT64_MAX);
	CHECK(test.get_line() == "Longest: 106751991.04:00:54.775807");

	test.set_limits(MINUS_HOURS_5, HOURS_5, HOUR);
	CHECK(test.play("h 3 sign") == "03:00:00 -03:00:00"); // The half typed number counts first.
	test.picker->set_value(TimeSpan::from_microseconds(2400));
	CHECK(test.play("sign") == "-00:00:00.002400"); // Keeps the rest that no field shows.
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: the line names the limit until the next change") {
	TestPicker test;
	ErrorDetector errors;
	const String longest = "Longest: 02:00:00";
	test.set_limits(TimeSpan(), HOURS_2, MINUTES_25);
	CHECK(test.get_line() == "");
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_line() == longest);
	CHECK(test.play("m abc Tab m Enter") == ""); // No change.
	CHECK(test.get_line() == longest);
	CHECK(test.play("h-") == "01:00:00");
	CHECK(test.get_line() == "");
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_line() == longest);
	CHECK(test.play("h 1 Enter") == "01:00:00");
	CHECK(test.get_line() == "");
	test.picker->set_value(TimeSpan(0, 3, 0, 0, 0)); // A script jumps without the line.
	CHECK(test.get_text() == "02:00:00");
	CHECK(test.get_line() == "");
	CHECK(test.play("m 180 Enter") == ""); // Already at the limit: no signal, but the line.
	CHECK(test.get_line() == longest);

	test.picker->set_value(HOURS_2); // The same values change nothing.
	test.picker->set_min_value(TimeSpan());
	test.picker->set_max_value(HOURS_2);
	CHECK(test.get_line() == longest);
	test.picker->set_value(MINUTES_25);
	CHECK(test.get_line() == "");
	CHECK(test.play("m 180 Enter") == "02:00:00");
	test.picker->set_max_value(HOURS_5);
	CHECK(test.get_line() == "");
	CHECK(test.play("d " + String("9").repeat(18) + " Enter") == "05:00:00");
	CHECK(test.get_line() == "Longest: 05:00:00");
	test.picker->set_min_value(HOUR);
	CHECK(test.get_line() == "");

	test.set_limits(TimeSpan(0, 0, 1, 0, 0), TimeSpan(999, 23, 59, 59, 999), MINUTES_25);
	CHECK(test.play("m 0 Enter") == "00:01:00");
	CHECK(test.get_line() == "Shortest: 00:01:00");
	test.set_limits(MINUS_HOURS_2, HOURS_2, MINUS_HOUR);
	CHECK(test.play("h 3 Enter") == "-02:00:00");
	CHECK(test.get_line() == "Shortest: -02:00:00");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: no old line when the picker opens again") {
	TestPicker test;
	test.set_limits(TimeSpan(), HOURS_2, MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.picker->is_limit_shown());
	test.picker->hide();
	CHECK_FALSE(test.picker->is_limit_shown());
	test.picker->show();
	test.update();
	CHECK(test.get_line() == "");

	CHECK(test.play("m 180") == ""); // Hidden with a half typed number.
	test.picker->hide();
	test.update();
	CHECK_FALSE(test.picker->is_limit_shown());
	test.picker->show();
	test.update();
	CHECK(test.get_line() == "");

	CHECK(test.play("m 180 Enter") == "");
	CHECK(test.picker->is_limit_shown());
	Node *parent = test.picker->get_parent();
	parent->remove_child(test.picker);
	CHECK_FALSE(test.picker->is_limit_shown());
	parent->add_child(test.picker);
}

TEST_CASE("[SceneTree][TimeSpanPicker] REQ-22: the line in another language") {
	TestPicker test;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	translation_server->set_locale("en"); // Else the language of the system.
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("Longest: %s", "Maximal: %s");
	german->add_message("Shortest: %s", "Minimal: %s");
	translation_server->add_translation(german);

	test.set_limits(TimeSpan(0, 0, 1, 0, 0), HOURS_2, MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_line() == "Longest: 02:00:00");
	translation_server->set_locale("de"); // While it is shown.
	test.update();
	CHECK(test.get_line() == "Maximal: 02:00:00");
	CHECK(test.play("h 0 Enter") == "00:01:00");
	CHECK(test.get_line() == "Minimal: 00:01:00");

	translation_server->set_locale(old_locale);
	translation_server->remove_translation(german);
}

TEST_CASE("[SceneTree][TimeSpanPicker] Enter calls the accept callback, but not right after a jump") {
	TestPicker test;
	InputMap::get_singleton()->action_add_event("ui_accept", TestFields::_pad_button(0, false)); // By default only keys.
	test.set_limits(TimeSpan(), HOURS_2, MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00"); // Without a callback nothing happens.
	test.picker->set_accept_callback(callable_mp_static(&TestPicker::_accept));

	test.picker->set_value(MINUTES_25);
	CHECK(test.play("m 180 Enter") == "02:00:00"); // As in a page: the first Enter also ends the typing,
	CHECK(test.play("Enter") == ""); // the second one starts it again.
	CHECK(test.play("Enter") == "!");

	test.picker->set_instant_keys(true); // As in a popup.
	test.picker->set_value(MINUTES_25);
	CHECK(test.play("s m 30 Enter") == "00:30:00 !");
	for (const char *accept : { "Enter", "pad0" }) {
		CAPTURE(accept);
		test.picker->set_value(MINUTES_25);
		CHECK(test.play(vformat("s m 180 %s", accept)) == "02:00:00");
		CHECK(test.picker->is_limit_shown());
		CHECK(test.play(accept) == "!");
		CHECK(test.play(vformat("s m 180 Tab %s", accept)) == ""); // Also in the next field.
		CHECK(test.play(accept) == "!");
	}
	CHECK(test.play("s m 180 Enter") == "");
	test.picker->set_value(MINUTES_25); // Hides the line, so there is nothing to read.
	CHECK(test.play("Enter") == "!");

	test.set_limits(MINUS_HOURS_2, HOURS_2, HOUR); // On the button Enter only switches the sign.
	test.get_sign()->grab_focus();
	CHECK(test.play("Enter") == "-01:00:00");
	CHECK(test.play("pad0") == "01:00:00");
}

// A button of 220 px at (200, 100) in a window of 800 x 600, as in the mockup, with 25 minutes.
struct TestButton {
	TimeSpanPickerButton *button = memnew(TimeSpanPickerButton);
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_window_size = root->get_size();
	static inline String reports; // Every emitted duration and `closed`.

	static void _value_changed(const TimeSpan &p_value, TimeSpanPickerButton *p_button) {
		CHECK(p_button->get_value() == p_value);
		CHECK(p_button->get_text() == p_value.to_text()); // The text comes before the signal.
		reports += p_value.to_text() + " ";
	}
	static void _popup_closed(TimeSpanPickerButton *p_button) {
		CHECK_FALSE(p_button->is_pressed());
		reports += "closed ";
	}

	TestButton() {
		reports = String();
		root->set_size(Size2i(800, 600));
		button->set_position(Point2(200, 100));
		button->set_custom_minimum_size(Size2(220, 0));
		button->set_value(MINUTES_25);
		button->connect("value_changed", callable_mp_static(&_value_changed).bind(button));
		button->connect("popup_closed", callable_mp_static(&_popup_closed).bind(button));
		root->add_child(button);
		InputMap::get_singleton()->action_add_event("ui_accept", TestFields::_pad_button(0, false)); // By default only keys.
		InputMap::get_singleton()->action_add_event("ui_cancel", TestFields::_pad_button(1, false));
		update();
	}
	~TestButton() {
		memdelete(button);
		root->set_size(old_window_size);
	}

	void update() const {
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0);
		MessageQueue::get_singleton()->flush();
	}
	TestField get_field(int p_index) const { return TestField{ Object::cast_to<PickerNumberField>(TestPicker::get_box(button->get_picker())->get_child(p_index + 1)) }; }
	Button *get_sign() const { return Object::cast_to<Button>(TestPicker::get_box(button->get_picker())->get_child(0)->get_child(1)); }
	bool is_open() const { return button->get_popup()->is_visible(); }
	Rect2i get_popup_rect() const { return Rect2i(button->get_popup()->get_position(), button->get_popup()->get_size()); }

	static void _click(const Point2 &p_position) {
		SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	}
	static void _click(const Control *p_control) { _click(p_control->get_screen_position() + p_control->get_size() / 2); }

	// `button`, `outside` and `sign` (the minus button) click there, `m` focuses a field, `m+` and `m-` click its arrows, `pad0` and `pad1` are A and B
	// of a gamepad, `Enter` and other names of keys. Everything else is typed. Returns the reports.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("dhmsx").find_char(word[0]);
			if (word == "button") {
				_click(button);
			} else if (word == "sign") {
				_click(get_sign());
			} else if (word == "outside") {
				_click(Point2(5, 5));
			} else if (word.begins_with("pad")) {
				_SEND_DISPLAYSERVER_EVENT(TestFields::_pad_button(word[3] - '0', true));
				_SEND_DISPLAYSERVER_EVENT(TestFields::_pad_button(word[3] - '0', false));
			} else if (index >= 0 && word.length() == 1) {
				get_field(index).field->focus_number();
			} else if (index >= 0) {
				_click(word[1] == '+' ? get_field(index).up : get_field(index).down);
			} else if (is_ascii_upper_case(word[0])) {
				TestFields::_key(find_keycode(word));
			} else {
				for (int i = 0; i < word.length(); i++) {
					TestFields::_key(Key(word[i]));
				}
			}
			MessageQueue::get_singleton()->flush();
		}
		update();
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}
};

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: look and places as in the mockup") {
	TestButton test;
	CHECK(test.button->get_text() == "00:25:00");
	CHECK(test.button->get_size() == Size2(220, 31));
	CHECK(test.button->get_text_alignment() == HORIZONTAL_ALIGNMENT_LEFT);
	CHECK(test.button->get_icon_alignment() == HORIZONTAL_ALIGNMENT_RIGHT);
	CHECK(test.button->get_theme_icon("icon") == test.button->get_theme_icon("arrow", "OptionButton"));
	for (const char *style : { "normal", "hover", "pressed", "disabled" }) {
		CAPTURE(style);
		CHECK(test.button->get_theme_stylebox(style) == test.button->get_theme_stylebox(style, "OptionButton"));
	}

	CHECK(test.play("button") == "");
	CHECK(test.is_open());
	CHECK(test.button->is_pressed());
	CHECK(test.get_popup_rect() == Rect2i(154, 131, 312, 113)); // In the middle below the button, without a gap.
	const Ref<StyleBox> panel = test.button->get_popup()->get_theme_stylebox("panel");
	for (const Side side : { SIDE_LEFT, SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM }) {
		CHECK(panel->get_margin(side) == 8);
	}
	CHECK(test.get_field(0).line_edit->has_focus());
	// The focus ring reaches 2 px beyond the field, into the margin of the popup.
	CHECK_FALSE(Object::cast_to<Control>(test.button->get_picker()->get_parent())->is_clipping_contents());

	test.button->set_max_value(HOURS_2);
	test.update();
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_popup_rect() == Rect2i(154, 131, 312, 140)); // With the line.
	CHECK(test.play("h-") == "01:00:00");
	CHECK(test.get_popup_rect() == Rect2i(154, 131, 312, 113));
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: first visible field, above the button and in a narrow window") {
	TestButton test;
	test.button->set_days_visible(false);
	test.button->set_hours_visible(false);
	CHECK(test.play("button") == "");
	CHECK(test.get_field(2).line_edit->has_focus());
	CHECK_FALSE(test.get_field(0).field->is_visible());
	CHECK(test.play("Enter") == "closed");

	test.button->set_days_visible(true);
	test.button->set_hours_visible(true);
	test.button->set_max_value(HOURS_2);
	test.button->set_position(Point2(200, 560));
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect() == Rect2i(154, 447, 312, 113));
	CHECK(test.play("m 180 Enter") == "02:00:00");
	CHECK(test.get_popup_rect() == Rect2i(154, 420, 312, 140)); // It grows away from the button.
	CHECK(test.play("Enter") == "closed");

	test.root->set_size(Size2i(300, 600));
	test.button->set_position(Point2(80, 100)); // In the middle below it, the popup would start at 40.
	CHECK(test.play("button") == "");
	ScrollContainer *scroll = Object::cast_to<ScrollContainer>(test.button->get_picker()->get_parent());
	REQUIRE(scroll != nullptr);
	CHECK(test.get_popup_rect().position == Point2i(0, 131));
	CHECK(test.get_popup_rect().size.width == 300);
	CHECK(test.get_popup_rect().size.height > 113); // Room for the scroll bar.
	CHECK(scroll->is_clipping_contents());
	CHECK(scroll->get_h_scroll() == 0);
	CHECK(test.play("x") == "");
	CHECK(scroll->get_h_scroll() > 0);
	CHECK(test.play("Enter") == "closed");

	test.root->set_size(Size2i(800, 600)); // Wide again.
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect().size == Size2i(312, 113));
	CHECK_FALSE(scroll->is_clipping_contents());
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: Enter, A and a click outside keep the duration") {
	TestButton test;
	CHECK(test.play("button m 30 Enter") == "00:30:00 closed");
	CHECK_FALSE(test.is_open());
	CHECK(test.play("button m+ m+ pad0") == "00:31:00 00:32:00 closed");
	CHECK(test.play("button m- outside") == "00:31:00 closed");
	CHECK(test.play("button m 40 outside") == "00:40:00 closed"); // A half typed number counts.
	CHECK(test.play("button m 50 button") == "00:50:00 closed"); // The button closes its popup too.
	CHECK_FALSE(test.is_open());
	CHECK_FALSE(test.button->is_pressed());
	CHECK(test.play("button m+") == "00:51:00");
	test.button->get_popup()->hide();
	CHECK(test.play("") == "closed");
	CHECK(test.button->get_text() == "00:51:00");

	test.button->grab_focus();
	for (const char *accept : { "Enter", "pad0" }) {
		CAPTURE(accept);
		CHECK(test.play(accept) == "");
		CHECK(test.is_open());
		CHECK(test.play(accept) == "closed");
		CHECK_FALSE(test.is_open()); // Letting the key go does not open it again.
	}
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] A press by a shortcut opens the popup after a click that ended beside the button") {
	TestButton test;
	CHECK(test.play("button") == "");
	REQUIRE(test.is_open());
	const Point2 on_button = test.button->get_screen_position() + test.button->get_size() / 2;
	SEND_GUI_MOUSE_MOTION_EVENT(on_button, MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_EVENT(on_button, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(5, 5), MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(5, 5), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	CHECK(test.play("") == "closed");
	CHECK_FALSE(test.is_open());

	test.button->press(); // As a shortcut and a screen reader do.
	test.update();
	CHECK(test.is_open());
	CHECK(test.button->is_pressed());
	CHECK(test.play("Enter") == "closed");
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: after a jump, Enter and A leave the popup open once") {
	TestButton test;
	test.button->set_max_value(HOURS_2);
	for (const char *accept : { "Enter", "pad0" }) {
		CAPTURE(accept);
		test.button->set_value(MINUTES_25);
		CHECK(test.play(vformat("button m 180 %s", accept)) == "02:00:00");
		CHECK(test.is_open());
		CHECK(test.button->get_picker()->is_limit_shown());
		CHECK(test.play(accept) == "closed");
		CHECK_FALSE(test.is_open());
	}
	CHECK(test.play("button") == "");
	CHECK_FALSE(test.button->get_picker()->is_limit_shown());
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: Esc and B bring the old duration back") {
	TestButton test;
	for (const char *cancel : { "Escape", "pad1" }) {
		CAPTURE(cancel);
		CHECK(test.play(vformat("button m+ m+ %s", cancel)) == "00:26:00 00:27:00 00:25:00 closed");
		CHECK_FALSE(test.is_open());
		CHECK(test.button->get_text() == "00:25:00");
		CHECK(test.button->get_picker()->get_value() == MINUTES_25);
		CHECK(test.play(vformat("button %s", cancel)) == "closed");
		CHECK(test.play(vformat("button m 90 %s", cancel)) == "closed"); // A half typed number is dropped.
		CHECK(test.button->get_picker()->get_value() == MINUTES_25);
		CHECK(test.play("button m+ Enter") == "00:26:00 closed"); // The next opening keeps again.
		test.button->set_value(MINUTES_25);
	}

	CHECK(test.play("button") == "");
	test.button->set_value(HOUR); // A script, while the popup is open.
	CHECK(test.get_field(1).line_edit->get_text() == "1");
	CHECK(test.play("Escape") == "00:25:00 closed");
	CHECK(test.play("button") == "");
	test.button->set_max_value(TimeSpan(0, 0, 10, 0, 0));
	CHECK(test.play("Escape") == "closed"); // The old duration is not allowed any more.
	CHECK(test.button->get_text() == "00:10:00");
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: Esc and the next opening take back a minus at zero") {
	TestButton test;
	test.button->set_min_value(MINUS_HOURS_2);
	test.button->set_max_value(HOURS_2);
	test.button->set_value(TimeSpan());
	for (const char *close : { "Escape", "pad1", "outside" }) {
		CAPTURE(close);
		CHECK(test.play("button sign") == "");
		CHECK(test.get_sign()->is_pressed());
		CHECK(test.play(close) == "closed");
		CHECK(test.play("button") == "");
		CHECK_FALSE(test.get_sign()->is_pressed());
		CHECK(test.play("h 1 Enter") == "01:00:00 closed");
		test.button->set_value(TimeSpan());
	}
}

static void _remove_button(const TimeSpan &p_value, TimeSpanPickerButton *p_button) {
	p_button->get_parent()->remove_child(p_button);
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] A script removes the button in value_changed while the popup closes") {
	TestButton test;
	const Callable remove = callable_mp_static(&_remove_button).bind(test.button);
	test.button->connect("value_changed", remove);
	CHECK(test.play("button m 40 outside") == "00:40:00 closed"); // Closed once.
	CHECK_FALSE(test.button->is_inside_tree());
	CHECK_FALSE(test.button->is_pressed());
	test.button->disconnect("value_changed", remove);
	test.root->add_child(test.button);
	test.update();
	CHECK_FALSE(test.is_open());
	CHECK(test.play("button m+ Enter") == "00:41:00 closed");
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] A popup opened by a script outside of the tree") {
	TestButton test;
	test.root->remove_child(test.button);
	ERR_PRINT_OFF; // Window reports the wrong use.
	test.button->get_popup()->popup();
	ERR_PRINT_ON;
	CHECK_FALSE(test.button->is_pressed());
	test.root->add_child(test.button);
	test.update();
	CHECK_FALSE(test.is_open()); // It does not come with the button.
	CHECK(test.play("button m+ Enter") == "00:26:00 closed");
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] REQ-26: switched off, hidden or removed") {
	TestButton test;
	test.button->set_disabled(true);
	CHECK(test.play("button") == "");
	CHECK(test.button->get_child_count(true) == 0); // Nothing is created before it is needed.
	test.button->set_disabled(false);

	CHECK(test.play("button m+") == "00:26:00");
	test.button->hide();
	CHECK(test.play("") == "closed");
	CHECK_FALSE(test.is_open());
	test.button->show();
	test.update();

	CHECK(test.play("button m+") == "00:27:00");
	test.root->remove_child(test.button);
	CHECK(test.play("") == "closed");
	test.root->add_child(test.button);
	test.update();
	CHECK_FALSE(test.is_open());
	CHECK_FALSE(test.button->is_pressed());
	CHECK(test.play("button m+ Enter") == "00:28:00 closed");
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] Properties set by a script") {
	TestButton test;
	test.button->set_text("25 min");
	test.button->set_value(MINUTES_25);
	CHECK(test.button->get_text() == "25 min"); // Only a new duration writes the text.
	test.button->set_value(TimeSpan(1000, 0, 0, 0, 0));
	CHECK(test.button->get_text() == "999.23:59:59.999000");
	test.button->set_max_value(HOURS_2);
	CHECK(test.button->get_text() == "02:00:00");
	test.button->set_min_value(HOURS_5); // Raises the longest one too.
	CHECK(test.button->get_max_value() == HOURS_5);
	CHECK(test.button->get_text() == "05:00:00");
	test.button->set_max_value(HOUR); // Below the shortest one.
	CHECK(test.button->get_max_value() == HOURS_5);
	test.button->set_min_value(MINUS_HOURS_2);
	test.button->set_value(MINUS_HOURS_5);
	CHECK(test.button->get_text() == "-02:00:00");
	test.button->set_seconds_visible(false);

	TimeSpanPicker *picker = test.button->get_picker(); // Created only now.
	REQUIRE(picker != nullptr);
	CHECK(test.button->get_popup()->is_ancestor_of(picker));
	CHECK(picker->get_min_value() == MINUS_HOURS_2);
	CHECK(picker->get_max_value() == HOURS_5);
	CHECK(picker->get_value() == MINUS_HOURS_2);
	CHECK_FALSE(picker->are_seconds_visible());
	CHECK(picker->are_minutes_visible());

	picker->set_max_value(HOUR); // The button overwrites it.
	picker->set_minutes_visible(false);
	CHECK(test.play("button Enter") == "closed");
	CHECK(picker->get_max_value() == HOURS_5);
	CHECK(picker->are_minutes_visible());
	test.button->set_milliseconds_visible(false);
	CHECK_FALSE(picker->are_milliseconds_visible());
	CHECK(test.play("") == ""); // No signal for a script.
}

TEST_CASE("[SceneTree][TimeSpanPickerButton] Saved in a scene and duplicated") {
	TimeSpanPickerButton *button = memnew(TimeSpanPickerButton);
	CHECK(button->get_text() == "00:00:00");
	button->set_name("Button");
	button->set_min_value(TimeSpan(1200, 0, 0, 0, 0));
	button->set_max_value(TimeSpan(2000, 0, 0, 0, 0));
	button->set_value(TimeSpan(1500, 0, 0, 0, 0));
	button->set_hours_visible(false);
	button->get_popup();
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(button) == OK);
	CHECK(scene->get_state()->get_node_count() == 1);
	for (int i = 0; i < scene->get_state()->get_node_property_count(0); i++) {
		CHECK(scene->get_state()->get_node_property_name(0, i) != StringName("text"));
	}
	for (Node *node : { scene->instantiate(), button->duplicate() }) {
		TimeSpanPickerButton *copy = Object::cast_to<TimeSpanPickerButton>(node);
		REQUIRE(copy != nullptr);
		CHECK(copy->get_min_value() == TimeSpan(1200, 0, 0, 0, 0));
		CHECK(copy->get_max_value() == TimeSpan(2000, 0, 0, 0, 0));
		CHECK(copy->get_value() == TimeSpan(1500, 0, 0, 0, 0));
		CHECK(copy->get_text() == "1500.00:00:00");
		CHECK_FALSE(copy->are_hours_visible());
		CHECK(copy->are_days_visible());
		CHECK(copy->get_child_count(true) == 0);
		memdelete(copy);
	}
	memdelete(button);
}

} // namespace TestTimeSpanPicker

#endif // ADVANCED_GUI_DISABLED
