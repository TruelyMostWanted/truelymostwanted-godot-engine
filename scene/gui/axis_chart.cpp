/**************************************************************************/
/*  axis_chart.cpp                                                        */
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

#include "axis_chart.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/chart_ticks.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"

bool AxisChart::_is_range_wrong(const Ref<ChartAxis> &p_axis) {
	return !p_axis->is_auto_min() && !p_axis->is_auto_max() && p_axis->get_min_value() >= p_axis->get_max_value();
}

void AxisChart::_data_changed() {
	layout_dirty = true;
	Chart::_data_changed();
}

void AxisChart::_axis_changed() {
	x_text_failed = false; // The function of the labels may be a new one.
	y_text_failed = false;
	_data_changed();
}

void AxisChart::_change_axis(Ref<ChartAxis> &r_axis, const Ref<ChartAxis> &p_axis) {
	if (r_axis.is_valid() && r_axis == p_axis) {
		return;
	}
	const Callable changed = callable_mp(this, &AxisChart::_axis_changed);
	if (r_axis.is_valid()) {
		r_axis->disconnect_changed(changed);
	}
	r_axis = p_axis;
	if (r_axis.is_null()) {
		r_axis.instantiate();
	}
	r_axis->connect_changed(changed, CONNECT_REFERENCE_COUNTED); // x and y may share one axis.
	_axis_changed();
}

AxisChart::DataRange AxisChart::_get_data_range() const {
	DataRange range;
	for (const Ref<ChartSeries> &entry : _get_series_list()) {
		if (entry.is_null()) {
			continue;
		}
		const PackedFloat64Array values = entry->get_values();
		const LocalVector<int> &points = entry->get_sorted_points();
		bool has_value = false;
		for (const int i : points) {
			if (Math::is_finite(values[i])) {
				has_value = true;
				range.min_value = MIN(range.min_value, values[i]);
				range.max_value = MAX(range.max_value, values[i]);
			}
		}
		if (has_value) { // A gap at the end keeps its room.
			range.has_data = true;
			range.min_x = MIN(range.min_x, entry->get_point_x(points[0]));
			range.max_x = MAX(range.max_x, entry->get_point_x(points[points.size() - 1]));
		}
	}
	return range;
}

void AxisChart::_update_range(AxisView &r_view, const Ref<ChartAxis> &p_axis, double p_min, double p_max) const {
	const double limit = 1e300; // The length of the range must be a finite number too.
	const bool wrong = _is_range_wrong(p_axis);
	r_view.auto_min = p_axis->is_auto_min() || wrong;
	r_view.auto_max = p_axis->is_auto_max() || wrong;
	if (p_min > p_max && r_view.auto_min && r_view.auto_max) { // No data.
		p_min = 0.0;
		p_max = 1.0;
	}
	double min = CLAMP(r_view.auto_min ? p_min : p_axis->get_min_value(), -limit, limit);
	double max = CLAMP(r_view.auto_max ? p_max : p_axis->get_max_value(), -limit, limit);
	if (min >= max) { // Equal values, or all data is beyond the fixed end.
		const double end = r_view.auto_min ? max : min;
		const double room = MAX(Math::abs(end) * 0.1, 1.0);
		min = r_view.auto_min ? end - room : end;
		max = r_view.auto_max ? end + room : end;
	}
	r_view.min = min;
	r_view.max = max;
	r_view.ticks.clear();
	r_view.grid_lines.clear();
	r_view.labels.clear();
	r_view.label_widths.clear();
}

void AxisChart::_update_empty_grid(AxisView &r_view, real_t p_length) const {
	const int count = MAX(int(p_length / (MAX(theme_cache.grid_separation, 8) * 1.6)), 1);
	for (int i = 0; i <= count; i++) {
		r_view.grid_lines.push_back(Math::lerp(r_view.min, r_view.max, double(i) / count));
	}
}

