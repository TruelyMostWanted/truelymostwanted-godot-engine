/**************************************************************************/
/*  picker_calendar.h                                                     */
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

#pragma once

#include "core/math/date_time.h"
#include "scene/gui/box_container.h"

class Button;
class GridContainer;
class Label;
class OptionButton;
class SpinBox;
class StyleBox;

// Internal: one month of days with its header, a part of DateTimePicker (#2428).
// A day the player picks is the new day at once, `day_picked` reports it, also if it is the old one. The arrows, the month
// and the year only turn the page. No setter emits a signal, and none but show_month_of() and focus_day() turns the page,
// except when the limits exclude it.
class PickerCalendar : public VBoxContainer {
	GDCLASS(PickerCalendar, VBoxContainer);

	static constexpr int COLUMNS = 7;
	static constexpr int CELLS = 6 * COLUMNS;
	static constexpr int64_t DAY = 86400000000; // In microseconds.
	static constexpr int64_t FIRST_DAY = DateTime::MIN_UNIX_MICROSECONDS / DAY;
	static constexpr int64_t LAST_DAY = DateTime::MAX_UNIX_MICROSECONDS / DAY;
	static constexpr int64_t NO_DAY = INT64_MIN;

	enum Look {
		LOOK_OTHER_MONTH = 1,
		LOOK_TODAY = 2,
		LOOK_PICKED = 4,
	};

	Button *previous = nullptr;
	OptionButton *month = nullptr;
	SpinBox *year = nullptr;
	Button *next = nullptr;
	GridContainer *days = nullptr;
	Label *weekdays[COLUMNS] = {};
	Button *cells[CELLS] = {};
	int looks[CELLS] = {}; // Flags of `Look`, what the theme overrides of the cell show now.

	DateTime day;
	DateTime min_value;
	DateTime max_value;
	int64_t offset_minutes = DateTime::LOCAL_TIME;
	int first_weekday = 1;
	bool editable = true;

	Ref<StyleBox> picked_style;
	Ref<StyleBox> today_style;
	Color picked_font_color;

	// Days are counted from 1 January 1970 on the calendar of the zone, a page is year * 12 + month - 1.
	int64_t picked_day = NO_DAY;
	int64_t min_day = FIRST_DAY;
	int64_t max_day = LAST_DAY;
	int64_t page = 1970 * 12;
	int64_t first_cell = 0; // The day in the first cell.
	int64_t cursor = 0; // The one day that Tab and the D-pad reach from outside.
	bool updating = false;
	bool by_accept = false; // The last input on a day was `ui_accept`, not a click.

	static int64_t _get_page_of(int64_t p_day);
	static int64_t _get_first_day(int64_t p_page);
	int64_t _to_day(const DateTime &p_date) const;
	void _count_days();
	bool _can_pick(int64_t p_day) const;
	int _get_focused_cell() const;

	void _show_page(int64_t p_page);
	void _turn_page(int p_direction);
	void _update();
	void _update_header();
	void _update_cell(int p_cell, int64_t p_day, int p_look);
	void _update_look(int p_cell, int p_look);
	void _update_theme();
	void _update_arrows();

	bool _move_cursor(int64_t p_day);
	void _page_gui_input(const Ref<InputEvent> &p_event);
	void _day_gui_input(const Ref<InputEvent> &p_event, int p_cell);
	void _day_pressed(int p_cell);
	void _month_selected(int p_index);
	void _year_changed(double p_value);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_day(const DateTime &p_day);
	// 00:00 of the picked day in the zone, or no date.
	DateTime get_day() const;
	// No date is no limit. Only the days count, not the time.
	void set_limits(const DateTime &p_min_value, const DateTime &p_max_value);
	void set_first_weekday(int p_weekday); // As in Time::Weekday, 0 is Sunday.
	void set_offset_minutes(int64_t p_offset_minutes);
	void set_editable(bool p_editable);
	// Below 0 counts as 0: the buttons are as high as their text needs.
	void set_buttons_height(int p_height);
	// From the theme of the picker. The days have no look before.
	void set_look(const Ref<StyleBox> &p_day_picked, const Color &p_day_picked_font_color, const Ref<StyleBox> &p_day_today, int p_weekday_font_size);
	// Without a date: the current month.
	void show_month_of(const DateTime &p_date);
	// The picked day, or today.
	void focus_day();
	// In `day_picked`: the player has used Enter or a gamepad.
	bool is_picked_by_accept() const { return by_accept; }

	PickerCalendar();
};
