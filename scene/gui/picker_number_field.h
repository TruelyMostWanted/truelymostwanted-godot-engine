/**************************************************************************/
/*  picker_number_field.h                                                 */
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

class Button;
class Label;
class LineEdit;
class SpinBox;
class Timer;

// Internal: one number with an arrow above and below and its unit, a part of TimeSpanPicker (#2100) and DateTimePicker.
// The field never changes its number by itself. It reports what the player wants with `number_submitted` (typed),
// `stepped` (1 or -1) and `accepted` (Enter, `ui_accept` of a gamepad); the picker answers with `set_number()`, also in
// the middle of a signal. No setter emits a signal.
class PickerNumberField : public VBoxContainer {
	GDCLASS(PickerNumberField, VBoxContainer);

	static constexpr double REPEAT_DELAY = 0.6; // As in SpinBox.
	static constexpr double REPEAT_INTERVAL = 0.075;
	static constexpr int64_t MAX_TYPED_NUMBER = 999999999999999999; // 18 digits, so a longer text never overflows.

	Button *up = nullptr;
	SpinBox *value = nullptr;
	LineEdit *line_edit = nullptr; // The one inside `value`.
	Button *down = nullptr;
	Label *unit = nullptr;
	Timer *repeat_timer = nullptr;

	String unit_full_name;
	int64_t number = 0;
	int64_t max_number = 0;
	bool empty = false; // Shows `--`, `number` is 0.
	bool two_digits = false;
	bool can_step_up = true;
	bool can_step_down = true;
	bool editable = true;
	bool instant_keys = false;
	bool name_visible = true;

	bool changing = false; // Started with `ui_accept` of a gamepad: up and down change the number.
	bool up_held = false; // The arrow sent `button_down`, so its `pressed` is no click of a screen reader.
	bool down_held = false;

	int repeat_direction = 0;
	StringName repeat_action; // The held action of a gamepad, empty for an arrow.

	static String _number_to_text(int64_t p_number);
	bool _text_to_number(const String &p_text, int64_t &r_number) const;
	String _get_shown_text() const;
	void _write_number();
	void _restore_shown_text();
	bool _take_typed_number(int64_t &r_number);
	void _submit_typed_number();
	void _accept();
	void _end_change();
	void _stop_changing();
	void _deselect_if_idle();

	bool _can_step(int p_direction) const;
	void _step(int p_direction, bool p_repeat = false, const StringName &p_action = StringName());
	void _stop_repeat();
	void _repeat_timeout();
	void _update_buttons();

	void _arrow_down(int p_direction);
	void _arrow_up(int p_direction);
	void _arrow_pressed(int p_direction);

	void _number_gui_input(const Ref<InputEvent> &p_event);
	void _key_input(const Ref<InputEvent> &p_event);
	void _joypad_input(const Ref<InputEvent> &p_event);
	void _editing_toggled(bool p_editing);
	void _focus_exited();
	void _range_value_changed(double p_value);

	void _update_widths();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The styles of a Button. The editor themes have all of them and give each button the margins of the largest one.
	static constexpr const char *BUTTON_STATES[10] = { "normal", "hover", "pressed", "hover_pressed", "disabled", "normal_mirrored", "hover_mirrored", "pressed_mirrored", "hover_pressed_mirrored", "disabled_mirrored" };

	// All four are translation keys. The full name is the tooltip of a shortened unit and read by screen readers, the
	// other two are the tooltips of the arrows.
	void set_unit(const String &p_name, const String &p_full_name, const String &p_more_text, const String &p_less_text);
	void set_number(int64_t p_number);
	int64_t get_number() const;
	// Shows `--` until the next set_number(). Every typed number counts then, also 0.
	void clear_number();
	// 5 is shown as `05`.
	void set_two_digits(bool p_enabled);
	// Makes the field wide enough for this number. A larger one can still be typed, the picker carries it over.
	void set_max_number(int64_t p_max_number);
	void set_can_step(bool p_up, bool p_down);
	void set_editable(bool p_editable);
	// Below 0 counts as 0: the arrows are as high as their icon needs.
	void set_buttons_height(int p_height);
	void set_unit_font_size(int p_font_size);
	// Hidden, the full name is the tooltip of the number.
	void set_name_visible(bool p_visible);
	// The height they really have.
	float get_buttons_height() const;
	float get_number_height() const;
	// For a popup: up and down of a gamepad work without `ui_accept`, and Enter does not end the typing.
	void set_instant_keys(bool p_enabled);
	void focus_number();

	// Also for PickerCalendar: the button has a box only under the mouse, and gets as low as its text or icon. The styles are
	// the ones of Button in the theme of `p_theme_owner`.
	static void add_flat_styles(Button *p_button, const Control *p_theme_owner);

	PickerNumberField();
};
