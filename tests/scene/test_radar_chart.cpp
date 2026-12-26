/**************************************************************************/
/*  test_radar_chart.cpp                                                  */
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

TEST_FORCE_LINK(test_radar_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "scene/gui/radar_chart.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestRadarChart {

// Shows what the chart has calculated.
class RadarChartTestKind : public RadarChart {
	GDCLASS(RadarChartTestKind, RadarChart);

public:
	const View &get_shown() const { return _get_view(); }
	Lines get_lines(int p_series) const { return _get_lines(p_series); }
	int get_triangle_count(int p_series) const { return _get_area(_get_lines(p_series)).size() / 3; }
	Vector<Point2> get_area(int p_series) const { return _get_area(_get_lines(p_series)); }
	real_t get_text_height() const { return _get_font()->get_height(_get_font_size()); }
	real_t get_text_width(const String &p_text, int p_font_size) const { return _get_font()->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, p_font_size).x; }
	bool has_line_sign() const { return _get_legend_sign() == LEGEND_SIGN_LINE; }
	String get_screen_reader_text() const { return _get_accessibility_name(); }
	Ref<ChartSeries> get_entry(int p_series) const { return get_series()[p_series]; }
};

static const Size2 sizes[] = { Size2(330, 230), Size2(900, 500), Size2(200, 160) };
static const PackedStringArray abilities = { "Strength", "Speed", "Armor", "Magic", "Luck", "Health" };
static const PackedFloat64Array mage = { 20, 55, 30, 95, 60, 45 }; // The MOCKUP.
static const PackedFloat64Array knight = { 90, 40, 85, 10, 50, 80 };

