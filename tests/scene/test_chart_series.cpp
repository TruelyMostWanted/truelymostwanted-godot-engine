/**************************************************************************/
/*  test_chart_series.cpp                                                 */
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

TEST_FORCE_LINK(test_chart_series)

#include "core/math/random_pcg.h"
#include "scene/resources/chart_series.h"
#include "tests/signal_watcher.h"

namespace TestChartSeries {

static Ref<ChartSeries> make_series(const PackedFloat64Array &p_values, const PackedFloat64Array &p_x_values = PackedFloat64Array()) {
	Ref<ChartSeries> series;
	series.instantiate();
	series->set_values(p_values);
	series->set_x_values(p_x_values);
	return series;
}

static PackedFloat64Array get_places(const Ref<ChartSeries> &p_series) {
	PackedFloat64Array places;
	for (int i = 0; i < p_series->get_point_count(); i++) {
		places.push_back(p_series->get_point_x(i));
	}
	return places;
}

static bool is_shown(const Ref<ChartSeries> &p_series, const String &p_name) {
	List<PropertyInfo> properties;
	p_series->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage & PROPERTY_USAGE_EDITOR;
		}
	}
	return false;
}

TEST_CASE("[ChartSeries] The example of the class page") {
	Ref<ChartSeries> anna = make_series({ 100, 120, 90, 160 });
	anna->add_value(150);
	anna->add_point(7, 210);
	CHECK(get_places(anna) == PackedFloat64Array({ 0, 1, 2, 3, 4, 7 }));
	CHECK(anna->sample(5.5) == doctest::Approx(180.0));
}

TEST_CASE("[ChartSeries] Every property has its default and emits changed once per change") {
	const Variant properties[][3] = {
		// Name, default, other value.
		{ "title", "", "Anna" },
		{ "values", PackedFloat64Array(), PackedFloat64Array({ 3, 4 }) },
		{ "x_values", PackedFloat64Array(), PackedFloat64Array({ 0, 5 }) },
		{ "line_shape", 0, 2 },
		{ "marker", 0, 5 },
		{ "color", Color(1, 1, 1, 1), Color(1, 0, 0) },
		{ "automatic_color", true, false },
		{ "max_point_count", 0, 5 },
	};
	for (const Variant(&property)[3] : properties) {
		const String name = property[0];
		CAPTURE(name);
		Ref<ChartSeries> series;
		series.instantiate();
		CHECK(series->get(name) == property[1]);
		SIGNAL_WATCH(series.ptr(), "changed");
		series->set(name, property[2]);
		CHECK(series->get(name) == property[2]);
		SIGNAL_CHECK("changed", { {} });
		SIGNAL_UNWATCH(series.ptr(), "changed");
	}
}

TEST_CASE("[ChartSeries] Every method that changes points emits changed once") {
	Ref<ChartSeries> series = make_series({ 1, 2 });
	SIGNAL_WATCH(series.ptr(), "changed");
	series->add_value(3);
	SIGNAL_CHECK("changed", { {} });
	series->add_point(0.5, 3);
	SIGNAL_CHECK("changed", { {} });
	series->set_point(0, 0, 9);
	SIGNAL_CHECK("changed", { {} });
	series->remove_point(0);
	SIGNAL_CHECK("changed", { {} });
	series->clear_points();
	SIGNAL_CHECK("changed", { {} });
	SIGNAL_UNWATCH(series.ptr(), "changed");
	CHECK(Math::is_nan(series->sample(0.0)));
}

TEST_CASE("[ChartSeries] REQ-2: a curve replaces the points, and its changes are followed") {
	Ref<ChartSeries> series = make_series({ 5, 5 });
	Ref<Curve> curve;
	curve.instantiate();
	curve->add_point(Vector2(0, 0), 0, 1, Curve::TANGENT_LINEAR, Curve::TANGENT_LINEAR);
	curve->add_point(Vector2(1, 1), 1, 0, Curve::TANGENT_LINEAR, Curve::TANGENT_LINEAR);

	SIGNAL_WATCH(series.ptr(), "changed");
	series->set_curve(curve);
	SIGNAL_CHECK("changed", { {} });
	CHECK(series->sample(0.5) == doctest::Approx(0.5));
	CHECK(series->sample(-3.0) == doctest::Approx(0.0));
	CHECK(series->sample(3.0) == doctest::Approx(1.0));
	CHECK(series->get_point_count() == 2);

	curve->set_point_value(1, 0.5);
	SIGNAL_CHECK("changed", { {} });

	series->set_curve(Ref<Curve>());
	SIGNAL_CHECK("changed", { {} });
	CHECK(series->sample(0.5) == 5.0);
	curve->set_point_value(1, 0.25);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(series.ptr(), "changed");
}

