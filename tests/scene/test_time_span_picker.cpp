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
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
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
	const float expected[2][5] = { { 32, 36, 71, 107, 130 }, { 44, 48, 83, 131, 154 } }; // Arrow, y of Value, Down, Unit, whole field.
	for (const float *row : expected) {
		a.field->set_buttons_height(row[0]);
		fields.b.field->set_buttons_height(row[0]);
		fields.act("");
		CHECK(a.up->get_rect() == Rect2(0, 0, a.field->get_size().width, row[0]));
		CHECK(a.value->get_rect() == Rect2(0, row[1], a.field->get_size().width, 31));
		CHECK(a.down->get_rect() == Rect2(0, row[2], a.field->get_size().width, row[0]));
		CHECK(a.unit->get_rect() == Rect2(0, row[3], a.field->get_size().width, 23));
		CHECK(a.field->get_combined_minimum_size().height == row[4]);
	}
	a.field->set_buttons_height(-1); // The icon and the margins of the button.
	CHECK(a.up->get_combined_minimum_size().height == 16);
	CHECK(a.up->get_button_icon() == a.field->get_theme_icon("up", "SpinBox"));
	CHECK(a.down->get_button_icon() == a.field->get_theme_icon("down", "SpinBox"));
	CHECK(a.value->get_theme_icon("up_disabled")->get_size() == Size2()); // Nothing behind the number.
	CHECK(a.line_edit->get_size() == a.value->get_size());
}

TEST_CASE("[SceneTree][PickerNumberField] Width of numbers and units") {
	TestFields fields;
	const TestField &a = fields.a;
	const float margins = a.line_edit->get_theme_stylebox("normal")->get_minimum_size().width;
	const float width = Math::ceil(4 * a.line_edit->get_theme_font("font")->get_char_size('W', a.line_edit->get_theme_font_size("font_size")).x + margins);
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
	MESSAGE("Width, picture | font: field 68 | ", width, ", Sekunden 77 | ", seconds_width, ", Millisekunden 72 | ", a.field->get_size().width);
	CHECK(fields.b.field->get_size().width == MAX(width, seconds_width));
	CHECK(a.field->get_size().width == MAX(width, 72));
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

} // namespace TestTimeSpanPicker

#endif // ADVANCED_GUI_DISABLED
