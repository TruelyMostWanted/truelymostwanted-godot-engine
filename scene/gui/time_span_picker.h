/**************************************************************************/
/*  time_span_picker.h                                                    */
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

#include "scene/gui/box_container.h"
#include "scene/gui/button.h"

class Label;
class PickerNumberField;
class PopupPanel;
class ScrollContainer;

// Lets the player set a duration with one number field per unit, within limits (#2103).
// The fields show the size of the duration, its sign is kept apart. One function splits it into the numbers of the
// visible fields, one puts it together again.
class TimeSpanPicker : public VBoxContainer {
	GDCLASS(TimeSpanPicker, VBoxContainer);

	enum Unit {
		UNIT_DAYS,
		UNIT_HOURS,
		UNIT_MINUTES,
		UNIT_SECONDS,
		UNIT_MILLISECONDS,
		UNIT_MAX,
	};

	enum Limit {
		LIMIT_NONE,
		LIMIT_LONGEST,
		LIMIT_SHORTEST,
	};

	static constexpr int64_t UNIT_MICROSECONDS[UNIT_MAX] = { 86400000000, 3600000000, 60000000, 1000000, 1000 };

	struct ThemeCache {
		int buttons_height = 0;
		int unit_font_size = 0;
		Ref<StyleBox> sign_pressed;
		Color sign_pressed_font_color;
	} theme_cache;

	HBoxContainer *fields_box = nullptr;
	VBoxContainer *sign_box = nullptr; // Shown and hidden as a whole, an empty column would keep its gap.
	Control *sign_space = nullptr; // Brings `sign` down to the numbers.
	Button *sign = nullptr;
	PickerNumberField *fields[UNIT_MAX] = {};
	Label *limit_label = nullptr;

	TimeSpan value;
	TimeSpan min_value;
	TimeSpan max_value = TimeSpan(999, 23, 59, 59, 999);
	bool sign_dimmed = false; // The minus is on and cannot be switched off.
	bool minus = false; // The sign of the numbers in the fields. At zero it waits for the next number.
	bool editable = true;
	bool changing_visibility = false; // A field that is hidden while the player types reports its number.
	Limit shown_limit = LIMIT_NONE;
	bool limit_unread = false; // The next Enter only confirms the line, it does not close a popup.
	Callable accept_callback;

	static uint64_t _get_magnitude(const TimeSpan &p_value);
	PickerNumberField *_get_first_visible_field() const;
	// Too large a magnitude gives the longest duration of this sign.
	TimeSpan _compose(uint64_t p_magnitude) const;
	// Returns the part that the visible fields show.
	uint64_t _split(uint64_t p_magnitude, int64_t (&r_numbers)[UNIT_MAX]) const;
	// Returns false if the step would go below 0 or leave the limits.
	bool _get_stepped_value(Unit p_unit, int p_direction, TimeSpan &r_value) const;

	void _update_minus();
	void _update_sign();
	void _update_sign_look();
	void _update_sign_place();
	void _update_fields();
	void _update_max_numbers();
	void _update_limit_label();
	void _set_shown_limit(Limit p_limit);
	void _limits_changed();
	void _change_value(uint64_t p_magnitude);
	void _number_submitted(int64_t p_number, int p_unit);
	void _stepped(int p_direction, int p_unit);
	void _sign_pressed();
	void _accepted();

	void _set_unit_visible(Unit p_unit, bool p_visible);
	bool _is_unit_visible(Unit p_unit) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_value(const TimeSpan &p_value);
	TimeSpan get_value() const;
	void set_min_value(const TimeSpan &p_min_value);
	TimeSpan get_min_value() const;
	void set_max_value(const TimeSpan &p_max_value);
	TimeSpan get_max_value() const;
	void set_editable(bool p_editable);
	bool is_editable() const;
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

	void focus_first_field();

	// For TimeSpanPickerButton and TimeSpanDialog, not bound.
	// As set_value(), but a minus that waits at zero is gone too.
	void restore_value(const TimeSpan &p_value);
	bool is_limit_shown() const;
	void set_instant_keys(bool p_enabled);
	// Called on Enter and `ui_accept` in a field, but not on the first one after a jump to a limit.
	void set_accept_callback(const Callable &p_callback);

	PackedStringArray get_configuration_warnings() const override;

	TimeSpanPicker();
};

// Shows a duration as text and opens a TimeSpanPicker in a popup (#2109). It holds the duration, the limits and the
// visible fields itself: the popup and its picker are created when they are needed for the first time.
class TimeSpanPickerButton : public Button {
	GDCLASS(TimeSpanPickerButton, Button);

	PopupPanel *popup = nullptr;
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

	TimeSpan old_value; // From before the popup opened.
	bool popup_open = false;
	bool popup_above = false;
	bool popup_was_open = false; // A click on the button closes the popup first, and must not open it again.
	bool canceled = false;

	void _write_value(const TimeSpan &p_value);
	void _create_popup();
	void _update_picker();
	void _update_scroll();
	Rect2i _get_popup_rect() const;

	void _about_to_popup();
	void _popup_input(const Ref<InputEvent> &p_event);
	void _popup_hidden();
	void _picker_resized();
	void _picker_value_changed(const TimeSpan &p_value);

	virtual void pressed() override;

protected:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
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

	TimeSpanPicker *get_picker();
	PopupPanel *get_popup();

	TimeSpanPickerButton();
};