TEST_CASE("[ChartSeries] REQ-3: the three line shapes") {
	Ref<ChartSeries> series = make_series({ 0, 10, 0, 0, 40, 41 });

	SUBCASE("Linear") {
		CHECK(series->sample(0.25) == doctest::Approx(2.5));
		CHECK(series->sample(1.5) == doctest::Approx(5.0));
	}

	SUBCASE("Steps") {
		series->set_line_shape(ChartSeries::LINE_SHAPE_STEPS);
		CHECK(series->sample(0.99) == 0.0);
		CHECK(series->sample(1.0) == 10.0);
		CHECK(series->sample(1.99) == 10.0);
	}

	SUBCASE("Curved goes through every point and never leaves the range of its two points") {
		series->set_line_shape(ChartSeries::LINE_SHAPE_CURVED);
		const PackedFloat64Array values = series->get_values();
		for (int i = 0; i < values.size(); i++) {
			CHECK(series->sample(i) == doctest::Approx(values[i]));
		}
		for (int i = 0; i + 1 < values.size(); i++) {
			const double low = MIN(values[i], values[i + 1]);
			const double high = MAX(values[i], values[i + 1]);
			double last = values[i];
			for (int j = 1; j <= 50; j++) {
				const double value = series->sample(i + j / 50.0);
				CHECK(value >= low);
				CHECK(value <= high);
				// It also never turns round between two points.
				CHECK((values[i + 1] >= values[i] ? value >= last - 1e-9 : value <= last + 1e-9));
				last = value;
			}
		}
		// It starts with a slope of 10 and is flat at the peak: 10 / 2 + 10 / 8.
		CHECK(series->sample(0.5) == doctest::Approx(6.25));
	}
}

TEST_CASE("[ChartSeries] REQ-8: live data with a limit loses the points with the smallest x") {
	SUBCASE("add_value() goes on counting") {
		Ref<ChartSeries> series;
		series.instantiate();
		series->set_max_point_count(3);
		for (int i = 0; i < 5; i++) {
			series->add_value(i * 10);
		}
		CHECK(series->get_values() == PackedFloat64Array({ 20, 30, 40 }));
		CHECK(get_places(series) == PackedFloat64Array({ 2, 3, 4 }));
	}

	SUBCASE("add_point() too, and in the order of x, not of the list") {
		Ref<ChartSeries> series = make_series({ 1, 2, 3 }, { 30, 10, 20 });
		series->set_max_point_count(3);
		series->add_point(40, 4);
		CHECK(series->get_values() == PackedFloat64Array({ 1, 3, 4 }));
		CHECK(get_places(series) == PackedFloat64Array({ 30, 20, 40 }));
	}

	SUBCASE("A list I set is not cut, the next added value cuts it") {
		Ref<ChartSeries> series = make_series({ 0, 1, 2, 3, 4, 5 });
		series->set_max_point_count(2);
		CHECK(series->get_point_count() == 6);
		series->add_value(6);
		CHECK(series->get_values() == PackedFloat64Array({ 5, 6 }));
		CHECK(get_places(series) == PackedFloat64Array({ 5, 6 }));
	}
}

TEST_CASE("[ChartSeries] Live data loses the same points whether their order is known or not") {
	Ref<ChartSeries> known = make_series({ -1, -2, -3, -4 });
	Ref<ChartSeries> unknown = make_series({ -1, -2, -3, -4 });
	RandomPCG random(3332);
	for (int step = 0; step < 200; step++) {
		CAPTURE(step);
		const int change = random.random(0, 15);
		const int number = random.random(3, 12);
		const double x = step - random.random(0, 8);
		for (const Ref<ChartSeries> &series : { known, unknown }) {
			if (change == 0) {
				series->set_max_point_count(number);
			} else if (change == 1) {
				series->set_x_values({ 0, Math::NaN, 2 });
			} else if (change == 2) {
				series->set_point(number % series->get_point_count(), x, -step);
			} else if (change == 3) {
				series->remove_point(number % series->get_point_count());
			}
			if (series == unknown) {
				series->set_x_values(series->get_x_values()); // Forgets the order.
			}
			if (change < 10) {
				series->add_value(step);
			} else {
				series->add_point(x, step);
			}
		}
		CHECK(known->get_values() == unknown->get_values());
		CHECK(Variant(known->get_x_values()).hash_compare(unknown->get_x_values())); // NAN is equal to NAN here.
	}
}

