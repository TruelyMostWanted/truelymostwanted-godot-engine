/**************************************************************************/
/*  test_time_span_dialog.cpp                                             */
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

TEST_FORCE_LINK(test_time_span_dialog)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/keyboard.h"
#include "scene/gui/button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/time_span_dialog.h"
#include "scene/gui/time_span_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"

namespace TestTimeSpanDialog {

static const TimeSpan MINUTE = TimeSpan(0, 0, 1, 0, 0);
static const TimeSpan MINUTES_25 = TimeSpan(0, 0, 25, 0, 0);
static const TimeSpan HOURS_2 = TimeSpan(0, 2, 0, 0, 0);

// A dialog with 25 minutes in a window of 800 x 600.
struct TestDialog {
	TimeSpanDialog *dialog = memnew(TimeSpanDialog);
	TimeSpanPicker *picker = dialog->get_picker();
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_window_size = root->get_size();
	static inline String reports; // Every emitted duration, `!` for a change of the picker.

	static void _value_selected(const TimeSpan &p_value, TimeSpanDialog *p_dialog) {
		CHECK(p_dialog->get_value() == p_value); // The value comes before the signal.
		reports += p_value.to_text() + " ";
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
		dialog->set_value(MINUTES_25);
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
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0);
		MessageQueue::get_singleton()->flush();
	}
	void open() const {
		dialog->popup_centered();
		update();
	}
	PickerNumberField *get_field(int p_index) const { return Object::cast_to<PickerNumberField>(picker->get_child(0, true)->get_child(p_index + 1)); }
	LineEdit *get_line_edit(int p_index) const { return Object::cast_to<SpinBox>(get_field(p_index)->get_child(1, false))->get_line_edit(); }
	Button *get_sign() const { return Object::cast_to<Button>(picker->get_child(0, true)->get_child(0)->get_child(1)); }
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

	// `OK`, `Cancel`, `Cross` and `sign` (the minus button) are clicked, `m` focuses a field, `m+` clicks its upper arrow, `pad0` to `pad2` are A, B and
	// up of a gamepad, `Enter` and other names of keys. Everything else is typed. Returns the reports.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("dhmsx").find_char(word[0]);
			if (word == "sign") {
				_click(get_sign());
			} else if (word == "OK") {
				_click(dialog->get_ok_button());
			} else if (word == "Cancel") {
				_click(dialog->get_cancel_button());
			} else if (word == "Cross") { // The middle of its icon of 16 px.
				_click(Point2(dialog->get_position()) + Point2(dialog->get_size().width - 20 + 8, -26 + 8));
			} else if (word.begins_with("pad")) {
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', true));
				_SEND_DISPLAYSERVER_EVENT(_pad_button(word[3] - '0', false));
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
			MessageQueue::get_singleton()->flush();
		}
		update();
		const String result = reports.strip_edges();
		reports = String();
		return result;
	}
};

TEST_CASE("[SceneTree][TimeSpanDialog] Sizes and places as in the mockup") {
	TestDialog test;
	CHECK(test.dialog->get_title() == "Set a Duration");
	test.dialog->set_min_value(MINUTE);
	test.open();
	CHECK(test.get_rect() == Rect2i(214, 205, 372, 189));
	CHECK(test.picker->get_global_position() == Point2(8, 10));
	CHECK(test.picker->get_size() == Size2(356, 130));
	const Button *ok = test.dialog->get_ok_button();
	const Button *cancel = test.dialog->get_cancel_button();
	CHECK(ok->get_size() == Size2(72, 31));
	CHECK(cancel->get_size() == Size2(72, 31));
	CHECK(ok->get_global_position().y == 150);
	CHECK(cancel->get_global_position().y == 150);
	// The same room beside and between them. Their order follows the system.
	CHECK(MIN(ok->get_global_position().x, cancel->get_global_position().x) == 78);
	CHECK(MAX(ok->get_global_position().x, cancel->get_global_position().x) == 221);

	const Ref<StyleBoxFlat> frame = test.dialog->get_theme_stylebox("embedded_border");
	REQUIRE(frame.is_valid());
	CHECK(frame->get_expand_margin(SIDE_TOP) == test.dialog->get_theme_constant("title_height"));

	CHECK(test.play("m 0 Enter") == "");
	CHECK(test.picker->is_limit_shown());
	CHECK(test.get_rect() == Rect2i(214, 205, 372, 216)); // With the line.
	CHECK(test.play("m+") == "");
	CHECK_FALSE(test.picker->is_limit_shown());
	CHECK(test.get_rect() == Rect2i(214, 205, 372, 189));
}

