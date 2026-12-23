/**************************************************************************/
/*  test_date_time_dialog.cpp                                             */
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

TEST_FORCE_LINK(test_date_time_dialog)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/keyboard.h"
#include "scene/gui/date_time_dialog.h"
#include "scene/gui/date_time_picker.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"

namespace TestDateTimeDialog {

static constexpr int64_t UTC = DateTime::UTC;

static DateTime _utc(int64_t p_day, int64_t p_hour, int64_t p_minute) {
	return DateTime::from_parts(2026, 12, p_day, p_hour, p_minute, 0, UTC);
}

// A dialog in a window of 800 x 600, in UTC, with 24 December 2026, 18:30 as in the mockup.
struct TestDialog {
	DateTimeDialog *dialog = memnew(DateTimeDialog);
	DateTimePicker *picker = dialog->get_picker();
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_window_size = root->get_size();
	static inline String reports; // Every emitted date.

	static void _value_selected(const DateTime &p_value, DateTimeDialog *p_dialog) {
		CHECK(p_dialog->get_value() == p_value); // The value comes before the signal.
		reports += (p_value.is_empty() ? String("-") : p_value.format("dd|HH:mm", UTC)) + " ";
	}

	static Ref<InputEventJoypadButton> _pad_button(int p_index, bool p_pressed) {
		static constexpr JoyButton buttons[3] = { JoyButton::A, JoyButton::B, JoyButton::DPAD_UP };
		Ref<InputEventJoypadButton> event;
		event.instantiate();
		event->set_button_index(buttons[p_index]);
		event->set_pressed(p_pressed);
		return event;
	}

	TestDialog() {
		reports = String();
		root->set_size(Size2i(800, 600));
		((DisplayServerMock *)DisplayServer::get_singleton())->set_screen_usable_rect(Rect2i(0, 0, 1920, 1080));
		dialog->set_offset_minutes(UTC);
		dialog->set_value(_utc(24, 18, 30));
		dialog->connect("value_selected", callable_mp_static(&_value_selected).bind(dialog));
		root->add_child(dialog);
		static constexpr const char *actions[3] = { "ui_accept", "ui_cancel", "ui_up" };
		for (int i = 0; i < 3; i++) { // By default only keys.
			InputMap::get_singleton()->action_add_event(actions[i], _pad_button(i, false));
		}
		update();
	}
	~TestDialog() {
		memdelete(dialog);
		root->set_size(old_window_size);
		((DisplayServerMock *)DisplayServer::get_singleton())->set_screen_usable_rect(Rect2i());
	}

	void update() const {
		for (int i = 0; i < 3; i++) { // The height of the picker follows its width one pass later.
			MessageQueue::get_singleton()->flush();
			SceneTree::get_singleton()->process(0);
		}
		MessageQueue::get_singleton()->flush();
	}
	void open() const {
		dialog->popup_centered();
		update();
	}
	Control *get_content() const { return Object::cast_to<Control>(picker->get_child(0, true)); }
	PickerNumberField *get_field(int p_index) const {
		static constexpr const char *NAMES[2] = { "Hour", "Minute" };
		return Object::cast_to<PickerNumberField>(get_content()->get_child(1)->get_node(NodePath(NAMES[p_index])));
	}
	LineEdit *get_line_edit(int p_index) const { return Object::cast_to<SpinBox>(get_field(p_index)->get_child(1, false))->get_line_edit(); }
	Button *get_cell(int p_index) const { return Object::cast_to<Button>(get_content()->get_child(0)->get_child(1)->get_child(7 + p_index)); }
	ScrollContainer *get_scroll() const { return Object::cast_to<ScrollContainer>(picker->get_parent()); }
	Rect2i get_rect() const { return Rect2i(dialog->get_position(), dialog->get_size()); }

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

