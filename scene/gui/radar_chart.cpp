/**************************************************************************/
/*  radar_chart.cpp                                                       */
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

#include "radar_chart.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/chart_ticks.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

void RadarChart::_data_changed() {
	view_dirty = true;
	Chart::_data_changed();
}

void RadarChart::_axis_changed() {
	text_failed = false; // The function of the labels may be a new one.
	_data_changed();
}

Vector2 RadarChart::_get_direction(int p_axis) const {
	const double angle = Math::TAU * p_axis / view.axis_count;
	return Vector2(Math::sin(angle), -Math::cos(angle));
}

Point2 RadarChart::_get_place(int p_axis, double p_value) const {
	const double limit = 1e9; // Far outside, but still a number for the renderer.
	const double distance = (p_value - view.min) / (view.max - view.min) * view.radius;
	return view.center + _get_direction(p_axis) * CLAMP(distance, -limit, limit);
}

String RadarChart::_get_axis_name(int p_axis) const {
	const String name = p_axis < axis_titles.size() ? atr(axis_titles[p_axis]) : String();
	return name.is_empty() ? itos(p_axis) : name;
}

String RadarChart::_format_value(double p_value) const {
	return ChartTicks::get_text(value_axis, p_value, _format_number(p_value), atr(value_axis->get_prefix()), atr(value_axis->get_suffix()), text_failed);
}

// The circle gets what the names leave on each side.
void RadarChart::_update_circle() const {
	const Size2 half = get_size() * 0.5;
	const real_t scale = get_theme_default_base_scale();
	const Ref<StyleBox> panel = _get_panel();
	const auto get_margin = [&](Side p_side) { return panel.is_valid() ? panel->get_margin(p_side) : 0; };
	const Vector2 room = half - Vector2(MAX(get_margin(SIDE_LEFT), get_margin(SIDE_RIGHT)), MAX(get_margin(SIDE_TOP), get_margin(SIDE_BOTTOM)));
	const Ref<Font> font = _get_font();
	const real_t height = font.is_valid() ? font->get_height(_get_font_size()) : 0;
	const real_t gap = 8 * scale; // Between the end of an axis and a name beside it.
	const auto is_beside = [](const Vector2 &p_direction) { return Math::abs(p_direction.x) >= 0.2; }; // Else above or below, in the middle.

	real_t radius = MIN(room.x, room.y) - 6 * scale;
	real_t lowest = 0;
	view.names.clear();
	view.names.resize(view.axis_count);
	for (int i = 0; i < view.axis_count; i++) {
		const Vector2 direction = _get_direction(i);
		lowest = MAX(lowest, direction.y);
		AxisName &name = view.names[i];
		name.text = i < axis_titles.size() && font.is_valid() ? atr(axis_titles[i]) : String();
		if (name.text.is_empty()) {
			continue;
		}
		name.rect.size = Size2(font->get_string_size(name.text, HORIZONTAL_ALIGNMENT_LEFT, -1, _get_font_size()).x, height);
		radius = MIN(radius, room.y - height - 6 * scale);
		if (is_beside(direction)) {
			radius = MIN(radius, (room.x - name.rect.size.x) / Math::abs(direction.x) - gap);
		}
	}
	// A very long name does not press the circle together. Its end is cut off instead.
	view.radius = MAX(MAX(radius, MIN(room.x, room.y) * 0.4), 1);
	view.center = half + Vector2(0, Math::round((1 - lowest) * view.radius * 0.5)); // An odd number of axes needs less room below.

	for (int i = 0; i < view.axis_count; i++) {
		AxisName &name = view.names[i];
		if (name.text.is_empty()) {
			continue;
		}
		const Vector2 direction = _get_direction(i);
		const real_t x = view.center.x + direction.x * (view.radius + gap);
		const real_t width = name.rect.size.x;
		real_t left = x;
		if (!is_beside(direction)) {
			left -= width * 0.5;
		} else if (direction.x < 0) {
			left -= width;
		}
		const real_t shown_left = MAX(left, half.x - room.x);
		const real_t shown_width = MIN(left + width, half.x + room.x) - shown_left;
		name.trimmed = shown_width < width - 0.5;
		if (name.trimmed && shown_width < 1) {
			name.text = String();
			continue;
		}
		const real_t y = view.center.y + direction.y * (view.radius + 5 * scale + height * 0.5) - height * 0.5;
		name.rect = Rect2(Point2(shown_left, y).round(), Size2(name.trimmed ? shown_width : width, height));
	}
}

