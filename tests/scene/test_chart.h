/**************************************************************************/
/*  test_chart.h                                                          */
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

#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/gui/chart.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

// A small kind of chart for the tests: point `i` of series `s` is a square of 10 pixels at (20 * i, 20 * s).
class ChartTestKind : public Chart {
	GDCLASS(ChartTestKind, Chart);

protected:
	virtual void _draw_chart() override {
		draw_count++;
		drawn_hover = _get_hovered();
	}

	virtual Hit _find_point(const Point2 &p_position) const override {
		Hit hit;
		for (int i = 0; i < _get_series_list().size(); i++) {
			const Ref<ChartSeries> &entry = _get_series_list()[i];
			for (int j = 0; entry.is_valid() && j < entry->get_point_count(); j++) {
				if (Rect2(20 * j, 20 * i, 10, 10).has_point(p_position)) {
					hit.series = i;
					hit.point = j;
				}
			}
		}
		return hit;
	}

	virtual String _get_point_text(const Hit &p_hit) const override { return _format_point(p_hit, itos(p_hit.point)); }
	virtual LegendSign _get_legend_sign() const override { return LegendSign(sign); }

public:
	int sign = LEGEND_SIGN_LINE;
	int draw_count = 0;
	Hit drawn_hover;

	ChartSeries::Marker get_marker_of(int p_series) const { return _get_marker(p_series); }
	String get_screen_reader_text() const { return _get_accessibility_name(); }
	int get_text_size() const { return _get_font_size(); }

	static ChartTestKind *create() {
		if (!ClassDB::class_exists("ChartTestKind")) {
			GDREGISTER_CLASS(ChartTestKind);
		}
		ChartTestKind *chart = memnew(ChartTestKind);
		SceneTree::get_singleton()->get_root()->add_child(chart);
		chart->set_size(Size2(200, 100));
		MessageQueue::get_singleton()->flush();
		return chart;
	}

	static Ref<ChartSeries> create_series(const String &p_title, const PackedFloat64Array &p_values = PackedFloat64Array()) {
		Ref<ChartSeries> series;
		series.instantiate();
		series->set_title(p_title);
		series->set_values(p_values);
		return series;
	}
};
