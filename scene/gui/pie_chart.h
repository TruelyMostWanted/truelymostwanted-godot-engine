/**************************************************************************/
/*  pie_chart.h                                                           */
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

// A pie or a ring with one slice for each series (#937).
// Angles go clockwise from the top, as `start_angle_degrees`.
class PieChart : public Chart {
	GDCLASS(PieChart, Chart);

public:
	enum SliceLabel {
		SLICE_LABEL_NONE,
		SLICE_LABEL_PERCENT,
		SLICE_LABEL_VALUE,
		SLICE_LABEL_TITLE,
		SLICE_LABEL_MAX,
	};

protected:
	struct Slice {
		double sum = 0.0;
		double share = 0.0; // 0: the series has no slice.
		double from = 0.0;
		double span = 0.0;
		real_t gap = 0; // What is left free along each side.
		bool tiny = false;
		String text; // Empty if there is no room.
		Rect2 text_rect;

		double get_middle() const { return from + span * 0.5; }
	};

private:
	double start_angle_degrees = 0.0;
	double inner_radius_ratio = 0.0;
	bool counterclockwise = false;
	SliceLabel slice_label = SLICE_LABEL_PERCENT;
	String prefix;
	String suffix;

	// Calculated on demand and kept until something changes.
	mutable LocalVector<Slice> slices; // One for each entry of `series`, also for an empty one.
	mutable int slice_count = 0; // Only those that are drawn.
	mutable Point2 center;
	mutable real_t radius = 1;
	mutable bool slices_dirty = true;

	struct ThemeCache {
		Color marker_color;
		Color empty_color;
		int slice_separation = 0;
	} theme_cache;

	static Vector2 _get_direction(double p_angle) { return Vector2(Math::sin(p_angle), -Math::cos(p_angle)); }
	static double _get_apex_distance(double p_gap, double p_span);
	real_t _get_inner_radius() const { return radius * inner_radius_ratio; }
	String _get_share_text(double p_share) const;
	String _get_slice_text(int p_series) const;
	double _update_sums() const;
	void _update_radius() const;
	void _update_angles(double p_total) const;
	void _update_texts() const;
	void _layout_changed();
	Vector<Point2> _get_outline(const Slice &p_slice, real_t p_inset, int p_count) const;
	void _draw_slice(const Slice &p_slice, const Color &p_color);
	void _draw_circle(const Color &p_color);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_chart() override;
	virtual Hit _find_point(const Point2 &p_position) const override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual String _get_series_text(int p_series) const override;
	virtual String _format_value(double p_value) const override;
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_SQUARE; }
	virtual Color _get_inner_marker_color() const override { return theme_cache.marker_color; }

	const LocalVector<Slice> &_get_slices() const;
	Point2 _get_center() const;
	real_t _get_radius() const;
	Point2 _get_marker_place(const Slice &p_slice) const;
	bool _has_marker_room(const Slice &p_slice) const;

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_start_angle_degrees(double p_start_angle_degrees);
	double get_start_angle_degrees() const { return start_angle_degrees; }

	void set_counterclockwise(bool p_counterclockwise);
	bool is_counterclockwise() const { return counterclockwise; }

	void set_inner_radius_ratio(double p_inner_radius_ratio);
	double get_inner_radius_ratio() const { return inner_radius_ratio; }

	void set_slice_label(SliceLabel p_slice_label);
	SliceLabel get_slice_label() const { return slice_label; }

	void set_prefix(const String &p_prefix);
	String get_prefix() const { return prefix; }

	void set_suffix(const String &p_suffix);
	String get_suffix() const { return suffix; }

	Vector2 get_slice_center(const Ref<ChartSeries> &p_series) const;
};

VARIANT_ENUM_CAST(PieChart::SliceLabel);