void RadarChart::_update_labels() const {
	view.labels.clear();
	view.label_widths.clear();
	const Ref<Font> font = _get_font();
	if (!value_axis->are_labels_visible() || font.is_null()) {
		return;
	}
	for (const double ring : view.rings) {
		const String text = _format_value(ring);
		view.labels.push_back(text);
		view.label_widths.push_back(font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, _get_label_font_size()).x);
	}
}

bool RadarChart::_do_labels_fit() const {
	if (view.rings.size() < 2) {
		return true;
	}
	// Digits do not need the whole height of a line.
	const real_t room = view.labels.is_empty() ? 8 * get_theme_default_base_scale() : _get_font()->get_height(_get_label_font_size()) * 0.9;
	return (view.rings[1] - view.rings[0]) / (view.max - view.min) * view.radius >= room;
}

// The range, and a ring with a number at each round step. The same rules as for the y axis of an AxisChart.
void RadarChart::_update_rings(double p_lowest, double p_highest) const {
	const double limit = 1e300; // The length of the range must be a finite number too.
	const bool wrong = _is_range_wrong();
	const bool auto_min = value_axis->is_auto_min() || wrong;
	const bool auto_max = value_axis->is_auto_max() || wrong;
	double min = CLAMP(auto_min ? p_lowest : value_axis->get_min_value(), -limit, limit);
	double max = CLAMP(auto_max ? p_highest : value_axis->get_max_value(), -limit, limit);
	if (max - min < ChartTicks::MIN_RANGE) { // All data is beyond the fixed end.
		const double end = auto_min ? max : min;
		const double room = MAX(Math::abs(end) * 0.1, 1.0);
		min = auto_min ? end - room : end;
		max = auto_max || !auto_min ? end + room : end; // Two fixed ends can be equal, too.
	}
	view.min = min;
	view.max = max;
	view.rings.clear();
	view.labels.clear();
	view.label_widths.clear();

	const double count = view.radius / MAX(theme_cache.grid_separation, 8);
	if (!view.has_data) {
		const int ring_count = MAX(int(count), 1);
		for (int i = 1; i <= ring_count; i++) {
			view.rings.push_back(Math::lerp(min, max, double(i) / ring_count));
		}
		return;
	}

	double round_step = ChartTicks::get_step(max - min, count);
	const bool automatic = value_axis->get_tick_step() <= 0.0;
	double step = automatic ? round_step : value_axis->get_tick_step();
	int factor = 0;
	for (int tries = 0; tries < ChartTicks::MAX_TRIES; tries++) {
		round_step = automatic ? step : MIN(step, round_step); // A huge `tick_step` does not press the data together.
		view.min = auto_min ? ChartTicks::get_multiple_below(min, round_step) * round_step : min;
		view.max = auto_max ? ChartTicks::get_multiple_above(max, round_step) * round_step : max;
		view.labels.clear();
		view.label_widths.clear();
		if (ChartTicks::get_ticks(view.min, view.max, step * ChartTicks::get_factor(factor), view.radius, view.rings)) {
			_update_labels();
			if (_do_labels_fit()) {
				break;
			}
		}
		if (automatic && step < max - min) {
			step = ChartTicks::get_next_step(step);
		} else {
			factor++;
		}
	}
}

