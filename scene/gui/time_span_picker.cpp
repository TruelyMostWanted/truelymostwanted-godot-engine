/**************************************************************************/
/*  time_span_picker.cpp                                                  */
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

#include "time_span_picker.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/label.h"
#include "scene/gui/picker_number_field.h"
#include "scene/gui/popup.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"

uint64_t TimeSpanPicker::_get_magnitude(const TimeSpan &p_value) {
	const uint64_t bits = uint64_t(p_value.total_microseconds);
	return p_value.total_microseconds < 0 ? 0 - bits : bits;
}

PickerNumberField *TimeSpanPicker::_get_first_visible_field() const {
	for (PickerNumberField *field : fields) {
		if (field->is_visible()) {
			return field;
		}
	}
	return nullptr;
}

TimeSpan TimeSpanPicker::_compose(uint64_t p_magnitude) const {
	if (minus) {
		return TimeSpan::from_microseconds(p_magnitude > uint64_t(INT64_MAX) ? INT64_MIN : -int64_t(p_magnitude));
	}
	return TimeSpan::from_microseconds(int64_t(MIN(p_magnitude, uint64_t(INT64_MAX))));
}

uint64_t TimeSpanPicker::_split(uint64_t p_magnitude, int64_t (&r_numbers)[UNIT_MAX]) const {
	uint64_t rest = p_magnitude;
	for (int i = 0; i < UNIT_MAX; i++) {
		r_numbers[i] = 0;
		if (_is_unit_visible(Unit(i))) {
			r_numbers[i] = int64_t(rest / UNIT_MICROSECONDS[i]);
			rest %= UNIT_MICROSECONDS[i];
		}
	}
	return p_magnitude - rest;
}

bool TimeSpanPicker::_get_stepped_value(Unit p_unit, int p_direction, TimeSpan &r_value) const {
	int64_t numbers[UNIT_MAX];
	const uint64_t shown = _split(_get_magnitude(value), numbers);
	const uint64_t unit = UNIT_MICROSECONDS[p_unit];
	if (p_direction < 0 && shown < unit) {
		return false;
	}
	const uint64_t stepped = p_direction > 0 ? shown + unit : shown - unit;
	r_value = _compose(stepped);
	return _get_magnitude(r_value) == stepped && r_value >= min_value && r_value <= max_value;
}

// At zero, a minus that both limits allow stays as it is.
void TimeSpanPicker::_update_minus() {
	const TimeSpan zero;
	if (min_value >= zero) {
		minus = false;
	} else if (max_value <= zero) {
		minus = true;
	} else if (value != zero) {
		minus = value < zero;
	}
}

void TimeSpanPicker::_update_sign() {
	const bool can_switch = editable && max_value > TimeSpan();
	sign_box->set_visible(min_value < TimeSpan() && _get_first_visible_field());
	sign->set_disabled(!can_switch);
	sign->set_focus_mode(can_switch ? FOCUS_ALL : FOCUS_NONE);
	sign->set_pressed_no_signal(minus); // A click has already switched the button itself.
	if (sign_dimmed != (minus && !can_switch)) {
		sign_dimmed = !sign_dimmed;
		_update_sign_look();
	}
}

// A minus that is on is as clear as a checked box. Button has no style for "on and disabled", that one is half transparent.
void TimeSpanPicker::_update_sign_look() {
	if (theme_cache.sign_pressed.is_null()) {
		return; // Before the first theme.
	}
	sign->begin_bulk_theme_override();
	for (const char *state : { "pressed", "hover_pressed", "pressed_mirrored", "hover_pressed_mirrored" }) {
		sign->add_theme_style_override(state, theme_cache.sign_pressed);
	}
	for (const char *color : { "font_pressed_color", "font_hover_pressed_color" }) {
		sign->add_theme_color_override(color, theme_cache.sign_pressed_font_color);
	}
	for (const char *state : { "disabled", "disabled_mirrored" }) {
		sign->remove_theme_style_override(state);
	}
	sign->remove_theme_color_override("font_disabled_color");
	if (sign_dimmed) {
		const Ref<StyleBox> style = theme_cache.sign_pressed->duplicate();
		const Ref<StyleBoxFlat> flat = style;
		if (flat.is_valid()) {
			flat->set_bg_color(flat->get_bg_color() * Color(1, 1, 1, 0.5));
		}
		for (const char *state : { "disabled", "disabled_mirrored" }) {
			sign->add_theme_style_override(state, style);
		}
		sign->add_theme_color_override("font_disabled_color", theme_cache.sign_pressed_font_color * Color(1, 1, 1, 0.54));
	}
	sign->end_bulk_theme_override();
}

