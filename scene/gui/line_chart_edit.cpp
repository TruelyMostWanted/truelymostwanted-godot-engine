/**************************************************************************/
/*  line_chart_edit.cpp                                                   */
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

#include "line_chart_edit.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"

Ref<ChartSeries> LineChartEdit::_copy_points(const Ref<ChartSeries> &p_series) {
	Ref<ChartSeries> copy;
	copy.instantiate();
	copy->set_values(p_series->get_values());
	copy->set_x_values(p_series->get_x_values());
	return copy;
}

bool LineChartEdit::_has_same_points(const Ref<ChartSeries> &p_a, const Ref<ChartSeries> &p_b) {
	const PackedFloat64Array values_a = p_a->get_values();
	const PackedFloat64Array values_b = p_b->get_values();
	if (values_a.size() != values_b.size()) {
		return false;
	}
	for (int i = 0; i < values_a.size(); i++) {
		if (!Math::is_same(values_a[i], values_b[i]) || !Math::is_same(p_a->get_point_x(i), p_b->get_point_x(i))) { // Two gaps are the same.
			return false;
		}
	}
	return true;
}

// The nearest step inside of the range. Without any step inside, the number itself.
double LineChartEdit::_get_snapped(double p_number, double p_step, double p_min, double p_max) {
	const double number = CLAMP(p_number, p_min, p_max);
	if (p_step <= 0.0) {
		return number;
	}
	const double margin = (p_max - p_min) * 1e-9; // 3 * 0.1 is a bit more than 0.3.
	double snapped = Math::snapped(number, p_step);
	if (snapped > p_max + margin) {
		snapped -= p_step;
	} else if (snapped < p_min - margin) {
		snapped += p_step;
	}
	return snapped > p_max + margin || snapped < p_min - margin ? number : CLAMP(snapped, p_min, p_max);
}

// For the arrow keys. The small step is for a chart without steps.
double LineChartEdit::_get_next_step(double p_number, int p_direction, double p_step, double p_small_step, double p_min, double p_max) {
	if (p_step <= 0.0) {
		return CLAMP(p_number + p_direction * p_small_step, p_min, p_max);
	}
	const double margin = (p_max - p_min) * 1e-9;
	const double steps = p_number / p_step;
	const double next = (p_direction > 0 ? Math::floor(steps + 1e-6) + 1.0 : Math::ceil(steps - 1e-6) - 1.0) * p_step;
	return next > p_max + margin || next < p_min - margin ? p_number : CLAMP(next, p_min, p_max);
}

// Without steps a drag leaves a number with all of its decimals. For the text: about a thousandth of the range, at least tenths of a whole.
static double _get_readable(double p_number, double p_step, double p_range) {
	if (p_step > 0.0 || p_range <= 0.0 || !Math::is_finite(p_range)) {
		return p_number;
	}
	return Math::snapped(p_number, MIN(Math::pow(10.0, Math::floor(std::log10(p_range)) - 3.0), 0.1));
}

Ref<ChartSeries> LineChartEdit::_get_entry() const {
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	if (edited_series >= list.size() || list[edited_series].is_null() || list[edited_series]->get_curve().is_valid()) {
		return Ref<ChartSeries>();
	}
	return list[edited_series];
}

bool LineChartEdit::_can_add() const {
	if (!_can_change_count()) {
		return false;
	}
	const Ref<ChartSeries> entry = _get_entry();
	return entry->get_max_point_count() == 0 || entry->get_point_count() < entry->get_max_point_count();
}

bool LineChartEdit::_is_point_shown(const Ref<ChartSeries> &p_series, int p_point) const {
	const double x = p_series->get_point_x(p_point);
	const double value = p_series->get_values()[p_point];
	return Math::is_finite(x) && Math::is_finite(value) && _get_plot_rect().grow(0.5).has_point(chart_to_local(x, value));
}

