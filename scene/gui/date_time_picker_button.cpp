/**************************************************************************/
/*  date_time_picker_button.cpp                                           */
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

#include "date_time_picker_button.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/date_time_picker.h"
#include "scene/gui/popup.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/scene_tree.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"

void DateTimePickerButton::_write_text() {
	if (value.is_empty()) {
		written_text = placeholder_text; // The button translates it.
	} else {
		String format = text_format;
		if (format.is_empty()) {
			format = date_visible ? "d MMMM yyyy" : "";
			if (time_visible) {
				format += date_visible ? ", " : "";
				format += twelve_hour_clock ? "h:mm" : "HH:mm";
				format += seconds_visible ? ":ss" : "";
				format += twelve_hour_clock ? " tt" : "";
			}
		}
		written_text = format.is_empty() ? String() : value.format(format, offset_minutes);
	}
	set_text(written_text);
}

// The same date looks different now.
void DateTimePickerButton::_format_changed() {
	if (get_text() == written_text) {
		_write_text();
	}
}

void DateTimePickerButton::_create_popup() {
	if (popup) {
		return;
	}
	popup = memnew(PopupPanel);
	popup->set_name("Popup");
	popup->set_theme_type_variation("PickerPopupPanel");
	scroll = memnew(ScrollContainer);
	scroll->set_name("Scroll");
	scroll->set_follow_focus(true);
	popup->add_child(scroll);
	picker = memnew(DateTimePicker);
	picker->set_name("Picker");
	picker->set_h_size_flags(SIZE_EXPAND_FILL);
	picker->set_instant_keys(true);
	picker->set_accept_callback(callable_mp((Window *)popup, &Window::hide));
	_update_picker();
	scroll->add_child(picker);
	add_child(popup, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().

	picker->connect(SceneStringName(value_changed), callable_mp(this, &DateTimePickerButton::_picker_value_changed));
	picker->connect(SceneStringName(minimum_size_changed), callable_mp(this, &DateTimePickerButton::_picker_resized));
	popup->connect("about_to_popup", callable_mp(this, &DateTimePickerButton::_about_to_popup));
	popup->connect(SceneStringName(window_input), callable_mp(this, &DateTimePickerButton::_popup_input));
	popup->connect("popup_hide", callable_mp(this, &DateTimePickerButton::_popup_hidden));
	popup->connect("tree_exiting", callable_mp(this, &DateTimePickerButton::_popup_hidden));
}

// The limits first, so the date is not moved by old ones. The date also turns the page back.
void DateTimePickerButton::_update_picker() {
	picker->set_offset_minutes(offset_minutes);
	picker->set_first_weekday(first_weekday);
	picker->set_date_visible(date_visible);
	picker->set_time_visible(time_visible);
	picker->set_seconds_visible(seconds_visible);
	picker->set_now_button_visible(now_button_visible);
	picker->set_clear_button_visible(clear_button_visible);
	picker->set_twelve_hour_clock(twelve_hour_clock);
	picker->set_min_value(min_value);
	picker->set_max_value(max_value);
	picker->set_value(value);
}

// The popup is as large as the picker. Only if the window is smaller, the picker scrolls.
void DateTimePickerButton::_update_scroll() {
	const Size2 window_size = popup->get_usable_parent_rect().size / popup->get_content_scale_factor();
	Size2 available = (window_size - popup->get_theme_stylebox(SceneStringName(panel))->get_minimum_size()).floor();
	if (available.width <= 0 || available.height <= 0) {
		available = Size2(1e6, 1e6); // No screen is known.
	}
	Size2 size = picker->get_fitting_size(available);
	bool narrow = size.width > available.width;
	if (narrow) {
		size.height += scroll->get_h_scroll_bar()->get_combined_minimum_size().height;
	}
	const bool low = size.height > available.height;
	if (low) {
		size.width += scroll->get_v_scroll_bar()->get_combined_minimum_size().width;
		narrow = size.width > available.width;
	}
	// Never SCROLL_MODE_DISABLED: the picker gets its final height only after it has its width.
	scroll->set_horizontal_scroll_mode(narrow ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_SHOW_NEVER);
	scroll->set_vertical_scroll_mode(low ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_SHOW_NEVER);
	scroll->set_custom_minimum_size(size.min(available));
	scroll->set_clip_contents(narrow || low); // The focus ring of the outer buttons reaches into the margin of the popup.
}

Rect2i DateTimePickerButton::_get_popup_rect() const {
	const float scale = popup->get_content_scale_factor();
	const Size2 contents = popup->get_contents_minimum_size() * scale;
	const Size2 size = (scroll->get_combined_minimum_size() + popup->get_theme_stylebox(SceneStringName(panel))->get_minimum_size()) * scale;
	Point2 position = get_screen_position() + Point2((get_size().width - size.width) / 2, popup_above ? -size.height : get_size().height);
	const Rect2 usable_rect = popup->get_usable_parent_rect();
	if (usable_rect.has_area() && (popup->is_embedded() || !DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_SELF_FITTING_WINDOWS))) {
		position = position.min(usable_rect.get_end() - size).max(usable_rect.position);
	}
	return Rect2i(position - (contents - size) / 2, contents); // An open popup is larger by its shadow.
}

