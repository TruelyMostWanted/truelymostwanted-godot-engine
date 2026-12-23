/**************************************************************************/
/*  interval.h                                                            */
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

// Keeps two values in order inside one range, for two values what `Range` is for one (#1316).
class Interval : public Control {
	GDCLASS(Interval, Control);

	double min_value = 0.0;
	double max_value = 100.0;
	double step = 1.0;
	double min_distance = 0.0;
	double lower_value = 0.0;
	double upper_value = 100.0;
	bool exp_edit = false;

	// Both values as they were set. A scene file sets one property after the other, so a value may stop at a limit that is
	// only the default. Used until the control enters the scene tree for the first time.
	struct Requested {
		double lower = 0.0;
		double upper = 100.0;
		bool upper_last = true;
		bool active = true;
	} requested;

	double _snap_to_step(double p_value) const;
	double _snap(double p_value) const;
	double _get_step_distance() const;
	double _get_curve_start() const;
	void _fit(double &r_lower, double &r_upper, bool p_keep_upper) const;
	void _apply(double p_lower, double p_upper, bool p_emit_signals);
	void _set_both(double p_lower, double p_upper, bool p_upper_last, bool p_emit_signals);
	void _range_changed();
	PackedStringArray _get_linked_undo_properties(const String &p_property, const Variant &p_new_value) const;

protected:
	virtual void _values_changed(double p_lower, double p_upper);
	double _get_inner_limit(bool p_upper) const;
	void _notification(int p_what);
	static void _bind_methods();

	GDVIRTUAL2(_values_changed, double, double)

public:
	void set_min_value(double p_minimum);
	double get_min_value() const;
	void set_max_value(double p_maximum);
	double get_max_value() const;
	void set_step(double p_step);
	double get_step() const;
	void set_exp_edit(bool p_enabled);
	bool is_exp_edit() const;
	void set_min_distance(double p_distance);
	double get_min_distance() const;
	void set_lower_value(double p_value);
	double get_lower_value() const;
	void set_upper_value(double p_value);
	double get_upper_value() const;

	void set_values(double p_lower, double p_upper);
	void set_values_no_signal(double p_lower, double p_upper);

	double ratio_from_value(double p_value) const;
	double ratio_to_value(double p_ratio) const;

	PackedStringArray get_configuration_warnings() const override;
};