int LineChartEdit::_get_point_at(const Point2 &p_position) const {
	const Ref<ChartSeries> entry = _get_entry();
	int nearest = NO_POINT;
	real_t nearest_distance = _get_reach() * _get_reach();
	for (const int i : entry->get_sorted_points()) {
		if (!_is_point_shown(entry, i)) {
			continue;
		}
		const real_t distance = chart_to_local(entry->get_point_x(i), entry->get_values()[i]).distance_squared_to(p_position);
		if (distance <= nearest_distance) { // At the same place, the last one is on top.
			nearest_distance = distance;
			nearest = i;
		}
	}
	return nearest;
}

void LineChartEdit::_set_selected(int p_point, bool p_touched) {
	const Ref<ChartSeries> entry = _get_entry();
	selected = p_point;
	selected_series = p_point != NO_POINT && entry.is_valid() ? entry->get_instance_id() : ObjectID();
	touched = p_touched;
	queue_redraw();
}

// The player does it, so the game hears of it.
void LineChartEdit::_choose_point(int p_point, bool p_touched) {
	const bool changed = selected != p_point;
	_set_selected(p_point, p_touched);
	if (changed) {
		emit_signal(SNAME("point_selected"), p_point);
	}
}

// After a change by a script: the selected point may be gone.
void LineChartEdit::_update_selected() {
	if (selected == NO_POINT) {
		return;
	}
	const Ref<ChartSeries> entry = _get_entry();
	if (entry.is_null() || entry->get_instance_id() != selected_series || selected >= entry->get_point_count() || !Math::is_finite(entry->get_values()[selected]) || !Math::is_finite(entry->get_point_x(selected))) {
		_set_selected(NO_POINT);
	}
}

void LineChartEdit::_start_move() {
	const Ref<ChartSeries> entry = _get_entry();
	if (move.active || selected == NO_POINT || entry.is_null()) {
		return;
	}
	const AxisView &view = _get_x_view();
	move.series = entry;
	move.before = _copy_points(entry);
	move.expected = _copy_points(entry);
	move.range = LineChart::_get_data_range();
	move.start_x = entry->get_point_x(selected);
	move.start_value = entry->get_values()[selected];
	move.min_x = view.min;
	move.max_x = view.max;
	move.min_step_x = view.min;
	move.max_step_x = view.max;
	const LocalVector<int> &points = entry->get_sorted_points();
	const int place = points.find(selected);
	const double before = place > 0 ? entry->get_point_x(points[place - 1]) : -Math::INF;
	const double after = place + 1 < int(points.size()) ? entry->get_point_x(points[place + 1]) : Math::INF;
	if (before >= view.min && before <= view.max) {
		move.min_x = before;
		move.min_step_x = before - x_snap;
	}
	if (after >= view.min && after <= view.max) {
		move.max_x = after;
		move.max_step_x = after + x_snap;
	}
	move.active = true;
	queue_redraw();
}

void LineChartEdit::_move_to(double p_x, double p_value) {
	if (p_x == move.expected->get_point_x(selected) && p_value == move.expected->get_values()[selected]) {
		return;
	}
	if (!move.told) {
		move.told = true;
		emit_signal(SNAME("edit_started"));
		if (!move.active) { // The game has ended the move.
			return;
		}
	}
	const Ref<ChartSeries> entry = move.series;
	move.expected->set_point(selected, p_x, p_value); // Before the series, so that `_data_changed()` knows this change.
	entry->set_point(selected, p_x, p_value);
	if (move.active) {
		emit_signal(SNAME("points_edited"));
	}
}

void LineChartEdit::_end_move(bool p_put_back) {
	pointer = POINTER_NONE;
	if (!move.active) {
		return;
	}
	const Move ended = move;
	move = Move();
	if (p_put_back && !_has_same_points(ended.series, ended.before)) {
		ended.series->set_point(selected, ended.start_x, ended.start_value);
		emit_signal(SNAME("points_edited"));
	} else {
		LineChart::_data_changed(); // An automatic range adapts now.
	}
	if (ended.told) {
		emit_signal(SNAME("edit_ended"), !_has_same_points(ended.series, ended.before));
	}
}