bool AxisChart::_update_labels(AxisView &r_view, const Ref<ChartAxis> &p_axis, real_t p_length) const {
	const bool horizontal = &r_view == &x_view;
	const real_t gap = Math::round(8 * get_theme_default_base_scale());
	const Ref<Font> font = _get_font();
	r_view.labels.clear();
	r_view.label_widths.clear();
	const bool has_labels = p_axis->are_labels_visible() && font.is_valid();
	const real_t height = has_labels ? font->get_height(_get_font_size()) : 0;
	const double pixels = p_length / (r_view.max - r_view.min);
	bool fits = true;
	for (uint32_t i = 0; i < r_view.ticks.size(); i++) {
		real_t room = gap;
		if (has_labels) {
			const String text = horizontal ? _format_x(r_view.ticks[i]) : _format_value(r_view.ticks[i]);
			r_view.labels.push_back(text);
			r_view.label_widths.push_back(font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, _get_font_size()).x);
			if (!horizontal) {
				room = height;
			} else if (i > 0) {
				room = gap + (r_view.label_widths[i - 1] + r_view.label_widths[i]) * 0.5;
			}
		}
		fits = fits && (i == 0 || (r_view.ticks[i] - r_view.ticks[i - 1]) * pixels >= room);
	}
	return fits;
}

void AxisChart::_update_ticks(AxisView &r_view, const Ref<ChartAxis> &p_axis, real_t p_length, bool p_rounded) const {
	const double min = r_view.min;
	const double max = r_view.max;
	// Labels next to each other need more room than labels below each other.
	const double separation = MAX(theme_cache.grid_separation, 8) * (&r_view == &x_view ? 1.6 : 1.0);
	double round_step = ChartTicks::get_step(max - min, p_length / separation);
	const bool automatic = p_axis->get_tick_step() <= 0.0;
	double step = automatic ? round_step : p_axis->get_tick_step();
	int factor = 0;
	while (true) {
		if (p_rounded) {
			round_step = automatic ? step : MIN(step, round_step); // A huge `tick_step` does not press the data together.
			r_view.min = r_view.auto_min ? ChartTicks::get_multiple_below(min, round_step) * round_step : min;
			r_view.max = r_view.auto_max ? ChartTicks::get_multiple_above(max, round_step) * round_step : max;
		}
		const double distance = step * ChartTicks::get_factor(factor);
		r_view.ticks.clear();
		if (distance / (r_view.max - r_view.min) * p_length >= 1.0) { // Else there are more labels than pixels.
			const double last = ChartTicks::get_multiple_below(r_view.max, distance);
			for (double i = ChartTicks::get_multiple_above(r_view.min, distance); i <= last; i++) {
				r_view.ticks.push_back(i * distance);
			}
			if (_update_labels(r_view, p_axis, p_length)) {
				break;
			}
		}
		if (automatic && step < max - min) {
			step = ChartTicks::get_next_step(step);
		} else {
			factor++;
		}
	}
	r_view.grid_lines = r_view.ticks;
}

void AxisChart::_update_x_ticks(AxisView &r_view, real_t p_length) const {
	_update_ticks(r_view, x_axis, p_length, _is_x_rounded());
}

