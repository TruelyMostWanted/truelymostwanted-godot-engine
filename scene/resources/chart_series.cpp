/**************************************************************************/
/*  chart_series.cpp                                                      */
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

#include "chart_series.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

double ChartSeries::get_point_x(int p_index) const {
	const int x_count = x_values.size();
	if (p_index < x_count) {
		return x_values[p_index];
	}
	return x_count == 0 ? double(p_index) : x_values[x_count - 1] + (p_index - x_count + 1);
}

const LocalVector<int> &ChartSeries::get_sorted_points() const {
	if (!sorted_points_dirty) {
		return sorted_points;
	}
	sorted_points.clear();
	sorted_points.reserve(values.size());
	bool sorted = true;
	double last_x = -Math::INF;
	for (int i = 0; i < values.size(); i++) {
		const double x = get_point_x(i);
		if (!Math::is_finite(x)) {
			continue;
		}
		sorted = sorted && x >= last_x;
		last_x = x;
		sorted_points.push_back(i);
	}
	if (!sorted) {
		struct PointOrder {
			const ChartSeries *series = nullptr;
			bool operator()(int p_a, int p_b) const {
				const double x_a = series->get_point_x(p_a);
				const double x_b = series->get_point_x(p_b);
				return x_a == x_b ? p_a < p_b : x_a < x_b;
			}
		};
		SortArray<int, PointOrder> sorter{ PointOrder{ this } };
		sorter.sort(sorted_points.ptr(), sorted_points.size());
	}
	// Not with a short `x_values`: filling it may round very large places up.
	points_in_order = sorted && int(sorted_points.size()) == values.size() && x_values.size() == values.size();
	sorted_points_dirty = false;
	return sorted_points;
}

// -1 without a point, so that the first added value is at 0.
double ChartSeries::_get_largest_x() const {
	if (largest_x_dirty) {
		largest_x = -Math::INF;
		for (int i = 0; i < values.size(); i++) {
			const double x = get_point_x(i);
			if (Math::is_finite(x)) {
				largest_x = MAX(largest_x, x);
			}
		}
		if (largest_x == -Math::INF) {
			largest_x = -1.0;
		}
		largest_x_dirty = false;
	}
	return largest_x;
}

void ChartSeries::_fill_x_values() {
	const int from = MIN(x_values.size(), values.size());
	const double first = get_point_x(from);
	x_values.resize(values.size()); // Extra ones are not used and would get a point now.
	double *x_ptr = x_values.ptrw();
	for (int i = from; i < values.size(); i++) {
		x_ptr[i] = first + (i - from);
	}
}

void ChartSeries::_remove_oldest_points() {
	const int excess = values.size() - max_point_count;
	if (max_point_count == 0 || excess <= 0) {
		return;
	}
	_fill_x_values();
	if (points_in_order) { // The oldest points are the first ones.
		for (PackedFloat64Array *list : { &values, &x_values }) {
			double *ptr = list->ptrw();
			memmove(ptr, ptr + excess, max_point_count * sizeof(double));
			list->resize(max_point_count);
		}
		return;
	}
	sorted_points_dirty = true;
	const LocalVector<int> &order = get_sorted_points();

	// Points without a finite x are never drawn, so they leave first.
	const int count = values.size();
	int unplaced = count - int(order.size());
	const int placed_excess = MAX(0, excess - unplaced);
	unplaced = MIN(unplaced, excess);

	LocalVector<bool> leaves;
	leaves.resize_initialized(count);
	for (int i = 0; i < placed_excess; i++) {
		leaves[order[i]] = true;
	}
	double *value_ptr = values.ptrw();
	double *x_ptr = x_values.ptrw();
	int kept = 0;
	for (int i = 0; i < count; i++) {
		if (leaves[i]) {
			continue;
		}
		if (unplaced > 0 && !Math::is_finite(x_ptr[i])) {
			unplaced--;
			continue;
		}
		value_ptr[kept] = value_ptr[i];
		x_ptr[kept] = x_ptr[i];
		kept++;
	}
	values.resize(kept);
	x_values.resize(kept);
}

