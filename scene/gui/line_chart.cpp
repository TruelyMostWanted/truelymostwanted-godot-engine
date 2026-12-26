/**************************************************************************/
/*  line_chart.cpp                                                        */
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

#include "line_chart.h"

#include "core/math/geometry_2d.h"
#include "core/object/class_db.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

// A Curve has numbers with 32 bits. Its 0.1 is shown as 0.1, not as 0.10000000149.
double LineChart::_widen(real_t p_number) {
	return String::num_real(p_number).to_float();
}

// A point of the series, or of the Curve it shows instead.
void LineChart::_get_point(const Ref<ChartSeries> &p_series, int p_point, double &r_x, double &r_value) {
	if (_is_curve_shown(p_series)) {
		const Vector2 position = p_series->get_curve()->get_point_position(p_point);
		r_x = _widen(position.x);
		r_value = _widen(position.y);
	} else {
		r_x = p_series->get_point_x(p_point);
		r_value = p_series->get_values()[p_point];
	}
}

bool LineChart::Grid::operator==(const Grid &p_other) const {
	return start == p_other.start && x_direction == p_other.x_direction && y_direction == p_other.y_direction && width == p_other.width && height == p_other.height &&
			min_x == p_other.min_x && min_value == p_other.min_value && x_length == p_other.x_length && value_length == p_other.value_length;
}

LineChart::Place LineChart::Grid::get_place(double p_x, double p_value) const {
	const double limit = 1e9; // Far outside, but near enough to calculate exactly where the line enters the grid.
	Place place;
	place.x = CLAMP((p_x - min_x) / x_length * width, -limit, limit);
	place.y = CLAMP((p_value - min_value) / value_length * height, -limit, limit);
	return place;
}

LineChart::Grid LineChart::_get_grid() const {
	const AxisView &horizontal = _get_x_view();
	const AxisView &vertical = _get_y_view();
	const Rect2 plot = _get_plot_rect();
	const Point2 end = chart_to_local(horizontal.max, vertical.max);
	Grid grid;
	grid.start = chart_to_local(horizontal.min, vertical.min);
	grid.x_direction = Vector2(end.x < grid.start.x ? -1 : 1, 0);
	grid.y_direction = Vector2(0, end.y < grid.start.y ? -1 : 1);
	grid.width = plot.size.x;
	grid.height = plot.size.y;
	grid.min_x = horizontal.min;
	grid.min_value = vertical.min;
	grid.x_length = horizontal.max - horizontal.min;
	grid.value_length = vertical.max - vertical.min;
	return grid;
}

// Which part of the line from one place to the other is inside, from 0 to 1. Returns `false` if there is none.
bool LineChart::_cut(const Place &p_from, const Place &p_to, const Rect2 &p_rect, double &r_from, double &r_to) {
	r_from = 0.0;
	r_to = 1.0;
	const auto cut_axis = [&](double p_start, double p_end, double p_min, double p_max) {
		const double length = p_end - p_start;
		if (length == 0.0) {
			return p_start >= p_min && p_start <= p_max;
		}
		const double at_min = (p_min - p_start) / length;
		const double at_max = (p_max - p_start) / length;
		r_from = MAX(r_from, MIN(at_min, at_max));
		r_to = MIN(r_to, MAX(at_min, at_max));
		return r_from < r_to;
	};
	const Point2 end = p_rect.get_end();
	return cut_axis(p_from.x, p_to.x, p_rect.position.x, end.x) && cut_axis(p_from.y, p_to.y, p_rect.position.y, end.y);
}