	// `OK`, `Cancel`, `Cross`, `clear` and `next` (the next month) are clicked, `d25` clicks a cell of the calendar, `h` `m`
	// focus a field, `m+` clicks its upper arrow, `pad0` to `pad2` are A, B and up of a gamepad, `Enter` and other names of
	// keys. Everything else is typed. Returns the reports.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("hm").find_char(word[0]);
			if (word == "OK") {
				_click(dialog->get_ok_button());
			} else if (word == "Cancel") {
				_click(dialog->get_cancel_button());
			} else if (word == "Cross") { // The middle of its icon of 16 px.
				_click(Point2(dialog->get_position()) + Point2(dialog->get_size().width - 20 + 8, -26 + 8));
			} else if (word == "clear") {
				_click(Object::cast_to<Control>(get_content()->get_child(1)->get_node(NodePath("ButtonsBox/Buttons/Clear"))));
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
				_click(Object::cast_to<Control>(get_field(index)->get_child(0, false)));
			} else if (is_ascii_upper_case(word[0])) {
				_key(find_keycode(word));
			} else {
				for (int i = 0; i < word.length(); i++) {
					_key(Key(word[i]));
				}
			}
			update();
		}
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}
};

TEST_CASE("[SceneTree][DateTimeDialog] Sizes and places as in the mockup") {
	TestDialog test;
	CHECK(test.dialog->get_title() == "Pick a Date and Time");
	test.dialog->set_max_value(_utc(24, 20, 0));
	test.open();
	CHECK(test.get_rect() == Rect2i(267, 122, 265, 355));
	CHECK(test.picker->get_global_position() == Point2(8, 10));
	CHECK(test.picker->get_size() == Size2(249, 296));
	CHECK(test.get_cell(24)->has_focus());
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());
	const Button *ok = test.dialog->get_ok_button();
	const Button *cancel = test.dialog->get_cancel_button();
	CHECK(ok->get_size() == Size2(72, 31));
	CHECK(cancel->get_size() == Size2(72, 31));
	CHECK(ok->get_global_position().y == 316);
	CHECK(cancel->get_global_position().y == 316);
	// The same room beside and between them, 105 px in three parts. Their order follows the system.
	CHECK(MIN(ok->get_global_position().x, cancel->get_global_position().x) == 43);
	CHECK(MAX(ok->get_global_position().x, cancel->get_global_position().x) == 150);

	const Ref<StyleBoxFlat> frame = test.dialog->get_theme_stylebox("embedded_border");
	REQUIRE(frame.is_valid());
	CHECK(frame->get_expand_margin(SIDE_TOP) == test.dialog->get_theme_constant("title_height"));

	CHECK(test.play("h 23 Enter") == "");
	CHECK(test.picker->is_limit_shown());
	CHECK(test.get_rect() == Rect2i(267, 122, 265, 386)); // With the line.
	CHECK(test.play("d23") == "");
	CHECK_FALSE(test.picker->is_limit_shown());
	CHECK(test.get_rect() == Rect2i(267, 122, 265, 355));
}

TEST_CASE("[SceneTree][DateTimeDialog] A low window, a small window and a size of a script") {
	TestDialog test;
	test.root->set_size(Size2i(640, 330)); // The time beside the calendar.
	test.open();
	CHECK(test.get_rect() == Rect2i(93, 36, 453, 268)); // The title bar above it stays visible.
	CHECK(test.get_field(0)->get_global_position().y == test.get_content()->get_global_position().y);
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());
	CHECK(test.play("Escape") == "");

	test.root->set_size(Size2i(250, 200)); // It scrolls.
	test.open();
	CHECK(test.get_rect() == Rect2i(0, 36, 250, 164));
	CHECK(test.get_scroll()->is_clipping_contents());
	CHECK(test.play("m") == "");
	CHECK(test.get_scroll()->get_v_scroll() > 0);
	CHECK(test.play("OK") == "24|18:30");

	test.root->set_size(Size2i(800, 600)); // Large again.
	test.open();
	CHECK(test.get_rect() == Rect2i(267, 122, 265, 355));
	CHECK_FALSE(test.get_scroll()->is_clipping_contents());
	CHECK(test.play("Escape") == "");

	test.dialog->popup_centered(Size2i(400, 500));
	test.update();
	CHECK(test.dialog->get_size() == Size2i(400, 500));
}

