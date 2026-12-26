/**************************************************************************/
/*  test_paint_layer_panel.cpp                                            */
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

TEST_FORCE_LINK(test_paint_layer_panel)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/slider.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/paint_step.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"

namespace TestPaintLayerPanel {

static Vector<Ref<PaintStep>> received_steps; // Emptied after each test, or the last steps would outlive the engine.

static void _receive_step(const Ref<PaintStep> &p_step) {
	received_steps.push_back(p_step);
}

static int list_draws = 0;

static void _count_list_draw() {
	list_draws++;
}

// The panel next to a canvas with the picture of the guide: Shield, Star, Scratches.
struct TestPanel {
	Ref<PaintPicture> picture;
	PaintCanvas *canvas = memnew(PaintCanvas);
	PaintLayerPanel *panel = memnew(PaintLayerPanel);
	Tree *list = nullptr;

	// What the player reads, from top to bottom.
	String get_rows() const {
		PackedStringArray rows;
		for (TreeItem *item = list->get_root() ? list->get_root()->get_first_child() : nullptr; item; item = item->get_next()) {
			rows.push_back(item->get_text(1) + " " + item->get_text(2));
		}
		return String(", ").join(rows);
	}

	// The row of a layer, 0 is the lowest one.
	TreeItem *get_row(int p_layer) const {
		return list->get_root()->get_child(list->get_root()->get_child_count() - 1 - p_layer);
	}

	String get_size_text() const {
		const Label *label = nullptr;
		for (int i = 1; i < panel->get_child_count(); i++) { // The first one is the title.
			const Label *next_label = Object::cast_to<Label>(panel->get_child(i));
			label = next_label ? next_label : label;
		}
		return label && label->is_visible() ? label->get_text() : String();
	}

	Button *get_button(const String &p_name) const {
		const Node *box = panel->get_child(1);
		for (int i = 0; i < box->get_child_count(); i++) {
			Button *button = Object::cast_to<Button>(box->get_child(i));
			if (button && button->get_tooltip_text() == p_name) {
				return button;
			}
		}
		return nullptr;
	}

	// The names of all buttons that are not gray.
	String get_enabled_buttons() const {
		PackedStringArray names;
		const Node *box = panel->get_child(1);
		for (int i = 0; i < box->get_child_count(); i++) {
			const Button *button = Object::cast_to<Button>(box->get_child(i));
			if (button && !button->is_disabled()) {
				names.push_back(button->get_tooltip_text());
			}
		}
		return String(",").join(names);
	}

	PopupMenu *get_menu() const { return Object::cast_to<PopupMenu>(panel->get_child(panel->get_child_count() - 1)); }
	Slider *get_opacity_slider() const { return Object::cast_to<PaintSlider>(panel->get_child(2))->get_slider(); }

	TestPanel(const Vector2i &p_size = Vector2i(512, 512)) {
		picture = PaintPicture::create(p_size, Color(0, 0, 1));
		picture->get_layer(0)->set_name("Shield");
		picture->add_layer()->set_name("Star");
		picture->add_layer()->set_name("Scratches");
		picture->get_layer(2)->set_opacity(0.75);
		SceneTree::get_singleton()->get_root()->add_child(canvas);
		SceneTree::get_singleton()->get_root()->add_child(panel);
		canvas->set_picture(picture);
		panel->set_canvas(canvas);
		for (int i = 0; i < panel->get_child_count(); i++) {
			Tree *tree = Object::cast_to<Tree>(panel->get_child(i));
			list = tree ? tree : list;
		}
		MessageQueue::get_singleton()->flush();
	}

	~TestPanel() {
		memdelete(panel);
		if (canvas) {
			memdelete(canvas);
		}
		received_steps.clear();
	}
};

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13: the highest layer is at the top, and the list follows the picture") {
	TestPanel test;
	REQUIRE(test.list);
	CHECK(test.get_rows() == "Scratches 75 %, Star 100 %, Shield 100 %");
	test.picture->move_layer(0, 2);
	CHECK(test.get_rows() == "Shield 100 %, Scratches 75 %, Star 100 %");
	test.picture->get_layer(0)->set_name("Sun");
	test.picture->get_layer(0)->set_opacity(0.5);
	CHECK(test.get_rows() == "Shield 100 %, Scratches 75 %, Sun 50 %");
	test.picture->remove_layer(1);
	CHECK(test.get_rows() == "Shield 100 %, Sun 50 %");
	test.picture->add_layer();
	CHECK_MESSAGE(test.get_rows() == "Layer 3 100 %, Shield 100 %, Sun 50 %", "A layer without a name has its number.");

