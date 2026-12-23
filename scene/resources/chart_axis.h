/**************************************************************************/
/*  chart_axis.h                                                          */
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

// The settings of one axis of a chart (#937): range, grid and labels. It only holds them: the chart calculates its own range from them,
// because two charts may share one axis.
class ChartAxis : public Resource {
	GDCLASS(ChartAxis, Resource);

	String title;
	String prefix;
	String suffix;
	Callable label_callback; // Never saved.
	double min_value = 0.0;
	double max_value = 1.0;
	double tick_step = 0.0; // 0: automatic.
	bool auto_min = true;
	bool auto_max = true;
	bool grid_visible = true;
	bool labels_visible = true;

	template <typename T>
	void _change(T &r_setting, const T &p_value) {
		if (r_setting != p_value) {
			r_setting = p_value;
			emit_changed();
		}
	}

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_title(const String &p_title);
	String get_title() const { return title; }

	void set_auto_min(bool p_auto_min);
	bool is_auto_min() const { return auto_min; }

	void set_min_value(double p_min_value);
	double get_min_value() const { return min_value; }

	void set_auto_max(bool p_auto_max);
	bool is_auto_max() const { return auto_max; }

	void set_max_value(double p_max_value);
	double get_max_value() const { return max_value; }

	void set_tick_step(double p_tick_step);
	double get_tick_step() const { return tick_step; }

	void set_prefix(const String &p_prefix);
	String get_prefix() const { return prefix; }

	void set_suffix(const String &p_suffix);
	String get_suffix() const { return suffix; }

	void set_label_callback(const Callable &p_label_callback);
	Callable get_label_callback() const { return label_callback; }

	void set_grid_visible(bool p_grid_visible);
	bool is_grid_visible() const { return grid_visible; }

	void set_labels_visible(bool p_labels_visible);
	bool are_labels_visible() const { return labels_visible; }
};
