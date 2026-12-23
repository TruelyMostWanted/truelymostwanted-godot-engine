/**************************************************************************/
/*  range_slider.cpp                                                      */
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

#include "range_slider.h"

#include "core/config/engine.h"
#include "core/input/input.h"
#include "core/object/class_db.h"
#include "scene/theme/theme_db.h"

// While the handles overlap, this many pixels decide which one is taken.
static constexpr double DECIDE_DISTANCE = 4.0;

static Size2 _fit_icon_size(const Size2 &p_size, int p_max_size) {
	const double largest = MAX(p_size.width, p_size.height);
	return p_max_size <= 0 || largest <= p_max_size ? p_size : (p_size * (p_max_size / largest)).floor();
}

// What no theme sets for this class comes from the normal slider, so a game has to style only that one.
Variant RangeSlider::_get_slider_theme_item(Theme::DataType p_type, const StringName &p_name) const {
	bool found = false;
	switch (p_type) {
		case Theme::DATA_TYPE_STYLEBOX: {
			found = has_theme_stylebox(p_name);
		} break;
		case Theme::DATA_TYPE_ICON: {
			found = has_theme_icon(p_name);
		} break;
		case Theme::DATA_TYPE_CONSTANT: {
			found = has_theme_constant(p_name);
		} break;
		case Theme::DATA_TYPE_SOUND: {
			found = has_theme_sound(p_name);
		} break;
		default: {
		} break;
	}
	if (found) {
		return get_theme_item(p_type, p_name);
	}
	return get_theme_item(p_type, p_name, orientation == VERTICAL ? SNAME("VSlider") : SNAME("HSlider"));
}

Rect2i RangeSlider::_make_rect(int p_along, int p_across, int p_length, int p_thickness) const {
	return orientation == VERTICAL ? Rect2i(p_across, p_along, p_thickness, p_length) : Rect2i(p_along, p_across, p_length, p_thickness);
}

// The small value is at the bottom, and on the right in languages written from right to left.
bool RangeSlider::_is_mirrored() const {
	return orientation == VERTICAL || is_layout_rtl();
}

Size2 RangeSlider::_get_grabber_size() const {
	return _fit_icon_size(theme_cache.grabber->get_size(), theme_cache.grabber_max_size);
}

// The way that the center of a handle can go.
double RangeSlider::_get_track_length() const {
	return MAX(_along(get_size()) - (theme_cache.center_grabber ? 0.0 : _along(_get_grabber_size())), 0.0);
}

double RangeSlider::_get_center(double p_value) const {
	const double ratio = ratio_from_value(p_value);
	return (_is_mirrored() ? 1.0 - ratio : ratio) * _get_track_length() + (theme_cache.center_grabber ? 0.0 : _along(_get_grabber_size()) / 2.0);
}

// The other way round, not limited to 0 to 1.
double RangeSlider::_get_ratio(double p_along) const {
	const double length = _get_track_length();
	if (length <= 0.0) {
		return 0.0;
	}
	const double ratio = (p_along - (theme_cache.center_grabber ? 0.0 : _along(_get_grabber_size()) / 2.0)) / length;
	return _is_mirrored() ? 1.0 - ratio : ratio;
}

// Rounded to pixels as `Slider` does it.
Rect2i RangeSlider::_get_handle_rect(double p_value) const {
	const Size2 grabber_size = _get_grabber_size();
	const int length = _along(grabber_size);
	const int thickness = _across(grabber_size);
	return _make_rect(_get_center(p_value) - length / 2.0, _across(get_size()) / 2.0 - thickness / 2.0 + theme_cache.grabber_offset, length, thickness);
}

Rect2 RangeSlider::_get_grab_rect(double p_value) const {
	const Rect2 handle = _get_handle_rect(p_value);
	const Size2 grab_size = handle.size.max(Size2(theme_cache.grab_area_size, theme_cache.grab_area_size));
	return Rect2(handle.get_center() - grab_size / 2.0, grab_size);
}

bool RangeSlider::_is_upper_nearer(double p_along, bool p_upper_if_equal) const {
	const double to_lower = Math::abs(p_along - _get_center(get_lower_value()));
	const double to_upper = Math::abs(p_along - _get_center(get_upper_value()));
	return Math::is_equal_approx(to_lower, to_upper) ? p_upper_if_equal : to_upper < to_lower;
}

