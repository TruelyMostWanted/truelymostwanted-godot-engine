/**************************************************************************/
/*  date_time_dialog.h                                                    */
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
#include "scene/gui/dialogs.h"

class DateTimePicker;
class LineEdit;
class ScrollContainer;

// A ConfirmationDialog around a DateTimePicker, as TimeSpanDialog is for a duration (#2432). The picker has the date that
// the player is changing, `value` takes it over on OK or Enter and gives the old one back on Cancel.
class DateTimeDialog : public ConfirmationDialog {
	GDCLASS(DateTimeDialog, ConfirmationDialog);

	ScrollContainer *scroll = nullptr;
	DateTimePicker *picker = nullptr;

	DateTime value;
	DateTime min_value;
	DateTime max_value;
	int64_t offset_minutes = DateTime::LOCAL_TIME;
	Weekday first_weekday = WEEKDAY_MONDAY;
	bool twelve_hour_clock = false;
	bool date_visible = true;
	bool time_visible = true;
	bool seconds_visible = false;
	bool now_button_visible = true;
	bool clear_button_visible = false;

	Size2i fitted_size; // The size without extra room, to shrink again when the line with the limit goes.
	bool enter_pressed = false; // The current event. `ui_accept` of a gamepad only picks a day or ends the change of one number.
	DateTime enter_day; // The picked day from before Enter.

	DateTime _get_limited(const DateTime &p_date) const;
	DateTime _get_picked_day() const;
	void _update_title();
	void _update_picker();
	void _update_ok_button();
	void _update_scroll();
	void _update_size();
	void _fit_position();
	void _picker_resized();
	void _picker_value_changed(const DateTime &p_value);
	void _picker_accepted();
	LineEdit *_get_focused_number() const;
	void _keep_typing();

protected:
	virtual void _input_from_window(const Ref<InputEvent> &p_event) override;
	virtual void _pre_popup(const Size2i &p_size) override;
	virtual void _post_popup() override;
	virtual void ok_pressed() override;
	virtual void cancel_pressed() override;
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

	DateTimePicker *get_picker() const;

	DateTimeDialog();
};
