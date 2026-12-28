/**************************************************************************/
/*  line_chart_edit.h                                                     */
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

#include "scene/gui/line_chart.h"

// A line chart in which the player adds, moves and deletes the points of one series (#937).
// Mouse, finger, keys and gamepad share one move: it starts at a selected point, writes each step into the series and can be taken back.
class LineChartEdit : public LineChart {
	GDCLASS(LineChartEdit, LineChart);

public:
	enum {
		NO_POINT = -1,
	};

private:
	// Who holds the selected point. From 0 on: the index of a finger.
	static constexpr int POINTER_NONE = -2;
	static constexpr int POINTER_MOUSE = -1;

	bool editable = true;
	bool values_only = false;
	int edited_series = 0;
	double x_snap = 0.0;
	double value_snap = 0.0;
	FocusMode focus_mode_before = FOCUS_ALL; // Read-only takes no focus.

	int selected = NO_POINT;
	ObjectID selected_series; // Another series at the same place ends the selection.
	bool touched = false; // Selected by a finger: shows the area it can grab.

	int pointer = POINTER_NONE;
	Point2 pointer_start;

	struct Move {
		bool active = false; // Also with keys. A pressed point only moves after a few pixels.
		bool told = false; // `edit_started` was emitted, so `edit_ended` must follow.
		Ref<ChartSeries> series;
		Ref<ChartSeries> before; // Copies of the points: at the start, and as the last step has left them.
		Ref<ChartSeries> expected;
		DataRange range; // Stands still during the move.
		double start_x = 0.0;
		double start_value = 0.0;
		double min_x = 0.0; // The neighbors, or the edge of the range.
		double max_x = 0.0;
		double min_step_x = 0.0; // Up to here a step counts. The one behind a neighbor does, and ends at the neighbor.
		double max_step_x = 0.0;
	} move;

	// A tap beside a point. Not every platform reports a double tap.
	int tap_index = -1;
	Point2 tap_place; // On the screen: while the page scrolls, the chart moves with the finger.
	uint64_t tap_time = 0;

	double gamepad_delay = 0.0;

	struct ThemeCache {
		Color selected_color;
		Ref<StyleBox> focus;
		int grab_size = 0;
	} theme_cache;

	static Ref<ChartSeries> _copy_points(const Ref<ChartSeries> &p_series);
	static bool _has_same_points(const Ref<ChartSeries> &p_a, const Ref<ChartSeries> &p_b);
	static double _get_snapped(double p_number, double p_step, double p_min, double p_max);
	static double _get_next_step(double p_number, int p_direction, double p_step, double p_small_step, double p_min, double p_max);

	Ref<ChartSeries> _get_entry() const; // Empty if the player cannot edit it.
	bool _can_edit() const { return editable && _get_entry().is_valid(); }
	bool _can_change_count() const { return _can_edit() && !values_only; }
	bool _can_add() const;
	bool _is_point_shown(const Ref<ChartSeries> &p_series, int p_point) const;
	int _get_point_at(const Point2 &p_position) const;
	real_t _get_reach() const { return MAX(theme_cache.grab_size, 8) * 0.5; }

	void _set_selected(int p_point, bool p_touched = false);
	void _choose_point(int p_point, bool p_touched = false);
	void _update_selected();

	void _start_move();
	void _move_to(double p_x, double p_value);
	void _end_move(bool p_put_back = false); // Lets go of the point, also without a move.
	void _add_point(double p_x, double p_value, bool p_touched = false);
	void _remove_point(int p_point);

	bool _press(int p_pointer, const Point2 &p_position, bool p_double);
	void _drag(const Point2 &p_position);
	bool _input_touch(const Ref<InputEvent> &p_event);
	bool _input_action(const Ref<InputEvent> &p_event);
	bool _step(const Vector2i &p_direction);
	void _draw_value();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _data_changed() override;
	virtual void _draw_data() override;
	virtual String _get_point_text(const Hit &p_hit) const override;
	virtual DataRange _get_data_range() const override { return move.active ? move.range : LineChart::_get_data_range(); }
	virtual Color _get_line_color(int p_series) const override;
	virtual ChartSeries::Marker _get_line_marker(int p_series) const override;
	virtual ChartSeries::Marker _get_single_marker() const override { return _get_entry().is_valid() ? ChartSeries::MARKER_CIRCLE : ChartSeries::MARKER_NONE; }
	virtual bool _has_all_markers(int p_series) const override { return p_series == edited_series; }

	bool _is_moving() const { return move.active; }

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }

	void set_edited_series(int p_edited_series);
	int get_edited_series() const { return edited_series; }

	void set_values_only(bool p_values_only);
	bool is_values_only() const { return values_only; }

	void set_x_snap(double p_x_snap);
	double get_x_snap() const { return x_snap; }

	void set_value_snap(double p_value_snap);
	double get_value_snap() const { return value_snap; }

	void select_point(int p_index);
	int get_selected_point() const { return selected; }
	void add_point_after_selected();
	void remove_selected_point();

	LineChartEdit();
};
