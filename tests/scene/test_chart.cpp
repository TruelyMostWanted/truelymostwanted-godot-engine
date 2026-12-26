/**************************************************************************/
/*  test_chart.cpp                                                        */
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

TEST_FORCE_LINK(test_chart)

#ifndef ADVANCED_GUI_DISABLED

#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"
#include "tests/scene/test_chart.h"

namespace TestChart {

TEST_CASE("[SceneTree][Chart] Series: the whole list, one by one, empty and double entries") {
	ChartTestKind *chart = ChartTestKind::create();
	CHECK(chart->get_series().is_empty());
	CHECK(chart->get_focus_mode() == Control::FOCUS_NONE);

	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna", { 1 });
	const Ref<ChartSeries> ben = ChartTestKind::create_series("Ben", { 2 });
	chart->add_series(anna);
	chart->add_series(ben);
	REQUIRE(chart->get_series().size() == 2);
	CHECK(Ref<ChartSeries>(chart->get_series()[1]) == ben);

	chart->remove_series(anna);
	REQUIRE(chart->get_series().size() == 1);
	CHECK(Ref<ChartSeries>(chart->get_series()[0]) == ben);
	CHECK_MESSAGE(anna->get_point_count() == 1, "A removed series keeps its data.");

	TypedArray<ChartSeries> list;
	list.push_back(Ref<ChartSeries>());
	list.push_back(anna);
	list.push_back(anna);
	chart->set_series(list);
	CHECK(chart->get_series().size() == 3);
	MessageQueue::get_singleton()->flush();

	// The chart still follows a series that is there twice after one of the two is gone.
	chart->remove_series(anna);
	MessageQueue::get_singleton()->flush();
	const int before = chart->draw_count;
	anna->add_value(3);
	MessageQueue::get_singleton()->flush();
	CHECK(chart->draw_count == before + 1);
	chart->remove_series(anna);
	MessageQueue::get_singleton()->flush();
	const int after = chart->draw_count;
	anna->add_value(4);
	MessageQueue::get_singleton()->flush();
	CHECK(chart->draw_count == after);

	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] Wrong series give an error and change nothing") {
	ChartTestKind *chart = ChartTestKind::create();
	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna", { 1 });
	chart->add_series(anna);

