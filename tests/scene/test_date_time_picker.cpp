/**************************************************************************/
/*  test_date_time_picker.cpp                                             */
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

TEST_FORCE_LINK(test_date_time_picker)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/keyboard.h"
#include "core/string/translation_server.h"
#include "scene/gui/button.h"
#include "scene/gui/date_time_picker.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/picker_calendar.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestDateTimePicker {

static constexpr int64_t UTC = DateTime::UTC;

static DateTime _utc(int64_t p_day, int64_t p_hour, int64_t p_minute, int64_t p_second = 0) {
	return DateTime::from_parts(2026, 12, p_day, p_hour, p_minute, p_second, UTC);
}

// A picker in the window, in UTC, with 24 December 2026, 18:30 as in the mockup.
struct TestPicker {
	DateTimePicker *picker = nullptr;
	static inline String reports; // Every emitted date.

	static String _to_text(const DateTime &p_date) { return p_date.is_empty() ? String("-") : p_date.format("yyyy-MM-dd|HH:mm:ss", UTC); }
	static void _value_changed(const DateTime &p_value) { reports += _to_text(p_value) + " "; }
	static void _accept() { reports += "! "; }

	TestPicker() {
		reports = String();
		picker = memnew(DateTimePicker);
		picker->set_offset_minutes(UTC);
		picker->set_value(_utc(24, 18, 30));
		picker->connect("value_changed", callable_mp_static(&_value_changed));
		SceneTree::get_singleton()->get_root()->add_child(picker);
		update();
	}
	~TestPicker() { memdelete(picker); }

	Control *get_content() const { return Object::cast_to<Control>(picker->get_child(0, true)); }
	PickerCalendar *get_calendar() const { return Object::cast_to<PickerCalendar>(get_content()->get_child(0)); }
	Control *get_time() const { return Object::cast_to<Control>(get_content()->get_child(1)); }
	template <typename T>
	T *get(const char *p_path) const { return Object::cast_to<T>(get_time()->get_node(NodePath(p_path))); }
	PickerNumberField *get_field(int p_index) const {
		static constexpr const char *NAMES[3] = { "Hour", "Minute", "Second" };
		return get<PickerNumberField>(NAMES[p_index]);
	}
	Button *get_arrow(int p_index, bool p_up) const { return Object::cast_to<Button>(get_field(p_index)->get_child(p_up ? 0 : 2, false)); }
	LineEdit *get_line_edit(int p_index) const { return Object::cast_to<SpinBox>(get_field(p_index)->get_child(1, false))->get_line_edit(); }
	Button *get_am_pm() const { return get<Button>("AmPmBox/AmPm"); }
	Button *get_now() const { return get<Button>("ButtonsBox/Buttons/Now"); }
	Button *get_clear() const { return get<Button>("ButtonsBox/Buttons/Clear"); }
	Button *get_cell(int p_index) const { return Object::cast_to<Button>(get_calendar()->get_child(1)->get_child(7 + p_index)); }
	String get_month() const { return Object::cast_to<OptionButton>(get_calendar()->get_child(0)->get_child(1))->get_text(); }

	void update() const {
		for (int i = 0; i < 2; i++) { // The height of the content follows its width one pass later.
			MessageQueue::get_singleton()->flush();
			picker->reset_size();
			SceneTree::get_singleton()->process(0);
		}
		MessageQueue::get_singleton()->flush();
	}
	// The place of a control in the picker.
	Rect2 get_place(const Control *p_control) const { return Rect2(p_control->get_global_position() - picker->get_global_position(), p_control->get_size()); }

