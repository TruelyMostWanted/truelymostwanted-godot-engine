/**************************************************************************/
/*  chart_series.h                                                        */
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

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "scene/resources/curve.h"

// The data and the look of one series in a chart (#937): a line, a row of bars, points, a slice or a shape.
// `x_values` may be empty or too short: `get_point_x()` knows the place of every point.
class ChartSeries : public Resource {
	GDCLASS(ChartSeries, Resource);

public:
	enum LineShape {
		LINE_SHAPE_LINEAR,
		LINE_SHAPE_CURVED,
		LINE_SHAPE_STEPS,
		LINE_SHAPE_MAX,
	};

	enum Marker {
		MARKER_AUTOMATIC,
		MARKER_NONE,
		MARKER_CIRCLE,
		MARKER_SQUARE,
		MARKER_TRIANGLE,
		MARKER_DIAMOND,
		MARKER_MAX,
	};

private:
	String title;
	PackedFloat64Array values;
	PackedFloat64Array x_values;
	Ref<Curve> curve;
	Color color = Color(1, 1, 1, 1);
	LineShape line_shape = LINE_SHAPE_LINEAR;
	Marker marker = MARKER_AUTOMATIC;
	int max_point_count = 0; // 0: no limit.
	bool automatic_color = true;

	// Both are calculated on demand and kept until the points change.
	mutable LocalVector<int> sorted_points;
	mutable double largest_x = 0.0;
	mutable bool sorted_points_dirty = true;
	mutable bool largest_x_dirty = true;
	mutable bool points_in_order = false; // Every x is finite and none is smaller than the one before. False: not known.

	double _get_largest_x() const;
	double _get_slope(int p_position) const;
	double _get_tangent(int p_position) const;

	void _fill_x_values();
	void _remove_oldest_points();
	void _points_changed(bool p_largest_x_known = false);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_title(const String &p_title);
	String get_title() const { return title; }

	void set_values(const PackedFloat64Array &p_values);
	PackedFloat64Array get_values() const { return values; }

	void set_x_values(const PackedFloat64Array &p_x_values);
	PackedFloat64Array get_x_values() const { return x_values; }

	void set_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_curve() const { return curve; }

	void set_line_shape(LineShape p_line_shape);
	LineShape get_line_shape() const { return line_shape; }

	void set_marker(Marker p_marker);
	Marker get_marker() const { return marker; }

	void set_automatic_color(bool p_automatic_color);
	bool is_automatic_color() const { return automatic_color; }

	void set_color(const Color &p_color);
	Color get_color() const { return color; }

	void set_max_point_count(int p_max_point_count);
	int get_max_point_count() const { return max_point_count; }

	void add_value(double p_value);
	void add_point(double p_x, double p_value);
	void set_point(int p_index, double p_x, double p_value);
	void remove_point(int p_index);
	void clear_points();
	int get_point_count() const { return values.size(); }
	double sample(double p_x) const;

	// For the charts, not bound. The index is the place in `values`.
	double get_point_x(int p_index) const;
	// The indices of all points in the order of x, gaps included. Only points without a finite x are missing.
	const LocalVector<int> &get_sorted_points() const;
};

VARIANT_ENUM_CAST(ChartSeries::LineShape);
VARIANT_ENUM_CAST(ChartSeries::Marker);
