/**************************************************************************/
/*  test_paint_canvas.cpp                                                 */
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

TEST_FORCE_LINK(test_paint_canvas)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/math/math_defs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/gui/paint_canvas.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/paint_step.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"

namespace TestPaintCanvas {

// A canvas of 200 x 200 pixels without margins. A picture of 100 x 100 pixels has the zoom 2 in it.
static PaintCanvas *_make_canvas(const Ref<PaintPicture> &p_picture) {
	PaintCanvas *canvas = memnew(PaintCanvas);
	Ref<StyleBoxFlat> panel;
	panel.instantiate();
	panel->set_content_margin_all(0);
	canvas->add_theme_style_override("panel", panel);
	SceneTree::get_singleton()->get_root()->add_child(canvas);
	canvas->set_position(Point2());
	canvas->set_size(Size2(200, 200));
	canvas->set_picture(p_picture);
	return canvas;
}

static Array _make_emissions(int p_count) {
	Array result;
	for (int i = 0; i < p_count; i++) {
		result.push_back(Array());
	}
	return result;
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-18: a new canvas has the values of the class page") {
	PaintCanvas *canvas = memnew(PaintCanvas);
	CHECK(canvas->get_picture().is_null());
	CHECK(canvas->get_tool() == PaintCanvas::TOOL_BRUSH);
	CHECK(canvas->get_color() == Color(0, 0, 0, 1));
	CHECK(canvas->get_active_layer() == 0);
	CHECK(canvas->get_fill_tolerance() == 0.0f);
	CHECK(canvas->get_zoom() == 1.0f);
	CHECK_FALSE(canvas->are_shapes_filled());
	CHECK(canvas->is_editable());
	REQUIRE(canvas->get_brush().is_valid());
	CHECK(canvas->get_brush()->get_size() == 8);

	PaintCanvas *other_canvas = memnew(PaintCanvas);
	CHECK_MESSAGE(canvas->get_brush() != other_canvas->get_brush(), "Each canvas starts with its own brush.");
	memdelete(other_canvas);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-16: every new setting emits settings_changed once") {
	PaintCanvas *canvas = _make_canvas(PaintPicture::create(Vector2i(100, 100)));
	canvas->get_picture()->add_layer();
	SIGNAL_WATCH(canvas, SNAME("settings_changed"));

	canvas->set_tool(PaintCanvas::TOOL_FILL);
	SIGNAL_CHECK(SNAME("settings_changed"), _make_emissions(1));
	canvas->set_tool(PaintCanvas::TOOL_FILL);
	SIGNAL_CHECK_FALSE(SNAME("settings_changed"));
	canvas->set_color(Color(1, 0, 0));
	canvas->set_active_layer(1);
	canvas->set_fill_tolerance(0.2);
	canvas->set_shapes_filled(true);
	canvas->set_editable(false);
	canvas->set_zoom(3);
	SIGNAL_CHECK(SNAME("settings_changed"), _make_emissions(6));
	canvas->get_brush()->set_size(20);
	SIGNAL_CHECK(SNAME("settings_changed"), _make_emissions(1));

	const Ref<PaintBrush> old_brush = canvas->get_brush();
	canvas->set_brush(Ref<PaintBrush>());
	SIGNAL_CHECK(SNAME("settings_changed"), _make_emissions(1));
	CHECK(canvas->get_brush()->get_size() == 8);
	old_brush->set_size(30);
	SIGNAL_CHECK_FALSE(SNAME("settings_changed"));

	SIGNAL_UNWATCH(canvas, SNAME("settings_changed"));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-24: wrong input changes nothing") {
	PaintCanvas *canvas = _make_canvas(PaintPicture::create(Vector2i(100, 100)));
	const Ref<PaintPicture> picture = canvas->get_picture();
	ERR_PRINT_OFF;
	canvas->set_tool(PaintCanvas::Tool(7));
	canvas->set_tool(PaintCanvas::Tool(-1));
	canvas->set_active_layer(1);
	canvas->set_active_layer(-1);
	canvas->set_fill_tolerance(1.1);
	canvas->set_fill_tolerance(Math::NaN);
	canvas->set_zoom(Math::NaN);
	ERR_PRINT_ON;
	CHECK(canvas->get_tool() == PaintCanvas::TOOL_BRUSH);
	CHECK(canvas->get_active_layer() == 0);
	CHECK(canvas->get_fill_tolerance() == 0.0f);
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));

	Ref<PaintPicture> empty_picture;
	empty_picture.instantiate();
	ERR_PRINT_OFF;
	canvas->set_picture(empty_picture);
	ERR_PRINT_ON;
	CHECK_MESSAGE(canvas->get_picture().is_null(), "A picture without a layer counts as null.");
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-19: a new picture is shown as a whole, until the view changes") {
	PaintCanvas *canvas = _make_canvas(PaintPicture::create(Vector2i(100, 50)));
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));
	CHECK(canvas->get_picture_position(Vector2(0, 50)) == Vector2i(0, 0));
	CHECK(canvas->get_picture_position(Vector2(199, 149)) == Vector2i(99, 49));
	canvas->set_size(Size2(400, 400));
	CHECK(canvas->get_zoom() == doctest::Approx(4.0));

	canvas->set_zoom(1);
	CHECK_MESSAGE(canvas->get_picture_position(Vector2(200, 200)) == Vector2i(50, 25), "The middle stays.");
	canvas->set_size(Size2(200, 200));
	CHECK(canvas->get_zoom() == 1.0f);
	CHECK(canvas->get_picture_position(Vector2(100, 100)) == Vector2i(50, 25));
	canvas->show_whole_picture();
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));

	canvas->set_picture(PaintPicture::create(Vector2i(400, 400)));
	CHECK(canvas->get_zoom() == doctest::Approx(0.5));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-19: get_picture_position and the limits of the zoom") {
	PaintCanvas *canvas = _make_canvas(Ref<PaintPicture>());
	CHECK(canvas->get_picture_position(Vector2(10, 10)) == Vector2i(-1, -1));
	canvas->show_whole_picture(); // Nothing happens.
	CHECK(canvas->get_zoom() == 1.0f);

	canvas->set_picture(PaintPicture::create(Vector2i(100, 100)));
	CHECK(canvas->get_picture_position(Vector2(3.9, 0)) == Vector2i(1, 0));
	CHECK_MESSAGE(canvas->get_picture_position(Vector2(-1, 201)) == Vector2i(-1, 100), "Next to the picture is a pixel outside it.");
	canvas->set_zoom(1000);
	CHECK(canvas->get_zoom() == PaintCanvas::MAX_ZOOM);
	canvas->set_zoom(-1);
	CHECK(canvas->get_zoom() == PaintCanvas::MIN_ZOOM);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-19: a scene does not fix the zoom of a whole picture") {
	PaintCanvas *canvas = _make_canvas(PaintPicture::create(Vector2i(100, 100)));
	const auto is_zoom_stored = [canvas]() {
		List<PropertyInfo> properties;
		canvas->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (property.name == "zoom") {
				return (property.usage & PROPERTY_USAGE_STORAGE) != 0;
			}
		}
		return false;
	};
	CHECK_FALSE(is_zoom_stored());
	canvas->set_zoom(3);
	CHECK(is_zoom_stored());
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-13: the active layer goes to the nearest one left") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(10, 10));
	picture->add_layer();
	picture->add_layer();
	PaintCanvas *canvas = _make_canvas(picture);
	canvas->set_active_layer(2);
	SIGNAL_WATCH(canvas, SNAME("settings_changed"));
	picture->remove_layer(0);
	CHECK(canvas->get_active_layer() == 1);
	SIGNAL_CHECK(SNAME("settings_changed"), _make_emissions(1));
	picture->merge_all_layers();
	CHECK(canvas->get_active_layer() == 0);
	SIGNAL_UNWATCH(canvas, SNAME("settings_changed"));

	picture->add_layer();
	canvas->set_active_layer(1);
	canvas->set_picture(Ref<PaintPicture>());
	CHECK(canvas->get_active_layer() == 0);
	memdelete(canvas);
}