void DateTimePickerButton::_about_to_popup() {
	if (popup_open || !is_inside_tree()) {
		return;
	}
	popup_open = true;
	canceled = false;
	old_value = value;
	_update_picker();
	if (!get_tree()->get_root()->is_embedding_subwindows()) {
		get_viewport()->set_disable_input(true);
	}
	set_pressed(true);
}

// Comes before the fields get the event. The popup closes itself, one call later.
void DateTimePickerButton::_popup_input(const Ref<InputEvent> &p_event) {
	if (popup_open && popup->get_flag(Window::FLAG_POPUP) && p_event->is_action_pressed("ui_cancel", false, true)) {
		canceled = true;
	}
}

// The signals come last and in this order, a script may change everything in them.
void DateTimePickerButton::_popup_hidden() {
	if (!popup_open) {
		return;
	}
	Control *focused = popup->gui_get_focus_owner();
	if (focused) {
		focused->release_focus(); // A half typed number counts too, and has to come before `popup_closed`.
		if (!popup_open) {
			return; // A script has removed the button in `value_changed`, and `tree_exiting` has done the rest.
		}
	}
	popup_open = false;
	if (!get_tree()->get_root()->is_embedding_subwindows()) {
		get_viewport()->set_disable_input(false);
	}
	set_pressed(false);
	if (canceled) {
		canceled = false;
		const DateTime new_value = value;
		set_value(old_value);
		picker->set_value(value); // The picker may have a number that this button has ignored.
		if (value != new_value) {
			emit_signal(SceneStringName(value_changed), value);
		}
	}
	emit_signal(SNAME("popup_closed"));
}

// For example, the line with the limit has appeared.
void DateTimePickerButton::_picker_resized() {
	if (!popup_open || !popup->is_visible()) {
		return;
	}
	_update_scroll();
	const Rect2i rect = _get_popup_rect();
	popup->set_size(rect.size);
	popup->set_position(rect.position);
}

void DateTimePickerButton::_picker_value_changed(const DateTime &p_value) {
	if (canceled) {
		return;
	}
	value = p_value;
	_write_text();
	emit_signal(SceneStringName(value_changed), value);
}

void DateTimePickerButton::pressed() {
	_create_popup();
	if (popup_was_open) {
		popup_was_open = false;
		set_pressed(popup->is_visible());
		return;
	}

	_update_picker();
	picker->update_layout();
	_update_scroll();
	// Below the button. Above it only if there is no room below and more room above.
	const float viewport_height = get_viewport_rect().size.height;
	const float top = get_global_position().y;
	const float bottom = top + get_size().height;
	popup_above = false;
	popup_above = bottom + _get_popup_rect().size.height > viewport_height && top + bottom > viewport_height;
	popup->popup(_get_popup_rect());
	picker->focus_first_field();
}

void DateTimePickerButton::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMouseButton> mouse_button = p_event;
	const Ref<InputEventScreenTouch> touch = p_event;
	const bool ui_accept = p_event->is_action("ui_accept", true) && !p_event->is_echo();
	const bool can_press = mouse_button.is_valid() || touch.is_valid() || ui_accept;
	if (can_press && p_event->is_pressed()) {
		popup_was_open = popup && popup->is_visible();
	}

	Button::gui_input(p_event);

	// Also if the player let go beside the button. The mouse event of a touch may come before the touch itself.
	if (can_press && !p_event->is_pressed() && p_event->get_device() != InputEvent::DEVICE_ID_EMULATION) {
		popup_was_open = false;
	}
}

void DateTimePickerButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_popup_type(ae, AccessibilityServerEnums::AccessibilityPopupType::POPUP_DIALOG);
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_format_changed(); // The name of the month.
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				break;
			}
			[[fallthrough]];
		}
		case NOTIFICATION_ENTER_TREE: // A script may have opened the popup outside of the tree.
		case NOTIFICATION_EXIT_TREE: // Else the popup would come back with the button.
		case NOTIFICATION_WM_CLOSE_REQUEST: {
			if (popup) {
				popup->hide();
			}
		} break;
	}
}