static bool is_x_taken(const Ref<ChartSeries> &p_series, double p_x) {
	for (const int i : p_series->get_sorted_points()) {
		if (p_series->get_point_x(i) == p_x) {
			return true;
		}
	}
	return false;
}

void LineChartEdit::_add_point(double p_x, double p_value, bool p_touched) {
	const Ref<ChartSeries> entry = _get_entry();
	emit_signal(SNAME("edit_started"));
	const bool added = _can_add() && entry == _get_entry(); // The game may have changed something.
	if (added) {
		int index = entry->get_point_count(); // Where `add_point()` puts it.
		while (index > 0 && !(entry->get_point_x(index - 1) <= p_x)) {
			index--;
		}
		entry->add_point(p_x, p_value);
		_set_selected(index, p_touched);
		_update_selected();
		emit_signal(SNAME("points_edited"));
		emit_signal(SNAME("point_selected"), selected);
	}
	emit_signal(SNAME("edit_ended"), added);
}

void LineChartEdit::_remove_point(int p_point) {
	const Ref<ChartSeries> entry = _get_entry();
	emit_signal(SNAME("edit_started"));
	const bool removed = _can_change_count() && entry == _get_entry() && p_point < entry->get_point_count();
	if (removed) {
		const bool was_selected = selected != NO_POINT;
		_set_selected(NO_POINT);
		entry->remove_point(p_point);
		emit_signal(SNAME("points_edited"));
		if (was_selected) {
			emit_signal(SNAME("point_selected"), NO_POINT);
		}
	}
	emit_signal(SNAME("edit_ended"), removed);
}

// Returns whether the press was for the chart. One that was not may scroll the page.
bool LineChartEdit::_press(int p_pointer, const Point2 &p_position, bool p_double) {
	_end_move();
	if (!_can_edit()) {
		return false;
	}
	const bool is_finger = p_pointer != POINTER_MOUSE;
	const int point = _get_point_at(p_position);
	if (point != NO_POINT) {
		pointer = p_pointer;
		pointer_start = p_position;
		_choose_point(point, is_finger);
		return true;
	}
	if (p_double && _can_add() && _get_plot_rect().grow(1).has_point(p_position)) {
		const AxisView &horizontal = _get_x_view();
		const AxisView &vertical = _get_y_view();
		const double x = _get_snapped(local_to_x(p_position), x_snap, horizontal.min, horizontal.max);
		if (!is_x_taken(_get_entry(), x)) { // With steps, there may be no free one here.
			_add_point(x, _get_snapped(local_to_value(p_position), value_snap, vertical.min, vertical.max), is_finger);
		}
		return true;
	}
	if (!is_finger) { // A finger may start to swipe here.
		_choose_point(NO_POINT);
	}
	return false;
}

void LineChartEdit::_drag(const Point2 &p_position) {
	if (!move.active) {
		const real_t slack = (pointer == POINTER_MOUSE ? 3 : 8) * get_theme_default_base_scale(); // A click or a tap is never quite still.
		if (p_position.distance_to(pointer_start) < slack) {
			return;
		}
		_start_move();
		if (!move.active) { // A script has taken the point away.
			return;
		}
	}
	// The way of the pointer, not its place: the point does not jump, and a level move keeps the exact value.
	const AxisView &view = _get_y_view();
	double x = move.start_x;
	if (!values_only) {
		x = _get_snapped(move.start_x + (local_to_x(p_position) - local_to_x(pointer_start)), x_snap, move.min_step_x, move.max_step_x);
		x = CLAMP(x, move.min_x, move.max_x);
	}
	_move_to(x, _get_snapped(move.start_value + (local_to_value(p_position) - local_to_value(pointer_start)), value_snap, view.min, view.max));
}