void TimeSpanPicker::_update_sign_place() {
	sign_space->set_custom_minimum_size(Size2(0, fields[0]->get_buttons_height()));
	sign->set_custom_minimum_size(Size2(Math::round(28 * get_theme_default_base_scale()), fields[0]->get_number_height()));
}

void TimeSpanPicker::_update_fields() {
	int64_t numbers[UNIT_MAX];
	_split(_get_magnitude(value), numbers);
	for (int i = 0; i < UNIT_MAX; i++) {
		fields[i]->set_number(numbers[i]);
		TimeSpan stepped_value;
		const bool can_step_up = _get_stepped_value(Unit(i), 1, stepped_value);
		fields[i]->set_can_step(can_step_up, _get_stepped_value(Unit(i), -1, stepped_value));
	}
	_update_sign();
}

// The largest visible field takes the rest, every other one only what does not fit into the next larger one.
void TimeSpanPicker::_update_max_numbers() {
	const uint64_t longest = MAX(_get_magnitude(min_value), _get_magnitude(max_value));
	int64_t larger_unit = 0;
	for (int i = 0; i < UNIT_MAX; i++) {
		if (!_is_unit_visible(Unit(i))) {
			continue;
		}
		int64_t max_number = int64_t(longest / UNIT_MICROSECONDS[i]);
		if (larger_unit > 0) {
			max_number = MIN(max_number, larger_unit / UNIT_MICROSECONDS[i] - 1);
		}
		fields[i]->set_max_number(max_number);
		larger_unit = UNIT_MICROSECONDS[i];
	}
}

void TimeSpanPicker::_update_limit_label() {
	if (shown_limit == LIMIT_LONGEST) {
		limit_label->set_text(vformat(atr(ETR("Longest: %s")), max_value.to_text()));
	} else if (shown_limit == LIMIT_SHORTEST) {
		limit_label->set_text(vformat(atr(ETR("Shortest: %s")), min_value.to_text()));
	}
	limit_label->set_visible(shown_limit != LIMIT_NONE);
}

void TimeSpanPicker::_set_shown_limit(Limit p_limit) {
	shown_limit = p_limit;
	limit_unread = p_limit != LIMIT_NONE;
	_update_limit_label();
}

void TimeSpanPicker::_limits_changed() {
	value = CLAMP(value, min_value, max_value);
	_update_minus();
	_update_max_numbers();
	_update_fields();
	_set_shown_limit(LIMIT_NONE);
}

// Only for changes by the player, with the sign of `minus`. The signal comes last, a script may change everything in it.
void TimeSpanPicker::_change_value(uint64_t p_magnitude) {
	const TimeSpan old_value = value;
	const TimeSpan wanted = _compose(p_magnitude);
	const bool too_long = _get_magnitude(wanted) != p_magnitude; // For any duration.
	Limit limit = LIMIT_NONE;
	if (wanted > max_value || (too_long && !minus)) {
		limit = LIMIT_LONGEST;
	} else if (wanted < min_value || too_long) {
		limit = LIMIT_SHORTEST;
	}
	value = CLAMP(wanted, min_value, max_value);
	_update_minus();
	_update_fields();
	// A field that is hidden with the picker still reports its number. The line must not wait for the next opening.
	_set_shown_limit(is_visible_in_tree() ? limit : LIMIT_NONE);
	if (value != old_value) {
		emit_signal(SceneStringName(value_changed), value);
	}
}

void TimeSpanPicker::_number_submitted(int64_t p_number, int p_unit) {
	if (changing_visibility) {
		return;
	}
	const int64_t unit = UNIT_MICROSECONDS[p_unit];
	if (p_number > INT64_MAX / unit) {
		_change_value(UINT64_MAX);
		return;
	}
	int64_t numbers[UNIT_MAX];
	const uint64_t shown = _split(_get_magnitude(value), numbers);
	_change_value(shown - uint64_t(numbers[p_unit]) * unit + uint64_t(p_number) * unit);
}

