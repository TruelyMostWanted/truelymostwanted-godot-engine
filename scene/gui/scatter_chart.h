/**************************************************************************/
/*  scatter_chart.h                                                       */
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

// Single points by x and value (#937).
// All markers of a series are one mesh. It is calculated once after a change, so moving the mouse costs nothing.
class ScatterChart : public AxisChart {
	GDCLASS(ScatterChart, AxisChart);

protected:
	struct Point {
		int index = 0; // The place in `values`.
		Point2 place;
	};

	// One series, ready to draw. Points outside the grid and below another one in the same pixel are missing.
	struct Shape {
		LocalVector<Point> points; // In the order of `values`, the last one is on top.
		Vector<int> indices;
		Vector<Point2> vertices;
		Vector<Color> colors;
	};

private:
	mutable LocalVector<Shape> shapes; // One for each entry of `series`, also for an empty one.
	mutable PackedFloat64Array shapes_grid; // The grid they were calculated for.
	mutable bool shapes_dirty = true;

	struct ThemeCache {
		int marker_opacity = 0;
	} theme_cache;

	void _update_points(int p_series, LocalVector<uint32_t> &r_taken) const;
	void _update_mesh(int p_series) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_data() override;
	virtual bool _is_x_rounded() const override { return true; }
	virtual Hit _find_point(const Point2 &p_position) const override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_MARKER; }
	virtual ChartSeries::Marker _get_single_marker() const override { return ChartSeries::MARKER_CIRCLE; }

	const LocalVector<Shape> &_get_shapes() const;

public:
	virtual PackedStringArray get_configuration_warnings() const override;
};