// Keeps the lowest and the highest place of each column of pixels.
// Where the column beside it is empty, also the first or last one: the long line to it must start at the right place.
LocalVector<LineChart::Place> LineChart::_reduce(const LocalVector<Place> &p_places) {
	LocalVector<Place> reduced;
	const uint32_t count = p_places.size();
	double column_before = -Math::INF;
	uint32_t first = 0;
	while (first < count) {
		const double column = Math::floor(p_places[first].x);
		uint32_t lowest = first;
		uint32_t highest = first;
		uint32_t next = first + 1;
		for (; next < count && Math::floor(p_places[next].x) == column; next++) {
			lowest = p_places[next].y < p_places[lowest].y ? next : lowest;
			highest = p_places[next].y > p_places[highest].y ? next : highest;
		}
		uint32_t kept[4] = { first, MIN(lowest, highest), MAX(lowest, highest), next - 1 };
		if (column_before == column - 1.0) {
			kept[0] = kept[1];
		}
		if (next < count && Math::floor(p_places[next].x) == column + 1.0) {
			kept[3] = kept[2];
		}
		for (int i = 0; i < 4; i++) {
			if (i == 0 || kept[i] != kept[i - 1]) {
				reduced.push_back(p_places[kept[i]]);
			}
		}
		column_before = column;
		first = next;
	}
	return reduced;
}

void LineChart::_add_area(Shape &r_shape, const Grid &p_grid, const LocalVector<Place> &p_places) const {
	const double zero = CLAMP(p_grid.get_place(p_grid.min_x, 0.0).y, 0.0, p_grid.height);
	const Rect2 columns = Rect2(0, -1e10, p_grid.width, 2e10); // Above and below the grid, the area goes on along the edge.
	const auto add_triangle = [&](const Point2 &p_a, const Point2 &p_b, const Point2 &p_c) {
		r_shape.area.push_back(p_a);
		r_shape.area.push_back(p_b);
		r_shape.area.push_back(p_c);
	};
	for (uint32_t i = 1; i < p_places.size(); i++) {
		const Place &from = p_places[i - 1];
		const Place &to = p_places[i];
		double begin = 0.0;
		double end = 1.0;
		if (from.x == to.x || !_cut(from, to, columns, begin, end)) {
			continue;
		}
		// One piece up to each line it crosses: both edges of the grid, and 0.
		double stops[5] = { begin, end, end, end, end };
		int stop_count = 1;
		for (const double height : { 0.0, zero, p_grid.height }) {
			const double stop = (height - from.y) / (to.y - from.y);
			if (stop > begin && stop < end) { // Never true for a level line.
				stops[stop_count++] = stop;
			}
		}
		SortArray<double> sorter;
		sorter.sort(stops, stop_count);
		stops[stop_count] = end;
		const auto get_place = [&](double p_stop) {
			Place place;
			place.x = Math::lerp(from.x, to.x, p_stop);
			place.y = CLAMP(Math::lerp(from.y, to.y, p_stop), 0.0, p_grid.height);
			return place;
		};
		for (int j = 0; j < stop_count; j++) {
			const Place left = get_place(stops[j]);
			const Place right = get_place(stops[j + 1]);
			if (left.x == right.x) {
				continue;
			}
			const Point2 left_zero = p_grid.get_local({ left.x, zero });
			const Point2 right_zero = p_grid.get_local({ right.x, zero });
			if (left.y != zero) {
				add_triangle(left_zero, p_grid.get_local(left), right_zero);
			}
			if (right.y != zero) {
				add_triangle(p_grid.get_local(left), p_grid.get_local(right), right_zero);
			}
		}
	}
}