bool LineChartEdit::_input_touch(const Ref<InputEvent> &p_event) {
	const real_t scale = get_theme_default_base_scale();
	const Transform2D to_screen = get_global_transform_with_canvas();
	const Ref<InputEventScreenDrag> drag = p_event;
	if (drag.is_valid()) {
		if (drag->get_index() == pointer) {
			_drag(drag->get_position());
			return true;
		}
		if (drag->get_index() == tap_index && to_screen.xform(drag->get_position()).distance_to(tap_place) >= 8 * scale) {
			tap_index = -1; // A swipe.
		}
		return false;
	}

	const Ref<InputEventScreenTouch> touch = p_event;
	if (touch.is_null()) {
		return false;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (!touch->is_pressed()) {
		if (touch->get_index() == pointer) {
			_end_move(touch->is_canceled());
			return true;
		}
		if (touch->get_index() == tap_index) {
			tap_index = -1;
			if (!touch->is_canceled()) {
				tap_time = now;
				_choose_point(NO_POINT);
			}
		}
		return false;
	}
	if (pointer != POINTER_NONE) { // Another finger or the mouse holds a point.
		return false;
	}
	const Point2 place = to_screen.xform(touch->get_position());
	const bool is_second = tap_time > 0 && now - tap_time < 400 && place.distance_to(tap_place) <= 22 * scale;
	tap_time = 0;
	const bool pressed = _press(touch->get_index(), touch->get_position(), touch->is_double_tap() || is_second);
	tap_index = pressed ? -1 : touch->get_index();
	tap_place = place;
	return pressed;
}

// One step to the right or up is (1, 0) or (0, 1), as seen on the screen. Returns `false` if the next control may take it.
bool LineChartEdit::_step(const Vector2i &p_direction) {
	if (pointer != POINTER_NONE) {
		return true;
	}
	const Corner corner = get_coordinate_anchor();
	const int x_direction = corner == CORNER_TOP_RIGHT || corner == CORNER_BOTTOM_RIGHT ? -p_direction.x : p_direction.x;
	const int value_direction = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT ? -p_direction.y : p_direction.y;
	if (move.active) {
		double x = move.expected->get_point_x(selected);
		double value = move.expected->get_values()[selected];
		if (x_direction != 0 && !values_only) {
			const AxisView &view = _get_x_view();
			x = _get_next_step(x, x_direction, x_snap, (view.max - view.min) / 50.0, move.min_step_x, move.max_step_x);
			x = CLAMP(x, move.min_x, move.max_x);
		}
		if (value_direction != 0) {
			const AxisView &view = _get_y_view();
			value = _get_next_step(value, value_direction, value_snap, (view.max - view.min) / 50.0, view.min, view.max);
		}
		_move_to(x, value);
		return true;
	}
	if (x_direction == 0) {
		return false;
	}
	const Ref<ChartSeries> entry = _get_entry();
	const LocalVector<int> &points = entry->get_sorted_points();
	const int count = points.size();
	const int from = selected != NO_POINT ? int(points.find(selected)) : (x_direction > 0 ? -1 : count);
	for (int i = from + x_direction; i >= 0 && i < count; i += x_direction) {
		if (_is_point_shown(entry, points[i])) {
			_choose_point(points[i]);
			return true;
		}
	}
	return selected != NO_POINT;
}

static const struct {
	const char *action;
	Vector2i direction;
} key_directions[] = {
	{ "ui_left", Vector2i(-1, 0) },
	{ "ui_right", Vector2i(1, 0) },
	{ "ui_up", Vector2i(0, 1) },
	{ "ui_down", Vector2i(0, -1) },
};

bool LineChartEdit::_input_action(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_modifiers_mask().is_empty() && (key->get_keycode() == Key::INSERT || key->get_keycode() == Key::KEY_DELETE)) {
		if (selected == NO_POINT) {
			return false;
		}
		if (!move.active && pointer == POINTER_NONE && !key->is_echo()) {
			if (key->get_keycode() == Key::INSERT) {
				add_point_after_selected();
			} else {
				remove_selected_point();
			}
		}
		return true;
	}
	if (p_event->is_action_pressed(SNAME("ui_cancel"))) {
		if (!move.active) { // A pressed point stays pressed.
			return false;
		}
		_end_move(true);
		return true;
	}
	if (p_event->is_action_pressed(SNAME("ui_accept"))) {
		if (pointer != POINTER_NONE) {
			return true;
		}
		if (move.active) {
			_end_move();
			return true;
		}
		_start_move();
		return move.active;
	}
	const bool is_gamepad = Ref<InputEventJoypadMotion>(p_event).is_valid() || Ref<InputEventJoypadButton>(p_event).is_valid();
	for (const auto &entry : key_directions) {
		if (!p_event->is_action_pressed(entry.action, true, true)) {
			continue;
		}
		if (is_gamepad && !Input::get_singleton()->is_action_just_pressed_by_event(entry.action, p_event, true)) {
			return false; // A stick sends many events while it is held.
		}
		const bool used = _step(entry.direction);
		if (used && is_gamepad) { // It repeats as a key does.
			gamepad_delay = 0.5;
			set_process_internal(true);
		}
		return used;
	}
	return false;
}

