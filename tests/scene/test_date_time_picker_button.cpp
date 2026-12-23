/**************************************************************************/
/*  test_date_time_picker_button.cpp                                      */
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

TEST_FORCE_LINK(test_date_time_picker_button)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/keyboard.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/gui/date_time_picker.h"
#include "scene/gui/date_time_picker_button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/popup.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestDateTimePickerButton {

static constexpr int64_t UTC = DateTime::UTC;

static DateTime _utc(int64_t p_day, int64_t p_hour, int64_t p_minute, int64_t p_second = 0) {
	return DateTime::from_parts(2026, 12, p_day, p_hour, p_minute, p_second, UTC);
}

// A button of 250 px at (200, 100) in a window of 800 x 600, in UTC, with 24 December 2026, 18:30 as in the mockup.
struct TestButton {
	DateTimePickerButton *button = memnew(DateTimePickerButton);
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_window_size = root->get_size();
	static inline String reports; // Every emitted date and `closed`.

	static String _to_text(const DateTime &p_date) { return p_date.is_empty() ? String("-") : p_date.format("dd|HH:mm:ss", UTC); }
	static void _value_changed(const DateTime &p_value, DateTimePickerButton *p_button) {
		CHECK(p_button->get_value() == p_value);
		if (p_button->get_text_format().is_empty() && !p_value.is_empty()) {
			CHECK(p_button->get_text().begins_with(p_value.format("d MMMM yyyy", UTC))); // The text comes before the signal.
		}
		reports += _to_text(p_value) + " ";
	}
	static void _popup_closed(DateTimePickerButton *p_button) {
		CHECK_FALSE(p_button->is_pressed());
		reports += "closed ";
	}

	static Ref<InputEventJoypadButton> _pad_button(int p_button, bool p_pressed) {
		Ref<InputEventJoypadButton> event;
		event.instantiate();
		event->set_button_index(JoyButton(p_button));
		event->set_pressed(p_pressed);
		return event;
	}

	TestButton() {
		reports = String();
		root->set_size(Size2i(800, 600));
		button->set_position(Point2(200, 100));
		button->set_custom_minimum_size(Size2(250, 0));
		button->set_offset_minutes(UTC);
		button->set_value(_utc(24, 18, 30));
		button->connect("value_changed", callable_mp_static(&_value_changed).bind(button));
		button->connect("popup_closed", callable_mp_static(&_popup_closed).bind(button));
		root->add_child(button);
		InputMap::get_singleton()->action_add_event("ui_accept", _pad_button(0, false)); // By default only keys.
		InputMap::get_singleton()->action_add_event("ui_cancel", _pad_button(1, false));
		update();
	}
	~TestButton() {
		memdelete(button);
		root->set_size(old_window_size);
	}

	void update() const {
		for (int i = 0; i < 3; i++) { // The height of the picker follows its width one pass later.
			MessageQueue::get_singleton()->flush();
			SceneTree::get_singleton()->process(0);
		}
		MessageQueue::get_singleton()->flush();
	}
	Control *get_content() const { return Object::cast_to<Control>(button->get_picker()->get_child(0, true)); }
	PickerNumberField *get_field(int p_index) const {
		static constexpr const char *NAMES[3] = { "Hour", "Minute", "Second" };
		return Object::cast_to<PickerNumberField>(get_content()->get_child(1)->get_node(NodePath(NAMES[p_index])));
	}
	LineEdit *get_line_edit(int p_index) const { return Object::cast_to<SpinBox>(get_field(p_index)->get_child(1, false))->get_line_edit(); }
	Button *get_cell(int p_index) const { return Object::cast_to<Button>(get_content()->get_child(0)->get_child(1)->get_child(7 + p_index)); }
	Control *get_time_button(const char *p_path) const { return Object::cast_to<Control>(get_content()->get_child(1)->get_node(NodePath(p_path))); }
	ScrollContainer *get_scroll() const { return Object::cast_to<ScrollContainer>(button->get_picker()->get_parent()); }
	bool is_open() const { return button->get_popup()->is_visible(); }
	Rect2i get_popup_rect() const { return Rect2i(button->get_popup()->get_position(), button->get_popup()->get_size()); }

	static void _click(const Point2 &p_position) {
		SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	}
	static void _click(const Control *p_control) { _click(p_control->get_screen_position() + p_control->get_size() / 2); }
	static void _key(Key p_key) {
		SEND_GUI_KEY_EVENT(p_key);
		SEND_GUI_KEY_UP_EVENT(p_key);
	}