// The line between two gaps.
void LineChart::_add_part(Shape &r_shape, const Grid &p_grid, const LocalVector<Place> &p_places, bool p_marked) const {
	if (p_places.is_empty()) {
		return;
	}
	const real_t half = _get_line_width() * 0.5;
	const LocalVector<Place> places = _reduce(p_places);
	const Place &first = places[0];
	bool is_dot = true;
	for (const Place &place : places) {
		is_dot = is_dot && Math::abs(place.x - first.x) < 1.0 && Math::abs(place.y - first.y) < 1.0;
	}
	if (is_dot) {
		const bool inside = first.x >= -0.5 && first.x <= p_grid.width + 0.5 && first.y >= -0.5 && first.y <= p_grid.height + 0.5;
		if (inside && !p_marked) {
			r_shape.dots.push_back(p_grid.get_local(first));
		}
		return;
	}

	// A line along the upper or lower edge keeps its whole width.
	const Rect2 inside = Rect2(0, -half, p_grid.width, p_grid.height + 2 * half);
	Vector<Point2> line;
	const auto finish = [&]() {
		if (line.size() > 1) {
			r_shape.lines.push_back(line);
		}
		line.clear();
	};
	for (uint32_t i = 1; i < places.size(); i++) {
		const Place &from = places[i - 1];
		const Place &to = places[i];
		if (from.x == to.x && from.y == to.y) {
			continue;
		}
		double begin = 0.0;
		double end = 1.0;
		if (!_cut(from, to, inside, begin, end)) {
			finish();
			continue;
		}
		const auto get_local = [&](double p_weight) {
			return p_grid.get_local({ Math::lerp(from.x, to.x, p_weight), Math::lerp(from.y, to.y, p_weight) });
		};
		if (line.is_empty()) {
			line.push_back(get_local(begin));
		}
		line.push_back(get_local(end));
		if (end < 1.0) {
			finish();
		}
	}
	finish();
	if (filled) {
		_add_area(r_shape, p_grid, places);
	}
}

void LineChart::_update_shape(int p_series, const Grid &p_grid) const {
	Shape &shape = shapes[p_series];
	const Ref<ChartSeries> &entry = _get_series_list()[p_series];
	const real_t marker_size = _get_marker_size();
	const bool marked = _get_line_marker(p_series) != ChartSeries::MARKER_NONE && marker_size > 0;
	const bool has_all_markers = _has_all_markers(p_series);
	double next_marker = -0.5;
	const auto add_marker = [&](const Place &p_place) {
		const double reach = marker_size * 0.625; // The tip of a triangle.
		if (marked && p_place.x >= (has_all_markers ? -0.5 : next_marker) && p_place.x <= p_grid.width + 0.5 && p_place.y > -reach && p_place.y < p_grid.height + reach) {
			shape.markers.push_back(p_grid.get_local(p_place));
			next_marker = p_place.x + marker_size;
		}
	};

	LocalVector<Place> part;
	// One value for each pixel between two places, as far as the grid goes.
	const auto add_samples = [&](double p_from, double p_to) {
		const double last = MIN(p_to, p_grid.width + 1.0);
		for (double x = MAX(Math::floor(p_from) + 1.0, -1.0); x < last; x++) {
			const double data_x = p_grid.min_x + x / p_grid.width * p_grid.x_length;
			part.push_back({ x, p_grid.get_place(data_x, entry->sample(data_x)).y });
		}
	};

	if (_is_curve_shown(entry)) {
		const Ref<Curve> curve = entry->get_curve();
		const double from = curve->get_min_domain();
		const double to = curve->get_max_domain();
		part.push_back(p_grid.get_place(from, entry->sample(from)));
		add_samples(part[0].x, p_grid.get_place(to, 0.0).x);
		part.push_back(p_grid.get_place(to, entry->sample(to)));
		_add_part(shape, p_grid, part, false);
		for (int i = 0; i < curve->get_point_count(); i++) {
			double x = 0.0;
			double value = 0.0;
			_get_point(entry, i, x, value);
			add_marker(p_grid.get_place(x, value));
		}
		return;
	}

	const PackedFloat64Array values = entry->get_values();
	for (const int i : entry->get_sorted_points()) {
		if (!Math::is_finite(values[i])) {
			_add_part(shape, p_grid, part, marked);
			part.clear();
			next_marker = -0.5; // A marker before the gap does not stand for a point after it.
			continue;
		}
		const Place place = p_grid.get_place(entry->get_point_x(i), values[i]);
		if (!part.is_empty()) {
			const Place before = part[part.size() - 1];
			if (entry->get_line_shape() == ChartSeries::LINE_SHAPE_STEPS) {
				part.push_back({ place.x, before.y });
			} else if (entry->get_line_shape() == ChartSeries::LINE_SHAPE_CURVED) {
				add_samples(before.x, place.x);
			}
		}
		part.push_back(place);
		add_marker(place);
	}
	_add_part(shape, p_grid, part, marked);
}