// Collects the steps, because a SignalWatcher cannot compare objects.
static Vector<Ref<PaintStep>> received_steps;

static void _receive_step(const Ref<PaintStep> &p_step) {
	received_steps.push_back(p_step);
}

// Or the last steps would outlive the engine.
static void _forget_steps() {
	received_steps.clear();
}

// The middle of a pixel of a picture of 100 x 100 pixels in the canvas of _make_canvas().
static Point2 _at(int p_x, int p_y) {
	return Point2(p_x * 2 + 1, p_y * 2 + 1);
}

static void _press(const Point2 &p_position, Key p_modifiers = Key::NONE) {
	SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::NONE, p_modifiers);
	SEND_GUI_MOUSE_BUTTON_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::LEFT, p_modifiers);
}

static void _move(const Point2 &p_position, Key p_modifiers = Key::NONE) {
	SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::LEFT, p_modifiers);
}

static void _release(const Point2 &p_position, Key p_modifiers = Key::NONE) {
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::NONE, p_modifiers);
}

static void _drag(const Point2 &p_from, const Point2 &p_to, Key p_modifiers = Key::NONE) {
	_press(p_from, p_modifiers);
	_move((p_from + p_to) * 0.5, p_modifiers);
	_move(p_to, p_modifiers);
	_release(p_to, p_modifiers);
}

