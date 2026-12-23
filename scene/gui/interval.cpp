/**************************************************************************/
/*  interval.cpp                                                          */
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

#include "interval.h"

#include "core/object/class_db.h"
#include "scene/gui/range.h"

// Rounds like `Range`, without the limits.
double Interval::_snap_to_step(double p_value) const {
	if (Math::abs(min_value) > step * 1e14) {
		// The minimum is too big to count the steps from it.
		return Range::_snapped_r128(p_value, step);
	}
	return Range::_snapped_r128(p_value - min_value, step) + min_value;
}

// Moves a value into the range and to the nearest step. `max_value` counts as a step, even if the steps do not fit.
double Interval::_snap(double p_value) const {
	const double value = CLAMP(p_value, min_value, max_value);
	if (step <= 0.0) {
		return value;
	}
	const double snapped = _snap_to_step(value);
	if (snapped > max_value - step * 1e-6 || max_value - value <= Math::abs(value - snapped)) {
		return max_value;
	}
	// Adding the minimum is not exact: 0.1 + 0.2 is a little more than 0.3, but a saved 0.3 must stay 0.3.
	if (min_value != 0.0 && snapped != Math::round(snapped) && Math::abs(value - snapped) <= 1e-15 * MAX(Math::abs(value), Math::abs(min_value))) {
		return value;
	}
	return MAX(snapped, min_value);
}

// The minimum distance in whole steps.
double Interval::_get_step_distance() const {
	if (step <= 0.0 || min_distance <= 0.0) {
		return min_distance;
	}
	return Math::ceil(min_distance / step - 1e-9) * step;
}

// Where the curve of the uneven scale starts, or 0 if the scale is even.
double Interval::_get_curve_start() const {
	if (!exp_edit || min_value < 0.0) {
		return 0.0;
	}
	double start = min_value;
	if (start == 0.0) {
		start = step > 0.0 ? step : max_value / 1000.0;
	}
	return start < max_value ? start : 0.0;
}

// Makes two values valid: inside the range, on steps, in order and far enough from each other.
// If they are too close, one stays and the other one moves away. At the end of the range, both move.
// Before the scene tree, the order of setting must not matter, so there it is always the upper value that moves away.
void Interval::_fit(double &r_lower, double &r_upper, bool p_keep_upper) const {
	r_lower = _snap(r_lower);
	r_upper = _snap(r_upper);
	if (r_lower > r_upper) {
		if (p_keep_upper) {
			r_lower = r_upper;
		} else {
			r_upper = r_lower;
		}
	}

	const double distance = _get_step_distance();
	if (distance <= 0.0) {
		return;
	}
	if (distance >= max_value - min_value) {
		r_lower = min_value;
		r_upper = max_value;
		return;
	}
	const double tolerance = (step > 0.0 ? step : distance) * 1e-6;
	if (r_upper - r_lower >= distance - tolerance) {
		return;
	}

	if (p_keep_upper && !requested.active) {
		r_lower = r_upper - distance;
		if (r_lower < min_value + tolerance) {
			r_lower = min_value;
			r_upper = MAX(r_upper, min_value + distance);
		}
	} else {
		r_upper = r_lower + distance;
		if (r_upper > max_value - tolerance) {
			r_upper = max_value;
			r_lower = MIN(r_lower, max_value - distance);
		}
	}
	if (step <= 0.0) {
		return;
	}

	// Only `max_value` can be beside the steps. Then the distance grows to the next step.
	double snapped = _snap_to_step(r_lower);
	if (snapped > r_lower + tolerance) {
		snapped = _snap_to_step(r_lower - step);
	}
	if (snapped < r_lower - tolerance) {
		r_lower = MAX(snapped, min_value);
	}
	if (r_upper < max_value) {
		r_upper = _snap(r_upper);
	}
}

// Both values are set before anybody hears of it.
void Interval::_apply(double p_lower, double p_upper, bool p_emit_signals) {
	const bool lower_changed = p_lower != lower_value;
	const bool upper_changed = p_upper != upper_value;
	if (!lower_changed && !upper_changed) {
		return;
	}
	lower_value = p_lower;
	upper_value = p_upper;
	queue_accessibility_update();
	queue_redraw();

	if (!is_inside_tree()) {
		return;
	}
	_values_changed(lower_value, upper_value);
	if (!p_emit_signals) {
		return;
	}
	if (lower_changed) {
		emit_signal(SNAME("lower_value_changed"), lower_value);
	}
	if (upper_changed) {
		emit_signal(SNAME("upper_value_changed"), upper_value);
	}
	emit_signal(SNAME("values_changed"), lower_value, upper_value);
}

