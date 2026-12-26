/**************************************************************************/
/*  test_axis_chart.cpp                                                   */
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

TEST_FORCE_LINK(test_axis_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/axis_chart.h"
#include "scene/gui/bar_chart.h"
#include "scene/gui/chart_ticks.h"
#include "scene/resources/packed_scene.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestAxisChart {

// Draws no data, but shows what the base has calculated.
class AxisChartTestKind : public AxisChart {
	GDCLASS(AxisChartTestKind, AxisChart);

protected:
	virtual void _draw_data() override { draw_count++; }
	virtual Hit _find_point(const Point2 &p_position) const override { return Hit(); }
	virtual String _get_point_text(const Hit &p_hit) const override { return String(); }
	virtual LegendSign _get_legend_sign() const override { return LEGEND_SIGN_LINE; }
	virtual bool _is_x_rounded() const override { return x_rounded; }
	virtual double _get_x_margin() const override { return x_margin; }

	virtual DataRange _get_data_range() const override {
		DataRange range = AxisChart::_get_data_range();
		if (zero_included && range.has_data) {
			range.min_value = MIN(range.min_value, 0.0);
			range.max_value = MAX(range.max_value, 0.0);
		}
		return range;
	}

public:
	int draw_count = 0;
	bool x_rounded = false;
	bool zero_included = false;
	double x_margin = 0.0;

	Rect2 get_plot() const { return _get_plot_rect(); }
	const AxisView &get_x() const { return _get_x_view(); }
	const AxisView &get_y() const { return _get_y_view(); }
	String get_place_text(double p_x) const { return _format_x(p_x); }
	String get_value_text(double p_value) const { return _format_value(p_value); }
	String get_screen_reader_text() const { return _get_accessibility_name(); }
	real_t get_text_height() const { return _get_font()->get_height(_get_font_size()); }
	void recalculate() { _data_changed(); }
};

// The size and the text size of the pictures of the MOCKUP.
static AxisChartTestKind *create(const PackedFloat64Array &p_values = PackedFloat64Array(), const Size2 &p_size = Size2(330, 190)) {
	if (!ClassDB::class_exists("AxisChartTestKind")) {
		GDREGISTER_CLASS(AxisChartTestKind);
	}
	AxisChartTestKind *chart = memnew(AxisChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	if (!p_values.is_empty()) {
		chart->add_series(ChartTestKind::create_series("Anna", p_values));
	}
	MessageQueue::get_singleton()->flush();
	return chart;
}

static const Size2 sizes[] = { Size2(330, 190), Size2(900, 500), Size2(130, 100) };

static bool is_range(double p_min, double p_max, double p_expected_min, double p_expected_max) {
	return Math::is_equal_approx(p_min, p_expected_min) && Math::is_equal_approx(p_max, p_expected_max);
}

static String join(const LocalVector<String> &p_labels) {
	PackedStringArray texts;
	for (const String &label : p_labels) {
		texts.push_back(label);
	}
	return String(" ").join(texts);
}

static String day_text(double p_x) {
	return "Day " + itos(p_x);
}

static int day_number(double p_x) {
	return p_x * 2;
}

TEST_CASE("[Chart][AxisChart] REQ-4: round steps") {
	CHECK(ChartTicks::get_step(120, 3) == 50);
	CHECK(ChartTicks::get_step(30, 3.9) == 10);
	CHECK(ChartTicks::get_step(60, 3) == 20);
	CHECK(ChartTicks::get_step(7, 3) == 5);
	CHECK(ChartTicks::get_step(1, 3) == 0.5);
	CHECK(ChartTicks::get_step(0.3, 3) == 0.1);
	CHECK(ChartTicks::get_step(0.21, 3) == 0.1);
	CHECK(ChartTicks::get_step(0.06, 1) == 0.1);
	CHECK(ChartTicks::get_step(0.6, 1) == 1);
	CHECK(ChartTicks::get_step(6, 1) == 10);
	CHECK_MESSAGE(ChartTicks::get_step(5, 0) == 5, "At least one step.");
	CHECK(ChartTicks::get_next_step(1) == 2);
	CHECK(ChartTicks::get_next_step(2) == 5);
	CHECK(ChartTicks::get_next_step(5) == 10);
	CHECK(ChartTicks::get_next_step(0.5) == 1);
	CHECK(ChartTicks::get_multiple_below(0.3, 0.1) == 3);
	CHECK(ChartTicks::get_multiple_above(0.3, 0.1) == 3);
	CHECK(ChartTicks::get_multiple_below(-25, 20) == -2);
	CHECK(ChartTicks::get_multiple_above(-25, 20) == -1);
	CHECK(ChartTicks::get_factor(0) == 1);
	CHECK(ChartTicks::get_factor(2) == 5);
	CHECK(ChartTicks::get_factor(4) == 20);
}

TEST_CASE("[SceneTree][Chart][AxisChart] The axes are there from the start, never empty, and may be shared") {
	AxisChartTestKind *chart = create({ 1, 2 });
	const Ref<ChartAxis> first = chart->get_x_axis();
	REQUIRE(first.is_valid());
	REQUIRE(chart->get_y_axis().is_valid());
	CHECK(first != chart->get_y_axis());
	chart->set_x_axis(Ref<ChartAxis>());
	CHECK(chart->get_x_axis().is_valid());
	CHECK(chart->get_x_axis() != first);

	// The chart follows the axis it has, not the old one.
	const Ref<ChartAxis> shared = chart->get_y_axis();
	chart->set_x_axis(shared);
	MessageQueue::get_singleton()->flush();
	int before = chart->draw_count;
	first->set_title("Old");
	MessageQueue::get_singleton()->flush();
	CHECK(chart->draw_count == before);
	chart->set_x_axis(Ref<ChartAxis>());
	MessageQueue::get_singleton()->flush();
	before = chart->draw_count;
	shared->set_title("Money");
	MessageQueue::get_singleton()->flush();
	CHECK_MESSAGE(chart->draw_count == before + 1, "It is still the y axis.");

	// Two charts with one axis keep their own range.
	AxisChartTestKind *other = create({ 1000, 2000 });
	other->set_y_axis(shared);
	CHECK(other->get_y().max >= 2000);
	CHECK(chart->get_y().max < 10);
	memdelete(other);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] No axis is a default value, and a changed one is saved") {
	for (const char *chart_class : { "BarChart", "LineChart", "LineChartEdit", "ScatterChart", "RadarChart" }) {
		const StringName property = String(chart_class) == "RadarChart" ? "value_axis" : "x_axis";
		bool valid = false;
		const Variant value = ClassDB::class_get_default_property_value(chart_class, property, &valid);
		CHECK(valid);
		CHECK(value.get_validated_object() == nullptr);
	}

	BarChart *chart = memnew(BarChart);
	chart->get_y_axis()->set_title("Points");
	Ref<PackedScene> scene;
	scene.instantiate();
	CHECK(scene->pack(chart) == OK);
	BarChart *copy = Object::cast_to<BarChart>(scene->instantiate());
	REQUIRE(copy);
	CHECK(copy->get_y_axis()->get_title() == "Points");
	memdelete(copy);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-22: every theme item has its default") {
	AxisChartTestKind *chart = create();
	CHECK(chart->get_theme_color("grid_color") == Color::hex(0x3e3e3eff));
	CHECK(chart->get_theme_color("axis_color") == Color::hex(0x959595ff));
	CHECK(chart->get_theme_color("title_color") == Color(1, 1, 1));
	CHECK(chart->get_theme_constant("grid_separation") == 44);
	CHECK(chart->get_coordinate_anchor() == CORNER_BOTTOM_LEFT);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-4: round numbers that never overlap") {
	AxisChartTestKind *chart = create({ 100, 120, 90, 160, 150, 210 });
	CHECK(join(chart->get_y().labels) == "50 100 150 200 250");
	CHECK(join(chart->get_x().labels) == "0 2 4");
	CHECK(is_range(chart->get_x().min, chart->get_x().max, 0, 5));

	const PackedFloat64Array data[] = { { 100, 120, 90 }, { -25, 34, 3 }, { 0.001, 0.0035 }, { 1e6, 1234567, 3e6 }, { -1e12, 1e12 } };
	for (const Size2 &size : sizes) {
		chart->set_size(size);
		for (const PackedFloat64Array &values : data) {
			for (const double step : { 0.0, 0.3 }) {
				chart->remove_series(chart->get_series()[0]);
				chart->add_series(ChartTestKind::create_series("Anna", values));
				chart->get_x_axis()->set_tick_step(step);
				chart->get_y_axis()->set_tick_step(step);
				const auto &x = chart->get_x();
				const auto &y = chart->get_y();
				REQUIRE(x.labels.size() == x.ticks.size());
				REQUIRE(y.labels.size() == y.ticks.size());
				for (uint32_t i = 1; i < x.ticks.size(); i++) {
					const real_t distance = chart->chart_to_local(x.ticks[i], y.min).x - chart->chart_to_local(x.ticks[i - 1], y.min).x;
					CHECK(distance > (x.label_widths[i] + x.label_widths[i - 1]) * 0.5);
				}
				for (uint32_t i = 1; i < y.ticks.size(); i++) {
					const real_t distance = chart->chart_to_local(x.min, y.ticks[i - 1]).y - chart->chart_to_local(x.min, y.ticks[i]).y;
					CHECK(distance >= chart->get_text_height() - 0.01);
				}
			}
		}
	}
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-4: the numbers of the MOCKUP at its size and the default font size") {
	struct Sheet {
		PackedFloat64Array values;
		bool zero_included; // Bars and areas.
		String labels;
	};
	const Sheet sheets[] = {
		{ { 100, 120, 90, 160, 150, 210 }, false, "50 100 150 200 250" }, // Line 1.
		{ { 100, 120, 90, 160, 150, 210 }, true, "0 100 200 300" }, // Line 13.
		{ { 20, 34, -12, -25, 15, 30, 22 }, true, "-40 -20 0 20 40" }, // Line 14.
		{ { 120, 85, 150, 60 }, true, "0 50 100 150" }, // Bar 13.
		{ { 50 }, true, "0 20 40 60" }, // Bar 8.
		{ { 14, 18, 22, 35, 30, 44 }, false, "10 20 30 40 50" }, // Scatter 1.
	};
	for (const Sheet &sheet : sheets) {
		AxisChartTestKind *chart = create(sheet.values);
		chart->add_theme_font_size_override("font_size", 16);
		chart->zero_included = sheet.zero_included;
		chart->recalculate();
		CHECK(join(chart->get_y().labels) == sheet.labels);
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-5: each end is fixed or follows the data") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create({ 100, 690 }, size);
		const Ref<ChartAxis> axis = chart->get_y_axis();
		CHECK(chart->get_y().min <= 100);
		CHECK(chart->get_y().max >= 690);

		axis->set_auto_min(false);
		axis->set_min_value(33);
		CHECK_MESSAGE(chart->get_y().min == 33, "A fixed end is not rounded.");
		CHECK(chart->get_y().max >= 690);
		axis->set_auto_max(false);
		axis->set_max_value(77);
		CHECK(is_range(chart->get_y().min, chart->get_y().max, 33, 77));
		axis->set_auto_min(true);
		axis->set_min_value(0);
		CHECK_MESSAGE(chart->get_y().min < 77, "All data is above the fixed end.");
		CHECK(chart->get_y().max == 77);

		// Only the values go on to a round number, unless the kind wants it for x too.
		Ref<ChartSeries> series = chart->get_series()[0];
		series->set_x_values({ 13, 57 });
		CHECK(is_range(chart->get_x().min, chart->get_x().max, 13, 57));
		chart->x_rounded = true;
		chart->recalculate();
		CHECK(chart->get_x().min <= 10);
		CHECK(chart->get_x().max >= 60);
		chart->x_rounded = false;
		chart->x_margin = 0.5;
		chart->recalculate();
		CHECK(is_range(chart->get_x().min, chart->get_x().max, 12.5, 57.5));
		chart->get_x_axis()->set_auto_min(false);
		chart->get_x_axis()->set_min_value(20);
		CHECK(is_range(chart->get_x().min, chart->get_x().max, 19.5, 57.5));

		axis->set_auto_max(true);
		chart->zero_included = true;
		chart->recalculate();
		CHECK(chart->get_y().min == 0);
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-6: unit, step and own text") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create({ 100, 200 }, size);
		const Ref<ChartAxis> axis = chart->get_y_axis();
		axis->set_prefix("+");
		axis->set_suffix(" G");
		CHECK(chart->get_value_text(160) == "+160 G");
		CHECK(chart->get_place_text(160) == "160");
		CHECK(chart->get_place_text(-1e-20) == "0");
		REQUIRE(!chart->get_y().labels.is_empty());
		CHECK(chart->get_y().labels[0].begins_with("+"));

		axis->set_label_callback(callable_mp_static(&day_text));
		CHECK_MESSAGE(chart->get_value_text(3) == "Day 3", "Without prefix and suffix.");
		CHECK(chart->get_y().labels[0].begins_with("Day "));
		axis->set_label_callback(callable_mp_static(&day_number));
		CHECK_MESSAGE(chart->get_value_text(3) == "6", "The result is turned into text.");

		ErrorDetector errors;
		ERR_PRINT_OFF;
		axis->set_label_callback(Callable(chart, "not_there"));
		CHECK(chart->get_value_text(3) == "+3 G");
		CHECK(errors.has_error);
		errors.clear();
		CHECK(chart->get_value_text(4) == "+4 G");
		CHECK_MESSAGE(!errors.has_error, "One error is enough.");
		ERR_PRINT_ON;
		memdelete(chart);
	}

	// Every half minute. If the labels do not fit, every second, fifth or tenth one.
	AxisChartTestKind *chart = create({ 40, 80, 55, 120, 90 }, Size2(600, 190));
	Ref<ChartSeries> series = chart->get_series()[0];
	series->set_x_values({ 0, 30, 60, 90, 120 });
	chart->get_x_axis()->set_tick_step(30);
	CHECK(join(chart->get_x().labels) == "0 30 60 90 120");
	chart->get_x_axis()->set_tick_step(1);
	const auto &x = chart->get_x();
	REQUIRE(x.ticks.size() > 2);
	const double distance = x.ticks[1] - x.ticks[0];
	CHECK((distance == 5 || distance == 10));

	const uint32_t shown = x.ticks.size();
	chart->get_x_axis()->set_labels_visible(false);
	CHECK(chart->get_x().labels.is_empty());
	CHECK(chart->get_x().grid_lines.size() >= shown);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-12: no data, one point, equal values") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create(PackedFloat64Array(), size);
		CHECK(chart->get_x().labels.is_empty());
		CHECK(chart->get_y().labels.is_empty());
		CHECK(chart->get_x().grid_lines.size() >= 2);
		CHECK(chart->get_plot() == Rect2(Point2(10, 10), size - Size2(20, 20)));
		CHECK(is_range(chart->get_y().min, chart->get_y().max, 0, 1));

		// Only a gap is no data.
		Ref<ChartSeries> series = ChartTestKind::create_series("Anna", { Math::NaN });
		chart->add_series(series);
		CHECK(chart->get_y().labels.is_empty());

		series->set_values({ 50 });
		series->set_x_values({ 3 });
		CHECK(is_range(chart->get_x().min, chart->get_x().max, 2, 4));
		CHECK(chart->get_y().min <= 45);
		CHECK(chart->get_y().max >= 55);
		CHECK(chart->chart_to_local(3, 50).is_equal_approx(chart->get_plot().get_center()));

		series->set_x_values(PackedFloat64Array());
		series->set_values({ 0, 0, 0 });
		CHECK(chart->get_y().min <= -1);
		CHECK_MESSAGE(chart->get_y().max == -chart->get_y().min, "0 is in the middle.");
		chart->get_y_axis()->set_auto_min(false);
		chart->get_y_axis()->set_min_value(10);
		CHECK_MESSAGE(chart->get_y().max > 10, "All data is below the fixed end.");

		// A gap at the end keeps its room.
		series->set_values({ 1, 2, Math::INF });
		CHECK(chart->get_x().max == 2);
		memdelete(chart);
	}

	// The grid of the MOCKUP: four columns, two rows.
	AxisChartTestKind *chart = create();
	CHECK(chart->get_x().grid_lines.size() == 5);
	CHECK(chart->get_y().grid_lines.size() == 3);
	memdelete(chart);
}