TEST_CASE("[ChartSeries] REQ-9: whole numbers up to 2^53 and times since 1970 stay exact") {
	const double large = 9007199254740992.0;
	const double now = 1766448000.0;
	Ref<ChartSeries> series;
	series.instantiate();
	series->add_point(now, large);
	series->add_point(now + 1.0, large - 1.0);
	CHECK(series->get_x_values() == PackedFloat64Array({ now, now + 1.0 }));
	CHECK(series->sample(now) == large);
	CHECK(series->sample(now + 1.0) == large - 1.0);
}

TEST_CASE("[ChartSeries] REQ-10: NAN and INF are gaps") {
	for (const double gap : { Math::NaN, Math::INF, -Math::INF }) {
		Ref<ChartSeries> series = make_series({ 1, 2, gap, 4, 5 });
		CHECK(series->get_point_count() == 5);
		CHECK(series->sample(0.5) == doctest::Approx(1.5));
		CHECK(series->sample(1.0) == 2.0);
		CHECK(Math::is_nan(series->sample(1.5)));
		CHECK(Math::is_nan(series->sample(2.0)));
		CHECK(Math::is_nan(series->sample(2.5)));
		CHECK(series->sample(3.0) == 4.0);
		series->set_line_shape(ChartSeries::LINE_SHAPE_CURVED);
		CHECK(series->sample(0.5) == doctest::Approx(1.5));
		series->add_value(gap);
		CHECK(Math::is_nan(series->sample(100.0)));
	}
}

TEST_CASE("[ChartSeries] REQ-11: points in the wrong order") {
	Ref<ChartSeries> series = make_series({ 30, 10, 20, 11 }, { 3, 1, 2, 1 });
	const LocalVector<int> &order = series->get_sorted_points();
	REQUIRE(order.size() == 4);
	// The same x keeps the order of the list.
	CHECK(order[0] == 1);
	CHECK(order[1] == 3);
	CHECK(order[2] == 2);
	CHECK(order[3] == 0);
	CHECK(series->sample(2.5) == doctest::Approx(25.0));
	CHECK(series->get_values() == PackedFloat64Array({ 30, 10, 20, 11 }));

	series->add_point(1, 12);
	CHECK(series->get_values() == PackedFloat64Array({ 30, 10, 20, 11, 12 }));
	series->add_value(40);
	CHECK(series->get_point_x(5) == 4.0);
}

TEST_CASE("[ChartSeries] REQ-16: the value between two points and outside of them") {
	Ref<ChartSeries> series = make_series({ 100, 200, 50 }, { 10, 20, 30 });
	CHECK(series->sample(15) == doctest::Approx(150.0));
	CHECK(series->sample(0) == 100.0);
	CHECK(series->sample(31) == 50.0);
	CHECK(series->sample(-Math::INF) == 100.0);
	CHECK(series->sample(Math::INF) == 50.0);
	CHECK(Math::is_nan(series->sample(Math::NaN)));
}

