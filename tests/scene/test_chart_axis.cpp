/**************************************************************************/
/*  test_chart_axis.cpp                                                   */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_chart_axis)

#include "core/object/callable_mp.h"
#include "scene/resources/chart_axis.h"
#include "tests/signal_watcher.h"

namespace TestChartAxis {

static bool has_usage(const Ref<ChartAxis> &p_axis, const String &p_name, uint32_t p_usage) {
	List<PropertyInfo> properties;
	p_axis->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage & p_usage;
		}
	}
	return false;
}

TEST_CASE("[ChartAxis] Default values") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	CHECK(axis->get_title().is_empty());
	CHECK(axis->get_prefix().is_empty());
	CHECK(axis->get_suffix().is_empty());
	CHECK(axis->get_label_callback().is_null());
	CHECK(axis->is_auto_min());
	CHECK(axis->is_auto_max());
	CHECK(axis->get_min_value() == 0.0);
	CHECK(axis->get_max_value() == 1.0);
	CHECK(axis->get_tick_step() == 0.0);
	CHECK(axis->is_grid_visible());
	CHECK(axis->are_labels_visible());
}

TEST_CASE("[ChartAxis] Every property emits changed once, the same value again does not") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	const Callable callback = callable_mp(axis.ptr(), &ChartAxis::set_title);
	const Variant changes[][2] = {
		{ "title", "Money" },
		{ "prefix", "$" },
		{ "suffix", " G" },
		{ "label_callback", callback },
		{ "auto_min", false },
		{ "auto_max", false },
		{ "min_value", -5.0 },
		{ "max_value", 200.0 },
		{ "tick_step", 30.0 },
		{ "grid_visible", false },
		{ "labels_visible", false },
	};
	for (const Variant(&change)[2] : changes) {
		const String name = change[0];
		CAPTURE(name);
		SIGNAL_WATCH(axis.ptr(), "changed");
		axis->set(name, change[1]);
		CHECK(axis->get(name) == change[1]);
		SIGNAL_CHECK("changed", { {} });
		axis->set(name, change[1]);
		SIGNAL_CHECK_FALSE("changed");
		SIGNAL_UNWATCH(axis.ptr(), "changed");
	}
}

TEST_CASE("[ChartAxis] REQ-9: the range keeps whole numbers up to 2^53 exactly") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	axis->set_min_value(9007199254740991.0);
	axis->set_max_value(9007199254740992.0);
	CHECK(axis->get_max_value() - axis->get_min_value() == 1.0);
}

TEST_CASE("[ChartAxis] A wrong range is kept, the chart decides what to do") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	axis->set_min_value(100.0);
	axis->set_max_value(50.0);
	CHECK(axis->get_min_value() == 100.0);
	CHECK(axis->get_max_value() == 50.0);
}

TEST_CASE("[ChartAxis] Invalid numbers give an error and change nothing") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	axis->set_min_value(2.0);
	axis->set_max_value(8.0);
	axis->set_tick_step(3.0);
	SIGNAL_WATCH(axis.ptr(), "changed");
	ERR_PRINT_OFF;
	for (const double invalid : { Math::NaN, Math::INF, -Math::INF }) {
		axis->set_min_value(invalid);
		axis->set_max_value(invalid);
		axis->set_tick_step(invalid);
	}
	axis->set_tick_step(-1.0);
	ERR_PRINT_ON;
	CHECK(axis->get_min_value() == 2.0);
	CHECK(axis->get_max_value() == 8.0);
	CHECK(axis->get_tick_step() == 3.0);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(axis.ptr(), "changed");
}

TEST_CASE("[ChartAxis] The inspector shows an end of the range only while it is fixed, and never the callback") {
	Ref<ChartAxis> axis;
	axis.instantiate();
	CHECK_FALSE(has_usage(axis, "min_value", PROPERTY_USAGE_EDITOR));
	CHECK_FALSE(has_usage(axis, "max_value", PROPERTY_USAGE_EDITOR));
	axis->set_auto_min(false);
	CHECK(has_usage(axis, "min_value", PROPERTY_USAGE_EDITOR));
	CHECK_FALSE(has_usage(axis, "max_value", PROPERTY_USAGE_EDITOR));
	axis->set_auto_max(false);
	CHECK(has_usage(axis, "max_value", PROPERTY_USAGE_EDITOR));

	// A hidden end is still saved, the callback never.
	axis->set_auto_max(true);
	CHECK(has_usage(axis, "max_value", PROPERTY_USAGE_STORAGE));
	CHECK_FALSE(has_usage(axis, "label_callback", PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR));
}

} // namespace TestChartAxis