TEST_CASE("[SceneTree][TimeSpanDialog] First visible field, hidden fields and a narrow window") {
	TestDialog test;
	test.open();
	CHECK(test.get_line_edit(0)->has_focus());
	ScrollContainer *scroll = Object::cast_to<ScrollContainer>(test.picker->get_parent());
	REQUIRE(scroll != nullptr);
	CHECK_FALSE(scroll->is_clipping_contents());
	CHECK(test.play("OK") == "00:25:00");

	test.dialog->set_days_visible(false);
	test.dialog->set_hours_visible(false);
	test.dialog->set_milliseconds_visible(false);
	test.open();
	CHECK(test.get_line_edit(2)->has_focus());
	CHECK(test.dialog->get_size() == Size2i(174, 189)); // As narrow as the title allows.
	CHECK(test.play("OK") == "00:25:00");

	test.dialog->set_days_visible(true);
	test.dialog->set_hours_visible(true);
	test.dialog->set_milliseconds_visible(true);
	test.root->set_size(Size2i(300, 600));
	test.open();
	CHECK(test.get_rect().position.x == 0);
	CHECK(test.dialog->get_size().width == 300);
	CHECK(test.dialog->get_size().height > 189); // Room for the scroll bar.
	CHECK(scroll->is_clipping_contents());
	CHECK(scroll->get_h_scroll() == 0);
	CHECK(test.play("x") == "");
	CHECK(scroll->get_h_scroll() > 0);
	CHECK(test.play("Enter") == "00:25:00");

	test.root->set_size(Size2i(800, 600)); // Wide again.
	test.open();
	CHECK(test.dialog->get_size() == Size2i(372, 189));
	CHECK(test.play("OK") == "00:25:00");
	test.dialog->popup_centered(Size2i(500, 300)); // A size of the script stays.
	test.update();
	CHECK(test.dialog->get_size() == Size2i(500, 300));
}

