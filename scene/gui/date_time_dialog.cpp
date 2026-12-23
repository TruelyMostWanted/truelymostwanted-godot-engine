/**************************************************************************/
/*  date_time_dialog.cpp                                                  */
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

#include "date_time_dialog.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/date_time_picker.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/scroll_container.h"

DateTime DateTimeDialog::_get_limited(const DateTime &p_date) const {
	if (p_date.is_empty()) {
		return p_date; // No date is within every limit.
	}
	const DateTime limited = MAX(p_date, min_value); // No date comes before every date.
	return max_value.is_empty() ? limited : MIN(limited, max_value);
}

DateTime DateTimeDialog::_get_picked_day() const {
	return picker->get_value().start_of_day(offset_minutes);
}

// Only the default title follows the visible parts, not one of a script.
void DateTimeDialog::_update_title() {
	const String both = ETR("Pick a Date and Time");
	const String only_date = ETR("Pick a Date");
	const String only_time = ETR("Pick a Time");
	const String old_title = get_title();
	if (old_title == both || old_title == only_date || old_title == only_time) {
		set_title(date_visible == time_visible ? both : (date_visible ? only_date : only_time));
	}
}

// The limits first, so the date is not moved by old ones. The date also turns the page back.
void DateTimeDialog::_update_picker() {
	picker->set_offset_minutes(offset_minutes);
	picker->set_first_weekday(first_weekday);
	picker->set_twelve_hour_clock(twelve_hour_clock);
	picker->set_date_visible(date_visible);
	picker->set_time_visible(time_visible);
	picker->set_seconds_visible(seconds_visible);
	picker->set_now_button_visible(now_button_visible);
	picker->set_clear_button_visible(clear_button_visible);
	picker->set_min_value(min_value);
	picker->set_max_value(max_value);
	picker->set_value(value);
	_update_ok_button();
}

// Without the Clear button the game always gets a date.
void DateTimeDialog::_update_ok_button() {
	get_ok_button()->set_disabled(picker->get_value().is_empty() && !clear_button_visible);
}

// The dialog is as large as the picker. Only if the window around it is smaller, the picker scrolls.
void DateTimeDialog::_update_scroll() {
	Size2 available = get_usable_parent_rect().size;
	available.height -= get_theme_constant(SNAME("title_height"));
	available = available / get_content_scale_factor() - get_theme_stylebox(SceneStringName(panel))->get_minimum_size();
	const int buttons_height = get_ok_button()->get_parent_control()->get_combined_minimum_size().height;
	available.height -= MAX(buttons_height, get_theme_constant(SNAME("buttons_min_height"))) + get_theme_constant(SNAME("buttons_separation"));
	available = available.floor();
	if (available.width <= 0 || available.height <= 0) {
		available = Size2(1e6, 1e6); // No screen is known.
	}

	Size2 fitting_size = picker->get_fitting_size(available);
	bool narrow = fitting_size.width > available.width;
	if (narrow) {
		fitting_size.height += scroll->get_h_scroll_bar()->get_combined_minimum_size().height;
	}
	const bool low = fitting_size.height > available.height;
	if (low) {
		fitting_size.width += scroll->get_v_scroll_bar()->get_combined_minimum_size().width;
		narrow = fitting_size.width > available.width;
	}
	// Never SCROLL_MODE_DISABLED: the picker gets its final height only after it has its width.
	scroll->set_horizontal_scroll_mode(narrow ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_SHOW_NEVER);
	scroll->set_vertical_scroll_mode(low ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_SHOW_NEVER);
	scroll->set_custom_minimum_size(fitting_size.min(available));
	scroll->set_clip_contents(narrow || low); // The focus ring of the outer buttons reaches into the margin of the dialog.
}