void LineChartEdit::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	LineChart::gui_input(p_event);
	// The mouse a finger imitates, and the finger a mouse imitates, would do everything twice.
	const bool is_pointer = Ref<InputEventMouse>(p_event).is_valid() || Ref<InputEventScreenTouch>(p_event).is_valid() || Ref<InputEventScreenDrag>(p_event).is_valid();
	if (!_can_edit() || (is_pointer && p_event->get_device() == InputEvent::DEVICE_ID_EMULATION)) {
		return;
	}

	bool used = false;
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MouseButton::LEFT) {
			if (!button->is_pressed() && pointer == POINTER_MOUSE) {
				_end_move(button->is_canceled());
				used = true;
			} else if (button->is_pressed() && pointer < 0) {
				used = _press(POINTER_MOUSE, button->get_position(), button->is_double_click());
			}
		} else if (button->get_button_index() == MouseButton::RIGHT && button->is_pressed() && pointer == POINTER_NONE && !move.active && _can_change_count()) {
			const int point = _get_point_at(button->get_position());
			if (point != NO_POINT) {
				_remove_point(point);
				used = true;
			}
		}
	} else if (motion.is_valid()) {
		if (pointer == POINTER_MOUSE) {
			if (motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
				_drag(motion->get_position());
			} else { // Let go somewhere else.
				_end_move();
			}
			used = true;
		}
	} else if (is_pointer) {
		used = _input_touch(p_event);
	} else {
		used = _input_action(p_event);
	}
	if (used) {
		accept_event();
	}
}

void LineChartEdit::_data_changed() {
	const bool interrupted = move.active && (move.series != _get_entry() || !_has_same_points(move.series, move.expected));
	_update_selected();
	if (interrupted) {
		_end_move();
	} else {
		LineChart::_data_changed();
	}
}

Color LineChartEdit::_get_line_color(int p_series) const {
	Color color = LineChart::_get_line_color(p_series);
	if (!editable && p_series == edited_series) {
		color.a *= 0.45; // Paler, as in the MOCKUP.
	}
	return color;
}

ChartSeries::Marker LineChartEdit::_get_line_marker(int p_series) const {
	const ChartSeries::Marker marker = LineChart::_get_line_marker(p_series);
	return marker == ChartSeries::MARKER_NONE && p_series == edited_series && _get_entry().is_valid() ? ChartSeries::MARKER_CIRCLE : marker;
}