TEST_CASE("[SceneTree][TimeSpanDialog] REQ-27: OK and Enter report the duration") {
	TestDialog test;
	for (const char *accept : { "OK", "Enter" }) {
		CAPTURE(accept);
		test.dialog->set_value(MINUTES_25);
		test.open();
		CHECK(test.play(vformat("m 40 %s", accept)) == "00:40:00"); // Half typed.
		CHECK_FALSE(test.dialog->is_visible());
		CHECK(test.dialog->get_value() == TimeSpan(0, 0, 40, 0, 0));
		test.open();
		CHECK(test.play(accept) == "00:40:00"); // The same duration again.
		CHECK_FALSE(test.dialog->is_visible());
		test.open();
		CHECK(test.play(vformat("m+ %s", accept)) == "00:41:00"); // An arrow starts no typing.
		CHECK_FALSE(test.dialog->is_visible());
	}
	test.open();
	test.dialog->get_ok_button()->set_disabled(true);
	CHECK(test.play("m 50 Enter") == "");
	CHECK(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][TimeSpanDialog] REQ-27: after a jump, Enter leaves the dialog open once") {
	TestDialog test;
	test.dialog->set_max_value(HOURS_2);
	test.open();
	CHECK(test.play("m 180 Enter") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.picker->is_limit_shown());
	CHECK(test.picker->get_value() == HOURS_2);
	CHECK(test.dialog->get_value() == MINUTES_25);
	CHECK(test.get_line_edit(2)->is_editing()); // The player can type on.
	CHECK(test.play("Enter") == "02:00:00");
	CHECK_FALSE(test.dialog->is_visible());

	test.open();
	CHECK_FALSE(test.picker->is_limit_shown());
	CHECK(test.play("m 180 Enter") == "");
	CHECK(test.play("OK") == "02:00:00"); // OK takes the limit too.
	CHECK_FALSE(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][TimeSpanDialog] REQ-27: a click on OK or Cancel counts although the line moves the buttons") {
	TestDialog test;
	test.dialog->set_max_value(HOURS_2);
	for (const bool ok : { true, false }) {
		CAPTURE(ok);
		test.dialog->set_value(MINUTES_25);
		test.open();
		CHECK(test.play("m 180") == "");
		const Button *button = ok ? test.dialog->get_ok_button() : test.dialog->get_cancel_button();
		const Point2 position = button->get_screen_position() + button->get_size() / 2;
		SEND_GUI_MOUSE_MOTION_EVENT(position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		test.update(); // As in a game, the layout follows before the release.
		SEND_GUI_MOUSE_MOTION_EVENT(position + Point2(1, 0), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(position + Point2(1, 0), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(test.play("") == (ok ? "02:00:00" : "")); // Once.
		CHECK_FALSE(test.dialog->is_visible());
		CHECK(test.dialog->get_value() == (ok ? HOURS_2 : MINUTES_25));
		CHECK(test.picker->get_value() == test.dialog->get_value());
	}
}

TEST_CASE("[SceneTree][TimeSpanDialog] OK takes a half typed number without a change of the focus") {
	TestDialog test;
	test.dialog->set_hide_on_ok(false);
	test.open();
	CHECK(test.play("m 40") == "");
	test.dialog->get_ok_button()->emit_signal("pressed"); // As a screen reader does.
	CHECK(test.play("") == "00:40:00");
	CHECK(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][TimeSpanDialog] Sizes for touch as in the mockup") {
	TestDialog test;
	test.dialog->set_days_visible(false);
	test.dialog->set_hours_visible(false);
	test.dialog->set_milliseconds_visible(false);
	test.dialog->add_theme_constant_override("buttons_min_height", 44);
	test.picker->add_theme_constant_override("buttons_height", 44);
	test.update();
	test.open();
	CHECK(test.dialog->get_ok_button()->get_size() == Size2(72, 44));
	CHECK(test.dialog->get_cancel_button()->get_size() == Size2(72, 44));
	CHECK(test.dialog->get_size() == Size2i(174, 226)); // 190 x 268 with the frame.
}

TEST_CASE("[SceneTree][TimeSpanDialog] REQ-27: Cancel, Esc, B and the cross change nothing") {
	TestDialog test;
	for (const char *cancel : { "Cancel", "Escape", "pad1", "Cross" }) {
		for (const char *change : { "m+ m+", "m 40", "m 40 Tab" }) {
			CAPTURE(cancel);
			CAPTURE(change);
			test.open();
			CHECK(test.play(vformat("%s %s", change, cancel)) == "");
			CHECK_FALSE(test.dialog->is_visible());
			CHECK(test.dialog->get_value() == MINUTES_25);
			CHECK(test.picker->get_value() == MINUTES_25);
			CHECK(test.get_line_edit(2)->get_text() == "25");
		}
	}
	test.open();
	CHECK(test.play("m+ Enter") == "00:26:00"); // The next opening reports again.
}

TEST_CASE("[SceneTree][TimeSpanDialog] REQ-27: Cancel and the next opening take back a minus at zero") {
	TestDialog test;
	test.dialog->set_min_value(TimeSpan(0, -2, 0, 0, 0));
	test.dialog->set_max_value(HOURS_2);
	test.dialog->set_value(TimeSpan());
	for (const char *close : { "Cancel", "Escape", "pad1", "Cross", "OK" }) {
		CAPTURE(close);
		test.open();
		CHECK(test.play("sign") == "");
		CHECK(test.get_sign()->is_pressed());
		CHECK(test.play(close) == (String(close) == "OK" ? "00:00:00" : ""));
		test.open();
		CHECK_FALSE(test.get_sign()->is_pressed());
		CHECK(test.play("h 1 OK") == "01:00:00");
		test.dialog->set_value(TimeSpan());
	}
}

TEST_CASE("[SceneTree][TimeSpanDialog] A of a gamepad ends the change of one number, not the dialog") {
	TestDialog test;
	test.open();
	CHECK(test.play("m pad0 pad2 pad2 pad0") == "");
	CHECK(test.dialog->is_visible());
	CHECK(test.picker->get_value() == TimeSpan(0, 0, 27, 0, 0));
	CHECK(test.play("s pad0 pad2 pad0") == "");
	test.dialog->get_ok_button()->grab_focus();
	CHECK(test.play("pad0") == "00:27:01");
	CHECK_FALSE(test.dialog->is_visible());
}

TEST_CASE("[SceneTree][TimeSpanDialog] The value while the dialog is open") {
	TestDialog test;
	test.open();
	CHECK(test.play("m 40 Tab") == "");
	CHECK(test.dialog->get_value() == MINUTES_25);
	CHECK(test.picker->get_value() == TimeSpan(0, 0, 40, 0, 0));

	test.dialog->set_value(HOURS_2); // By a script.
	CHECK(test.picker->get_value() == HOURS_2);
	CHECK(test.play("Escape") == "");
	CHECK(test.dialog->get_value() == HOURS_2);
}

TEST_CASE("[SceneTree][TimeSpanDialog] Properties set by a script") {
	TestDialog test;
	test.dialog->set_value(TimeSpan(1000, 0, 0, 0, 0));
	CHECK(test.dialog->get_value() == TimeSpan(999, 23, 59, 59, 999));
	test.dialog->set_max_value(HOURS_2);
	CHECK(test.dialog->get_value() == HOURS_2);
	test.dialog->set_min_value(TimeSpan(0, 5, 0, 0, 0)); // Raises the longest one too.
	CHECK(test.dialog->get_max_value() == TimeSpan(0, 5, 0, 0, 0));
	CHECK(test.dialog->get_value() == TimeSpan(0, 5, 0, 0, 0));
	test.dialog->set_max_value(HOURS_2); // Below the shortest one.
	CHECK(test.dialog->get_max_value() == TimeSpan(0, 5, 0, 0, 0));
	test.dialog->set_min_value(TimeSpan(0, -2, 0, 0, 0));
	test.dialog->set_value(TimeSpan(0, -5, 0, 0, 0));
	CHECK(test.dialog->get_value() == TimeSpan(0, -2, 0, 0, 0));
	CHECK(test.picker->get_value() == TimeSpan(0, -2, 0, 0, 0));

	test.picker->set_max_value(MINUTE); // The dialog overwrites it.
	test.picker->set_seconds_visible(false);
	test.open();
	CHECK(test.picker->get_max_value() == TimeSpan(0, 5, 0, 0, 0));
	CHECK(test.picker->are_seconds_visible());
	CHECK(test.play("") == ""); // No signal for a script.
}

TEST_CASE("[SceneTree][TimeSpanDialog] Saved in a scene and duplicated") {
	TimeSpanDialog *dialog = memnew(TimeSpanDialog);
	dialog->set_name("Dialog");
	dialog->set_min_value(TimeSpan(1200, 0, 0, 0, 0));
	dialog->set_max_value(TimeSpan(2000, 0, 0, 0, 0));
	dialog->set_value(TimeSpan(1500, 0, 0, 0, 0));
	dialog->set_hours_visible(false);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(dialog) == OK);
	CHECK(scene->get_state()->get_node_count() == 1);
	for (Node *node : { scene->instantiate(), dialog->duplicate() }) {
		TimeSpanDialog *copy = Object::cast_to<TimeSpanDialog>(node);
		REQUIRE(copy != nullptr);
		CHECK(copy->get_min_value() == TimeSpan(1200, 0, 0, 0, 0));
		CHECK(copy->get_max_value() == TimeSpan(2000, 0, 0, 0, 0));
		CHECK(copy->get_value() == TimeSpan(1500, 0, 0, 0, 0));
		CHECK(copy->get_picker()->get_value() == TimeSpan(1500, 0, 0, 0, 0));
		CHECK_FALSE(copy->are_hours_visible());
		CHECK(copy->are_days_visible());
		CHECK(copy->get_child_count(true) == dialog->get_child_count(true));
		memdelete(copy);
	}
	memdelete(dialog);
}

} // namespace TestTimeSpanDialog

#endif // ADVANCED_GUI_DISABLED