static bool is_drawable(const AxisChartTestKind *p_chart) {
	const auto check = [](double p_min, double p_max, const LocalVector<double> &p_ticks, real_t p_length) {
		return p_max > p_min && p_ticks.size() <= p_length + 1;
	};
	return check(p_chart->get_x().min, p_chart->get_x().max, p_chart->get_x().ticks, p_chart->get_plot().size.x) &&
			check(p_chart->get_y().min, p_chart->get_y().max, p_chart->get_y().ticks, p_chart->get_plot().size.y);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-12: nearly equal values are drawn") {
	const double large = 9007199254740992.0; // 2^53
	const PackedFloat64Array lists[] = { { 0.3, 0.1 + 0.2 }, { 100.0, 100.000000000001 }, { large - 1, large }, { 0.0, 1e-310 } };
	for (const PackedFloat64Array &list : lists) {
		CAPTURE(list);
		AxisChartTestKind *chart = create(list);
		CHECK(is_drawable(chart));
		CHECK(chart->get_y().min <= list[0]);
		CHECK(chart->get_y().max >= list[1]);
		const Ref<ChartSeries> series = chart->get_series()[0];
		series->set_values({ 1, 2 });
		series->set_x_values(list);
		CHECK(is_drawable(chart));
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-13: a wrong range gives a warning and is not used") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create({ 100, 200 }, size);
		const Ref<ChartAxis> axis = chart->get_y_axis();
		CHECK(chart->get_configuration_warnings().is_empty());
		axis->set_min_value(100);
		axis->set_max_value(50);
		CHECK_MESSAGE(chart->get_configuration_warnings().is_empty(), "The two ends are not in use.");
		const double min = chart->get_y().min;
		const double max = chart->get_y().max;

		axis->set_auto_min(false);
		axis->set_auto_max(false);
		const PackedStringArray warnings = chart->get_configuration_warnings();
		REQUIRE(warnings.size() == 1);
		CHECK(warnings[0] == "y_axis: min_value (100) is not below max_value (50). The chart uses the automatic range.");
		CHECK(is_range(chart->get_y().min, chart->get_y().max, min, max));
		axis->set_max_value(100);
		CHECK(chart->get_configuration_warnings().size() == 1);
		axis->set_max_value(500);
		CHECK(chart->get_configuration_warnings().is_empty());
		CHECK(is_range(chart->get_y().min, chart->get_y().max, 100, 500));
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-15: from a value to its place and back") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create({ 100, 120, 90, 160, 150, 210 }, size);
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const Vector2 place = chart->chart_to_local(3, 160);
			CHECK(chart->get_plot().has_point(place));
			CHECK(chart->local_to_x(place) == doctest::Approx(3).epsilon(0.001));
			CHECK(chart->local_to_value(place) == doctest::Approx(160).epsilon(0.001));
			CHECK_MESSAGE(!chart->get_plot().grow(1).has_point(chart->chart_to_local(8, 160)), "Outside the range is outside the grid.");
		}

		// The newest data counts, also before the next frame.
		Ref<ChartSeries> series = chart->get_series()[0];
		series->add_value(100000);
		CHECK(chart->get_plot().grow(1).has_point(chart->chart_to_local(6, 100000)));

		ERR_PRINT_OFF;
		CHECK(chart->chart_to_local(Math::NaN, 1) == Vector2());
		CHECK(chart->chart_to_local(1, Math::INF) == Vector2());
		CHECK(chart->local_to_x(Vector2(Math::INF, 0)) == 0.0);
		CHECK(chart->local_to_value(Vector2(0, Math::NaN)) == 0.0);
		ERR_PRINT_ON;
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-30: the four corners") {
	for (const Size2 &size : sizes) {
		AxisChartTestKind *chart = create({ 100, 120, 90, 160, 150, 210 }, size);
		chart->get_x_axis()->set_title("Day");
		chart->get_y_axis()->set_title("Money");
		const real_t height = chart->get_text_height();
		for (int corner = 0; corner < 4; corner++) {
			chart->set_coordinate_anchor(Corner(corner));
			const bool right = corner == CORNER_TOP_RIGHT || corner == CORNER_BOTTOM_RIGHT;
			const bool top = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT;
			const Rect2 plot = chart->get_plot();
			real_t widest = 0;
			for (const real_t width : chart->get_y().label_widths) {
				widest = MAX(widest, Math::round(width));
			}

			// The room for the labels and titles, measured on the MOCKUP.
			CHECK((right ? size.x - plot.get_end().x : plot.position.x) >= 10 + widest + 8);
			CHECK((right ? plot.position.x : size.x - plot.get_end().x) >= 10 + 12);
			CHECK((top ? plot.position.y : size.y - plot.get_end().y) == doctest::Approx(8 + 2 * height + 4));
			CHECK((top ? size.y - plot.get_end().y : plot.position.y) == doctest::Approx(8 + height + 6));

			// Both axes start in the corner.
			const Vector2 start = chart->chart_to_local(chart->get_x().min, chart->get_y().min);
			CHECK(start.is_equal_approx(Vector2(right ? plot.get_end().x : plot.position.x, top ? plot.position.y : plot.get_end().y)));
			const Vector2 next = chart->chart_to_local(3, 160);
			CHECK((next.x < start.x) == right);
			CHECK((next.y > start.y) == top);
		}

		ERR_PRINT_OFF;
		chart->set_coordinate_anchor(CORNER_TOP_LEFT);
		chart->set_coordinate_anchor(Corner(4));
		chart->set_coordinate_anchor(Corner(-1));
		ERR_PRINT_ON;
		CHECK(chart->get_coordinate_anchor() == CORNER_TOP_LEFT);
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][AxisChart] A wide label stays in the panel, without labels the data has all the room") {
	AxisChartTestKind *chart = create({ 1, 2 });
	chart->get_x_axis()->set_suffix(" very long unit");
	chart->get_x_axis()->set_tick_step(1);
	const auto &x = chart->get_x();
	REQUIRE(!x.ticks.is_empty());
	const uint32_t last = x.ticks.size() - 1;
	CHECK(chart->chart_to_local(x.ticks[0], chart->get_y().min).x - x.label_widths[0] * 0.5 >= -1);
	CHECK(chart->chart_to_local(x.ticks[last], chart->get_y().min).x + x.label_widths[last] * 0.5 <= 331);

	chart->get_x_axis()->set_labels_visible(false);
	chart->get_y_axis()->set_labels_visible(false);
	CHECK(chart->get_plot() == Rect2(10, 10, 310, 170));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][AxisChart] REQ-23: the screen reader reads the titles of the axes") {
	AxisChartTestKind *chart = create({ 100, 200 });
	chart->get_x_axis()->set_title("Day");
	chart->get_y_axis()->set_title("Money");
	chart->get_y_axis()->set_suffix(" G");
	CHECK(chart->get_screen_reader_text() == "Day. Money. Anna: first 100 G, last 200 G, lowest 100 G, highest 200 G");
	memdelete(chart);
}

} // namespace TestAxisChart

#endif // ADVANCED_GUI_DISABLED
