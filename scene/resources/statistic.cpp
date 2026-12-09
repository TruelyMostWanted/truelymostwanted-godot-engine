/**************************************************************************/
/*  statistic.cpp                                                         */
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

#include "statistic.h"

#include "core/object/class_db.h"

void Statistic::set_id(const StringName &p_id) {
	id = p_id;
	emit_changed();
}

void Statistic::set_display_name(const String &p_display_name) {
	display_name = p_display_name;
	emit_changed();
}

void Statistic::set_description(const String &p_description) {
	description = p_description;
	emit_changed();
}

void Statistic::set_value_type(Type p_value_type) {
	ERR_FAIL_INDEX(int(p_value_type), 2);
	value_type = p_value_type;
	emit_changed();
}

void Statistic::set_default_value(double p_value) {
	default_value = p_value;
	emit_changed();
}

void Statistic::set_min_value(double p_value) {
	min_value = p_value;
	emit_changed();
}

void Statistic::set_max_value(double p_value) {
	max_value = p_value;
	emit_changed();
}

void Statistic::set_step(double p_step) {
	step = Math::is_nan(p_step) ? 0.0 : MAX(0.0, p_step);
	emit_changed();
}

void Statistic::set_increment_only(bool p_increment_only) {
	increment_only = p_increment_only;
	emit_changed();
}

bool Statistic::convert_value(const Variant &p_value, Variant &r_value) const {
	// A whole step stays in integer math, so large counters keep every digit.
	const bool whole_step = step >= 2.0 && step <= 4503599627370496.0 && step == Math::floor(step);
	if (p_value.get_type() == Variant::INT && value_type == TYPE_INT && (step <= 1.0 || whole_step)) {
		int64_t value = p_value;
		if (whole_step) {
			const int64_t whole = int64_t(step);
			const int64_t quotient = value / whole;
			const int64_t rest = value - quotient * whole;
			const int64_t half = whole / 2 + (whole & 1);
			if (rest >= half && value > INT64_MAX - (whole - rest)) {
				value = INT64_MAX;
			} else if (rest >= half) {
				value += whole - rest;
			} else if (-rest >= half && value < INT64_MIN + (whole + rest)) {
				value = INT64_MIN;
			} else if (-rest >= half) {
				value -= whole + rest;
			} else {
				value = quotient * whole;
			}
		}
		if (value < min_value) {
			value = int64_t(Math::ceil(min_value));
		}
		if (value > max_value) {
			value = int64_t(Math::floor(max_value));
		}
		r_value = value;
		return true;
	}
	if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
		return false;
	}
	double value = p_value;
	if (Math::is_nan(value)) {
		return false;
	}
	if (step > 0.0) {
		value = Math::round(value / step) * step;
	}
	value = CLAMP(value, min_value, max_value);
	if (value_type == TYPE_FLOAT) {
		r_value = value;
		return true;
	}
	// 2^63 as a double: values at or above it do not fit into int64.
	constexpr double INT64_LIMIT = 9223372036854775808.0;
	if (value >= INT64_LIMIT) {
		r_value = INT64_MAX;
	} else if (value < -INT64_LIMIT) {
		r_value = INT64_MIN;
	} else {
		r_value = int64_t(value);
	}
	return true;
}

Variant Statistic::get_typed_default() const {
	Variant result;
	convert_value(default_value, result);
	return result;
}

void Statistic::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_id", "id"), &Statistic::set_id);
	ClassDB::bind_method(D_METHOD("get_id"), &Statistic::get_id);
	ClassDB::bind_method(D_METHOD("set_display_name", "display_name"), &Statistic::set_display_name);
	ClassDB::bind_method(D_METHOD("get_display_name"), &Statistic::get_display_name);
	ClassDB::bind_method(D_METHOD("set_description", "description"), &Statistic::set_description);
	ClassDB::bind_method(D_METHOD("get_description"), &Statistic::get_description);
	ClassDB::bind_method(D_METHOD("set_value_type", "value_type"), &Statistic::set_value_type);
	ClassDB::bind_method(D_METHOD("get_value_type"), &Statistic::get_value_type);
	ClassDB::bind_method(D_METHOD("set_default_value", "value"), &Statistic::set_default_value);
	ClassDB::bind_method(D_METHOD("get_default_value"), &Statistic::get_default_value);
	ClassDB::bind_method(D_METHOD("set_min_value", "value"), &Statistic::set_min_value);
	ClassDB::bind_method(D_METHOD("get_min_value"), &Statistic::get_min_value);
	ClassDB::bind_method(D_METHOD("set_max_value", "value"), &Statistic::set_max_value);
	ClassDB::bind_method(D_METHOD("get_max_value"), &Statistic::get_max_value);
	ClassDB::bind_method(D_METHOD("set_step", "step"), &Statistic::set_step);
	ClassDB::bind_method(D_METHOD("get_step"), &Statistic::get_step);
	ClassDB::bind_method(D_METHOD("set_increment_only", "increment_only"), &Statistic::set_increment_only);
	ClassDB::bind_method(D_METHOD("is_increment_only"), &Statistic::is_increment_only);
	ClassDB::bind_method(D_METHOD("get_typed_default"), &Statistic::get_typed_default);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "description", PROPERTY_HINT_MULTILINE_TEXT), "set_description", "get_description");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value_type", PROPERTY_HINT_ENUM, "Int,Float"), "set_value_type", "get_value_type");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "default_value"), "set_default_value", "get_default_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_value"), "set_min_value", "get_min_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_value"), "set_max_value", "get_max_value");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "step", PROPERTY_HINT_RANGE, "0,1000000,0.001,or_greater"), "set_step", "get_step");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "increment_only"), "set_increment_only", "is_increment_only");

	BIND_ENUM_CONSTANT(TYPE_INT);
	BIND_ENUM_CONSTANT(TYPE_FLOAT);
}