const RadarChart::View &RadarChart::_get_view() const {
	if (!view_dirty) {
		return view;
	}
	view_dirty = false;
	view.axis_count = axis_titles.size();
	view.has_data = false;
	double lowest = 0.0; // Always in an automatic range.
	double highest = 0.0;
	for (const Ref<ChartSeries> &entry : _get_series_list()) {
		if (entry.is_null()) {
			continue;
		}
		const PackedFloat64Array values = entry->get_values();
		view.axis_count = MAX(view.axis_count, int(values.size()));
		for (const double value : values) {
			if (Math::is_finite(value)) {
				view.has_data = true;
				lowest = MIN(lowest, value);
				highest = MAX(highest, value);
			}
		}
	}
	if (highest - lowest < ChartTicks::MIN_RANGE) { // Only zeros, or no data.
		highest = 1.0;
	}
	_update_circle();
	_update_rings(lowest, highest);
	return view;
}

RadarChart::Lines RadarChart::_get_lines(int p_series) const {
	_get_view();
	Lines lines;
	const PackedFloat64Array values = _get_series_list()[p_series]->get_values();
	const auto has_value = [&](int p_axis) { return p_axis < values.size() && Math::is_finite(values[p_axis]); };
	const bool closed = view.axis_count >= 3; // Two axes have one line, not one there and one back.
	int first = 0;
	while (closed && first < view.axis_count && has_value(first)) {
		first++;
	}
	const bool whole = closed && first == view.axis_count;
	Vector<Point2> line;
	for (int i = 0; i < view.axis_count; i++) { // From a gap on, so the line over the first axis stays in one piece.
		const int axis = (first + i) % view.axis_count;
		if (has_value(axis)) {
			line.push_back(_get_shown_place(axis, values[axis]));
		} else if (!line.is_empty()) {
			lines.push_back(line);
			line.clear();
		}
	}
	if (whole) {
		line.push_back(line[0]);
	}
	if (!line.is_empty()) {
		lines.push_back(line);
	}
	return lines;
}

Vector<Point2> RadarChart::_get_area(const Lines &p_lines) const {
	Vector<Point2> triangles;
	if (!filled || _get_view().axis_count < 3) {
		return triangles;
	}
	for (const Vector<Point2> &line : p_lines) {
		for (int i = 1; i < line.size(); i++) {
			triangles.push_back(view.center);
			triangles.push_back(line[i - 1]);
			triangles.push_back(line[i]);
		}
	}
	return triangles;
}

void RadarChart::_draw_grid() {
	const real_t thickness = MAX(Math::round(get_theme_default_base_scale()), 1);
	if (value_axis->is_grid_visible() && view.axis_count >= 3) {
		for (const double ring : view.rings) {
			if (ring <= view.min) {
				continue;
			}
			Vector<Point2> corners;
			for (int i = 0; i <= view.axis_count; i++) {
				corners.push_back(_get_place(i % view.axis_count, ring));
			}
			draw_polyline(corners, theme_cache.grid_color, thickness, true);
		}
	}
	if (value_axis->is_grid_visible() || value_axis->are_labels_visible()) { // As in an AxisChart.
		const Color color = Color(1, 1, 1, 0.7) * theme_cache.axis_color; // Weaker, as in the MOCKUP: the axes cross the shapes.
		for (int i = 0; i < view.axis_count; i++) {
			draw_line(view.center, _get_place(i, view.max), color, thickness, true);
		}
	}
}

void RadarChart::_draw_texts() {
	const Ref<Font> font = _get_font();
	if (font.is_null()) {
		return;
	}
	const real_t scale = get_theme_default_base_scale();
	const int label_size = _get_label_font_size();
	const real_t label_height = font->get_height(label_size);
	const real_t label_ascent = font->get_ascent(label_size);
	const Ref<StyleBoxFlat> panel = _get_panel();
	for (uint32_t i = 0; i < view.labels.size(); i++) {
		const Point2 end = _get_place(0, view.rings[i]) + Vector2(-6 * scale, -label_height * 0.5 + label_ascent);
		const Point2 place = Point2(end.x - view.label_widths[i], end.y).round();
		if (panel.is_valid()) { // Lines and areas go on behind the numbers.
			draw_string_outline(font, place, view.labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, label_size, Math::round(3 * scale), panel->get_bg_color());
		}
		draw_string(font, place, view.labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, label_size, _get_font_color());
	}
	for (const AxisName &name : view.names) {
		if (!name.text.is_empty()) {
			const Point2 place = name.rect.position + Vector2(0, Math::round(font->get_ascent(_get_font_size())));
			draw_string(font, place, name.text, HORIZONTAL_ALIGNMENT_LEFT, name.trimmed ? name.rect.size.x : -1, _get_font_size(), theme_cache.title_color);
		}
	}
}