TEST_CASE("[SceneTree][DateTimeDialog] Sizes for touch") {
	TestDialog test;
	test.root->set_size(Size2i(800, 700));
	test.dialog->add_theme_constant_override("buttons_min_height", 44);
	test.picker->add_theme_constant_override("buttons_height", 44);
	test.update();
	test.open();
	CHECK(test.dialog->get_ok_button()->get_size() == Size2(72, 44));
	CHECK(test.dialog->get_cancel_button()->get_size() == Size2(72, 44));
	CHECK(test.picker->get_size() == Size2(320, 469));
	CHECK(test.dialog->get_size() == Size2i(336, 541));
}

TEST_CASE("[SceneTree][DateTimeDialog] REQ-26: only OK and Enter report the date") {
	TestDialog test;
	for (const char *accept : { "OK", "Enter" }) {
		CAPTURE(accept);
		test.dialog->set_value(_utc(24, 18, 30));
		test.open();
		CHECK(test.play(accept) == "24|18:30"); // The same date, Enter on the picked day.
		CHECK_FALSE(test.dialog->is_visible());
		test.open();
		CHECK(test.play("d25") == "");
		CHECK(test.dialog->is_visible());
		CHECK(test.dialog->get_value() == _utc(24, 18, 30)); // The old date until OK.
		CHECK(test.picker->get_value() == _utc(25, 18, 30));
		CHECK(test.play(accept) == "25|18:30");
		CHECK_FALSE(test.dialog->is_visible());
		test.open();
		CHECK(test.play(vformat("m 40 %s", accept)) == "25|18:40"); // Half typed.
		test.open();
		CHECK(test.play(vformat("m+ %s", accept)) == "25|18:41"); // An arrow starts no typing.
		CHECK_FALSE(test.dialog->is_visible());
	}
	test.open();
	CHECK(test.play("Right Enter") == ""); // Another day is picked first.
	CHECK(test.dialog->is_visible());
	CHECK(test.play("Enter") == "26|18:41");
}

TEST_CASE("[SceneTree][DateTimeDialog] OK takes a half typed number without a change of the focus") {
	TestDialog test;
	test.dialog->set_hide_on_ok(false);
	test.open();
	CHECK(test.play("m 40") == "");
	test.dialog->get_ok_button()->emit_signal("pressed"); // As a screen reader does.
	CHECK(test.play("") == "24|18:40");
	CHECK(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][DateTimeDialog] REQ-25: OK is gray until a date is picked") {
	TestDialog test;
	const Button *ok = test.dialog->get_ok_button();
	test.dialog->set_value(DateTime());
	CHECK(ok->is_disabled());
	test.dialog->set_value(_utc(24, 18, 30));
	CHECK_FALSE(ok->is_disabled());
	test.dialog->set_value(DateTime());

	SUBCASE("A day") {
		test.dialog->set_min_value(_utc(1, 0, 0));
		test.dialog->set_max_value(_utc(31, 0, 0));
		test.open();
		CHECK(test.play("OK") == "");
		CHECK(test.dialog->is_visible());
		CHECK(test.play("d25") == "");
		CHECK_FALSE(ok->is_disabled());
		CHECK(test.play("Cancel") == "");
		CHECK(test.dialog->get_value().is_empty());
		CHECK(ok->is_disabled()); // Empty again.
		test.open();
		CHECK(test.play("d25 OK") == "25|00:00");
	}
	SUBCASE("A typed number, of today") {
		test.open();
		CHECK_FALSE(test.play("h 18 Enter").is_empty());
		CHECK_FALSE(test.dialog->is_visible());
		CHECK(test.dialog->get_value().format("HH:mm", UTC) == "18:00");
	}
	SUBCASE("With the Clear button") {
		test.dialog->set_clear_button_visible(true);
		CHECK_FALSE(ok->is_disabled());
		test.open();
		CHECK(test.play("OK") == "-");
		CHECK_FALSE(test.dialog->is_visible());
		test.dialog->set_value(_utc(24, 18, 30));
		test.open();
		CHECK(test.play("clear") == "");
		CHECK(test.dialog->get_value() == _utc(24, 18, 30));
		CHECK(test.play("Escape") == "");
		CHECK(test.picker->get_value() == _utc(24, 18, 30));
		test.open();
		CHECK(test.play("clear OK") == "-");
		CHECK(test.dialog->get_value().is_empty());
		test.dialog->set_clear_button_visible(false);
		CHECK(ok->is_disabled());
	}
}