void TimeSpanPicker::_stepped(int p_direction, int p_unit) {
	TimeSpan stepped_value;
	if (_get_stepped_value(Unit(p_unit), p_direction, stepped_value)) {
		_change_value(_get_magnitude(stepped_value));
	}
}

void TimeSpanPicker::_sign_pressed() {
	minus = !minus;
	_change_value(_get_magnitude(value));
}

// The callback may close a popup around the picker, so it comes last.
void TimeSpanPicker::_accepted() {
	if (limit_unread) {
		limit_unread = false;
	} else if (accept_callback.is_valid()) {
		accept_callback.call();
	}
}

void TimeSpanPicker::_set_unit_visible(Unit p_unit, bool p_visible) {
	if (_is_unit_visible(p_unit) == p_visible) {
		return;
	}
	changing_visibility = true;
	fields[p_unit]->set_visible(p_visible);
	changing_visibility = false;
	_update_max_numbers();
	_update_fields();
	update_configuration_warnings();
}

bool TimeSpanPicker::_is_unit_visible(Unit p_unit) const {
	return fields[p_unit]->is_visible();
}

void TimeSpanPicker::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			for (PickerNumberField *field : fields) {
				field->set_buttons_height(theme_cache.buttons_height);
				field->set_unit_font_size(theme_cache.unit_font_size);
			}
			_update_sign_look();
			callable_mp(this, &TimeSpanPicker::_update_sign_place).call_deferred(); // The arrows get their theme after this node.
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_limit_label();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				break;
			}
			[[fallthrough]];
		}
		case NOTIFICATION_EXIT_TREE: {
			_set_shown_limit(LIMIT_NONE);
		} break;
	}
}

void TimeSpanPicker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "value"), &TimeSpanPicker::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &TimeSpanPicker::get_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &TimeSpanPicker::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &TimeSpanPicker::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &TimeSpanPicker::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &TimeSpanPicker::get_max_value);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &TimeSpanPicker::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &TimeSpanPicker::is_editable);
	ClassDB::bind_method(D_METHOD("set_days_visible", "visible"), &TimeSpanPicker::set_days_visible);
	ClassDB::bind_method(D_METHOD("are_days_visible"), &TimeSpanPicker::are_days_visible);
	ClassDB::bind_method(D_METHOD("set_hours_visible", "visible"), &TimeSpanPicker::set_hours_visible);
	ClassDB::bind_method(D_METHOD("are_hours_visible"), &TimeSpanPicker::are_hours_visible);
	ClassDB::bind_method(D_METHOD("set_minutes_visible", "visible"), &TimeSpanPicker::set_minutes_visible);
	ClassDB::bind_method(D_METHOD("are_minutes_visible"), &TimeSpanPicker::are_minutes_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &TimeSpanPicker::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &TimeSpanPicker::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_milliseconds_visible", "visible"), &TimeSpanPicker::set_milliseconds_visible);
	ClassDB::bind_method(D_METHOD("are_milliseconds_visible"), &TimeSpanPicker::are_milliseconds_visible);

	ClassDB::bind_method(D_METHOD("focus_first_field"), &TimeSpanPicker::focus_first_field);

	// Scenes load in this order: the limits first, so a long duration is not cut.
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "days_visible"), "set_days_visible", "are_days_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hours_visible"), "set_hours_visible", "are_hours_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "minutes_visible"), "set_minutes_visible", "are_minutes_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "milliseconds_visible"), "set_milliseconds_visible", "are_milliseconds_visible");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::TIME_SPAN, "value")));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, TimeSpanPicker, buttons_height);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, TimeSpanPicker, unit_font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, TimeSpanPicker, sign_pressed);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, TimeSpanPicker, sign_pressed_font_color);
}

void TimeSpanPicker::set_value(const TimeSpan &p_value) {
	const TimeSpan new_value = CLAMP(p_value, min_value, max_value);
	if (value == new_value) {
		return; // A script may write the value back in `value_changed`: the minus at zero and the line stay.
	}
	value = new_value;
	minus = false;
	_update_minus();
	_update_fields();
	_set_shown_limit(LIMIT_NONE);
}

