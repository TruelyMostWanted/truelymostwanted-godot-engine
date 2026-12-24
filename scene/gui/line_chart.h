/**************************************************************************/
/*  line_chart.h                                                          */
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

#pragma once

#include "scene/gui/axis_chart.h"

// Lines with their markers, and the areas between them and 0 (#937).
// What is drawn is calculated once after a change, so moving the mouse over 100,000 points costs nothing.
class LineChart : public AxisChart {
	GDCLASS(LineChart, AxisChart);

protected:
	// One series, ready to draw: places in the control, cut off at the edge of the grid.
	struct Shape {
		LocalVector<Vector<Point2>> lines; // One for each part between two gaps.
		Vector<Point2> area; // Three points for each triangle.
		LocalVector<Point2> dots; // Points without a line.
		LocalVector<Point2> markers;
	};

private:
	// Pixels along both axes, from the corner they start in.
	struct Place {
		double x = 0.0;
		double y = 0.0;
	};

	// The grid with 64 bits, because data may be far outside of it.
	struct Grid {
		Point2 start;
		Vector2 x_direction;
		Vector2 y_direction;
		double width = 1.0;
		double height = 1.0;
		double min_x = 0.0;
		double min_value = 0.0;
		double x_length = 1.0;
		double value_length = 1.0;

		Place get_place(double p_x, double p_value) const;
		bool operator==(const Grid &p_other) const;
		Point2 get_local(const Place &p_place) const { return start + x_direction * p_place.x + y_direction * p_place.y; }
	};

	bool filled = false;

	mutable LocalVector<Shape> shapes; // One for each entry of `series`, also for an empty one.
	mutable Grid shapes_grid;
	mutable bool shapes_dirty = true;

	struct ThemeCache {
		int fill_opacity = 0;
		int line_width = 0;
	} theme_cache;

	static bool _is_curve_shown(const Ref<ChartSeries> &p_series) { return p_series->get_curve().is_valid(); }
	static double _widen(real_t p_number);
	static void _get_point(const Ref<ChartSeries> &p_series, int p_point, double &r_x, double &r_value);
	real_t _get_line_width() const { return MAX(theme_cache.line_width, 1); }
	static bool _cut(const Place &p_from, const Place &p_to, const Rect2 &p_rect, double &r_from, double &r_to);
	static LocalVector<Place> _reduce(const LocalVector<Place> &p_places);
	Grid _get_grid() const;
	void _add_part(Shape &r_shape, const Grid &p_grid, const LocalVector<Place> &p_places, bool p_marked) const;
	void _add_area(Shape &r_shape, const Grid &p_grid, const LocalVector<Place> &p_places) const;
	void _update_shape(int p_series, const Grid &p_grid) const;
	static Vector<Point2> _get_marker_shape(const Point2 &p_center, ChartSeries::Marker p_marker, real_t p_size);
	void _draw_cut_marker(const Point2 &p_center, ChartSeries::Marker p_marker, const Color &p_color);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_data() override;
	virtual DataRange _get_data_range() const override;
	virtual Hit _find_point(const Point2 &p_position) const override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual String _get_series_text(int p_series) const override;
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_LINE; }

	// The hooks of LineChartEdit. `p_series` is a place in the list, whose entry must not be empty.
	virtual Color _get_line_color(int p_series) const { return _get_color(p_series); }
	virtual ChartSeries::Marker _get_line_marker(int p_series) const { return _get_marker(p_series); }
	virtual bool _has_all_markers(int p_series) const { return false; } // Else some are left out where points are close.

	const LocalVector<Shape> &_get_shapes() const;

public:
	void set_filled(bool p_filled);
	bool is_filled() const { return filled; }
};