void RadarChart::_draw_chart() {
	_get_view();
	if (view.axis_count == 0 || (!view.has_data && axis_titles.is_empty())) {
		return;
	}
	_draw_grid();

	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	LocalVector<Lines> shapes;
	shapes.resize(list.size());
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		shapes[i] = _get_lines(i);
		const Vector<Point2> area = _get_area(shapes[i]);
		if (!area.is_empty()) {
			Color color = _get_color(i);
			color.a *= CLAMP(theme_cache.fill_opacity, 0, 100) * 0.01;
			RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), Vector<int>(), area, { color });
		}
	}
	// Over all areas.
	const int line_width = _get_line_width();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		const Color color = _get_color(i);
		const ChartSeries::Marker marker = _get_marker(i);
		for (const Vector<Point2> &line : shapes[i]) {
			Vector<Point2> places; // Without those at the same place, such as several values in the center.
			for (const Point2 &place : line) {
				if (places.is_empty() || !places[places.size() - 1].is_equal_approx(place)) {
					places.push_back(place);
				}
			}
			if (places.size() > 1) {
				draw_polyline(places, color, line_width, true);
			} else if (marker == ChartSeries::MARKER_NONE) {
				_draw_marker(this, places[0], ChartSeries::MARKER_CIRCLE, line_width * 3, color);
			}
		}
		for (const Vector<Point2> &line : shapes[i]) {
			const int count = line.size() > 1 && line[0] == line[line.size() - 1] ? line.size() - 1 : line.size(); // A whole shape ends where it starts.
			for (int j = 0; j < count; j++) {
				_draw_marker(this, line[j], marker, _get_marker_size(), color);
			}
		}
	}
	_draw_texts();

	const Hit &hit = _get_hovered();
	if (hit.is_valid()) {
		const real_t scale = get_theme_default_base_scale();
		const Point2 place = _get_shown_place(hit.point, list[hit.series]->get_values()[hit.point]);
		draw_circle(place, _get_marker_size() * 0.5 + 3 * scale, theme_cache.title_color, false, 2 * scale, true);
	}
}

// The nearest point, as far away as in a LineChart.
Chart::Hit RadarChart::_find_point(const Point2 &p_position) const {
	_get_view();
	Hit nearest;
	const real_t reach = Math::round(24 * get_theme_default_base_scale());
	real_t nearest_distance = reach * reach;
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		const PackedFloat64Array values = list[i]->get_values();
		for (int j = 0; j < values.size(); j++) {
			if (!Math::is_finite(values[j])) {
				continue;
			}
			const real_t distance = _get_shown_place(j, values[j]).distance_squared_to(p_position);
			if (distance <= nearest_distance) { // At the same place, the last one is on top.
				nearest_distance = distance;
				nearest.series = i;
				nearest.point = j;
			}
		}
	}
	return nearest;
}

String RadarChart::_get_point_text(const Hit &p_hit) const {
	return _format_point(p_hit, _get_axis_name(p_hit.point));
}

// Each value with the name of its axis, as in the tooltip.
String RadarChart::_get_series_text(int p_series) const {
	const Ref<ChartSeries> &entry = _get_series_list()[p_series];
	const PackedFloat64Array values = entry->get_values();
	PackedStringArray texts;
	for (int i = 0; i < values.size(); i++) {
		if (Math::is_finite(values[i])) {
			texts.push_back(vformat("%s (%s)", _format_value(values[i]), _get_axis_name(i)));
		}
	}
	const String title = atr(entry->get_title());
	if (texts.is_empty()) {
		return vformat(atr(ETR("%s: no data")), title);
	}
	const String text = String(", ").join(texts);
	return title.is_empty() ? text : title + ": " + text;
}