const LocalVector<LineChart::Shape> &LineChart::_get_shapes() const {
	const Grid grid = _get_grid();
	if (shapes_dirty || !(grid == shapes_grid)) {
		shapes_dirty = false;
		shapes_grid = grid;
		const Vector<Ref<ChartSeries>> &list = _get_series_list();
		shapes.clear();
		shapes.resize(list.size());
		for (int i = 0; i < list.size(); i++) {
			if (list[i].is_valid()) {
				_update_shape(i, grid);
			}
		}
	}
	return shapes;
}

void LineChart::_data_changed() {
	shapes_dirty = true;
	AxisChart::_data_changed();
}

void LineChart::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		shapes_dirty = true; // Lines and markers may have another size.
	}
}

// The same shapes as `_draw_marker()`, as polygons.
Vector<Point2> LineChart::_get_marker_shape(const Point2 &p_center, ChartSeries::Marker p_marker, real_t p_size) {
	const real_t half = p_size * 0.5;
	const real_t tip = p_size * 0.625;
	switch (p_marker) {
		case ChartSeries::MARKER_CIRCLE: {
			constexpr int corner_count = 32;
			Vector<Point2> points;
			for (int i = 0; i < corner_count; i++) {
				points.push_back(p_center + Vector2::from_angle(Math::TAU * i / corner_count) * half);
			}
			return points;
		}
		case ChartSeries::MARKER_SQUARE:
			return { p_center + Vector2(-half, -half), p_center + Vector2(half, -half), p_center + Vector2(half, half), p_center + Vector2(-half, half) };
		case ChartSeries::MARKER_TRIANGLE:
			return { p_center + Vector2(0, -tip), p_center + Vector2(tip, half), p_center + Vector2(-tip, half) };
		case ChartSeries::MARKER_DIAMOND:
			return { p_center + Vector2(0, -tip), p_center + Vector2(tip, 0), p_center + Vector2(0, tip), p_center + Vector2(-tip, 0) };
		default:
			return Vector<Point2>();
	}
}

void LineChart::_draw_cut_marker(const Point2 &p_center, ChartSeries::Marker p_marker, const Color &p_color) {
	const real_t size = _get_marker_size();
	if (size <= 0 || p_marker == ChartSeries::MARKER_NONE) {
		return;
	}
	const Rect2 plot = _get_plot_rect().grow_individual(size, _get_line_width() * 0.5, size, _get_line_width() * 0.5);
	const real_t reach = size * 0.625;
	if (p_center.y - reach >= plot.position.y && p_center.y + reach <= plot.get_end().y) {
		_draw_marker(this, p_center, p_marker, size, p_color);
		return;
	}
	const Vector<Point2> edges = { plot.position, Point2(plot.get_end().x, plot.position.y), plot.get_end(), Point2(plot.position.x, plot.get_end().y) };
	for (const Vector<Point2> &piece : Geometry2D::intersect_polygons(_get_marker_shape(p_center, p_marker, size), edges)) {
		Vector<Point2> triangles; // Not a polygon: a very thin rest cannot be turned into triangles there.
		for (int i = 2; i < piece.size(); i++) {
			triangles.push_back(piece[0]);
			triangles.push_back(piece[i - 1]);
			triangles.push_back(piece[i]);
		}
		if (!triangles.is_empty()) {
			RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), Vector<int>(), triangles, { p_color });
		}
	}
}