void TimeSpanPicker::restore_value(const TimeSpan &p_value) {
	set_value(p_value);
	minus = false;
	_update_minus();
	_update_fields();
}

TimeSpan TimeSpanPicker::get_value() const {
	return value;
}

void TimeSpanPicker::set_min_value(const TimeSpan &p_min_value) {
	if (min_value == p_min_value) {
		return;
	}
	min_value = p_min_value;
	max_value = MAX(max_value, min_value);
	_limits_changed();
}

TimeSpan TimeSpanPicker::get_min_value() const {
	return min_value;
}

void TimeSpanPicker::set_max_value(const TimeSpan &p_max_value) {
	const TimeSpan new_max_value = MAX(p_max_value, min_value);
	if (max_value == new_max_value) {
		return;
	}
	max_value = new_max_value;
	_limits_changed();
}

TimeSpan TimeSpanPicker::get_max_value() const {
	return max_value;
}

void TimeSpanPicker::set_editable(bool p_editable) {
	editable = p_editable;
	for (PickerNumberField *field : fields) {
		field->set_editable(editable);
	}
	_update_sign();
}

bool TimeSpanPicker::is_editable() const {
	return editable;
}

void TimeSpanPicker::set_days_visible(bool p_visible) {
	_set_unit_visible(UNIT_DAYS, p_visible);
}

bool TimeSpanPicker::are_days_visible() const {
	return _is_unit_visible(UNIT_DAYS);
}

void TimeSpanPicker::set_hours_visible(bool p_visible) {
	_set_unit_visible(UNIT_HOURS, p_visible);
}

bool TimeSpanPicker::are_hours_visible() const {
	return _is_unit_visible(UNIT_HOURS);
}

void TimeSpanPicker::set_minutes_visible(bool p_visible) {
	_set_unit_visible(UNIT_MINUTES, p_visible);
}

bool TimeSpanPicker::are_minutes_visible() const {
	return _is_unit_visible(UNIT_MINUTES);
}

void TimeSpanPicker::set_seconds_visible(bool p_visible) {
	_set_unit_visible(UNIT_SECONDS, p_visible);
}

bool TimeSpanPicker::are_seconds_visible() const {
	return _is_unit_visible(UNIT_SECONDS);
}

void TimeSpanPicker::set_milliseconds_visible(bool p_visible) {
	_set_unit_visible(UNIT_MILLISECONDS, p_visible);
}

bool TimeSpanPicker::are_milliseconds_visible() const {
	return _is_unit_visible(UNIT_MILLISECONDS);
}

void TimeSpanPicker::focus_first_field() {
	PickerNumberField *field = _get_first_visible_field();
	if (field) {
		field->focus_number();
	}
}

bool TimeSpanPicker::is_limit_shown() const {
	return shown_limit != LIMIT_NONE;
}

void TimeSpanPicker::set_instant_keys(bool p_enabled) {
	for (PickerNumberField *field : fields) {
		field->set_instant_keys(p_enabled);
	}
}

void TimeSpanPicker::set_accept_callback(const Callable &p_callback) {
	accept_callback = p_callback;
}

PackedStringArray TimeSpanPicker::get_configuration_warnings() const {
	PackedStringArray warnings = VBoxContainer::get_configuration_warnings();
	if (!_get_first_visible_field()) {
		warnings.push_back(RTR("All fields are hidden, so the player cannot set a duration. Show at least one of them."));
	}
	return warnings;
}