void DateTimePickerButton::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "text") {
		p_property.usage = PROPERTY_USAGE_NONE; // Written by the button itself.
	}
}

void DateTimePickerButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "value"), &DateTimePickerButton::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &DateTimePickerButton::get_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &DateTimePickerButton::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &DateTimePickerButton::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &DateTimePickerButton::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &DateTimePickerButton::get_max_value);
	ClassDB::bind_method(D_METHOD("set_offset_minutes", "offset_minutes"), &DateTimePickerButton::set_offset_minutes);
	ClassDB::bind_method(D_METHOD("get_offset_minutes"), &DateTimePickerButton::get_offset_minutes);
	ClassDB::bind_method(D_METHOD("set_first_weekday", "weekday"), &DateTimePickerButton::set_first_weekday);
	ClassDB::bind_method(D_METHOD("get_first_weekday"), &DateTimePickerButton::get_first_weekday);
	ClassDB::bind_method(D_METHOD("set_text_format", "format"), &DateTimePickerButton::set_text_format);
	ClassDB::bind_method(D_METHOD("get_text_format"), &DateTimePickerButton::get_text_format);
	ClassDB::bind_method(D_METHOD("set_placeholder_text", "text"), &DateTimePickerButton::set_placeholder_text);
	ClassDB::bind_method(D_METHOD("get_placeholder_text"), &DateTimePickerButton::get_placeholder_text);
	ClassDB::bind_method(D_METHOD("set_date_visible", "visible"), &DateTimePickerButton::set_date_visible);
	ClassDB::bind_method(D_METHOD("is_date_visible"), &DateTimePickerButton::is_date_visible);
	ClassDB::bind_method(D_METHOD("set_time_visible", "visible"), &DateTimePickerButton::set_time_visible);
	ClassDB::bind_method(D_METHOD("is_time_visible"), &DateTimePickerButton::is_time_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &DateTimePickerButton::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &DateTimePickerButton::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_now_button_visible", "visible"), &DateTimePickerButton::set_now_button_visible);
	ClassDB::bind_method(D_METHOD("is_now_button_visible"), &DateTimePickerButton::is_now_button_visible);
	ClassDB::bind_method(D_METHOD("set_clear_button_visible", "visible"), &DateTimePickerButton::set_clear_button_visible);
	ClassDB::bind_method(D_METHOD("is_clear_button_visible"), &DateTimePickerButton::is_clear_button_visible);
	ClassDB::bind_method(D_METHOD("set_twelve_hour_clock", "enabled"), &DateTimePickerButton::set_twelve_hour_clock);
	ClassDB::bind_method(D_METHOD("is_twelve_hour_clock"), &DateTimePickerButton::is_twelve_hour_clock);

	ClassDB::bind_method(D_METHOD("get_picker"), &DateTimePickerButton::get_picker);
	ClassDB::bind_method(D_METHOD("get_popup"), &DateTimePickerButton::get_popup);

	// Scenes load in this order: the limits first, so the date is not moved by old ones.
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "offset_minutes", PROPERTY_HINT_ENUM, "Local Time:-2147483648,UTC:0"), "set_offset_minutes", "get_offset_minutes");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "first_weekday", PROPERTY_HINT_ENUM, "Sunday,Monday,Tuesday,Wednesday,Thursday,Friday,Saturday"), "set_first_weekday", "get_first_weekday");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text_format"), "set_text_format", "get_text_format");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "placeholder_text"), "set_placeholder_text", "get_placeholder_text");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "twelve_hour_clock"), "set_twelve_hour_clock", "is_twelve_hour_clock");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "date_visible"), "set_date_visible", "is_date_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "time_visible"), "set_time_visible", "is_time_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "now_button_visible"), "set_now_button_visible", "is_now_button_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "clear_button_visible"), "set_clear_button_visible", "is_clear_button_visible");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::DATE_TIME, "value")));
	ADD_SIGNAL(MethodInfo("popup_closed"));
}

void DateTimePickerButton::set_value(const DateTime &p_value) {
	DateTime new_value = p_value;
	if (!new_value.is_empty()) {
		new_value = MAX(new_value, min_value); // No date comes before every date.
		new_value = max_value.is_empty() ? new_value : MIN(new_value, max_value);
	}
	if (value == new_value) {
		return; // A text of the user stays.
	}
	value = new_value;
	_write_text();
	if (picker) {
		picker->set_value(value);
	}
}