TEST_CASE("[SceneTree][DateTimeDialog] REQ-24: after a jump, Enter leaves the dialog open once") {
	TestDialog test;
	test.dialog->set_max_value(_utc(24, 20, 0));
	test.open();
	CHECK(test.play("h 23 Enter") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.picker->is_limit_shown());
	CHECK(test.picker->get_value() == _utc(24, 20, 0));
	CHECK(test.dialog->get_value() == _utc(24, 18, 30));
	CHECK(test.get_line_edit(0)->is_editing()); // The player can type on.
	CHECK(test.play("Enter") == "24|20:00");
	CHECK_FALSE(test.dialog->is_visible());

	test.dialog->set_value(_utc(24, 18, 30));
	test.open();
	CHECK_FALSE(test.picker->is_limit_shown());
	CHECK(test.play("h 23 OK") == "24|20:00"); // The line moves the buttons, the click counts once.
	CHECK_FALSE(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][DateTimeDialog] Cancel, Esc, B and the cross change nothing") {
	TestDialog test;
	for (const char *cancel : { "Cancel", "Escape", "pad1", "Cross" }) {
		for (const char *change : { "d25", "m+ m+", "m 40", "m 40 Tab", "next" }) {
			CAPTURE(cancel);
			CAPTURE(change);
			test.open();
			CHECK(test.play(vformat("%s %s", change, cancel)) == "");
			CHECK_FALSE(test.dialog->is_visible());
			CHECK(test.dialog->get_value() == _utc(24, 18, 30));
			CHECK(test.picker->get_value() == _utc(24, 18, 30));
			CHECK(test.get_line_edit(1)->get_text() == "30");
			CHECK(test.get_cell(0)->get_text() == "30"); // The page is December again.
		}
	}
	test.open();
	CHECK(test.play("m+ Enter") == "24|18:31"); // The next opening reports again.
}

TEST_CASE("[SceneTree][DateTimeDialog] A of a gamepad picks a day and ends the change of one number, not the dialog") {
	TestDialog test;
	test.open();
	CHECK(test.play("pad0") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.play("Right pad0") == "");
	CHECK(test.picker->get_value() == _utc(25, 18, 30));
	CHECK(test.play("h pad0 pad2 pad0") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.picker->get_value() == _utc(25, 19, 30));
	test.dialog->get_ok_button()->grab_focus();
	CHECK(test.play("pad0") == "25|19:30");
	CHECK_FALSE(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][DateTimeDialog] Only a date or only a time, and the title") {
	TestDialog test;
	test.dialog->set_time_visible(false);
	CHECK(test.dialog->get_title() == "Pick a Date");
	test.open();
	CHECK(test.dialog->get_size() == Size2i(265, 307));
	CHECK(test.play("d25") == ""); // Unlike in a popup, a click does not end it.
	CHECK(test.dialog->is_visible());
	CHECK(test.play("Right Enter") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.play("Enter") == "26|00:00");
	test.dialog->set_value(_utc(24, 18, 30));
	test.open();
	CHECK(test.play("Enter") == "24|00:00"); // On the picked day, although it has a time.

	test.dialog->set_time_visible(true);
	CHECK(test.dialog->get_title() == "Pick a Date and Time");
	test.dialog->set_date_visible(false);
	CHECK(test.dialog->get_title() == "Pick a Time");
	test.open();
	CHECK(test.dialog->get_size() == Size2i(188, 138));
	CHECK(test.get_line_edit(0)->has_focus());
	CHECK(test.play("19 Enter") == "24|19:00");

	test.dialog->set_title("When?"); // A title of a script stays.
	test.dialog->set_date_visible(true);
	CHECK(test.dialog->get_title() == "When?");
}

