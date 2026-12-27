/**************************************************************************/
/*  test_paint_editor.cpp                                                 */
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

TEST_FORCE_LINK(test_paint_editor)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/button.h"
#include "scene/gui/paint_editor.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_tools.h"

namespace TestPaintEditor {

struct TestEditor {
	PaintEditor *editor = memnew(PaintEditor);
	Ref<PaintPicture> picture;

	template <typename T>
	static T *find_part(Node *p_node, const String &p_tooltip = String()) {
		for (int i = 0; i < p_node->get_child_count(); i++) {
			T *part = Object::cast_to<T>(p_node->get_child(i));
			if (part && (p_tooltip.is_empty() || part->get_tooltip_text() == p_tooltip)) {
				return part;
			}
			part = find_part<T>(p_node->get_child(i), p_tooltip);
			if (part) {
				return part;
			}
		}
		return nullptr;
	}

	// As if the player had filled a part of the picture. Noise needs about as much memory as it has pixels.
	void paint(const Rect2i &p_rect, const Color &p_color, bool p_noise = false) {
		const Ref<PaintLayer> layer = picture->get_layer(0);
		const Ref<Image> image_before = layer->get_image()->duplicate();
		if (p_noise) {
			uint32_t seed = 1;
			for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
				for (int x = p_rect.position.x; x < p_rect.get_end().x; x++) {
					seed = seed * 1664525 + 1013904223;
					layer->fill_rectangle(Rect2i(x, y, 1, 1), Color::hex(seed | 0xFF));
				}
			}
		} else {
			layer->fill_rectangle(p_rect, p_color);
		}
		editor->get_paint_canvas()->emit_signal(SNAME("step_finished"), PaintStep::create_from_pixels(picture, layer, "Fill", image_before, p_rect));
	}

	Color get_pixel() const { return picture->get_layer(0)->get_image()->get_pixel(2, 2); }

	TestEditor(const Vector2i &p_size = Vector2i(16, 16)) {
		picture = PaintPicture::create(p_size, Color(0, 0, 1));
		editor->set_size(Size2(800, 500));
		SceneTree::get_singleton()->get_root()->add_child(editor);
		editor->set_picture(picture);
		MessageQueue::get_singleton()->flush();
	}
	~TestEditor() { memdelete(editor); }
};

static int step_count = 0;

static void _count_step(const Ref<PaintStep> &p_step) {
	step_count++;
}

TEST_CASE("[SceneTree][PaintEditor] REQ-14: undo and redo with the buttons and the keys") {
	TestEditor test;
	step_count = 0;
	test.editor->connect(SNAME("step_finished"), callable_mp_static(&_count_step));
	Button *undo_button = TestEditor::find_part<Button>(test.editor, "Undo");
	Button *redo_button = TestEditor::find_part<Button>(test.editor, "Redo");
	REQUIRE(undo_button);
	REQUIRE(redo_button);
	CHECK(undo_button->is_disabled());

	test.paint(Rect2i(0, 0, 8, 8), Color(1, 0, 0));
	CHECK_FALSE(undo_button->is_disabled());
	CHECK(redo_button->is_disabled());
	CHECK(test.editor->get_undo_redo()->get_current_action_name() == "Fill");

	undo_button->emit_signal(SceneStringName(pressed));
	CHECK(test.get_pixel() == Color(0, 0, 1));
	CHECK(undo_button->is_disabled());
	redo_button->emit_signal(SceneStringName(pressed));
	CHECK(test.get_pixel() == Color(1, 0, 0));

	test.editor->get_paint_canvas()->grab_focus();
	SEND_GUI_KEY_EVENT(Key::Z | KeyModifierMask::CMD_OR_CTRL);
	CHECK(test.get_pixel() == Color(0, 0, 1));
	SEND_GUI_KEY_EVENT(Key::Z | KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::SHIFT);
	CHECK(test.get_pixel() == Color(1, 0, 0));
	CHECK_MESSAGE(step_count == 1, "Undo and redo are no steps.");
}

TEST_CASE("[SceneTree][PaintEditor] REQ-14: layers and pixels share one history") {
	TestEditor test;
	Button *add_button = TestEditor::find_part<Button>(test.editor, "Add Layer");
	REQUIRE(add_button);
	test.paint(Rect2i(0, 0, 8, 8), Color(1, 0, 0));
	add_button->emit_signal(SceneStringName(pressed));
	CHECK(test.picture->get_layer_count() == 2);
	UndoRedo *undo_redo = test.editor->get_undo_redo();
	CHECK(undo_redo->get_history_count() == 2);
	CHECK(undo_redo->undo());
	CHECK(test.picture->get_layer_count() == 1);
	CHECK(test.get_pixel() == Color(1, 0, 0));
	CHECK(undo_redo->undo());
	CHECK(test.get_pixel() == Color(0, 0, 1));
	CHECK_FALSE(undo_redo->undo());

	test.paint(Rect2i(0, 0, 8, 8), Color(0, 1, 0));
	CHECK_MESSAGE(undo_redo->get_history_count() == 1, "A new step removes what could be redone.");
}

