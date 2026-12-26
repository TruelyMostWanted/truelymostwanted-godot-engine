/**************************************************************************/
/*  test_paint_toolbar.cpp                                                */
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

TEST_FORCE_LINK(test_paint_toolbar)

#ifndef ADVANCED_GUI_DISABLED

#include "core/object/message_queue.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/slider.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"

namespace TestPaintToolbar {

// A canvas with a toolbar next to it. The parts are found as the player finds them, by kind and name.
struct TestToolbar {
	PaintCanvas *canvas = memnew(PaintCanvas);
	PaintToolbar *toolbar = memnew(PaintToolbar);

	Button *get_tool_button(const String &p_tool_name) const {
		for (int i = 0; i < toolbar->get_child_count(); i++) {
			Button *button = Object::cast_to<Button>(toolbar->get_child(i));
			if (button && button->get_tooltip_text() == p_tool_name) {
				return button;
			}
		}
		return nullptr;
	}

	PaintSlider *get_slider(const String &p_name) const {
		for (int i = 0; i < toolbar->get_child_count(); i++) {
			PaintSlider *slider = Object::cast_to<PaintSlider>(toolbar->get_child(i));
			if (slider && slider->get_slider()->get_accessibility_name() == p_name) {
				return slider;
			}
		}
		return nullptr;
	}

	CheckBox *get_check_box() const {
		for (int i = 0; i < toolbar->get_child_count(); i++) {
			CheckBox *check_box = Object::cast_to<CheckBox>(toolbar->get_child(i));
			if (check_box) {
				return check_box;
			}
		}
		return nullptr;
	}

	// The names of all sliders that can be seen, in their order.
	String get_visible_sliders() const {
		PackedStringArray names;
		for (int i = 0; i < toolbar->get_child_count(); i++) {
			const PaintSlider *slider = Object::cast_to<PaintSlider>(toolbar->get_child(i));
			if (slider && slider->is_visible()) {
				names.push_back(slider->get_slider()->get_accessibility_name());
			}
		}
		return String(",").join(names);
	}

	TestToolbar() {
		SceneTree::get_singleton()->get_root()->add_child(canvas);
		SceneTree::get_singleton()->get_root()->add_child(toolbar);
		toolbar->set_canvas(canvas);
	}

	~TestToolbar() {
		memdelete(toolbar);
		if (canvas) {
			memdelete(canvas);
		}
	}
};

TEST_CASE("[SceneTree][PaintToolbar] REQ-16: a button chooses the tool of the canvas, and follows it") {
	TestToolbar test;
	CHECK(test.get_tool_button("Brush")->is_pressed());
	const char *names[PaintCanvas::TOOL_MAX] = { "Brush", "Eraser", "Line", "Rectangle", "Ellipse", "Fill", "Pick Color" };
	for (int i = PaintCanvas::TOOL_MAX - 1; i >= 0; i--) {
		Button *button = test.get_tool_button(names[i]);
		REQUIRE(button);
		CHECK(button->get_accessibility_name() == names[i]);
		button->set_pressed(true);
		button->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_tool() == i);
	}
	test.canvas->set_tool(PaintCanvas::TOOL_FILL);
	CHECK(test.get_tool_button("Fill")->is_pressed());
	CHECK_FALSE(test.get_tool_button("Brush")->is_pressed());
}

TEST_CASE("[SceneTree][PaintToolbar] REQ-7: the sliders change the brush of the canvas, and follow it") {
	TestToolbar test;
	test.get_slider("Size")->get_slider()->set_value(12);
	test.get_slider("Hardness")->get_slider()->set_value(0.8);
	test.get_slider("Opacity")->get_slider()->set_value(0.75);
	const Ref<PaintBrush> brush = test.canvas->get_brush();
	CHECK(brush->get_size() == 12);
	CHECK(brush->get_hardness() == doctest::Approx(0.8));
	CHECK(brush->get_opacity() == doctest::Approx(0.75));

	brush->set_size(100);
	CHECK(test.get_slider("Size")->get_slider()->get_value() == 100);
	Ref<PaintBrush> new_brush;
	new_brush.instantiate();
	new_brush->set_opacity(0.3);
	test.canvas->set_brush(new_brush);
	CHECK(test.get_slider("Opacity")->get_slider()->get_value() == doctest::Approx(0.3));
	CHECK(brush->get_opacity() == doctest::Approx(0.75));

	test.canvas->set_color(Color(1, 0, 0));
	ColorPickerButton *color_button = Object::cast_to<ColorPickerButton>(test.get_tool_button("Color"));
	REQUIRE(color_button);
	CHECK(color_button->get_pick_color() == Color(1, 0, 0));
	color_button->emit_signal(SNAME("color_changed"), Color(0, 1, 0));
	CHECK(test.canvas->get_color() == Color(0, 1, 0));
}

TEST_CASE("[SceneTree][PaintToolbar] REQ-7, REQ-10, REQ-11: only what the tool needs is visible") {
	TestToolbar test;
	CHECK(test.get_visible_sliders() == "Size,Hardness,Opacity");
	CHECK_FALSE(test.get_check_box()->is_visible());

	test.canvas->set_tool(PaintCanvas::TOOL_RECTANGLE);
	CHECK(test.get_visible_sliders() == "Size,Opacity");
	CHECK(test.get_check_box()->is_visible());
	test.get_check_box()->set_pressed(true);
	CHECK(test.canvas->are_shapes_filled());
	CHECK_MESSAGE(test.get_visible_sliders() == "", "A filled shape needs no brush.");

	test.canvas->set_tool(PaintCanvas::TOOL_FILL);
	CHECK(test.get_visible_sliders() == "Tolerance");
	test.get_slider("Tolerance")->get_slider()->set_value(0.1);
	CHECK(test.canvas->get_fill_tolerance() == doctest::Approx(0.1));
	test.canvas->set_tool(PaintCanvas::TOOL_PICK_COLOR);
	CHECK(test.get_visible_sliders() == "");

	test.canvas->set_tool(PaintCanvas::TOOL_BRUSH);
	test.canvas->get_brush()->set_tip(ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RGBA8)));
	CHECK_MESSAGE(test.get_visible_sliders() == "Size,Opacity", "An own picture has its own edge.");
}

TEST_CASE("[SceneTree][PaintToolbar] REQ-16: without a canvas, or after it was freed, all is gray") {
	TestToolbar test;
	SUBCASE("null") {
		test.toolbar->set_canvas(nullptr);
	}
	SUBCASE("Freed") {
		memdelete(test.canvas);
		test.canvas = nullptr;
		MessageQueue::get_singleton()->flush();
	}
	CHECK(test.toolbar->get_paint_canvas() == nullptr);
	CHECK(test.get_tool_button("Brush")->is_disabled());
	CHECK_FALSE(test.get_tool_button("Brush")->is_pressed());
	CHECK(test.get_tool_button("Color")->is_disabled());
	CHECK(test.get_visible_sliders() == "Size");
	CHECK_FALSE(test.get_slider("Size")->get_slider()->is_editable());
	test.get_tool_button("Fill")->emit_signal(SceneStringName(pressed)); // Nothing happens.
}

} // namespace TestPaintToolbar

#endif // ADVANCED_GUI_DISABLED