TEST_CASE("[ChartSeries] Places of the points") {
	SUBCASE("A short list goes on by 1, an extra place is not used") {
		CHECK(get_places(make_series({ 1, 2, 3, 4 }, { 5, 8 })) == PackedFloat64Array({ 5, 8, 9, 10 }));
		Ref<ChartSeries> series = make_series({ 1, 2 }, { 0, 1, 50 });
		series->add_value(3);
		CHECK(get_places(series) == PackedFloat64Array({ 0, 1, 2 }));
	}

	SUBCASE("A point without a finite x is not drawn") {
		Ref<ChartSeries> series = make_series({ 1, 2, 3 }, { 0, Math::NaN, 2 });
		CHECK(series->get_sorted_points().size() == 2);
		CHECK(series->sample(1.0) == doctest::Approx(2.0));
	}

	SUBCASE("add_point() goes behind points with the same x") {
		Ref<ChartSeries> series = make_series({ 1, 2, 3 });
		series->add_point(1, 9);
		CHECK(series->get_values() == PackedFloat64Array({ 1, 2, 9, 3 }));
		CHECK(get_places(series) == PackedFloat64Array({ 0, 1, 1, 2 }));
	}

	SUBCASE("set_point() and remove_point() leave the others where they are") {
		Ref<ChartSeries> series = make_series({ 1, 2, 3 });
		series->set_point(1, 1.5, 7);
		CHECK(series->get_values() == PackedFloat64Array({ 1, 7, 3 }));
		CHECK(get_places(series) == PackedFloat64Array({ 0, 1.5, 2 }));
		series->remove_point(0);
		CHECK(get_places(series) == PackedFloat64Array({ 1.5, 2 }));
	}

	SUBCASE("clear_points() starts again at 0 and keeps the rest") {
		Ref<ChartSeries> series = make_series({ 1, 2 }, { 7, 8 });
		series->set_title("Anna");
		series->clear_points();
		CHECK(series->get_point_count() == 0);
		CHECK(series->get_title() == "Anna");
		series->add_value(3);
		CHECK(get_places(series) == PackedFloat64Array({ 0 }));
	}
}

TEST_CASE("[ChartSeries] An own color turns the automatic color off") {
	Ref<ChartSeries> series;
	series.instantiate();
	CHECK_FALSE(is_shown(series, "color"));
	series->set_color(Color(1, 0, 0));
	CHECK_FALSE(series->is_automatic_color());
	CHECK(is_shown(series, "color"));
	series->set_automatic_color(true);
	CHECK(series->get_color() == Color(1, 1, 1, 1));
}

TEST_CASE("[ChartSeries] A copy keeps the automatic color, or the own one") {
	Ref<ChartSeries> series;
	series.instantiate();
	const Ref<ChartSeries> automatic = series->duplicate();
	CHECK(automatic->is_automatic_color());
	series->set_color(Color(1, 0, 0));
	const Ref<ChartSeries> own = series->duplicate();
	CHECK_FALSE(own->is_automatic_color());
	CHECK(own->get_color() == Color(1, 0, 0));
}

TEST_CASE("[ChartSeries] The inspector hides the points and the line shape while a curve is set") {
	Ref<ChartSeries> series;
	series.instantiate();
	Ref<Curve> curve;
	curve.instantiate();
	for (const String name : { "values", "x_values", "line_shape" }) {
		CAPTURE(name);
		series->set_curve(Ref<Curve>());
		CHECK(is_shown(series, name));
		series->set_curve(curve);
		CHECK_FALSE(is_shown(series, name));
	}
	CHECK(is_shown(series, "marker"));
}

TEST_CASE("[ChartSeries] Invalid input gives an error and changes nothing") {
	Ref<ChartSeries> series = make_series({ 1, 2 });
	SIGNAL_WATCH(series.ptr(), "changed");
	ERR_PRINT_OFF;
	SUBCASE("add_point() and set_point() with NAN or INF as x") {
		for (const double invalid : { Math::NaN, Math::INF, -Math::INF }) {
			series->add_point(invalid, 5);
			series->set_point(0, invalid, 5);
		}
	}
	SUBCASE("A place that does not exist") {
		series->set_point(-1, 0, 5);
		series->set_point(2, 0, 5);
		series->remove_point(-1);
		series->remove_point(2);
	}
	SUBCASE("Unknown enum values and a negative limit") {
		series->set_line_shape(ChartSeries::LINE_SHAPE_MAX);
		series->set_line_shape(ChartSeries::LineShape(-1));
		series->set_marker(ChartSeries::MARKER_MAX);
		series->set_marker(ChartSeries::Marker(-1));
		series->set_max_point_count(-1);
	}
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed");
	CHECK(series->get_values() == PackedFloat64Array({ 1, 2 }));
	CHECK(get_places(series) == PackedFloat64Array({ 0, 1 }));
	CHECK(series->get_line_shape() == ChartSeries::LINE_SHAPE_LINEAR);
	CHECK(series->get_marker() == ChartSeries::MARKER_AUTOMATIC);
	CHECK(series->get_max_point_count() == 0);
	SIGNAL_UNWATCH(series.ptr(), "changed");
}

} // namespace TestChartSeries
