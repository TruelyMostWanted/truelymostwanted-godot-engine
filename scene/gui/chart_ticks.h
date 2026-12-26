/**************************************************************************/
/*  chart_ticks.h                                                         */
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

#include "core/templates/local_vector.h"
#include "core/variant/callable.h"
#include "scene/resources/chart_axis.h"

// The round steps and the texts of an axis (#937), for the grid of an AxisChart and the rings of a RadarChart.
class ChartTicks {
	// A number that is a multiple of the step stays one, although 0.3 / 0.1 is a bit less than 3. Never near a whole step.
	static double _get_tolerance(double p_multiple) { return MIN(MAX(1e-9, Math::abs(p_multiple) * 1e-14), 0.01); }

public:
	static constexpr double MIN_RANGE = 1e-300; // A shorter range has no step: its ends count as equal.
	static constexpr int MAX_TRIES = 1000; // Ends every search for a distance between ticks.

	// The smallest 1, 2 or 5 times a power of ten that needs at most `p_count` steps for the range.
	static double get_step(double p_range, double p_count) {
		const double smallest = p_range / MAX(Math::floor(p_count), 1.0);
		const double exponent = Math::floor(Math::log(smallest) / Math::log(10.0));
		for (const double factor : { 1.0, 2.0, 5.0 }) {
			// A division, because 0.1 is not exact.
			const double step = exponent < 0.0 ? factor / Math::pow(10.0, -exponent) : factor * Math::pow(10.0, exponent);
			if (step >= smallest * (1.0 - 1e-9)) {
				return step;
			}
		}
		return exponent < -1.0 ? 1.0 / Math::pow(10.0, -exponent - 1.0) : Math::pow(10.0, exponent + 1.0);
	}

	static double get_next_step(double p_step) { return get_step(p_step * 1.5, 1.0); }

	// 1, 2, 5, 10, 20 and so on: every how many steps have a label.
	static double get_factor(int p_index) {
		const double factors[] = { 1.0, 2.0, 5.0 };
		return factors[p_index % 3] * Math::pow(10.0, double(p_index / 3));
	}

	// The next multiple of the step at or below, and at or above the value, counted in steps.
	static double get_multiple_below(double p_value, double p_step) {
		const double multiple = p_value / p_step;
		return Math::floor(multiple + _get_tolerance(multiple));
	}
	static double get_multiple_above(double p_value, double p_step) {
		const double multiple = p_value / p_step;
		return Math::ceil(multiple - _get_tolerance(multiple));
	}

	// A tick at each multiple of the distance in a range. None, and false, with more ticks than pixels
	// or with 2^52 or more multiples up to the larger end, where numbers are too coarse to count them.
	static bool get_ticks(double p_min, double p_max, double p_distance, double p_length, LocalVector<double> &r_ticks) {
		r_ticks.clear();
		const double largest = MAX(Math::abs(p_min), Math::abs(p_max)) / p_distance;
		if (!(p_distance / (p_max - p_min) * p_length >= 1.0) || !(largest < 4503599627370496.0)) {
			return false;
		}
		const double first = get_multiple_above(p_min, p_distance);
		const int count = int(get_multiple_below(p_max, p_distance) - first) + 1;
		for (int i = 0; i < count; i++) {
			r_ticks.push_back((first + i) * p_distance);
		}
		return true;
	}

	// The text of one label. `p_number`, `p_prefix` and `p_suffix` are ready to be shown. `r_failed` keeps the console at one error.
	static String get_text(const Ref<ChartAxis> &p_axis, double p_value, const String &p_number, const String &p_prefix, const String &p_suffix, bool &r_failed) {
		const Callable callback = p_axis->get_label_callback();
		if (!callback.is_null()) {
			const Variant value = p_value;
			const Variant *args[1] = { &value };
			Variant text;
			Callable::CallError error;
			callback.callp(args, 1, text, error);
			if (error.error == Callable::CallError::CALL_OK) {
				return text.stringify();
			}
			if (!r_failed) {
				r_failed = true;
				ERR_PRINT("The label_callback of a ChartAxis cannot be called: " + Variant::get_callable_error_text(callback, args, 1, error) + ".");
			}
		}
		return p_prefix + p_number + p_suffix;
	}
};