TimeSpanPicker::TimeSpanPicker() {
	fields_box = memnew(HBoxContainer);
	fields_box->set_name("Fields");
	fields_box->set_layout_direction(LAYOUT_DIRECTION_LTR); // The days stay on the left in every language.
	add_child(fields_box, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().

	sign_box = memnew(VBoxContainer);
	sign_box->set_name("SignBox");
	sign_box->add_theme_constant_override("separation", 0); // As in the fields.
	fields_box->add_child(sign_box);
	sign_space = memnew(Control);
	sign_space->set_name("Space");
	sign_space->set_mouse_filter(MOUSE_FILTER_IGNORE);
	sign_box->add_child(sign_space);
	sign = memnew(Button);
	sign->set_name("Sign");
	sign->set_text(String::utf8("\xE2\x88\x92")); // The minus sign, wider than a hyphen.
	sign->set_toggle_mode(true);
	sign->set_tooltip_text(ETR("Make the duration negative"));
	sign->set_accessibility_name(ETR("Make the duration negative"));
	sign->connect(SceneStringName(pressed), callable_mp(this, &TimeSpanPicker::_sign_pressed));
	sign_box->add_child(sign);

	static constexpr const char *names[UNIT_MAX] = { "Days", "Hours", "Minutes", "Seconds", "Milliseconds" };
	for (int i = 0; i < UNIT_MAX; i++) {
		fields[i] = memnew(PickerNumberField);
		fields[i]->set_name(names[i]);
		fields[i]->connect("number_submitted", callable_mp(this, &TimeSpanPicker::_number_submitted).bind(i));
		fields[i]->connect("stepped", callable_mp(this, &TimeSpanPicker::_stepped).bind(i));
		fields[i]->connect("accepted", callable_mp(this, &TimeSpanPicker::_accepted));
		fields_box->add_child(fields[i]);
	}
	// The nodes translate these.
	fields[UNIT_DAYS]->set_unit(ETR("Days"), ETR("Days"), ETR("One day more"), ETR("One day less"));
	fields[UNIT_HOURS]->set_unit(ETR("Hours"), ETR("Hours"), ETR("One hour more"), ETR("One hour less"));
	fields[UNIT_MINUTES]->set_unit(ETR("Minutes"), ETR("Minutes"), ETR("One minute more"), ETR("One minute less"));
	fields[UNIT_SECONDS]->set_unit(ETR("Seconds"), ETR("Seconds"), ETR("One second more"), ETR("One second less"));
	fields[UNIT_MILLISECONDS]->set_unit(ETR("Millisec."), ETR("Milliseconds"), ETR("One millisecond more"), ETR("One millisecond less"));

	limit_label = memnew(Label);
	limit_label->set_name("Limit");
	limit_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Its text is translated already.
	limit_label->set_accessibility_live(AccessibilityServerEnums::LIVE_POLITE);
	limit_label->hide();
	add_child(limit_label, false, INTERNAL_MODE_FRONT);

	_update_max_numbers();
	_update_fields();
}

/////////////////

void TimeSpanPickerButton::_write_value(const TimeSpan &p_value) {
	value = p_value;
	set_text(value.to_text());
}

void TimeSpanPickerButton::_create_popup() {
	if (popup) {
		return;
	}
	popup = memnew(PopupPanel);
	popup->set_name("Popup");
	popup->set_theme_type_variation("PickerPopupPanel");
	scroll = memnew(ScrollContainer);
	scroll->set_name("Scroll");
	scroll->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED); // See _update_scroll().
	scroll->set_follow_focus(true);
	popup->add_child(scroll);
	picker = memnew(TimeSpanPicker);
	picker->set_name("Picker");
	picker->set_h_size_flags(SIZE_EXPAND_FILL);
	picker->set_instant_keys(true);
	picker->set_accept_callback(callable_mp((Window *)popup, &Window::hide));
	_update_picker();
	scroll->add_child(picker);
	add_child(popup, false, INTERNAL_MODE_FRONT); // Not copied by duplicate().

	picker->connect(SceneStringName(value_changed), callable_mp(this, &TimeSpanPickerButton::_picker_value_changed));
	picker->connect(SceneStringName(minimum_size_changed), callable_mp(this, &TimeSpanPickerButton::_picker_resized));
	popup->connect("about_to_popup", callable_mp(this, &TimeSpanPickerButton::_about_to_popup));
	popup->connect(SceneStringName(window_input), callable_mp(this, &TimeSpanPickerButton::_popup_input));
	popup->connect("popup_hide", callable_mp(this, &TimeSpanPickerButton::_popup_hidden));
	popup->connect("tree_exiting", callable_mp(this, &TimeSpanPickerButton::_popup_hidden));
}

