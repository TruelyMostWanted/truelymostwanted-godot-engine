/**************************************************************************/
/*  test_picker_calendar.cpp                                              */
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

TEST_FORCE_LINK(test_picker_calendar)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/string/translation_server.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/picker_calendar.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestPickerCalendar {

static constexpr int64_t UTC = DateTime::UTC;

// December 2026 with the 24th picked, as in the mockup.
struct TestCalendar {
	PickerCalendar *calendar = memnew(PickerCalendar);
	HBoxContainer *header = Object::cast_to<HBoxContainer>(calendar->get_child(0));
	Button *previous = Object::cast_to<Button>(header->get_child(0));
	OptionButton *month = Object::cast_to<OptionButton>(header->get_child(1));
	SpinBox *year = Object::cast_to<SpinBox>(header->get_child(2));
	Button *next = Object::cast_to<Button>(header->get_child(3));
	GridContainer *days = Object::cast_to<GridContainer>(calendar->get_child(1));
	static inline int picks;

	static void _picked() { picks++; }

	TestCalendar() {
		picks = 0;
		calendar->set_offset_minutes(UTC);
		calendar->set_day(DateTime::from_parts(2026, 12, 24, 18, 30, 0, UTC));
		calendar->show_month_of(calendar->get_day());
		calendar->connect("day_picked", callable_mp_static(&_picked));
		SceneTree::get_singleton()->get_root()->add_child(calendar);
		const StringName picker = "DateTimePicker"; // It hands its theme to the calendar.
		calendar->set_look(calendar->get_theme_stylebox("day_picked", picker), calendar->get_theme_color("day_picked_font_color", picker), calendar->get_theme_stylebox("day_today", picker), calendar->get_theme_font_size("weekday_font_size", picker));
		static constexpr const char *ACTIONS[5] = { "ui_accept", "ui_up", "ui_down", "ui_left", "ui_right" };
		static constexpr JoyButton BUTTONS[5] = { JoyButton::A, JoyButton::DPAD_UP, JoyButton::DPAD_DOWN, JoyButton::DPAD_LEFT, JoyButton::DPAD_RIGHT };
		for (int i = 0; i < 5; i++) { // By default these actions have only keys.
			InputMap::get_singleton()->action_add_event(ACTIONS[i], _pad(BUTTONS[i], false));
		}
		update();
	}
	~TestCalendar() {
		if (calendar) {
			memdelete(calendar);
		}
	}

	static Ref<InputEvent> _pad(JoyButton p_button, bool p_pressed) {
		Ref<InputEventJoypadButton> event;
		event.instantiate();
		event->set_button_index(p_button);
		event->set_pressed(p_pressed);
		return event;
	}

	void update() {
		MessageQueue::get_singleton()->flush();
		calendar->reset_size();
		SceneTree::get_singleton()->process(0);
		MessageQueue::get_singleton()->flush();
	}
	void key(Key p_key) {
		SEND_GUI_KEY_EVENT(p_key);
		SEND_GUI_KEY_UP_EVENT(p_key);
		MessageQueue::get_singleton()->flush();
	}
	void pad(JoyButton p_button) {
		_SEND_DISPLAYSERVER_EVENT(_pad(p_button, true));
		_SEND_DISPLAYSERVER_EVENT(_pad(p_button, false));
		MessageQueue::get_singleton()->flush();
	}
	void click(const Control *p_control) {
		const Point2 position = p_control->get_global_rect().get_center();
		SEND_GUI_MOUSE_MOTION_EVENT(position, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		MessageQueue::get_singleton()->flush();
	}

	Label *weekday(int p_column) const { return Object::cast_to<Label>(days->get_child(p_column)); }
	Button *cell(int p_index) const { return Object::cast_to<Button>(days->get_child(7 + p_index)); }
	String page() const { return vformat("%s %d", month->get_text(), int(year->get_value())); }
	String picked() const { return calendar->get_day().is_empty() ? String("-") : calendar->get_day().format("yyyy-MM-dd", UTC); }
	String focused() const {
		const Control *owner = calendar->get_viewport()->gui_get_focus_owner();
		return owner ? owner->get_accessibility_name() : String();
	}
	// The texts of the cells that can be picked, the first and the last one.
	String enabled() const {
		String first, last;
		for (int i = 0; i < 42; i++) {
			if (!cell(i)->is_disabled()) {
				last = cell(i)->get_text();
				first = first.is_empty() ? last : first;
			}
		}
		return first + ".." + last;
	}
};

static Color _get_background(const Button *p_cell, const StringName &p_state) {
	const Ref<StyleBoxFlat> style = p_cell->get_theme_stylebox(p_state);
	return style.is_valid() ? style->get_bg_color() : Color(0, 0, 0, 0);
}

TEST_CASE("[SceneTree][PickerCalendar] Sizes and places as in the mockup") {
	TestCalendar test;
	CHECK(test.calendar->get_combined_minimum_size() == Size2(249, 209));
	CHECK(Rect2(test.previous->get_position(), test.previous->get_size()) == Rect2(0, 0, 24, 31));
	CHECK(Rect2(test.month->get_position(), test.month->get_size()) == Rect2(28, 0, 125, 31));
	CHECK(Rect2(test.year->get_position(), test.year->get_size()) == Rect2(157, 0, 64, 31));
	CHECK(test.year->get_line_edit()->get_size() == Size2(46, 31));
	CHECK(Rect2(test.next->get_position(), test.next->get_size()) == Rect2(225, 0, 24, 31));
	CHECK(test.days->get_position().y == 35);
	CHECK(test.cell(0)->get_position().y == 20);
	CHECK(test.cell(7)->get_position().y == 46);

	CHECK(test.cell(8)->get_size().height == 24);
	CHECK(test.weekday(0)->get_size().height == 18);

	test.calendar->set_buttons_height(44);
	test.update();
	CHECK(test.calendar->get_combined_minimum_size() == Size2(320, 342));
	CHECK(test.cell(8)->get_position() == Point2(46, 66));
	CHECK(test.cell(8)->get_size() == Size2(44, 44));
	CHECK(test.month->get_size() == Size2(156, 44));
	test.calendar->set_buttons_height(-5);
	test.update();
	CHECK(test.cell(8)->get_size().height == test.cell(8)->get_minimum_size().height);
}

TEST_CASE("[SceneTree][PickerCalendar] The year is as wide as four digits") {
	TestCalendar test;
	const LineEdit *line_edit = test.year->get_line_edit();
	for (const int font_size : { 16, 32 }) {
		CAPTURE(font_size);
		Ref<Theme> theme;
		theme.instantiate();
		theme->set_font_size("font_size", "LineEdit", font_size);
		test.calendar->set_theme(theme);
		test.update();
		const float text_width = line_edit->get_theme_font("font")->get_string_size("8888", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width;
		CHECK(line_edit->get_size().width == Math::ceil(text_width + line_edit->get_theme_stylebox("normal")->get_minimum_size().width + 1)); // 1: the caret.
	}
}

TEST_CASE("[SceneTree][PickerCalendar] Days and looks") {
	TestCalendar test;
	CHECK(test.page() == "December 2026");
	CHECK(test.weekday(0)->get_text() == "Mo");
	CHECK(test.weekday(6)->get_text() == "Su");
	CHECK(test.cell(0)->get_text() == "30");
	CHECK(test.cell(1)->get_text() == "1");
	CHECK(test.cell(31)->get_text() == "31");
	CHECK(test.cell(41)->get_text() == "10");
	CHECK(test.cell(24)->get_accessibility_name() == "Thursday, 24 December 2026");

	for (const char *state : { "normal", "hover", "pressed" }) {
		CAPTURE(state);
		CHECK(_get_background(test.cell(24), state).is_equal_approx(Color(0.875, 0.875, 0.875)));
	}
	CHECK(_get_background(test.cell(24), "disabled").is_equal_approx(Color(0.875, 0.875, 0.875, 0.5)));
	CHECK(test.cell(24)->get_theme_color("font_color") == Color(0.1, 0.1, 0.1));
	CHECK(test.cell(24)->get_theme_color("font_focus_color") == Color(0.1, 0.1, 0.1));
	CHECK(test.cell(24)->get_theme_color("font_disabled_color").is_equal_approx(Color(0.1, 0.1, 0.1, 0.54)));
	CHECK(Ref<StyleBoxEmpty>(test.cell(1)->get_theme_stylebox("normal")).is_valid()); // A box only under the mouse.
	CHECK(Ref<StyleBoxEmpty>(test.cell(1)->get_theme_stylebox("disabled")).is_valid());
	CHECK(_get_background(test.cell(1), "hover").is_equal_approx(Color(0.225, 0.225, 0.225, 0.6)));
	CHECK(test.cell(1)->get_theme_color("font_color") == Color(1, 1, 1));
	for (const Button *arrow : { test.previous, test.next }) {
		CHECK(Ref<StyleBoxEmpty>(arrow->get_theme_stylebox("normal")).is_valid());
		CHECK(_get_background(arrow, "hover").is_equal_approx(Color(0.225, 0.225, 0.225, 0.6)));
	}
	CHECK(Ref<StyleBoxEmpty>(test.cell(0)->get_theme_stylebox("normal")).is_valid());
	CHECK(test.cell(0)->get_theme_color("font_color") == Color(1, 1, 1, 0.5));

	test.calendar->set_day(DateTime());
	CHECK(test.page() == "December 2026"); // Only show_month_of() turns the page.
	CHECK(test.picked() == "-");
	CHECK(Ref<StyleBoxEmpty>(test.cell(24)->get_theme_stylebox("normal")).is_valid());
	CHECK(test.cell(24)->get_theme_color("font_color") == Color(1, 1, 1));

	test.calendar->show_month_of(DateTime());
	const String today = DateTime::now().format("dddd, d MMMM yyyy", UTC);
	int frames = 0;
	for (int i = 0; i < 42; i++) {
		const Ref<StyleBoxFlat> style = test.cell(i)->get_theme_stylebox("normal");
		if (style.is_valid() && style->get_border_width(SIDE_LEFT) == 1) {
			frames++;
			CHECK(test.cell(i)->get_accessibility_name() == today);
			CHECK(style->get_border_color() == Color(1, 1, 1, 0.5));
			CHECK_FALSE(style->is_draw_center_enabled());
			const Ref<StyleBoxFlat> hover = test.cell(i)->get_theme_stylebox("hover"); // The box under the mouse keeps the frame.
			REQUIRE(hover.is_valid());
			CHECK(hover->is_draw_center_enabled());
			CHECK(hover->get_border_width(SIDE_LEFT) == 1);
			CHECK(hover->get_border_color() == Color(1, 1, 1, 0.5));
		}
	}
	CHECK(frames == 1);
	CHECK(TestCalendar::picks == 0);
}

TEST_CASE("[SceneTree][PickerCalendar] The page turns without changing the day") {
	TestCalendar test;
	test.click(test.next);
	CHECK(test.page() == "January 2027");
	test.click(test.previous);
	test.click(test.previous);
	CHECK(test.page() == "November 2026");
	test.month->emit_signal("item_selected", 1);
	CHECK(test.page() == "February 2026");
	CHECK(test.cell(0)->get_text() == "26");
	test.year->set_value(2028);
	CHECK(test.page() == "February 2028");
	CHECK(test.cell(29)->get_text() == "29"); // A leap year, 1 February is a Tuesday.
	CHECK(test.picked() == "2026-12-24");
	CHECK(TestCalendar::picks == 0);
}

TEST_CASE("[SceneTree][PickerCalendar] Pick a day with mouse, keys and gamepad") {
	TestCalendar test;
	test.click(test.cell(19));
	CHECK(test.picked() == "2026-12-19");
	CHECK(TestCalendar::picks == 1);
	test.click(test.cell(19)); // The same day is a pick too.
	CHECK(TestCalendar::picks == 2);
	test.click(test.cell(32));
	CHECK(test.picked() == "2027-01-01");
	CHECK(test.page() == "January 2027");
	CHECK(test.focused() == "Friday, 1 January 2027");

	test.key(Key::LEFT);
	CHECK(test.focused() == "Thursday, 31 December 2026");
	CHECK(test.page() == "January 2027"); // This page shows it too.
	test.key(Key::DOWN);
	test.key(Key::RIGHT);
	CHECK(test.focused() == "Friday, 8 January 2027");
	test.key(Key::UP);
	CHECK(test.focused() == "Friday, 1 January 2027");
	CHECK(test.picked() == "2027-01-01");
	test.key(Key::PAGEUP);
	CHECK(test.page() == "December 2026");
	CHECK(test.focused() == "Tuesday, 1 December 2026");
	test.key(Key::LEFT);
	test.key(Key::LEFT); // Before the first cell.
	CHECK(test.page() == "November 2026");
	CHECK(test.focused() == "Sunday, 29 November 2026");
	test.key(Key::PAGEDOWN);
	test.key(Key::ENTER);
	CHECK(test.picked() == "2026-12-29");
	CHECK(TestCalendar::picks == 4);

	test.pad(JoyButton::DPAD_RIGHT);
	test.pad(JoyButton::DPAD_UP);
	test.pad(JoyButton::RIGHT_SHOULDER);
	CHECK(test.focused() == "Saturday, 23 January 2027");
	test.pad(JoyButton::LEFT_SHOULDER);
	test.pad(JoyButton::A);
	CHECK(test.picked() == "2026-12-23");
	CHECK(TestCalendar::picks == 5);

	for (int i = 0; i < 4; i++) {
		test.key(Key::UP); // 16, 9, 2, then out of the days.
	}
	CHECK(test.header->is_ancestor_of(test.calendar->get_viewport()->gui_get_focus_owner()));
	test.key(Key::PAGEDOWN); // Works in the header too.
	CHECK(test.page() == "January 2027");
}

TEST_CASE("[SceneTree][PickerCalendar] focus_day() and the end of a month") {
	TestCalendar test;
	test.calendar->set_day(DateTime::from_parts(2027, 1, 31, 0, 0, 0, UTC));
	test.calendar->focus_day();
	CHECK(test.page() == "January 2027");
	CHECK(test.focused() == "Sunday, 31 January 2027");
	test.key(Key::PAGEDOWN);
	CHECK(test.focused() == "Sunday, 28 February 2027");

	test.calendar->set_day(DateTime());
	test.calendar->focus_day();
	CHECK(test.focused() == DateTime::now().format("dddd, d MMMM yyyy", UTC));
	int tab_stops = 0;
	for (int i = 0; i < 42; i++) {
		tab_stops += test.cell(i)->get_focus_mode() == Control::FOCUS_ALL ? 1 : 0;
	}
	CHECK(tab_stops == 1);
}

TEST_CASE("[SceneTree][PickerCalendar] Limits and not editable") {
	TestCalendar test;
	const DateTime first = DateTime::from_parts(2026, 12, 24, 18, 0, 0, UTC);
	const DateTime last = DateTime::from_parts(2027, 2, 3, 22, 0, 0, UTC);
	test.calendar->set_limits(first, last);
	CHECK(test.enabled() == "24..10");
	CHECK(test.previous->is_disabled());
	CHECK_FALSE(test.next->is_disabled());
	CHECK(test.month->is_item_disabled(10));
	CHECK_FALSE(test.month->is_item_disabled(11));

	test.calendar->focus_day();
	test.key(Key::LEFT);
	test.key(Key::PAGEUP);
	CHECK(test.focused() == "Thursday, 24 December 2026");
	test.click(test.cell(23));
	CHECK(TestCalendar::picks == 0);

	test.year->set_value(2027); // December 2027 is outside, so it is the last month inside.
	CHECK(test.page() == "February 2027");
	CHECK(test.enabled() == "1..3");
	CHECK(test.next->is_disabled());
	test.calendar->set_limits(DateTime(), first);
	CHECK(test.page() == "December 2026");
	CHECK(test.enabled() == "30..24");
	CHECK(test.next->is_disabled());

	test.calendar->set_limits(DateTime(), DateTime());
	test.calendar->focus_day();
	test.calendar->set_editable(false);
	CHECK(test.enabled() == "..");
	CHECK(test.calendar->get_viewport()->gui_get_focus_owner() == nullptr);
	CHECK(test.month->is_disabled());
	CHECK_FALSE(test.year->is_editable());
	CHECK(test.weekday(0)->get_self_modulate().is_equal_approx(Color(1, 1, 1, 0.4)));
	CHECK(test.year->get_self_modulate() == Color(1, 1, 1, 0.5)); // Its arrows are gray too.
	test.calendar->set_editable(true);
	CHECK(test.weekday(0)->get_self_modulate().is_equal_approx(Color(1, 1, 1, 0.8)));
	CHECK(test.year->get_self_modulate() == Color(1, 1, 1));
	test.calendar->set_editable(false);
	test.click(test.next);
	test.click(test.cell(1));
	test.calendar->focus_day();
	CHECK(test.page() == "December 2026");
	CHECK(test.calendar->get_viewport()->gui_get_focus_owner() == nullptr);
	CHECK(TestCalendar::picks == 0);
}

TEST_CASE("[SceneTree][PickerCalendar] First and last year") {
	TestCalendar test;
	test.calendar->show_month_of(DateTime::from_parts(1, 1, 1, 0, 0, 0, UTC));
	CHECK(test.previous->is_disabled());
	CHECK(test.cell(0)->get_text() == "1"); // A Monday.
	test.calendar->set_first_weekday(0);
	CHECK(test.cell(0)->get_text() == "");
	CHECK(test.cell(0)->is_disabled());
	test.calendar->set_offset_minutes(60);
	ErrorDetector errors;
	test.click(test.cell(1));
	CHECK_FALSE(errors.has_error);
	CHECK(test.calendar->get_day() == DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));

	test.calendar->show_month_of(DateTime::from_parts(9999, 12, 31, 0, 0, 0, UTC));
	CHECK(test.next->is_disabled());
	CHECK(test.enabled() == "28..31");
}

TEST_CASE("[SceneTree][PickerCalendar] First and last day outside of UTC") {
	TestCalendar test;
	ErrorDetector errors;
	for (const int offset : { -300, 300 }) {
		INFO(offset);
		test.calendar->set_offset_minutes(offset);
		test.calendar->show_month_of(DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));
		test.update();
		test.click(test.cell(0));
		// West of UTC the day begins at 05:00 UTC, east of it before the range.
		CHECK(test.calendar->get_day() == DateTime::from_parts(1, 1, 1, offset < 0 ? 5 : 0, 0, 0, UTC));
		test.calendar->show_month_of(DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS));
		test.update();
		CHECK(test.cell(32)->get_text() == "31");
		test.click(test.cell(32));
		CHECK(test.calendar->get_day() == DateTime::from_parts(9999, 12, 31, 0, 0, 0, offset));
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][PickerCalendar] First day of the week and time zone") {
	TestCalendar test;
	test.calendar->set_first_weekday(0);
	CHECK(test.weekday(0)->get_text() == "Su");
	CHECK(test.cell(0)->get_text() == "29");
	CHECK(test.cell(2)->get_text() == "1");
	CHECK(test.cell(41)->get_text() == "9");
	ERR_PRINT_OFF;
	test.calendar->set_first_weekday(7);
	ERR_PRINT_ON;
	CHECK(test.weekday(0)->get_text() == "Su");

	test.calendar->set_day(DateTime::from_parts(2026, 12, 24, 18, 30, 0, UTC));
	test.calendar->set_offset_minutes(540); // In Tokyo it is already the 25th.
	CHECK(test.calendar->get_day() == DateTime::from_parts(2026, 12, 25, 0, 0, 0, 540));
	test.click(test.cell(2));
	CHECK(test.calendar->get_day() == DateTime::from_parts(2026, 12, 1, 0, 0, 0, 540));
}