DateTime DateTimePickerButton::get_value() const {
	return value;
}

void DateTimePickerButton::set_min_value(const DateTime &p_min_value) {
	min_value = p_min_value;
	if (!max_value.is_empty()) {
		max_value = MAX(max_value, min_value);
	}
	if (picker) {
		picker->set_min_value(min_value);
	}
	set_value(value);
}

DateTime DateTimePickerButton::get_min_value() const {
	return min_value;
}

void DateTimePickerButton::set_max_value(const DateTime &p_max_value) {
	max_value = p_max_value.is_empty() ? p_max_value : MAX(p_max_value, min_value);
	if (picker) {
		picker->set_max_value(max_value);
	}
	set_value(value);
}

DateTime DateTimePickerButton::get_max_value() const {
	return max_value;
}

void DateTimePickerButton::set_offset_minutes(int64_t p_offset_minutes) {
	ERR_FAIL_COND_MSG(p_offset_minutes != DateTime::LOCAL_TIME && (p_offset_minutes < -840 || p_offset_minutes > 840 || p_offset_minutes % 15 != 0), "No time zone has this offset. Use DateTime.LOCAL_TIME, DateTime.UTC or -840 to 840 minutes in steps of 15.");
	offset_minutes = p_offset_minutes;
	if (picker) {
		picker->set_offset_minutes(offset_minutes);
	}
	_format_changed();
}

int64_t DateTimePickerButton::get_offset_minutes() const {
	return offset_minutes;
}

void DateTimePickerButton::set_first_weekday(Weekday p_weekday) {
	ERR_FAIL_INDEX(int(p_weekday), 7);
	first_weekday = p_weekday;
	if (picker) {
		picker->set_first_weekday(first_weekday);
	}
}

Weekday DateTimePickerButton::get_first_weekday() const {
	return first_weekday;
}

void DateTimePickerButton::set_text_format(const String &p_format) {
	text_format = p_format;
	_format_changed();
}

String DateTimePickerButton::get_text_format() const {
	return text_format;
}

void DateTimePickerButton::set_placeholder_text(const String &p_text) {
	placeholder_text = p_text;
	_format_changed();
}

String DateTimePickerButton::get_placeholder_text() const {
	return placeholder_text;
}

void DateTimePickerButton::set_date_visible(bool p_visible) {
	date_visible = p_visible;
	if (picker) {
		picker->set_date_visible(date_visible);
	}
	_format_changed();
}

bool DateTimePickerButton::is_date_visible() const {
	return date_visible;
}

void DateTimePickerButton::set_time_visible(bool p_visible) {
	time_visible = p_visible;
	if (picker) {
		picker->set_time_visible(time_visible);
	}
	_format_changed();
}

bool DateTimePickerButton::is_time_visible() const {
	return time_visible;
}

void DateTimePickerButton::set_seconds_visible(bool p_visible) {
	seconds_visible = p_visible;
	if (picker) {
		picker->set_seconds_visible(seconds_visible);
	}
	_format_changed();
}

bool DateTimePickerButton::are_seconds_visible() const {
	return seconds_visible;
}

void DateTimePickerButton::set_now_button_visible(bool p_visible) {
	now_button_visible = p_visible;
	if (picker) {
		picker->set_now_button_visible(now_button_visible);
	}
}

bool DateTimePickerButton::is_now_button_visible() const {
	return now_button_visible;
}

void DateTimePickerButton::set_clear_button_visible(bool p_visible) {
	clear_button_visible = p_visible;
	if (picker) {
		picker->set_clear_button_visible(clear_button_visible);
	}
}

bool DateTimePickerButton::is_clear_button_visible() const {
	return clear_button_visible;
}

void DateTimePickerButton::set_twelve_hour_clock(bool p_enabled) {
	twelve_hour_clock = p_enabled;
	if (picker) {
		picker->set_twelve_hour_clock(twelve_hour_clock);
	}
	_format_changed();
}

bool DateTimePickerButton::is_twelve_hour_clock() const {
	return twelve_hour_clock;
}

DateTimePicker *DateTimePickerButton::get_picker() {
	_create_popup();
	return picker;
}

PopupPanel *DateTimePickerButton::get_popup() {
	_create_popup();
	return popup;
}

DateTimePickerButton::DateTimePickerButton() {
	set_toggle_mode(true);
	set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	set_icon_alignment(HORIZONTAL_ALIGNMENT_RIGHT); // The arrow, `icon` of the default theme.
	placeholder_text = ETR("Pick a date");
	_write_text();
}