void AxisChart::_update_layout() const {
	if (!layout_dirty) {
		return;
	}
	layout_dirty = false;

	const DataRange range = _get_data_range();
	has_data = range.has_data;
	const real_t scale = get_theme_default_base_scale();
	const Ref<StyleBox> panel = _get_panel();
	const real_t margin_left = panel.is_valid() ? panel->get_margin(SIDE_LEFT) : 0;
	const real_t margin_right = panel.is_valid() ? panel->get_margin(SIDE_RIGHT) : 0;
	const real_t margin_top = panel.is_valid() ? panel->get_margin(SIDE_TOP) : 0;
	const real_t margin_bottom = panel.is_valid() ? panel->get_margin(SIDE_BOTTOM) : 0;
	const real_t text_height = _get_font().is_valid() ? _get_font()->get_height(_get_font_size()) : 0;
	const bool x_labels = has_data && x_axis->are_labels_visible();
	const bool y_labels = has_data && y_axis->are_labels_visible();

	// From top to bottom. "Near" is the side of the corner in which both axes start.
	const real_t edge = Math::round(y_labels ? text_height * 0.5 : 2 * scale);
	real_t near_side = x_labels ? text_height + Math::round(4 * scale) : edge;
	if (!x_axis->get_title().is_empty()) {
		near_side += text_height;
	}
	const real_t far_side = y_axis->get_title().is_empty() ? edge : text_height + Math::round(6 * scale);
	plot_rect.position.y = margin_top + (_is_top() ? near_side : far_side);
	plot_rect.size.y = MAX(get_size().y - margin_top - margin_bottom - near_side - far_side, 1);
	_update_range(y_view, y_axis, range.min_value, range.max_value);
	if (has_data) {
		_update_ticks(y_view, y_axis, plot_rect.size.y, true);
	} else {
		_update_empty_grid(y_view, plot_rect.size.y);
	}

	// From left to right, with the widths of the labels.
	const real_t near_margin = _is_right() ? margin_right : margin_left;
	const real_t far_margin = _is_right() ? margin_left : margin_right;
	real_t near_room = x_labels ? Math::round(12 * scale) : 0;
	real_t far_room = near_room;
	if (y_labels) {
		near_room = 0;
		for (const real_t width : y_view.label_widths) {
			near_room = MAX(near_room, Math::round(width) + Math::round(8 * scale));
		}
	}
	for (int i = 0; i < 3; i++) { // More room moves the labels again, but only a little.
		const real_t width = MAX(get_size().x - near_margin - far_margin - near_room - far_room, 1);
		plot_rect.position.x = _is_right() ? get_size().x - near_margin - near_room - width : near_margin + near_room;
		plot_rect.size.x = width;
		_update_range(x_view, x_axis, range.min_x, range.max_x);
		if (!has_data) {
			_update_empty_grid(x_view, width);
			break;
		}
		x_view.min -= _get_x_margin();
		x_view.max += _get_x_margin();
		_update_x_ticks(x_view, width);
		if (x_view.label_widths.is_empty()) {
			break;
		}
		// The first and the last label may reach into the margin of the panel, but not out of it.
		const uint32_t last = x_view.ticks.size() - 1;
		const double pixels = width / (x_view.max - x_view.min);
		const real_t near_needed = Math::ceil(x_view.label_widths[0] * 0.5 - (x_view.ticks[0] - x_view.min) * pixels - near_margin);
		const real_t far_needed = Math::ceil(x_view.label_widths[last] * 0.5 - (x_view.max - x_view.ticks[last]) * pixels - far_margin);
		if (near_needed <= near_room && far_needed <= far_room) {
			break;
		}
		near_room = MAX(near_room, near_needed);
		far_room = MAX(far_room, far_needed);
	}
}

const AxisChart::AxisView &AxisChart::_get_x_view() const {
	_update_layout();
	return x_view;
}

const AxisChart::AxisView &AxisChart::_get_y_view() const {
	_update_layout();
	return y_view;
}

Rect2 AxisChart::_get_plot_rect() const {
	_update_layout();
	return plot_rect;
}

bool AxisChart::_has_data() const {
	_update_layout();
	return has_data;
}

String AxisChart::_format_x(double p_x) const {
	return ChartTicks::get_text(x_axis, p_x, _format_number(p_x), atr(x_axis->get_prefix()), atr(x_axis->get_suffix()), x_text_failed);
}

String AxisChart::_format_value(double p_value) const {
	return ChartTicks::get_text(y_axis, p_value, _format_number(p_value), atr(y_axis->get_prefix()), atr(y_axis->get_suffix()), y_text_failed);
}

String AxisChart::_get_accessibility_name() const {
	PackedStringArray texts;
	for (const Ref<ChartAxis> &axis : { x_axis, y_axis }) {
		if (!axis->get_title().is_empty()) {
			texts.push_back(atr(axis->get_title()));
		}
	}
	const String text = Chart::_get_accessibility_name();
	if (!text.is_empty()) {
		texts.push_back(text);
	}
	return String(". ").join(texts);
}

