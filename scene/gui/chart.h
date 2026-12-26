/**************************************************************************/
/*  chart.h                                                               */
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

#include "core/templates/hash_set.h"
#include "scene/gui/control.h"
#include "scene/resources/chart_series.h"

class ChartLegend;

// What all kinds of charts share (#937): the series with their colors and markers, the tooltip and the texts of the screen reader.
// A kind draws its data in `_draw_chart()`, finds it in `_find_point()`, and says how values, places and the sign of the legend look.
class Chart : public Control {
	GDCLASS(Chart, Control);

	friend class ChartLegend;

public:
	static constexpr int SERIES_COLOR_COUNT = 8;

protected:
	enum LegendSign {
		LEGEND_SIGN_LINE,
		LEGEND_SIGN_MARKER,
		LEGEND_SIGN_SQUARE,
	};

	// One point, bar or slice. Both numbers are places in their lists, -1 is nothing.
	struct Hit {
		int series = -1;
		int point = -1;

		bool is_valid() const { return series >= 0; }
		bool operator==(const Hit &p_other) const { return series == p_other.series && point == p_other.point; }
		bool operator!=(const Hit &p_other) const { return !(*this == p_other); }
	};

private:
	Vector<Ref<ChartSeries>> series;
	HashSet<ChartLegend *> legends;
	Point2 mouse_position;
	Hit hovered;
	bool mouse_inside = false;

	struct ThemeCache {
		Color series_color[SERIES_COLOR_COUNT];
		Color font_color;
		Ref<StyleBox> panel;
		Ref<Font> font;
		int font_size = 0;
		int marker_size = 0;
	} theme_cache;

	void _update_legends();
	Size2 _get_legend_sign_size() const;
	void _draw_legend_sign(CanvasItem *p_item, const Rect2 &p_rect, int p_series) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual String _get_accessibility_name() const override;

	// The hooks of each kind.
	virtual void _draw_chart() = 0;
	virtual Hit _find_point(const Point2 &p_position) const = 0;
	virtual String _get_point_text(const Hit &p_hit) const = 0; // The tooltip, see `_format_point()`.
	virtual LegendSign _get_legend_sign() const = 0;
	virtual Color _get_inner_marker_color() const { return Color(); } // For LEGEND_SIGN_SQUARE.
	virtual ChartSeries::Marker _get_single_marker() const { return ChartSeries::MARKER_NONE; } // With one series and MARKER_AUTOMATIC.
	virtual String _format_value(double p_value) const { return _format_number(p_value); }
	virtual String _get_series_text(int p_series) const; // One series for the screen reader.
	virtual void _data_changed(); // A series, or the list of them.

	// For the kinds. `p_series` is a place in the list, whose entry must not be empty.
	const Vector<Ref<ChartSeries>> &_get_series_list() const { return series; }
	Color _get_color(int p_series) const;
	ChartSeries::Marker _get_marker(int p_series) const;
	const Hit &_get_hovered() const { return hovered; }
	int _get_series_count() const; // Without the empty entries.
	int _get_series_number(int p_series) const; // Among the entries that are not empty. The same series twice has one number.
	String _format_point(const Hit &p_hit, const String &p_place) const;
	static String _format_number(double p_value);

	const Color &_get_font_color() const { return theme_cache.font_color; }
	const Ref<StyleBox> &_get_panel() const { return theme_cache.panel; }
	const Ref<Font> &_get_font() const { return theme_cache.font; }
	int _get_font_size() const { return theme_cache.font_size; }
	int _get_marker_size() const { return MAX(theme_cache.marker_size, 0); }
	static void _draw_marker(CanvasItem *p_item, const Point2 &p_center, ChartSeries::Marker p_marker, real_t p_size, const Color &p_color);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual String get_tooltip(const Point2 &p_pos) const override;

	void set_series(const TypedArray<ChartSeries> &p_series);
	TypedArray<ChartSeries> get_series() const;

	void add_series(const Ref<ChartSeries> &p_series);
	void remove_series(const Ref<ChartSeries> &p_series);
	Color get_series_color(const Ref<ChartSeries> &p_series) const;
	Ref<ChartSeries> get_series_at_position(const Point2 &p_position) const;

	~Chart();
};