// A window only grows by itself. A width or height that a script or the player made larger stays.
void DateTimeDialog::_update_size() {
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

// The title bar of an embedded window lies above it, and a low window has no room for it in the middle.
void DateTimeDialog::_fit_position() {
	if (is_embedded()) {
		set_position(fit_rect_in_parent(Rect2i(get_position(), get_size()), get_usable_parent_rect()).position);
	}
}

// For example, the line with the limit has appeared.
void DateTimeDialog::_picker_resized() {
	if (!is_inside_tree() || !is_visible()) {
		return;
	}
	const bool was_inside = get_usable_parent_rect().encloses(Rect2i(get_position(), get_size()));
	_update_size();
	if (was_inside) {
		_fit_position(); // Else the player has moved it there.
	}
}

void DateTimeDialog::_picker_value_changed(const DateTime &p_value) {
	_update_ok_button();
}

// Without a time the picker also accepts a day that Enter has only just picked, or a click. Here only OK or Enter on the
// picked day count.
void DateTimeDialog::_picker_accepted() {
	if (enter_pressed && !get_ok_button()->is_disabled() && (time_visible || _get_picked_day() == enter_day)) {
		_ok_pressed();
	}
}

LineEdit *DateTimeDialog::_get_focused_number() const {
	Control *focus_owner = gui_get_focus_owner();
	return focus_owner && picker->is_ancestor_of(focus_owner) ? Object::cast_to<LineEdit>(focus_owner) : nullptr;
}

// Enter has ended the typing, but after a jump to a limit the dialog is still open.
void DateTimeDialog::_keep_typing() {
	LineEdit *number = is_visible() ? _get_focused_number() : nullptr;
	if (number && !number->is_editing()) {
		number->edit();
	}
}

// Comes before the picker gets the event. A number takes Enter when it is pressed, a day when it is released.
void DateTimeDialog::_input_from_window(const Ref<InputEvent> &p_event) {
	enter_pressed = Ref<InputEventKey>(p_event).is_valid() && p_event->is_action("ui_text_submit");
	if (enter_pressed && p_event->is_action_pressed("ui_text_submit")) {
		enter_day = _get_picked_day();
		_keep_typing(); // Else the first Enter after a click on an arrow would only start the typing.
		callable_mp(this, &DateTimeDialog::_keep_typing).call_deferred();
	}
	// `ui_close_dialog` has no button of a gamepad by default.
	if (get_close_on_escape() && Ref<InputEventJoypadButton>(p_event).is_valid() && p_event->is_action_pressed("ui_cancel", false, true) && !p_event->is_action_pressed("ui_close_dialog", false, true)) {
		_cancel_pressed();
	}
	ConfirmationDialog::_input_from_window(p_event);
}

void DateTimeDialog::_pre_popup(const Size2i &p_size) {
	ConfirmationDialog::_pre_popup(p_size);
	_update_picker();
	picker->update_layout();
	_update_size();
}

void DateTimeDialog::_post_popup() {
	ConfirmationDialog::_post_popup();
	if (get_size().height > get_usable_parent_rect().size.height - 2 * get_theme_constant(SNAME("title_height"))) {
		_fit_position();
	}
	picker->focus_first_field();
}

// The signal comes last, a script may change everything in it.
void DateTimeDialog::ok_pressed() {
	// Enter has submitted the number already. With `dialog_hide_on_ok` off, the player types on.
	LineEdit *number = enter_pressed && is_visible() ? nullptr : _get_focused_number();
	if (number) {
		number->release_focus(); // A half typed number counts too.
	}
	value = _get_limited(picker->get_value());
	emit_signal(SNAME("value_selected"), value);
}

void DateTimeDialog::cancel_pressed() {
	LineEdit *number = _get_focused_number();
	if (number) {
		number->release_focus(); // Else a half typed number would reach the picker later.
	}
	_update_picker();
}

void DateTimeDialog::set_value(const DateTime &p_value) {
	value = _get_limited(p_value);
	picker->set_value(value);
	_update_ok_button();
}

DateTime DateTimeDialog::get_value() const {
	return value;
}

void DateTimeDialog::set_min_value(const DateTime &p_min_value) {
	min_value = p_min_value;
	if (!max_value.is_empty()) {
		max_value = MAX(max_value, min_value);
	}
	value = _get_limited(value);
	picker->set_min_value(min_value);
}

DateTime DateTimeDialog::get_min_value() const {
	return min_value;
}

void DateTimeDialog::set_max_value(const DateTime &p_max_value) {
	max_value = p_max_value.is_empty() ? p_max_value : MAX(p_max_value, min_value);
	value = _get_limited(value);
	picker->set_max_value(max_value);
}

DateTime DateTimeDialog::get_max_value() const {
	return max_value;
}

void DateTimeDialog::set_offset_minutes(int64_t p_offset_minutes) {
	ERR_FAIL_COND_MSG(p_offset_minutes != DateTime::LOCAL_TIME && (p_offset_minutes < -840 || p_offset_minutes > 840 || p_offset_minutes % 15 != 0), "No time zone has this offset. Use DateTime.LOCAL_TIME, DateTime.UTC or -840 to 840 minutes in steps of 15.");
	offset_minutes = p_offset_minutes;
	picker->set_offset_minutes(offset_minutes);
}

int64_t DateTimeDialog::get_offset_minutes() const {
	return offset_minutes;
}

void DateTimeDialog::set_first_weekday(Weekday p_weekday) {
	ERR_FAIL_INDEX(int(p_weekday), 7);
	first_weekday = p_weekday;
	picker->set_first_weekday(first_weekday);
}

Weekday DateTimeDialog::get_first_weekday() const {
	return first_weekday;
}

void DateTimeDialog::set_twelve_hour_clock(bool p_enabled) {
	twelve_hour_clock = p_enabled;
	picker->set_twelve_hour_clock(twelve_hour_clock);
}

bool DateTimeDialog::is_twelve_hour_clock() const {
	return twelve_hour_clock;
}

void DateTimeDialog::set_date_visible(bool p_visible) {
	date_visible = p_visible;
	picker->set_date_visible(date_visible);
	_update_title();
}

bool DateTimeDialog::is_date_visible() const {
	return date_visible;
}

void DateTimeDialog::set_time_visible(bool p_visible) {
	time_visible = p_visible;
	picker->set_time_visible(time_visible);
	_update_title();
}

bool DateTimeDialog::is_time_visible() const {
	return time_visible;
}

void DateTimeDialog::set_seconds_visible(bool p_visible) {
	seconds_visible = p_visible;
	picker->set_seconds_visible(seconds_visible);
}

bool DateTimeDialog::are_seconds_visible() const {
	return seconds_visible;
}

void DateTimeDialog::set_now_button_visible(bool p_visible) {
	now_button_visible = p_visible;
	picker->set_now_button_visible(now_button_visible);
}

bool DateTimeDialog::is_now_button_visible() const {
	return now_button_visible;
}

void DateTimeDialog::set_clear_button_visible(bool p_visible) {
	clear_button_visible = p_visible;
	picker->set_clear_button_visible(clear_button_visible);
	_update_ok_button();
}

bool DateTimeDialog::is_clear_button_visible() const {
	return clear_button_visible;
}

DateTimePicker *DateTimeDialog::get_picker() const {
	return picker;
}

void DateTimeDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &DateTimeDialog::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &DateTimeDialog::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &DateTimeDialog::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &DateTimeDialog::get_max_value);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &DateTimeDialog::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &DateTimeDialog::get_value);
	ClassDB::bind_method(D_METHOD("set_offset_minutes", "offset_minutes"), &DateTimeDialog::set_offset_minutes);
	ClassDB::bind_method(D_METHOD("get_offset_minutes"), &DateTimeDialog::get_offset_minutes);
	ClassDB::bind_method(D_METHOD("set_first_weekday", "weekday"), &DateTimeDialog::set_first_weekday);
	ClassDB::bind_method(D_METHOD("get_first_weekday"), &DateTimeDialog::get_first_weekday);
	ClassDB::bind_method(D_METHOD("set_twelve_hour_clock", "enabled"), &DateTimeDialog::set_twelve_hour_clock);
	ClassDB::bind_method(D_METHOD("is_twelve_hour_clock"), &DateTimeDialog::is_twelve_hour_clock);
	ClassDB::bind_method(D_METHOD("set_date_visible", "visible"), &DateTimeDialog::set_date_visible);
	ClassDB::bind_method(D_METHOD("is_date_visible"), &DateTimeDialog::is_date_visible);
	ClassDB::bind_method(D_METHOD("set_time_visible", "visible"), &DateTimeDialog::set_time_visible);
	ClassDB::bind_method(D_METHOD("is_time_visible"), &DateTimeDialog::is_time_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &DateTimeDialog::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &DateTimeDialog::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_now_button_visible", "visible"), &DateTimeDialog::set_now_button_visible);
	ClassDB::bind_method(D_METHOD("is_now_button_visible"), &DateTimeDialog::is_now_button_visible);
	ClassDB::bind_method(D_METHOD("set_clear_button_visible", "visible"), &DateTimeDialog::set_clear_button_visible);
	ClassDB::bind_method(D_METHOD("is_clear_button_visible"), &DateTimeDialog::is_clear_button_visible);

	ClassDB::bind_method(D_METHOD("get_picker"), &DateTimeDialog::get_picker);

	// Scenes load in this order: the limits first, so the date is not moved by old ones.
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "offset_minutes", PROPERTY_HINT_ENUM, "Local Time:-2147483648,UTC:0"), "set_offset_minutes", "get_offset_minutes");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "first_weekday", PROPERTY_HINT_ENUM, "Sunday,Monday,Tuesday,Wednesday,Thursday,Friday,Saturday"), "set_first_weekday", "get_first_weekday");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "twelve_hour_clock"), "set_twelve_hour_clock", "is_twelve_hour_clock");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "date_visible"), "set_date_visible", "is_date_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "time_visible"), "set_time_visible", "is_time_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "now_button_visible"), "set_now_button_visible", "is_now_button_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "clear_button_visible"), "set_clear_button_visible", "is_clear_button_visible");

	ADD_SIGNAL(MethodInfo("value_selected", PropertyInfo(Variant::DATE_TIME, "value")));
}