void ChartSeries::_points_changed(bool p_largest_x_known) {
	sorted_points_dirty = true;
	largest_x_dirty = !p_largest_x_known;
	emit_changed();
}

void ChartSeries::set_title(const String &p_title) {
	if (title == p_title) {
		return;
	}
	title = p_title;
	emit_changed();
}

void ChartSeries::set_values(const PackedFloat64Array &p_values) {
	values = p_values;
	points_in_order = false;
	_points_changed();
}

void ChartSeries::set_x_values(const PackedFloat64Array &p_x_values) {
	x_values = p_x_values;
	points_in_order = false;
	_points_changed();
}

void ChartSeries::set_curve(const Ref<Curve> &p_curve) {
	if (curve == p_curve) {
		return;
	}
	const Callable follow = callable_mp((Resource *)this, &Resource::emit_changed);
	if (curve.is_valid()) {
		curve->disconnect_changed(follow);
	}
	curve = p_curve;
	if (curve.is_valid()) {
		curve->connect_changed(follow);
	}
	notify_property_list_changed();
	emit_changed();
}

void ChartSeries::set_line_shape(LineShape p_line_shape) {
	ERR_FAIL_INDEX(p_line_shape, LINE_SHAPE_MAX);
	if (line_shape == p_line_shape) {
		return;
	}
	line_shape = p_line_shape;
	emit_changed();
}

void ChartSeries::set_marker(Marker p_marker) {
	ERR_FAIL_INDEX(p_marker, MARKER_MAX);
	if (marker == p_marker) {
		return;
	}
	marker = p_marker;
	emit_changed();
}

void ChartSeries::set_automatic_color(bool p_automatic_color) {
	if (automatic_color == p_automatic_color) {
		return;
	}
	automatic_color = p_automatic_color;
	if (automatic_color) {
		color = Color(1, 1, 1, 1);
	}
	notify_property_list_changed();
	emit_changed();
}

void ChartSeries::set_color(const Color &p_color) {
	if (!automatic_color && color == p_color) {
		return;
	}
	color = p_color;
	if (automatic_color) {
		automatic_color = false;
		notify_property_list_changed();
	}
	emit_changed();
}

void ChartSeries::set_max_point_count(int p_max_point_count) {
	ERR_FAIL_COND_MSG(p_max_point_count < 0, "The max_point_count of a ChartSeries must be 0 (no limit) or above.");
	if (max_point_count == p_max_point_count) {
		return;
	}
	max_point_count = p_max_point_count;
	emit_changed();
}

void ChartSeries::add_value(double p_value) {
	const double x = _get_largest_x() + 1.0;
	if (!x_values.is_empty() || x != double(values.size())) {
		_fill_x_values();
		x_values.push_back(x);
	}
	values.push_back(p_value);
	largest_x = x;
	_remove_oldest_points();
	_points_changed(true);
}

void ChartSeries::add_point(double p_x, double p_value) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_x), "The x of a point must be a finite number.");
	int index = values.size();
	while (index > 0 && !(get_point_x(index - 1) <= p_x)) {
		index--;
	}
	// Points at 0, 1, 2 and so on need no list of their places.
	if (!x_values.is_empty() || index != values.size() || p_x != double(index)) {
		_fill_x_values();
		x_values.insert(index, p_x);
	}
	values.insert(index, p_value);
	_remove_oldest_points();
	_points_changed();
}

void ChartSeries::set_point(int p_index, double p_x, double p_value) {
	ERR_FAIL_INDEX(p_index, values.size());
	ERR_FAIL_COND_MSG(!Math::is_finite(p_x), "The x of a point must be a finite number.");
	if (get_point_x(p_index) != p_x) {
		_fill_x_values();
		x_values.set(p_index, p_x);
		points_in_order = false;
	}
	values.set(p_index, p_value);
	_points_changed();
}