TEST_CASE("[SceneTree][DateTimeDialog] Properties set by a script") {
	TestDialog test;
	test.dialog->set_max_value(_utc(20, 0, 0));
	CHECK(test.dialog->get_value() == _utc(20, 0, 0));
	test.dialog->set_min_value(_utc(22, 0, 0)); // Raises the latest one too.
	CHECK(test.dialog->get_max_value() == _utc(22, 0, 0));
	CHECK(test.dialog->get_value() == _utc(22, 0, 0));
	test.dialog->set_max_value(_utc(1, 0, 0)); // Before the earliest one.
	CHECK(test.dialog->get_max_value() == _utc(22, 0, 0));
	test.dialog->set_max_value(DateTime()); // No limit.
	test.dialog->set_value(_utc(10, 0, 0));
	CHECK(test.dialog->get_value() == _utc(22, 0, 0));
	CHECK(test.picker->get_value() == _utc(22, 0, 0));
	ERR_PRINT_OFF;
	test.dialog->set_offset_minutes(7);
	test.dialog->set_first_weekday(Weekday(7));
	ERR_PRINT_ON;
	CHECK(test.dialog->get_offset_minutes() == UTC);
	CHECK(test.dialog->get_first_weekday() == WEEKDAY_MONDAY);
	test.dialog->set_first_weekday(WEEKDAY_SUNDAY);
	test.dialog->set_twelve_hour_clock(true);
	test.dialog->set_now_button_visible(false);
	CHECK(test.picker->get_offset_minutes() == UTC);
	CHECK(test.picker->get_first_weekday() == WEEKDAY_SUNDAY);
	CHECK(test.picker->is_twelve_hour_clock());
	CHECK_FALSE(test.picker->is_now_button_visible());

	test.picker->set_min_value(DateTime()); // The dialog overwrites it.
	test.picker->set_seconds_visible(true);
	test.open();
	CHECK(test.picker->get_min_value() == _utc(22, 0, 0));
	CHECK_FALSE(test.picker->are_seconds_visible());
	test.dialog->set_value(_utc(26, 1, 2)); // While the dialog is open.
	CHECK(test.get_line_edit(1)->get_text() == "02");
	CHECK(test.play("Escape") == ""); // No signal for a script.
	CHECK(test.dialog->get_value() == _utc(26, 1, 2));
}

TEST_CASE("[SceneTree][DateTimeDialog] Saved in a scene and duplicated") {
	DateTimeDialog *dialog = memnew(DateTimeDialog);
	dialog->set_name("Dialog");
	dialog->set_min_value(_utc(10, 0, 0));
	dialog->set_max_value(_utc(30, 0, 0));
	dialog->set_offset_minutes(UTC);
	dialog->set_value(_utc(24, 18, 30));
	dialog->set_time_visible(false);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(dialog) == OK);
	CHECK(scene->get_state()->get_node_count() == 1);
	for (Node *node : { scene->instantiate(), dialog->duplicate() }) {
		DateTimeDialog *copy = Object::cast_to<DateTimeDialog>(node);
		REQUIRE(copy != nullptr);
		CHECK(copy->get_min_value() == _utc(10, 0, 0));
		CHECK(copy->get_max_value() == _utc(30, 0, 0));
		CHECK(copy->get_value() == _utc(24, 18, 30));
		CHECK(copy->get_picker()->get_value() == _utc(24, 18, 30));
		CHECK(copy->get_title() == "Pick a Date");
		CHECK_FALSE(copy->is_time_visible());
		CHECK(copy->is_date_visible());
		CHECK(copy->get_child_count(true) == dialog->get_child_count(true));
		memdelete(copy);
	}
	memdelete(dialog);
}

} // namespace TestDateTimeDialog

#endif // ADVANCED_GUI_DISABLED