// What a press at this position takes.
RangeSlider::Part RangeSlider::_get_part(const Point2 &p_position) const {
	const Rect2 lower = _get_grab_rect(get_lower_value());
	const Rect2 upper = _get_grab_rect(get_upper_value());
	const bool on_lower = lower.has_point(p_position);
	const bool on_upper = upper.has_point(p_position);
	const double along = _along(p_position);

	if (on_lower || on_upper) {
		if (_get_handle_rect(get_lower_value()).intersects(_get_handle_rect(get_upper_value()))) {
			return PART_UNDECIDED;
		}
		if (on_lower && on_upper) {
			return _is_upper_nearer(along, true) ? PART_UPPER : PART_LOWER;
		}
		return on_upper ? PART_UPPER : PART_LOWER;
	}

	const Rect2 &first = _is_mirrored() ? upper : lower;
	const Rect2 &last = _is_mirrored() ? lower : upper;
	return along >= _along(first.get_end()) && along < _along(last.position) ? PART_BOTH : PART_NONE;
}

void RangeSlider::_set_pointer(const Point2 &p_position) {
	const Part part_before = _get_part(pointer);
	pointer = p_position;
	if (_get_part(pointer) != part_before) {
		queue_redraw();
	}
}

void RangeSlider::_press(const Point2 &p_position) {
	_end_drag();

	Part part = _get_part(p_position);
	const double along = _along(p_position);
	const bool on_track = part == PART_NONE;
	drag.pointer_before = along;
	if (on_track) {
		// Counted from the center of the handle, so the handle comes to the pointer.
		const bool upper = _is_upper_nearer(along, _get_ratio(along) > ratio_from_value(get_upper_value()));
		part = upper ? PART_UPPER : PART_LOWER;
		drag.pointer_before = _get_center(upper ? get_upper_value() : get_lower_value());
	}
	drag.lower_before = get_lower_value();
	drag.upper_before = get_upper_value();
	drag.part = part;
	drag.active = true;
	queue_redraw();

	play_theme_sound(theme_cache.drag_started_sound);
	emit_signal(SNAME("drag_started"));
	if (on_track) {
		_drag_to(p_position);
	}
}

void RangeSlider::_drag_to(const Point2 &p_position) {
	if (!drag.active || _get_track_length() <= 0.0) {
		return;
	}
	const double along = _along(p_position);
	const double motion = _is_mirrored() ? drag.pointer_before - along : along - drag.pointer_before;

	if (drag.part == PART_UNDECIDED) {
		if (Math::abs(motion) < DECIDE_DISTANCE) {
			return;
		}
		// At an end only one of them can move. It is taken in any case, so the player is never stuck.
		const bool lower_at_end = get_lower_value() <= get_min_value();
		const bool upper_at_end = get_upper_value() >= get_max_value();
		const bool upper = lower_at_end == upper_at_end ? motion > 0.0 : lower_at_end;
		drag.part = upper ? PART_UPPER : PART_LOWER;
		queue_redraw();
	}

	if (drag.part == PART_BOTH) {
		_drag_both(along);
		return;
	}
	const bool upper = drag.part == PART_UPPER;
	const double before = upper ? drag.upper_before : drag.lower_before;
	const double value = motion == 0.0 ? before : ratio_to_value(ratio_from_value(before) + motion / _get_track_length());
	if (upper) {
		set_upper_value(value);
	} else {
		set_lower_value(value);
	}
}

// The distance of the values stays, not the one on the screen. The two differ on the uneven scale.
void RangeSlider::_drag_both(double p_along) {
	const double ratio_before = _get_ratio(drag.pointer_before);
	const double ratio = _get_ratio(p_along);
	const double step_size = get_step();
	double down = drag.lower_before - get_min_value();
	double up = get_max_value() - drag.upper_before;
	double shift = is_exp_edit() ? ratio_to_value(ratio) - ratio_to_value(ratio_before) : (ratio - ratio_before) * (get_max_value() - get_min_value());
	if (step_size > 0.0) {
		shift = Math::round(shift / step_size) * step_size;
		down = Math::floor(down / step_size + 1e-6) * step_size;
		up = Math::floor(up / step_size + 1e-6) * step_size;
	}
	shift = CLAMP(shift, -down, up);
	set_values(drag.lower_before + shift, drag.upper_before + shift);
}

void RangeSlider::_end_drag() {
	if (!drag.active) {
		return;
	}
	drag.active = false;
	finger = -1;
	queue_redraw();

	const bool value_changed = get_lower_value() != drag.lower_before || get_upper_value() != drag.upper_before;
	play_theme_sound(theme_cache.drag_ended_sound);
	emit_signal(SNAME("drag_ended"), value_changed);
}