void ChartSeries::remove_point(int p_index) {
	ERR_FAIL_INDEX(p_index, values.size());
	if (!x_values.is_empty() || p_index != values.size() - 1) {
		_fill_x_values();
		x_values.remove_at(p_index);
	}
	values.remove_at(p_index);
	_points_changed();
}

void ChartSeries::clear_points() {
	values.clear();
	x_values.clear();
	_points_changed();
}

// Slope of the straight line from the point at this position of the sorted points to the next one. NAN: there is no line.
double ChartSeries::_get_slope(int p_position) const {
	if (p_position < 0 || p_position + 1 >= int(sorted_points.size())) {
		return Math::NaN;
	}
	const int from = sorted_points[p_position];
	const int to = sorted_points[p_position + 1];
	const double width = get_point_x(to) - get_point_x(from);
	const double slope = (values[to] - values[from]) / width;
	return width > 0.0 && Math::is_finite(slope) ? slope : Math::NaN;
}

// Tangent of the monotone cubic of Fritsch and Carlson: flat at a peak, never steeper than three times the flatter side.
double ChartSeries::_get_tangent(int p_position) const {
	const double before = _get_slope(p_position - 1);
	const double after = _get_slope(p_position);
	if (Math::is_nan(before)) {
		return after;
	}
	if (Math::is_nan(after)) {
		return before;
	}
	if (before == 0.0 || after == 0.0 || (before < 0.0) != (after < 0.0)) {
		return 0.0;
	}
	const double limit = 3.0 * MIN(Math::abs(before), Math::abs(after));
	return CLAMP((before + after) * 0.5, -limit, limit);
}

double ChartSeries::sample(double p_x) const {
	if (Math::is_nan(p_x)) {
		return Math::NaN;
	}
	if (curve.is_valid()) {
		return curve->sample(CLAMP(p_x, double(curve->get_min_domain()), double(curve->get_max_domain())));
	}
	const LocalVector<int> &order = get_sorted_points();
	if (order.is_empty()) {
		return Math::NaN;
	}

	// The last position whose x is not above p_x.
	int low = 0;
	int high = order.size();
	while (low < high) {
		const int middle = (low + high) / 2;
		if (get_point_x(order[middle]) <= p_x) {
			low = middle + 1;
		} else {
			high = middle;
		}
	}
	const int position = MAX(0, low - 1);
	const double from_x = get_point_x(order[position]);
	const double from = values[order[position]];
	if (!Math::is_finite(from)) {
		return Math::NaN;
	}
	if (p_x <= from_x || position + 1 == int(order.size())) {
		return from;
	}
	const double to = values[order[position + 1]];
	if (!Math::is_finite(to)) {
		return Math::NaN;
	}
	if (line_shape == LINE_SHAPE_STEPS) {
		return from;
	}

	const double width = get_point_x(order[position + 1]) - from_x;
	const double weight = (p_x - from_x) / width;
	if (line_shape == LINE_SHAPE_LINEAR) {
		return Math::lerp(from, to, weight);
	}
	const double weight_2 = weight * weight;
	const double weight_3 = weight_2 * weight;
	const double value = (2.0 * weight_3 - 3.0 * weight_2 + 1.0) * from +
			(weight_3 - 2.0 * weight_2 + weight) * width * _get_tangent(position) +
			(3.0 * weight_2 - 2.0 * weight_3) * to +
			(weight_3 - weight_2) * width * _get_tangent(position + 1);
	return CLAMP(value, MIN(from, to), MAX(from, to)); // Only against rounding.
}

void ChartSeries::_validate_property(PropertyInfo &p_property) const {
	const bool replaced_by_curve = curve.is_valid() && (p_property.name == "values" || p_property.name == "x_values" || p_property.name == "line_shape");
	if (replaced_by_curve) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	} else if (automatic_color && p_property.name == "color") {
		p_property.usage = PROPERTY_USAGE_NONE; // Not stored: a copy or a load would set it and end the automatic color.
	}
}