// The numbers of the edited series are rounded for the text only, the points stay exact.
String LineChartEdit::_get_point_text(const Hit &p_hit) const {
	const Ref<ChartSeries> entry = _get_entry();
	if (entry.is_null() || p_hit.series != edited_series) {
		return LineChart::_get_point_text(p_hit);
	}
	const AxisView &horizontal = _get_x_view();
	const AxisView &vertical = _get_y_view();
	const double x = _get_readable(entry->get_point_x(p_hit.point), x_snap, horizontal.max - horizontal.min);
	const double value = _get_readable(entry->get_values()[p_hit.point], value_snap, vertical.max - vertical.min);
	const String text = vformat("%s (%s)", _format_value(value), _format_x(x));
	return entry->get_title().is_empty() ? text : atr(entry->get_title()) + ": " + text;
}

// The value beside the moving point. A tooltip does not show while a button is held, and keys have none.
void LineChartEdit::_draw_value() {
	const StringName type = SNAME("TooltipLabel");
	const Ref<Font> font = get_theme_font(SceneStringName(font), type);
	const Ref<StyleBox> panel = get_theme_stylebox(SceneStringName(panel), SNAME("TooltipPanel"));
	if (font.is_null() || panel.is_null()) {
		return;
	}
	Hit hit;
	hit.series = edited_series;
	hit.point = selected;
	const String text = _get_point_text(hit);
	const int font_size = get_theme_font_size(SceneStringName(font_size), type);
	const real_t scale = get_theme_default_base_scale();
	const Size2 size = Size2(font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x, font->get_height(font_size)) + panel->get_minimum_size();
	const Point2 point = chart_to_local(move.expected->get_point_x(selected), move.expected->get_values()[selected]);
	Point2 place = point + Vector2(14 * scale, -9 * scale - size.y);
	if (place.x + size.x > get_size().x) {
		place.x = point.x - 14 * scale - size.x;
	}
	const Rect2 rect = Rect2(place.max(Point2()).round(), size);
	draw_style_box(panel, rect);
	draw_style_box(panel, rect); // Twice is as dark as in the MOCKUP.
	draw_string(font, rect.position + panel->get_offset() + Vector2(0, font->get_ascent(font_size)), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, get_theme_color(SceneStringName(font_color), type));
}

void LineChartEdit::_draw_data() {
	const Ref<ChartSeries> entry = _get_entry();
	const bool shown = editable && entry.is_valid() && selected != NO_POINT && _is_point_shown(entry, selected);
	const Point2 place = shown ? chart_to_local(entry->get_point_x(selected), entry->get_values()[selected]) : Point2();
	if (shown && touched) {
		Color color = theme_cache.selected_color;
		color.a *= 0.15;
		draw_circle(place, _get_reach(), color, true, -1.0, true);
	}
	LineChart::_draw_data();
	if (!shown) {
		return;
	}
	// The sizes of the MOCKUP: 8 pixels become 12 with a frame of 2, and 20 during a move.
	const real_t scale = get_theme_default_base_scale();
	const real_t marker_size = MAX(_get_marker_size(), 4 * scale);
	const ChartSeries::Marker marker = _get_line_marker(edited_series);
	if (move.active) {
		_draw_marker(this, place, marker, marker_size * 2.5, theme_cache.selected_color);
		_draw_value();
	} else {
		_draw_marker(this, place, marker, marker_size * 1.5 + 4 * scale, theme_cache.selected_color);
		_draw_marker(this, place, marker, marker_size * 1.5, _get_line_color(edited_series));
	}
}