	const Ref<PaintPicture> old_picture = test.picture;
	test.canvas->set_picture(PaintPicture::create(Vector2i(8, 8)));
	CHECK(test.get_rows() == "Layer 1 100 %");
	old_picture->remove_layer(0);
	CHECK(test.get_rows() == "Layer 1 100 %");
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13: the chosen row is the active layer of the canvas") {
	TestPanel test;
	CHECK(test.list->get_selected() == test.get_row(0));
	test.canvas->set_active_layer(2);
	CHECK(test.list->get_selected() == test.get_row(2));
	test.list->set_selected(test.get_row(1), 1);
	CHECK(test.canvas->get_active_layer() == 1);
	test.picture->remove_layer(2);
	test.picture->remove_layer(1);
	CHECK(test.canvas->get_active_layer() == 0);
	CHECK(test.list->get_selected() == test.get_row(0));
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13: the list is drawn again when the panel chooses another row") {
	TestPanel test;
	// Both rows are of layers with full opacity, so nothing but the highlight changes in the list.
	list_draws = 0;
	test.list->connect(SceneStringName(draw), callable_mp_static(&_count_list_draw));
	SUBCASE("The game sets the active layer") {
		test.canvas->set_active_layer(1);
		MessageQueue::get_singleton()->flush();
	}
	SUBCASE("A long press on a row") {
		Ref<InputEventScreenTouch> touch;
		touch.instantiate();
		touch->set_pressed(true);
		touch->set_position(test.list->get_item_rect(test.get_row(1), 1).get_center());
		test.list->emit_signal(SceneStringName(gui_input), touch);
		SceneTree::get_singleton()->process(0.6);
	}
	CHECK(test.canvas->get_active_layer() == 1);
	CHECK(test.list->get_selected() == test.get_row(1));
	CHECK(list_draws > 0);
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-25: size and memory of all layers") {
	TestPanel test;
	CHECK(test.get_size_text() == "512 x 512 px, 3.0 MiB");
	test.canvas->set_picture(PaintPicture::create(Vector2i(64, 32)));
	CHECK(test.get_size_text() == "64 x 32 px, 8.0 KiB");
	test.canvas->set_picture(Ref<PaintPicture>());
	CHECK(test.get_size_text() == "");
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-26: a preview follows the painting once per frame") {
	TestPanel test(Vector2i(64, 64));
	const Ref<Texture2D> old_preview = test.get_row(1)->get_icon(1);
	const Ref<Texture2D> other_preview = test.get_row(0)->get_icon(1);
	REQUIRE(old_preview.is_valid());
	test.picture->get_layer(1)->fill_rectangle(Rect2i(0, 0, 64, 64), Color(1, 0, 0));
	test.picture->get_layer(1)->fill_rectangle(Rect2i(0, 0, 64, 32), Color(0, 1, 0));
	CHECK_MESSAGE(test.get_row(1)->get_icon(1) == old_preview, "Not before the end of the frame.");
	MessageQueue::get_singleton()->flush();
	const Ref<Texture2D> new_preview = test.get_row(1)->get_icon(1);
	CHECK(new_preview != old_preview);
	CHECK(new_preview->get_size().x == new_preview->get_size().y);
	CHECK_MESSAGE(test.get_row(0)->get_icon(1) == other_preview, "Only the painted layer.");
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-16: without a canvas, or after it was freed, the list is empty") {
	TestPanel test;
	SUBCASE("null") {
		test.panel->set_canvas(nullptr);
	}
	SUBCASE("Freed") {
		memdelete(test.canvas);
		test.canvas = nullptr;
		MessageQueue::get_singleton()->flush();
	}
	CHECK(test.panel->get_paint_canvas() == nullptr);
	CHECK(test.get_rows() == "");
	CHECK(test.get_size_text() == "");
	test.picture->get_layer(0)->set_name("Sun"); // Nothing happens.
	CHECK(test.get_rows() == "");
}