void RadarChart::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED:
		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_TRANSLATION_CHANGED: {
			view_dirty = true;
		} break;
	}
}

PackedStringArray RadarChart::get_configuration_warnings() const {
	PackedStringArray warnings = Chart::get_configuration_warnings();
	const int axis_count = _get_view().axis_count;
	if (axis_count < 3) {
		warnings.push_back(vformat(RTR("A RadarChart needs at least 3 axes, this one has %d."), axis_count));
	}
	if (_is_range_wrong()) {
		warnings.push_back(vformat(RTR("%s: min_value (%s) is not below max_value (%s). The chart uses the automatic range."), "value_axis", _format_number(value_axis->get_min_value()), _format_number(value_axis->get_max_value())));
	}
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_valid() && list[i]->get_curve().is_valid()) {
			warnings.push_back(vformat(RTR("Series %d shows a Curve. A %s draws its points instead."), i, get_class_static()));
		}
	}
	return warnings;
}

void RadarChart::set_axis_titles(const PackedStringArray &p_axis_titles) {
	ERR_MAIN_THREAD_GUARD;
	if (axis_titles != p_axis_titles) {
		axis_titles = p_axis_titles;
		_data_changed();
	}
}

void RadarChart::set_value_axis(const Ref<ChartAxis> &p_value_axis) {
	ERR_MAIN_THREAD_GUARD;
	if (value_axis.is_valid() && value_axis == p_value_axis) {
		return;
	}
	const Callable changed = callable_mp(this, &RadarChart::_axis_changed);
	if (value_axis.is_valid()) {
		value_axis->disconnect_changed(changed);
	}
	value_axis = p_value_axis;
	if (value_axis.is_null()) {
		value_axis.instantiate();
	}
	value_axis->connect_changed(changed);
	_axis_changed();
}

void RadarChart::set_filled(bool p_filled) {
	ERR_MAIN_THREAD_GUARD;
	if (filled != p_filled) {
		filled = p_filled;
		queue_redraw();
	}
}

Vector2 RadarChart::chart_to_local(int p_axis, double p_value) const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	const int axis_count = _get_view().axis_count;
	ERR_FAIL_COND_V_MSG(p_axis < 0 || p_axis >= axis_count, Vector2(), vformat("The axis %d does not exist, the chart has %d.", p_axis, axis_count));
	ERR_FAIL_COND_V_MSG(!Math::is_finite(p_value), Vector2(), "The value must be a finite number.");
	return _get_place(p_axis, p_value);
}

void RadarChart::_bind_methods() {
	// The constructor makes the axis: without this, ClassDB would take it as the default value.
	ADD_PROPERTY_DEFAULT("value_axis", Ref<ChartAxis>());

	ClassDB::bind_method(D_METHOD("set_axis_titles", "axis_titles"), &RadarChart::set_axis_titles);
	ClassDB::bind_method(D_METHOD("get_axis_titles"), &RadarChart::get_axis_titles);
	ClassDB::bind_method(D_METHOD("set_value_axis", "value_axis"), &RadarChart::set_value_axis);
	ClassDB::bind_method(D_METHOD("get_value_axis"), &RadarChart::get_value_axis);
	ClassDB::bind_method(D_METHOD("set_filled", "filled"), &RadarChart::set_filled);
	ClassDB::bind_method(D_METHOD("is_filled"), &RadarChart::is_filled);
	ClassDB::bind_method(D_METHOD("chart_to_local", "axis", "value"), &RadarChart::chart_to_local);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "axis_titles"), "set_axis_titles", "get_axis_titles");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "value_axis", PROPERTY_HINT_RESOURCE_TYPE, ChartAxis::get_class_static()), "set_value_axis", "get_value_axis");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "filled"), "set_filled", "is_filled");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, RadarChart, grid_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, RadarChart, axis_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, RadarChart, title_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, RadarChart, grid_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, RadarChart, fill_opacity);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, RadarChart, line_width);
}

RadarChart::RadarChart() {
	set_value_axis(Ref<ChartAxis>());
}
