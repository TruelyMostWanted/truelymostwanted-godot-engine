/**************************************************************************/
/*  test_line_chart_edit.cpp                                              */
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

TEST_FORCE_LINK(test_line_chart_edit)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/button.h"
#include "scene/gui/line_chart_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/resources/style_box.h"
#include "tests/display_server_mock.h"
#include "tests/scene/test_chart.h"
#include "tests/test_tools.h"

namespace TestLineChartEdit {

// Shows what the chart draws and whether a move runs.
class LineChartEditTestKind : public LineChartEdit {
	GDCLASS(LineChartEditTestKind, LineChartEdit);

public:
	const Shape &get_shape(int p_series = 0) const { return _get_shapes()[p_series]; }
	const AxisView &get_y() const { return _get_y_view(); }
	Rect2 get_plot() const { return _get_plot_rect(); }
	Color get_drawn_color(int p_series) const { return _get_line_color(p_series); }
	ChartSeries::Marker get_drawn_marker(int p_series) const { return _get_line_marker(p_series); }
	bool is_moving() const { return _is_moving(); }
};

typedef LineChartEditTestKind Kind;

static const PackedFloat64Array waves = { 5, 8, 12, 9, 18, 22, 14, 30 }; // The MOCKUP.
static const PackedFloat64Array wave_places = { 1, 2, 3, 4, 5, 6, 7, 8 };

// All signals in their order. An `edit_started` keeps the value the points still have.
static PackedStringArray heard;
static PackedFloat64Array values_at_start;
static Ref<ChartSeries> heard_series;

static void hear_started() {
	heard.push_back("started");
	values_at_start = heard_series->get_values();
}
static void hear_edited() {
	heard.push_back("edited");
}
static void hear_ended(bool p_changed) {
	heard.push_back(p_changed ? "ended true" : "ended false");
}
static void hear_selected(int p_index) {
	heard.push_back("selected " + itos(p_index));
}

static void check_heard(const PackedStringArray &p_expected) {
	const String signals = String(", ").join(heard);
	CHECK(signals == String(", ").join(p_expected));
	heard.clear();
}

// The size, the range and the text size of the pictures of the MOCKUP.
static Kind *create(const PackedFloat64Array &p_values = waves, const PackedFloat64Array &p_x_values = wave_places, const Size2 &p_size = Size2(360, 210)) {
	if (!ClassDB::class_exists("LineChartEditTestKind")) {
		GDREGISTER_CLASS(LineChartEditTestKind);
	}
	Kind *chart = memnew(Kind);
	chart->add_theme_font_size_override("font_size", 14);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	chart->set_size(p_size);
	chart->get_y_axis()->set_auto_min(false);
	chart->get_y_axis()->set_auto_max(false);
	chart->get_y_axis()->set_max_value(40);
	heard_series = ChartTestKind::create_series("", p_values);
	heard_series->set_x_values(p_x_values);
	chart->add_series(heard_series);
	chart->connect("edit_started", callable_mp_static(&hear_started));
	chart->connect("points_edited", callable_mp_static(&hear_edited));
	chart->connect("edit_ended", callable_mp_static(&hear_ended));
	chart->connect("point_selected", callable_mp_static(&hear_selected));
	MessageQueue::get_singleton()->flush();
	heard.clear();
	return chart;
}

static void remove(Kind *p_chart) {
	memdelete(p_chart);
	heard_series.unref();
	heard.clear();
}

static double get_value(int p_point) {
	return heard_series->get_values()[p_point];
}

static Point2 get_place(const Kind *p_chart, int p_point) {
	return p_chart->chart_to_local(heard_series->get_point_x(p_point), get_value(p_point));
}

static void send_button(Kind *p_chart, const Point2 &p_place, bool p_pressed, bool p_double = false, MouseButton p_button = MouseButton::LEFT, int p_device = 0) {
	Ref<InputEventMouseButton> event;
	event.instantiate();
	event->set_device(p_device);
	event->set_position(p_place);
	event->set_button_index(p_button);
	event->set_pressed(p_pressed);
	event->set_double_click(p_double);
	p_chart->gui_input(event);
}

static void click(Kind *p_chart, const Point2 &p_place) {
	send_button(p_chart, p_place, true);
	send_button(p_chart, p_place, false);
}

static void send_motion(Kind *p_chart, const Point2 &p_place, bool p_held = true) {
	Ref<InputEventMouseMotion> event;
	event.instantiate();
	event->set_position(p_place);
	event->set_button_mask(p_held ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
	p_chart->gui_input(event);
}

static Ref<InputEventScreenTouch> create_touch(const Point2 &p_place, bool p_pressed, bool p_double = false, int p_index = 0) {
	Ref<InputEventScreenTouch> event;
	event.instantiate();
	event->set_index(p_index);
	event->set_position(p_place);
	event->set_pressed(p_pressed);
	event->set_double_tap(p_double);
	return event;
}

static Ref<InputEventScreenDrag> create_swipe(const Point2 &p_place, const Vector2 &p_relative = Vector2(), int p_index = 0) {
	Ref<InputEventScreenDrag> event;
	event.instantiate();
	event->set_index(p_index);
	event->set_position(p_place);
	event->set_relative(p_relative);
	return event;
}

static void send_key(Kind *p_chart, Key p_key, bool p_echo = false) {
	const Ref<InputEventKey> event = InputEventKey::create_reference(p_key);
	event->set_pressed(true);
	event->set_echo(p_echo);
	p_chart->gui_input(event);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: defaults") {
	LineChartEdit *chart = memnew(LineChartEdit);
	SceneTree::get_singleton()->get_root()->add_child(chart);
	CHECK(ClassDB::can_instantiate("LineChartEdit"));
	CHECK(chart->is_editable());
	CHECK_FALSE(chart->is_values_only());
	CHECK(chart->get_edited_series() == 0);
	CHECK(chart->get_x_snap() == 0);
	CHECK(chart->get_value_snap() == 0);
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	CHECK(ClassDB::get_integer_constant("LineChartEdit", "NO_POINT") == -1);
	CHECK(chart->get_focus_mode() == Control::FOCUS_ALL);
	CHECK(chart->get_mouse_filter() == Control::MOUSE_FILTER_PASS);
	CHECK(chart->get_theme_constant("grab_size") == 32);
	CHECK(chart->get_theme_color("selected_color") == Color(1, 1, 1));
	CHECK(chart->get_theme_stylebox("focus") == chart->get_theme_stylebox("focus", "Button"));
	memdelete(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: a click selects and changes nothing") {
	Kind *chart = create();
	click(chart, get_place(chart, 4) + Vector2(10, -10));
	CHECK(chart->get_selected_point() == 4);
	check_heard({ "selected 4" });
	click(chart, get_place(chart, 4));
	check_heard({});

	// A hand is never quite still.
	send_button(chart, get_place(chart, 4), true);
	send_motion(chart, get_place(chart, 4) + Vector2(1, 1));
	CHECK_FALSE(chart->is_moving());
	send_button(chart, get_place(chart, 4), false);
	CHECK(heard_series->get_values() == waves);
	check_heard({});

	click(chart, chart->chart_to_local(4.5, 35));
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	check_heard({ "selected -1" });
	click(chart, get_place(chart, 4) + Vector2(20, 0));
	CHECK_MESSAGE(chart->get_selected_point() == LineChartEdit::NO_POINT, "Outside of the 32 pixels of grab_size.");
	chart->add_theme_constant_override("grab_size", 44);
	click(chart, get_place(chart, 4) + Vector2(20, 0));
	CHECK(chart->get_selected_point() == 4);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17, REQ-21: dragging moves a point from every corner") {
	for (int corner = 0; corner < 4; corner++) {
		Kind *chart = create();
		chart->set_coordinate_anchor(Corner(corner));
		const Point2 start = get_place(chart, 4) + Vector2(3, 3); // Not in its middle: it must not jump.
		const Vector2 way = chart->chart_to_local(5.5, 27) - chart->chart_to_local(5, 18);
		send_button(chart, start, true);
		check_heard({ "selected 4" });
		send_motion(chart, start + way);
		CHECK(chart->is_moving());
		CHECK(heard_series->get_point_x(4) == doctest::Approx(5.5).epsilon(0.001));
		CHECK(get_value(4) == doctest::Approx(27).epsilon(0.001));
		check_heard({ "started", "edited" });
		CHECK_MESSAGE(values_at_start == waves, "The series still had its old points.");
		send_motion(chart, start + way);
		check_heard({});
		send_motion(chart, start + way * 0.5);
		check_heard({ "edited" });
		send_button(chart, start + way * 0.5, false);
		CHECK_FALSE(chart->is_moving());
		CHECK(get_value(4) == doctest::Approx(22.5).epsilon(0.001));
		CHECK(chart->get_selected_point() == 4);
		check_heard({ "ended true" });
		remove(chart);
	}
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-19: a move is taken back") {
	Kind *chart = create();
	const Point2 start = get_place(chart, 4);
	send_button(chart, start, true);
	send_motion(chart, start + Vector2(5, -30));
	heard.clear();
	send_key(chart, Key::ESCAPE);
	CHECK(heard_series->get_values() == waves);
	CHECK(heard_series->get_x_values() == wave_places);
	CHECK(chart->get_selected_point() == 4);
	check_heard({ "edited", "ended false" });
	send_motion(chart, start + Vector2(5, -40));
	send_button(chart, start + Vector2(5, -40), false);
	CHECK_MESSAGE(heard_series->get_values() == waves, "The button is still held, but the move is over.");
	check_heard({});

	// Back at the place where it began.
	send_button(chart, start, true);
	send_motion(chart, start + Vector2(0, -30));
	send_motion(chart, start);
	send_button(chart, start, false);
	CHECK(heard_series->get_values() == waves);
	check_heard({ "started", "edited", "edited", "ended false" });

	// Let go outside of the window.
	send_button(chart, start, true);
	send_motion(chart, start + Vector2(0, -30));
	send_motion(chart, start + Vector2(0, -60), false);
	CHECK_FALSE(chart->is_moving());
	check_heard({ "started", "edited", "ended true" });
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: the limits of a move") {
	Kind *chart = create();
	const Point2 start = get_place(chart, 4);
	const auto drag = [&](const Vector2 &p_way) {
		heard_series->set_x_values(wave_places);
		heard_series->set_values(waves);
		send_button(chart, start, true);
		send_motion(chart, start + p_way);
		send_button(chart, start + p_way, false);
	};
	drag(Vector2(500, -500));
	CHECK_MESSAGE(heard_series->get_point_x(4) == 6, "Its neighbor.");
	CHECK_MESSAGE(get_value(4) == 40, "The edge of the range.");
	drag(Vector2(-500, 500));
	CHECK(heard_series->get_point_x(4) == 4);
	CHECK(get_value(4) == 0);

	chart->set_value_snap(1);
	chart->set_x_snap(0.25);
	drag(chart->chart_to_local(5.3, 26.6) - start);
	CHECK(heard_series->get_point_x(4) == 5.25);
	CHECK(get_value(4) == 27);
	chart->set_x_snap(0.7);
	drag(Vector2(500, 0));
	CHECK_MESSAGE(heard_series->get_point_x(4) == 6, "The next step is behind the neighbor.");
	chart->get_y_axis()->set_max_value(39.5);
	chart->set_x_snap(0);
	drag(Vector2(0, -500));
	CHECK_MESSAGE(get_value(4) == 39, "The last whole number of the range.");
	chart->get_y_axis()->set_max_value(40);

	chart->set_values_only(true);
	drag(Vector2(30, -500));
	CHECK(heard_series->get_x_values() == wave_places);
	CHECK(get_value(4) == 40);
	remove(chart);

	// An automatic range stands still during the move and adapts afterwards.
	chart = create({ 1, 2, 3, 90 }, { 1, 2, 3, 4 });
	chart->get_y_axis()->set_auto_min(true);
	chart->get_y_axis()->set_auto_max(true);
	const double max = chart->get_y().max;
	const Point2 bottom = chart->chart_to_local(4, 1);
	send_button(chart, get_place(chart, 3), true);
	send_motion(chart, bottom);
	CHECK(get_value(3) == doctest::Approx(1).epsilon(0.01));
	CHECK(chart->get_y().max == max);
	send_button(chart, bottom, false);
	CHECK(chart->get_y().max < max);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: a double click adds a point") {
	Kind *chart = create();
	const Point2 place = chart->chart_to_local(6.5, 33);
	click(chart, place);
	CHECK_MESSAGE(heard_series->get_point_count() == 8, "One click adds nothing.");
	send_button(chart, place, true, true);
	send_button(chart, place, false);
	REQUIRE(heard_series->get_point_count() == 9);
	CHECK(heard_series->get_point_x(6) == doctest::Approx(6.5).epsilon(0.001));
	CHECK(get_value(6) == doctest::Approx(33).epsilon(0.001));
	CHECK(chart->get_selected_point() == 6);
	CHECK(values_at_start == waves);
	check_heard({ "started", "edited", "selected 6", "ended true" });

	// On a point, it does not add another one.
	send_button(chart, get_place(chart, 1), true, true);
	send_button(chart, get_place(chart, 1), false);
	CHECK(heard_series->get_point_count() == 9);
	check_heard({ "selected 1" });

	// Beside the grid, with a full series, with steps that are all taken, and with `values_only`.
	send_button(chart, Point2(2, 2), true, true);
	CHECK(heard_series->get_point_count() == 9);
	heard_series->set_max_point_count(9);
	send_button(chart, chart->chart_to_local(4.5, 35), true, true);
	CHECK(heard_series->get_point_count() == 9);
	CHECK_MESSAGE(heard_series->get_point_x(0) == 1, "No old point leaves.");
	heard_series->set_max_point_count(0);
	chart->set_x_snap(1);
	send_button(chart, chart->chart_to_local(4.4, 35), true, true);
	CHECK(heard_series->get_point_count() == 9);
	chart->set_x_snap(0);
	chart->set_values_only(true);
	send_button(chart, chart->chart_to_local(4.5, 35), true, true);
	CHECK(heard_series->get_point_count() == 9);
	CHECK_FALSE(heard.has("started"));
	remove(chart);

	// The first point of all.
	chart = create(PackedFloat64Array(), PackedFloat64Array());
	send_button(chart, chart->get_plot().get_center(), true, true);
	REQUIRE(heard_series->get_point_count() == 1);
	CHECK(get_value(0) == doctest::Approx(20).epsilon(0.01));
	CHECK(chart->get_selected_point() == 0);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: a right click deletes a point") {
	Kind *chart = create();
	chart->select_point(4);
	send_button(chart, get_place(chart, 2), true, false, MouseButton::RIGHT);
	CHECK(heard_series->get_values() == PackedFloat64Array({ 5, 8, 9, 18, 22, 14, 30 }));
	CHECK(heard_series->get_x_values() == PackedFloat64Array({ 1, 2, 4, 5, 6, 7, 8 }));
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	CHECK(values_at_start == waves);
	check_heard({ "started", "edited", "selected -1", "ended true" });
	send_button(chart, get_place(chart, 2), true, false, MouseButton::RIGHT);
	check_heard({ "started", "edited", "ended true" });
	send_button(chart, chart->chart_to_local(4.5, 35), true, false, MouseButton::RIGHT);
	chart->set_values_only(true);
	send_button(chart, get_place(chart, 2), true, false, MouseButton::RIGHT);
	CHECK(heard_series->get_point_count() == 6);
	check_heard({});
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-18: a finger") {
	Kind *chart = create();
	const Point2 start = get_place(chart, 4);
	const Point2 free_place = chart->chart_to_local(4.5, 35);
	const auto tap = [&](const Point2 &p_place, bool p_double = false) {
		chart->gui_input(create_touch(p_place, true, p_double));
		chart->gui_input(create_touch(p_place, false));
	};
	tap(start);
	check_heard({ "selected 4" });
	tap(free_place);
	check_heard({ "selected -1" });
	tap(free_place); // The platform has not reported a double tap, but it was one.
	CHECK(heard_series->get_point_count() == 9);
	check_heard({ "started", "edited", "selected 4", "ended true" });
	chart->remove_selected_point();
	heard.clear();
	tap(free_place, true);
	CHECK(heard_series->get_point_count() == 9);
	chart->remove_selected_point();
	CHECK(heard_series->get_values() == waves);
	heard.clear();

	chart->gui_input(create_touch(start, true));
	chart->gui_input(create_swipe(start + Vector2(0, -5)));
	CHECK_FALSE(chart->is_moving());
	chart->gui_input(create_swipe(start + Vector2(0, -500)));
	CHECK(get_value(4) == 40);
	chart->gui_input(create_touch(free_place, true, true, 1));
	CHECK_MESSAGE(heard_series->get_point_count() == 8, "A second finger does nothing.");
	chart->gui_input(create_touch(start, false));
	check_heard({ "selected 4", "started", "edited", "ended true" });

	// The system takes the finger away, such as for a call.
	chart->gui_input(create_touch(get_place(chart, 4), true));
	chart->gui_input(create_swipe(get_place(chart, 4) + Vector2(0, 50)));
	const Ref<InputEventScreenTouch> canceled = create_touch(start, false);
	canceled->set_canceled(true);
	chart->gui_input(canceled);
	CHECK(get_value(4) == 40);
	check_heard({ "started", "edited", "edited", "ended false" });

	// The mouse that the finger imitates.
	send_button(chart, get_place(chart, 1), true, false, MouseButton::LEFT, InputEvent::DEVICE_ID_EMULATION);
	CHECK(chart->get_selected_point() == 4);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-18: swiping beside a point scrolls the page") {
	Window *root = SceneTree::get_singleton()->get_root();
	ScrollContainer *page = memnew(ScrollContainer);
	root->add_child(page);
	page->set_size(Size2(400, 150));
	Kind *chart = create();
	chart->set_custom_minimum_size(Size2(360, 400));
	chart->reparent(page, false);
	MessageQueue::get_singleton()->flush();

	const auto swipe = [&](const Point2 &p_start) {
		const Point2 start = chart->get_global_transform().xform(p_start);
		root->push_input(create_touch(start, true));
		for (int i = 1; i <= 5; i++) {
			root->push_input(create_swipe(start + Vector2(0, -10 * i), Vector2(0, -10)));
		}
		root->push_input(create_touch(start + Vector2(0, -50), false));
		MessageQueue::get_singleton()->flush();
	};
	swipe(get_place(chart, 7));
	CHECK(page->get_v_scroll() == 0);
	CHECK(get_value(7) > 30);
	CHECK(chart->get_selected_point() == 7);
	heard.clear();
	const PackedFloat64Array values = heard_series->get_values();
	swipe(chart->chart_to_local(3, 36));
	CHECK(page->get_v_scroll() > 0);
	CHECK(heard_series->get_values() == values);
	CHECK_MESSAGE(chart->get_selected_point() == 7, "A swipe is no tap.");
	check_heard({});
	remove(chart);
	memdelete(page);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-18: keys") {
	for (int corner = 0; corner < 4; corner++) {
		Kind *chart = create();
		chart->set_coordinate_anchor(Corner(corner));
		const bool from_right = corner == CORNER_TOP_RIGHT || corner == CORNER_BOTTOM_RIGHT;
		const bool from_top = corner == CORNER_TOP_LEFT || corner == CORNER_TOP_RIGHT;

		// Left and right choose.
		send_key(chart, Key::ENTER);
		check_heard({});
		send_key(chart, Key::RIGHT);
		CHECK_MESSAGE(chart->get_selected_point() == (from_right ? 7 : 0), "The first one from the left.");
		send_key(chart, Key::RIGHT, true);
		CHECK(chart->get_selected_point() == (from_right ? 6 : 1));
		send_key(chart, Key::LEFT);
		send_key(chart, Key::LEFT);
		CHECK_MESSAGE(chart->get_selected_point() == (from_right ? 7 : 0), "It stops at the end.");
		send_key(chart, Key::UP);
		CHECK(heard_series->get_values() == waves);
		chart->select_point(4);
		heard.clear();

		// Enter, arrows, Enter. The arrows move it where they point.
		send_key(chart, Key::ENTER);
		CHECK(chart->is_moving());
		check_heard({});
		const Point2 before = get_place(chart, 4);
		send_key(chart, Key::UP);
		CHECK(get_place(chart, 4).y < before.y);
		CHECK_MESSAGE(get_value(4) == doctest::Approx(from_top ? 17.2 : 18.8), "A fiftieth of the range.");
		check_heard({ "started", "edited" });
		send_key(chart, Key::RIGHT);
		CHECK(get_place(chart, 4).x > before.x);
		CHECK(heard_series->get_point_x(4) == doctest::Approx(from_right ? 4.86 : 5.14));
		send_key(chart, Key::ENTER);
		CHECK_FALSE(chart->is_moving());
		CHECK(chart->get_selected_point() == 4);
		check_heard({ "edited", "ended true" });

		// Escape puts it back.
		const PackedFloat64Array values = heard_series->get_values();
		send_key(chart, Key::ENTER);
		send_key(chart, Key::DOWN);
		send_key(chart, Key::ESCAPE);
		CHECK(heard_series->get_values() == values);
		check_heard({ "started", "edited", "edited", "ended false" });

		// A move without a step is none.
		send_key(chart, Key::ENTER);
		send_key(chart, Key::ENTER);
		check_heard({});
		remove(chart);
	}

	// Steps, also from a value between two of them.
	Kind *chart = create({ 5, 7.6, 40 }, { 1, 2, 3 });
	chart->set_value_snap(1);
	chart->set_x_snap(0.4);
	chart->select_point(1);
	send_key(chart, Key::ENTER);
	send_key(chart, Key::UP);
	CHECK(get_value(1) == 8);
	send_key(chart, Key::DOWN, true);
	CHECK(get_value(1) == 7);
	send_key(chart, Key::RIGHT);
	CHECK(heard_series->get_point_x(1) == doctest::Approx(2.4));
	send_key(chart, Key::RIGHT);
	send_key(chart, Key::RIGHT);
	CHECK_MESSAGE(heard_series->get_point_x(1) == 3, "The neighbor.");
	chart->set_values_only(true);
	send_key(chart, Key::LEFT);
	CHECK(heard_series->get_point_x(1) == 3);
	send_key(chart, Key::ENTER);

	// Insert and Delete.
	chart->set_values_only(false);
	chart->set_x_snap(0);
	heard_series->set_x_values({ 1, 2, 3 });
	heard_series->set_values({ 5, 7, 40 });
	chart->select_point(0);
	heard.clear();
	send_key(chart, Key::INSERT);
	CHECK(heard_series->get_values() == PackedFloat64Array({ 5, 6, 7, 40 }));
	check_heard({ "started", "edited", "selected 1", "ended true" });
	send_key(chart, Key::KEY_DELETE);
	CHECK(heard_series->get_values() == PackedFloat64Array({ 5, 7, 40 }));
	check_heard({ "started", "edited", "selected -1", "ended true" });
	send_key(chart, Key::KEY_DELETE);
	check_heard({});
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-18: leaving with keys, and a gamepad") {
	Kind *chart = create();
	Control *menu = memnew(Control); // The focus only moves between controls of the same menu.
	SceneTree::get_singleton()->get_root()->add_child(menu);
	chart->reparent(menu);
	Button *below = memnew(Button);
	menu->add_child(below);
	below->set_position(Point2(0, 300));
	below->set_size(Size2(360, 40));
	chart->grab_focus();
	SEND_GUI_ACTION("ui_right");
	CHECK(chart->get_selected_point() == 0);
	CHECK(chart->has_focus());
	SEND_GUI_ACTION("ui_down");
	CHECK_MESSAGE(below->has_focus(), "Down leaves the chart.");
	chart->grab_focus();
	SEND_GUI_ACTION("ui_accept");
	SEND_GUI_ACTION("ui_down");
	CHECK_MESSAGE(chart->has_focus(), "Down moves the point.");
	CHECK(get_value(0) == doctest::Approx(4.2));
	heard.clear();
	below->grab_focus();
	CHECK_FALSE(chart->is_moving());
	check_heard({ "ended true" });

	for (const Key key : { Key::RIGHT, Key::DOWN, Key::ENTER }) {
		SEND_GUI_KEY_UP_EVENT(key);
	}

	// A game gives A and B to these actions in its input map. The directions are there in every game, but the input map of a test has only keys.
	InputMap::get_singleton()->action_add_event("ui_accept", InputEventJoypadButton::create_reference(JoyButton::A));
	InputMap::get_singleton()->action_add_event("ui_cancel", InputEventJoypadButton::create_reference(JoyButton::B));
	InputMap::get_singleton()->action_add_event("ui_right", InputEventJoypadButton::create_reference(JoyButton::DPAD_RIGHT));
	InputMap::get_singleton()->action_add_event("ui_up", InputEventJoypadButton::create_reference(JoyButton::DPAD_UP));
	const auto send = [&](JoyButton p_button) {
		for (const bool pressed : { true, false }) {
			const Ref<InputEventJoypadButton> event = InputEventJoypadButton::create_reference(p_button);
			event->set_device(0);
			event->set_pressed(pressed);
			_SEND_DISPLAYSERVER_EVENT(event);
			MessageQueue::get_singleton()->flush();
		}
	};
	chart->grab_focus();
	chart->select_point(3);
	heard.clear();
	send(JoyButton::DPAD_RIGHT);
	CHECK(chart->get_selected_point() == 4);
	send(JoyButton::A);
	CHECK(chart->is_moving());
	send(JoyButton::DPAD_UP);
	CHECK(get_value(4) == doctest::Approx(18.8));
	send(JoyButton::B);
	CHECK(get_value(4) == 18);
	check_heard({ "selected 4", "started", "edited", "edited", "ended false" });
	send(JoyButton::A);
	send(JoyButton::DPAD_UP);
	send(JoyButton::A);
	check_heard({ "started", "edited", "ended true" });
	remove(chart);
	memdelete(menu);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17, REQ-21: the methods for buttons") {
	Kind *chart = create();
	chart->add_point_after_selected();
	chart->remove_selected_point();
	check_heard({});
	chart->select_point(4);
	check_heard({});
	chart->add_point_after_selected();
	CHECK(heard_series->get_point_x(5) == 5.5);
	CHECK_MESSAGE(get_value(5) == 20, "On the line.");
	CHECK(chart->get_selected_point() == 5);
	check_heard({ "started", "edited", "selected 5", "ended true" });
	chart->remove_selected_point();
	CHECK(heard_series->get_values() == waves);
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	check_heard({ "started", "edited", "selected -1", "ended true" });

	// After the last point: halfway back, or to the end of the axis.
	chart->select_point(7);
	chart->add_point_after_selected();
	CHECK(heard_series->get_point_x(7) == 7.5);
	CHECK(get_value(7) == 22);
	chart->remove_selected_point();
	chart->get_x_axis()->set_auto_max(false);
	chart->get_x_axis()->set_max_value(10);
	chart->select_point(7);
	chart->add_point_after_selected();
	CHECK(heard_series->get_point_x(8) == 9);
	CHECK(get_value(8) == 30);
	chart->remove_selected_point();

	// Beside a gap there is no line: the value of the point.
	heard_series->set_point(5, 6, Math::NaN);
	chart->select_point(4);
	chart->add_point_after_selected();
	CHECK(get_value(5) == 18);
	chart->remove_selected_point();
	heard_series->set_point(5, 6, 22);

	// The player may not, or there is no free step.
	heard.clear();
	chart->select_point(4);
	chart->set_x_snap(1);
	chart->add_point_after_selected();
	chart->set_x_snap(0);
	heard_series->set_max_point_count(8);
	chart->add_point_after_selected();
	heard_series->set_max_point_count(0);
	chart->set_values_only(true);
	chart->add_point_after_selected();
	chart->remove_selected_point();
	chart->set_values_only(false);
	chart->set_editable(false);
	chart->add_point_after_selected();
	chart->remove_selected_point();
	CHECK(heard_series->get_values() == waves);
	check_heard({});
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-21: a script is silent and ends a move") {
	Kind *chart = create();
	const Ref<ChartSeries> other = ChartTestKind::create_series("Other", { 1, 2, 3 });
	chart->add_series(other);
	chart->select_point(4);
	heard_series->set_point(4, 5, 20);
	CHECK(chart->get_selected_point() == 4);
	heard_series->set_values({ 5, 8 });
	CHECK_MESSAGE(chart->get_selected_point() == LineChartEdit::NO_POINT, "The point is gone.");
	heard_series->set_values(waves);
	check_heard({});

	const Point2 start = get_place(chart, 4);
	send_button(chart, start, true);
	send_motion(chart, start + Vector2(0, -20));
	heard.clear();
	other->add_value(4);
	CHECK_MESSAGE(chart->is_moving(), "Another series.");
	heard_series->add_point(9, 9);
	CHECK_FALSE(chart->is_moving());
	CHECK_MESSAGE(heard_series->get_point_count() == 9, "The new points stay.");
	check_heard({ "ended true" });
	const PackedFloat64Array values = heard_series->get_values();
	send_motion(chart, start + Vector2(0, -40));
	send_button(chart, start, false);
	CHECK(heard_series->get_values() == values);
	check_heard({});

	// Gaps are the same before and after.
	heard_series->set_values({ 5, Math::NaN, 12 });
	chart->select_point(2);
	send_key(chart, Key::ENTER);
	send_key(chart, Key::UP);
	send_key(chart, Key::UP);
	CHECK(chart->is_moving());
	send_key(chart, Key::ESCAPE);
	check_heard({ "started", "edited", "edited", "edited", "ended false" });
	send_key(chart, Key::ENTER);
	send_key(chart, Key::UP);
	heard.clear();
	chart->set_edited_series(1);
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	check_heard({ "ended true" });
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-21: a script turns the selected point into a gap by its x") {
	Kind *chart = create({ 1, 2, 3 }, { 1, 2, 3 });
	chart->select_point(1);
	heard_series->set_x_values({ 1, Math::NaN, 3 });
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] REQ-17: read-only") {
	Kind *chart = create();
	chart->grab_focus();
	send_key(chart, Key::RIGHT);
	send_key(chart, Key::ENTER);
	send_key(chart, Key::UP);
	heard.clear();
	chart->set_editable(false);
	check_heard({ "ended true" });
	CHECK_FALSE(chart->has_focus());
	CHECK(chart->get_focus_mode() == Control::FOCUS_NONE);
	CHECK(chart->get_drawn_color(0).a == doctest::Approx(0.45));
	const PackedFloat64Array values = heard_series->get_values();
	click(chart, get_place(chart, 4));
	send_button(chart, get_place(chart, 4), true, false, MouseButton::RIGHT);
	send_button(chart, chart->chart_to_local(4.5, 35), true, true);
	send_key(chart, Key::KEY_DELETE);
	CHECK(heard_series->get_values() == values);
	check_heard({});
	heard_series->set_point(4, 5, 3);
	CHECK_MESSAGE(get_value(4) == 3, "A script still can.");
	chart->set_editable(true);
	CHECK(chart->get_focus_mode() == Control::FOCUS_ALL);
	CHECK(chart->get_drawn_color(0).a == 1);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] Markers, warnings and wrong input") {
	Kind *chart = create();
	CHECK(chart->get_drawn_marker(0) == ChartSeries::MARKER_CIRCLE);
	heard_series->set_marker(ChartSeries::MARKER_NONE);
	CHECK(chart->get_drawn_marker(0) == ChartSeries::MARKER_CIRCLE);
	CHECK(chart->get_shape().markers.size() == 8);
	heard_series->set_marker(ChartSeries::MARKER_SQUARE);
	CHECK(chart->get_drawn_marker(0) == ChartSeries::MARKER_SQUARE);
	const Ref<ChartSeries> other = ChartTestKind::create_series("Other", { 1, 2 });
	other->set_marker(ChartSeries::MARKER_NONE);
	chart->add_series(other);
	CHECK(chart->get_drawn_marker(1) == ChartSeries::MARKER_NONE);
	heard_series->set_x_values({ 1, 1.01, 1.02, 1.03, 5, 6, 7, 8 });
	CHECK_MESSAGE(chart->get_shape().markers.size() == 8, "Also where they are close.");
	CHECK(chart->get_configuration_warnings().is_empty());

	chart->remove_series(other);
	chart->set_edited_series(2);
	CHECK(chart->get_configuration_warnings().has("edited_series is 2, but the chart has 1 series."));
	click(chart, get_place(chart, 4));
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	chart->set_edited_series(0);
	chart->select_point(4);
	Ref<Curve> curve;
	curve.instantiate();
	heard_series->set_curve(curve);
	CHECK(chart->get_configuration_warnings().has("The player cannot edit a series that shows a Curve."));
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	heard_series->set_curve(Ref<Curve>());

	heard_series->set_point(1, 2, Math::NaN);
	chart->select_point(4);
	ERR_PRINT_OFF;
	chart->select_point(8);
	chart->select_point(-2);
	chart->select_point(1);
	chart->set_edited_series(-1);
	for (const double wrong : { -1.0, double(Math::NaN), double(Math::INF) }) {
		chart->set_x_snap(wrong);
		chart->set_value_snap(wrong);
	}
	ERR_PRINT_ON;
	CHECK(chart->get_selected_point() == 4);
	CHECK(chart->get_edited_series() == 0);
	CHECK(chart->get_x_snap() == 0);
	CHECK(chart->get_value_snap() == 0);
	chart->select_point(LineChartEdit::NO_POINT);
	CHECK(chart->get_selected_point() == LineChartEdit::NO_POINT);
	remove(chart);
}

TEST_CASE("[SceneTree][Chart][LineChartEdit] Every state of the MOCKUP is drawn without an error") {
	ErrorDetector errors;
	for (const Size2 &size : { Size2(360, 210), Size2(900, 500), Size2(60, 40), Size2(0, 0) }) {
		for (int corner = 0; corner < 4; corner++) {
			Kind *chart = create(waves, wave_places, size);
			chart->set_coordinate_anchor(Corner(corner));
			const auto draw = [&]() {
				chart->queue_redraw();
				MessageQueue::get_singleton()->flush();
				CHECK_FALSE(errors.has_error);
			};
			draw(); // 1.
			chart->grab_focus();
			for (const int point : { 0, 4, 7 }) {
				chart->select_point(point); // 2, 5.
				draw();
				send_key(chart, Key::ENTER); // 3, at both ends of the chart.
				send_key(chart, Key::UP);
				draw();
				send_key(chart, Key::ENTER);
			}
			chart->gui_input(create_touch(get_place(chart, 4), true)); // Touch 2.
			draw();
			chart->gui_input(create_touch(get_place(chart, 4), false));
			chart->set_editable(false); // 6.
			draw();
			remove(chart);
		}
	}
}

} // namespace TestLineChartEdit

#endif // ADVANCED_GUI_DISABLED