	// `button`, `outside`, `clear` and `next` (the next month) click there, `d25` clicks a cell of the calendar, `h` `m`
	// focus a field, `h+` `h-` click its arrows, `pad0` and `pad1` are A and B of a gamepad, `Enter` and other names of
	// keys. Everything else is typed. Returns the reports.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("hms").find_char(word[0]);
			if (word == "button") {
				_click(button);
			} else if (word == "outside") {
				_click(Point2(5, 5));
			} else if (word == "clear") {
				_click(get_time_button("ButtonsBox/Buttons/Clear"));
			} else if (word == "next") {
				_click(Object::cast_to<Control>(get_content()->get_child(0)->get_child(0)->get_child(3)));
			} else if (word.begins_with("pad")) {
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', true));
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', false));
			} else if (word[0] == 'd') {
				_click(get_cell(word.trim_prefix("d").to_int()));
			} else if (index >= 0 && word.length() == 1) {
				get_field(index)->focus_number();
			} else if (index >= 0) {
				_click(Object::cast_to<Control>(get_field(index)->get_child(word[1] == '+' ? 0 : 2, false)));
			} else if (is_ascii_upper_case(word[0])) {
				_key(find_keycode(word));
			} else {
				for (int i = 0; i < word.length(); i++) {
					_key(Key(word[i]));
				}
			}
			update(); // An open popup takes its place first.
		}
		update();
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}
};

TEST_CASE("[SceneTree][DateTimePickerButton] Look and places as in the mockup") {
	TestButton test;
	CHECK(test.button->get_text() == "24 December 2026, 18:30");
	CHECK(test.button->get_size() == Size2(250, 31));
	CHECK(test.button->get_text_alignment() == HORIZONTAL_ALIGNMENT_LEFT);
	CHECK(test.button->get_icon_alignment() == HORIZONTAL_ALIGNMENT_RIGHT);
	CHECK(test.button->get_theme_icon("icon") == test.button->get_theme_icon("arrow", "OptionButton"));
	for (const char *style : { "normal", "hover", "pressed", "disabled" }) {
		CAPTURE(style);
		CHECK(test.button->get_theme_stylebox(style) == test.button->get_theme_stylebox(style, "OptionButton"));
	}
	CHECK(test.button->get_child_count(true) == 0); // Nothing is created before it is needed.

	CHECK(test.play("button") == "");
	CHECK(test.is_open());
	CHECK(test.button->is_pressed());
	CHECK(test.get_popup_rect() == Rect2i(192, 131, 265, 312)); // In the middle below the button, without a gap.
	CHECK(test.button->get_picker()->get_size() == Size2(249, 296));
	CHECK(test.get_cell(24)->has_focus());
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());

	test.button->set_max_value(_utc(24, 20, 0));
	CHECK(test.play("h 23 Enter") == "24|20:00:00");
	CHECK(test.get_popup_rect().size.width == 265);
	CHECK(test.get_popup_rect().size.height > 312); // With the line.
	CHECK(test.play("h-") == "24|19:00:00");
	CHECK(test.get_popup_rect() == Rect2i(192, 131, 265, 312));
}

TEST_CASE("[SceneTree][DateTimePickerButton] Above the button, in a low and in a small window") {
	TestButton test;
	test.button->set_position(Point2(200, 560));
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect() == Rect2i(192, 248, 265, 312));
	CHECK(test.play("Escape") == "closed");

	test.root->set_size(Size2i(640, 360)); // Just high enough.
	test.button->set_position(Point2(195, 10));
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect() == Rect2i(187, 41, 265, 312));
	CHECK(test.play("Escape") == "closed");

	test.root->set_size(Size2i(640, 300)); // The time beside the calendar.
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect() == Rect2i(93, 41, 453, 225));
	CHECK(test.get_field(0)->get_global_position().y == test.get_content()->get_global_position().y);
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());
	CHECK(test.play("Escape") == "closed");

	test.root->set_size(Size2i(250, 200)); // It scrolls.
	test.button->set_position(Point2(0, 0));
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect() == Rect2i(0, 0, 250, 200));
	CHECK(test.get_scroll()->is_clipping_contents());
	test.get_field(1)->focus_number();
	test.update();
	CHECK(test.get_scroll()->get_v_scroll() > 0);
	CHECK(test.play("Escape") == "closed");

	test.root->set_size(Size2i(800, 600)); // Large again.
	CHECK(test.play("button") == "");
	CHECK(test.get_popup_rect().size == Size2i(265, 312));
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());
}