TEST_CASE("[SceneTree][PaintEditor] REQ-15: the oldest steps go first, the last one stays") {
	TestEditor test(Vector2i(64, 64));
	UndoRedo *undo_redo = test.editor->get_undo_redo();
	test.editor->set_undo_memory_limit(1024 * 1024);
	test.paint(Rect2i(0, 0, 8, 8), Color(1, 0, 0));
	test.paint(Rect2i(0, 0, 8, 8), Color(0, 1, 0));
	test.paint(Rect2i(0, 0, 64, 64), Color(), true);
	CHECK(undo_redo->get_history_count() == 3);

	SUBCASE("A new step") {
		test.editor->set_undo_memory_limit(20 * 1024); // One step with noise and the small ones, but not two.
		CHECK(undo_redo->get_history_count() == 3);
		test.paint(Rect2i(0, 0, 64, 64), Color(0, 0, 0));
		CHECK(undo_redo->get_history_count() == 1);
		CHECK(undo_redo->undo());
		CHECK_FALSE(undo_redo->has_undo());
		CHECK(undo_redo->redo());
		CHECK(test.get_pixel() == Color(0, 0, 0));
	}
	SUBCASE("A smaller limit") {
		test.editor->set_undo_memory_limit(0);
		CHECK(undo_redo->get_history_count() == 1);
		CHECK_FALSE(undo_redo->has_redo());
		CHECK(undo_redo->undo());
		CHECK(test.get_pixel() == Color(0, 1, 0));
	}
	SUBCASE("Steps that were undone") {
		CHECK(undo_redo->undo());
		test.editor->set_undo_memory_limit(0);
		CHECK(undo_redo->get_history_count() == 1);
		CHECK_FALSE(undo_redo->has_redo());
		CHECK(undo_redo->undo());
		CHECK(test.get_pixel() == Color(1, 0, 0));
	}
	SUBCASE("Actions of the game") {
		undo_redo->create_action("Game");
		undo_redo->commit_action();
		test.paint(Rect2i(0, 0, 8, 8), Color(0, 0, 0));
		CHECK(undo_redo->get_history_count() == 5);
		test.editor->set_undo_memory_limit(0);
		CHECK(undo_redo->get_history_count() == 1);
		CHECK(undo_redo->get_current_action_name() == "Fill");
	}
}

TEST_CASE("[SceneTree][PaintEditor] REQ-15: an undone step does not count for the limit") {
	TestEditor test(Vector2i(128, 64));
	UndoRedo *undo_redo = test.editor->get_undo_redo();
	ErrorDetector errors;
	test.paint(Rect2i(0, 0, 64, 64), Color(), true);
	test.paint(Rect2i(64, 0, 8, 8), Color(1, 0, 0));
	CHECK(undo_redo->undo());
	const int64_t limit = 20 * 1024; // One step with noise and the small ones, but not two with noise.

	SUBCASE("A new step") {
		test.editor->set_undo_memory_limit(limit);
		CHECK(undo_redo->get_history_count() == 2);
		test.paint(Rect2i(64, 0, 64, 64), Color(), true);
		CHECK_MESSAGE(undo_redo->get_history_count() == 1, "Two steps with noise are too much, the undone small step is gone.");
		CHECK(undo_redo->undo());
		CHECK_FALSE(undo_redo->has_undo());
	}
	SUBCASE("Then an action of the game") {
		test.paint(Rect2i(64, 0, 64, 64), Color(), true);
		undo_redo->create_action("Game");
		test.editor->set_undo_memory_limit(1024 * 1024); // Waits for the end of the action.
		undo_redo->commit_action();
		test.paint(Rect2i(0, 0, 1, 1), Color(0, 1, 0));
		CHECK(undo_redo->get_history_count() == 4);
		test.editor->set_undo_memory_limit(0);
		CHECK(undo_redo->get_history_count() == 1);
		CHECK(undo_redo->get_current_action_name() == "Fill");
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][PaintEditor] REQ-15: an undone step that an action of the game replaced does not count") {
	TestEditor test(Vector2i(128, 64));
	UndoRedo *undo_redo = test.editor->get_undo_redo();
	test.paint(Rect2i(64, 0, 8, 8), Color(1, 0, 0));
	test.paint(Rect2i(0, 0, 64, 64), Color(), true);
	CHECK(undo_redo->undo());
	undo_redo->create_action("Game");
	undo_redo->commit_action();
	const int64_t limit = 8 * 1024; // More than the small steps, less than the one with noise.

	SUBCASE("A new step") {
		test.editor->set_undo_memory_limit(limit);
		test.paint(Rect2i(64, 0, 8, 8), Color(0, 1, 0));
		CHECK(undo_redo->get_history_count() == 3);
		CHECK(undo_redo->undo());
		CHECK(undo_redo->undo());
		CHECK(undo_redo->undo());
		CHECK_FALSE(undo_redo->has_undo());
		CHECK(test.picture->get_layer(0)->get_image()->get_pixel(66, 2) == Color(0, 0, 1));
	}
	SUBCASE("The action of the game is undone too") {
		CHECK(undo_redo->undo());
		test.editor->set_undo_memory_limit(limit);
		CHECK(undo_redo->get_history_count() == 2);
		CHECK_MESSAGE(undo_redo->has_redo(), "The action of the game can still be redone.");
	}
}

