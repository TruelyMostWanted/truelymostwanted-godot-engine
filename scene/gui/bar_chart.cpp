/**************************************************************************/
/*  bar_chart.cpp                                                         */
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

#include "bar_chart.h"

#include "core/object/class_db.h"
#include "scene/gui/chart_ticks.h"
#include "scene/theme/theme_db.h"

bool BarChart::Grid::operator==(const Grid &p_other) const {
	return plot == p_other.plot && start == p_other.start && min_x == p_other.min_x && max_x == p_other.max_x && min_value == p_other.min_value && max_value == p_other.max_value;
}

void BarChart::Stacks::add(int p_place, double p_value, double &r_from, double &r_to) {
	const double limit = 1e300; // The sum must stay a finite number.
	double &sum = p_value < 0.0 ? below[p_place] : above[p_place];
	r_from = sum;
	sum = CLAMP(sum + p_value, -limit, limit);
	r_to = sum;
}

// The last place that is not after x.
int BarChart::_get_place(double p_x) const {
	int from = 0;
	int to = int(places.size()) - 1;
	while (from < to) {
		const int middle = (from + to + 1) / 2;
		if (places[middle] <= p_x) {
			from = middle;
		} else {
			to = middle - 1;
		}
	}
	return from;
}

void BarChart::_update_places() const {
	if (!places_dirty) {
		return;
	}
	places_dirty = false;
	data_range = AxisChart::_get_data_range();
	places.clear();
	place_size = 1.0;
	if (!data_range.has_data) {
		return;
	}

	LocalVector<double> all;
	for (const Ref<ChartSeries> &entry : _get_series_list()) {
		if (entry.is_null()) {
			continue;
		}
		for (const int i : entry->get_sorted_points()) {
			const double x = entry->get_point_x(i);
			if (x >= data_range.min_x && x <= data_range.max_x) { // A series without any value has no room.
				all.push_back(x);
			}
		}
	}
	all.sort();
	const double tolerance = (data_range.max_x - data_range.min_x) * 1e-9; // 0.1 + 0.2 and 0.3 are one place.
	for (const double x : all) {
		if (places.is_empty() || x - places[places.size() - 1] > tolerance) {
			places.push_back(x);
		}
	}
	if (places.size() == 1) {
		place_size = MAX(1.0, Math::abs(places[0]) * 1e-9); // Never too small to move x.
	} else {
		place_size = Math::INF;
		for (uint32_t i = 1; i < places.size(); i++) {
			place_size = MIN(place_size, places[i] - places[i - 1]);
		}
	}

	if (stacked) {
		Stacks stacks;
		stacks.above.resize_initialized(places.size());
		stacks.below.resize_initialized(places.size());
		for (const Ref<ChartSeries> &entry : _get_series_list()) {
			if (entry.is_null()) {
				continue;
			}
			const PackedFloat64Array values = entry->get_values();
			for (const int i : entry->get_sorted_points()) {
				if (Math::is_finite(values[i])) {
					double from = 0.0;
					double to = 0.0;
					stacks.add(_get_place(entry->get_point_x(i)), values[i], from, to);
					data_range.min_value = MIN(data_range.min_value, to);
					data_range.max_value = MAX(data_range.max_value, to);
				}
			}
		}
	}
	data_range.min_value = MIN(data_range.min_value, 0.0);
	data_range.max_value = MAX(data_range.max_value, 0.0);
}

AxisChart::DataRange BarChart::_get_data_range() const {
	_update_places();
	return data_range;
}

double BarChart::_get_x_margin() const {
	_update_places();
	return place_size * 0.5;
}

