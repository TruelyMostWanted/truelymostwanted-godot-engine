/**************************************************************************/
/*  test_line_chart.cpp                                                   */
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

TEST_FORCE_LINK(test_line_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/line_chart.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestLineChart {

// Shows what the chart has prepared for drawing.
class LineChartTestKind : public LineChart {
	GDCLASS(LineChartTestKind, LineChart);

public:
	const Shape &get_shape(int p_series = 0) const { return _get_shapes()[p_series]; }
	uint32_t get_shape_count() const { return _get_shapes().size(); }
	Rect2 get_plot() const { return _get_plot_rect(); }
	const AxisView &get_x() const { return _get_x_view(); }
	const AxisView &get_y() const { return _get_y_view(); }
	int get_hovered_point() const { return _get_hovered().point; }
	bool has_line_sign() const { return _get_legend_sign() == LEGEND_SIGN_LINE; }
	String get_screen_reader_text() const { return _get_accessibility_name(); }
};

static const Size2 sizes[] = { Size2(330, 190), Size2(900, 500), Size2(130, 100) };
static const PackedFloat64Array money = { 100, 120, 90, 160, 150, 210 }; // Anna in the MOCKUP.

// The size and the text size of the pictures of the MOCKUP.
static LineChartTestKind *create(const PackedFloat64Array &p_values = PackedFloat64Array(), const Size2 &p_size = Size2(330, 190)) {
	if (!ClassDB::class_exists("LineChartTestKind")) {
		GDREGISTER_CLASS(LineChartTestKind);
	}
	LineChartTestKind *chart = memnew(LineChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	if (!p_values.is_empty()) {
		chart->add_series(ChartTestKind::create_series("Anna", p_values));
	}
	MessageQueue::get_singleton()->flush();
	return chart;
}

static void fix_range(const Ref<ChartAxis> &p_axis, double p_min, double p_max) {
	p_axis->set_auto_min(false);
	p_axis->set_auto_max(false);
	p_axis->set_min_value(p_min);
	p_axis->set_max_value(p_max);
}

static bool is_near(const Point2 &p_place, const Point2 &p_expected) {
	return p_place.distance_to(p_expected) < 0.05;
}

static bool has_place(const Vector<Point2> &p_line, const Point2 &p_place) {
	for (const Point2 &place : p_line) {
		if (is_near(place, p_place)) {
			return true;
		}
	}
	return false;
}

// The size of the filled area, in units of x times units of the value.
static double get_area(const LineChartTestKind *p_chart) {
	const Vector<Point2> &points = p_chart->get_shape().area;
	double sum = 0.0;
	for (int i = 0; i + 2 < points.size(); i += 3) {
		sum += Math::abs((points[i + 1] - points[i]).cross(points[i + 2] - points[i])) * 0.5;
	}
	const Vector2 unit = p_chart->chart_to_local(1, 1) - p_chart->chart_to_local(0, 0);
	return sum / Math::abs(unit.x * unit.y);
}

static String minute_text(double p_x) {
	return vformat("%02d:%02d", int(p_x) / 60, int(p_x) % 60);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-22: defaults") {
	LineChartTestKind *chart = create();
	CHECK(ClassDB::can_instantiate("LineChart"));
	CHECK_FALSE(chart->is_filled());
	CHECK(chart->get_theme_constant("fill_opacity") == 25);
	CHECK(chart->get_theme_constant("line_width") == 2);
	CHECK(chart->has_line_sign());
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-3: straight, curved and stepped lines") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create(money, size);
		const Ref<ChartSeries> series = chart->get_series()[0];
		series->set_marker(ChartSeries::MARKER_CIRCLE);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));

			series->set_line_shape(ChartSeries::LINE_SHAPE_LINEAR);
			REQUIRE(chart->get_shape().lines.size() == 1);
			REQUIRE(chart->get_shape().lines[0].size() == 6);
			REQUIRE(chart->get_shape().markers.size() == 6);
			for (int i = 0; i < 6; i++) {
				CHECK(is_near(chart->get_shape().lines[0][i], chart->chart_to_local(i, money[i])));
				CHECK(is_near(chart->get_shape().markers[i], chart->chart_to_local(i, money[i])));
			}

			series->set_line_shape(ChartSeries::LINE_SHAPE_CURVED);
			REQUIRE(chart->get_shape().lines.size() == 1);
			const Vector<Point2> curved = chart->get_shape().lines[0];
			CHECK_MESSAGE(curved.size() >= int(chart->get_plot().size.x), "One value for each pixel.");
			for (int i = 0; i < 6; i++) {
				CHECK(has_place(curved, chart->chart_to_local(i, money[i])));
			}
			for (const Point2 &place : curved) {
				const double x = CLAMP(chart->local_to_x(place), 0.0, 5.0);
				const double value = chart->local_to_value(place);
				const double before = money[int(Math::floor(x))];
				const double after = money[int(Math::ceil(x))];
				CHECK(value == doctest::Approx(series->sample(x)).epsilon(0.02));
				CHECK_MESSAGE(value >= MIN(before, after) - 1.5, "Never below its two points.");
				CHECK_MESSAGE(value <= MAX(before, after) + 1.5, "Never above its two points.");
			}

			series->set_line_shape(ChartSeries::LINE_SHAPE_STEPS);
			REQUIRE(chart->get_shape().lines.size() == 1);
			REQUIRE(chart->get_shape().lines[0].size() == 11);
			for (int i = 0; i < 5; i++) {
				CHECK(is_near(chart->get_shape().lines[0][2 * i], chart->chart_to_local(i, money[i])));
				CHECK_MESSAGE(is_near(chart->get_shape().lines[0][2 * i + 1], chart->chart_to_local(i + 1, money[i])), "The value holds until the next point.");
			}
		}
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-11: points in the wrong order") {
	LineChartTestKind *chart = create({ 90, 100, 120 });
	const Ref<ChartSeries> series = chart->get_series()[0];
	series->set_x_values({ 2, 0, 1 });
	REQUIRE(chart->get_shape().lines.size() == 1);
	REQUIRE(chart->get_shape().lines[0].size() == 3);
	CHECK(is_near(chart->get_shape().lines[0][0], chart->chart_to_local(0, 100)));
	CHECK(is_near(chart->get_shape().lines[0][1], chart->chart_to_local(1, 120)));
	CHECK(is_near(chart->get_shape().lines[0][2], chart->chart_to_local(2, 90)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-2: a Curve instead of the points") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create({ 500, 700 }, size);
		const Ref<ChartSeries> series = chart->get_series()[0];
		Ref<Curve> curve;
		curve.instantiate();
		curve->add_point(Vector2(0, 0.1));
		curve->add_point(Vector2(1, 0.9));
		series->set_title("Volume");
		series->set_curve(curve);
		CHECK(chart->get_x().min == 0);
		CHECK(chart->get_x().max == 1);
		CHECK(chart->get_y().min == 0);
		CHECK_MESSAGE(chart->get_y().max == 1, "The range of the curve, not of the points.");
		REQUIRE(chart->get_shape().lines.size() == 1);
		const Vector<Point2> line = chart->get_shape().lines[0];
		CHECK(line.size() >= int(chart->get_plot().size.x));
		for (const Point2 &place : line) {
			CHECK(Math::abs(chart->local_to_value(place) - curve->sample(chart->local_to_x(place))) < 0.01);
		}
		CHECK(chart->get_shape().markers.is_empty());
		series->set_marker(ChartSeries::MARKER_CIRCLE);
		CHECK(chart->get_shape().markers.size() == 2);
		CHECK(chart->get_tooltip(chart->chart_to_local(1, 0.9)) == "Volume: 0.9 (1)");
		CHECK(chart->get_screen_reader_text() == "Volume: first 0.1, last 0.9, lowest 0.1, highest 0.9");

		// It follows the curve.
		curve->set_point_value(1, 0.5);
		CHECK(has_place(chart->get_shape().lines[0], chart->chart_to_local(1, 0.5)));
		curve->set_max_domain(4);
		CHECK(chart->get_x().max == 4);

		series->set_curve(Ref<Curve>());
		REQUIRE(chart->get_shape().lines.size() == 1);
		CHECK(has_place(chart->get_shape().lines[0], chart->chart_to_local(1, 700)));
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-10: line and area stop at a gap") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create({ 20, 24, 22, Math::NaN, Math::INF, 30, 26, 33 }, size);
		const Ref<ChartSeries> series = chart->get_series()[0];
		chart->set_filled(true);
		for (int shape = 0; shape < ChartSeries::LINE_SHAPE_MAX; shape++) {
			series->set_line_shape(ChartSeries::LineShape(shape));
			REQUIRE(chart->get_shape().lines.size() == 2);
			const Vector<Point2> &before = chart->get_shape().lines[0];
			const Vector<Point2> &after = chart->get_shape().lines[1];
			CHECK(is_near(before[before.size() - 1], chart->chart_to_local(2, 22)));
			CHECK(is_near(after[0], chart->chart_to_local(5, 30)));
			REQUIRE(!chart->get_shape().area.is_empty());
			for (const Point2 &place : chart->get_shape().area) {
				const double x = chart->local_to_x(place);
				CHECK((x < 2.01 || x > 4.99));
			}
		}

		// A point between two gaps is a dot.
		series->set_line_shape(ChartSeries::LINE_SHAPE_LINEAR);
		series->set_values({ 1, Math::NaN, 5, Math::NaN, 2, 3 });
		CHECK(chart->get_shape().lines.size() == 1);
		REQUIRE(chart->get_shape().dots.size() == 2);
		CHECK(is_near(chart->get_shape().dots[1], chart->chart_to_local(2, 5)));
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-10: every single point between two gaps has a marker or a dot") {
	PackedFloat64Array values;
	for (int i = 0; i < 200; i++) {
		values.push_back(i % 2 == 0 ? 10 + i % 3 : Math::NaN);
	}
	LineChartTestKind *chart = create(values); // Less room between two points than a marker is wide.
	const Ref<ChartSeries> series = chart->get_series()[0];
	series->set_marker(ChartSeries::MARKER_CIRCLE);
	CHECK(chart->get_shape().dots.size() + chart->get_shape().markers.size() == 100);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-12: no data, one point, equal values") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create(PackedFloat64Array(), size);
		CHECK(chart->get_shape_count() == 0);
		const Ref<ChartSeries> series = ChartTestKind::create_series("Anna", { Math::NaN });
		chart->add_series(series);
		CHECK(chart->get_shape().lines.is_empty());
		CHECK(chart->get_shape().dots.is_empty());

		series->set_values({ 50 });
		series->set_x_values({ 3 });
		CHECK(chart->get_shape().lines.is_empty());
		REQUIRE(chart->get_shape().dots.size() == 1);
		CHECK(is_near(chart->get_shape().dots[0], chart->get_plot().get_center()));
		series->set_marker(ChartSeries::MARKER_SQUARE);
		CHECK_MESSAGE(chart->get_shape().dots.is_empty(), "The marker is enough.");
		CHECK(chart->get_shape().markers.size() == 1);
		chart->add_theme_constant_override("marker_size", 0);
		CHECK(chart->get_shape().dots.size() == 1);
		CHECK(chart->get_shape().markers.is_empty());

		series->set_x_values(PackedFloat64Array());
		series->set_values({ 50, 50, 50, 50 });
		REQUIRE(chart->get_shape().lines.size() == 1);
		REQUIRE(chart->get_shape().lines[0].size() == 4);
		for (int i = 0; i < 4; i++) {
			CHECK(is_near(chart->get_shape().lines[0][i], chart->chart_to_local(i, 50)));
		}

		// So close that no line can be seen.
		fix_range(chart->get_x_axis(), 0, 1000000);
		CHECK(chart->get_shape().lines.is_empty());
		CHECK(chart->get_shape().dots.size() == 1);

		// An empty entry has no shape, but its place in the list.
		chart->set_series({ Ref<ChartSeries>(), series });
		CHECK(chart->get_shape_count() == 2);
		CHECK(chart->get_shape(0).dots.is_empty());
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-5: what is outside a fixed range is cut off") {
	LineChartTestKind *chart = create(money);
	const Ref<ChartSeries> series = chart->get_series()[0];
	series->set_marker(ChartSeries::MARKER_CIRCLE);
	chart->set_filled(true);
	fix_range(chart->get_y_axis(), 0, 150);
	const Rect2 plot = chart->get_plot();
	REQUIRE(chart->get_shape().lines.size() == 2);
	const Rect2 inside = plot.grow_individual(0.01, 1.01, 0.01, 1.01); // Half the width of the line more.
	for (const Vector<Point2> &line : chart->get_shape().lines) {
		for (const Point2 &place : line) {
			CHECK(inside.has_point(place));
		}
	}
	for (const Point2 &place : chart->get_shape().area) {
		CHECK(plot.grow(0.01).has_point(place));
	}
	REQUIRE(chart->get_shape().markers.size() == 4);
	CHECK_MESSAGE(is_near(chart->get_shape().markers[3], chart->chart_to_local(4, 150)), "On the edge, one half is visible.");
	CHECK_MESSAGE(chart->get_tooltip(chart->chart_to_local(3, 160)).is_empty(), "Nothing is there to see.");

	fix_range(chart->get_y_axis(), 1000, 2000);
	CHECK(chart->get_shape().lines.is_empty());
	CHECK(chart->get_shape().area.is_empty());
	CHECK(chart->get_shape().markers.is_empty());

	// The same from left to right, for every shape.
	chart->get_y_axis()->set_auto_min(true);
	chart->get_y_axis()->set_auto_max(true);
	fix_range(chart->get_x_axis(), 0.5, 3);
	for (int shape = 0; shape < ChartSeries::LINE_SHAPE_MAX; shape++) {
		series->set_line_shape(ChartSeries::LineShape(shape));
		REQUIRE(chart->get_shape().lines.size() == 1);
		const Vector<Point2> &line = chart->get_shape().lines[0];
		CHECK(chart->local_to_x(line[0]) == doctest::Approx(0.5).epsilon(0.01));
		CHECK(chart->local_to_x(line[line.size() - 1]) == doctest::Approx(3).epsilon(0.01));
		CHECK(chart->get_shape().markers.size() == 3);
	}

	// Numbers far away do no harm.
	series->set_line_shape(ChartSeries::LINE_SHAPE_LINEAR);
	fix_range(chart->get_y_axis(), 0, 150);
	series->set_values({ 100, 1e300, 90, -1e300, 1 });
	for (const Vector<Point2> &line : chart->get_shape().lines) {
		for (const Point2 &place : line) {
			CHECK(place.is_finite());
			CHECK(chart->get_plot().grow(1.1).has_point(place));
		}
	}
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-34: the area between the line and 0") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create({ 1000, 1100 }, size);
		const Ref<ChartSeries> series = chart->get_series()[0];
		CHECK(chart->get_y().min > 0);
		CHECK(chart->get_shape().area.is_empty());
		chart->set_filled(true);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			series->set_values(money);
			CHECK_MESSAGE(chart->get_y().min == 0, "0 is in the range.");
			CHECK(get_area(chart) == doctest::Approx(675).epsilon(0.001));

			series->set_values({ 20, -20 });
			CHECK_MESSAGE(get_area(chart) == doctest::Approx(10).epsilon(0.001), "One triangle above and one below 0.");
			series->set_values({ -20, -40 });
			CHECK(chart->get_y().max == 0);
			CHECK(get_area(chart) == doctest::Approx(30).epsilon(0.001));
		}
		series->set_line_shape(ChartSeries::LINE_SHAPE_STEPS);
		series->set_values({ 60, 90, 140 });
		CHECK(get_area(chart) == doctest::Approx(150).epsilon(0.001));
		series->set_line_shape(ChartSeries::LINE_SHAPE_LINEAR);

		// A fixed range without 0: to the edge. Above the range: along the edge.
		series->set_values({ 100, 120 });
		fix_range(chart->get_y_axis(), 50, 150);
		CHECK(get_area(chart) == doctest::Approx(60).epsilon(0.001));
		fix_range(chart->get_y_axis(), 0, 110);
		CHECK(get_area(chart) == doctest::Approx(107.5).epsilon(0.001));
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-24: only the lowest and the highest point of a column of pixels") {
	LineChartTestKind *chart = create({ 0 }, Size2(600, 300));
	const Ref<ChartSeries> series = chart->get_series()[0];
	PackedFloat64Array values;
	values.resize(100000);
	for (int i = 0; i < values.size(); i++) {
		values.set(i, 100 * Math::sin(i * 0.0001) + (i * 7919) % 100);
	}
	values.set(50000, 1000);
	series->set_values(values);
	series->set_marker(ChartSeries::MARKER_CIRCLE);
	REQUIRE(chart->get_shape().lines.size() == 1);
	const real_t width = chart->get_plot().size.x;
	CHECK(chart->get_shape().lines[0].size() <= 2 * (width + 2));
	CHECK(has_place(chart->get_shape().lines[0], chart->chart_to_local(50000, 1000)));
	CHECK_MESSAGE(chart->get_shape().markers.size() <= width / 8 + 2, "Markers do not touch.");
	CHECK(chart->get_shape().markers.size() > 10);

	// Prepared once after a change, not for each redraw.
	const Point2 *prepared = chart->get_shape().lines[0].ptr();
	chart->queue_redraw();
	MessageQueue::get_singleton()->flush();
	CHECK(chart->get_shape().lines[0].ptr() == prepared);
	series->add_value(5000);
	CHECK(has_place(chart->get_shape().lines[0], chart->chart_to_local(100000, 5000)));
	chart->set_size(Size2(300, 300));
	CHECK(chart->get_shape().lines[0].size() <= 2 * (chart->get_plot().size.x + 2));

	// A long line starts at the last point of its column, not at the highest.
	series->set_marker(ChartSeries::MARKER_NONE);
	series->set_values({ 0, 10, 5, 5 });
	series->set_x_values({ 0, 0.001, 0.002, 100 });
	REQUIRE(chart->get_shape().lines[0].size() == 4);
	CHECK(is_near(chart->get_shape().lines[0][2], chart->chart_to_local(0.002, 5)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] REQ-14: the mouse finds the nearest point") {
	for (const Size2 &size : sizes) {
		LineChartTestKind *chart = create(money, size);
		chart->get_y_axis()->set_suffix(" G");
		const Ref<ChartSeries> anna = chart->get_series()[0];
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const Point2 place = chart->chart_to_local(3, 160) + Vector2(2, -2);
			CHECK(chart->get_tooltip(place) == "Anna: 160 G (3)");
			CHECK(chart->get_series_at_position(place) == anna);
		}
		CHECK(chart->get_tooltip(Point2(-100, -100)).is_empty());

		// At the same place, the last one is on top.
		const Ref<ChartSeries> ben = ChartTestKind::create_series("Ben", { 160 });
		ben->set_x_values({ 3 });
		chart->add_series(ben);
		CHECK(chart->get_series_at_position(chart->chart_to_local(3, 160)) == ben);

		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(chart->chart_to_local(1, 120));
		chart->gui_input(motion);
		ErrorDetector errors;
		MessageQueue::get_singleton()->flush();
		CHECK(chart->get_hovered_point() == 1);
		CHECK_FALSE(errors.has_error);
		memdelete(chart);
	}

	// As far away as in the MOCKUP.
	LineChartTestKind *chart = create(money);
	CHECK(chart->get_tooltip(chart->chart_to_local(3, 160) + Vector2(5, -15)) == "Anna: 160 (3)");
	CHECK(chart->get_tooltip(chart->chart_to_local(3, 160) + Vector2(0, -40)).is_empty());
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChart] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	const auto draw = [&](LineChartTestKind *p_chart) {
		for (int corner = 0; corner < 4; corner++) {
			p_chart->set_coordinate_anchor(Corner(corner));
			for (int shape = 0; shape < ChartSeries::LINE_SHAPE_MAX; shape++) {
				for (int i = 0; i < p_chart->get_series().size(); i++) {
					Ref<ChartSeries>(p_chart->get_series()[i])->set_line_shape(ChartSeries::LineShape(shape));
				}
				for (const bool filled : { false, true }) {
					p_chart->set_filled(filled);
					p_chart->queue_redraw();
					MessageQueue::get_singleton()->flush();
					CHECK_FALSE(errors.has_error);
				}
			}
		}
		memdelete(p_chart);
	};
	for (const Size2 &size : sizes) {
		draw(create(PackedFloat64Array(), size)); // 4: no data.
		draw(create({ 50 }, size)); // 5: one point.
		draw(create({ 50, 50, 50, 50 }, size)); // 6: equal values.
		draw(create({ 20, 24, 22, Math::NaN, Math::NaN, 30, 26, 33 }, size)); // 7: a gap.
		draw(create({ 20, 34, -12, -25, Math::NaN, 15, 30, 22 }, size)); // 14: below 0 and a gap.

		LineChartTestKind *live = create({ 48 }, size); // 8: live, the oldest points leave.
		const Ref<ChartSeries> damage = live->get_series()[0];
		damage->set_max_point_count(61);
		for (int i = 0; i < 100; i++) {
			damage->add_value(50 + i % 30);
		}
		CHECK(live->get_x().min == 40);
		CHECK(live->get_x().max == 100);
		draw(live);

		// 1, 2, 3, 13 and 10: every marker, whole and cut at the edge.
		for (int marker = 0; marker < ChartSeries::MARKER_MAX; marker++) {
			for (const bool fixed : { false, true }) {
				LineChartTestKind *chart = create(money, size);
				Ref<ChartSeries>(chart->get_series()[0])->set_marker(ChartSeries::Marker(marker));
				if (fixed) {
					fix_range(chart->get_y_axis(), 0, 150);
				}
				draw(chart);
			}
		}

		LineChartTestKind *labels = create({ 40, 80, 55, 120, 90 }, size); // 11: own labels.
		Ref<ChartSeries>(labels->get_series()[0])->set_x_values({ 0, 30, 60, 90, 120 });
		labels->get_x_axis()->set_label_callback(callable_mp_static(&minute_text));
		CHECK(labels->get_tooltip(labels->chart_to_local(90, 120)) == "Anna: 120 (01:30)");
		draw(labels);

		LineChartTestKind *small = create(money, size); // 12: no grid, no labels.
		for (const Ref<ChartAxis> &axis : { small->get_x_axis(), small->get_y_axis() }) {
			axis->set_grid_visible(false);
			axis->set_labels_visible(false);
		}
		draw(small);

		LineChartTestKind *several = create(money, size); // 15: several areas, each with its marker.
		several->add_series(ChartTestKind::create_series("Ben", { 60, 90, 140, 80, 180, 120 }));
		CHECK(several->get_shape(0).markers.size() == 6);
		CHECK(several->get_shape(1).markers.size() == 6);
		draw(several);
	}
}

} // namespace TestLineChart

#endif // ADVANCED_GUI_DISABLED