TEST_CASE("[SceneTree][PaintEditor] REQ-15: a step that has left the history does not count") {
	TestEditor test(Vector2i(128, 64));
	UndoRedo *undo_redo = test.editor->get_undo_redo();
	undo_redo->set_max_steps(3);
	const int64_t limit = 8 * 1024; // More than the small steps, less than the one with noise.
	test.paint(Rect2i(64, 0, 8, 8), Color(1, 0, 0));
	test.paint(Rect2i(0, 0, 64, 64), Color(), true);

	SUBCASE("Pushed out by actions of the game") {
		test.paint(Rect2i(64, 0, 8, 8), Color(0, 1, 0));
		for (int i = 0; i < 2; i++) {
			undo_redo->create_action("Game");
			undo_redo->commit_action();
		}
		test.editor->set_undo_memory_limit(limit);
		CHECK(undo_redo->get_history_count() == 3);
		CHECK(undo_redo->undo());
		CHECK(undo_redo->undo());
		CHECK(undo_redo->undo());
		CHECK_MESSAGE(test.picture->get_layer(0)->get_image()->get_pixel(66, 2) == Color(1, 0, 0), "The last small step can still be undone.");
	}
	SUBCASE("Cleared by the game") {
		undo_redo->clear_history();
		for (int i = 0; i < 2; i++) {
			undo_redo->create_action("Game");
			undo_redo->commit_action();
		}
		test.editor->set_undo_memory_limit(limit);
		CHECK(undo_redo->get_history_count() == 2);
	}
}

TEST_CASE("[SceneTree][PaintEditor] REQ-14, REQ-18: without a history the steps still arrive") {
	TestEditor test;
	step_count = 0;
	test.editor->connect(SNAME("step_finished"), callable_mp_static(&_count_step));
	test.paint(Rect2i(0, 0, 8, 8), Color(1, 0, 0));
	test.editor->set_history_enabled(false);
	CHECK_FALSE(test.editor->get_undo_redo()->has_undo());
	CHECK_FALSE(TestEditor::find_part<Button>(test.editor, "Undo")->is_visible());
	test.paint(Rect2i(0, 0, 8, 8), Color(0, 1, 0));
	CHECK(step_count == 2);
	CHECK_FALSE(test.editor->get_undo_redo()->has_undo());
	test.editor->get_paint_canvas()->grab_focus();
	SEND_GUI_KEY_EVENT(Key::Z | KeyModifierMask::CMD_OR_CTRL);
	CHECK(test.get_pixel() == Color(0, 1, 0));
}

TEST_CASE("[SceneTree][PaintEditor] REQ-16, REQ-24: another picture clears the undo, wrong input changes nothing") {
	TestEditor test;
	test.paint(Rect2i(0, 0, 8, 8), Color(1, 0, 0));
	const Ref<PaintPicture> new_picture = PaintPicture::create(Vector2i(8, 8));
	SUBCASE("At the editor") {
		test.editor->set_picture(new_picture);
	}
	SUBCASE("At the canvas") {
		test.editor->get_paint_canvas()->set_picture(new_picture);
	}
	CHECK(test.editor->get_picture() == new_picture);
	CHECK(test.editor->get_paint_canvas()->get_picture() == new_picture);
	CHECK_FALSE(test.editor->get_undo_redo()->has_undo());

	ERR_PRINT_OFF;
	test.editor->set_undo_memory_limit(-1);
	CHECK(test.editor->get_undo_memory_limit() == 67108864);
	Ref<PaintPicture> empty_picture;
	empty_picture.instantiate();
	test.editor->set_picture(empty_picture);
	CHECK(test.editor->get_picture().is_null());
	ERR_PRINT_ON;

	PaintLayerPanel *layer_panel = TestEditor::find_part<PaintLayerPanel>(test.editor);
	REQUIRE(layer_panel);
	test.editor->set_layers_visible(false);
	CHECK_FALSE(layer_panel->is_visible());
	test.editor->set_layers_visible(true);
	CHECK(layer_panel->is_visible());
}

} // namespace TestPaintEditor

#endif // ADVANCED_GUI_DISABLED