	static void _click(const Control *p_control) {
		const Point2 position = p_control->get_global_rect().get_center();
		SEND_GUI_MOUSE_MOTION_EVENT(position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	}
	static void _key(Key p_key) {
		SEND_GUI_KEY_EVENT(p_key);
		SEND_GUI_KEY_UP_EVENT(p_key);
	}

	// `h` `m` `s` focus a field, `h+` `h-` click its arrows, `d25` a cell of the calendar, `ampm`, `now` and `clear` the
	// buttons, `Enter` and other names of keys. Everything else is typed. Returns the reports, `!` for the accept callback.
	String play(const String &p_words) {
		for (const String &word : p_words.split(" ", false)) {
			const int index = String("hms").find_char(word[0]);
			if (word == "ampm") {
				_click(get_am_pm());
			} else if (word == "now") {
				_click(get_now());
			} else if (word == "clear") {
				_click(get_clear());
			} else if (word[0] == 'd') {
				_click(get_cell(word.trim_prefix("d").to_int()));
			} else if (index >= 0 && word.length() == 1) {
				if (get_line_edit(index)->has_focus()) {
					get_line_edit(index)->release_focus(); // Only a new focus starts the typing again.
				}
				get_field(index)->focus_number();
			} else if (index >= 0) {
				_click(get_arrow(index, word[1] == '+'));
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

	String get_numbers() const {
		String text;
		for (int i = 0; i < 3; i++) {
			if (get_field(i)->is_visible()) {
				text += get_line_edit(i)->get_text() + " ";
			}
		}
		return text.strip_edges();
	}
	// The arrows of the visible fields, first all above, then all below: `x` can be pressed, `.` is gray.
	String get_arrows() const {
		String above, below;
		for (int i = 0; i < 3; i++) {
			if (get_field(i)->is_visible()) {
				above += get_arrow(i, true)->is_disabled() ? "." : "x";
				below += get_arrow(i, false)->is_disabled() ? "." : "x";
			}
		}
		return above + " " + below;
	}
	// The line with the limit, empty while it is hidden.
	String get_line() const {
		const Label *limit = Object::cast_to<Label>(picker->get_child(1, true));
		CHECK(limit->is_visible() == picker->is_limit_shown());
		return limit->is_visible() ? limit->get_text() : String();
	}
	String get_value() const { return _to_text(picker->get_value()); }
};

// The engine prints this warning only once, so this test comes before every other picker.
TEST_CASE("[SceneTree][DateTimePicker] A date before the picker is in the tree prints no warning") {
	ErrorDetector detector;
	DateTimePicker *picker = memnew(DateTimePicker);
	picker->set_offset_minutes(UTC);
	picker->set_value(_utc(24, 18, 30));
	CHECK_FALSE(detector.has_error);
	SceneTree::get_singleton()->get_root()->add_child(picker);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(detector.has_error);
	const Button *picked = Object::cast_to<Button>(picker->get_child(0, true)->get_child(0)->get_child(1)->get_child(7 + 24));
	const Ref<StyleBoxFlat> style = picked->get_theme_stylebox("normal");
	REQUIRE(style.is_valid());
	CHECK(style->get_bg_color() == Color(0.875, 0.875, 0.875)); // It gets its colors with the theme.
	memdelete(picker);
}

TEST_CASE("[SceneTree][DateTimePicker] Sizes and places as in the mockup") {
	TestPicker test;
	CHECK(test.picker->get_size() == Size2(249, 296));
	CHECK(test.get_place(test.get_calendar()) == Rect2(0, 0, 249, 209));
	CHECK(test.get_place(test.get_field(0)) == Rect2(0, 217, 48, 79));
	CHECK(test.get_place(test.get_field(1)) == Rect2(60, 217, 48, 79));
	CHECK(test.get_place(test.get_now()) == Rect2(193, 241, 56, 31));

	SUBCASE("With a Clear button") {
		test.picker->set_clear_button_visible(true);
		test.update();
		CHECK(test.get_place(test.get_now()) == Rect2(193, 223, 56, 31));
		CHECK(test.get_place(test.get_clear()) == Rect2(193, 258, 56, 31));
	}
	SUBCASE("12 hours") {
		test.picker->set_twelve_hour_clock(true);
		test.update();
		CHECK(test.get_place(test.get_am_pm()) == Rect2(112, 241, 44, 31));
		CHECK(test.get_place(test.get_now()) == Rect2(193, 241, 56, 31));
	}
	SUBCASE("Only a date") {
		test.picker->set_time_visible(false);
		test.picker->set_clear_button_visible(true);
		test.update();
		CHECK(test.picker->get_size() == Size2(249, 248));
		CHECK(test.get_place(test.get_clear()) == Rect2(193, 217, 56, 31));
		CHECK(test.get_place(test.get_now()).get_end().x == 189);
		CHECK(test.get_now()->get_text() == "Today");
	}
	SUBCASE("Only a time") {
		test.picker->set_date_visible(false);
		test.update();
		CHECK(test.picker->get_size() == Size2(172, 79));
		CHECK(test.get_place(test.get_now()) == Rect2(116, 24, 56, 31));
		test.picker->set_seconds_visible(true);
		test.update();
		CHECK(test.picker->get_size() == Size2(232, 79));
		CHECK(test.get_place(test.get_field(2)) == Rect2(120, 0, 48, 79));
	}
	SUBCASE("Touch, upright and lying") {
		test.picker->add_theme_constant_override("buttons_height", 44);
		test.update();
		CHECK(test.picker->get_size() == Size2(320, 469));
		CHECK(test.get_place(test.get_now()).size == Size2(56, 44));
		CHECK(test.get_place(test.get_now()).get_end().x == 320);
		test.picker->set_size(Size2(548, 342));
		SceneTree::get_singleton()->process(0);
		CHECK(test.get_place(test.get_field(0)) == Rect2(340, 0, 48, 119));
		CHECK(test.get_place(test.get_now()).position.x == 492);
	}
	SUBCASE("A low window, the time just fits beside the calendar") {
		test.picker->set_size(Size2(249 + 20 + 168, 209));
		SceneTree::get_singleton()->process(0);
		CHECK(test.get_place(test.get_calendar()) == Rect2(0, 0, 249, 209));
		CHECK(test.get_place(test.get_field(0)) == Rect2(269, 0, 48, 79));
		CHECK(test.get_place(test.get_now()) == Rect2(381, 24, 56, 31));
	}
	SUBCASE("The line with the limit") {
		test.picker->set_min_value(_utc(24, 18, 0));
		CHECK(test.play("h 17 Enter") == "2026-12-24|18:00:00");
		const Label *line = Object::cast_to<Label>(test.picker->get_child(1, true));
		CHECK(test.get_place(line).position == Point2(0, 304));
		CHECK(test.picker->get_size() == Size2(MAX(249, line->get_combined_minimum_size().width), 327)); // The line is a little wider.
	}
}

TEST_CASE("[SceneTree][DateTimePicker] Theme: height of the buttons") {
	TestPicker test;
	CHECK(test.picker->get_theme_constant("buttons_height") == 24);
	test.picker->add_theme_constant_override("buttons_height", -1);
	test.update();
	CHECK(test.get_arrow(0, true)->get_size().height == 8);
	CHECK(test.get_now()->get_size().height == 31);
}

TEST_CASE("[SceneTree][DateTimePicker] Theme: weekdays, the picked day and today") {
	TestPicker test;
	const Label *weekday = Object::cast_to<Label>(test.get_calendar()->get_child(1)->get_child(0));
	const Button *picked = test.get_cell(24);
	const Ref<StyleBoxFlat> theme_style = test.picker->get_theme_stylebox("day_picked");
	const Ref<StyleBoxFlat> today_style = test.picker->get_theme_stylebox("day_today");
	REQUIRE(theme_style.is_valid());
	REQUIRE(today_style.is_valid());
	CHECK(test.picker->get_theme_font_size("weekday_font_size") == 13);
	CHECK(weekday->get_theme_font_size("font_size") == 13);
	CHECK(theme_style->get_bg_color() == Color(0.875, 0.875, 0.875));
	CHECK(test.picker->get_theme_color("day_picked_font_color") == Color(0.1, 0.1, 0.1));
	CHECK(today_style->get_border_width(SIDE_TOP) == 1);
	CHECK(today_style->get_border_color() == Color(1, 1, 1, 0.5));

	Ref<StyleBoxFlat> own_style;
	own_style.instantiate();
	own_style->set_bg_color(Color(1, 0, 0));
	test.picker->add_theme_style_override("day_picked", own_style);
	test.picker->add_theme_color_override("day_picked_font_color", Color(0, 0, 1));
	test.picker->add_theme_font_size_override("weekday_font_size", 20);
	test.update();
	const Ref<StyleBoxFlat> style = picked->get_theme_stylebox("normal");
	REQUIRE(style.is_valid());
	CHECK(style->get_bg_color() == Color(1, 0, 0));
	CHECK(picked->get_theme_color("font_color") == Color(0, 0, 1));
	CHECK(weekday->get_theme_font_size("font_size") == 20);

	Ref<StyleBoxFlat> own_today_style;
	own_today_style.instantiate();
	own_today_style->set_bg_color(Color(0, 1, 0));
	test.picker->add_theme_style_override("day_today", own_today_style);
	test.picker->set_value(DateTime());
	test.update();
	int filled = 0;
	for (int i = 0; i < 42; i++) {
		const Ref<StyleBoxFlat> cell_style = test.get_cell(i)->get_theme_stylebox("normal");
		filled += cell_style.is_valid() && cell_style->get_bg_color() == Color(0, 1, 0) ? 1 : 0;
	}
	CHECK(filled == 1);
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-22: pick a day and a time") {
	TestPicker test;
	CHECK(test.get_numbers() == "18 30");
	CHECK(test.play("d25") == "2026-12-25|18:30:00");
	CHECK(test.play("d25") == ""); // The same day.
	CHECK(test.play("m+") == "2026-12-25|18:31:00");
	CHECK(test.play("h-") == "2026-12-25|17:31:00");
	CHECK(test.play("h 8 Enter") == "2026-12-25|08:31:00");
	CHECK(test.get_numbers() == "08 31");
	CHECK(test.play("m 5 Enter") == "2026-12-25|08:05:00");
	CHECK(test.get_numbers() == "08 05");
	CHECK(test.play("m 5 Enter") == "");
	CHECK(test.get_numbers() == "08 05");
	CHECK(test.play("d32") == "2027-01-01|08:05:00"); // A day of the next month.
	CHECK(test.get_month() == "January");
}

TEST_CASE("[SceneTree][DateTimePicker] Carry over") {
	TestPicker test;
	CHECK(test.play("m 90 Enter") == "2026-12-24|19:30:00");
	CHECK(test.play("h 25 Enter") == "2026-12-25|01:30:00");
	test.picker->set_value(DateTime::from_parts(2026, 12, 31, 23, 59, 0, UTC));
	CHECK(test.play("m+") == "2027-01-01|00:00:00");
	CHECK(test.get_month() == "January");

	test.picker->set_date_visible(false); // The day stays.
	test.update(); // The arrows move up. The first event of a click would move them away from the pointer.
	CHECK(test.play("m-") == "2027-01-01|23:59:00");
	CHECK(test.play("m+") == "2027-01-01|00:00:00");
	CHECK(test.play("h 25 Enter") == "2027-01-01|01:00:00");
	CHECK(test.play("m 1380 Enter") == "2027-01-01|00:00:00");
	CHECK(test.play("h 999999999999999999 Enter") == "2027-01-01|15:00:00");
	CHECK(test.get_line() == "");
}

TEST_CASE("[SceneTree][DateTimePicker] Wrong text brings the old number back") {
	TestPicker test;
	for (const char *text : { "abc", "-5", "1.5", "2*30" }) {
		CHECK(test.play(vformat("m %s Enter", text)) == "");
		CHECK(test.get_numbers() == "18 30");
	}
	CHECK(test.play("m Backspace Enter") == "");
	CHECK(test.get_numbers() == "18 30");
	test.picker->set_value(DateTime());
	CHECK(test.play("m x Enter") == "");
	CHECK(test.get_numbers() == "-- --");
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-25: empty and Clear") {
	TestPicker test;
	CHECK_FALSE(test.get_clear()->is_visible());
	test.picker->set_clear_button_visible(true);
	test.update();
	CHECK(test.play("clear") == "-");
	CHECK(test.play("clear") == "");
	CHECK(test.get_numbers() == "-- --");
	CHECK(test.get_arrows() == "xx xx");
	CHECK(test.play("h m Tab") == ""); // Going through the fields changes nothing.
	CHECK(test.get_numbers() == "-- --");

	const DateTime today = DateTime::now().start_of_day(UTC);
	CHECK(test.play("h 0 Enter") == TestPicker::_to_text(today)); // A time without a day is today.
	CHECK(test.get_numbers() == "00 00");
	CHECK(test.play("clear") == "-");
	CHECK(test.play("m+") == TestPicker::_to_text(today)); // The first step only fills the fields.
	CHECK(test.play("clear") == "-");
	CHECK(test.play("d15").ends_with("|00:00:00")); // A picked day starts at 00:00.
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-24: limits") {
	TestPicker test;
	test.picker->set_min_value(_utc(24, 18, 0));
	test.picker->set_max_value(_utc(26, 22, 0));
	CHECK(test.play("h 17 Enter") == "2026-12-24|18:00:00");
	CHECK(test.get_line() == "Earliest: 24 December 2026, 18:00");
	CHECK(test.get_numbers() == "18 00");
	CHECK(test.get_arrows() == "xx ..");
	CHECK(test.get_cell(23)->is_disabled());
	CHECK_FALSE(test.get_cell(24)->is_disabled());
	CHECK(test.play("h 17 Enter") == ""); // The same date, but the line stays.
	CHECK(test.get_line() == "Earliest: 24 December 2026, 18:00");
	CHECK(test.play("h+") == "2026-12-24|19:00:00");
	CHECK(test.get_line() == "");

	CHECK(test.play("d26") == "2026-12-26|19:00:00");
	CHECK(test.play("h 23 Enter") == "2026-12-26|22:00:00");
	CHECK(test.get_line() == "Latest: 26 December 2026, 22:00");
	CHECK(test.get_arrows() == ".. xx");
	test.picker->set_twelve_hour_clock(true);
	test.picker->set_seconds_visible(true);
	CHECK(test.get_line() == "Latest: 26 December 2026, 10:00:00 PM");
	test.picker->set_date_visible(false);
	CHECK(test.get_line() == "Latest: 10:00:00 PM");
	test.picker->hide();
	test.picker->show();
	CHECK(test.get_line() == ""); // No old line when it opens again.
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-24: the line comes only if the player sees a difference") {
	TestPicker test;
	test.picker->set_min_value(_utc(24, 18, 0, 30)); // As `min_value = DateTime.now()`.
	CHECK(test.play("m 0 Enter") == "2026-12-24|18:00:30");
	CHECK(test.get_line() == "");
	CHECK(test.get_arrows() == "xx ..");
	CHECK(test.play("m+") == "2026-12-24|18:01:00");
	CHECK(test.play("m-") == "2026-12-24|18:00:30");
	test.picker->set_value(_utc(25, 0, 0));
	test.picker->set_time_visible(false);
	test.update();
	CHECK(test.play("d24") == "2026-12-24|18:00:30"); // 00:00 of this day is too early, but nobody sees it.
	CHECK(test.get_line() == "");
}

TEST_CASE("[SceneTree][DateTimePicker] Limits and values set by a script") {
	TestPicker test;
	DateTimePicker *picker = test.picker;
	picker->set_max_value(_utc(20, 12, 0));
	CHECK(picker->get_value() == _utc(20, 12, 0));
	picker->set_min_value(_utc(22, 12, 0)); // Raises the latest date too.
	CHECK(picker->get_max_value() == _utc(22, 12, 0));
	CHECK(picker->get_value() == _utc(22, 12, 0));
	picker->set_max_value(_utc(1, 0, 0));
	CHECK(picker->get_max_value() == _utc(22, 12, 0));
	picker->set_max_value(DateTime());
	CHECK(picker->get_max_value().is_empty());
	picker->set_value(_utc(1, 0, 0));
	CHECK(picker->get_value() == _utc(22, 12, 0));
	picker->set_value(DateTime()); // Stays empty.
	picker->set_min_value(_utc(23, 12, 0));
	CHECK(picker->get_value().is_empty());
	picker->set_min_value(DateTime());
	const DateTime exact = DateTime::from_unix_microseconds(_utc(24, 18, 30).get_unix_microseconds() + 12345678);
	picker->set_value(exact);
	CHECK(picker->get_value() == exact); // Also what no field shows.
	CHECK(TestPicker::reports == "");
	CHECK(test.get_line() == "");
	CHECK(test.play("m+") == "2026-12-24|18:31:00");
	picker->set_value(DateTime::from_parts(2027, 3, 1, 0, 0, 0, UTC));
	CHECK(test.get_month() == "March");
}

TEST_CASE("[SceneTree][DateTimePicker] The last and the first year") {
	TestPicker test;
	test.picker->set_value(DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS));
	CHECK(test.get_arrows() == ".. xx");
	test.picker->set_value(DateTime::from_parts(9999, 12, 31, 23, 0, 0, UTC));
	CHECK(test.play("m 90 Enter") == "9999-12-31|23:59:59");
	CHECK(test.get_line() == "Latest: 31 December 9999, 23:59");
	test.picker->set_value(DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));
	CHECK(test.get_arrows() == "xx ..");
}

TEST_CASE("[SceneTree][DateTimePicker] The last and the first day outside of UTC") {
	TestPicker test;
	ErrorDetector errors;
	test.picker->set_offset_minutes(-300); // West: the last hours of the last day are after the range.
	test.picker->set_value(DateTime::from_parts(9999, 12, 31, 12, 0, 0, -300));
	CHECK(test.play("h 23 Enter") == "9999-12-31|23:59:59");
	CHECK(test.get_line() == "Latest: 31 December 9999, 18:59");
	test.picker->set_value(DateTime::from_parts(9999, 12, 30, 23, 0, 0, -300));
	CHECK(test.play("d32") == "9999-12-31|23:59:59");
	CHECK(test.get_line() == "Latest: 31 December 9999, 18:59");
	test.picker->set_value(DateTime::from_parts(1, 1, 1, 12, 0, 0, -300));
	CHECK(test.play("h 1 Enter") == "0001-01-01|06:00:00");
	CHECK(test.get_line() == "");

	test.picker->set_offset_minutes(300); // East: the first hours of the first day are before the range.
	test.picker->set_value(DateTime::from_parts(9999, 12, 31, 12, 0, 0, 300));
	CHECK(test.play("h 23 Enter") == "9999-12-31|18:00:00");
	CHECK(test.get_line() == "");
	test.picker->set_value(DateTime::from_parts(1, 1, 2, 2, 0, 0, 300));
	CHECK(test.play("d0") == "0001-01-01|00:00:00");
	CHECK(test.get_line() == "Earliest: 1 January 0001, 05:00");
	test.picker->set_twelve_hour_clock(true);
	test.picker->set_value(DateTime::from_parts(1, 1, 1, 13, 0, 0, 300));
	test.update();
	CHECK(test.play("ampm") == "0001-01-01|00:00:00");
	CHECK_FALSE(errors.has_error);
}

// Berlin in 2026.
static int _berlin_rule(int64_t p_unix_time) {
	return p_unix_time >= 1774746000 && p_unix_time < 1792890000 ? 120 : 60;
}

TEST_CASE("[SceneTree][DateTimePicker] Clock changes") {
	TestPicker test;
	DateTime::set_test_offset_rule(_berlin_rule);
	test.picker->set_offset_minutes(DateTime::LOCAL_TIME);
	test.picker->set_value(DateTime::from_parts(2026, 3, 29, 1, 30));
	CHECK(test.play("h 2 Enter") == "2026-03-29|01:30:00"); // The clock jumps from 02:00 to 03:00.
	CHECK(test.get_numbers() == "03 30");
	CHECK(test.play("h-") == "2026-03-29|00:30:00");
	CHECK(test.get_numbers() == "01 30");
	CHECK(test.play("h+") == "2026-03-29|01:30:00");
	CHECK(test.get_numbers() == "03 30");

	test.picker->set_value(DateTime::from_unix_time(1792890000 + 1800)); // The second 02:30 of the night in October.
	CHECK(test.get_numbers() == "02 30");
	CHECK(test.play("m 45 Enter") == "2026-10-25|01:45:00"); // Not the first 02:45.
	CHECK(test.play("h+") == "2026-10-25|02:45:00");
	CHECK(test.get_numbers() == "03 45");
	DateTime::set_test_offset_rule(nullptr);
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-30: the time zone of the player") {
	TestPicker test;
	test.picker->set_offset_minutes(330);
	CHECK(test.picker->get_value() == _utc(24, 18, 30)); // The same moment, at 00:00 of the next day.
	CHECK(test.get_numbers() == "00 00");
	CHECK(test.play("d24") == "2026-12-23|18:30:00");
	ERR_PRINT_OFF;
	test.picker->set_offset_minutes(7);
	test.picker->set_offset_minutes(855);
	ERR_PRINT_ON;
	CHECK(test.picker->get_offset_minutes() == 330);
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-28: 12 hours") {
	TestPicker test;
	test.picker->set_twelve_hour_clock(true);
	test.update();
	CHECK(test.get_numbers() == "6 30");
	CHECK(test.get_am_pm()->get_text() == "PM");
	CHECK(test.play("ampm") == "2026-12-24|06:30:00");
	CHECK(test.get_am_pm()->get_text() == "AM");
	CHECK(test.play("h 18 Enter") == "2026-12-24|18:30:00");
	CHECK(test.play("h 12 Enter") == "2026-12-24|12:30:00");
	CHECK(test.play("ampm") == "2026-12-24|00:30:00");
	CHECK(test.get_numbers() == "12 30");
	CHECK(test.play("h 1 Enter") == "2026-12-24|01:30:00");
	CHECK(test.play("h 0 Enter") == "2026-12-24|00:30:00");
	test.picker->set_max_value(_utc(24, 11, 0));
	CHECK(test.play("ampm") == "2026-12-24|11:00:00");
	CHECK(test.get_line() == "Latest: 24 December 2026, 11:00 AM");
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-28: first weekday") {
	TestPicker test;
	CHECK(test.picker->get_first_weekday() == WEEKDAY_MONDAY);
	CHECK(test.get_cell(1)->get_text() == "1");
	test.picker->set_first_weekday(WEEKDAY_SUNDAY);
	CHECK(test.get_cell(2)->get_text() == "1");
	ERR_PRINT_OFF;
	test.picker->set_first_weekday(Weekday(7));
	ERR_PRINT_ON;
	CHECK(test.picker->get_first_weekday() == WEEKDAY_SUNDAY);
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-23: the Now button") {
	TestPicker test;
	test.picker->set_value(DateTime());
	const int64_t before = DateTime::now().get_unix_microseconds();
	const String first_report = test.play("now");
	const int64_t picked = test.picker->get_value().get_unix_microseconds();
	CHECK(first_report == TestPicker::_to_text(test.picker->get_value()));
	CHECK(picked % 60000000 == 0); // No field shows the seconds.
	CHECK(picked > before - 60000000);
	CHECK(picked <= DateTime::now().get_unix_microseconds());

	test.picker->set_date_visible(false);
	test.picker->set_value(_utc(1, 0, 0));
	test.update();
	const String report = test.play("now");
	// At 00:00 the time of now is the one already set, then nothing changes.
	CHECK(report == (test.picker->get_value() == _utc(1, 0, 0) ? String() : TestPicker::_to_text(test.picker->get_value())));
	CHECK(test.get_value().begins_with("2026-12-01")); // Without the calendar the day stays.
	test.picker->set_date_visible(true);
	test.picker->set_time_visible(false);
	test.update();
	const String today = TestPicker::_to_text(DateTime::now().start_of_day(UTC));
	CHECK(test.play("now") == today);
	test.picker->set_max_value(DateTime::from_parts(2020, 1, 1, 0, 0, 0, UTC));
	test.picker->set_value(DateTime());
	CHECK(test.play("now") == "2020-01-01|00:00:00"); // Today is later, the limit counts.
	CHECK(test.picker->get_value() == test.picker->get_max_value());
	CHECK(test.get_line().begins_with("Latest: "));
	test.picker->set_now_button_visible(false);
	CHECK_FALSE(test.get_time()->is_visible());
}

TEST_CASE("[SceneTree][DateTimePicker] Switched off and hidden") {
	TestPicker test;
	test.picker->set_editable(false);
	test.update();
	CHECK(test.get_arrows() == ".. ..");
	CHECK(test.get_now()->is_disabled());
	CHECK(test.get_cell(24)->is_disabled());
	CHECK(test.play("h+ d25 now") == "");
	test.picker->focus_first_field();
	CHECK(test.picker->get_viewport()->gui_get_focus_owner() == nullptr);
	test.picker->set_value(_utc(26, 1, 2)); // A script still can.
	CHECK(test.get_numbers() == "01 02");

	test.picker->set_editable(true);
	test.picker->focus_first_field();
	CHECK(test.get_cell(26)->has_focus());
	test.picker->set_date_visible(false);
	test.picker->focus_first_field();
	CHECK(test.get_line_edit(0)->has_focus());
	CHECK(test.picker->get_configuration_warnings().is_empty());
	test.picker->set_time_visible(false);
	CHECK(test.picker->get_configuration_warnings().size() == 1);
	CHECK_FALSE(test.get_time()->is_visible());
}

static void _remove_picker(const DateTime &p_value, DateTimePicker *p_picker) {
	p_picker->get_parent()->remove_child(p_picker);
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-26: a script in value_changed") {
	TestPicker test;
	test.picker->set_accept_callback(callable_mp_static(&TestPicker::_accept));
	SUBCASE("Writes the value back") {
		test.picker->set_min_value(_utc(24, 18, 0));
		test.picker->connect("value_changed", callable_mp(test.picker, &DateTimePicker::set_value));
		CHECK(test.play("h 17 Tab") == "2026-12-24|18:00:00");
		CHECK(test.get_line() != "");
	}
	SUBCASE("Removes the picker") {
		test.picker->set_time_visible(false);
		test.update();
		test.picker->connect("value_changed", callable_mp_static(&_remove_picker).bind(test.picker));
		TestPicker::_click(test.get_cell(25));
		CHECK(TestPicker::reports == "2026-12-25|00:00:00 "); // Nothing to close any more.
	}
}

TEST_CASE("[SceneTree][DateTimePicker] When a popup around it may close") {
	TestPicker test;
	test.picker->set_accept_callback(callable_mp_static(&TestPicker::_accept));
	test.picker->set_instant_keys(true);
	CHECK(test.play("d25") == "2026-12-25|18:30:00");
	CHECK(test.play("d25") == ""); // The player still needs the clock.
	CHECK(test.play("Enter") == "!"); // The focus is on the picked day.
	CHECK(test.play("Right Enter") == "2026-12-26|18:30:00");
	CHECK(test.play("Left Enter Enter") == "2026-12-25|18:30:00 !");
	CHECK(test.play("m Enter") == "!");
	test.picker->set_min_value(_utc(25, 18, 0));
	CHECK(test.play("h 17 Enter") == "2026-12-25|18:00:00"); // The first Enter after a jump only confirms the line.
	CHECK(test.play("Enter") == "!");
	test.picker->set_time_visible(false);
	test.update();
	CHECK(test.play("d26") == "2026-12-26|00:00:00 !");
	CHECK(test.play("d26") == "!");
}

TEST_CASE("[SceneTree][DateTimePicker] REQ-29: German and right to left") {
	TestPicker test;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("December", "Dezember"); // codespell:ignore dezember
	german->add_message("Earliest: %s", String::utf8("Frühestens: %s"));
	german->add_message("Now", "Jetzt");
	german->add_message("Hour", "Stunde");
	german->add_message("Th", "Do");
	translation_server->add_translation(german);
	translation_server->set_locale("de");
	test.picker->set_min_value(_utc(24, 18, 0));
	CHECK(test.play("h 17 Enter") == "2026-12-24|18:00:00");
	CHECK(test.get_line() == String::utf8("Frühestens: 24 Dezember 2026, 18:00")); // codespell:ignore dezember
	const Label *unit = Object::cast_to<Label>(test.get_field(0)->get_node(NodePath("Unit")));
	const Label *weekday = Object::cast_to<Label>(test.get_calendar()->get_child(1)->get_child(3));
	CHECK(test.get_now()->get_text() == "Now"); // The key, the button itself translates it.
	CHECK(test.get_now()->can_auto_translate());
	CHECK(test.get_now()->atr(test.get_now()->get_text()) == "Jetzt");
	CHECK(unit->can_auto_translate());
	CHECK(unit->atr(unit->get_text()) == "Stunde");
	CHECK(weekday->can_auto_translate());
	CHECK(weekday->atr(weekday->get_text()) == "Do");
	CHECK(test.get_place(test.get_now()) == Rect2(193, 241, 56, 31));

	translation_server->set_locale("ar");
	test.update();
	CHECK(test.picker->is_layout_rtl());
	CHECK(test.get_calendar()->is_layout_rtl());
	// Everything starts at the right edge. The line with the limit is wider than the calendar, so there is room on the left.
	CHECK(test.get_line() != "");
	const float right = test.picker->get_size().width;
	CHECK(right > 249);
	CHECK(test.get_place(test.get_calendar()) == Rect2(right - 249, 0, 249, 209));
	CHECK(test.get_place(test.get_time()) == Rect2(right - 249, 217, 249, 79));
	CHECK(test.get_place(test.get_field(0)).position.x == right - 249); // 18:30 stays 18:30.
	CHECK(test.get_place(test.get_field(1)).position.x == right - 249 + 60);
	CHECK(test.get_place(test.get_now()).get_end().x == right);

	test.picker->set_min_value(_utc(24, 17, 0)); // A new limit hides the line.
	test.update();
	CHECK(test.get_line() == "");
	CHECK(test.picker->get_size() == Size2(249, 296));
	CHECK(test.get_place(test.get_calendar()) == Rect2(0, 0, 249, 209));
	CHECK(test.get_place(test.get_time()) == Rect2(0, 217, 249, 79));
	CHECK(test.get_place(test.get_field(0)).position.x == 0);
	CHECK(test.get_place(test.get_field(1)).position.x == 60);
	CHECK(test.get_place(test.get_now()).get_end().x == 249);
	translation_server->set_locale(old_locale);
	translation_server->remove_translation(german);
}

TEST_CASE("[SceneTree][DateTimePicker] Words and tooltips") {
	TestPicker test;
	const char *names[3] = { "Hour", "Minute", "Second" };
	for (int i = 0; i < 3; i++) { // Not below the numbers, only in the tooltip and for screen readers.
		const Label *unit = Object::cast_to<Label>(test.get_field(i)->get_node(NodePath("Unit")));
		CHECK_FALSE(unit->is_visible());
		CHECK(test.get_line_edit(i)->get_tooltip_text() == names[i]);
	}
	CHECK(test.get_arrow(1, true)->get_tooltip_text() == "One minute more");
	CHECK(test.get_arrow(1, false)->get_tooltip_text() == "One minute less");
	CHECK(test.get_now()->get_text() == "Now");
	CHECK(test.get_now()->get_tooltip_text() == "Use the current date and time");
	CHECK(test.get_clear()->get_tooltip_text() == "Remove the date");
	test.picker->set_time_visible(false);
	CHECK(test.get_now()->get_tooltip_text() == "Use the current date");
}

TEST_CASE("[SceneTree][DateTimePicker] Saved in a scene and duplicated") {
	TestPicker test;
	test.picker->set_min_value(_utc(20, 0, 0));
	test.picker->set_max_value(_utc(28, 0, 0));
	test.picker->set_seconds_visible(true);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(test.picker) == OK);
	Node *copies[2] = { scene->instantiate(), test.picker->duplicate() };
	for (Node *node : copies) {
		const DateTimePicker *copy = Object::cast_to<DateTimePicker>(node);
		REQUIRE(copy);
		CHECK(copy->get_value() == _utc(24, 18, 30));
		CHECK(copy->get_min_value() == _utc(20, 0, 0));
		CHECK(copy->get_max_value() == _utc(28, 0, 0));
		CHECK(copy->get_offset_minutes() == UTC);
		CHECK(copy->are_seconds_visible());
		CHECK(copy->get_child_count(true) == 2);
		memdelete(node);
	}
}

} // namespace TestDateTimePicker

#endif // ADVANCED_GUI_DISABLED