TEST_CASE("[SceneTree][PickerCalendar] Translated and from right to left") {
	TestCalendar test;
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	Ref<Translation> arabic;
	arabic.instantiate();
	arabic->set_locale("ar");
	arabic->add_message("December", String::utf8("ديسمبر"));
	arabic->add_message("Mo", String::utf8("ن"));
	translation_server->add_translation(arabic);
	translation_server->set_locale("ar");
	test.update();

	CHECK(test.calendar->is_layout_rtl());
	CHECK(test.month->atr(test.month->get_text()) == String::utf8("ديسمبر"));
	CHECK(test.weekday(0)->atr(test.weekday(0)->get_text()) == String::utf8("ن"));
	CHECK(test.cell(24)->get_accessibility_name().contains(String::utf8("ديسمبر")));
	CHECK(test.previous->get_position().x > test.month->get_position().x);
	CHECK(test.month->get_position().x > test.year->get_position().x);
	CHECK(test.year->get_position().x > test.next->get_position().x);
	CHECK(test.cell(0)->get_position().x > test.cell(6)->get_position().x);
	CHECK(test.previous->get_button_icon() == test.calendar->get_theme_icon("arrow_collapsed", "Tree"));

	test.calendar->focus_day();
	test.key(Key::LEFT); // The next day is on the left.
	test.key(Key::ENTER);
	CHECK(test.picked() == "2026-12-25");
	test.pad(JoyButton::LEFT_SHOULDER);
	CHECK(int(test.year->get_value()) == 2027);

	translation_server->set_locale(old_locale);
	translation_server->remove_translation(arabic);
}

TEST_CASE("[SceneTree][PickerCalendar] Tooltips, and a script that frees the calendar") {
	TestCalendar test;
	CHECK(test.previous->get_tooltip_text() == "Previous month");
	CHECK(test.next->get_tooltip_text() == "Next month");
	test.calendar->connect("day_picked", callable_mp((Node *)test.calendar, &Node::queue_free));
	test.click(test.cell(3));
	SceneTree::get_singleton()->process(0);
	CHECK(TestCalendar::picks == 1);
	test.calendar = nullptr; // Already freed.
}

} // namespace TestPickerCalendar

#endif // ADVANCED_GUI_DISABLED