// Red on white with a brush of one pixel, ready to paint.
static PaintCanvas *_make_painting_canvas() {
	PaintCanvas *canvas = _make_canvas(PaintPicture::create(Vector2i(100, 100), Color(1, 1, 1)));
	canvas->set_color(Color(1, 0, 0));
	canvas->get_brush()->set_size(1);
	canvas->connect(SNAME("step_finished"), callable_mp_static(&_receive_step));
	canvas->connect(SceneStringName(tree_exited), callable_mp_static(&_forget_steps));
	received_steps.clear();
	return canvas;
}

static Color _get_pixel(const PaintCanvas *p_canvas, int p_x, int p_y) {
	return p_canvas->get_picture()->get_image()->get_pixel(p_x, p_y);
}

static Vector<uint8_t> _get_pixels(const PaintCanvas *p_canvas) {
	return p_canvas->get_picture()->get_image()->get_data();
}

// Whether undo and redo of the only step give exactly the old and the new pixels.
static bool _is_step_complete(const PaintCanvas *p_canvas, const Vector<uint8_t> &p_old_pixels) {
	if (received_steps.size() != 1) {
		return false;
	}
	const Vector<uint8_t> new_pixels = _get_pixels(p_canvas);
	received_steps.write[0]->revert();
	const bool is_reverted = _get_pixels(p_canvas) == p_old_pixels;
	received_steps.write[0]->apply();
	return is_reverted && new_pixels != p_old_pixels && _get_pixels(p_canvas) == new_pixels;
}

static const Color WHITE = Color(1, 1, 1);
static const Color RED = Color(1, 0, 0);