// Where one key press or one notch of the wheel moves a value: whole steps, rounded up, at least one.
double RangeSlider::_get_arrow_target(double p_value, bool p_up) const {
	const double step_size = get_step();
	const double range = get_max_value() - get_min_value();
	const double sign = p_up ? 1.0 : -1.0;
	// If the maximum is beside the steps, the way down starts at the step above it. So the last step below it is not skipped.
	const double top = step_size > 0.0 ? get_min_value() + Math::ceil(range / step_size - 1e-6) * step_size : get_max_value();
	const double from = !p_up && p_value >= get_max_value() ? top : p_value;
	double target = 0.0;

	if (is_exp_edit() && custom_arrow_step <= 0.0) {
		double ratio = ratio_from_value(p_value) + sign * 0.01;
		if (ratio < 1e-9 || ratio > 1.0 - 1e-9) {
			ratio = p_up ? 1.0 : 0.0;
		}
		target = ratio_to_value(ratio);
		if ((ratio - ratio_from_value(target)) * sign > 1e-9) {
			target = (!p_up && target >= get_max_value() ? top : target) + sign * step_size;
		}
		target = p_up ? MAX(target, from + step_size) : MIN(target, from - step_size);
	} else {
		double distance = custom_arrow_step > 0.0 ? custom_arrow_step : range / 100.0;
		if (step_size > 0.0) {
			distance = MAX(Math::ceil(distance / step_size - 1e-6), 1.0) * step_size;
		}
		target = from + sign * distance;
	}

	// Adding many small numbers is not exact, but the end must be reached exactly.
	const double end = p_up ? get_max_value() : get_min_value();
	return (end - target) * sign < range * 1e-9 ? end : target;
}

void RangeSlider::_move_handle(bool p_upper, bool p_up) {
	const double before = p_upper ? get_upper_value() : get_lower_value();
	const double target = _get_arrow_target(before, p_up);
	if (p_upper) {
		set_upper_value(target);
	} else {
		set_lower_value(target);
	}
	const bool changed = (p_upper ? get_upper_value() : get_lower_value()) != before;
	play_theme_sound(changed ? theme_cache.value_changed_sound : theme_cache.value_change_rejected_sound);
}

void RangeSlider::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_valid()) {
		_set_pointer(mouse->get_position());
	}
	if (!editable) {
		return;
	}

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && finger < 0) {
		const MouseButton button = mb->get_button_index();
		if (button == MouseButton::LEFT) {
			if (mb->is_pressed()) {
				_press(mb->get_position());
			} else {
				_end_drag();
			}
		} else if (scrollable && mb->is_pressed() && (button == MouseButton::WHEEL_UP || button == MouseButton::WHEEL_DOWN)) {
			if (!drag.active) {
				if (_is_focusable()) {
					grab_focus(true);
				}
				const bool up = button == MouseButton::WHEEL_UP;
				_move_handle(_is_upper_nearer(_along(mb->get_position()), up), up);
			}
			accept_event();
		}
	}

	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && drag.active && finger < 0) {
		if (mm->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			_drag_to(mm->get_position());
		} else {
			_end_drag(); // The release got lost.
		}
	}

	// Usually the first finger arrives as mouse events too. Only without them, touch is handled here.
	if (Input::get_singleton()->is_emulating_mouse_from_touch()) {
		return;
	}
	const Ref<InputEventScreenTouch> touch = p_event;
	if (touch.is_valid()) {
		if (touch->is_pressed() && !drag.active) {
			if (_is_focusable()) {
				grab_focus(true);
			}
			finger = touch->get_index();
			_press(touch->get_position());
		} else if (!touch->is_pressed() && drag.active && touch->get_index() == finger) {
			_end_drag();
		}
	}
	const Ref<InputEventScreenDrag> screen_drag = p_event;
	if (screen_drag.is_valid() && drag.active && screen_drag->get_index() == finger) {
		_drag_to(screen_drag->get_position());
	}
}