// The size and the text size of the pictures of the MOCKUP. The space between the rings is the default one.
static RadarChartTestKind *create(const PackedStringArray &p_titles, const Vector<PackedFloat64Array> &p_values = Vector<PackedFloat64Array>(), const Size2 &p_size = Size2(330, 230)) {
	if (!ClassDB::class_exists("RadarChartTestKind")) {
		GDREGISTER_CLASS(RadarChartTestKind);
	}
	const char *titles[] = { "Mage", "Knight", "Thief" };
	RadarChartTestKind *chart = memnew(RadarChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	chart->set_axis_titles(p_titles);
	for (int i = 0; i < p_values.size(); i++) {
		chart->add_series(ChartTestKind::create_series(titles[i % 3], p_values[i]));
	}
	MessageQueue::get_singleton()->flush();
	return chart;
}

static void set_range(RadarChart *p_chart, double p_min, double p_max) {
	p_chart->get_value_axis()->set_auto_min(false);
	p_chart->get_value_axis()->set_min_value(p_min);
	p_chart->get_value_axis()->set_auto_max(false);
	p_chart->get_value_axis()->set_max_value(p_max);
}

static bool is_near(const Point2 &p_place, const Point2 &p_expected) {
	return p_place.distance_to(p_expected) < 0.1;
}

static bool is_near(double p_number, double p_expected) {
	return Math::abs(p_number - p_expected) < 0.1;
}

static void check_labels(const RadarChartTestKind *p_chart, const PackedStringArray &p_expected) {
	const LocalVector<String> &labels = p_chart->get_shown().labels;
	REQUIRE(int(labels.size()) == p_expected.size());
	for (int i = 0; i < p_expected.size(); i++) {
		CHECK(labels[i] == p_expected[i]);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-39: defaults") {
	RadarChart *chart = memnew(RadarChart);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	CHECK(ClassDB::can_instantiate("RadarChart"));
	CHECK(chart->get_axis_titles().is_empty());
	CHECK(chart->is_filled());
	REQUIRE(chart->get_value_axis().is_valid());
	CHECK(chart->get_value_axis()->is_auto_min());
	CHECK(chart->get_theme_constant("grid_separation") == 16);
	CHECK(chart->get_theme_constant("fill_opacity") == 25);
	CHECK(chart->get_theme_constant("line_width") == 2);
	CHECK(chart->get_theme_color("title_color") == Color(1, 1, 1));

	// An empty axis gives a new one with the default settings.
	const Ref<ChartAxis> axis = chart->get_value_axis();
	axis->set_suffix("%");
	chart->set_value_axis(Ref<ChartAxis>());
	REQUIRE(chart->get_value_axis().is_valid());
	CHECK(chart->get_value_axis() != axis);
	CHECK(chart->get_value_axis()->get_suffix().is_empty());
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-39: several series on the same axes") {
	for (const Size2 &size : sizes) {
		RadarChartTestKind *chart = create(abilities, { mage, knight }, size);
		CHECK(chart->get_shown().axis_count == 6);
		CHECK_MESSAGE(chart->get_shown().min == 0, "The center.");
		CHECK(chart->get_shown().max == 100);
		CHECK(chart->has_line_sign());
		CHECK(chart->get_configuration_warnings().is_empty());
		const Point2 center = chart->chart_to_local(0, 0);
		for (int i = 0; i < 2; i++) {
			const PackedFloat64Array values = i == 0 ? mage : knight;
			REQUIRE(chart->get_lines(i).size() == 1);
			const Vector<Point2> line = chart->get_lines(i)[0];
			REQUIRE_MESSAGE(line.size() == 7, "The line ends where it starts.");
			CHECK(line[6] == line[0]);
			for (int j = 0; j < 6; j++) {
				CHECK(is_near(line[j], chart->chart_to_local(j, values[j])));
				CHECK(is_near(center.distance_to(line[j]), values[j] * 0.01 * chart->get_shown().radius));
			}
			CHECK_MESSAGE(chart->get_triangle_count(i) == 6, "One for each side.");
		}
		chart->set_filled(false);
		CHECK_FALSE(chart->is_filled());
		CHECK(chart->get_triangle_count(0) == 0);
		CHECK_MESSAGE(chart->get_lines(0).size() == 1, "Only its line is drawn.");
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-39: as many axes as names or values, whichever is more") {
	RadarChartTestKind *chart = create({ "Strength", "Speed", "Armor" }, { { 1, 2, 3, 4, 5 }, { 1, 2 } });
	CHECK(chart->get_shown().axis_count == 5);
	chart->set_axis_titles(abilities);
	CHECK(chart->get_shown().axis_count == 6);
	chart->set_axis_titles(PackedStringArray());
	CHECK(chart->get_shown().axis_count == 5);
	chart->get_entry(0)->add_value(6);
	CHECK(chart->get_shown().axis_count == 6);
	chart->set_series({ Ref<ChartSeries>(), chart->get_entry(1) });
	CHECK_MESSAGE(chart->get_shown().axis_count == 2, "An empty entry is skipped.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-39: circle, rings and names of the MOCKUP") {
	RadarChartTestKind *chart = create(abilities, { mage, knight });
	const real_t height = chart->get_text_height();
	const real_t radius = 115 - 8 - height - 6;
	CHECK(is_near(chart->get_shown().radius, radius));
	CHECK(is_near(chart->get_shown().center, Point2(165, 115)));
	CHECK_MESSAGE(is_near(chart->chart_to_local(0, 100), Point2(165, 115 - radius)), "The first axis points up.");
	CHECK_MESSAGE(chart->chart_to_local(1, 100).x > 165, "Clockwise.");
	CHECK(is_near(chart->chart_to_local(3, 100), Point2(165, 115 + radius)));
	check_labels(chart, { "0", "20", "40", "60", "80", "100" });
	CHECK_MESSAGE(is_near(chart->get_shown().label_widths[5], chart->get_text_width("100", 11)), "The numbers have 80% of the font size of 14.");
	REQUIRE(chart->get_shown().names.size() == 6);
	for (int i = 0; i < 6; i++) {
		CHECK(chart->get_shown().names[i].text == abilities[i]);
		CHECK_FALSE(chart->get_shown().names[i].trimmed);
		CHECK_MESSAGE(Rect2(10, 8, 310, 214).encloses(chart->get_shown().names[i].rect), "Inside the panel.");
	}
	CHECK(chart->get_shown().names[1].rect.position.x > chart->chart_to_local(1, 100).x);
	CHECK(chart->get_shown().names[5].rect.get_end().x < chart->chart_to_local(5, 100).x);

	// Five axes need less room below, so the center moves down.
	chart->set_axis_titles({ "Strength", "Speed", "Armor", "Magic", "Luck" });
	chart->set_series({ ChartTestKind::create_series("Mage", { 20, 55, 30, 95, 60 }) });
	CHECK(is_near(chart->get_shown().radius, radius));
	CHECK(chart->get_shown().center.y > 115);

	// Eight values without names and numbers.
	chart->set_axis_titles(PackedStringArray());
	chart->set_series({ ChartTestKind::create_series("", { 60, 40, 80, 55, 70, 35, 90, 50 }) });
	chart->get_value_axis()->set_labels_visible(false);
	CHECK_MESSAGE(is_near(chart->get_shown().radius, 115 - 8 - 6), "The circle uses the room.");
	CHECK(chart->get_shown().labels.is_empty());
	CHECK(chart->get_shown().rings.size() == 6);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-39: a long name does not press the circle together") {
	for (const Size2 &size : sizes) {
		RadarChartTestKind *chart = create({ "Strength", String("Speed ").repeat(100), "Armor", String("Magic ").repeat(100) }, { { 1, 2, 3, 4 } }, size);
		CHECK(chart->get_shown().radius >= (size.y * 0.5 - 8) * 0.4 - 0.1);
		CHECK(chart->get_shown().names[1].trimmed);
		CHECK_FALSE(chart->get_shown().names[0].trimmed);
		for (const auto &name : chart->get_shown().names) {
			CHECK(Rect2(Point2(), size).encloses(name.rect));
		}
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: a missing value or a gap") {
	for (const double gap : { Math::NaN, Math::INF }) {
		RadarChartTestKind *chart = create(abilities, { { 20, 55, gap, 95, 60, 45 } });
		REQUIRE(chart->get_lines(0).size() == 1);
		const Vector<Point2> line = chart->get_lines(0)[0];
		REQUIRE_MESSAGE(line.size() == 5, "From Magic over the first axis to Speed.");
		CHECK(is_near(line[0], chart->chart_to_local(3, 95)));
		CHECK(is_near(line[4], chart->chart_to_local(1, 55)));
		CHECK_MESSAGE(chart->get_triangle_count(0) == 4, "Both sides of the gap stay empty.");
		CHECK(chart->get_tooltip(chart->chart_to_local(2, 100)).is_empty());

		// Two gaps, and one point alone.
		chart->get_entry(0)->set_values({ 20, gap, 30, gap, 60, 45 });
		REQUIRE(chart->get_lines(0).size() == 2);
		CHECK(chart->get_lines(0)[0].size() == 1);
		CHECK_MESSAGE(chart->get_lines(0)[1].size() == 3, "Luck, Health, Strength.");
		CHECK(chart->get_triangle_count(0) == 2);
		memdelete(chart);
	}

	// Fewer values than axes: the others are missing.
	RadarChartTestKind *chart = create(abilities, { { 20, 55, 30 } });
	REQUIRE(chart->get_lines(0).size() == 1);
	CHECK(chart->get_lines(0)[0].size() == 3);
	CHECK(is_near(chart->get_lines(0)[0][0], chart->chart_to_local(0, 20)));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: outside a fixed range") {
	RadarChartTestKind *chart = create(abilities, { { 20, 70, -30, 50, 60, 45 } });
	set_range(chart, 0, 50);
	check_labels(chart, { "0", "10", "20", "30", "40", "50" });
	const Vector<Point2> line = chart->get_lines(0)[0];
	CHECK_MESSAGE(is_near(line[1], chart->chart_to_local(1, 50)), "Larger: at the edge.");
	CHECK_MESSAGE(is_near(line[2], chart->get_shown().center), "Smaller: in the center.");
	CHECK_MESSAGE(chart->get_tooltip(line[1]) == "Mage: 70 (Speed)", "The real one.");
	CHECK(chart->get_tooltip(line[2]) == "Mage: -30 (Armor)");

	// Below 0: the center is the lower end.
	chart->get_entry(0)->set_values({ 30, -20, 45, -40, 10, 25 });
	set_range(chart, -50, 50);
	chart->get_value_axis()->set_tick_step(25);
	check_labels(chart, { "-50", "-25", "0", "25", "50" });
	CHECK(is_near(chart->chart_to_local(2, -50), chart->get_shown().center));
	CHECK(is_near(chart->get_lines(0)[0][3].distance_to(chart->get_shown().center), chart->get_shown().radius * 0.1));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: 0 is always in an automatic range") {
	RadarChartTestKind *chart = create(abilities, { { 60, 70, 80, 90, 95, 65 } });
	CHECK(chart->get_shown().min == 0);
	CHECK(chart->get_shown().max == 100);
	chart->get_entry(0)->set_values({ -60, -70, -80, -90, -95, -65 });
	CHECK(chart->get_shown().min == -100);
	CHECK(chart->get_shown().max == 0);
	chart->get_entry(0)->set_values({ 0, 0, 0 });
	CHECK_MESSAGE(chart->get_shown().min == 0, "Zeros are in the center.");
	CHECK(chart->get_shown().max == 1);

	// Only one end is fixed, and all data is beyond it.
	chart->get_value_axis()->set_auto_min(false);
	chart->get_value_axis()->set_min_value(200);
	CHECK(chart->get_shown().min == 200);
	CHECK(chart->get_shown().max > 200);

	// A wrong range counts as automatic.
	chart->get_entry(0)->set_values(mage);
	set_range(chart, 100, 50);
	CHECK(chart->get_shown().min == 0);
	CHECK(chart->get_shown().max == 100);
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "value_axis: min_value (100) is not below max_value (50). The chart uses the automatic range.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: a value nearly at a fixed end is drawn") {
	RadarChartTestKind *chart = create(abilities, { { 100.000000000001 } });
	chart->get_value_axis()->set_auto_min(false);
	chart->get_value_axis()->set_min_value(100);
	CHECK(chart->get_shown().max > chart->get_shown().min);
	CHECK_FALSE(chart->get_shown().rings.is_empty());
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: fewer than three axes") {
	RadarChartTestKind *chart = create({ "Strength", "Speed" }, { { 70, 40 } });
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "A RadarChart needs at least 3 axes, this one has 2.");
	REQUIRE(chart->get_lines(0).size() == 1);
	CHECK_MESSAGE(chart->get_lines(0)[0].size() == 2, "One line, not one there and one back.");
	CHECK_MESSAGE(chart->get_triangle_count(0) == 0, "No area.");
	CHECK_MESSAGE(chart->chart_to_local(1, 100).y > chart->chart_to_local(0, 0).y, "The second one points down.");
	CHECK(chart->get_tooltip(chart->chart_to_local(1, 40)) == "Mage: 40 (Speed)");

	chart->set_axis_titles({ "Strength" });
	chart->get_entry(0)->set_values({ 70 });
	CHECK(chart->get_configuration_warnings()[0] == "A RadarChart needs at least 3 axes, this one has 1.");
	CHECK(chart->get_lines(0)[0].size() == 1);
	chart->set_axis_titles({ "Strength", "Speed", "Armor" });
	CHECK(chart->get_configuration_warnings().is_empty());
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-41: no data") {
	for (const Vector<PackedFloat64Array> &values : { Vector<PackedFloat64Array>(), Vector<PackedFloat64Array>({ PackedFloat64Array() }), Vector<PackedFloat64Array>({ PackedFloat64Array({ Math::NaN, Math::NaN }) }) }) {
		RadarChartTestKind *chart = create(abilities, values);
		CHECK_FALSE(chart->get_shown().has_data);
		CHECK(chart->get_shown().axis_count == 6);
		CHECK_MESSAGE(chart->get_shown().labels.is_empty(), "The grid without numbers.");
		CHECK(chart->get_shown().rings.size() == 5);
		CHECK(chart->get_shown().names[3].text == "Magic");
		CHECK(chart->get_tooltip(chart->get_shown().center).is_empty());
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-42: the place of a value") {
	for (const Size2 &size : sizes) {
		RadarChartTestKind *chart = create({ "Strength", "Speed", "Armor", "Magic" }, { { 20, 55, 30, 95 } }, size);
		const Point2 center = chart->get_shown().center;
		const real_t radius = chart->get_shown().radius;
		CHECK(is_near(chart->chart_to_local(0, 100), center + Vector2(0, -radius)));
		CHECK(is_near(chart->chart_to_local(1, 50), center + Vector2(radius * 0.5, 0)));
		CHECK(is_near(chart->chart_to_local(2, 100), center + Vector2(0, radius)));
		CHECK(is_near(chart->chart_to_local(3, 25), center + Vector2(-radius * 0.25, 0)));
		CHECK_MESSAGE(is_near(chart->chart_to_local(1, 200), center + Vector2(radius * 2, 0)), "Beyond the grid.");
		CHECK(chart->chart_to_local(1, 1e308).is_finite());

		const auto check_error = [&](int p_axis, double p_value) {
			ErrorDetector errors;
			ERR_PRINT_OFF;
			const Vector2 place = chart->chart_to_local(p_axis, p_value);
			ERR_PRINT_ON;
			CHECK(errors.has_error);
			CHECK(place == Vector2());
		};
		check_error(-1, 50);
		check_error(4, 50);
		check_error(0, Math::NaN);
		check_error(0, Math::INF);
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-42: the series under a place") {
	for (const Size2 &size : sizes) {
		RadarChartTestKind *chart = create(abilities, { mage, knight }, size);
		CHECK(chart->get_series_at_position(chart->chart_to_local(3, 95)) == chart->get_entry(0));
		CHECK(chart->get_series_at_position(chart->chart_to_local(0, 90)) == chart->get_entry(1));
		const Point2 end = chart->chart_to_local(3, 95);
		CHECK_MESSAGE(chart->get_series_at_position(end + Vector2(0, 23)) == chart->get_entry(0), "Up to 24 pixels beside it.");
		CHECK(chart->get_series_at_position(end + Vector2(0, 25)).is_null());
		memdelete(chart);
	}
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-14: title, value and name of the axis") {
	RadarChartTestKind *chart = create(abilities, { mage });
	CHECK(chart->get_tooltip(chart->chart_to_local(3, 95)) == "Mage: 95 (Magic)");
	CHECK(chart->get_screen_reader_text() == "Mage: 20 (Strength), 55 (Speed), 30 (Armor), 95 (Magic), 60 (Luck), 45 (Health)");
	chart->get_value_axis()->set_suffix("%");
	CHECK(chart->get_tooltip(chart->chart_to_local(3, 95)) == "Mage: 95% (Magic)");
	chart->get_value_axis()->set_tick_step(50);
	check_labels(chart, { "0%", "50%", "100%" });

	// Without a name: its number, starting at 0.
	chart->set_axis_titles({ "Strength", "", "Armor" });
	CHECK(chart->get_shown().names[1].text.is_empty());
	CHECK(chart->get_tooltip(chart->chart_to_local(1, 55)) == "Mage: 55% (1)");
	CHECK(chart->get_tooltip(chart->chart_to_local(3, 95)) == "Mage: 95% (3)");
	chart->get_entry(0)->set_values({ Math::NaN });
	CHECK(chart->get_screen_reader_text() == "Mage: no data");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] REQ-2: the points of a series with a Curve") {
	RadarChartTestKind *chart = create(abilities, { mage });
	Ref<Curve> curve;
	curve.instantiate();
	chart->get_entry(0)->set_curve(curve);
	CHECK(is_near(chart->get_lines(0)[0][1], chart->chart_to_local(1, 55)));
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "Series 0 shows a Curve. A RadarChart draws its points instead.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][RadarChart] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	const auto draw = [&](RadarChartTestKind *p_chart) {
		for (const bool filled : { true, false }) {
			p_chart->set_filled(filled);
			for (const int separation : { 16, 46, -3 }) {
				p_chart->add_theme_constant_override("grid_separation", separation);
				p_chart->queue_redraw();
				MessageQueue::get_singleton()->flush();
				CHECK_FALSE(errors.has_error);
			}
		}
		memdelete(p_chart);
	};
	for (const Size2 &size : { Size2(330, 230), Size2(900, 500), Size2(60, 40), Size2(10, 10), Size2(0, 0) }) {
		draw(create(abilities, { mage, knight }, size)); // 1.
		draw(create(abilities, { mage, knight, { 60, 85, 45, 50, 75, 30 } }, size)); // 2.
		draw(create({ "Strength", "Speed", "Armor", "Magic", "Luck" }, { { 20, 55, 30, 95, 60 } }, size)); // 3.
		draw(create(abilities, { { 20, 55, Math::NaN, 95, 60, 45 } }, size)); // 4.
		draw(create(abilities, { { 20, Math::NaN, 30, Math::NaN, 60, Math::NaN } }, size)); // Only single points.
		draw(create(abilities, { { 0, 0, 0, 0, 0, 0 } }, size)); // All in the center.
		draw(create(abilities, { { 1.7e308, -1.7e308, 0, 1e-300, 1, 2 } }, size));

		RadarChartTestKind *fixed = create(abilities, { { 20, 70, -30, 50, 60, 45 } }, size); // 5.
		set_range(fixed, 0, 50);
		draw(fixed);
		RadarChartTestKind *below = create(abilities, { { 30, -20, 45, -40, 10, 25 } }, size); // 6.
		set_range(below, -50, 50);
		below->get_value_axis()->set_tick_step(25);
		draw(below);

		draw(create(abilities, {}, size)); // 7.
		draw(create(PackedStringArray(), {}, size)); // Only the background.
		draw(create({ "Strength", "Speed" }, { { 70, 40 } }, size)); // 8.
		draw(create({ "Strength" }, { { 70 } }, size));
		RadarChartTestKind *bare = create(PackedStringArray(), { { 60, 40, 80, 55, 70, 35, 90, 50 } }, size); // 9.
		bare->get_value_axis()->set_labels_visible(false);
		draw(bare);

		RadarChartTestKind *hovered = create(abilities, { mage, knight }, size); // 10.
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(hovered->chart_to_local(3, 95));
		hovered->gui_input(motion);
		draw(hovered);

		RadarChartTestKind *unit = create(abilities, { knight }, size); // 11.
		unit->get_value_axis()->set_suffix("%");
		unit->get_value_axis()->set_tick_step(50);
		draw(unit);
	}
}

} // namespace TestRadarChart

#endif // ADVANCED_GUI_DISABLED
