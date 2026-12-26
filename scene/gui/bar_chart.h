/**************************************************************************/
/*  bar_chart.h                                                           */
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

// Bars from 0, side by side or stacked (#937).
// A "place" is one x with room for a bar of each series. All bars are calculated once after a change.
class BarChart : public AxisChart {
	GDCLASS(BarChart, AxisChart);

protected:
	// In pixels. `start` is the end next to 0. Not cut off at the edge of the grid.
	struct Bar {
		bool visible = false; // A gap has no bar.
		real_t left = 0;
		real_t start = 0;
		real_t end = 0;
	};

private:
	// What the bars were calculated for.
	struct Grid {
		Rect2 plot;
		Point2 start;
		double min_x = 0.0;
		double max_x = 0.0;
		double min_value = 0.0;
		double max_value = 0.0;

		bool operator==(const Grid &p_other) const;
	};

	bool stacked = false;

	mutable LocalVector<double> places; // Each x once, in order.
	mutable double place_size = 1.0; // The smallest distance between two of them.
	mutable DataRange data_range;
	mutable bool places_dirty = true;

	mutable LocalVector<LocalVector<Bar>> bars; // For each entry of `series`, one for each value.
	mutable real_t bar_width = 1;
	mutable Grid bars_grid;
	mutable bool bars_dirty = true;

	struct ThemeCache {
		Color marker_color;
		int bar_separation = 0;
		int group_separation = 0;
		int bar_max_width = 0;
	} theme_cache;

	// The two ends of the stacks at each place, as values.
	struct Stacks {
		LocalVector<double> above;
		LocalVector<double> below;

		void add(int p_place, double p_value, double &r_from, double &r_to);
	};

	int _get_place(double p_x) const;
	void _update_places() const;
	Rect2 _get_rect(const Bar &p_bar) const;
	void _draw_bars(int p_series);
	void _draw_lines();
	void _draw_markers(int p_series);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_data() override;
	virtual DataRange _get_data_range() const override;
	virtual double _get_x_margin() const override;
	virtual void _update_x_ticks(AxisView &r_view, real_t p_length) const override;
	virtual Hit _find_point(const Point2 &p_position) const override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_SQUARE; }
	virtual Color _get_inner_marker_color() const override { return theme_cache.marker_color; }

	const LocalVector<LocalVector<Bar>> &_get_bars() const;
	bool _get_marker_place(const Bar &p_bar, Point2 &r_place) const; // Returns `false` if there is no room for one.
	Rect2 _get_visible_rect(const Bar &p_bar) const;

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_stacked(bool p_stacked);
	bool is_stacked() const { return stacked; }

	Rect2 get_bar_rect(const Ref<ChartSeries> &p_series, int p_index) const;
};