TEST_CASE("[SceneTree][DateTimePickerButton] REQ-26: Enter, A and a click outside keep the date") {
	TestButton test;
	for (const char *accept : { "Enter", "pad0" }) {
		CAPTURE(accept);
		test.button->set_value(_utc(24, 18, 30));
		CHECK(test.play(vformat("button %s", accept)) == "closed"); // On the picked day.
		CHECK_FALSE(test.is_open());
		CHECK(test.play(vformat("button Right %s", accept)) == "25|18:30:00"); // Another day is picked first.
		CHECK(test.is_open());
		CHECK(test.play(accept) == "closed");
		CHECK(test.play(vformat("button h+ %s", accept)) == "25|19:30:00 closed");
		test.button->grab_focus();
		CHECK(test.play(accept) == "");
		CHECK(test.is_open());
		CHECK(test.play(accept) == "closed");
		CHECK_FALSE(test.is_open()); // Letting the key go does not open it again.
	}
	CHECK(test.play("button d23 d23") == "23|19:30:00"); // A click on a day leaves it open for the time.
	CHECK(test.is_open());
	CHECK(test.play("m 40 outside") == "23|19:40:00 closed"); // A half typed number counts.
	CHECK(test.play("button m 50 button") == "23|19:50:00 closed"); // The button closes its popup too.
	CHECK_FALSE(test.is_open());
	CHECK_FALSE(test.button->is_pressed());
	CHECK(test.play("button m+") == "23|19:51:00");
	test.button->get_popup()->hide();
	CHECK(test.play("") == "closed");

	test.button->set_time_visible(false);
	CHECK(test.play("button d24") == "24|00:00:00 closed"); // One click is enough.
	CHECK(test.button->get_text() == "24 December 2026");
}

TEST_CASE("[SceneTree][DateTimePickerButton] REQ-24: after a jump, Enter and A leave the popup open once") {
	TestButton test;
	test.button->set_max_value(_utc(24, 20, 0));
	for (const char *accept : { "Enter", "pad0" }) {
		CAPTURE(accept);
		test.button->set_value(_utc(24, 18, 30));
		CHECK(test.play(vformat("button h 23 %s", accept)) == "24|20:00:00");
		CHECK(test.is_open());
		CHECK(test.button->get_picker()->is_limit_shown());
		CHECK(test.play(accept) == "closed");
	}
	CHECK(test.play("button") == "");
	CHECK_FALSE(test.button->get_picker()->is_limit_shown());
}

TEST_CASE("[SceneTree][DateTimePickerButton] REQ-27: Esc and B bring the old date back") {
	TestButton test;
	for (const char *cancel : { "Escape", "pad1" }) {
		CAPTURE(cancel);
		CHECK(test.play(vformat("button d25 m+ %s", cancel)) == "25|18:30:00 25|18:31:00 24|18:30:00 closed");
		CHECK_FALSE(test.is_open());
		CHECK(test.button->get_text() == "24 December 2026, 18:30");
		CHECK(test.button->get_picker()->get_value() == _utc(24, 18, 30));
		CHECK(test.play(vformat("button %s", cancel)) == "closed");
		CHECK(test.play(vformat("button m 50 %s", cancel)) == "closed"); // A half typed number is dropped.
		CHECK(test.play(vformat("button next %s", cancel)) == "closed");
		CHECK(test.play("button") == "");
		CHECK(test.get_cell(24)->has_focus()); // The page is December again.
		CHECK(test.play("m+ Enter") == "24|18:31:00 closed"); // The next opening keeps again.
		test.button->set_value(_utc(24, 18, 30));
	}

	test.button->set_clear_button_visible(true);
	CHECK(test.play("button clear") == "-");
	CHECK(test.button->get_text() == "Pick a date");
	CHECK(test.play("Escape") == "24|18:30:00 closed");
	CHECK(test.play("button") == "");
	test.button->set_value(_utc(26, 1, 2)); // A script, while the popup is open.
	CHECK(test.get_line_edit(1)->get_text() == "02");
	CHECK(test.play("Escape") == "24|18:30:00 closed");
	CHECK(test.play("button") == "");
	test.button->set_max_value(_utc(20, 0, 0));
	CHECK(test.play("Escape") == "closed"); // The old date is not allowed any more.
	CHECK(test.button->get_value() == _utc(20, 0, 0));
}

