/**************************************************************************/
/*  time_span_dialog.h                                                    */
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

#include "scene/gui/dialogs.h"

class ScrollContainer;
class TimeSpanPicker;

// A ConfirmationDialog around a TimeSpanPicker (#2112). The picker has the number that the player is changing, `value`
// takes it over on OK or Enter and gives the old one back on Cancel.
class TimeSpanDialog : public ConfirmationDialog {
	GDCLASS(TimeSpanDialog, ConfirmationDialog);

	ScrollContainer *scroll = nullptr;
	TimeSpanPicker *picker = nullptr;

	TimeSpan value;
	TimeSpan min_value;
	TimeSpan max_value = TimeSpan(999, 23, 59, 59, 999);
	bool days_visible = true;
	bool hours_visible = true;
	bool minutes_visible = true;
	bool seconds_visible = true;
	bool milliseconds_visible = true;

	Size2i fitted_size; // The size without extra room, to shrink again when the line with the limit goes.
	bool enter_pressed = false; // The current event. `ui_accept` of a gamepad ends only the change of one number.

	void _update_picker();
	void _update_scroll();
	void _update_size();
	void _picker_resized();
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
	void set_value(const TimeSpan &p_value);
	TimeSpan get_value() const;
	void set_min_value(const TimeSpan &p_min_value);
	TimeSpan get_min_value() const;
	void set_max_value(const TimeSpan &p_max_value);
	TimeSpan get_max_value() const;
	void set_days_visible(bool p_visible);
	bool are_days_visible() const;
	void set_hours_visible(bool p_visible);
	bool are_hours_visible() const;
	void set_minutes_visible(bool p_visible);
	bool are_minutes_visible() const;
	void set_seconds_visible(bool p_visible);
	bool are_seconds_visible() const;
	void set_milliseconds_visible(bool p_visible);
	bool are_milliseconds_visible() const;

	TimeSpanPicker *get_picker() const;

	TimeSpanDialog();
};