void Interval::_set_both(double p_lower, double p_upper, bool p_upper_last, bool p_emit_signals) {
	if (requested.active) {
		requested.lower = p_lower;
		requested.upper = p_upper;
		requested.upper_last = p_upper_last;
	}
	_fit(p_lower, p_upper, !p_upper_last);
	_apply(p_lower, p_upper, p_emit_signals);
}

// Call after each change of the range, the step or the distance.
void Interval::_range_changed() {
	double lower = requested.active ? requested.lower : lower_value;
	double upper = requested.active ? requested.upper : upper_value;
	_fit(lower, upper, requested.active && !requested.upper_last);
	queue_accessibility_update();
	queue_redraw();
	_apply(lower, upper, true);
}

void Interval::_values_changed(double p_lower, double p_upper) {
	GDVIRTUAL_CALL(_values_changed, p_lower, p_upper);
}

// How far a value can go towards the other one. That one and the minimum distance, in whole steps, are the limit.
double Interval::_get_inner_limit(bool p_upper) const {
	double lower = p_upper ? lower_value : max_value;
	double upper = p_upper ? min_value : upper_value;
	_fit(lower, upper, !p_upper);
	return p_upper ? upper : lower;
}

void Interval::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			requested.active = false;
		} break;
	}
}

void Interval::set_min_value(double p_minimum) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_minimum), "The minimum value must be a finite number.");
	if (min_value == p_minimum) {
		return;
	}
	min_value = p_minimum;
	max_value = MAX(max_value, min_value);
	update_configuration_warnings();
	_range_changed();
}

double Interval::get_min_value() const {
	return min_value;
}

void Interval::set_max_value(double p_maximum) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_maximum), "The maximum value must be a finite number.");
	const double maximum = MAX(p_maximum, min_value);
	if (max_value == maximum) {
		return;
	}
	max_value = maximum;
	_range_changed();
}

double Interval::get_max_value() const {
	return max_value;
}

void Interval::set_step(double p_step) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_step), "The step must be a finite number.");
	const double new_step = MAX(p_step, 0.0);
	if (step == new_step) {
		return;
	}
	step = new_step;
	_range_changed();
}

double Interval::get_step() const {
	return step;
}

void Interval::set_exp_edit(bool p_enabled) {
	if (exp_edit == p_enabled) {
		return;
	}
	exp_edit = p_enabled;
	update_configuration_warnings();
	queue_accessibility_update();
	queue_redraw();
}

bool Interval::is_exp_edit() const {
	return exp_edit;
}

void Interval::set_min_distance(double p_distance) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_distance), "The minimum distance must not be NAN.");
	const double distance = MAX(p_distance, 0.0);
	if (min_distance == distance) {
		return;
	}
	min_distance = distance;
	_range_changed();
}

double Interval::get_min_distance() const {
	return min_distance;
}

void Interval::set_lower_value(double p_value) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value), "The lower value must not be NAN.");
	_set_both(p_value, requested.active ? requested.upper : upper_value, false, true);
}

double Interval::get_lower_value() const {
	return lower_value;
}

void Interval::set_upper_value(double p_value) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_value), "The upper value must not be NAN.");
	_set_both(requested.active ? requested.lower : lower_value, p_value, true, true);
}

double Interval::get_upper_value() const {
	return upper_value;
}

void Interval::set_values(double p_lower, double p_upper) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_lower) || Math::is_nan(p_upper), "The values must not be NAN.");
	ERR_FAIL_COND_MSG(p_lower > p_upper, vformat("The lower value %s must not be above the upper value %s.", p_lower, p_upper));
	_set_both(p_lower, p_upper, true, true);
}

void Interval::set_values_no_signal(double p_lower, double p_upper) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_lower) || Math::is_nan(p_upper), "The values must not be NAN.");
	ERR_FAIL_COND_MSG(p_lower > p_upper, vformat("The lower value %s must not be above the upper value %s.", p_lower, p_upper));
	_set_both(p_lower, p_upper, true, false);
}

double Interval::ratio_from_value(double p_value) const {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_value), 0.0, "The value must not be NAN.");
	if (max_value <= min_value) {
		return 0.0;
	}
	const double value = CLAMP(p_value, min_value, max_value);
	const double start = _get_curve_start();
	if (start > 0.0) {
		return value <= start ? 0.0 : CLAMP(Math::log(value / start) / Math::log(max_value / start), 0.0, 1.0);
	}
	return (value - min_value) / (max_value - min_value);
}