TEST_CASE("[SceneTree][PaintCanvas] REQ-8, REQ-14: a brush stroke is visible while dragging and gives one step") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	_press(_at(10, 10));
	CHECK(_get_pixel(canvas, 10, 10) == RED);
	CHECK(canvas->is_painting());
	_move(_at(20, 10));
	CHECK(_get_pixel(canvas, 15, 10) == RED);
	CHECK_MESSAGE(received_steps.is_empty(), "Not finished yet.");
	_release(_at(20, 10));
	CHECK_FALSE(canvas->is_painting());
	REQUIRE(received_steps.size() == 1);
	CHECK(received_steps[0]->get_action_name() == "Brush Stroke");
	CHECK(_get_pixel(canvas, 21, 10) == WHITE);
	CHECK(_is_step_complete(canvas, old_pixels));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-8: a half transparent stroke stays one coat where it crosses itself") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->get_brush()->set_opacity(0.5);
	_press(_at(10, 10));
	_move(_at(20, 10));
	_move(_at(10, 10));
	_move(_at(30, 10));
	_release(_at(30, 10));
	CHECK(_get_pixel(canvas, 15, 10) == _get_pixel(canvas, 28, 10));
	CHECK(_get_pixel(canvas, 15, 10).g == doctest::Approx(0.5).epsilon(0.01));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-9: the eraser makes pixels transparent") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	canvas->set_tool(PaintCanvas::TOOL_ERASER);
	_drag(_at(10, 10), _at(20, 10));
	CHECK(_get_pixel(canvas, 15, 10).a == 0.0f);
	CHECK(_get_pixel(canvas, 15, 12) == WHITE);
	CHECK(_is_step_complete(canvas, old_pixels));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-10: line, rectangle and ellipse are drawn from corner to corner") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	SUBCASE("Line, the way of the pointer leaves nothing") {
		canvas->set_tool(PaintCanvas::TOOL_LINE);
		_press(_at(10, 10));
		_move(_at(10, 40));
		CHECK(_get_pixel(canvas, 10, 30) == RED);
		_move(_at(40, 10));
		_release(_at(40, 10));
		CHECK(_get_pixel(canvas, 10, 30) == WHITE);
		CHECK(_get_pixel(canvas, 30, 10) == RED);
	}
	SUBCASE("Rectangle as an outline") {
		canvas->set_tool(PaintCanvas::TOOL_RECTANGLE);
		_drag(_at(30, 40), _at(10, 20));
		CHECK(_get_pixel(canvas, 10, 20) == RED);
		CHECK(_get_pixel(canvas, 30, 40) == RED);
		CHECK(_get_pixel(canvas, 20, 30) == WHITE);
		CHECK(_get_pixel(canvas, 31, 41) == WHITE);
	}
	SUBCASE("Rectangle, filled") {
		canvas->set_tool(PaintCanvas::TOOL_RECTANGLE);
		canvas->set_shapes_filled(true);
		_drag(_at(10, 20), _at(30, 40));
		CHECK(_get_pixel(canvas, 10, 20) == RED);
		CHECK(_get_pixel(canvas, 20, 30) == RED);
		CHECK(_get_pixel(canvas, 31, 40) == WHITE);
	}
	SUBCASE("Ellipse as an outline") {
		canvas->set_tool(PaintCanvas::TOOL_ELLIPSE);
		_drag(_at(10, 10), _at(30, 30));
		CHECK(_get_pixel(canvas, 10, 20) == RED);
		CHECK(_get_pixel(canvas, 20, 20) == WHITE);
		CHECK(_get_pixel(canvas, 10, 10) == WHITE);
	}
	SUBCASE("Ellipse, filled") {
		canvas->set_tool(PaintCanvas::TOOL_ELLIPSE);
		canvas->set_shapes_filled(true);
		_drag(_at(10, 10), _at(30, 30));
		CHECK(_get_pixel(canvas, 20, 20) == RED);
		CHECK(_get_pixel(canvas, 10, 10) == WHITE);
	}
	CHECK(_is_step_complete(canvas, old_pixels));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-10: Shift keeps shapes even and strokes straight") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Key shift = Key::NONE | KeyModifierMask::SHIFT;
	SUBCASE("Square") {
		canvas->set_tool(PaintCanvas::TOOL_RECTANGLE);
		_drag(_at(10, 10), _at(30, 15), shift);
		CHECK(_get_pixel(canvas, 30, 30) == RED);
		CHECK(_get_pixel(canvas, 20, 15) == WHITE);
	}
	SUBCASE("Line in one of eight directions") {
		canvas->set_tool(PaintCanvas::TOOL_LINE);
		_drag(_at(10, 10), _at(30, 12), shift);
		CHECK(_get_pixel(canvas, 25, 10) == RED);
		CHECK(_get_pixel(canvas, 30, 12) == WHITE);
	}
	SUBCASE("Straight brush stroke") {
		_press(_at(10, 10), shift);
		_move(_at(10, 40), shift);
		_move(_at(40, 10), shift);
		_release(_at(40, 10), shift);
		CHECK(_get_pixel(canvas, 10, 40) == WHITE);
		CHECK(_get_pixel(canvas, 25, 10) == RED);
	}
	CHECK(received_steps.size() == 1);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-11, REQ-14: a click fills, a fill without a change is no step") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	canvas->set_tool(PaintCanvas::TOOL_FILL);
	_drag(_at(10, 10), _at(10, 10));
	CHECK(_get_pixel(canvas, 99, 99) == RED);
	CHECK(_is_step_complete(canvas, old_pixels));
	_drag(_at(10, 10), _at(10, 10));
	CHECK(received_steps.size() == 1);

	canvas->set_zoom(1); // Now there is room next to the picture.
	canvas->set_color(Color(0, 1, 0));
	_drag(Point2(5, 5), Point2(5, 5));
	CHECK(received_steps.size() == 1);
	CHECK(_get_pixel(canvas, 10, 10) == RED);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-12: pick color takes the visible color, a transparent pixel changes nothing") {
	PaintCanvas *canvas = _make_painting_canvas();
	Ref<PaintLayer> layer = canvas->get_picture()->get_layer(0);
	layer->fill_rectangle(Rect2i(20, 20, 5, 5), Color(0, 0, 1));
	Ref<PaintBrush> eraser;
	eraser.instantiate();
	PackedVector2Array points;
	points.push_back(Vector2(50, 50));
	layer->erase_stroke(points, eraser);

	canvas->set_tool(PaintCanvas::TOOL_PICK_COLOR);
	_drag(_at(50, 50), _at(50, 50));
	CHECK(canvas->get_color() == RED);
	_drag(_at(22, 22), _at(22, 22));
	CHECK(canvas->get_color() == Color(0, 0, 1));
	CHECK(received_steps.is_empty());
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-20: a cancelled stroke leaves nothing") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Ref<PaintPicture> picture = canvas->get_picture();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	SUBCASE("Brush") {
		canvas->set_tool(PaintCanvas::TOOL_BRUSH);
	}
	SUBCASE("Ellipse") {
		canvas->set_tool(PaintCanvas::TOOL_ELLIPSE);
	}
	const auto begin = [&]() {
		_press(_at(10, 10));
		_move(_at(40, 30));
		CHECK(picture->get_image()->get_data() != old_pixels);
	};
	begin();
	canvas->cancel_stroke();
	CHECK(picture->get_image()->get_data() == old_pixels);
	_release(_at(40, 30));
	canvas->cancel_stroke(); // Nothing happens.

	begin();
	SEND_GUI_ACTION("ui_cancel");
	CHECK(picture->get_image()->get_data() == old_pixels);
	_release(_at(40, 30));

	begin();
	canvas->set_editable(false);
	CHECK(picture->get_image()->get_data() == old_pixels);
	_release(_at(40, 30));
	canvas->set_editable(true);

	begin();
	canvas->hide();
	CHECK(picture->get_image()->get_data() == old_pixels);
	canvas->show();
	_release(_at(40, 30));

	begin();
	canvas->set_picture(PaintPicture::create(Vector2i(10, 10)));
	CHECK(picture->get_image()->get_data() == old_pixels);
	_release(_at(40, 30));
	CHECK(received_steps.is_empty());
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-18: a read-only canvas ignores the player, not a script") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	canvas->set_editable(false);
	_drag(_at(10, 10), _at(20, 20));
	CHECK(_get_pixels(canvas) == old_pixels);
	canvas->get_picture()->get_layer(0)->fill_rectangle(Rect2i(0, 0, 5, 5), RED);
	CHECK(_get_pixel(canvas, 2, 2) == RED);
	CHECK_MESSAGE(received_steps.is_empty(), "A script gives no step.");
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-13: a hidden layer is not painted on") {
	PaintCanvas *canvas = _make_painting_canvas();
	Ref<PaintLayer> layer = canvas->get_picture()->add_layer();
	canvas->set_active_layer(1);
	layer->set_visible(false);
	const Vector<uint8_t> old_pixels = layer->get_image()->get_data();
	_drag(_at(10, 10), _at(20, 20));
	CHECK(layer->get_image()->get_data() == old_pixels);
	CHECK(received_steps.is_empty());

	layer->set_visible(true);
	_press(_at(10, 10));
	CHECK(layer->get_image()->get_data() != old_pixels);
	canvas->get_picture()->remove_layer(1);
	CHECK_MESSAGE(layer->get_image()->get_data() == old_pixels, "A layer that disappears cancels the stroke.");
	_release(_at(10, 10));
	CHECK(received_steps.is_empty());
	memdelete(canvas);
}