// The same places as in `Slider`.
void RangeSlider::_draw_ticks() {
	if (tick_count < 2) {
		return;
	}
	const Size2 tick_size = _fit_icon_size(theme_cache.tick->get_size(), theme_cache.tick_max_size);
	const int length = _along(tick_size);
	const int thickness = _across(tick_size);
	const int across = _across(get_size());
	const int track = _across(theme_cache.slider->get_minimum_size());
	const int grabber_length = _along(_get_grabber_size());
	const int offset = grabber_length / 2 - length / 2 - (theme_cache.center_grabber ? grabber_length / 2 : 0);

	for (int i = 0; i < tick_count; i++) {
		if (!ticks_on_borders && (i == 0 || i + 1 == tick_count)) {
			continue;
		}
		const int along = int(i * _get_track_length() / (tick_count - 1)) + offset;
		if (ticks_position == Slider::TICK_POSITION_CENTER) {
			theme_cache.tick->draw_rect(get_canvas_item(), _make_rect(along, (across - thickness) / 2 + theme_cache.tick_offset, length, thickness));
			continue;
		}
		if (ticks_position != Slider::TICK_POSITION_TOP_LEFT) {
			theme_cache.tick->draw_rect(get_canvas_item(), _make_rect(along, track + (across - track) / 2 + theme_cache.tick_offset, length, thickness));
		}
		if (ticks_position != Slider::TICK_POSITION_BOTTOM_RIGHT) {
			// A negative size flips the picture.
			theme_cache.tick->draw_rect(get_canvas_item(), _make_rect(along, (across - track) / 2 - thickness - theme_cache.tick_offset, length, -thickness));
		}
	}
}

void RangeSlider::_draw_slider() {
	const RID ci = get_canvas_item();
	const int track = _across(theme_cache.slider->get_minimum_size());
	const int across = (int(_across(get_size())) - track) / 2;
	theme_cache.slider->draw(ci, _make_rect(0, across, _along(get_size()), track));

	Part bright = PART_NONE;
	if (editable) {
		if (drag.active) {
			bright = drag.part;
		} else if (pointer_inside) {
			bright = _get_part(pointer);
		}
	}

	const int lower = _get_center(get_lower_value());
	const int upper = _get_center(get_upper_value());
	if (lower != upper) {
		const Ref<StyleBox> &style = bright == PART_BOTH ? theme_cache.grabber_area_highlight : theme_cache.grabber_area;
		style->draw(ci, _make_rect(MIN(lower, upper), across, Math::abs(upper - lower), track));
	}

	_draw_ticks();

	// The bright handle is on top.
	for (const Part part : { bright == PART_LOWER ? PART_UPPER : PART_LOWER, bright == PART_LOWER ? PART_LOWER : PART_UPPER }) {
		const bool highlighted = bright == part || bright == PART_BOTH || bright == PART_UNDECIDED;
		Ref<Texture2D> icon = theme_cache.grabber_disabled;
		if (editable) {
			icon = highlighted ? theme_cache.grabber_highlight : theme_cache.grabber;
		}
		const Rect2 handle = _get_handle_rect(part == PART_UPPER ? get_upper_value() : get_lower_value());
		const Size2 icon_size = _fit_icon_size(icon->get_size(), theme_cache.grabber_max_size);
		icon->draw_rect(ci, Rect2((handle.position + (handle.size - icon_size) / 2.0).floor(), icon_size));
	}
}

void RangeSlider::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			update_minimum_size();
			queue_redraw();
		} break;

		case NOTIFICATION_MOUSE_ENTER:
		case NOTIFICATION_MOUSE_EXIT: {
			pointer_inside = p_what == NOTIFICATION_MOUSE_ENTER;
			queue_redraw();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				pointer_inside = false;
				_end_drag();
			}
		} break;

		// From here on, the slider would not hear that the player lets go.
		case NOTIFICATION_PAUSED:
		case NOTIFICATION_DISABLED:
		case NOTIFICATION_EXIT_TREE: {
			pointer_inside = false;
			_end_drag();
		} break;

		case NOTIFICATION_DRAW: {
			_draw_slider();
		} break;
	}
}

void RangeSlider::_validate_property(PropertyInfo &p_property) const {
	if (Engine::get_singleton()->is_editor_hint() && p_property.name == "ticks_position") {
		p_property.hint_string = orientation == VERTICAL ? "Right,Left,Both,Center" : "Bottom,Top,Both,Center";
	}
}

Size2 RangeSlider::get_minimum_size() const {
	const Size2 track = theme_cache.slider->get_minimum_size();
	const double thickness = MAX(MAX(_across(track), _across(_get_grabber_size())), theme_cache.grab_area_size);
	return orientation == VERTICAL ? Size2(thickness, track.height) : Size2(track.width, thickness);
}

void RangeSlider::set_custom_arrow_step(double p_step) {
	custom_arrow_step = p_step > 0.0 ? p_step : 0.0;
}

double RangeSlider::get_custom_arrow_step() const {
	return custom_arrow_step;
}

void RangeSlider::set_editable(bool p_editable) {
	if (editable == p_editable) {
		return;
	}
	editable = p_editable;
	queue_redraw();
	if (!editable) {
		_end_drag();
	}
}

bool RangeSlider::is_editable() const {
	return editable;
}