double Interval::ratio_to_value(double p_ratio) const {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_ratio), min_value, "The ratio must not be NAN.");
	if (p_ratio <= 0.0) {
		return min_value;
	}
	if (p_ratio >= 1.0) {
		return max_value;
	}
	const double start = _get_curve_start();
	if (start > 0.0) {
		return _snap(start * Math::pow(max_value / start, p_ratio));
	}
	return _snap(min_value + (max_value - min_value) * p_ratio);
}

PackedStringArray Interval::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();

	if (exp_edit && min_value < 0.0) {
		warnings.push_back(RTR("If \"Exp Edit\" is enabled, \"Min Value\" must be greater or equal to 0."));
	}

	return warnings;
}

// Undo in the inspector sets these back too, in this order. `ADD_LINKED_PROPERTY` would not reach the classes that inherit this one.
PackedStringArray Interval::_get_linked_undo_properties(const String &p_property, const Variant &p_new_value) const {
	PackedStringArray properties;
	if (p_property == "min_value") {
		properties.push_back("max_value");
	}
	if (p_property == "min_value" || p_property == "max_value" || p_property == "step" || p_property == "min_distance") {
		// The lower value twice: the first time it may stop at the upper value, which is not back yet.
		properties.push_back("lower_value");
		properties.push_back("upper_value");
		properties.push_back("lower_value");
	}
	return properties;
}

void Interval::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min_value", "minimum"), &Interval::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &Interval::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "maximum"), &Interval::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &Interval::get_max_value);
	ClassDB::bind_method(D_METHOD("set_step", "step"), &Interval::set_step);
	ClassDB::bind_method(D_METHOD("get_step"), &Interval::get_step);
	ClassDB::bind_method(D_METHOD("set_exp_edit", "enabled"), &Interval::set_exp_edit);
	ClassDB::bind_method(D_METHOD("is_exp_edit"), &Interval::is_exp_edit);
	ClassDB::bind_method(D_METHOD("set_min_distance", "distance"), &Interval::set_min_distance);
	ClassDB::bind_method(D_METHOD("get_min_distance"), &Interval::get_min_distance);
	ClassDB::bind_method(D_METHOD("set_lower_value", "value"), &Interval::set_lower_value);
	ClassDB::bind_method(D_METHOD("get_lower_value"), &Interval::get_lower_value);
	ClassDB::bind_method(D_METHOD("set_upper_value", "value"), &Interval::set_upper_value);
	ClassDB::bind_method(D_METHOD("get_upper_value"), &Interval::get_upper_value);
	ClassDB::bind_method(D_METHOD("set_values", "lower", "upper"), &Interval::set_values);
	ClassDB::bind_method(D_METHOD("set_values_no_signal", "lower", "upper"), &Interval::set_values_no_signal);
	ClassDB::bind_method(D_METHOD("ratio_from_value", "value"), &Interval::ratio_from_value);
	ClassDB::bind_method(D_METHOD("ratio_to_value", "ratio"), &Interval::ratio_to_value);
	ClassDB::bind_method(D_METHOD("_get_linked_undo_properties", "for_property", "for_value"), &Interval::_get_linked_undo_properties);

	ADD_SIGNAL(MethodInfo("lower_value_changed", PropertyInfo(Variant::FLOAT, "value")));
	ADD_SIGNAL(MethodInfo("upper_value_changed", PropertyInfo(Variant::FLOAT, "value")));
	ADD_SIGNAL(MethodInfo("values_changed", PropertyInfo(Variant::FLOAT, "lower"), PropertyInfo(Variant::FLOAT, "upper")));

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "step"), "set_step", "get_step");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "exp_edit"), "set_exp_edit", "is_exp_edit");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_distance"), "set_min_distance", "get_min_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lower_value"), "set_lower_value", "get_lower_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "upper_value"), "set_upper_value", "get_upper_value");

	// This class cannot be instantiated, so the documentation and the editor cannot find the defaults themselves.
	ADD_PROPERTY_DEFAULT("min_value", 0.0);
	ADD_PROPERTY_DEFAULT("max_value", 100.0);
	ADD_PROPERTY_DEFAULT("step", 1.0);
	ADD_PROPERTY_DEFAULT("exp_edit", false);
	ADD_PROPERTY_DEFAULT("min_distance", 0.0);
	ADD_PROPERTY_DEFAULT("lower_value", 0.0);
	ADD_PROPERTY_DEFAULT("upper_value", 100.0);

	GDVIRTUAL_BIND(_values_changed, "lower", "upper");
}