// The limits first, so a long duration is not cut.
void TimeSpanPickerButton::_update_picker() {
	picker->set_min_value(min_value);
	picker->set_max_value(max_value);
	picker->restore_value(value);
	picker->set_days_visible(days_visible);
	picker->set_hours_visible(hours_visible);
	picker->set_minutes_visible(minutes_visible);
	picker->set_seconds_visible(seconds_visible);
	picker->set_milliseconds_visible(milliseconds_visible);
}

// The popup is as wide as the picker. Only if the window is narrower, the fields scroll.
void TimeSpanPickerButton::_update_scroll() {
	const float window_width = popup->get_usable_parent_rect().size.width / popup->get_content_scale_factor();
	const float available = Math::floor(window_width - popup->get_theme_stylebox(SceneStringName(panel))->get_minimum_size().width);
	const bool narrow = available > 0 && picker->get_combined_minimum_size().width > available;
	scroll->set_horizontal_scroll_mode(narrow ? ScrollContainer::SCROLL_MODE_SHOW_ALWAYS : ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_custom_minimum_size(Size2(narrow ? available : 0, 0));
	scroll->set_clip_contents(narrow); // The focus ring of the outer fields reaches into the margin of the popup.
}

Rect2i TimeSpanPickerButton::_get_popup_rect() const {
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

void TimeSpanPickerButton::_about_to_popup() {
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
void TimeSpanPickerButton::_popup_input(const Ref<InputEvent> &p_event) {
	if (popup_open && popup->get_flag(Window::FLAG_POPUP) && p_event->is_action_pressed("ui_cancel", false, true)) {
		canceled = true;
	}
}

// The signals come last and in this order, a script may change everything in them.
void TimeSpanPickerButton::_popup_hidden() {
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
		const TimeSpan new_value = value;
		set_value(old_value);
		picker->restore_value(value); // The picker may have a number that this button has ignored.
		if (value != new_value) {
			emit_signal(SceneStringName(value_changed), value);
		}
	}
	emit_signal(SNAME("popup_closed"));
}

// For example, the line with the limit has appeared.
void TimeSpanPickerButton::_picker_resized() {
	if (!popup_open || !popup->is_visible()) {
		return;
	}
	_update_scroll();
	const Rect2i rect = _get_popup_rect();
	popup->set_size(rect.size);
	popup->set_position(rect.position);
}

void TimeSpanPickerButton::_picker_value_changed(const TimeSpan &p_value) {
	if (canceled) {
		return;
	}
	_write_value(p_value);
	emit_signal(SceneStringName(value_changed), value);
}

void TimeSpanPickerButton::pressed() {
	_create_popup();
	if (popup_was_open) {
		popup_was_open = false;
		set_pressed(popup->is_visible());
		return;
	}

	_update_picker();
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

void TimeSpanPickerButton::gui_input(const Ref<InputEvent> &p_event) {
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

void TimeSpanPickerButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_popup_type(ae, AccessibilityServerEnums::AccessibilityPopupType::POPUP_DIALOG);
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

void TimeSpanPickerButton::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "text") {
		p_property.usage = PROPERTY_USAGE_NONE; // Written by the button itself.
	}
}

void TimeSpanPickerButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "value"), &TimeSpanPickerButton::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &TimeSpanPickerButton::get_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &TimeSpanPickerButton::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &TimeSpanPickerButton::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &TimeSpanPickerButton::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &TimeSpanPickerButton::get_max_value);
	ClassDB::bind_method(D_METHOD("set_days_visible", "visible"), &TimeSpanPickerButton::set_days_visible);
	ClassDB::bind_method(D_METHOD("are_days_visible"), &TimeSpanPickerButton::are_days_visible);
	ClassDB::bind_method(D_METHOD("set_hours_visible", "visible"), &TimeSpanPickerButton::set_hours_visible);
	ClassDB::bind_method(D_METHOD("are_hours_visible"), &TimeSpanPickerButton::are_hours_visible);
	ClassDB::bind_method(D_METHOD("set_minutes_visible", "visible"), &TimeSpanPickerButton::set_minutes_visible);
	ClassDB::bind_method(D_METHOD("are_minutes_visible"), &TimeSpanPickerButton::are_minutes_visible);
	ClassDB::bind_method(D_METHOD("set_seconds_visible", "visible"), &TimeSpanPickerButton::set_seconds_visible);
	ClassDB::bind_method(D_METHOD("are_seconds_visible"), &TimeSpanPickerButton::are_seconds_visible);
	ClassDB::bind_method(D_METHOD("set_milliseconds_visible", "visible"), &TimeSpanPickerButton::set_milliseconds_visible);
	ClassDB::bind_method(D_METHOD("are_milliseconds_visible"), &TimeSpanPickerButton::are_milliseconds_visible);

	ClassDB::bind_method(D_METHOD("get_picker"), &TimeSpanPickerButton::get_picker);
	ClassDB::bind_method(D_METHOD("get_popup"), &TimeSpanPickerButton::get_popup);

	// Scenes load in this order: the limits first, so a long duration is not cut.
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "days_visible"), "set_days_visible", "are_days_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hours_visible"), "set_hours_visible", "are_hours_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "minutes_visible"), "set_minutes_visible", "are_minutes_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seconds_visible"), "set_seconds_visible", "are_seconds_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "milliseconds_visible"), "set_milliseconds_visible", "are_milliseconds_visible");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::TIME_SPAN, "value")));
	ADD_SIGNAL(MethodInfo("popup_closed"));
}