static void _touch(int p_index, const Point2 &p_position, bool p_pressed) {
	Ref<InputEventScreenTouch> event;
	event.instantiate();
	event->set_index(p_index);
	event->set_position(p_position);
	event->set_pressed(p_pressed);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void _drag_finger(int p_index, const Point2 &p_position) {
	Ref<InputEventScreenDrag> event;
	event.instantiate();
	event->set_index(p_index);
	event->set_position(p_position);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void _send_joy_button(JoyButton p_button, bool p_pressed) {
	Ref<InputEventJoypadButton> event;
	event.instantiate();
	event->set_button_index(p_button);
	event->set_pressed(p_pressed);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void _send_stick(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> event;
	event.instantiate();
	event->set_axis(p_axis);
	event->set_axis_value(p_value);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-18, REQ-19: the wheel zooms at the pointer, also when read-only") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->set_editable(false);
	const Point2 position = _at(30, 40);
	SEND_GUI_MOUSE_MOTION_EVENT(position, MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_EVENT(position, MouseButton::WHEEL_UP, MouseButtonMask::NONE, Key::NONE);
	CHECK(canvas->get_zoom() == doctest::Approx(2.4));
	CHECK(canvas->get_picture_position(position) == Vector2i(30, 40));
	SEND_GUI_MOUSE_BUTTON_EVENT(position, MouseButton::WHEEL_DOWN, MouseButtonMask::NONE, Key::NONE);
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-19: the middle button and Space with a drag move the picture") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	Ref<InputEventMouseMotion> motion;
	motion.instantiate();
	motion->set_position(Point2(70, 60));
	motion->set_relative(Vector2(20, 10));
	SEND_GUI_MOUSE_MOTION_EVENT(Point2(50, 50), MouseButtonMask::NONE, Key::NONE);
	SUBCASE("Middle button") {
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2(50, 50), MouseButton::MIDDLE, MouseButtonMask::MIDDLE, Key::NONE);
		motion->set_button_mask(MouseButtonMask::MIDDLE);
		_SEND_DISPLAYSERVER_EVENT(motion);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(70, 60), MouseButton::MIDDLE, MouseButtonMask::NONE, Key::NONE);
	}
	SUBCASE("Space") {
		canvas->grab_focus();
		SEND_GUI_KEY_EVENT(Key::SPACE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		motion->set_button_mask(MouseButtonMask::LEFT);
		_SEND_DISPLAYSERVER_EVENT(motion);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2(70, 60), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_KEY_UP_EVENT(Key::SPACE);
	}
	CHECK(canvas->get_picture_position(Point2(20, 10)) == Vector2i(0, 0));
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));
	CHECK(_get_pixels(canvas) == old_pixels);
	CHECK(received_steps.is_empty());
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-20: one finger paints, a second one takes the stroke back and zooms") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	_touch(0, _at(10, 10), true);
	_drag_finger(0, _at(20, 10));
	_touch(0, _at(20, 10), false);
	CHECK(_get_pixel(canvas, 15, 10) == RED);
	CHECK(_is_step_complete(canvas, old_pixels));

	const Vector<uint8_t> painted_pixels = _get_pixels(canvas);
	received_steps.clear();
	_touch(0, Point2(80, 100), true);
	_drag_finger(0, Point2(90, 100));
	_touch(1, Point2(110, 100), true);
	CHECK_MESSAGE(_get_pixels(canvas) == painted_pixels, "No dot stays.");
	_drag_finger(0, Point2(80, 100));
	_drag_finger(1, Point2(120, 100));
	CHECK(canvas->get_zoom() == doctest::Approx(4.0));
	CHECK(canvas->get_picture_position(Point2(102, 102)) == Vector2i(50, 50));

	_drag_finger(0, Point2(100, 100));
	_drag_finger(1, Point2(140, 100));
	CHECK(canvas->get_picture_position(Point2(122, 102)) == Vector2i(50, 50));
	_touch(1, Point2(140, 100), false);
	_drag_finger(0, Point2(10, 10));
	_touch(0, Point2(10, 10), false);
	CHECK_MESSAGE(_get_pixels(canvas) == painted_pixels, "The last finger does not paint either.");
	CHECK(received_steps.is_empty());

	_touch(0, Point2(100, 100), true);
	_touch(0, Point2(100, 100), false);
	CHECK_MESSAGE(received_steps.size() == 1, "The next touch paints again.");
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-20: a fill waits until the finger is lifted") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->set_tool(PaintCanvas::TOOL_FILL);
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	_touch(0, _at(10, 10), true);
	CHECK(_get_pixels(canvas) == old_pixels);
	_touch(1, _at(50, 50), true);
	_touch(0, _at(10, 10), false);
	_touch(1, _at(50, 50), false);
	CHECK_MESSAGE(_get_pixels(canvas) == old_pixels, "Two fingers do not fill.");
	_touch(0, _at(10, 10), true);
	_touch(0, _at(10, 10), false);
	CHECK(_is_step_complete(canvas, old_pixels));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-21: arrow keys move the crosshair, Enter paints") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	canvas->grab_focus();
	SEND_GUI_KEY_EVENT(Key::ENTER);
	CHECK_MESSAGE(_get_pixel(canvas, 50, 50) == RED, "The crosshair begins in the middle.");
	for (int i = 0; i < 3; i++) {
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		SEND_GUI_KEY_UP_EVENT(Key::RIGHT);
	}
	SEND_GUI_KEY_EVENT(Key::UP);
	SEND_GUI_KEY_UP_EVENT(Key::UP);
	CHECK(received_steps.is_empty());
	SEND_GUI_KEY_UP_EVENT(Key::ENTER);
	CHECK(_get_pixel(canvas, 53, 50) == RED);
	CHECK(_get_pixel(canvas, 53, 49) == RED);
	CHECK(_get_pixel(canvas, 54, 50) == WHITE);
	CHECK(canvas->has_focus());
	CHECK(_is_step_complete(canvas, old_pixels));

	// Held, it goes on by itself.
	SEND_GUI_KEY_EVENT(Key::DOWN);
	SceneTree::get_singleton()->process(0.5);
	SEND_GUI_KEY_UP_EVENT(Key::DOWN);
	SEND_GUI_KEY_EVENT(Key::ENTER);
	SEND_GUI_KEY_UP_EVENT(Key::ENTER);
	REQUIRE(received_steps.size() == 2);
	received_steps.write[1]->revert();
	CHECK(_get_pixel(canvas, 53, 50) == RED);

	// Escape takes a stroke back.
	const Vector<uint8_t> painted_pixels = _get_pixels(canvas);
	SEND_GUI_KEY_EVENT(Key::ENTER);
	CHECK(canvas->is_painting());
	SEND_GUI_KEY_EVENT(Key::ESCAPE);
	SEND_GUI_KEY_UP_EVENT(Key::ENTER);
	CHECK(_get_pixels(canvas) == painted_pixels);
	CHECK(received_steps.size() == 2);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-21: the crosshair stays in the middle until it is moved") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->set_size(Size2()); // A new window gives the focus before its controls have their size.
	canvas->grab_focus();
	canvas->set_size(Size2(200, 200));
	SEND_GUI_KEY_EVENT(Key::RIGHT);
	SEND_GUI_KEY_UP_EVENT(Key::RIGHT);
	SEND_GUI_KEY_EVENT(Key::ENTER);
	SEND_GUI_KEY_UP_EVENT(Key::ENTER);
	CHECK_MESSAGE(_get_pixel(canvas, 51, 50) == RED, "One pixel to the right of the middle.");

	canvas->set_size(Size2(300, 300));
	SEND_GUI_KEY_EVENT(Key::DOWN);
	SEND_GUI_KEY_UP_EVENT(Key::DOWN);
	SEND_GUI_KEY_EVENT(Key::ENTER);
	SEND_GUI_KEY_UP_EVENT(Key::ENTER);
	CHECK_MESSAGE(_get_pixel(canvas, 51, 51) == RED, "Once moved, it stays at its pixel.");
	CHECK(_get_pixel(canvas, 50, 51) == WHITE);
	memdelete(canvas);
}

// Notes where it was drawn last.
class RecordingStyleBox : public StyleBoxFlat {
public:
	mutable Rect2 drawn_rect;

	virtual void draw(RID p_canvas_item, const Rect2 &p_rect) const override {
		drawn_rect = get_draw_rect(p_rect);
		StyleBoxFlat::draw(p_canvas_item, p_rect);
	}
};

TEST_CASE("[SceneTree][PaintCanvas] REQ-21: the frame of the focus is inside the canvas") {
	PaintCanvas *canvas = _make_painting_canvas();
	Ref<RecordingStyleBox> focus_style;
	focus_style.instantiate();
	focus_style->set_draw_center(false);
	focus_style->set_border_width_all(2);
	SUBCASE("A style that draws around its rectangle, as in the default theme") {
		focus_style->set_expand_margin_all(2);
	}
	SUBCASE("A style that draws inside") {
	}
	canvas->add_theme_style_override("focus", focus_style);
	canvas->grab_focus();
	canvas->queue_redraw();
	MessageQueue::get_singleton()->flush();
	CHECK(focus_style->drawn_rect == Rect2(0, 0, 200, 200));
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-19, REQ-21: Ctrl and arrows move the view, plus and minus zoom") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->grab_focus();
	const Vector2i old_position = canvas->get_picture_position(Point2(100, 100));
	SEND_GUI_KEY_EVENT(Key::RIGHT | KeyModifierMask::CTRL);
	SEND_GUI_KEY_UP_EVENT(Key::RIGHT | KeyModifierMask::CTRL);
	CHECK(canvas->get_picture_position(Point2(100, 100)) == old_position + Vector2i(8, 0));
	SEND_GUI_KEY_EVENT(Key::KP_ADD);
	CHECK(canvas->get_zoom() == doctest::Approx(2.4));
	SEND_GUI_KEY_EVENT(Key::KP_SUBTRACT);
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));
	CHECK(received_steps.is_empty());
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-21: a gamepad paints, cancels, zooms and leaves the canvas") {
	Control *button = memnew(Control);
	button->set_focus_mode(Control::FOCUS_ALL);
	button->set_size(Size2(10, 10));
	SceneTree::get_singleton()->get_root()->add_child(button);
	PaintCanvas *canvas = _make_painting_canvas();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	canvas->grab_focus();

	_send_joy_button(JoyButton::A, true);
	_send_stick(JoyAxis::LEFT_X, 1.0);
	SceneTree::get_singleton()->process(0.1);
	_send_stick(JoyAxis::LEFT_X, 0.0);
	CHECK(_get_pixel(canvas, 60, 50) == RED);
	CHECK(canvas->has_focus());
	_send_joy_button(JoyButton::B, true);
	_send_joy_button(JoyButton::B, false);
	CHECK_MESSAGE(_get_pixels(canvas) == old_pixels, "B takes the stroke back.");
	CHECK(canvas->has_focus());
	_send_joy_button(JoyButton::A, false);
	CHECK(received_steps.is_empty());

	_send_joy_button(JoyButton::RIGHT_SHOULDER, true);
	_send_joy_button(JoyButton::RIGHT_SHOULDER, false);
	CHECK(canvas->get_zoom() == doctest::Approx(2.4));
	_send_joy_button(JoyButton::LEFT_SHOULDER, true);
	_send_joy_button(JoyButton::LEFT_SHOULDER, false);
	CHECK(canvas->get_zoom() == doctest::Approx(2.0));

	const Vector2i old_position = canvas->get_picture_position(Point2(100, 100));
	_send_stick(JoyAxis::RIGHT_X, 1.0);
	SceneTree::get_singleton()->process(0.1);
	_send_stick(JoyAxis::RIGHT_X, 0.0);
	CHECK(canvas->get_picture_position(Point2(100, 100)).x > old_position.x);

	_send_joy_button(JoyButton::B, true);
	_send_joy_button(JoyButton::B, false);
	CHECK_FALSE(canvas->has_focus());
	memdelete(canvas);
	memdelete(button);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-21: the actions of a game count more than the buttons A and B") {
	PaintCanvas *canvas = _make_painting_canvas();
	canvas->grab_focus();
	const Ref<InputEvent> button_a = InputEventJoypadButton::create_reference(JoyButton::A);
	const Ref<InputEvent> button_b = InputEventJoypadButton::create_reference(JoyButton::B);
	InputMap::get_singleton()->action_add_event("ui_accept", button_b);
	InputMap::get_singleton()->action_add_event("ui_cancel", button_a);

	_send_joy_button(JoyButton::B, true);
	CHECK(canvas->is_painting());
	_send_joy_button(JoyButton::B, false);
	CHECK(received_steps.size() == 1);
	CHECK(_get_pixel(canvas, 50, 50) == RED);
	_send_joy_button(JoyButton::B, true);
	_send_joy_button(JoyButton::A, true);
	CHECK_FALSE(canvas->is_painting());
	_send_joy_button(JoyButton::A, false);
	_send_joy_button(JoyButton::B, false);
	CHECK(received_steps.size() == 1);

	InputMap::get_singleton()->action_erase_event("ui_accept", button_b);
	InputMap::get_singleton()->action_erase_event("ui_cancel", button_a);
	memdelete(canvas);
}

