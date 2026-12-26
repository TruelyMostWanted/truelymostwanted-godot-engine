/**************************************************************************/
/*  scatter_chart.cpp                                                     */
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

#include "scatter_chart.h"

#include "core/object/class_db.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

// `r_taken` has one bit for each pixel of the grid.
void ScatterChart::_update_points(int p_series, LocalVector<uint32_t> &r_taken) const {
	const Ref<ChartSeries> &entry = _get_series_list()[p_series];
	const PackedFloat64Array values = entry->get_values();
	const Rect2 shown = _get_plot_rect().grow(0.5); // The points at the edge are part of the range.
	const Vector2i first = shown.position.floor();
	const int64_t width = int64_t(shown.size.x) + 2;
	const int64_t height = int64_t(shown.size.y) + 2;
	r_taken.clear();
	r_taken.resize_initialized((width * height + 31) / 32);

	LocalVector<Point> &points = shapes[p_series].points;
	for (int i = values.size() - 1; i >= 0; i--) { // From the top, so the visible one is found.
		const double x = entry->get_point_x(i);
		if (!Math::is_finite(x) || !Math::is_finite(values[i])) {
			continue;
		}
		const Point2 place = chart_to_local(x, values[i]);
		if (!shown.has_point(place)) {
			continue;
		}
		const Vector2i pixel = Vector2i(place.floor()) - first;
		const int64_t bit = pixel.y * width + pixel.x;
		if (r_taken[bit / 32] & (1U << (bit % 32))) {
			continue;
		}
		r_taken[bit / 32] |= 1U << (bit % 32);
		points.push_back({ i, place });
	}
	points.reverse();
}

// The same shapes as `_draw_marker()`, for all points at once.
void ScatterChart::_update_mesh(int p_series) const {
	Shape &shape = shapes[p_series];
	ChartSeries::Marker marker = _get_marker(p_series);
	const real_t scale = get_theme_default_base_scale();
	const real_t size = marker == ChartSeries::MARKER_NONE ? 2 * scale : _get_marker_size();
	if (size <= 0 || shape.points.is_empty()) {
		return;
	}
	const real_t half = size * 0.5;
	const real_t tip = size * 0.625;
	const Color color = Color(1, 1, 1, CLAMP(theme_cache.marker_opacity, 0, 100) * 0.01) * _get_color(p_series);

	// One marker around (0, 0): its corners, and for a circle a second ring that fades out.
	LocalVector<Vector2> corners;
	int side_count = 4;
	switch (marker) {
		case ChartSeries::MARKER_CIRCLE: {
			side_count = CLAMP(int(size * 2), 12, 64);
			const real_t feather = 0.625; // Half a pixel is lost inside and won outside.
			for (const real_t radius : { MAX(half - feather, 0), half + feather }) {
				for (int i = 0; i < side_count; i++) {
					corners.push_back(Vector2::from_angle(Math::TAU * i / side_count) * radius);
				}
			}
		} break;
		case ChartSeries::MARKER_TRIANGLE: {
			side_count = 3;
			corners = LocalVector<Vector2>({ Vector2(0, -tip), Vector2(tip, half), Vector2(-tip, half) });
		} break;
		case ChartSeries::MARKER_DIAMOND: {
			corners = LocalVector<Vector2>({ Vector2(0, -tip), Vector2(tip, 0), Vector2(0, tip), Vector2(-tip, 0) });
		} break;
		default: {
			corners = LocalVector<Vector2>({ Vector2(-half, -half), Vector2(half, -half), Vector2(half, half), Vector2(-half, half) });
		} break;
	}
	LocalVector<int> triangles;
	for (int i = 2; i < side_count; i++) {
		for (const int corner : { 0, i - 1, i }) {
			triangles.push_back(corner);
		}
	}
	const bool faded = corners.size() > uint32_t(side_count);
	for (int i = 0; faded && i < side_count; i++) {
		const int next = (i + 1) % side_count;
		for (const int corner : { i, side_count + i, next, next, side_count + i, side_count + next }) {
			triangles.push_back(corner);
		}
	}

	const int corner_count = corners.size();
	const int index_count = triangles.size();
	const int point_count = shape.points.size();
	shape.vertices.resize(corner_count * point_count);
	shape.indices.resize(index_count * point_count);
	Point2 *vertices = shape.vertices.ptrw();
	int *indices = shape.indices.ptrw();
	for (int i = 0; i < point_count; i++) {
		for (int j = 0; j < corner_count; j++) {
			vertices[i * corner_count + j] = shape.points[i].place + corners[j];
		}
		for (int j = 0; j < index_count; j++) {
			indices[i * index_count + j] = i * corner_count + triangles[j];
		}
	}
	if (!faded) {
		shape.colors = { color };
		return;
	}
	shape.colors.resize(corner_count * point_count);
	Color *colors = shape.colors.ptrw();
	for (int i = 0; i < corner_count * point_count; i++) {
		colors[i] = i % corner_count < side_count ? color : Color(color, 0);
	}
}