void RangeSlider::set_scrollable(bool p_scrollable) {
	scrollable = p_scrollable;
}

bool RangeSlider::is_scrollable() const {
	return scrollable;
}

void RangeSlider::set_tick_count(int p_count) {
	if (tick_count == p_count) {
		return;
	}
	tick_count = p_count;
	queue_redraw();
}

int RangeSlider::get_tick_count() const {
	return tick_count;
}

void RangeSlider::set_ticks_on_borders(bool p_enabled) {
	if (ticks_on_borders == p_enabled) {
		return;
	}
	ticks_on_borders = p_enabled;
	queue_redraw();
}

bool RangeSlider::get_ticks_on_borders() const {
	return ticks_on_borders;
}

void RangeSlider::set_ticks_position(Slider::TickPosition p_position) {
	ERR_FAIL_INDEX((int)p_position, (int)Slider::TICK_POSITION_CENTER + 1);
	if (ticks_position == p_position) {
		return;
	}
	ticks_position = p_position;
	queue_redraw();
}

Slider::TickPosition RangeSlider::get_ticks_position() const {
	return ticks_position;
}

bool RangeSlider::is_dragging() const {
	return drag.active;
}

#define BIND_SLIDER_THEME_ITEM(m_data_type, m_item) \
	ThemeDB::get_singleton()->bind_class_item(m_data_type, get_class_static(), #m_item, #m_item, \
			[](Node *p_instance, const StringName &p_item_name, const StringName &p_type_name) { \
				RangeSlider *slider = Object::cast_to<RangeSlider>(p_instance); \
				slider->theme_cache.m_item = slider->_get_slider_theme_item(m_data_type, p_item_name); \
			})

void RangeSlider::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_custom_arrow_step", "step"), &RangeSlider::set_custom_arrow_step);
	ClassDB::bind_method(D_METHOD("get_custom_arrow_step"), &RangeSlider::get_custom_arrow_step);
	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &RangeSlider::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &RangeSlider::is_editable);
	ClassDB::bind_method(D_METHOD("set_scrollable", "scrollable"), &RangeSlider::set_scrollable);
	ClassDB::bind_method(D_METHOD("is_scrollable"), &RangeSlider::is_scrollable);
	ClassDB::bind_method(D_METHOD("set_tick_count", "count"), &RangeSlider::set_tick_count);
	ClassDB::bind_method(D_METHOD("get_tick_count"), &RangeSlider::get_tick_count);
	ClassDB::bind_method(D_METHOD("set_ticks_on_borders", "enabled"), &RangeSlider::set_ticks_on_borders);
	ClassDB::bind_method(D_METHOD("get_ticks_on_borders"), &RangeSlider::get_ticks_on_borders);
	ClassDB::bind_method(D_METHOD("set_ticks_position", "position"), &RangeSlider::set_ticks_position);
	ClassDB::bind_method(D_METHOD("get_ticks_position"), &RangeSlider::get_ticks_position);
	ClassDB::bind_method(D_METHOD("is_dragging"), &RangeSlider::is_dragging);

	ADD_SIGNAL(MethodInfo("drag_started"));
	ADD_SIGNAL(MethodInfo("drag_ended", PropertyInfo(Variant::BOOL, "value_changed")));

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "scrollable"), "set_scrollable", "is_scrollable");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "custom_arrow_step", PROPERTY_HINT_RANGE, "0,10000,0.0001,or_greater"), "set_custom_arrow_step", "get_custom_arrow_step");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tick_count", PROPERTY_HINT_RANGE, "0,4096,1"), "set_tick_count", "get_tick_count");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ticks_on_borders"), "set_ticks_on_borders", "get_ticks_on_borders");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ticks_position", PROPERTY_HINT_ENUM, "Bottom,Top,Both,Center"), "set_ticks_position", "get_ticks_position");

	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, slider);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, grabber_area);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, grabber_area_highlight);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, RangeSlider, focus);

	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_ICON, grabber);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_ICON, grabber_highlight);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_ICON, grabber_disabled);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_ICON, tick);

	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, center_grabber);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, RangeSlider, grab_area_size);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, grabber_max_size);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, grabber_offset);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, tick_max_size);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, tick_offset);

	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_SOUND, drag_ended_sound);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_SOUND, drag_started_sound);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_SOUND, focus_sound);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_SOUND, value_change_rejected_sound);
	BIND_SLIDER_THEME_ITEM(Theme::DATA_TYPE_SOUND, value_changed_sound);
}

RangeSlider::RangeSlider(Orientation p_orientation) {
	orientation = p_orientation;
	set_focus_mode(FOCUS_ALL);
}
