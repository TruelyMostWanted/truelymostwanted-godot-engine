/**************************************************************************/
/*  test_chart_legend.cpp                                                 */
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

TEST_FORCE_LINK(test_chart_legend)

#ifndef ADVANCED_GUI_DISABLED

#include "scene/gui/chart_legend.h"
#include "scene/resources/font.h"
#include "tests/scene/test_chart.h"

namespace TestChartLegend {

static ChartLegend *create_legend(Chart *p_chart) {
	ChartLegend *legend = memnew(ChartLegend);
	SceneTree::get_singleton()->get_root()->add_child(legend);
	legend->set_chart(p_chart);
	return legend;
}

// Width of one entry: sign, 8 pixels, title.
static real_t get_entry_width(const ChartLegend *p_legend, const String &p_title, real_t p_sign_width) {
	const Ref<Font> font = p_legend->get_theme_font("font");
	return Math::ceil(p_sign_width + 8 + font->get_string_size(p_title, HORIZONTAL_ALIGNMENT_LEFT, -1, p_legend->get_theme_font_size("font_size")).x);
}

TEST_CASE("[SceneTree][ChartLegend] Defaults") {
	ChartLegend *legend = create_legend(nullptr);
	CHECK(legend->get_chart() == nullptr);
	CHECK(!legend->is_vertical());
	CHECK(legend->get_focus_mode() == Control::FOCUS_NONE);
	CHECK(legend->get_mouse_filter() == Control::MOUSE_FILTER_IGNORE);
	CHECK(legend->get_theme_color("font_color") == Color(1, 1, 1));
	CHECK(legend->get_theme_constant("h_separation") == 20);
	CHECK(legend->get_theme_constant("v_separation") == 4);
	CHECK(legend->get_minimum_size() == Size2());
	memdelete(legend);
}

TEST_CASE("[SceneTree][ChartLegend] REQ-7: sizes as in the mockup, next to and below each other") {
	ChartTestKind *chart = ChartTestKind::create();
	ChartLegend *legend = create_legend(chart);
	const PackedStringArray titles = { "Swords", "Bows", "Staffs" };
	for (const String &title : titles) {
		chart->add_series(ChartTestKind::create_series(title));
	}
	chart->add_series(ChartTestKind::create_series("")); // A helper line has no entry.

	const real_t height = MAX(16, legend->get_theme_font("font")->get_height(legend->get_theme_font_size("font_size")));
	const real_t sign_widths[] = { 24, 16, 16 }; // Line, marker, square.
	for (int sign = 0; sign < 3; sign++) {
		chart->sign = sign;
		real_t sum = 0;
		real_t largest = 0;
		for (const String &title : titles) {
			const real_t width = get_entry_width(legend, title, sign_widths[sign]);
			sum += width;
			largest = MAX(largest, width);
		}
		legend->set_vertical(false);
		CHECK(legend->get_minimum_size().is_equal_approx(Size2(sum + 2 * 20, height)));
		legend->set_vertical(true);
		CHECK(legend->is_vertical());
		CHECK(legend->get_minimum_size().is_equal_approx(Size2(largest, 3 * height + 2 * 4)));
	}

	legend->add_theme_constant_override("v_separation", -5);
	CHECK_MESSAGE(legend->get_minimum_size().y == doctest::Approx(3 * height), "A negative separation counts as 0.");
	legend->set_vertical(false);
	legend->add_theme_constant_override("h_separation", -5);
	const real_t without = legend->get_minimum_size().x;
	legend->add_theme_constant_override("h_separation", 0);
	CHECK(legend->get_minimum_size().x == doctest::Approx(without));

	memdelete(legend);
	memdelete(chart);
}

TEST_CASE("[SceneTree][ChartLegend] Follows its chart") {
	ChartTestKind *chart = ChartTestKind::create();
	ChartLegend *legend = create_legend(chart);
	CHECK(legend->get_chart() == chart);
	CHECK(legend->get_configuration_warnings().is_empty());
	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna");

	chart->add_series(anna);
	CHECK(legend->get_combined_minimum_size().x == doctest::Approx(get_entry_width(legend, "Anna", 24)));
	anna->set_title("Annabella");
	CHECK(legend->get_combined_minimum_size().x == doctest::Approx(get_entry_width(legend, "Annabella", 24)));
	chart->remove_series(anna);
	CHECK(legend->get_combined_minimum_size() == Size2());

	// Another chart, then none, then a deleted one.
	ChartTestKind *other = ChartTestKind::create();
	other->add_series(anna);
	legend->set_chart(other);
	CHECK(legend->get_combined_minimum_size().x > 0);
	memdelete(chart);
	CHECK(legend->get_chart() == other);
	memdelete(other);
	CHECK(legend->get_chart() == nullptr);
	CHECK(legend->get_combined_minimum_size() == Size2());
	REQUIRE(legend->get_configuration_warnings().size() == 1);
	CHECK(legend->get_configuration_warnings()[0] == "No chart is set, so the legend is empty.");
	MessageQueue::get_singleton()->flush();
	memdelete(legend);
}

TEST_CASE("[SceneTree][ChartLegend] A deleted legend leaves its chart") {
	ChartTestKind *chart = ChartTestKind::create();
	memdelete(create_legend(chart));
	chart->add_series(ChartTestKind::create_series("Anna")); // Would reach the deleted legend.
	CHECK(chart->get_series().size() == 1);
	memdelete(chart);
}

} // namespace TestChartLegend

#endif // ADVANCED_GUI_DISABLED
