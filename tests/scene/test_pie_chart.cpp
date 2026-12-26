/**************************************************************************/
/*  test_pie_chart.cpp                                                    */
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

TEST_FORCE_LINK(test_pie_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "scene/gui/label.h"
#include "scene/gui/pie_chart.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestPieChart {

// Shows what the chart has calculated.
class PieChartTestKind : public PieChart {
	GDCLASS(PieChartTestKind, PieChart);

public:
	const Slice &get_slice(int p_series) const { return _get_slices()[p_series]; }
	int get_slice_list_size() const { return _get_slices().size(); }
	Point2 get_middle() const { return _get_center(); }
	real_t get_radius() const { return _get_radius(); }
	real_t get_text_height() const { return _get_font()->get_height(_get_font_size()); }
	bool has_marker(int p_series) const { return _has_marker_room(_get_slices()[p_series]); }
	bool has_square_sign() const { return _get_legend_sign() == LEGEND_SIGN_SQUARE; }
	Color get_sign_marker_color() const { return _get_inner_marker_color(); }
	String get_screen_reader_text() const { return _get_accessibility_name(); }

	// A place inside the slice, from the middle (0) to the edge (1).
	Point2 get_place(double p_angle, double p_distance) const {
		return get_middle() + Vector2(Math::sin(p_angle), -Math::cos(p_angle)) * get_radius() * p_distance;
	}
};

static const Size2 sizes[] = { Size2(330, 210), Size2(900, 500), Size2(130, 100) };
static const char *titles[] = { "Iron", "Wood", "Wheat", "Fish" };
static const PackedFloat64Array income = { 320, 180, 240, 90 }; // The MOCKUP, together 830.

// One series for each number. The size and the text size of the pictures of the MOCKUP.
static PieChartTestKind *create(const PackedFloat64Array &p_sums = PackedFloat64Array(), const Size2 &p_size = Size2(330, 210)) {
	if (!ClassDB::class_exists("PieChartTestKind")) {
		GDREGISTER_CLASS(PieChartTestKind);
	}
	PieChartTestKind *chart = memnew(PieChartTestKind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	for (int i = 0; i < p_sums.size(); i++) {
		chart->add_series(ChartTestKind::create_series(titles[i % 4], { p_sums[i] }));
	}
	MessageQueue::get_singleton()->flush();
	return chart;
}

static bool is_near(double p_number, double p_expected) {
	return Math::abs(p_number - p_expected) < 0.05;
}

static bool is_near(const Point2 &p_place, const Point2 &p_expected) {
	return p_place.distance_to(p_expected) < 0.1;
}

static void check_texts(const PieChartTestKind *p_chart) {
	for (int i = 0; i < p_chart->get_slice_list_size(); i++) {
		if (p_chart->get_slice(i).text.is_empty()) {
			continue;
		}
		const Rect2 rect = p_chart->get_slice(i).text_rect;
		CHECK_MESSAGE(Rect2(Point2(), p_chart->get_size()).encloses(rect), "Inside the control.");
		const Point2 nearest = p_chart->get_middle().clamp(rect.position, rect.get_end());
		CHECK_MESSAGE(nearest.distance_to(p_chart->get_middle()) > p_chart->get_radius(), "Beside the circle.");
		for (int j = 0; j < i; j++) {
			CHECK_FALSE((!p_chart->get_slice(j).text.is_empty() && p_chart->get_slice(j).text_rect.intersects(rect)));
		}
	}
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-22: defaults") {
	PieChartTestKind *chart = create();
	CHECK(ClassDB::can_instantiate("PieChart"));
	CHECK(chart->get_start_angle_degrees() == 0);
	CHECK_FALSE(chart->is_counterclockwise());
	CHECK(chart->get_inner_radius_ratio() == 0);
	CHECK(chart->get_slice_label() == PieChart::SLICE_LABEL_PERCENT);
	CHECK(chart->get_prefix().is_empty());
	CHECK(chart->get_suffix().is_empty());
	CHECK(chart->get_theme_constant("slice_separation") == 2);
	CHECK(chart->has_square_sign());
	CHECK(chart->get_sign_marker_color() == chart->get_theme_color("marker_color"));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-40: the inspector lists the properties in the order of the MOCKUP") {
	List<PropertyInfo> properties;
	ClassDB::get_property_list(PieChart::get_class_static(), &properties, true);
	PackedStringArray names;
	for (const PropertyInfo &property : properties) {
		names.push_back(property.name);
	}
	CHECK(String(", ").join(names) == "slice_label, prefix, suffix, start_angle_degrees, counterclockwise, inner_radius_ratio");
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-35: the share of each series, from the top and clockwise") {
	for (const Size2 &size : sizes) {
		PieChartTestKind *chart = create(income, size);
		double angle = 0.0;
		for (int i = 0; i < 4; i++) {
			const double span = income[i] / 830.0 * Math::TAU;
			CHECK(chart->get_slice(i).share == doctest::Approx(income[i] / 830.0));
			CHECK(chart->get_slice(i).from == doctest::Approx(angle));
			CHECK(chart->get_slice(i).span == doctest::Approx(span));
			angle += span;
		}

		// From the right, the other way round.
		chart->set_start_angle_degrees(90);
		chart->set_counterclockwise(true);
		angle = Math::TAU / 4;
		for (int i = 0; i < 4; i++) {
			angle -= income[i] / 830.0 * Math::TAU;
			CHECK(chart->get_slice(i).from == doctest::Approx(angle));
			CHECK(chart->get_series_at_position(chart->get_slice_center(chart->get_series()[i])) == Ref<ChartSeries>(chart->get_series()[i]));
		}
		CHECK_MESSAGE(chart->get_series_at_position(chart->get_place(Math::TAU / 4 - 0.2, 0.7)) == Ref<ChartSeries>(chart->get_series()[0]), "Up from the right.");
		CHECK(chart->get_series_at_position(chart->get_place(Math::TAU / 4 + 0.2, 0.7)) == Ref<ChartSeries>(chart->get_series()[3]));
		memdelete(chart);
	}

	// The sum of all values. Gaps are not counted.
	PieChartTestKind *chart = create({ 0, 410 });
	const Ref<ChartSeries> anna = chart->get_series()[0];
	anna->set_values({ 320, Math::NaN, 180, Math::INF, 90, -Math::INF });
	CHECK(chart->get_slice(0).sum == 590);
	CHECK(chart->get_slice(0).share == doctest::Approx(0.59));
	anna->add_value(-180);
	CHECK(chart->get_slice(0).share == doctest::Approx(0.5));

	// An empty entry has no slice, but its place in the list.
	chart->set_series({ Ref<ChartSeries>(), anna });
	CHECK(chart->get_slice_list_size() == 2);
	CHECK(chart->get_slice(0).share == 0);
	CHECK(chart->get_slice(1).share == 1);

	// Sums beyond all numbers do no harm.
	ErrorDetector errors;
	anna->set_values({ 1.7e308, 1.7e308 });
	CHECK(chart->get_slice(1).share == 1);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(errors.has_error);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-35: the start angle") {
	PieChartTestKind *chart = create(income);
	const double angles[][2] = { { 90, 90 }, { 360, 360 }, { -90, 270 }, { 450, 90 }, { 720, 0 } };
	for (const auto &angle : angles) {
		chart->set_start_angle_degrees(angle[0]);
		CHECK(chart->get_start_angle_degrees() == doctest::Approx(angle[1]));
	}
	chart->set_start_angle_degrees(45);
	for (const double wrong : { Math::NaN, Math::INF, -Math::INF }) {
		ErrorDetector errors;
		ERR_PRINT_OFF;
		chart->set_start_angle_degrees(wrong);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
		CHECK(chart->get_start_angle_degrees() == 45);
	}
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-36: the text beside each slice") {
	PieChartTestKind *chart = create(income);
	const char *percents[] = { "39%", "22%", "29%", "11%" }; // Each one rounded by itself.
	const char *values[] = { "320 G", "180 G", "240 G", "90 G" };
	chart->set_suffix(" G");
	const real_t height = chart->get_text_height();
	CHECK_MESSAGE(is_near(chart->get_radius(), 105 - 8 - height - 4), "As in the MOCKUP.");
	for (int i = 0; i < 4; i++) {
		CHECK(chart->get_slice(i).text == percents[i]);
	}
	CHECK_MESSAGE(chart->get_slice(0).text_rect.position.x > chart->get_middle().x, "Iron is on the right.");
	CHECK(chart->get_slice(1).text_rect.position.y > chart->get_middle().y);
	CHECK(chart->get_slice(2).text_rect.get_end().x < chart->get_middle().x);
	CHECK(chart->get_slice(3).text_rect.get_end().y < chart->get_middle().y);
	check_texts(chart);

	chart->set_slice_label(PieChart::SLICE_LABEL_VALUE);
	for (int i = 0; i < 4; i++) {
		CHECK(chart->get_slice(i).text == values[i]);
	}
	check_texts(chart);
	chart->set_slice_label(PieChart::SLICE_LABEL_TITLE);
	for (int i = 0; i < 4; i++) {
		CHECK(chart->get_slice(i).text == titles[i]);
	}
	check_texts(chart);
	chart->set_slice_label(PieChart::SLICE_LABEL_NONE);
	for (int i = 0; i < 4; i++) {
		CHECK(chart->get_slice(i).text.is_empty());
	}
	CHECK_MESSAGE(is_near(chart->get_radius(), 105 - 8 - 4), "The circle uses the room.");

	ErrorDetector errors;
	ERR_PRINT_OFF;
	chart->set_slice_label(PieChart::SLICE_LABEL_MAX);
	chart->set_slice_label(PieChart::SliceLabel(-1));
	ERR_PRINT_ON;
	CHECK(errors.has_error);
	CHECK(chart->get_slice_label() == PieChart::SLICE_LABEL_NONE);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-36: texts never overlap") {
	for (const Size2 &size : sizes) {
		for (const int count : { 3, 12, 40, 200 }) {
			PackedFloat64Array sums;
			for (int i = 0; i < count; i++) {
				sums.push_back(10 + i % 3);
			}
			PieChartTestKind *chart = create(sums, size);
			for (int label = 0; label < PieChart::SLICE_LABEL_MAX; label++) {
				chart->set_slice_label(PieChart::SliceLabel(label));
				for (const double angle : { 0.0, 33.0, 180.0 }) {
					chart->set_start_angle_degrees(angle);
					check_texts(chart);
				}
			}
			memdelete(chart);
		}
	}

	// The tooltip still tells a text that is left out. The larger slice keeps its text.
	PieChartTestKind *chart = create({ 3, 4, 500, 493 });
	CHECK(chart->get_slice(0).text.is_empty());
	CHECK(chart->get_slice(1).text == "<1%");
	CHECK(chart->get_tooltip(chart->get_place(chart->get_slice(0).get_middle(), 0.9)) == "Iron: 3 (<1%)");

	// A very long title does not make the circle vanish.
	chart->set_slice_label(PieChart::SLICE_LABEL_TITLE);
	Ref<ChartSeries>(chart->get_series()[2])->set_title(String("Iron ").repeat(100));
	CHECK(chart->get_radius() > 30);
	CHECK(chart->get_slice(2).text.is_empty());
	CHECK(chart->get_slice(3).text == "Fish");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-37: 0, below 0, no data and one slice") {
	for (const Size2 &size : sizes) {
		ErrorDetector errors;
		PieChartTestKind *chart = create({ 320, -180, 240, 0, 90 }, size);
		CHECK(chart->get_slice(1).share == 0);
		CHECK(chart->get_slice(3).share == 0);
		CHECK_MESSAGE(chart->get_slice(0).share == doctest::Approx(320.0 / 650), "The others share the whole circle.");
		CHECK(chart->get_slice(4).from + chart->get_slice(4).span == doctest::Approx(Math::TAU));
		CHECK_MESSAGE(chart->get_slice_center(chart->get_series()[1]) == chart->get_middle(), "No slice: the middle of the circle.");
		REQUIRE(chart->get_configuration_warnings().size() == 1);
		CHECK(chart->get_configuration_warnings()[0] == "The sum of series 1 (Wood) is -180. A PieChart cannot show a share below 0.");
		memdelete(chart);

		for (const PackedFloat64Array &sums : { PackedFloat64Array(), PackedFloat64Array({ 0, 0 }), PackedFloat64Array({ Math::NaN }), PackedFloat64Array({ -5 }) }) {
			chart = create(sums, size);
			CHECK(chart->get_radius() > 1);
			CHECK_MESSAGE(chart->get_tooltip(chart->get_middle()).is_empty(), "An empty circle.");
			memdelete(chart);
		}

		chart = create({ 0, 50 }, size);
		CHECK(chart->get_slice(1).span == doctest::Approx(Math::TAU));
		CHECK_MESSAGE(chart->get_slice(1).gap == 0, "No gap in a full circle.");
		CHECK(chart->get_slice(1).text == "100%");
		CHECK_MESSAGE(chart->get_slice(1).text_rect.position.y > chart->get_middle().y + chart->get_radius(), "Below it.");
		for (int i = 0; i < 12; i++) {
			CHECK(chart->get_tooltip(chart->get_place(i * 0.5, 0.9)) == "Wood: 50 (100%)");
		}
		memdelete(chart);
		CHECK_FALSE(errors.has_error);
	}
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-37: a tiny slice can be seen and found") {
	for (const Size2 &size : { Size2(330, 210), Size2(900, 500) }) {
		PieChartTestKind *chart = create({ 610, 380, 6, 4 }, size); // The MOCKUP.
		CHECK(chart->get_slice(0).text == "61%");
		CHECK(chart->get_slice(1).text == "38%");
		CHECK(chart->get_slice(2).text == "<1%");
		double sum = 0.0;
		for (int i = 0; i < 4; i++) {
			CHECK_MESSAGE(chart->get_slice(i).span * chart->get_radius() - 2 * chart->get_slice(i).gap >= 1.99, "At least 2 pixels wide at the edge.");
			sum += chart->get_slice(i).span;
		}
		CHECK(sum == doctest::Approx(Math::TAU));
		CHECK_FALSE(chart->has_marker(2));
		CHECK(chart->has_marker(1));

		// Up to 4 pixels beside it. The fish end where the iron starts.
		const double distance = chart->get_radius() * 0.9;
		const double end = chart->get_slice(3).from + chart->get_slice(3).span;
		CHECK(chart->get_tooltip(chart->get_place(end + 3 / distance, 0.9)) == "Fish: 4 (<1%)");
		CHECK(chart->get_tooltip(chart->get_place(end + 6 / distance, 0.9)) == "Iron: 610 (61%)");
		CHECK(chart->get_tooltip(chart->get_place(chart->get_slice(2).get_middle(), 0.9)) == "Wheat: 6 (<1%)");
		memdelete(chart);
	}

	// More slices than pixels.
	PackedFloat64Array sums;
	sums.resize(2000);
	sums.fill(1);
	sums.set(7, 100000);
	PieChartTestKind *chart = create(sums);
	double sum = 0.0;
	for (int i = 0; i < 2000; i++) {
		REQUIRE(Math::is_finite(chart->get_slice(i).span));
		CHECK(chart->get_slice(i).span > 0);
		sum += chart->get_slice(i).span;
	}
	CHECK(sum == doctest::Approx(Math::TAU));
	ErrorDetector errors;
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(errors.has_error);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-38: a ring with a free middle") {
	for (const Size2 &size : sizes) {
		PieChartTestKind *chart = create(income, size);
		const real_t radius = chart->get_radius();
		chart->set_inner_radius_ratio(0.6);
		CHECK_MESSAGE(chart->get_radius() == radius, "The same circle with a hole.");
		CHECK(chart->get_middle() == size * 0.5);
		CHECK_MESSAGE(chart->get_tooltip(chart->get_middle()).is_empty(), "Nothing in the hole.");
		for (int i = 0; i < 4; i++) {
			const Ref<ChartSeries> series = chart->get_series()[i];
			const double middle = chart->get_slice(i).get_middle();
			CHECK_MESSAGE(is_near(chart->get_slice_center(series), chart->get_place(middle, 0.8)), "The middle of the band.");
			CHECK(chart->get_series_at_position(chart->get_place(middle, 0.95)) == series);
			CHECK(chart->get_series_at_position(chart->get_place(middle, 0.5)).is_null());
		}

		// A Label with the preset Center is in the middle.
		Label *label = memnew(Label);
		label->set_text("830 G");
		chart->add_child(label);
		label->set_anchors_and_offsets_preset(Control::PRESET_CENTER);
		CHECK(label->get_rect().get_center().distance_to(chart->get_middle()) <= 1);
		memdelete(chart);
	}

	PieChartTestKind *chart = create(income);
	chart->set_inner_radius_ratio(-1);
	CHECK(chart->get_inner_radius_ratio() == 0);
	chart->set_inner_radius_ratio(Math::INF);
	CHECK(chart->get_inner_radius_ratio() == 0.95);
	ErrorDetector errors;
	ERR_PRINT_OFF;
	chart->set_inner_radius_ratio(Math::NaN);
	ERR_PRINT_ON;
	CHECK(errors.has_error);
	CHECK(chart->get_inner_radius_ratio() == 0.95);
	CHECK_FALSE_MESSAGE(chart->has_marker(0), "Too thin for a marker.");
	chart->set_inner_radius_ratio(0.6);
	CHECK(chart->has_marker(0));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-14: title, value and share") {
	for (const Size2 &size : sizes) {
		PieChartTestKind *chart = create(income, size);
		chart->set_suffix(" G");
		CHECK(chart->get_tooltip(chart->get_slice_center(chart->get_series()[0])) == "Iron: 320 G (39%)");
		CHECK(chart->get_tooltip(chart->get_slice_center(chart->get_series()[3])) == "Fish: 90 G (11%)");
		CHECK(chart->get_tooltip(chart->get_place(1, 1.1)).is_empty());
		chart->set_prefix("$");
		chart->set_suffix("");
		Ref<ChartSeries>(chart->get_series()[0])->set_title("");
		CHECK(chart->get_tooltip(chart->get_slice_center(chart->get_series()[0])) == "$320 (39%)");
		memdelete(chart);
	}

	PieChartTestKind *chart = create({ 320, -180, 240 });
	CHECK(chart->get_screen_reader_text() == "Iron: 320 (57%). Wood: -180. Wheat: 240 (43%)");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-32: the middle of a slice") {
	PieChartTestKind *chart = create({ 25, 50, 25 });
	const Point2 middle = chart->get_middle();
	const Vector2 first = chart->get_slice_center(chart->get_series()[0]) - middle;
	const Vector2 second = chart->get_slice_center(chart->get_series()[1]) - middle;
	CHECK_MESSAGE(is_near(first.x, -first.y), "From the top to the right: its middle is at 45 degrees.");
	CHECK(first.x > 0);
	CHECK_MESSAGE(is_near(second.x, 0), "From the right to the left: its middle is at the bottom.");
	CHECK(second.y > 0);
	CHECK(first.length() < chart->get_radius());

	const auto check_error = [&](const Ref<ChartSeries> &p_series) {
		ErrorDetector errors;
		ERR_PRINT_OFF;
		const Vector2 place = chart->get_slice_center(p_series);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
		CHECK(place == Vector2());
	};
	check_error(Ref<ChartSeries>());
	check_error(ChartTestKind::create_series("Cloth", { 1 }));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] REQ-2: the points of a series with a Curve") {
	PieChartTestKind *chart = create(income);
	CHECK(chart->get_configuration_warnings().is_empty());
	Ref<Curve> curve;
	curve.instantiate();
	Ref<ChartSeries>(chart->get_series()[0])->set_curve(curve);
	CHECK(chart->get_slice(0).sum == 320);
	REQUIRE(chart->get_configuration_warnings().size() == 1);
	CHECK(chart->get_configuration_warnings()[0] == "Series 0 shows a Curve. A PieChart uses the sum of its points instead.");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][PieChart] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	const auto draw = [&](PieChartTestKind *p_chart) {
		for (int label = 0; label < PieChart::SLICE_LABEL_MAX; label++) { // 1 to 3.
			p_chart->set_slice_label(PieChart::SliceLabel(label));
			for (const double ratio : { 0.0, 0.01, 0.6, 0.82, 0.95 }) { // 4 and 5: rings.
				p_chart->set_inner_radius_ratio(ratio);
				for (const bool counterclockwise : { false, true }) { // 6: start and direction.
					p_chart->set_counterclockwise(counterclockwise);
					p_chart->set_start_angle_degrees(counterclockwise ? 90 : 0);
					for (const int separation : { 2, 0, -3, 30 }) {
						p_chart->add_theme_constant_override("slice_separation", separation);
						p_chart->queue_redraw();
						MessageQueue::get_singleton()->flush();
						CHECK_FALSE(errors.has_error);
					}
				}
			}
		}
		memdelete(p_chart);
	};
	for (const Size2 &size : { Size2(330, 210), Size2(900, 500), Size2(130, 100), Size2(10, 10), Size2(0, 0) }) {
		draw(create(income, size));
		draw(create({ 50 }, size)); // 7: one slice.
		draw(create(PackedFloat64Array(), size)); // 8: no data.
		draw(create({ 610, 380, 6, 4 }, size)); // 9: tiny slices.
		draw(create({ 320, -180, 240, 90 }, size)); // 10: below 0.

		PieChartTestKind *hovered = create(income, size); // 11: the mouse is over a slice.
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_position(hovered->get_slice_center(hovered->get_series()[0]));
		hovered->gui_input(motion);
		draw(hovered);
	}
}

} // namespace TestPieChart

#endif // ADVANCED_GUI_DISABLED
