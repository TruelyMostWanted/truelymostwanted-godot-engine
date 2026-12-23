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

#include "core/math/math_defs.h"
#include "scene/gui/paint_canvas.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "tests/signal_watcher.h"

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

} // namespace TestPaintCanvas

#endif // ADVANCED_GUI_DISABLED