void BarChart::_update_x_ticks(AxisView &r_view, real_t p_length) const {
	_update_places();
	if (places.size() == 1 && r_view.auto_min && r_view.auto_max) { // The base makes room around a single x. Here it is one place.
		r_view.min = places[0] - place_size * 0.5;
		r_view.max = places[0] + place_size * 0.5;
	}
	if (get_x_axis()->get_tick_step() > 0.0) {
		AxisChart::_update_x_ticks(r_view, p_length);
		return;
	}

	LocalVector<double> shown;
	for (const double x : places) {
		if (x >= r_view.min && x <= r_view.max) {
			shown.push_back(x);
		}
	}
	int64_t factor = 1;
	for (int i = 0;; i++) {
		factor = ChartTicks::get_factor(i);
		if (shown.size() > factor * p_length) { // More labels than pixels.
			continue;
		}
		r_view.ticks.clear();
		for (int64_t j = 0; j < shown.size(); j += factor) {
			r_view.ticks.push_back(shown[j]);
		}
		if (_update_labels(r_view, get_x_axis(), p_length)) {
			break;
		}
	}
	r_view.grid_lines.clear();
	for (uint32_t i = 0; factor == 1 && i + 1 < shown.size(); i++) {
		r_view.grid_lines.push_back(shown[i] + place_size * 0.5);
	}
}

const LocalVector<LocalVector<BarChart::Bar>> &BarChart::_get_bars() const {
	const AxisView &horizontal = _get_x_view();
	const AxisView &vertical = _get_y_view();
	Grid grid;
	grid.plot = _get_plot_rect();
	grid.start = chart_to_local(horizontal.min, vertical.min);
	grid.min_x = horizontal.min;
	grid.max_x = horizontal.max;
	grid.min_value = vertical.min;
	grid.max_value = vertical.max;
	if (!bars_dirty && grid == bars_grid) {
		return bars;
	}
	bars_dirty = false;
	bars_grid = grid;

	// First the gaps get smaller, then the bars. If there is no room for one pixel each, they overlap.
	const int column_count = stacked ? 1 : MAX(_get_series_count(), 1);
	const real_t place_width = place_size / (grid.max_x - grid.min_x) * grid.plot.size.x;
	const real_t group_width = MAX(place_width - MIN(real_t(MAX(theme_cache.group_separation, 0)), place_width * 0.4), 1);
	const real_t gap = MIN(real_t(MAX(theme_cache.bar_separation, 0)), group_width / column_count * 0.4);
	bar_width = MAX((group_width - gap * (column_count - 1)) / column_count, 1);
	if (theme_cache.bar_max_width > 0) {
		bar_width = MIN(bar_width, theme_cache.bar_max_width);
	}
	const real_t step = column_count > 1 ? MIN(bar_width + gap, (group_width - bar_width) / (column_count - 1)) : 0;
	const real_t direction = grid.start.x > grid.plot.get_center().x ? -1 : 1; // The bars of a place follow the x axis.

	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	Stacks stacks;
	stacks.above.resize_initialized(places.size());
	stacks.below.resize_initialized(places.size());
	bars.clear();
	bars.resize(list.size());
	int column = 0;
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		const real_t shift = (column - (column_count - 1) * 0.5) * step * direction - bar_width * 0.5;
		column += stacked ? 0 : 1;
		const PackedFloat64Array values = list[i]->get_values();
		bars[i].resize(values.size());
		for (const int j : list[i]->get_sorted_points()) {
			if (!Math::is_finite(values[j])) {
				continue;
			}
			const int place = _get_place(list[i]->get_point_x(j));
			double from = 0.0;
			double to = values[j];
			if (stacked) {
				stacks.add(place, values[j], from, to);
			}
			Bar &bar = bars[i][j];
			bar.visible = true;
			bar.left = chart_to_local(places[place], 0.0).x + shift;
			bar.start = chart_to_local(places[place], from).y;
			bar.end = chart_to_local(places[place], to).y;
			if (from != 0.0) { // The gap to the part below it. One pixel is left.
				const real_t room = MIN(real_t(MAX(theme_cache.bar_separation, 0)), MAX(Math::abs(bar.end - bar.start) - 1, 0));
				bar.start += bar.end < bar.start ? -room : room;
			}
		}
	}
	return bars;
}

void BarChart::_data_changed() {
	places_dirty = true;
	bars_dirty = true;
	AxisChart::_data_changed();
}

