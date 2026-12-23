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

#include "core/object/message_queue.h"
#include "scene/gui/label.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestPaintLayerPanel {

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
		const Label *label = Object::cast_to<Label>(panel->get_child(panel->get_child_count() - 1));
		return label && label->is_visible() ? label->get_text() : String();
	}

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
	CHECK(test.panel->get_canvas() == nullptr);
	CHECK(test.get_rows() == "");
	CHECK(test.get_size_text() == "");
	test.picture->get_layer(0)->set_name("Sun"); // Nothing happens.
	CHECK(test.get_rows() == "");
}

} // namespace TestPaintLayerPanel

#endif // ADVANCED_GUI_DISABLED
