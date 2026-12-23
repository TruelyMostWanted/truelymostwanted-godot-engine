/**************************************************************************/
/*  test_scatter_chart.cpp                                                */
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

TEST_FORCE_LINK(test_scatter_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "scene/gui/scatter_chart.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestScatterChart {

// Shows what the chart has prepared for drawing.
class ScatterChartTestKind : public ScatterChart {
	GDCLASS(ScatterChartTestKind, ScatterChart);

public:
	const Shape &get_shape(int p_series = 0) const { return _get_shapes()[p_series]; }
	Rect2 get_plot() const { return _get_plot_rect(); }
	const AxisView &get_x() const { return _get_x_view(); }
	const AxisView &get_y() const { return _get_y_view(); }
	bool has_marker_sign() const { return _get_legend_sign() == LEGEND_SIGN_MARKER; }
	ChartSeries::Marker get_marker_of(int p_series) const { return _get_marker(p_series); }
};

static const Size2 sizes[] = { Size2(330, 190), Size2(900, 500), Size2(130, 100) };

// Price and damage of the swords in the MOCKUP.
static const PackedFloat64Array prices = { 120, 200, 300, 310, 420, 520 };
static const PackedFloat64Array damages = { 14, 18, 22, 35, 30, 44 };

// The size and the text size of the pictures of the MOCKUP.
static ScatterChartTestKind *create(const PackedFloat64Array &p_x_values = PackedFloat64Array(), const PackedFloat64Array &p_values = PackedFloat64Array(), const Size2 &p_size = Size2(330, 190)) {
	if (!ClassDB::class_exists("ScatterChartTestKind")) {
		GDREGISTER_CLASS(ScatterChartTestKind);
	}
	ScatterChartTestKind *chart = memnew(ScatterChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	if (!p_values.is_empty()) {
		const Ref<ChartSeries> series = ChartTestKind::create_series("Swords", p_values);
		series->set_x_values(p_x_values);
		chart->add_series(series);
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

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-22: defaults") {
	ScatterChartTestKind *chart = create(prices, damages);
	CHECK(ClassDB::can_instantiate("ScatterChart"));
	CHECK(chart->get_theme_constant("marker_opacity") == 70);
	CHECK(chart->has_marker_sign());
	CHECK_MESSAGE(chart->get_marker_of(0) == ChartSeries::MARKER_CIRCLE, "One series has circles.");
	chart->add_series(ChartTestKind::create_series("Bows", { 1, 2 }));
	CHECK(chart->get_marker_of(0) == ChartSeries::MARKER_CIRCLE);
	CHECK(chart->get_marker_of(1) == ChartSeries::MARKER_SQUARE);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-33: a marker for each point") {
	for (const Size2 &size : sizes) {
		ScatterChartTestKind *chart = create(prices, damages, size);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			REQUIRE(chart->get_shape().points.size() == 6);
			for (int i = 0; i < 6; i++) {
				CHECK(chart->get_shape().points[i].index == i);
				CHECK(is_near(chart->get_shape().points[i].place, chart->chart_to_local(prices[i], damages[i])));
			}
		}
		memdelete(chart);
	}

	// Without `x_values`: 0, 1, 2. Gaps have no marker.
	ScatterChartTestKind *chart = create(PackedFloat64Array(), { 5, Math::NaN, 7, Math::INF });
	REQUIRE(chart->get_shape().points.size() == 2);
	CHECK(is_near(chart->get_shape().points[1].place, chart->chart_to_local(2, 7)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-33: both axes go on to a round number") {
	ScatterChartTestKind *chart = create(prices, damages);
	CHECK(chart->get_x().min == 0);
	CHECK(chart->get_x().max == 600);
	CHECK_MESSAGE(chart->get_y().min == 10, "0 only if the data needs it.");
	CHECK(chart->get_y().max == 50);
	const Ref<ChartSeries> series = chart->get_series()[0];

	// One point stands in the middle.
	series->set_values({ 50 });
	series->set_x_values({ 3 });
	CHECK(chart->get_x().min == 2);
	CHECK(chart->get_x().max == 4);
	CHECK(chart->get_y().min == 45);
	CHECK(chart->get_y().max == 55);
	REQUIRE(chart->get_shape().points.size() == 1);
	CHECK(is_near(chart->get_shape().points[0].place, chart->get_plot().get_center()));

	// The points at both ends are there, also with numbers that are not exact.
	series->set_values({ 0.1, 0.2, 0.3, 0.7 });
	series->set_x_values({ 0.3, 0.6, 0.9, 1.2 });
	CHECK(chart->get_shape().points.size() == 4);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-5: a point outside a fixed range is not drawn") {
	for (const Size2 &size : sizes) {
		ScatterChartTestKind *chart = create(prices, damages, size);
		fix_range(chart->get_y_axis(), 0, 30);
		REQUIRE(chart->get_shape().points.size() == 4);
		CHECK(chart->get_shape().points[2].index == 2);
		CHECK_MESSAGE(chart->get_shape().points[3].index == 4, "30 is on the edge.");
		CHECK(chart->get_tooltip(chart->chart_to_local(420, 30)) == "Swords: 30 (420)");
		fix_range(chart->get_x_axis(), 150, 250);
		REQUIRE(chart->get_shape().points.size() == 1);
		CHECK(chart->get_shape().points[0].index == 1);
		fix_range(chart->get_x_axis(), 1000, 2000);
		CHECK(chart->get_shape().points.is_empty());
		CHECK(chart->get_shape().indices.is_empty());
		CHECK(chart->get_tooltip(chart->get_plot().get_center()).is_empty());
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-33: the nearest point, the later one wins") {
	for (const Size2 &size : { Size2(330, 190), Size2(900, 500) }) {
		ScatterChartTestKind *chart = create(prices, damages, size);
		const Ref<ChartSeries> swords = chart->get_series()[0];
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			CHECK(chart->get_tooltip(chart->chart_to_local(310, 35) + Vector2(3, 3)) == "Swords: 35 (310)");
			CHECK(chart->get_series_at_position(chart->chart_to_local(520, 44)) == swords);
		}
		CHECK_MESSAGE(chart->get_tooltip(chart->chart_to_local(310, 35) + Vector2(-16, -16)) == "Swords: 35 (310)", "As far away as in the MOCKUP.");
		CHECK(chart->get_tooltip(chart->chart_to_local(520, 44) + Vector2(-26, 0)).is_empty());

		// At the same place: the later series, and the later point of one series.
		const Ref<ChartSeries> bows = ChartTestKind::create_series("Bows", { 35, 35 });
		bows->set_x_values({ 310, 310 });
		chart->add_series(bows);
		CHECK(chart->get_series_at_position(chart->chart_to_local(310, 35)) == bows);
		REQUIRE(chart->get_shape(1).points.size() == 1);
		CHECK(chart->get_shape(1).points[0].index == 1);
		CHECK_MESSAGE(chart->get_shape(0).points.size() == 6, "Each series on its own.");
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-33: markers let others shine through") {
	ScatterChartTestKind *chart = create(prices, damages);
	const Ref<ChartSeries> series = chart->get_series()[0];
	series->set_marker(ChartSeries::MARKER_SQUARE);
	const Color color = chart->get_series_color(series);
	REQUIRE(chart->get_shape().colors.size() == 1);
	CHECK(chart->get_shape().colors[0].is_equal_approx(Color(color, 0.7)));
	chart->add_theme_constant_override("marker_opacity", 250);
	CHECK_MESSAGE(chart->get_shape().colors[0].is_equal_approx(color), "Outside counts as the nearest end.");
	chart->add_theme_constant_override("marker_opacity", -1);
	CHECK(chart->get_shape().colors[0].a == 0);

	// A series with its own color keeps its own alpha as well.
	chart->add_theme_constant_override("marker_opacity", 50);
	series->set_automatic_color(false);
	series->set_color(Color(1, 0, 0, 0.5));
	CHECK(chart->get_shape().colors[0].is_equal_approx(Color(1, 0, 0, 0.25)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-43: one mesh for a series, one marker for a pixel") {
	for (int marker = 0; marker < ChartSeries::MARKER_MAX; marker++) {
		ScatterChartTestKind *chart = create(prices, damages);
		const Ref<ChartSeries> series = chart->get_series()[0];
		series->set_marker(ChartSeries::Marker(marker));
		const Vector<Point2> vertices = chart->get_shape().vertices;
		const Vector<int> indices = chart->get_shape().indices;
		const int color_count = chart->get_shape().colors.size();
		REQUIRE(!vertices.is_empty());
		CHECK(vertices.size() % 6 == 0);
		CHECK(indices.size() % 18 == 0);
		CHECK((color_count == 1 || color_count == vertices.size()));
		const int corner_count = vertices.size() / 6;
		const real_t reach = marker == ChartSeries::MARKER_NONE ? 1.5 : 7;
		for (int i = 0; i < vertices.size(); i++) {
			CHECK(vertices[i].distance_to(chart->get_shape().points[i / corner_count].place) <= reach);
		}
		for (int i = 0; i < indices.size(); i++) {
			CHECK_MESSAGE(indices[i] / corner_count == i / (indices.size() / 6), "No triangle between two markers.");
		}
		chart->add_theme_constant_override("marker_size", 0);
		CHECK_MESSAGE(chart->get_shape().indices.is_empty() == (marker != ChartSeries::MARKER_NONE), "Small dots have their own size.");
		memdelete(chart);
	}

	// Very many points.
	ScatterChartTestKind *chart = create({ 0 }, { 0 });
	const Ref<ChartSeries> series = chart->get_series()[0];
	PackedFloat64Array values;
	PackedFloat64Array x_values;
	for (int i = 0; i < 100000; i++) {
		values.push_back((int64_t(i) * 7919) % 1009);
		x_values.push_back((int64_t(i) * 104729) % 2003);
	}
	series->set_values(values);
	series->set_x_values(x_values);
	const Rect2 plot = chart->get_plot();
	CHECK(chart->get_shape().points.size() <= (plot.size.x + 2) * (plot.size.y + 2));
	CHECK(chart->get_shape().points.size() > 10000);
	CHECK(chart->get_shape().points[chart->get_shape().points.size() - 1].index == 99999);

	// Prepared once after a change, not for each redraw.
	const Point2 *prepared = chart->get_shape().vertices.ptr();
	chart->queue_redraw();
	MessageQueue::get_singleton()->flush();
	CHECK(chart->get_shape().vertices.ptr() == prepared);
	series->add_point(1000, 500);
	CHECK(chart->get_shape().points[chart->get_shape().points.size() - 1].index == 100000);
	chart->set_size(Size2(200, 150));
	CHECK(chart->get_shape().points.size() <= (chart->get_plot().size.x + 2) * (chart->get_plot().size.y + 2));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] REQ-2: the points of a series with a Curve") {
	ScatterChartTestKind *chart = create(prices, damages);
	CHECK(chart->get_configuration_warnings().is_empty());
	Ref<Curve> curve;
	curve.instantiate();
	Ref<ChartSeries>(chart->get_series()[0])->set_curve(curve);
	CHECK(chart->get_shape().points.size() == 6);
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "Series 0 shows a Curve. A ScatterChart draws its points instead.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][ScatterChart] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	const auto draw = [&](ScatterChartTestKind *p_chart) {
		for (int corner = 0; corner < 4; corner++) { // 10: from every corner.
			p_chart->set_coordinate_anchor(Corner(corner));
			for (int marker = 0; marker < ChartSeries::MARKER_MAX; marker++) {
				for (int i = 0; i < p_chart->get_series().size(); i++) {
					Ref<ChartSeries>(p_chart->get_series()[i])->set_marker(ChartSeries::Marker(marker));
				}
				p_chart->queue_redraw();
				MessageQueue::get_singleton()->flush();
				CHECK_FALSE(errors.has_error);
			}
		}
		memdelete(p_chart);
	};
	const PackedFloat64Array none;
	for (const Size2 &size : sizes) {
		draw(create(prices, damages, size)); // 1: one series.
		ScatterChartTestKind *several = create(prices, damages, size); // 2: several series.
		several->add_series(ChartTestKind::create_series("Bows", { 30, 28, 35 }));
		draw(several);
		draw(create(none, none, size)); // 3: no data.
		draw(create(none, { Math::NaN }, size));
		draw(create({ 3 }, { 50 }, size)); // 4: one point.
		draw(create({ 50, 50, 50.1, 51 }, { 48, 48, 48.1, 49 }, size)); // 5: on top of each other.
		draw(create({ 1, 2, 3, 4, 5, 6 }, { -20, 14, 30, -35, 8, 25 }, size)); // 7: below 0.

		PackedFloat64Array values;
		for (int i = 0; i < 3000; i++) {
			values.push_back((i * 7919) % 97);
		}
		draw(create(none, values, size)); // 6: very many points.

		ScatterChartTestKind *fixed = create(prices, damages, size); // 8: a fixed range.
		fix_range(fixed->get_y_axis(), 0, 30);
		draw(fixed);

		ScatterChartTestKind *hovered = create(prices, damages, size); // 9: the mouse is over a point.
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(hovered->chart_to_local(310, 35));
		hovered->gui_input(motion);
		draw(hovered);
	}
}

} // namespace TestScatterChart

#endif // ADVANCED_GUI_DISABLED
