/**************************************************************************/
/*  chart_legend.h                                                        */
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

#include "scene/gui/control.h"

class Chart;

// Sign and title of every series of one chart (#937). The chart tells it about each change and draws the signs.
class ChartLegend : public Control {
	GDCLASS(ChartLegend, Control);

	friend class Chart;

	struct Entry {
		int series = 0; // Its place in the list of the chart.
		String title;
		Rect2 rect; // From left to right, also for languages written from right to left.
	};

	ObjectID chart_id;
	bool vertical = false;

	struct ThemeCache {
		Color font_color;
		Ref<Font> font;
		int font_size = 0;
		int h_separation = 0;
		int v_separation = 0;
	} theme_cache;

	real_t _get_title_offset() const;
	LocalVector<Entry> _get_entries() const;
	void _chart_changed();
	void _chart_deleted();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	virtual Size2 get_minimum_size() const override;
	PackedStringArray get_configuration_warnings() const override;

	void set_chart(Chart *p_chart);
	Chart *get_chart() const;

	void set_vertical(bool p_vertical);
	bool is_vertical() const { return vertical; }

	ChartLegend();
	~ChartLegend();
};
