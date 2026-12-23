/**************************************************************************/
/*  date_time_picker.h                                                    */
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
#include "core/os/time.h"
#include "scene/gui/box_container.h"

class Button;
class FlexContainer;
class Label;
class PickerCalendar;
class PickerNumberField;

// Lets the player pick a date and a time with a calendar and number fields, within limits (#2430).
// A "clock" is what the player reads in the zone of the picker, in microseconds since 1 January 1970 without any offset.
class DateTimePicker : public VBoxContainer {
	GDCLASS(DateTimePicker, VBoxContainer);

	enum Unit {
		UNIT_HOUR,
		UNIT_MINUTE,
		UNIT_SECOND,
		UNIT_MAX,
	};

	enum Limit {
		LIMIT_NONE,
		LIMIT_EARLIEST,
		LIMIT_LATEST,
	};

	static constexpr int64_t DAY = 86400000000; // In microseconds, as the units.
	static constexpr int64_t UNIT_MICROSECONDS[UNIT_MAX] = { 3600000000, 60000000, 1000000 };

	struct ThemeCache {
		int buttons_height = 0;
		int weekday_font_size = 0;
		Ref<StyleBox> day_picked;
		Ref<StyleBox> day_today;
		Color day_picked_font_color;
	} theme_cache;

	FlexContainer *content = nullptr;
	PickerCalendar *calendar = nullptr;
	HBoxContainer *time_box = nullptr;
	PickerNumberField *fields[UNIT_MAX] = {};
	// The columns beside the fields start with a space that brings the rest to the height of the numbers.
	VBoxContainer *colon_boxes[UNIT_MAX - 1] = {};
	VBoxContainer *am_pm_box = nullptr;
	Button *am_pm = nullptr;
	Control *time_gap = nullptr;
	VBoxContainer *buttons_box = nullptr;
	BoxContainer *buttons = nullptr;
	Button *now = nullptr;
	Button *clear = nullptr;
	Label *limit_label = nullptr;

	DateTime value;
	DateTime min_value;
	DateTime max_value;
	int64_t offset_minutes = DateTime::LOCAL_TIME;
	Weekday first_weekday = WEEKDAY_MONDAY;
	bool twelve_hour_clock = false;
	bool editable = true;
	bool date_visible = true;
	bool time_visible = true;
	bool seconds_visible = false;
	bool now_button_visible = true;
	bool clear_button_visible = false;

	bool changing_visibility = false; // A field that is hidden while the player types reports its number.
	Limit shown_limit = LIMIT_NONE;
	bool limit_unread = false; // The next Enter only confirms the line, it does not close a popup.
	Callable accept_callback;

	int64_t _get_clock(const DateTime &p_date) const;
	// INT64_MAX for a clock after the last year.
	int64_t _from_clock(int64_t p_clock) const;
	int64_t _get_shown_part(const DateTime &p_date) const;
	int64_t _cut_hidden_part(int64_t p_microseconds) const;
	// The moment that a change of the time starts from: without the hidden part, or today at 00:00.
	int64_t _get_base() const;
	int64_t _get_moved_time(int64_t p_microseconds) const;
	int64_t _get_stepped_time(int p_unit, int p_direction) const;
	// Returns the limit only if the player sees a difference.
	Limit _apply_limits(int64_t p_wanted, DateTime &r_value) const;

	void _update_value();
	void _update_buttons();
	void _update_visibility();
	void _update_layout();
	void _update_limit_label();
	void _set_shown_limit(Limit p_limit);
	void _limits_changed();

	void _change_value(int64_t p_wanted);
	void _day_picked();
	void _number_submitted(int64_t p_number, int p_unit);
	void _stepped(int p_direction, int p_unit);
	void _am_pm_pressed();
	void _now_pressed();
	void _clear_pressed();
	void _accepted();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_value(const DateTime &p_value);
	DateTime get_value() const;
	void set_min_value(const DateTime &p_min_value);
	DateTime get_min_value() const;
	void set_max_value(const DateTime &p_max_value);
	DateTime get_max_value() const;
	void set_offset_minutes(int64_t p_offset_minutes);
	int64_t get_offset_minutes() const;
	void set_first_weekday(Weekday p_weekday);
	Weekday get_first_weekday() const;
	void set_twelve_hour_clock(bool p_enabled);
	bool is_twelve_hour_clock() const;
	void set_editable(bool p_editable);
	bool is_editable() const;
	void set_date_visible(bool p_visible);
	bool is_date_visible() const;
	void set_time_visible(bool p_visible);
	bool is_time_visible() const;
	void set_seconds_visible(bool p_visible);
	bool are_seconds_visible() const;
	void set_now_button_visible(bool p_visible);
	bool is_now_button_visible() const;
	void set_clear_button_visible(bool p_visible);
	bool is_clear_button_visible() const;

	void focus_first_field();

	// For DateTimePickerButton and DateTimeDialog, not bound.
	bool is_limit_shown() const;
	void set_instant_keys(bool p_enabled);
	// The layout follows a new theme one call later. This does it at once, before a size is needed.
	void update_layout();
	// The size without scrolling: the time below the calendar, or beside it if only that fits.
	Size2 get_fitting_size(const Size2 &p_available) const;
	// Called on Enter and `ui_accept` in a field or on the picked day, but not on the first one after a jump to a limit, and
	// on every picked day if there is no time.
	void set_accept_callback(const Callable &p_callback);

	PackedStringArray get_configuration_warnings() const override;

	DateTimePicker();
};