void LineChart::_draw_data() {
	const LocalVector<Shape> &list = _get_shapes();
	const real_t line_width = _get_line_width();
	for (uint32_t i = 0; i < list.size(); i++) {
		if (!list[i].area.is_empty()) {
			Color color = _get_line_color(i);
			color.a *= CLAMP(theme_cache.fill_opacity, 0, 100) * 0.01;
			RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), Vector<int>(), list[i].area, { color });
		}
	}
	// Over all areas.
	for (uint32_t i = 0; i < list.size(); i++) {
		if (_get_series_list()[i].is_null()) {
			continue;
		}
		const Color color = _get_line_color(i);
		for (const Vector<Point2> &line : list[i].lines) {
			draw_polyline(line, color, line_width, true);
		}
		for (const Point2 &dot : list[i].dots) {
			_draw_marker(this, dot, ChartSeries::MARKER_CIRCLE, line_width * 3, color);
		}
		for (const Point2 &marker : list[i].markers) {
			_draw_cut_marker(marker, _get_line_marker(i), color);
		}
	}

	const Hit &hit = _get_hovered();
	if (hit.is_valid()) {
		double x = 0.0;
		double value = 0.0;
		_get_point(_get_series_list()[hit.series], hit.point, x, value);
		const Point2 place = chart_to_local(x, value);
		const real_t scale = get_theme_default_base_scale();
		_draw_cut_marker(place, _get_line_marker(hit.series), _get_line_color(hit.series)); // It may have none, where points are close.
		draw_circle(place, _get_marker_size() * 0.5 + 3 * scale, get_theme_color(SNAME("title_color")), false, 2 * scale, true);
	}
}

AxisChart::DataRange LineChart::_get_data_range() const {
	DataRange range;
	const auto add = [&](double p_min_x, double p_max_x, double p_min_value, double p_max_value) {
		range.has_data = true;
		range.min_x = MIN(range.min_x, p_min_x);
		range.max_x = MAX(range.max_x, p_max_x);
		range.min_value = MIN(range.min_value, p_min_value);
		range.max_value = MAX(range.max_value, p_max_value);
	};
	for (const Ref<ChartSeries> &entry : _get_series_list()) {
		if (entry.is_null()) {
			continue;
		}
		if (_is_curve_shown(entry)) {
			const Ref<Curve> curve = entry->get_curve();
			add(_widen(curve->get_min_domain()), _widen(curve->get_max_domain()), _widen(curve->get_min_value()), _widen(curve->get_max_value()));
			continue;
		}
		const PackedFloat64Array values = entry->get_values();
		const LocalVector<int> &points = entry->get_sorted_points();
		double lowest = Math::INF;
		double highest = -Math::INF;
		for (const int i : points) {
			if (Math::is_finite(values[i])) {
				lowest = MIN(lowest, values[i]);
				highest = MAX(highest, values[i]);
			}
		}
		if (lowest <= highest) { // A gap at the end keeps its room.
			add(entry->get_point_x(points[0]), entry->get_point_x(points[points.size() - 1]), lowest, highest);
		}
	}
	if (filled && range.has_data) {
		range.min_value = MIN(range.min_value, 0.0);
		range.max_value = MAX(range.max_value, 0.0);
	}
	return range;
}