	ERR_PRINT_OFF;
	chart->add_series(Ref<ChartSeries>());
	chart->add_series(anna);
	chart->remove_series(Ref<ChartSeries>());
	chart->remove_series(ChartTestKind::create_series("Ben"));
	CHECK(chart->get_series().size() == 1);
	CHECK(chart->get_series_color(Ref<ChartSeries>()) == Color(1, 1, 1));
	CHECK(chart->get_series_color(ChartTestKind::create_series("Ben")) == Color(1, 1, 1));
	CHECK(chart->get_series_at_position(Point2(Math::NaN, 5)).is_null());
	CHECK(chart->get_series_at_position(Point2(5, Math::INF)).is_null());
	ERR_PRINT_ON;

	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] REQ-1: draws at once, at most once per frame") {
	ChartTestKind *chart = ChartTestKind::create();
	const Ref<ChartSeries> live = ChartTestKind::create_series("Live");
	const int before = chart->draw_count;
	chart->add_series(live);
	for (int i = 0; i < 100; i++) {
		live->add_value(i);
	}
	CHECK_MESSAGE(chart->get_series_at_position(Point2(20 * 99 + 5, 5)) == live, "The methods use the newest data before the next frame.");
	MessageQueue::get_singleton()->flush();
	CHECK(chart->draw_count == before + 1);
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] REQ-7, REQ-22: colors and markers") {
	ChartTestKind *chart = ChartTestKind::create();
	const uint32_t colors[] = { 0x4cc2ffff, 0xffb545ff, 0x5fd38dff, 0xff8ab5ff, 0xb39dffff, 0xff7b6bff, 0x4fd8c8ff, 0xd8d86aff };
	Vector<Ref<ChartSeries>> all;
	chart->add_series(ChartTestKind::create_series("0"));
	CHECK_MESSAGE(chart->get_marker_of(0) == ChartSeries::MARKER_NONE, "One series alone needs no marker.");
	for (int i = 1; i < 9; i++) {
		chart->add_series(ChartTestKind::create_series(itos(i)));
	}
	for (int i = 0; i < 9; i++) {
		all.push_back(chart->get_series()[i]);
		CHECK(chart->get_series_color(all[i]) == Color::hex(colors[i % 8]));
		CHECK(chart->get_marker_of(i) == ChartSeries::MARKER_CIRCLE + i % 4);
	}

	// Own look.
	all[1]->set_automatic_color(false);
	all[1]->set_color(Color(1, 0, 0));
	all[1]->set_marker(ChartSeries::MARKER_DIAMOND);
	CHECK(chart->get_series_color(all[1]) == Color(1, 0, 0));
	CHECK(chart->get_marker_of(1) == ChartSeries::MARKER_DIAMOND);

	// The colors of those after a removed one move up, an empty entry has none.
	chart->remove_series(all[0]);
	CHECK(chart->get_series_color(all[2]) == Color::hex(colors[1]));
	TypedArray<ChartSeries> list;
	list.push_back(Ref<ChartSeries>());
	list.push_back(all[2]);
	chart->set_series(list);
	CHECK(chart->get_series_color(all[2]) == Color::hex(colors[0]));
	CHECK(chart->get_marker_of(1) == ChartSeries::MARKER_NONE);

	chart->add_theme_color_override("series_1_color", Color(0, 1, 0));
	CHECK(chart->get_series_color(all[2]) == Color(0, 1, 0));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] REQ-22: every theme item has its default") {
	ChartTestKind *chart = ChartTestKind::create();
	CHECK(chart->get_theme_color("font_color") == Color::hex(0xb4b4b4ff));
	CHECK(chart->get_theme_constant("marker_size") == 8);
	CHECK(chart->get_theme_font("font").is_valid());
	CHECK(chart->get_text_size() == chart->get_theme_default_font_size());
	const Ref<StyleBoxFlat> panel = chart->get_theme_stylebox("panel");
	REQUIRE(panel.is_valid());
	CHECK(panel->get_bg_color() == Color(0.1, 0.1, 0.1, 0.6));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] REQ-14, REQ-42: tooltip and series under the mouse") {
	ChartTestKind *chart = ChartTestKind::create();
	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna", { 100, 120.5 });
	const Ref<ChartSeries> untitled = ChartTestKind::create_series("", { 9007199254740992.0 });
	chart->add_series(anna);
	chart->add_series(untitled);

	CHECK(chart->get_tooltip(Point2(5, 5)) == "Anna: 100 (0)");
	CHECK(chart->get_tooltip(Point2(25, 5)) == "Anna: 120.5 (1)");
	CHECK(chart->get_tooltip(Point2(5, 25)) == "9007199254740992 (0)");
	CHECK(chart->get_tooltip(Point2(150, 90)).is_empty());
	CHECK(chart->get_series_at_position(Point2(5, 25)) == untitled);
	CHECK(chart->get_series_at_position(Point2(150, 90)).is_null());

	SEND_GUI_MOUSE_MOTION_EVENT(Point2(25, 5), MouseButtonMask::NONE, Key::NONE);
	MessageQueue::get_singleton()->flush();
	CHECK(chart->drawn_hover.series == 0);
	CHECK(chart->drawn_hover.point == 1);
	anna->remove_point(1);
	MessageQueue::get_singleton()->flush();
	CHECK_MESSAGE(!chart->drawn_hover.is_valid(), "The point under the mouse is gone.");
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(5, 5), MouseButtonMask::NONE, Key::NONE);
	MessageQueue::get_singleton()->flush();
	CHECK(chart->drawn_hover.is_valid());
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(500, 500), MouseButtonMask::NONE, Key::NONE);
	MessageQueue::get_singleton()->flush();
	CHECK(!chart->drawn_hover.is_valid());

	chart->set_tooltip_text("Mine");
	CHECK(chart->get_tooltip(Point2(5, 5)) == "Mine");
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart] REQ-23: texts of the screen reader") {
	ChartTestKind *chart = ChartTestKind::create();
	chart->set_accessibility_name("Money");
	const Ref<ChartSeries> anna = ChartTestKind::create_series("Anna", { Math::NaN, 160, 90, 210, 100 });
	anna->set_x_values({ 0, 4, 3, 2, 1 });
	chart->add_series(anna);
	chart->add_series(ChartTestKind::create_series("Ben", { Math::INF }));
	CHECK(chart->get_screen_reader_text() == "Money. Anna: first 100, last 160, lowest 90, highest 210. Ben: no data");
	memdelete(chart);
}

} // namespace TestChart

#endif // ADVANCED_GUI_DISABLED