// Undo and redo of the only step show the old and the new list again.
static void _check_step(const TestPanel &p_test, const String &p_action_name, const String &p_rows_before, const String &p_rows_after) {
	REQUIRE(received_steps.size() == 1);
	CHECK(received_steps[0]->get_action_name() == p_action_name);
	CHECK(p_test.get_rows() == p_rows_after);
	received_steps.write[0]->revert();
	CHECK(p_test.get_rows() == p_rows_before);
	received_steps.write[0]->apply();
	CHECK(p_test.get_rows() == p_rows_after);
	CHECK_MESSAGE(received_steps.size() == 1, "Undo and redo are no steps.");
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13, REQ-14: every button gives one step with undo and redo") {
	TestPanel test(Vector2i(16, 16));
	received_steps.clear();
	test.panel->connect(SNAME("step_finished"), callable_mp_static(&_receive_step));
	const String rows = "Scratches 75 %, Star 100 %, Shield 100 %";
	test.canvas->set_active_layer(1);
	CHECK_MESSAGE(received_steps.is_empty(), "Choosing a layer is no step.");

	SUBCASE("Add") {
		test.get_button("Add Layer")->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_active_layer() == 2);
		_check_step(test, "Add Layer", rows, "Scratches 75 %, Layer 4 100 %, Star 100 %, Shield 100 %");
	}
	SUBCASE("Duplicate") {
		test.picture->get_layer(1)->fill_rectangle(Rect2i(0, 0, 4, 4), Color(1, 0, 0));
		test.get_button("Duplicate Layer")->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_active_layer() == 2);
		CHECK(test.picture->get_layer(2)->get_image()->get_pixel(2, 2) == Color(1, 0, 0));
		test.picture->get_layer(2)->fill_rectangle(Rect2i(0, 0, 4, 4), Color(0, 1, 0));
		CHECK(test.picture->get_layer(1)->get_image()->get_pixel(2, 2) == Color(1, 0, 0));
		_check_step(test, "Duplicate Layer", rows, "Scratches 75 %, Star Copy 100 %, Star 100 %, Shield 100 %");
	}
	SUBCASE("Remove") {
		test.get_button("Remove Layer")->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_active_layer() == 0);
		_check_step(test, "Remove Layer", rows, "Scratches 75 %, Shield 100 %");
	}
	SUBCASE("Move up") {
		test.get_button("Move Up")->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_active_layer() == 2);
		_check_step(test, "Move Layer", rows, "Star 100 %, Scratches 75 %, Shield 100 %");
	}
	SUBCASE("Move down") {
		test.get_button("Move Down")->emit_signal(SceneStringName(pressed));
		CHECK(test.canvas->get_active_layer() == 0);
		_check_step(test, "Move Layer", rows, "Scratches 75 %, Shield 100 %, Star 100 %");
	}
	SUBCASE("Merge down") {
		PopupMenu *menu = test.get_menu();
		menu->emit_signal(SceneStringName(id_pressed), menu->get_item_id(0));
		CHECK(test.canvas->get_active_layer() == 0);
		_check_step(test, "Merge Down", rows, "Scratches 75 %, Shield 100 %");
	}
	SUBCASE("Merge all") {
		PopupMenu *menu = test.get_menu();
		menu->emit_signal(SceneStringName(id_pressed), menu->get_item_id(1));
		CHECK(test.canvas->get_active_layer() == 0);
		_check_step(test, "Merge All", rows, "Shield 100 %");
	}
	SUBCASE("Eye") {
		test.list->emit_signal(SNAME("button_clicked"), test.get_row(1), 0, 0, MouseButton::LEFT);
		CHECK_FALSE(test.picture->get_layer(1)->is_visible());
		REQUIRE(received_steps.size() == 1);
		CHECK(received_steps[0]->get_action_name() == "Hide Layer");
		received_steps.write[0]->revert();
		CHECK(test.picture->get_layer(1)->is_visible());
	}
	SUBCASE("Eye with a key") {
		test.list->grab_focus();
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK_FALSE(test.picture->get_layer(1)->is_visible());
		CHECK(received_steps.size() == 1);
	}
	SUBCASE("Eye with a gamepad") {
		test.list->grab_focus();
		for (const bool pressed : { true, false }) {
			Ref<InputEventJoypadButton> event = InputEventJoypadButton::create_reference(JoyButton::A);
			event->set_pressed(pressed);
			_SEND_DISPLAYSERVER_EVENT(event);
			MessageQueue::get_singleton()->flush();
		}
		CHECK_FALSE(test.picture->get_layer(1)->is_visible());
		CHECK(received_steps.size() == 1);
	}
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13, REQ-14: dragging the opacity gives one step at the end") {
	TestPanel test(Vector2i(16, 16));
	received_steps.clear();
	test.panel->connect(SNAME("step_finished"), callable_mp_static(&_receive_step));
	test.canvas->set_active_layer(2);
	Slider *slider = test.get_opacity_slider();
	CHECK(slider->get_value() == doctest::Approx(0.75));

	slider->emit_signal(SNAME("drag_started"));
	slider->set_value(0.6);
	slider->set_value(0.4);
	CHECK(test.picture->get_layer(2)->get_opacity() == doctest::Approx(0.4));
	CHECK(received_steps.is_empty());
	slider->emit_signal(SNAME("drag_ended"), true);
	_check_step(test, "Layer Opacity", "Scratches 75 %, Star 100 %, Shield 100 %", "Scratches 40 %, Star 100 %, Shield 100 %");
	slider->set_value(0.5);
	CHECK_MESSAGE(received_steps.size() == 2, "A key changes it without a drag.");
	test.canvas->set_active_layer(0);
	CHECK(slider->get_value() == doctest::Approx(1.0));
	CHECK(received_steps.size() == 2);
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13, REQ-14: layer_steps_check, renaming in the list gives one step, Escape none") {
	TestPanel test(Vector2i(16, 16));
	received_steps.clear();
	test.panel->connect(SNAME("step_finished"), callable_mp_static(&_receive_step));
	const String rows = "Scratches 75 %, Star 100 %, Shield 100 %";
	test.canvas->set_active_layer(1);
	test.list->grab_focus();
	SEND_GUI_KEY_EVENT(Key::F2);
	REQUIRE(test.list->is_editing());

	LineEdit *name_edit = nullptr;
	for (int i = 0; i < test.list->get_child_count(); i++) {
		const Popup *popup = Object::cast_to<Popup>(test.list->get_child(i));
		if (popup && popup->is_visible()) {
			name_edit = Object::cast_to<LineEdit>(popup->gui_get_focus_owner());
		}
	}
	REQUIRE(name_edit);
	CHECK(name_edit->get_text() == "Star");
	name_edit->set_text("Sun");

	SUBCASE("Accepted") {
		name_edit->emit_signal(SceneStringName(text_submitted), "Sun");
		CHECK(test.picture->get_layer(1)->get_name() == "Sun");
		_check_step(test, "Rename Layer", rows, "Scratches 75 %, Sun 100 %, Shield 100 %");
	}
	SUBCASE("Escape") {
		SEND_GUI_KEY_EVENT(Key::ESCAPE);
		CHECK(test.picture->get_layer(1)->get_name() == "Star");
		CHECK(test.get_rows() == rows);
		CHECK(received_steps.is_empty());
	}
	CHECK_FALSE(test.list->is_editing());
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-13, REQ-25: buttons that cannot work are gray") {
	TestPanel test(Vector2i(4, 4));
	test.canvas->set_active_layer(1);
	CHECK(test.get_enabled_buttons() == "Add Layer,Duplicate Layer,Remove Layer,Move Up,Move Down");
	test.canvas->set_active_layer(2);
	CHECK(test.get_enabled_buttons() == "Add Layer,Duplicate Layer,Remove Layer,Move Down");
	while (test.picture->get_layer_count() < PaintPicture::MAX_LAYERS) {
		test.picture->add_layer();
	}
	test.canvas->set_active_layer(0);
	CHECK(test.get_enabled_buttons() == "Remove Layer,Move Up");
	test.picture->merge_all_layers();
	CHECK(test.get_enabled_buttons() == "Add Layer,Duplicate Layer");
	test.panel->set_canvas(nullptr);
	CHECK(test.get_enabled_buttons() == "");
}

