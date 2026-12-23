/**************************************************************************/
/*  time_span_dialog.cpp                                                  */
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

#include "time_span_dialog.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/time_span_picker.h"

// The limits first, so a long duration is not cut.
void TimeSpanDialog::_update_picker() {
	picker->set_min_value(min_value);
	picker->set_max_value(max_value);
	picker->restore_value(value);
	picker->set_days_visible(days_visible);
	picker->set_hours_visible(hours_visible);
	picker->set_minutes_visible(minutes_visible);
	picker->set_seconds_visible(seconds_visible);
	picker->set_milliseconds_visible(milliseconds_visible);
}

// The dialog is as wide as the picker. Only if the window around it is narrower, the fields scroll.
void TimeSpanDialog::_update_scroll() {
	const float window_width = get_usable_parent_rect().size.width / get_content_scale_factor();
	const float available = Math::floor(window_width - get_theme_stylebox(SceneStringName(panel))->get_minimum_size().width);
	const bool narrow = available > 0 && picker->get_combined_minimum_size().width > available;
	scroll->set_horizontal_scroll_mode(narrow ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_custom_minimum_size(Size2(narrow ? available : 0, 0));
	scroll->set_clip_contents(narrow); // The focus ring of the outer fields reaches into the margin of the dialog.
}

// A window only grows by itself. A width or height that a script or the player made larger stays.
void TimeSpanDialog::_update_size() {
	const Size2i old_min_size = get_clamped_minimum_size();
	_update_scroll();
	const Size2i new_min_size = get_clamped_minimum_size();
	Size2i new_size = get_size();
	for (int i = 0; i < 2; i++) {
		if (new_size[i] == fitted_size[i] || new_size[i] == old_min_size[i]) {
			new_size[i] = new_min_size[i];
		}
	}
	fitted_size = new_min_size;
	set_size(new_size);
}

// For example, the line with the limit has appeared.
void TimeSpanDialog::_picker_resized() {
	if (is_inside_tree() && is_visible()) {
		_update_size();
	}
}

void TimeSpanDialog::_picker_accepted() {
	if (enter_pressed && !get_ok_button()->is_disabled()) {
		_ok_pressed();
	}
}

LineEdit *TimeSpanDialog::_get_focused_number() const {
	Control *focus_owner = gui_get_focus_owner();
	return focus_owner && picker->is_ancestor_of(focus_owner) ? Object::cast_to<LineEdit>(focus_owner) : nullptr;
}

// Enter has ended the typing, but after a jump to a limit the dialog is still open.
void TimeSpanDialog::_keep_typing() {
	LineEdit *number = is_visible() ? _get_focused_number() : nullptr;
	if (number && !number->is_editing()) {
		number->edit();
	}
}

// Comes before the fields get the event.
void TimeSpanDialog::_input_from_window(const Ref<InputEvent> &p_event) {
	enter_pressed = Ref<InputEventKey>(p_event).is_valid() && p_event->is_action_pressed("ui_text_submit");
	if (enter_pressed) {
		_keep_typing(); // Else the first Enter after a click on an arrow would only start the typing.
		callable_mp(this, &TimeSpanDialog::_keep_typing).call_deferred();
	}
	// `ui_close_dialog` has no button of a gamepad by default.
	if (get_close_on_escape() && Ref<InputEventJoypadButton>(p_event).is_valid() && p_event->is_action_pressed("ui_cancel", false, true) && !p_event->is_action_pressed("ui_close_dialog", false, true)) {
		_cancel_pressed();
	}
	ConfirmationDialog::_input_from_window(p_event);
}

void TimeSpanDialog::_pre_popup(const Size2i &p_size) {
	ConfirmationDialog::_pre_popup(p_size);
	_update_picker();
	_update_size();
}

void TimeSpanDialog::_post_popup() {
	ConfirmationDialog::_post_popup();
	picker->focus_first_field();
}

// The signal comes last, a script may change everything in it.
void TimeSpanDialog::ok_pressed() {
	// Enter has submitted the number already. With `dialog_hide_on_ok` off, the player types on.
	LineEdit *number = enter_pressed && is_visible() ? nullptr : _get_focused_number();
	if (number) {
		number->release_focus(); // A half typed number counts too.
	}
	value = CLAMP(picker->get_value(), min_value, max_value);
	emit_signal(SNAME("value_selected"), value);
}

void TimeSpanDialog::cancel_pressed() {
	LineEdit *number = _get_focused_number();
	if (number) {
		number->release_focus(); // Else a half typed number would reach the picker later.
	}
	_update_picker();
}

void TimeSpanDialog::set_value(const TimeSpan &p_value) {
	value = CLAMP(p_value, min_value, max_value);
	picker->set_value(value);
}

TimeSpan TimeSpanDialog::get_value() const {
	return value;
}

void TimeSpanDialog::set_min_value(const TimeSpan &p_min_value) {
	min_value = p_min_value;
	max_value = MAX(max_value, min_value);
	value = CLAMP(value, min_value, max_value);
	picker->set_min_value(min_value);
}

TimeSpan TimeSpanDialog::get_min_value() const {
	return min_value;
}

void TimeSpanDialog::set_max_value(const TimeSpan &p_max_value) {
	max_value = MAX(p_max_value, min_value);
	value = CLAMP(value, min_value, max_value);
	picker->set_max_value(max_value);
}

TimeSpan TimeSpanDialog::get_max_value() const {
	return max_value;
}

void TimeSpanDialog::set_days_visible(bool p_visible) {
	days_visible = p_visible;
	picker->set_days_visible(days_visible);
}

bool TimeSpanDialog::are_days_visible() const {
	return days_visible;
}

void TimeSpanDialog::set_hours_visible(bool p_visible) {
	hours_visible = p_visible;
	picker->set_hours_visible(hours_visible);
}

bool TimeSpanDialog::are_hours_visible() const {
	return hours_visible;
}

void TimeSpanDialog::set_minutes_visible(bool p_visible) {
	minutes_visible = p_visible;
	picker->set_minutes_visible(minutes_visible);
}

bool TimeSpanDialog::are_minutes_visible() const {
	return minutes_visible;
}

void TimeSpanDialog::set_seconds_visible(bool p_visible) {
	seconds_visible = p_visible;
	picker->set_seconds_visible(seconds_visible);
}

bool TimeSpanDialog::are_seconds_visible() const {
	return seconds_visible;
}

void TimeSpanDialog::set_milliseconds_visible(bool p_visible) {
	milliseconds_visible = p_visible;
	picker->set_milliseconds_visible(milliseconds_visible);
}

bool TimeSpanDialog::are_milliseconds_visible() const {
	return milliseconds_visible;
}

TimeSpanPicker *TimeSpanDialog::get_picker() const {
	return picker;
}

void TimeSpanDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "value"), &TimeSpanDialog::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &TimeSpanDialog::get_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &TimeSpanDialog::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &TimeSpanDialog::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &TimeSpanDialog::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &TimeSpanDialog::get_max_value);
	ClassDB::bind_method(D_METHOD("set_days_visible", "visible"), &TimeSpanDialog::set_days_visible);
	ClassDB::bind_method(D_METHOD("are_days_visible"), &TimeSpanDialog::are_days_visible);
	ClassDB::bind_method(D_METHOD("set_hours_visible", "visible"), &TimeSpanDialog::set_hours_visible);
	ClassDB::bind_method(D_METHOD("are_hours_visible"), &TimeSpanDialog::are_hours_visible);
	ClassDB::bind_method(D_METHOD("set_minutes_visible", "visible"), &TimeSpanDialog::set_minutes_visible);
	ClassDB::bind_method(D_METHOD("are_minutes_visible"), &TimeSpanDialog::are_minutes_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &TimeSpanDialog::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &TimeSpanDialog::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_milliseconds_visible", "visible"), &TimeSpanDialog::set_milliseconds_visible);
	ClassDB::bind_method(D_METHOD("are_milliseconds_visible"), &TimeSpanDialog::are_milliseconds_visible);

	ClassDB::bind_method(D_METHOD("get_picker"), &TimeSpanDialog::get_picker);

	// Scenes load in this order: the limits first, so a long duration is not cut.
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "days_visible"), "set_days_visible", "are_days_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hours_visible"), "set_hours_visible", "are_hours_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "minutes_visible"), "set_minutes_visible", "are_minutes_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "milliseconds_visible"), "set_milliseconds_visible", "are_milliseconds_visible");

	ADD_SIGNAL(MethodInfo("value_selected", PropertyInfo(Variant::TIME_SPAN, "value")));
}

