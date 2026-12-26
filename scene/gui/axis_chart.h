/**************************************************************************/
/*  axis_chart.h                                                          */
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

#include "scene/gui/chart.h"
#include "scene/resources/chart_axis.h"

// What the charts with an x axis and a y axis share (#937): range, grid, labels, titles and the corner they start in.
// A kind draws its data in `_draw_data()`, over the grid, and gets every place from `chart_to_local()`.
class AxisChart : public Chart {
	GDCLASS(AxisChart, Chart);

protected:
	struct DataRange {
		bool has_data = false;
		double min_x = Math::INF;
		double max_x = -Math::INF;
		double min_value = Math::INF;
		double max_value = -Math::INF;
	};

	// What the chart shows of one axis. It stays here, because two charts may share a ChartAxis.
	struct AxisView {
		double min = 0.0;
		double max = 1.0;
		bool auto_min = true;
		bool auto_max = true;
		LocalVector<double> ticks; // The places of the labels.
		LocalVector<double> grid_lines;
		LocalVector<String> labels; // One for each tick, or empty.
		LocalVector<real_t> label_widths;
	};

private:
	Ref<ChartAxis> x_axis;
	Ref<ChartAxis> y_axis;
	Corner coordinate_anchor = CORNER_BOTTOM_LEFT;

	// Calculated on demand and kept until something changes.
	mutable AxisView x_view;
	mutable AxisView y_view;
	mutable Rect2 plot_rect;
	mutable bool has_data = false;
	mutable bool layout_dirty = true;
	mutable bool x_text_failed = false;
	mutable bool y_text_failed = false;

	struct ThemeCache {
		Color grid_color;
		Color axis_color;
		Color title_color;
		int grid_separation = 0;
	} theme_cache;

	bool _is_right() const { return coordinate_anchor == CORNER_BOTTOM_RIGHT || coordinate_anchor == CORNER_TOP_RIGHT; }
	bool _is_top() const { return coordinate_anchor == CORNER_TOP_LEFT || coordinate_anchor == CORNER_TOP_RIGHT; }
	static bool _is_range_wrong(const Ref<ChartAxis> &p_axis);
	static bool _is_axis_shown(const Ref<ChartAxis> &p_axis) { return p_axis->is_grid_visible() || p_axis->are_labels_visible(); }

	void _axis_changed();
	void _change_axis(Ref<ChartAxis> &r_axis, const Ref<ChartAxis> &p_axis);
	void _update_range(AxisView &r_view, const Ref<ChartAxis> &p_axis, double p_min, double p_max) const;
	void _update_empty_grid(AxisView &r_view, real_t p_length) const;
	void _update_layout() const;
	void _draw_grid();
	void _draw_labels();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual String _get_accessibility_name() const override;
	virtual void _draw_chart() override;
	virtual String _format_value(double p_value) const override;
	virtual void _data_changed() override;

	// The hooks of each kind.
	virtual void _draw_data() = 0;
	virtual DataRange _get_data_range() const; // All points. A kind that needs 0 in the range adds it here.
	virtual bool _is_x_rounded() const { return false; } // Whether x goes on to the next round number, as the values do.
	virtual double _get_x_margin() const { return 0.0; } // More room at both ends of x, also with a fixed range.
	virtual void _update_x_ticks(AxisView &r_view, real_t p_length) const;

	// For the kinds.
	void _update_ticks(AxisView &r_view, const Ref<ChartAxis> &p_axis, real_t p_length, bool p_rounded) const;
	bool _update_labels(AxisView &r_view, const Ref<ChartAxis> &p_axis, real_t p_length) const; // Returns whether the labels of all ticks fit.
	String _format_x(double p_x) const;
	const AxisView &_get_x_view() const;
	const AxisView &_get_y_view() const;
	Rect2 _get_plot_rect() const; // The grid, without labels and titles.
	bool _has_data() const;

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_x_axis(const Ref<ChartAxis> &p_x_axis);
	Ref<ChartAxis> get_x_axis() const { return x_axis; }

	void set_y_axis(const Ref<ChartAxis> &p_y_axis);
	Ref<ChartAxis> get_y_axis() const { return y_axis; }

	void set_coordinate_anchor(Corner p_coordinate_anchor);
	Corner get_coordinate_anchor() const { return coordinate_anchor; }

	Vector2 chart_to_local(double p_x, double p_value) const;
	double local_to_x(const Vector2 &p_position) const;
	double local_to_value(const Vector2 &p_position) const;

	AxisChart();
};
