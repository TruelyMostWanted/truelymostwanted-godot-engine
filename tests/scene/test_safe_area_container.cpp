/**************************************************************************/
/*  test_safe_area_container.cpp                                          */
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

TEST_FORCE_LINK(test_safe_area_container)

#include "core/config/project_settings.h"
#include "scene/gui/safe_area_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

namespace TestSafeAreaContainer {

static void process_frame() {
	SceneTree::get_singleton()->process(0);
}

static void set_test_margins(const Vector4i &p_margins) {
	ProjectSettings::get_singleton()->set_setting("debug/safe_area/test_margins", p_margins);
}

// A window of 1152 x 648 pixels with one container and one child. The window and the setting are restored at the end.
struct TestScreen {
	Window *root = SceneTree::get_singleton()->get_root();
	Size2i old_size = root->get_size();
	SafeAreaContainer *container = nullptr;
	Control *child = nullptr;

	static SafeAreaContainer *make_container(Node *p_parent, const Rect2 &p_rect) {
		SafeAreaContainer *made = memnew(SafeAreaContainer);
		made->add_child(memnew(Control));
		p_parent->add_child(made);
		made->set_position(p_rect.position);
		made->set_size(p_rect.size);
		return made;
	}

	TestScreen(const Vector4i &p_test_margins, const Rect2 &p_rect = Rect2(0, 0, 1152, 648)) {
		root->set_size(Size2i(1152, 648));
		set_test_margins(p_test_margins);
		container = make_container(root, p_rect);
		child = Object::cast_to<Control>(container->get_child(0));
		process_frame();
	}

	~TestScreen() {
		memdelete(container);
		ProjectSettings::get_singleton()->clear("debug/safe_area/test_margins");
		root->set_size(old_size);
		process_frame();
	}

	// Left, top, right, bottom.
	Vector4 get_margins() const {
		return Vector4(container->get_safe_margin(SIDE_LEFT), container->get_safe_margin(SIDE_TOP), container->get_safe_margin(SIDE_RIGHT), container->get_safe_margin(SIDE_BOTTOM));
	}
};

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-18: No gap where the screen reports no notch") {
	TestScreen screen{ Vector4i() };

	CHECK(screen.get_margins() == Vector4());
	CHECK(screen.child->get_rect() == Rect2(0, 0, 1152, 648));
}