void BarChart::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		bars_dirty = true; // The gaps may have another size.
	}
}

Rect2 BarChart::_get_rect(const Bar &p_bar) const {
	return Rect2(p_bar.left, MIN(p_bar.start, p_bar.end), bar_width, Math::abs(p_bar.end - p_bar.start));
}

// What the grid leaves of a bar. Without a size if nothing can be seen.
Rect2 BarChart::_get_visible_rect(const Bar &p_bar) const {
	const Rect2 plot = _get_plot_rect();
	const real_t left = MAX(p_bar.left, plot.position.x);
	const real_t right = MIN(p_bar.left + bar_width, plot.get_end().x);
	const real_t top = MAX(MIN(p_bar.start, p_bar.end), plot.position.y);
	const real_t bottom = MIN(MAX(p_bar.start, p_bar.end), plot.get_end().y);
	return p_bar.visible && left < right && top < bottom ? Rect2(left, top, right - left, bottom - top) : Rect2();
}

bool BarChart::_get_marker_place(const Bar &p_bar, Point2 &r_place) const {
	const Rect2 rect = _get_visible_rect(p_bar);
	const real_t scale = get_theme_default_base_scale();
	const real_t marker_size = _get_marker_size();
	if (rect.size.x < marker_size + 4 * scale || rect.size.y < marker_size + 8 * scale) {
		return false;
	}
	const real_t distance = marker_size * 0.5 + 5 * scale;
	r_place.x = rect.get_center().x;
	r_place.y = p_bar.end < p_bar.start ? rect.position.y + distance : rect.get_end().y - distance;
	return true;
}

void BarChart::_draw_bars(int p_series) {
	const Color color = _get_color(p_series);
	Rect2 column;
	const auto finish = [&]() {
		if (column.has_area()) {
			draw_rect(column, color);
		}
	};
	const LocalVector<Bar> &list = _get_bars()[p_series];
	for (const int i : _get_series_list()[p_series]->get_sorted_points()) {
		const Rect2 rect = _get_visible_rect(list[i]);
		if (!rect.has_area()) {
			continue;
		}
		// Very many bars: those in the same column of pixels are one.
		if (column.has_area() && Math::floor(column.position.x) == Math::floor(rect.position.x)) {
			column = column.merge(rect);
		} else {
			finish();
			column = rect;
		}
	}
	finish();
}

// The bars may cover the line at 0 and both axes, so these are drawn again.
void BarChart::_draw_lines() {
	const Rect2 plot = _get_plot_rect();
	const AxisView &vertical = _get_y_view();
	const Color color = get_theme_color(SNAME("axis_color"));
	const real_t thickness = MAX(Math::round(get_theme_default_base_scale()), 1);
	const real_t shift = Math::floor((thickness - 1) * 0.5);
	const auto draw_level = [&](double p_value) {
		const real_t y = Math::round(chart_to_local(_get_x_view().min, p_value).y) - shift;
		draw_rect(Rect2(plot.position.x, y, plot.size.x + thickness, thickness), color);
	};
	if (get_y_axis()->is_grid_visible() || get_y_axis()->are_labels_visible()) {
		const real_t x = Math::round(chart_to_local(_get_x_view().min, vertical.min).x) - shift;
		draw_rect(Rect2(x, plot.position.y, thickness, plot.size.y + thickness), color);
		if (vertical.min < 0.0 && vertical.max >= 0.0) {
			draw_level(0.0);
		}
	}
	if (get_x_axis()->is_grid_visible() || get_x_axis()->are_labels_visible()) {
		draw_level(vertical.min);
	}
}

void BarChart::_draw_markers(int p_series) {
	const ChartSeries::Marker marker = _get_marker(p_series);
	if (marker == ChartSeries::MARKER_NONE) {
		return;
	}
	for (const Bar &bar : _get_bars()[p_series]) {
		Point2 place;
		if (_get_marker_place(bar, place)) {
			_draw_marker(this, place, marker, _get_marker_size(), theme_cache.marker_color);
		}
	}
}