void LineChartEdit::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_DRAW: {
			if (has_focus(true) && theme_cache.focus.is_valid()) {
				draw_style_box(theme_cache.focus, Rect2(Point2(), get_size()));
			}
		} break;

		case NOTIFICATION_FOCUS_EXIT: {
			if (pointer == POINTER_NONE) {
				_end_move(); // Tab leaves the chart, the point stays where it is.
			}
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED:
		case NOTIFICATION_EXIT_TREE: {
			if (p_what == NOTIFICATION_EXIT_TREE || !is_visible_in_tree()) {
				_end_move();
				tap_index = -1;
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			gamepad_delay -= get_process_delta_time();
			const bool repeats = gamepad_delay <= 0.0;
			gamepad_delay += repeats ? 0.05 : 0.0;
			bool held = false;
			for (const auto &entry : key_directions) {
				if (has_focus() && _can_edit() && Input::get_singleton()->is_action_pressed(entry.action)) {
					held = !repeats || _step(entry.direction) || held;
				}
			}
			set_process_internal(held);
		} break;
	}
}

PackedStringArray LineChartEdit::get_configuration_warnings() const {
	PackedStringArray warnings = LineChart::get_configuration_warnings();
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	if (edited_series >= list.size() || list[edited_series].is_null()) {
		warnings.push_back(vformat(RTR("edited_series is %d, but the chart has %d series."), edited_series, _get_series_count()));
	} else if (list[edited_series]->get_curve().is_valid()) {
		warnings.push_back(RTR("The player cannot edit a series that shows a Curve."));
	}
	return warnings;
}

void LineChartEdit::set_editable(bool p_editable) {
	ERR_MAIN_THREAD_GUARD;
	if (editable == p_editable) {
		return;
	}
	editable = p_editable;
	if (!editable) {
		_end_move();
		if (get_focus_mode() != FOCUS_NONE) {
			focus_mode_before = get_focus_mode();
		}
		set_focus_mode(FOCUS_NONE);
	} else if (get_focus_mode() == FOCUS_NONE) {
		set_focus_mode(focus_mode_before);
	}
	queue_redraw();
}

void LineChartEdit::set_edited_series(int p_edited_series) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(p_edited_series < 0, "The edited_series of a LineChartEdit must be 0 or above.");
	if (edited_series == p_edited_series) {
		return;
	}
	_end_move();
	edited_series = p_edited_series;
	_data_changed();
}

void LineChartEdit::set_values_only(bool p_values_only) {
	ERR_MAIN_THREAD_GUARD;
	values_only = p_values_only;
}

void LineChartEdit::set_x_snap(double p_x_snap) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!Math::is_finite(p_x_snap) || p_x_snap < 0.0, "The x_snap of a LineChartEdit must be 0 (no steps) or a finite number above.");
	x_snap = p_x_snap;
}

void LineChartEdit::set_value_snap(double p_value_snap) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!Math::is_finite(p_value_snap) || p_value_snap < 0.0, "The value_snap of a LineChartEdit must be 0 (no steps) or a finite number above.");
	value_snap = p_value_snap;
}

void LineChartEdit::select_point(int p_index) {
	ERR_MAIN_THREAD_GUARD;
	if (p_index != NO_POINT) {
		const Ref<ChartSeries> entry = _get_entry();
		ERR_FAIL_COND_MSG(entry.is_null(), "There is no series the player can edit.");
		ERR_FAIL_INDEX(p_index, entry->get_point_count());
		ERR_FAIL_COND_MSG(!Math::is_finite(entry->get_values()[p_index]) || !Math::is_finite(entry->get_point_x(p_index)), "A gap has no point that can be selected.");
	}
	if (p_index != selected) {
		_end_move();
		_set_selected(p_index);
	}
}