// The nearest point that can be seen, as far away as in the MOCKUP.
Chart::Hit LineChart::_find_point(const Point2 &p_position) const {
	Hit nearest;
	const Rect2 plot = _get_plot_rect();
	const real_t reach = Math::round(24 * get_theme_default_base_scale());
	if (!_has_data() || !plot.grow(reach).has_point(p_position)) {
		return nearest;
	}
	const Rect2 shown = plot.grow(0.5);
	const double side = local_to_x(p_position - Vector2(reach, 0));
	const double other_side = local_to_x(p_position + Vector2(reach, 0));
	const double first_x = MIN(side, other_side);
	const double last_x = MAX(side, other_side);
	real_t nearest_distance = reach * reach;

	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		const Ref<ChartSeries> &entry = list[i];
		const auto check = [&](int p_point) {
			double x = 0.0;
			double value = 0.0;
			_get_point(entry, p_point, x, value);
			if (!Math::is_finite(value)) {
				return;
			}
			const Point2 place = chart_to_local(x, value);
			const real_t distance = place.distance_squared_to(p_position);
			if (distance <= nearest_distance && shown.has_point(place)) { // At the same place, the last one is on top.
				nearest_distance = distance;
				nearest.series = i;
				nearest.point = p_point;
			}
		};
		if (_is_curve_shown(entry)) {
			for (int j = 0; j < entry->get_curve()->get_point_count(); j++) {
				check(j);
			}
			continue;
		}
		// Only the points near the mouse, there may be very many.
		const LocalVector<int> &points = entry->get_sorted_points();
		uint32_t from = 0;
		uint32_t to = points.size();
		while (from < to) {
			const uint32_t middle = (from + to) / 2;
			if (entry->get_point_x(points[middle]) < first_x) {
				from = middle + 1;
			} else {
				to = middle;
			}
		}
		for (; from < points.size() && entry->get_point_x(points[from]) <= last_x; from++) {
			check(points[from]);
		}
	}
	return nearest;
}

String LineChart::_get_point_text(const Hit &p_hit) const {
	const Ref<ChartSeries> &entry = _get_series_list()[p_hit.series];
	double x = 0.0;
	double value = 0.0;
	_get_point(entry, p_hit.point, x, value);
	if (!_is_curve_shown(entry)) {
		return _format_point(p_hit, _format_x(x));
	}
	const String text = vformat("%s (%s)", _format_value(value), _format_x(x));
	return entry->get_title().is_empty() ? text : atr(entry->get_title()) + ": " + text;
}

String LineChart::_get_series_text(int p_series) const {
	const Ref<ChartSeries> &entry = _get_series_list()[p_series];
	if (!_is_curve_shown(entry)) {
		return AxisChart::_get_series_text(p_series);
	}
	const Ref<Curve> curve = entry->get_curve();
	const auto get_value = [&](double p_weight) {
		return _widen(curve->sample(Math::lerp(double(curve->get_min_domain()), double(curve->get_max_domain()), p_weight)));
	};
	double lowest = get_value(0.0);
	double highest = lowest;
	const auto add_value = [&](double p_value) {
		lowest = MIN(lowest, p_value);
		highest = MAX(highest, p_value);
	};
	for (int i = 1; i <= 100; i++) {
		add_value(get_value(i * 0.01));
	}
	for (int i = 0; i < curve->get_point_count(); i++) {
		add_value(_widen(curve->get_point_position(i).y));
	}
	return vformat(atr(ETR("%s: first %s, last %s, lowest %s, highest %s")), atr(entry->get_title()), _format_value(get_value(0.0)), _format_value(get_value(1.0)), _format_value(lowest), _format_value(highest));
}

void LineChart::set_filled(bool p_filled) {
	ERR_MAIN_THREAD_GUARD;
	if (filled == p_filled) {
		return;
	}
	filled = p_filled;
	_data_changed();
}

void LineChart::_bind_methods() {
	// The constructor makes the axes: without this, ClassDB would take one of them as the default value.
	ADD_PROPERTY_DEFAULT("x_axis", Ref<ChartAxis>());
	ADD_PROPERTY_DEFAULT("y_axis", Ref<ChartAxis>());

	ClassDB::bind_method(D_METHOD("set_filled", "filled"), &LineChart::set_filled);
	ClassDB::bind_method(D_METHOD("is_filled"), &LineChart::is_filled);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "filled"), "set_filled", "is_filled");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, LineChart, fill_opacity);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, LineChart, line_width);
}
