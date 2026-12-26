/**************************************************************************/
/*  test_bar_chart.cpp                                                    */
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

TEST_FORCE_LINK(test_bar_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/bar_chart.h"
#include "scene/gui/line_chart.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestBarChart {

// Shows what the chart has calculated.
class BarChartTestKind : public BarChart {
	GDCLASS(BarChartTestKind, BarChart);

public:
	Rect2 get_plot() const { return _get_plot_rect(); }
	const AxisView &get_x() const { return _get_x_view(); }
	const AxisView &get_y() const { return _get_y_view(); }
	bool has_square_sign() const { return _get_legend_sign() == LEGEND_SIGN_SQUARE; }
	Color get_sign_marker_color() const { return _get_inner_marker_color(); }
	Rect2 get_visible_rect(int p_series, int p_index) const { return _get_visible_rect(_get_bars()[p_series][p_index]); }

	bool has_marker(int p_series, int p_index) const {
		Point2 place;
		return _get_marker_place(_get_bars()[p_series][p_index], place);
	}

	Point2 get_marker_place(int p_series, int p_index) const {
		Point2 place;
		_get_marker_place(_get_bars()[p_series][p_index], place);
		return place;
	}

	String get_labels() const {
		PackedStringArray texts;
		for (const String &label : get_x().labels) {
			texts.push_back(label);
		}
		return String(" ").join(texts);
	}
};

static const Size2 sizes[] = { Size2(330, 190), Size2(900, 500), Size2(130, 100) };

// The data of the MOCKUP: iron, wood, wheat and fish.
static const PackedFloat64Array anna_values = { 50, 80, 65, 90 };
static const PackedFloat64Array ben_values = { 70, 40, 85, 60 };
static const PackedFloat64Array anna_losses = { 60, -30, 45, -50 };
static const PackedFloat64Array ben_losses = { 30, 40, -25, -20 };

// A script with one text for each bar. Any other x is an error there.
static String item_text(double p_x) {
	const char *items[] = { "Iron", "Wood", "Wheat", "Fish" };
	const int index = p_x;
	return index == p_x && index >= 0 && index < 4 ? items[index] : "WRONG";
}

// The size and the text size of the pictures of the MOCKUP.
static BarChartTestKind *create(const PackedFloat64Array &p_anna = PackedFloat64Array(), const PackedFloat64Array &p_ben = PackedFloat64Array(), const Size2 &p_size = Size2(330, 190)) {
	if (!ClassDB::class_exists("BarChartTestKind")) {
		GDREGISTER_CLASS(BarChartTestKind);
	}
	BarChartTestKind *chart = memnew(BarChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	if (!p_anna.is_empty()) {
		chart->add_series(ChartTestKind::create_series("Anna", p_anna));
	}
	if (!p_ben.is_empty()) {
		chart->add_series(ChartTestKind::create_series("Ben", p_ben));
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

static bool is_near(double p_number, double p_expected) {
	return Math::abs(p_number - p_expected) < 0.05;
}

// Whether the bar goes exactly from one value to the other.
static bool is_between(const BarChartTestKind *p_chart, const Rect2 &p_rect, double p_from, double p_to) {
	const real_t from = p_chart->chart_to_local(0, p_from).y;
	const real_t to = p_chart->chart_to_local(0, p_to).y;
	return is_near(p_rect.position.y, MIN(from, to)) && is_near(p_rect.get_end().y, MAX(from, to));
}

static Rect2 get_rect(const BarChartTestKind *p_chart, int p_series, int p_index) {
	return p_chart->get_bar_rect(p_chart->get_series()[p_series], p_index);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-22: defaults") {
	BarChartTestKind *chart = create();
	CHECK(ClassDB::can_instantiate("BarChart"));
	CHECK_FALSE(chart->is_stacked());
	CHECK(chart->get_theme_constant("bar_separation") == 2);
	CHECK(chart->get_theme_constant("group_separation") == 12);
	CHECK(chart->get_theme_constant("bar_max_width") == 64);
	CHECK(chart->has_square_sign());
	CHECK(chart->get_sign_marker_color() == chart->get_theme_color("marker_color"));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-27: the same data as a line and as bars") {
	BarChartTestKind *bar_chart = create(anna_values);
	const Ref<ChartSeries> series = bar_chart->get_series()[0];
	LineChart *line_chart = memnew(LineChart);
	SceneTree::get_singleton()->get_root()->add_child(line_chart);
	line_chart->set_size(Size2(330, 190));
	line_chart->set_series(bar_chart->get_series());
	CHECK(line_chart->get_tooltip(line_chart->chart_to_local(1, 80)) == "Anna: 80 (1)");
	CHECK(bar_chart->get_tooltip(bar_chart->chart_to_local(1, 40)) == "Anna: 80 (1)");

	series->set_point(1, 1, 30);
	CHECK(line_chart->get_tooltip(line_chart->chart_to_local(1, 30)) == "Anna: 30 (1)");
	CHECK(bar_chart->get_tooltip(bar_chart->chart_to_local(1, 15)) == "Anna: 30 (1)");
	CHECK(is_between(bar_chart, bar_chart->get_bar_rect(series, 1), 0, 30));
	memdelete(line_chart);
	memdelete(bar_chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-28: bars start at 0") {
	for (const Size2 &size : sizes) {
		BarChartTestKind *chart = create({ 100, 101 }, PackedFloat64Array(), size);
		const Ref<ChartSeries> series = chart->get_series()[0];
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const bool top = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT;
			const Rect2 plot = chart->get_plot();

			series->set_values({ 100, 101 });
			CHECK_MESSAGE(chart->get_y().min == 0, "0 is in the range.");
			CHECK(is_between(chart, chart->get_bar_rect(series, 0), 0, 100));
			CHECK(is_between(chart, chart->get_bar_rect(series, 1), 0, 101));
			const Rect2 rect = chart->get_bar_rect(series, 0);
			CHECK_MESSAGE(is_near(top ? rect.position.y : rect.get_end().y, top ? plot.position.y : plot.get_end().y), "It stands on the x axis.");

			// Below 0, the other way.
			series->set_values({ 60, -30 });
			CHECK(chart->get_y().min < 0);
			CHECK(is_between(chart, chart->get_bar_rect(series, 0), 0, 60));
			CHECK(is_between(chart, chart->get_bar_rect(series, 1), 0, -30));
			const real_t zero = chart->chart_to_local(0, 0).y;
			CHECK((chart->get_bar_rect(series, 0).get_center().y < zero) == !top);
			CHECK((chart->get_bar_rect(series, 1).get_center().y < zero) == top);

			series->set_values({ -60, -30 });
			CHECK(chart->get_y().max == 0);
			CHECK(is_between(chart, chart->get_bar_rect(series, 0), 0, -60));
		}
		memdelete(chart);
	}

	BarChartTestKind *chart = create({ 100, 101 });
	CHECK_MESSAGE(chart->get_y().max == 150, "The example of the ClassRef.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-29: side by side") {
	for (const Size2 &size : { Size2(330, 190), Size2(300, 500) }) {
		BarChartTestKind *chart = create(anna_values, ben_values, size);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const bool right = corner == CORNER_TOP_RIGHT || corner == CORNER_BOTTOM_RIGHT;
			const real_t width = (chart->get_plot().size.x / 4 - 12 - 2) / 2;
			for (int i = 0; i < 4; i++) {
				const Rect2 anna = get_rect(chart, 0, i);
				const Rect2 ben = get_rect(chart, 1, i);
				CHECK(is_near(anna.size.x, width));
				CHECK(is_near(ben.size.x, width));
				CHECK_MESSAGE(is_near(right ? anna.position.x - ben.get_end().x : ben.position.x - anna.get_end().x, 2), "In the order of the series, along the x axis.");
				CHECK_MESSAGE(is_near(anna.merge(ben).get_center().x, chart->chart_to_local(i, 0).x), "Both around the middle of their place.");
				CHECK(is_between(chart, anna, 0, anna_values[i]));
				CHECK(is_between(chart, ben, 0, ben_values[i]));
			}
			const real_t distance = right ? get_rect(chart, 1, 0).position.x - get_rect(chart, 0, 1).get_end().x : get_rect(chart, 0, 1).position.x - get_rect(chart, 1, 0).get_end().x;
			CHECK(is_near(distance, 12));
		}
		memdelete(chart);
	}

	// An empty entry has no room. A series without a value here has.
	BarChartTestKind *chart = create({ 50 }, { 70, 40 });
	const TypedArray<ChartSeries> both = chart->get_series();
	const Rect2 ben = get_rect(chart, 1, 1);
	CHECK(ben.get_center().x > chart->chart_to_local(1, 0).x);
	chart->set_series({ both[0], Ref<ChartSeries>(), both[1] });
	CHECK(chart->get_bar_rect(both[1], 1).is_equal_approx(ben));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-29: stacked") {
	for (const Size2 &size : sizes) {
		BarChartTestKind *chart = create(anna_values, ben_values, size);
		chart->set_stacked(true);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const bool top = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT;
			CHECK_MESSAGE(chart->get_y().max >= 150, "The sums fit.");
			for (int i = 0; i < 4; i++) {
				const Rect2 anna = get_rect(chart, 0, i);
				const Rect2 ben = get_rect(chart, 1, i);
				CHECK(is_between(chart, anna, 0, anna_values[i]));
				CHECK(is_near(anna.position.x, ben.position.x));
				CHECK(is_near(anna.size.x, ben.size.x));
				const real_t end = chart->chart_to_local(i, anna_values[i] + ben_values[i]).y;
				CHECK(is_near(top ? ben.get_end().y : ben.position.y, end));
				CHECK_MESSAGE(is_near(top ? ben.position.y - anna.get_end().y : anna.position.y - ben.get_end().y, 2), "The gap between two parts.");
			}
		}
		memdelete(chart);
	}

	// Above and below 0 on their own. The numbers are those of the MOCKUP.
	BarChartTestKind *chart = create(anna_losses, ben_losses);
	CHECK(chart->get_y().min == -50);
	chart->set_stacked(true);
	CHECK(chart->get_y().min == -100);
	CHECK(chart->get_y().max == 100);
	CHECK(is_between(chart, get_rect(chart, 0, 1), 0, -30));
	CHECK(is_between(chart, get_rect(chart, 1, 1), 0, 40));
	CHECK(is_between(chart, get_rect(chart, 0, 2), 0, 45));
	CHECK(is_between(chart, get_rect(chart, 1, 2), 0, -25));
	CHECK(is_near(get_rect(chart, 1, 3).get_end().y, chart->chart_to_local(3, -70).y));
	CHECK(is_near(get_rect(chart, 1, 3).position.y, chart->chart_to_local(3, -50).y + 2));
	CHECK(chart->get_tooltip(chart->chart_to_local(3, -60)) == "Ben: -20 (3)");

	// A thin part keeps one pixel.
	Ref<ChartSeries>(chart->get_series()[1])->set_values({ 1.5, 0, 0, 0 });
	CHECK(is_near(get_rect(chart, 1, 0).size.y, 1));

	// A sum beyond all numbers does no harm.
	ErrorDetector errors;
	for (int i = 0; i < 2; i++) {
		Ref<ChartSeries>(chart->get_series()[i])->set_values({ 1.7e308, -1.7e308 });
	}
	CHECK(get_rect(chart, 1, 0).is_finite());
	CHECK_FALSE(errors.has_error);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-31: every bar is complete, its label under the middle") {
	for (const Size2 &size : sizes) {
		BarChartTestKind *chart = create(anna_values, ben_values, size);
		chart->get_x_axis()->set_label_callback(callable_mp_static(&item_text));
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const Rect2 plot = chart->get_plot().grow(0.05);
			CHECK(chart->get_x().min == -0.5);
			CHECK(chart->get_x().max == 3.5);
			for (int i = 0; i < 4; i++) {
				CHECK(plot.encloses(get_rect(chart, 0, i)));
				CHECK(plot.encloses(get_rect(chart, 1, i)));
			}
			for (const double tick : chart->get_x().ticks) {
				CHECK_MESSAGE(tick == Math::round(tick), "Only where bars are.");
			}
			CHECK_FALSE(chart->get_labels().contains("WRONG"));
		}
		memdelete(chart);
	}

	BarChartTestKind *chart = create(anna_values);
	const Ref<ChartSeries> series = chart->get_series()[0];
	chart->get_x_axis()->set_label_callback(callable_mp_static(&item_text));
	CHECK(chart->get_labels() == "Iron Wood Wheat Fish");
	REQUIRE_MESSAGE(chart->get_x().grid_lines.size() == 3, "Between the bars.");
	CHECK(chart->get_x().grid_lines[0] == 0.5);
	CHECK(chart->get_x().grid_lines[2] == 2.5);
	CHECK(is_near(get_rect(chart, 0, 0).size.x, chart->get_plot().size.x / 4 - 12));

	// Days with a different distance: the smallest one is the room for one bar.
	chart->get_x_axis()->set_label_callback(Callable());
	series->set_x_values({ 1, 2, 5, 9 });
	CHECK(chart->get_labels() == "1 2 5 9");
	CHECK(chart->get_x().min == 0.5);
	CHECK(chart->get_x().max == 9.5);
	REQUIRE(chart->get_x().grid_lines.size() == 3);
	CHECK(chart->get_x().grid_lines[0] == 1.5);
	CHECK(chart->get_x().grid_lines[1] == 2.5);
	CHECK(chart->get_x().grid_lines[2] == 5.5);
	for (int i = 0; i < 4; i++) {
		CHECK(is_near(get_rect(chart, 0, i).get_center().x, chart->chart_to_local(series->get_x_values()[i], 0).x));
		CHECK(get_rect(chart, 0, i).size.x < chart->get_plot().size.x / 9);
	}

	// `tick_step` is the choice of the script.
	chart->get_x_axis()->set_tick_step(3);
	CHECK(chart->get_labels() == "3 6 9");
	chart->get_x_axis()->set_tick_step(0);

	// Half a place more also with a fixed range.
	series->set_x_values(PackedFloat64Array());
	fix_range(chart->get_x_axis(), 1, 2);
	CHECK(chart->get_x().min == 0.5);
	CHECK(chart->get_x().max == 2.5);
	CHECK(chart->get_labels() == "1 2");
	CHECK_FALSE(chart->get_visible_rect(0, 0).has_area());
	CHECK(chart->get_visible_rect(0, 1).is_equal_approx(get_rect(chart, 0, 1)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-31: one bar does not fill the chart") {
	for (const Size2 &size : sizes) {
		for (const double x : { 0.0, 3.0, -500.0, 1790000000.0 }) {
			BarChartTestKind *chart = create({ 50 }, PackedFloat64Array(), size);
			const Ref<ChartSeries> series = chart->get_series()[0];
			series->set_x_values({ x });
			const Rect2 plot = chart->get_plot();
			const Rect2 rect = chart->get_bar_rect(series, 0);
			CHECK(is_near(rect.get_center().x, plot.get_center().x));
			CHECK(is_near(rect.size.x, MIN(plot.size.x - 12, 64)));
			CHECK(chart->get_x().ticks.size() == 1);
			CHECK(chart->get_x().grid_lines.is_empty());

			chart->add_theme_constant_override("bar_max_width", 20);
			CHECK(is_near(chart->get_bar_rect(series, 0).size.x, 20));
			chart->add_theme_constant_override("bar_max_width", 0);
			CHECK_MESSAGE(is_near(chart->get_bar_rect(series, 0).size.x, plot.size.x - 12), "No limit.");
			chart->add_theme_constant_override("group_separation", -5);
			CHECK_MESSAGE(is_near(chart->get_bar_rect(series, 0).size.x, plot.size.x), "Below 0 counts as 0.");
			memdelete(chart);
		}
	}
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-31: little room") {
	BarChartTestKind *chart = create();
	PackedFloat64Array values;
	for (int i = 0; i < 120; i++) {
		values.push_back(60 + 40 * Math::sin(i * 0.1));
	}
	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna", values);
	chart->add_series(anna);
	CHECK(chart->get_labels() == "0 20 40 60 80 100");
	CHECK_MESSAGE(chart->get_x().grid_lines.is_empty(), "Not every bar has a label.");
	const real_t place = chart->get_plot().size.x / 120;
	const real_t width = chart->get_bar_rect(anna, 0).size.x;
	CHECK(width >= 1);
	CHECK(width < place);
	for (int i = 1; i < 120; i++) {
		CHECK_MESSAGE(chart->get_bar_rect(anna, i).position.x > chart->get_bar_rect(anna, i - 1).get_end().x, "There is still a gap.");
	}

	// More bars than pixels: one pixel each, and all of them in the grid.
	const Ref<ChartSeries> ben = ChartTestKind::create_series("Ben", values);
	chart->add_series(ben);
	for (const int count : { 300, 5000 }) {
		values.resize(count);
		values.fill(50);
		anna->set_values(values);
		ben->set_values(values);
		const Rect2 plot = chart->get_plot().grow(0.6);
		for (const int i : { 0, count / 2, count - 1 }) {
			CHECK(is_near(chart->get_bar_rect(anna, i).size.x, 1));
			CHECK(is_near(chart->get_bar_rect(ben, i).size.x, 1));
			CHECK(plot.encloses(chart->get_bar_rect(anna, i)));
			CHECK(plot.encloses(chart->get_bar_rect(ben, i)));
		}
		CHECK(chart->get_x().ticks.size() <= plot.size.x / 8);
		ErrorDetector errors;
		MessageQueue::get_singleton()->flush();
		CHECK_FALSE(errors.has_error);
	}
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-32: place and size of a bar") {
	BarChartTestKind *chart = create({ 50, Math::NaN, 65, Math::INF }, { 1, 2, 3, 4 });
	const Ref<ChartSeries> anna = chart->get_series()[0];
	ErrorDetector errors;
	for (const bool stacked : { false, true }) {
		chart->set_stacked(stacked);
		CHECK_MESSAGE(chart->get_bar_rect(anna, 1) == Rect2(), "A gap has no bar.");
		CHECK(chart->get_bar_rect(anna, 3) == Rect2());
		CHECK_MESSAGE(chart->get_x().max == 3.5, "Its room stays free.");
		CHECK(is_between(chart, chart->get_bar_rect(anna, 2), 0, 65));
	}
	chart->set_stacked(false);

	// What is cut off is still part of it.
	fix_range(chart->get_y_axis(), 40, 60);
	CHECK(is_between(chart, chart->get_bar_rect(anna, 2), 0, 65));
	const Rect2 visible = chart->get_visible_rect(0, 2);
	CHECK(is_near(visible.position.y, chart->get_plot().position.y));
	CHECK(is_near(visible.get_end().y, chart->get_plot().get_end().y));
	CHECK_MESSAGE(chart->get_bar_rect(chart->get_series()[1], 0).size.y > 0, "Also when nothing of it can be seen.");
	CHECK_FALSE(chart->get_visible_rect(1, 0).has_area());
	CHECK_FALSE(errors.has_error);

	const auto check_error = [&](const Ref<ChartSeries> &p_series, int p_index) {
		errors.clear();
		ERR_PRINT_OFF;
		const Rect2 rect = chart->get_bar_rect(p_series, p_index);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
		CHECK(rect == Rect2());
	};
	check_error(Ref<ChartSeries>(), 0);
	check_error(ChartTestKind::create_series("Cem", { 1 }), 0);
	check_error(anna, -1);
	check_error(anna, 4);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-14: the whole height above and below a bar") {
	for (const Size2 &size : { Size2(330, 190), Size2(900, 500) }) {
		BarChartTestKind *chart = create(anna_values, ben_values, size);
		const Ref<ChartSeries> anna = chart->get_series()[0];
		const Ref<ChartSeries> ben = chart->get_series()[1];
		chart->get_y_axis()->set_suffix(" G");
		chart->get_x_axis()->set_label_callback(callable_mp_static(&item_text));
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			for (const double value : { 1.0, 40.0, chart->get_y().max - 1.0 }) { // The larger chart ends at 90.
				const real_t y = chart->chart_to_local(0, value).y;
				const Point2 over_ben = Point2(chart->get_bar_rect(ben, 0).get_center().x, y);
				CHECK(chart->get_tooltip(over_ben) == "Ben: 70 G (Iron)");
				CHECK(chart->get_series_at_position(over_ben) == ben);
				CHECK(chart->get_series_at_position(Point2(chart->get_bar_rect(anna, 0).get_center().x, y)) == anna);
			}
			CHECK_MESSAGE(chart->get_tooltip(chart->chart_to_local(0.5, 20)).is_empty(), "Between two places.");
		}
		CHECK(chart->get_tooltip(Point2(-100, -100)).is_empty());

		// In a stack, the nearest part. Its own value, not the sum.
		chart->set_stacked(true);
		CHECK(chart->get_tooltip(chart->chart_to_local(0, 20)) == "Anna: 50 G (Iron)");
		CHECK(chart->get_tooltip(chart->chart_to_local(0, 100)) == "Ben: 70 G (Iron)");
		CHECK(chart->get_tooltip(chart->chart_to_local(0, 145)) == "Ben: 70 G (Iron)");

		// No bar, no tooltip. A bar of 0 has one.
		chart->set_stacked(false);
		chart->remove_series(ben);
		anna->set_values({ 0, Math::NaN, 65, 30 });
		CHECK(chart->get_tooltip(chart->chart_to_local(0, 50)) == "Anna: 0 G (Iron)");
		CHECK(chart->get_tooltip(chart->chart_to_local(1, 50)).is_empty());
		fix_range(chart->get_y_axis(), 40, 80);
		CHECK(chart->get_tooltip(chart->chart_to_local(2, 70)) == "Anna: 65 G (Wheat)");
		CHECK(chart->get_tooltip(chart->chart_to_local(3, 70)).is_empty());
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-7: the marker of the series near the end of its bars") {
	BarChartTestKind *chart = create(anna_losses, ben_losses);
	for (int corner = 0; corner < 4; corner++) {
		chart->set_coordinate_anchor(Corner(corner));
		const bool top = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT;
		for (int i = 0; i < 4; i++) {
			const Rect2 rect = get_rect(chart, 0, i);
			REQUIRE(chart->has_marker(0, i));
			CHECK(is_near(chart->get_marker_place(0, i).x, rect.get_center().x));
			const bool upwards = (anna_losses[i] > 0) != top;
			CHECK_MESSAGE(is_near(chart->get_marker_place(0, i).y, upwards ? rect.position.y + 9 : rect.get_end().y - 9), "As far from the end as in the MOCKUP.");
		}
	}

	// The MOCKUP has none in the smallest part.
	chart->set_coordinate_anchor(CORNER_BOTTOM_LEFT);
	chart->set_stacked(true);
	CHECK(chart->has_marker(1, 0));
	CHECK(chart->has_marker(1, 1));
	CHECK(chart->has_marker(1, 2));
	CHECK_FALSE(chart->has_marker(1, 3));
	chart->set_size(Size2(100, 190));
	CHECK_MESSAGE(chart->has_marker(0, 0) == (get_rect(chart, 0, 0).size.x >= 12), "Not in a thin bar.");

	// At the visible end of a bar that is cut off.
	chart->set_size(Size2(330, 190));
	chart->set_stacked(false);
	fix_range(chart->get_y_axis(), 0, 40);
	CHECK(is_near(chart->get_marker_place(0, 0).y, chart->get_plot().position.y + 9));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] REQ-2: the points of a series with a Curve") {
	BarChartTestKind *chart = create(anna_values);
	CHECK(chart->get_configuration_warnings().is_empty());
	const Ref<ChartSeries> series = chart->get_series()[0];
	const Rect2 rect = chart->get_bar_rect(series, 1);
	Ref<Curve> curve;
	curve.instantiate();
	series->set_curve(curve);
	CHECK(chart->get_bar_rect(series, 1).is_equal_approx(rect));
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "Series 0 shows a Curve. A BarChart draws its points instead.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][BarChart] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	const auto draw = [&](BarChartTestKind *p_chart) {
		for (int corner = 0; corner < 4; corner++) {
			p_chart->set_coordinate_anchor(Corner(corner));
			for (const bool stacked : { false, true }) {
				p_chart->set_stacked(stacked);
				p_chart->queue_redraw();
				MessageQueue::get_singleton()->flush();
				CHECK_FALSE(errors.has_error);
			}
		}
		memdelete(p_chart);
	};
	const PackedFloat64Array none;
	for (const Size2 &size : sizes) {
		draw(create(anna_values, none, size)); // 1: one series.
		draw(create(anna_values, ben_values, size)); // 2 and 3: two series.
		draw(create(anna_losses, ben_losses, size)); // 4 and 5: below 0.
		draw(create({ 50, Math::NaN, 65, 90 }, none, size)); // 6: a gap.
		draw(create(none, none, size)); // 7: no data.
		draw(create({ Math::NaN }, none, size));
		draw(create({ 50 }, none, size)); // 8: one bar.

		BarChartTestKind *days = create({ 40, 70, 55, 85 }, none, size); // 9: uneven places.
		Ref<ChartSeries>(days->get_series()[0])->set_x_values({ 1, 2, 5, 9 });
		draw(days);

		PackedFloat64Array values;
		for (int i = 0; i < 1000; i++) {
			values.push_back(i % 70);
		}
		draw(create(values, none, size)); // 10: many bars.

		BarChartTestKind *fixed = create({ 50, 80, 65, 30 }, none, size); // 11: a fixed range.
		fix_range(fixed->get_y_axis(), 40, 80);
		draw(fixed);

		// 2: every marker.
		for (int marker = 0; marker < ChartSeries::MARKER_MAX; marker++) {
			BarChartTestKind *chart = create(anna_values, ben_values, size);
			Ref<ChartSeries>(chart->get_series()[0])->set_marker(ChartSeries::Marker(marker));
			draw(chart);
		}
	}

	// 4: the range of the picture. 3: the sums fit exactly.
	BarChartTestKind *chart = create(anna_losses, ben_losses);
	CHECK(chart->get_y().min == -50);
	CHECK(chart->get_y().max == 100);
	memdelete(chart);
	chart = create(anna_values, ben_values);
	CHECK(chart->get_y().max == 100);
	chart->set_stacked(true);
	CHECK(chart->get_y().max == 150);
	memdelete(chart);
}

} // namespace TestBarChart

#endif // ADVANCED_GUI_DISABLED