void TimeSpanPickerButton::set_value(const TimeSpan &p_value) {
	const TimeSpan new_value = CLAMP(p_value, min_value, max_value);
	if (value == new_value) {
		return; // A text of the user stays.
	}
	_write_value(new_value);
	if (picker) {
		picker->set_value(value);
	}
}

TimeSpan TimeSpanPickerButton::get_value() const {
	return value;
}

void TimeSpanPickerButton::set_min_value(const TimeSpan &p_min_value) {
	min_value = p_min_value;
	max_value = MAX(max_value, min_value);
	if (picker) {
		picker->set_min_value(min_value);
	}
	set_value(value);
}

TimeSpan TimeSpanPickerButton::get_min_value() const {
	return min_value;
}

void TimeSpanPickerButton::set_max_value(const TimeSpan &p_max_value) {
	max_value = MAX(p_max_value, min_value);
	if (picker) {
		picker->set_max_value(max_value);
	}
	set_value(value);
}

TimeSpan TimeSpanPickerButton::get_max_value() const {
	return max_value;
}

void TimeSpanPickerButton::set_days_visible(bool p_visible) {
	days_visible = p_visible;
	if (picker) {
		picker->set_days_visible(days_visible);
	}
}

bool TimeSpanPickerButton::are_days_visible() const {
	return days_visible;
}

void TimeSpanPickerButton::set_hours_visible(bool p_visible) {
	hours_visible = p_visible;
	if (picker) {
		picker->set_hours_visible(hours_visible);
	}
}

bool TimeSpanPickerButton::are_hours_visible() const {
	return hours_visible;
}

void TimeSpanPickerButton::set_minutes_visible(bool p_visible) {
	minutes_visible = p_visible;
	if (picker) {
		picker->set_minutes_visible(minutes_visible);
	}
}

bool TimeSpanPickerButton::are_minutes_visible() const {
	return minutes_visible;
}

void TimeSpanPickerButton::set_seconds_visible(bool p_visible) {
	seconds_visible = p_visible;
	if (picker) {
		picker->set_seconds_visible(seconds_visible);
	}
}

bool TimeSpanPickerButton::are_seconds_visible() const {
	return seconds_visible;
}

void TimeSpanPickerButton::set_milliseconds_visible(bool p_visible) {
	milliseconds_visible = p_visible;
	if (picker) {
		picker->set_milliseconds_visible(milliseconds_visible);
	}
}

bool TimeSpanPickerButton::are_milliseconds_visible() const {
	return milliseconds_visible;
}

TimeSpanPicker *TimeSpanPickerButton::get_picker() {
	_create_popup();
	return picker;
}

PopupPanel *TimeSpanPickerButton::get_popup() {
	_create_popup();
	return popup;
}

TimeSpanPickerButton::TimeSpanPickerButton() {
	set_toggle_mode(true);
	set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	set_icon_alignment(HORIZONTAL_ALIGNMENT_RIGHT); // The arrow, `icon` of the default theme.
	_write_value(value);
}
