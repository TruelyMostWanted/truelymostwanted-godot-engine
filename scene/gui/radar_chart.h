/**************************************************************************/
/*  radar_chart.h                                                         */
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

// One shape for each series, on axes that start in the center (#937).
// The first axis points up, the others follow clockwise.
class RadarChart : public Chart {
	GDCLASS(RadarChart, Chart);

protected:
	struct AxisName {
		String text; // Empty if the axis has no name, or no room for it.
		Rect2 rect;
		bool trimmed = false;
	};

	// Everything but the series.
	struct View {
		int axis_count = 0;
		bool has_data = false;
		Point2 center;
		real_t radius = 1;
		double min = 0.0;
		double max = 1.0;
		LocalVector<AxisName> names; // One for each axis.
		LocalVector<double> rings;
		LocalVector<String> labels; // One for each ring, or empty.
		LocalVector<real_t> label_widths;
	};

	typedef LocalVector<Vector<Point2>> Lines;

private:
	PackedStringArray axis_titles;
	Ref<ChartAxis> value_axis;
	bool filled = true;

	// Calculated on demand and kept until something changes.
	mutable View view;
	mutable bool view_dirty = true;
	mutable bool text_failed = false;

	struct ThemeCache {
		Color grid_color;
		Color axis_color;
		Color title_color;
		int grid_separation = 0;
		int fill_opacity = 0;
		int line_width = 0;
	} theme_cache;

	bool _is_range_wrong() const { return !value_axis->is_auto_min() && !value_axis->is_auto_max() && value_axis->get_min_value() >= value_axis->get_max_value(); }
	int _get_line_width() const { return MAX(theme_cache.line_width, 1); }
	int _get_label_font_size() const { return MAX(int(Math::round(_get_font_size() * 0.8)), 1); } // As in the MOCKUP, smaller than the names.
	Vector2 _get_direction(int p_axis) const;
	Point2 _get_place(int p_axis, double p_value) const;
	Point2 _get_shown_place(int p_axis, double p_value) const { return _get_place(p_axis, CLAMP(p_value, view.min, view.max)); }
	String _get_axis_name(int p_axis) const;

	void _axis_changed();
	void _update_circle() const;
	void _update_labels() const;
	bool _do_labels_fit() const;
	void _update_rings(double p_lowest, double p_highest) const;
	void _draw_grid();
	void _draw_texts();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_chart() override;
	virtual Hit _find_point(const Point2 &p_position) const override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual String _get_series_text(int p_series) const override;
	virtual String _format_value(double p_value) const override;
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_LINE; }

	const View &_get_view() const;
	Lines _get_lines(int p_series) const; // One for each run of values without a gap. A whole shape ends where it starts.
	Vector<Point2> _get_area(const Lines &p_lines) const; // Three places for each triangle.

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_axis_titles(const PackedStringArray &p_axis_titles);
	PackedStringArray get_axis_titles() const { return axis_titles; }

	void set_value_axis(const Ref<ChartAxis> &p_value_axis);
	Ref<ChartAxis> get_value_axis() const { return value_axis; }

	void set_filled(bool p_filled);
	bool is_filled() const { return filled; }

	Vector2 chart_to_local(int p_axis, double p_value) const;

	RadarChart();
};