enum ListenerAction {
	LISTENER_CANCELS,
	LISTENER_LOCKS,
	LISTENER_REMOVES_PICTURE,
};

static void _end_stroke(const Rect2i &p_region, uint64_t p_canvas_id, int p_action) {
	PaintCanvas *canvas = ObjectDB::get_instance<PaintCanvas>(ObjectID(p_canvas_id));
	switch (p_action) {
		case LISTENER_CANCELS: {
			canvas->cancel_stroke();
		} break;
		case LISTENER_LOCKS: {
			canvas->set_editable(false);
		} break;
		case LISTENER_REMOVES_PICTURE: {
			canvas->set_picture(Ref<PaintPicture>());
		} break;
	}
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-18, REQ-24: a listener of region_changed may end the stroke") {
	PaintCanvas *canvas = _make_painting_canvas();
	const Ref<PaintPicture> picture = canvas->get_picture();
	const Vector<uint8_t> old_pixels = _get_pixels(canvas);
	ListenerAction action = LISTENER_CANCELS;
	SUBCASE("It cancels") {
		action = LISTENER_CANCELS;
	}
	SUBCASE("It locks the canvas") {
		action = LISTENER_LOCKS;
	}
	SUBCASE("It removes the picture") {
		action = LISTENER_REMOVES_PICTURE;
	}
	const Callable listener = callable_mp_static(&_end_stroke).bind(uint64_t(canvas->get_instance_id()), int(action));
	ErrorDetector errors;
	for (const PaintCanvas::Tool tool : { PaintCanvas::TOOL_BRUSH, PaintCanvas::TOOL_ERASER, PaintCanvas::TOOL_LINE, PaintCanvas::TOOL_ELLIPSE, PaintCanvas::TOOL_FILL }) {
		for (const bool at_once : { true, false }) {
			if (tool == PaintCanvas::TOOL_FILL && !at_once) {
				continue; // The press is the whole stroke.
			}
			CAPTURE(int(tool));
			CAPTURE(at_once);
			canvas->set_picture(picture);
			canvas->set_editable(true);
			canvas->set_tool(tool);
			if (at_once) {
				picture->connect(SNAME("region_changed"), listener);
			}
			_press(_at(10, 10));
			_move(_at(40, 30));
			if (!at_once) {
				CHECK(canvas->is_painting());
				picture->connect(SNAME("region_changed"), listener);
			}
			_move(_at(60, 50));
			CHECK_FALSE(canvas->is_painting());
			_release(_at(60, 50));
			picture->disconnect(SNAME("region_changed"), listener);
			CHECK(picture->get_image()->get_data() == old_pixels);
			CHECK(received_steps.is_empty());
		}
	}
	CHECK_FALSE(errors.has_error);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] REQ-24: nothing is painted without a layer or without its pixels") {
	PaintCanvas *canvas = _make_painting_canvas();
	SUBCASE("The picture was emptied") {
		canvas->get_picture()->reset_state();
	}
	SUBCASE("The layer was emptied") {
		canvas->get_picture()->get_layer(0)->reset_state();
	}
	ErrorDetector errors;
	for (int i = 0; i < PaintCanvas::TOOL_MAX; i++) {
		CAPTURE(i);
		canvas->set_tool(PaintCanvas::Tool(i));
		_drag(_at(10, 10), _at(20, 20));
		CHECK_FALSE(canvas->is_painting());
	}
	CHECK(received_steps.is_empty());
	CHECK_FALSE(errors.has_error);
	memdelete(canvas);
}

TEST_CASE("[SceneTree][PaintCanvas] The brush of a new canvas is no shared default value") {
	ErrorDetector errors;
	bool is_valid = false;
	const Variant default_brush = ClassDB::class_get_default_property_value("PaintCanvas", "brush", &is_valid);
	CHECK(is_valid);
	CHECK(default_brush.get_type() == Variant::NIL);
	CHECK_MESSAGE(!errors.has_error, "An object as the default value gives a warning.");
}

} // namespace TestPaintCanvas

#endif // ADVANCED_GUI_DISABLED