TEST_CASE("[SceneTree][PaintLayerPanel] REQ-27: the opacity is shown completely, with a margin on the right") {
	TestPanel test;
	Ref<Theme> theme;
	theme.instantiate();
	SUBCASE("Theme of a game") {
	}
	SUBCASE("Wide margins, as in the editor") {
		theme->set_constant("h_separation", "Tree", 12);
		theme->set_constant("inner_item_margin_left", "Tree", 10);
		theme->set_constant("inner_item_margin_right", "Tree", 10);
	}
	test.panel->set_theme(theme);
	test.panel->set_size(Size2(235, 400));
	MessageQueue::get_singleton()->flush();

	const float text_width = test.list->get_theme_font("font")->get_string_size("100 %", HORIZONTAL_ALIGNMENT_LEFT, -1, test.list->get_theme_font_size("font_size")).x;
	const int right_margin = test.list->get_theme_constant("inner_item_margin_right");
	const int used_width = test.list->get_theme_constant("h_separation") + test.list->get_theme_constant("inner_item_margin_left") + right_margin;
	CHECK(right_margin >= 6);
	CHECK(test.list->get_column_width(2) - used_width >= text_width);

	const PaintSlider *slider = Object::cast_to<PaintSlider>(test.panel->get_child(2));
	const Label *value_label = nullptr;
	for (int i = 0; i < slider->get_child_count(); i++) {
		const Label *label = Object::cast_to<Label>(slider->get_child(i));
		value_label = label ? label : value_label;
	}
	REQUIRE(value_label);
	CHECK(value_label->get_text() == "100 %");
	CHECK(value_label->get_global_rect().get_end().x + 4 <= test.panel->get_global_rect().get_end().x);
}

} // namespace TestPaintLayerPanel

#endif // ADVANCED_GUI_DISABLED