TimeSpanDialog::TimeSpanDialog() {
	set_title(ETR("Set a Duration"));
	set_min_size(Size2i(174, 70)); // Room for the title and the cross.
	fitted_size = get_size(); // ConfirmationDialog has made it wider, that is no size of a script.
	// The same room beside and between the buttons, see also `buttons_min_width` in the default theme.
	get_ok_button()->get_parent_control()->add_theme_constant_override("separation", 0);

	// The press takes the focus from a half typed number. A number outside the limits then shows the line, and the
	// buttons move away from the pointer before it is released.
	get_ok_button()->set_action_mode(BaseButton::ACTION_MODE_BUTTON_PRESS);
	get_cancel_button()->set_action_mode(BaseButton::ACTION_MODE_BUTTON_PRESS);

	scroll = memnew(ScrollContainer);
	scroll->set_name("Scroll");
	scroll->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED); // See _update_scroll().
	scroll->set_follow_focus(true);
	picker = memnew(TimeSpanPicker);
	picker->set_name("Picker");
	picker->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	picker->set_accept_callback(callable_mp(this, &TimeSpanDialog::_picker_accepted));
	picker->connect(SceneStringName(minimum_size_changed), callable_mp(this, &TimeSpanDialog::_picker_resized));
	scroll->add_child(picker);
	add_child(scroll, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().
}
