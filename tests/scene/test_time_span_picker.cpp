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
#include "scene/gui/time_span_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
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
	const float width = 68; // As in the mockup: five fields fit a screen of 360 px.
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
	MESSAGE("Width, picture | font: Sekunden 77 | ", seconds_width, ", Millisekunden 72 | ", a.field->get_size().width);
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

// A picker in the window. The player's actions go to the inner nodes, as with a mouse and a keyboard.
struct TestPicker {
	TimeSpanPicker *picker = memnew(TimeSpanPicker);
	static inline String reports; // Every emitted duration.

	static void _value_changed(const TimeSpan &p_value) { reports += p_value.to_text() + " "; }

	TestPicker() {
		reports = String();
		picker->connect("value_changed", callable_mp_static(&_value_changed));
		SceneTree::get_singleton()->get_root()->add_child(picker);
		update();
	}
	~TestPicker() { memdelete(picker); }

	static HBoxContainer *get_box(const TimeSpanPicker *p_picker) { return Object::cast_to<HBoxContainer>(p_picker->get_child(0, true)); }
	TestField get_field(int p_index) const { return TestField{ Object::cast_to<PickerNumberField>(get_box(picker)->get_child(p_index)) }; }
	void update() const {
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0);
		MessageQueue::get_singleton()->flush();
	}

	void set_limits(const TimeSpan &p_min, const TimeSpan &p_max, const TimeSpan &p_value) const {
		picker->set_min_value(p_min);
		picker->set_max_value(p_max);
		picker->set_value(p_value);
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

	// `m` focus, `m+` `m-` `m#` click an arrow or the number, `Enter` and other names of keys. Everything else is typed.
	// Returns the reports.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("dhmsx").find_char(word[0]);
			if (index >= 0 && word.length() == 1) {
				get_field(index).field->focus_number();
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
	CHECK(test.picker->get_combined_minimum_size() == Size2(356, 130));
	CHECK(test.get_places() == "0:68 72:68 144:68 216:68 288:68");
	const char *names[5] = { "Days", "Hours", "Minutes", "Seconds", "Milliseconds" };
	CHECK(TestPicker::get_box(test.picker)->get_name() == StringName("Fields"));
	for (int i = 0; i < 5; i++) {
		CHECK(test.get_field(i).field->get_name() == StringName(names[i]));
	}
	test.show_fields("hm");
	CHECK(test.picker->get_combined_minimum_size() == Size2(140, 130));
	CHECK(test.get_places() == "0:68 72:68");
	test.show_fields("m");
	CHECK(test.picker->get_combined_minimum_size() == Size2(68, 130));
	test.picker->set_size(Size2(500, 200)); // The fields stay on the left and keep their width.
	test.update();
	CHECK(test.get_places() == "0:68");
}

TEST_CASE("[SceneTree][TimeSpanPicker] Theme: height of the arrows") {
	TestPicker test;
	CHECK(test.picker->get_theme_constant("buttons_height") == 32);
	test.picker->add_theme_constant_override("buttons_height", 44);
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(356, 154));
	test.picker->add_theme_constant_override("buttons_height", -1); // As high as the icon needs.
	test.update();
	CHECK(test.get_field(0).up->get_size().height == 16);
	test.picker->remove_theme_constant_override("buttons_height");
	test.update();
	CHECK(test.picker->get_combined_minimum_size() == Size2(356, 130));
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
	CHECK(test.get_field(4).field->get_combined_minimum_size().width == 68);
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
	CHECK(test.get_places() == "0:68 72:68 144:68 216:77 297:72");
	CHECK(test.picker->get_combined_minimum_size().width == 369);

	translation_server->set_locale("ar");
	test.picker->set_size(Size2(480, 130)); // Wider than the fields: they stay on the left.
	test.update();
	CHECK(test.picker->is_layout_rtl());
	float right = -4;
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
			CHECK(copy->get_child_count(true) == 1);
			CHECK(TestPicker::get_box(copy)->get_child_count(true) == 5);
			memdelete(copy);
		}
		memdelete(picker);
	}
}

} // namespace TestTimeSpanPicker

#endif // ADVANCED_GUI_DISABLED