void AxisChart::_draw_grid() {
	const real_t thickness = MAX(Math::round(get_theme_default_base_scale()), 1);
	const real_t shift = Math::floor((thickness - 1) * 0.5);
	const auto draw_vertical = [&](double p_x, const Color &p_color) {
		const real_t x = Math::round(chart_to_local(p_x, y_view.min).x) - shift;
		draw_rect(Rect2(x, plot_rect.position.y, thickness, plot_rect.size.y + thickness), p_color);
	};
	const auto draw_horizontal = [&](double p_value, const Color &p_color) {
		const real_t y = Math::round(chart_to_local(x_view.min, p_value).y) - shift;
		draw_rect(Rect2(plot_rect.position.x, y, plot_rect.size.x + thickness, thickness), p_color);
	};

	if (x_axis->is_grid_visible()) {
		for (const double x : x_view.grid_lines) {
			draw_vertical(x, theme_cache.grid_color);
		}
	}
	if (y_axis->is_grid_visible()) {
		for (const double value : y_view.grid_lines) {
			draw_horizontal(value, theme_cache.grid_color);
		}
	}
	// Over the grid: the two axes and the line at 0.
	if (_is_axis_shown(y_axis)) {
		draw_vertical(x_view.min, theme_cache.axis_color);
		if (has_data && y_view.min < 0.0 && y_view.max > 0.0) {
			draw_horizontal(0.0, theme_cache.axis_color);
		}
	}
	if (_is_axis_shown(x_axis)) {
		draw_horizontal(y_view.min, theme_cache.axis_color);
	}
}

void AxisChart::_draw_labels() {
	const Ref<Font> font = _get_font();
	if (font.is_null()) {
		return;
	}
	const int font_size = _get_font_size();
	const real_t height = font->get_height(font_size);
	const real_t ascent = font->get_ascent(font_size);
	const real_t scale = get_theme_default_base_scale();
	const auto draw_text = [&](const String &p_text, real_t p_left, real_t p_top, const Color &p_color) {
		draw_string(font, Point2(Math::round(p_left), Math::round(p_top + ascent)), p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, p_color);
	};

	const Point2 end = plot_rect.get_end();
	const real_t gap = Math::round(4 * scale);
	for (uint32_t i = 0; i < x_view.labels.size(); i++) {
		const real_t top = _is_top() ? plot_rect.position.y - gap - height : end.y + gap;
		draw_text(x_view.labels[i], chart_to_local(x_view.ticks[i], y_view.min).x - x_view.label_widths[i] * 0.5, top, _get_font_color());
	}
	for (uint32_t i = 0; i < y_view.labels.size(); i++) {
		const real_t left = _is_right() ? end.x + Math::round(8 * scale) : plot_rect.position.x - Math::round(8 * scale) - y_view.label_widths[i];
		draw_text(y_view.labels[i], left, chart_to_local(x_view.min, y_view.ticks[i]).y - height * 0.5, _get_font_color());
	}

	const Ref<StyleBox> panel = _get_panel();
	const auto get_margin = [&](Side p_side) { return panel.is_valid() ? panel->get_margin(p_side) : 0; };
	const auto get_width = [&](const String &p_text) { return font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x; };
	// The title of x stands at the end of its axis, the one of y beyond the end of its own.
	if (!x_axis->get_title().is_empty()) {
		const String title = atr(x_axis->get_title());
		const real_t top = _is_top() ? get_margin(SIDE_TOP) : get_size().y - get_margin(SIDE_BOTTOM) - height;
		draw_text(title, _is_right() ? plot_rect.position.x : end.x - get_width(title), top, theme_cache.title_color);
	}
	if (!y_axis->get_title().is_empty()) {
		const String title = atr(y_axis->get_title());
		const real_t left = _is_right() ? get_size().x - get_margin(SIDE_RIGHT) - get_width(title) : get_margin(SIDE_LEFT);
		draw_text(title, left, _is_top() ? get_size().y - get_margin(SIDE_BOTTOM) - height : get_margin(SIDE_TOP), theme_cache.title_color);
	}
}

void AxisChart::_draw_chart() {
	_update_layout();
	_draw_grid();
	_draw_labels();
	_draw_data();
}

void AxisChart::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED:
		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_TRANSLATION_CHANGED: {
			layout_dirty = true;
		} break;
	}
}

PackedStringArray AxisChart::get_configuration_warnings() const {
	PackedStringArray warnings = Chart::get_configuration_warnings();
	const auto check = [&](const String &p_name, const Ref<ChartAxis> &p_axis) {
		if (_is_range_wrong(p_axis)) {
			warnings.push_back(vformat(RTR("%s: min_value (%s) is not below max_value (%s). The chart uses the automatic range."), p_name, _format_number(p_axis->get_min_value()), _format_number(p_axis->get_max_value())));
		}
	};
	check("x_axis", x_axis);
	check("y_axis", y_axis);
	return warnings;
}