DateTimeDialog::DateTimeDialog() {
	set_title(ETR("Pick a Date and Time"));
	set_min_size(Size2i(174, 70)); // Room for the title and the cross with only a time, as in TimeSpanDialog.
	fitted_size = get_size(); // ConfirmationDialog has made it wider, that is no size of a script.
	// The same room beside and between the buttons, see also `buttons_min_width` in the default theme.
	get_ok_button()->get_parent_control()->add_theme_constant_override("separation", 0);

	// The press takes the focus from a half typed number. A number outside the limits then shows the line, and the
	// buttons move away from the pointer before it is released.
	get_ok_button()->set_action_mode(BaseButton::ACTION_MODE_BUTTON_PRESS);
	get_cancel_button()->set_action_mode(BaseButton::ACTION_MODE_BUTTON_PRESS);

	scroll = memnew(ScrollContainer);
	scroll->set_name("Scroll");
	scroll->set_follow_focus(true);
	picker = memnew(DateTimePicker);
	picker->set_name("Picker");
	picker->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	picker->set_accept_callback(callable_mp(this, &DateTimeDialog::_picker_accepted));
	picker->connect(SceneStringName(value_changed), callable_mp(this, &DateTimeDialog::_picker_value_changed));
	picker->connect(SceneStringName(minimum_size_changed), callable_mp(this, &DateTimeDialog::_picker_resized));
	scroll->add_child(picker);
	add_child(scroll, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().
	_update_ok_button();
}
