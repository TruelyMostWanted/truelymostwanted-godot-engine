/**************************************************************************/
/*  date_time_picker_button.h                                             */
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
#include "scene/gui/button.h"

class DateTimePicker;
class PopupPanel;
class ScrollContainer;

// Shows a date and opens a DateTimePicker in a popup, as TimeSpanPickerButton does for a duration (#2431).
class DateTimePickerButton : public Button {
	GDCLASS(DateTimePickerButton, Button);

	PopupPanel *popup = nullptr;
	ScrollContainer *scroll = nullptr;
	DateTimePicker *picker = nullptr;

	DateTime value;
	DateTime min_value;
	DateTime max_value;
	int64_t offset_minutes = DateTime::LOCAL_TIME;
	Weekday first_weekday = WEEKDAY_MONDAY;
	String text_format;
	String placeholder_text;
	bool date_visible = true;
	bool time_visible = true;
	bool seconds_visible = false;
	bool now_button_visible = true;
	bool clear_button_visible = false;
	bool twelve_hour_clock = false;

	String written_text; // A text of the user stays until the date changes.
	DateTime old_value; // From before the popup opened.
	bool popup_open = false;
	bool popup_above = false;
	bool popup_was_open = false; // A click on the button closes the popup first, and must not open it again.
	bool canceled = false;

	void _write_text();
	void _format_changed();
	void _create_popup();
	void _update_picker();
	void _update_scroll();
	Rect2i _get_popup_rect() const;

	void _about_to_popup();
	void _popup_input(const Ref<InputEvent> &p_event);
	void _popup_hidden();
	void _picker_resized();
	void _picker_value_changed(const DateTime &p_value);

	virtual void pressed() override;

protected:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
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
	void set_text_format(const String &p_format);
	String get_text_format() const;
	void set_placeholder_text(const String &p_text);
	String get_placeholder_text() const;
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
	void set_twelve_hour_clock(bool p_enabled);
	bool is_twelve_hour_clock() const;

	DateTimePicker *get_picker();
	PopupPanel *get_popup();

	DateTimePickerButton();
};