void LineChartEdit::add_point_after_selected() {
	ERR_MAIN_THREAD_GUARD;
	_end_move();
	if (selected == NO_POINT || !_can_add()) {
		return;
	}
	const Ref<ChartSeries> entry = _get_entry();
	const AxisView &horizontal = _get_x_view();
	const AxisView &vertical = _get_y_view();
	const LocalVector<int> &points = entry->get_sorted_points();
	const int place = points.find(selected);
	double low = entry->get_point_x(selected);
	double high = horizontal.max;
	if (place + 1 < int(points.size())) {
		high = entry->get_point_x(points[place + 1]);
	} else if (low >= high) { // No room up to the end of the axis: back.
		high = low;
		low = place > 0 ? entry->get_point_x(points[place - 1]) : horizontal.min;
	}
	double x = low + (high - low) * 0.5;
	if (x_snap > 0.0) {
		x = Math::snapped(x, x_snap);
	}
	if (x < low || x > high || is_x_taken(entry, x)) { // No free step between the two points.
		return;
	}
	const double value = entry->sample(x);
	_add_point(x, _get_snapped(Math::is_finite(value) ? value : entry->get_values()[selected], value_snap, vertical.min, vertical.max));
}

void LineChartEdit::remove_selected_point() {
	ERR_MAIN_THREAD_GUARD;
	_end_move();
	if (selected != NO_POINT && _can_change_count()) {
		_remove_point(selected);
	}
}

void LineChartEdit::_bind_methods() {
	// The constructor makes the axes: without this, ClassDB would take one of them as the default value.
	ADD_PROPERTY_DEFAULT("x_axis", Ref<ChartAxis>());
	ADD_PROPERTY_DEFAULT("y_axis", Ref<ChartAxis>());

	ClassDB::bind_method(D_METHOD("set_editable", "editable"), &LineChartEdit::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &LineChartEdit::is_editable);
	ClassDB::bind_method(D_METHOD("set_edited_series", "edited_series"), &LineChartEdit::set_edited_series);
	ClassDB::bind_method(D_METHOD("get_edited_series"), &LineChartEdit::get_edited_series);
	ClassDB::bind_method(D_METHOD("set_values_only", "values_only"), &LineChartEdit::set_values_only);
	ClassDB::bind_method(D_METHOD("is_values_only"), &LineChartEdit::is_values_only);
	ClassDB::bind_method(D_METHOD("set_x_snap", "x_snap"), &LineChartEdit::set_x_snap);
	ClassDB::bind_method(D_METHOD("get_x_snap"), &LineChartEdit::get_x_snap);
	ClassDB::bind_method(D_METHOD("set_value_snap", "value_snap"), &LineChartEdit::set_value_snap);
	ClassDB::bind_method(D_METHOD("get_value_snap"), &LineChartEdit::get_value_snap);
	ClassDB::bind_method(D_METHOD("select_point", "index"), &LineChartEdit::select_point);
	ClassDB::bind_method(D_METHOD("get_selected_point"), &LineChartEdit::get_selected_point);
	ClassDB::bind_method(D_METHOD("add_point_after_selected"), &LineChartEdit::add_point_after_selected);
	ClassDB::bind_method(D_METHOD("remove_selected_point"), &LineChartEdit::remove_selected_point);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "edited_series", PROPERTY_HINT_RANGE, "0,10,1,or_greater,hide_control"), "set_edited_series", "get_edited_series");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "values_only"), "set_values_only", "is_values_only");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "x_snap", PROPERTY_HINT_RANGE, "0,100,0.001,or_greater,hide_control"), "set_x_snap", "get_x_snap");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "value_snap", PROPERTY_HINT_RANGE, "0,100,0.001,or_greater,hide_control"), "set_value_snap", "get_value_snap");

	ADD_SIGNAL(MethodInfo("edit_started"));
	ADD_SIGNAL(MethodInfo("points_edited"));
	ADD_SIGNAL(MethodInfo("edit_ended", PropertyInfo(Variant::BOOL, "changed")));
	ADD_SIGNAL(MethodInfo("point_selected", PropertyInfo(Variant::INT, "index")));

	BIND_CONSTANT(NO_POINT);

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, LineChartEdit, selected_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, LineChartEdit, focus);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, LineChartEdit, grab_size);
}

LineChartEdit::LineChartEdit() {
	set_focus_mode(FOCUS_ALL);
	set_mouse_filter(MOUSE_FILTER_PASS); // A swipe beside a point scrolls the page.
}