void BarChart::_draw_data() {
	if (!_has_data()) {
		return;
	}
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_valid()) {
			_draw_bars(i);
		}
	}
	_draw_lines();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_valid()) {
			_draw_markers(i);
		}
	}
}

// The whole height above and below a bar counts. In a stack, it is the nearest part.
Chart::Hit BarChart::_find_point(const Point2 &p_position) const {
	Hit nearest;
	const Rect2 plot = _get_plot_rect();
	if (!_has_data() || !plot.has_point(p_position)) {
		return nearest;
	}
	const LocalVector<LocalVector<Bar>> &list = _get_bars();
	const real_t reach = bar_width * 0.5 + MAX(get_theme_default_base_scale(), 1); // The small gaps between bars belong to them.
	real_t nearest_x = reach;
	real_t nearest_y = Math::INF;
	for (uint32_t i = 0; i < list.size(); i++) {
		for (uint32_t j = 0; j < list[i].size(); j++) {
			const Bar &bar = list[i][j];
			const real_t x = Math::abs(bar.left + bar_width * 0.5 - p_position.x);
			if (!bar.visible || x > nearest_x) {
				continue;
			}
			const real_t top = MIN(bar.start, bar.end);
			const real_t bottom = MAX(bar.start, bar.end);
			if (bottom < plot.position.y - 0.5 || top > plot.get_end().y + 0.5) {
				continue; // Outside a fixed range.
			}
			const real_t y = MAX(MAX(top - p_position.y, p_position.y - bottom), 0);
			if (x < nearest_x || y <= nearest_y) {
				nearest_x = x;
				nearest_y = y;
				nearest.series = i;
				nearest.point = j;
			}
		}
	}
	return nearest;
}

String BarChart::_get_point_text(const Hit &p_hit) const {
	return _format_point(p_hit, _format_x(_get_series_list()[p_hit.series]->get_point_x(p_hit.point)));
}

PackedStringArray BarChart::get_configuration_warnings() const {
	PackedStringArray warnings = AxisChart::get_configuration_warnings();
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_valid() && list[i]->get_curve().is_valid()) {
			warnings.push_back(vformat(RTR("Series %d shows a Curve. A %s draws its points instead."), i, get_class_static()));
		}
	}
	return warnings;
}

void BarChart::set_stacked(bool p_stacked) {
	ERR_MAIN_THREAD_GUARD;
	if (stacked == p_stacked) {
		return;
	}
	stacked = p_stacked;
	_data_changed();
}

Rect2 BarChart::get_bar_rect(const Ref<ChartSeries> &p_series, int p_index) const {
	ERR_READ_THREAD_GUARD_V(Rect2());
	ERR_FAIL_COND_V_MSG(p_series.is_null(), Rect2(), "An empty series has no bars.");
	const int series_index = _get_series_list().find(p_series);
	ERR_FAIL_COND_V_MSG(series_index < 0, Rect2(), "The chart does not have this series.");
	ERR_FAIL_INDEX_V_MSG(p_index, p_series->get_point_count(), Rect2(), "The series does not have a value with this index.");
	const Bar &bar = _get_bars()[series_index][p_index];
	return bar.visible ? _get_rect(bar) : Rect2();
}

void BarChart::_bind_methods() {
	// The constructor makes the axes: without this, ClassDB would take one of them as the default value.
	ADD_PROPERTY_DEFAULT("x_axis", Ref<ChartAxis>());
	ADD_PROPERTY_DEFAULT("y_axis", Ref<ChartAxis>());

	ClassDB::bind_method(D_METHOD("set_stacked", "stacked"), &BarChart::set_stacked);
	ClassDB::bind_method(D_METHOD("is_stacked"), &BarChart::is_stacked);
	ClassDB::bind_method(D_METHOD("get_bar_rect", "series", "index"), &BarChart::get_bar_rect);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "stacked"), "set_stacked", "is_stacked");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, BarChart, marker_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BarChart, bar_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BarChart, group_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BarChart, bar_max_width);
}