void ChartSeries::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_title", "title"), &ChartSeries::set_title);
	ClassDB::bind_method(D_METHOD("get_title"), &ChartSeries::get_title);
	ClassDB::bind_method(D_METHOD("set_values", "values"), &ChartSeries::set_values);
	ClassDB::bind_method(D_METHOD("get_values"), &ChartSeries::get_values);
	ClassDB::bind_method(D_METHOD("set_x_values", "x_values"), &ChartSeries::set_x_values);
	ClassDB::bind_method(D_METHOD("get_x_values"), &ChartSeries::get_x_values);
	ClassDB::bind_method(D_METHOD("set_curve", "curve"), &ChartSeries::set_curve);
	ClassDB::bind_method(D_METHOD("get_curve"), &ChartSeries::get_curve);
	ClassDB::bind_method(D_METHOD("set_line_shape", "line_shape"), &ChartSeries::set_line_shape);
	ClassDB::bind_method(D_METHOD("get_line_shape"), &ChartSeries::get_line_shape);
	ClassDB::bind_method(D_METHOD("set_marker", "marker"), &ChartSeries::set_marker);
	ClassDB::bind_method(D_METHOD("get_marker"), &ChartSeries::get_marker);
	ClassDB::bind_method(D_METHOD("set_automatic_color", "automatic_color"), &ChartSeries::set_automatic_color);
	ClassDB::bind_method(D_METHOD("is_automatic_color"), &ChartSeries::is_automatic_color);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &ChartSeries::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &ChartSeries::get_color);
	ClassDB::bind_method(D_METHOD("set_max_point_count", "max_point_count"), &ChartSeries::set_max_point_count);
	ClassDB::bind_method(D_METHOD("get_max_point_count"), &ChartSeries::get_max_point_count);

	ClassDB::bind_method(D_METHOD("add_value", "value"), &ChartSeries::add_value);
	ClassDB::bind_method(D_METHOD("add_point", "x", "value"), &ChartSeries::add_point);
	ClassDB::bind_method(D_METHOD("set_point", "index", "x", "value"), &ChartSeries::set_point);
	ClassDB::bind_method(D_METHOD("remove_point", "index"), &ChartSeries::remove_point);
	ClassDB::bind_method(D_METHOD("clear_points"), &ChartSeries::clear_points);
	ClassDB::bind_method(D_METHOD("get_point_count"), &ChartSeries::get_point_count);
	ClassDB::bind_method(D_METHOD("sample", "x"), &ChartSeries::sample);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT64_ARRAY, "values"), "set_values", "get_values");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT64_ARRAY, "x_values"), "set_x_values", "get_x_values");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "curve", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_curve", "get_curve");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_shape", PROPERTY_HINT_ENUM, "Linear,Curved,Steps"), "set_line_shape", "get_line_shape");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "marker", PROPERTY_HINT_ENUM, "Automatic,None,Circle,Square,Triangle,Diamond"), "set_marker", "get_marker");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "automatic_color"), "set_automatic_color", "is_automatic_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_point_count", PROPERTY_HINT_RANGE, "0,1000,1,or_greater,hide_control"), "set_max_point_count", "get_max_point_count");

	BIND_ENUM_CONSTANT(LINE_SHAPE_LINEAR);
	BIND_ENUM_CONSTANT(LINE_SHAPE_CURVED);
	BIND_ENUM_CONSTANT(LINE_SHAPE_STEPS);
	BIND_ENUM_CONSTANT(LINE_SHAPE_MAX);

	BIND_ENUM_CONSTANT(MARKER_AUTOMATIC);
	BIND_ENUM_CONSTANT(MARKER_NONE);
	BIND_ENUM_CONSTANT(MARKER_CIRCLE);
	BIND_ENUM_CONSTANT(MARKER_SQUARE);
	BIND_ENUM_CONSTANT(MARKER_TRIANGLE);
	BIND_ENUM_CONSTANT(MARKER_DIAMOND);
	BIND_ENUM_CONSTANT(MARKER_MAX);
}