// Counts what the console shows. ErrorDetector also reports the muted messages of SEND_GUI_MOUSE_MOTION_EVENT.
struct ShownErrors {
	ErrorHandlerList handler;
	int count = 0;

	static void _error(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		if (CoreGlobals::print_error_enabled) {
			((ShownErrors *)p_self)->count++;
		}
	}
	ShownErrors() {
		handler.errfunc = _error;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ShownErrors() { remove_error_handler(&handler); }
};

static void _remove_button(const DateTime &p_value, DateTimePickerButton *p_button) {
	p_button->get_parent()->remove_child(p_button);
}

TEST_CASE("[SceneTree][DateTimePickerButton] Removed by a script, opened outside of the tree, hidden, switched off") {
	TestButton test;
	const Callable remove = callable_mp_static(&_remove_button).bind(test.button);
	test.button->connect("value_changed", remove);
	ShownErrors errors;
	SUBCASE("A typed number") {
		CHECK(test.play("button m 40 outside") == "24|18:40:00 closed"); // Closed once.
	}
	SUBCASE("A picked day that closes the popup") {
		test.button->set_time_visible(false);
		CHECK(test.play("button d25") == "25|00:00:00 closed");
	}
	SUBCASE("An arrow") {
		CHECK(test.play("button h+") == "24|19:30:00 closed");
	}
	CHECK(errors.count == 0);
	CHECK_FALSE(test.button->is_inside_tree());
	CHECK_FALSE(test.button->is_pressed());
	test.button->disconnect("value_changed", remove);

	ERR_PRINT_OFF; // Window reports the wrong use.
	test.button->get_popup()->popup();
	ERR_PRINT_ON;
	CHECK_FALSE(test.button->is_pressed());
	test.root->add_child(test.button);
	test.update();
	CHECK_FALSE(test.is_open()); // It does not come with the button.

	CHECK(test.play("button") == "");
	test.button->hide();
	CHECK(test.play("") == "closed");
	CHECK_FALSE(test.is_open());
	test.button->show();
	test.button->set_disabled(true);
	CHECK(test.play("button") == "");
	CHECK_FALSE(test.is_open());
}

TEST_CASE("[SceneTree][DateTimePickerButton] The text") {
	TestButton test;
	test.button->set_seconds_visible(true);
	CHECK(test.button->get_text() == "24 December 2026, 18:30:00");
	test.button->set_twelve_hour_clock(true);
	CHECK(test.button->get_text() == "24 December 2026, 6:30:00 PM");
	test.button->set_seconds_visible(false);
	test.button->set_date_visible(false);
	CHECK(test.button->get_text() == "6:30 PM");
	test.button->set_offset_minutes(60);
	CHECK(test.button->get_text() == "7:30 PM");
	test.button->set_text_format("d MMM, HH:mm");
	CHECK(test.button->get_text() == "24 Dec, 19:30");
	ERR_PRINT_OFF;
	test.button->set_text_format("HH:xx");
	ERR_PRINT_ON;
	CHECK(test.button->get_text() == "2026-12-24T19:30:00+01:00");
	ERR_PRINT_OFF;
	test.button->set_offset_minutes(UTC); // The fixed text uses the zone of the button too.
	ERR_PRINT_ON;
	CHECK(test.button->get_text() == "2026-12-24T18:30:00Z");

	test.button->set_text_format("");
	test.button->set_text("Christmas");
	test.button->set_twelve_hour_clock(false);
	test.button->set_value(test.button->get_value());
	CHECK(test.button->get_text() == "Christmas"); // Only a new date writes over a text of the user.
	test.button->set_value(DateTime());
	CHECK(test.button->get_text() == "Pick a date");
	test.button->set_placeholder_text("Your birthday");
	CHECK(test.button->get_text() == "Your birthday");
}

TEST_CASE("[SceneTree][DateTimePickerButton] REQ-29: the text in German") {
	TestButton test;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("December", "Dezember"); // codespell:ignore dezember
	translation_server->add_translation(german);
	translation_server->set_locale("de");
	test.update();
	CHECK(test.button->get_text() == "24 Dezember 2026, 18:30"); // codespell:ignore dezember
	translation_server->remove_translation(german); // First, the language of the system may be German too.
	translation_server->set_locale("en");
	test.update();
	CHECK(test.button->get_text() == "24 December 2026, 18:30");
	translation_server->set_locale(old_locale);
}

TEST_CASE("[SceneTree][DateTimePickerButton] Properties set by a script") {
	TestButton test;
	test.button->set_max_value(_utc(20, 0, 0));
	CHECK(test.button->get_value() == _utc(20, 0, 0));
	test.button->set_min_value(_utc(22, 0, 0)); // Raises the latest one too.
	CHECK(test.button->get_max_value() == _utc(22, 0, 0));
	CHECK(test.button->get_value() == _utc(22, 0, 0));
	test.button->set_max_value(_utc(1, 0, 0)); // Before the earliest one.
	CHECK(test.button->get_max_value() == _utc(22, 0, 0));
	test.button->set_max_value(DateTime()); // No limit.
	test.button->set_value(_utc(31, 0, 0));
	CHECK(test.button->get_value() == _utc(31, 0, 0));
	test.button->set_value(DateTime()); // No date is within every limit.
	CHECK(test.button->get_value().is_empty());
	ERR_PRINT_OFF;
	test.button->set_offset_minutes(7);
	test.button->set_first_weekday(Weekday(7));
	ERR_PRINT_ON;
	CHECK(test.button->get_offset_minutes() == UTC);
	CHECK(test.button->get_first_weekday() == WEEKDAY_MONDAY);
	test.button->set_first_weekday(WEEKDAY_SUNDAY);
	test.button->set_now_button_visible(false);

	DateTimePicker *picker = test.button->get_picker(); // Created only now.
	REQUIRE(picker != nullptr);
	CHECK(test.button->get_popup()->is_ancestor_of(picker));
	CHECK(picker->get_min_value() == _utc(22, 0, 0));
	CHECK(picker->get_max_value().is_empty());
	CHECK(picker->get_value().is_empty());
	CHECK(picker->get_offset_minutes() == UTC);
	CHECK(picker->get_first_weekday() == WEEKDAY_SUNDAY);
	CHECK_FALSE(picker->is_now_button_visible());

	picker->set_min_value(DateTime()); // The button overwrites it.
	picker->set_seconds_visible(true);
	CHECK(test.play("button Escape") == "closed");
	CHECK(picker->get_min_value() == _utc(22, 0, 0));
	CHECK_FALSE(picker->are_seconds_visible());
	test.button->set_twelve_hour_clock(true);
	test.button->set_clear_button_visible(true);
	CHECK(picker->is_twelve_hour_clock());
	CHECK(picker->is_clear_button_visible());
	CHECK(test.play("") == ""); // No signal for a script.
}

TEST_CASE("[SceneTree][DateTimePickerButton] Saved in a scene and duplicated") {
	DateTimePickerButton *button = memnew(DateTimePickerButton);
	CHECK(button->get_text() == "Pick a date");
	button->set_name("Button");
	button->set_min_value(_utc(10, 0, 0));
	button->set_max_value(_utc(30, 0, 0));
	button->set_offset_minutes(UTC);
	button->set_value(_utc(24, 18, 30));
	button->set_time_visible(false);
	button->set_placeholder_text("Start");
	button->get_popup();
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(button) == OK);
	CHECK(scene->get_state()->get_node_count() == 1);
	for (int i = 0; i < scene->get_state()->get_node_property_count(0); i++) {
		CHECK(scene->get_state()->get_node_property_name(0, i) != StringName("text"));
	}
	for (Node *node : { scene->instantiate(), button->duplicate() }) {
		DateTimePickerButton *copy = Object::cast_to<DateTimePickerButton>(node);
		REQUIRE(copy != nullptr);
		CHECK(copy->get_min_value() == _utc(10, 0, 0));
		CHECK(copy->get_max_value() == _utc(30, 0, 0));
		CHECK(copy->get_value() == _utc(24, 18, 30));
		CHECK(copy->get_text() == "24 December 2026");
		CHECK(copy->get_placeholder_text() == "Start");
		CHECK_FALSE(copy->is_time_visible());
		CHECK(copy->get_child_count(true) == 0);
		memdelete(copy);
	}
	memdelete(button);
}

} // namespace TestDateTimePickerButton

#endif // ADVANCED_GUI_DISABLED