void AxisChart::set_x_axis(const Ref<ChartAxis> &p_x_axis) {
	ERR_MAIN_THREAD_GUARD;
	_change_axis(x_axis, p_x_axis);
}

void AxisChart::set_y_axis(const Ref<ChartAxis> &p_y_axis) {
	ERR_MAIN_THREAD_GUARD;
	_change_axis(y_axis, p_y_axis);
}

void AxisChart::set_coordinate_anchor(Corner p_coordinate_anchor) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX_MSG(int(p_coordinate_anchor), 4, "The coordinate_anchor must be one of the four values of Corner.");
	if (coordinate_anchor == p_coordinate_anchor) {
		return;
	}
	coordinate_anchor = p_coordinate_anchor;
	layout_dirty = true;
	queue_redraw();
}

Vector2 AxisChart::chart_to_local(double p_x, double p_value) const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	ERR_FAIL_COND_V_MSG(!Math::is_finite(p_x) || !Math::is_finite(p_value), Vector2(), "The x and the value must be finite numbers.");
	_update_layout();
	const double limit = 1e9; // Far outside, but still a number for the renderer.
	const double x = CLAMP((p_x - x_view.min) / (x_view.max - x_view.min) * plot_rect.size.x, -limit, limit);
	const double y = CLAMP((p_value - y_view.min) / (y_view.max - y_view.min) * plot_rect.size.y, -limit, limit);
	return Vector2(_is_right() ? plot_rect.get_end().x - x : plot_rect.position.x + x, _is_top() ? plot_rect.position.y + y : plot_rect.get_end().y - y);
}

double AxisChart::local_to_x(const Vector2 &p_position) const {
	ERR_READ_THREAD_GUARD_V(0.0);
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), 0.0, "The position must be finite.");
	_update_layout();
	const double distance = _is_right() ? plot_rect.get_end().x - p_position.x : p_position.x - plot_rect.position.x;
	return x_view.min + distance / plot_rect.size.x * (x_view.max - x_view.min);
}

double AxisChart::local_to_value(const Vector2 &p_position) const {
	ERR_READ_THREAD_GUARD_V(0.0);
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), 0.0, "The position must be finite.");
	_update_layout();
	const double distance = _is_top() ? p_position.y - plot_rect.position.y : plot_rect.get_end().y - p_position.y;
	return y_view.min + distance / plot_rect.size.y * (y_view.max - y_view.min);
}

void AxisChart::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_x_axis", "x_axis"), &AxisChart::set_x_axis);
	ClassDB::bind_method(D_METHOD("get_x_axis"), &AxisChart::get_x_axis);
	ClassDB::bind_method(D_METHOD("set_y_axis", "y_axis"), &AxisChart::set_y_axis);
	ClassDB::bind_method(D_METHOD("get_y_axis"), &AxisChart::get_y_axis);
	ClassDB::bind_method(D_METHOD("set_coordinate_anchor", "coordinate_anchor"), &AxisChart::set_coordinate_anchor);
	ClassDB::bind_method(D_METHOD("get_coordinate_anchor"), &AxisChart::get_coordinate_anchor);
	ClassDB::bind_method(D_METHOD("chart_to_local", "x", "value"), &AxisChart::chart_to_local);
	ClassDB::bind_method(D_METHOD("local_to_x", "position"), &AxisChart::local_to_x);
	ClassDB::bind_method(D_METHOD("local_to_value", "position"), &AxisChart::local_to_value);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "x_axis", PROPERTY_HINT_RESOURCE_TYPE, ChartAxis::get_class_static()), "set_x_axis", "get_x_axis");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "y_axis", PROPERTY_HINT_RESOURCE_TYPE, ChartAxis::get_class_static()), "set_y_axis", "get_y_axis");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "coordinate_anchor", PROPERTY_HINT_ENUM, "Top Left,Top Right,Bottom Right,Bottom Left"), "set_coordinate_anchor", "get_coordinate_anchor");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AxisChart, grid_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AxisChart, axis_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AxisChart, title_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, AxisChart, grid_separation);
}

AxisChart::AxisChart() {
	set_x_axis(Ref<ChartAxis>());
	set_y_axis(Ref<ChartAxis>());
}