#if defined(TOOLS_ENABLED) && !defined(ANDROID_ENABLED) && !defined(APPLE_EMBEDDED_ENABLED)

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-20: The test notch keeps the children clear") {
	TestScreen screen{ Vector4i(90, 0, 0, 40) };

	CHECK(screen.get_margins() == Vector4(90, 0, 0, 40));
	CHECK(screen.child->get_rect() == Rect2(90, 0, 1062, 608));

	SUBCASE("It follows the setting, a negative number counts as 0") {
		set_test_margins(Vector4i(-5, 10, 20, 0));
		process_frame();
		CHECK(SafeAreaContainer::get_test_margins() == Vector4i(0, 10, 20, 0));
		CHECK(screen.get_margins() == Vector4(0, 10, 20, 0));
		CHECK(screen.child->get_rect() == Rect2(0, 10, 1132, 638));
	}

	SUBCASE("The minimum size includes the distances") {
		screen.child->set_custom_minimum_size(Size2(100, 50));
		process_frame();
		CHECK(screen.container->get_combined_minimum_size() == Size2(190, 90));
	}
}

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-15: Only the chosen sides keep clear") {
	TestScreen screen{ Vector4i(10, 20, 30, 40) };
	CHECK(int64_t(screen.container->get_safe_sides()) == 15);

	screen.container->set_safe_sides(SafeAreaContainer::SAFE_SIDE_LEFT | SafeAreaContainer::SAFE_SIDE_TOP | SafeAreaContainer::SAFE_SIDE_RIGHT);
	process_frame();
	CHECK(screen.get_margins() == Vector4(10, 20, 30, 0));
	CHECK(screen.child->get_rect() == Rect2(10, 20, 1112, 628));

	// Bits that are no side are ignored.
	screen.container->set_safe_sides(int64_t(16 | SafeAreaContainer::SAFE_SIDE_BOTTOM));
	process_frame();
	CHECK(int64_t(screen.container->get_safe_sides()) == int64_t(SafeAreaContainer::SAFE_SIDE_BOTTOM));
	CHECK(screen.get_margins() == Vector4(0, 0, 0, 40));

	// Left is always the left edge of the screen.
	screen.container->set_safe_sides(SafeAreaContainer::SAFE_SIDE_LEFT);
	screen.container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	process_frame();
	CHECK(screen.get_margins() == Vector4(10, 0, 0, 0));
	CHECK(screen.child->get_rect() == Rect2(10, 0, 1142, 648));
}

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-16: Only the part that touches the notch moves") {
	SUBCASE("A dialog in the middle of the screen") {
		TestScreen screen(Vector4i(90, 30, 90, 40), Rect2(400, 200, 300, 200));
		CHECK(screen.get_margins() == Vector4());
		CHECK(screen.child->get_rect() == Rect2(0, 0, 300, 200));

		// Moved to the edge: it reaches 30 pixels into the covered strip.
		screen.container->set_position(Point2(60, 200));
		process_frame();
		CHECK(screen.get_margins() == Vector4(30, 0, 0, 0));

		screen.container->set_position(Point2(1152 - 300, 648 - 200));
		process_frame();
		CHECK(screen.get_margins() == Vector4(0, 0, 90, 40));
	}

	SUBCASE("One inside another adds no second gap") {
		TestScreen screen{ Vector4i(90, 0, 0, 40) };
		SafeAreaContainer *inner = memnew(SafeAreaContainer);
		screen.container->add_child(inner);
		process_frame();
		CHECK(inner->get_rect() == Rect2(90, 0, 1062, 608));
		for (int i = 0; i < 4; i++) {
			CHECK(inner->get_safe_margin(Side(i)) == 0.0f);
		}
	}

	SUBCASE("A SubViewport has no notch") {
		TestScreen screen{ Vector4i(90, 0, 0, 40) };
		SubViewport *viewport = memnew(SubViewport);
		screen.root->add_child(viewport);
		SafeAreaContainer *inside = TestScreen::make_container(viewport, Rect2(0, 0, 200, 200));
		process_frame();
		CHECK(inside->get_safe_margin(SIDE_LEFT) == 0.0f);
		memdelete(viewport);
	}
}

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-17: A new size of the window is followed") {
	TestScreen screen(Vector4i(0, 0, 50, 0), Rect2(0, 0, 600, 648));
	CHECK(screen.get_margins() == Vector4());

	// The container keeps its size, now the right edge of the window lies on it.
	screen.root->set_size(Size2i(620, 648));
	process_frame();
	CHECK(screen.get_margins() == Vector4(0, 0, 30, 0));
}

TEST_CASE("[SceneTree][SafeAreaContainer] The distance is in the units of the container") {
	TestScreen screen(Vector4i(90, 0, 0, 0), Rect2(0, 0, 576, 324));
	screen.container->set_scale(Size2(2, 2));
	process_frame();
	CHECK(screen.get_margins() == Vector4(45, 0, 0, 0));
}

#endif // TOOLS_ENABLED && !ANDROID_ENABLED && !APPLE_EMBEDDED_ENABLED

TEST_CASE("[SceneTree][SafeAreaContainer] REQ-21: An unknown side gives an error and 0") {
	SafeAreaContainer *container = memnew(SafeAreaContainer);
	ERR_PRINT_OFF;
	CHECK(container->get_safe_margin(Side(7)) == 0.0f);
	CHECK(container->get_safe_margin(Side(-1)) == 0.0f);
	ERR_PRINT_ON;
	memdelete(container);
}

} // namespace TestSafeAreaContainer