const LocalVector<ScatterChart::Shape> &ScatterChart::_get_shapes() const {
	const AxisView &horizontal = _get_x_view();
	const AxisView &vertical = _get_y_view();
	const Rect2 plot = _get_plot_rect();
	const Point2 start = chart_to_local(horizontal.min, vertical.min);
	const PackedFloat64Array grid = { plot.position.x, plot.position.y, plot.size.x, plot.size.y, start.x, start.y, horizontal.min, horizontal.max, vertical.min, vertical.max };
	if (shapes_dirty || grid != shapes_grid) {
		shapes_dirty = false;
		shapes_grid = grid;
		const Vector<Ref<ChartSeries>> &list = _get_series_list();
		LocalVector<uint32_t> taken;
		shapes.clear();
		shapes.resize(list.size());
		for (int i = 0; i < list.size(); i++) {
			if (list[i].is_valid()) {
				_update_points(i, taken);
				_update_mesh(i);
			}
		}
	}
	return shapes;
}

void ScatterChart::_data_changed() {
	shapes_dirty = true;
	AxisChart::_data_changed();
}

void ScatterChart::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		shapes_dirty = true; // Markers may have another size or color.
	}
}

void ScatterChart::_draw_data() {
	for (const Shape &shape : _get_shapes()) {
		if (!shape.indices.is_empty()) {
			RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), shape.indices, shape.vertices, shape.colors);
		}
	}

	const Hit &hit = _get_hovered();
	if (hit.is_valid()) {
		const Ref<ChartSeries> &entry = _get_series_list()[hit.series];
		const real_t scale = get_theme_default_base_scale();
		const Point2 place = chart_to_local(entry->get_point_x(hit.point), entry->get_values()[hit.point]);
		draw_circle(place, _get_marker_size() * 0.5 + 3 * scale, get_theme_color(SNAME("title_color")), false, 2 * scale, true);
	}
}

// The nearest of the drawn points, as far away as in the MOCKUP.
Chart::Hit ScatterChart::_find_point(const Point2 &p_position) const {
	Hit nearest;
	const real_t reach = Math::round(24 * get_theme_default_base_scale());
	real_t nearest_distance = reach * reach;
	const LocalVector<Shape> &list = _get_shapes();
	for (uint32_t i = 0; i < list.size(); i++) {
		for (const Point &point : list[i].points) {
			const real_t distance = point.place.distance_squared_to(p_position);
			if (distance <= nearest_distance) { // At the same place, the last one is on top.
				nearest_distance = distance;
				nearest.series = i;
				nearest.point = point.index;
			}
		}
	}
	return nearest;
}

String ScatterChart::_get_point_text(const Hit &p_hit) const {
	return _format_point(p_hit, _format_x(_get_series_list()[p_hit.series]->get_point_x(p_hit.point)));
}

PackedStringArray ScatterChart::get_configuration_warnings() const {
	PackedStringArray warnings = AxisChart::get_configuration_warnings();
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_valid() && list[i]->get_curve().is_valid()) {
			warnings.push_back(vformat(RTR("Series %d shows a Curve. A %s draws its points instead."), i, get_class_static()));
		}
	}
	return warnings;
}

void ScatterChart::_bind_methods() {
	// The constructor makes the axes: without this, ClassDB would take one of them as the default value.
	ADD_PROPERTY_DEFAULT("x_axis", Ref<ChartAxis>());
	ADD_PROPERTY_DEFAULT("y_axis", Ref<ChartAxis>());

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ScatterChart, marker_opacity);
}
