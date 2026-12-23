/**************************************************************************/
/*  chart_axis.cpp                                                        */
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

#include "chart_axis.h"

#include "core/object/class_db.h"

void ChartAxis::set_title(const String &p_title) {
	if (title == p_title) {
		return;
	}
	title = p_title;
	emit_changed();
}

void ChartAxis::set_auto_min(bool p_auto_min) {
	if (auto_min == p_auto_min) {
		return;
	}
	auto_min = p_auto_min;
	notify_property_list_changed();
	emit_changed();
}

void ChartAxis::set_min_value(double p_min_value) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_min_value), "The min_value of a ChartAxis must be a finite number.");
	if (min_value == p_min_value) {
		return;
	}
	min_value = p_min_value;
	emit_changed();
}

void ChartAxis::set_auto_max(bool p_auto_max) {
	if (auto_max == p_auto_max) {
		return;
	}
	auto_max = p_auto_max;
	notify_property_list_changed();
	emit_changed();
}

void ChartAxis::set_max_value(double p_max_value) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_max_value), "The max_value of a ChartAxis must be a finite number.");
	if (max_value == p_max_value) {
		return;
	}
	max_value = p_max_value;
	emit_changed();
}

void ChartAxis::set_tick_step(double p_tick_step) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_tick_step) || p_tick_step < 0.0, "The tick_step of a ChartAxis must be 0 or a finite number above 0.");
	if (tick_step == p_tick_step) {
		return;
	}
	tick_step = p_tick_step;
	emit_changed();
}

void ChartAxis::set_prefix(const String &p_prefix) {
	if (prefix == p_prefix) {
		return;
	}
	prefix = p_prefix;
	emit_changed();
}

void ChartAxis::set_suffix(const String &p_suffix) {
	if (suffix == p_suffix) {
		return;
	}
	suffix = p_suffix;
	emit_changed();
}

void ChartAxis::set_label_callback(const Callable &p_label_callback) {
	if (label_callback == p_label_callback) {
		return;
	}
	label_callback = p_label_callback;
	emit_changed();
}

void ChartAxis::set_grid_visible(bool p_grid_visible) {
	if (grid_visible == p_grid_visible) {
		return;
	}
	grid_visible = p_grid_visible;
	emit_changed();
}

void ChartAxis::set_labels_visible(bool p_labels_visible) {
	if (labels_visible == p_labels_visible) {
		return;
	}
	labels_visible = p_labels_visible;
	emit_changed();
}

void ChartAxis::_validate_property(PropertyInfo &p_property) const {
	if ((auto_min && p_property.name == "min_value") || (auto_max && p_property.name == "max_value")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void ChartAxis::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_title", "title"), &ChartAxis::set_title);
	ClassDB::bind_method(D_METHOD("get_title"), &ChartAxis::get_title);
	ClassDB::bind_method(D_METHOD("set_auto_min", "auto_min"), &ChartAxis::set_auto_min);
	ClassDB::bind_method(D_METHOD("is_auto_min"), &ChartAxis::is_auto_min);
	ClassDB::bind_method(D_METHOD("set_min_value", "min_value"), &ChartAxis::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &ChartAxis::get_min_value);
	ClassDB::bind_method(D_METHOD("set_auto_max", "auto_max"), &ChartAxis::set_auto_max);
	ClassDB::bind_method(D_METHOD("is_auto_max"), &ChartAxis::is_auto_max);
	ClassDB::bind_method(D_METHOD("set_max_value", "max_value"), &ChartAxis::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &ChartAxis::get_max_value);
	ClassDB::bind_method(D_METHOD("set_tick_step", "tick_step"), &ChartAxis::set_tick_step);
	ClassDB::bind_method(D_METHOD("get_tick_step"), &ChartAxis::get_tick_step);
	ClassDB::bind_method(D_METHOD("set_prefix", "prefix"), &ChartAxis::set_prefix);
	ClassDB::bind_method(D_METHOD("get_prefix"), &ChartAxis::get_prefix);
	ClassDB::bind_method(D_METHOD("set_suffix", "suffix"), &ChartAxis::set_suffix);
	ClassDB::bind_method(D_METHOD("get_suffix"), &ChartAxis::get_suffix);
	ClassDB::bind_method(D_METHOD("set_grid_visible", "grid_visible"), &ChartAxis::set_grid_visible);
	ClassDB::bind_method(D_METHOD("is_grid_visible"), &ChartAxis::is_grid_visible);
	ClassDB::bind_method(D_METHOD("set_labels_visible", "labels_visible"), &ChartAxis::set_labels_visible);
	ClassDB::bind_method(D_METHOD("are_labels_visible"), &ChartAxis::are_labels_visible);
	ClassDB::bind_method(D_METHOD("set_label_callback", "label_callback"), &ChartAxis::set_label_callback);
	ClassDB::bind_method(D_METHOD("get_label_callback"), &ChartAxis::get_label_callback);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_min"), "set_auto_min", "is_auto_min");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_max"), "set_auto_max", "is_auto_max");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tick_step", PROPERTY_HINT_RANGE, "0,1000,0.001,or_greater,hide_control"), "set_tick_step", "get_tick_step");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "prefix"), "set_prefix", "get_prefix");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "suffix"), "set_suffix", "get_suffix");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "grid_visible"), "set_grid_visible", "is_grid_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "labels_visible"), "set_labels_visible", "are_labels_visible");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "label_callback", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_label_callback", "get_label_callback");
}
