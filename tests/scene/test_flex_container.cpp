/**************************************************************************/
/*  test_flex_container.cpp                                               */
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

TEST_FORCE_LINK(test_flex_container)

#include "scene/gui/flex_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestFlexContainer {

// Adds p_count children of the given minimum size. Gaps are 0 unless a test changes them.
static FlexContainer *make_container(const Size2 &p_size, int p_count, const Size2 &p_child_size) {
	FlexContainer *container = memnew(FlexContainer);
	SceneTree::get_singleton()->get_root()->add_child(container);
	container->set_gap(0);
	container->set_line_gap(0);
	for (int i = 0; i < p_count; i++) {
		Control *child = memnew(Control);
		child->set_custom_minimum_size(p_child_size);
		container->add_child(child);
	}
	container->set_size(p_size);
	SceneTree::get_singleton()->process(0);
	return container;
}

static Control *child_at(FlexContainer *p_container, int p_index) {
	return Object::cast_to<Control>(p_container->get_child(p_index));
}

TEST_CASE("[SceneTree][FlexContainer] Defaults and layout of a row") {
	FlexContainer *container = make_container(Size2(200, 100), 3, Size2(40, 20));

	CHECK(container->get_direction() == FlexContainer::DIRECTION_ROW);
	CHECK(container->get_wrap() == FlexContainer::WRAP_NONE);
	CHECK(container->get_justify() == FlexContainer::JUSTIFY_START);
	CHECK(container->get_align_items() == FlexContainer::ALIGN_STRETCH);
	CHECK(child_at(container, 0)->get_flex_shrink() == 1.0);
	CHECK(child_at(container, 0)->get_flex_basis() == -1.0);
	CHECK(child_at(container, 0)->get_flex_align_self() == Control::FLEX_ALIGN_AUTO);

	CHECK(child_at(container, 0)->get_rect() == Rect2(0, 0, 40, 100));
	CHECK(child_at(container, 1)->get_rect() == Rect2(40, 0, 40, 100));
	CHECK(child_at(container, 2)->get_rect() == Rect2(80, 0, 40, 100));
	CHECK(container->get_line_count() == 1);

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Justify") {
	FlexContainer *container = make_container(Size2(200, 100), 3, Size2(40, 20));

	SUBCASE("Center") {
		container->set_justify(FlexContainer::JUSTIFY_CENTER);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 40);
		CHECK(child_at(container, 2)->get_position().x == 120);
	}
	SUBCASE("End") {
		container->set_justify(FlexContainer::JUSTIFY_END);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 80);
		CHECK(child_at(container, 2)->get_position().x == 160);
	}
	SUBCASE("Space between") {
		container->set_justify(FlexContainer::JUSTIFY_SPACE_BETWEEN);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 0);
		CHECK(child_at(container, 1)->get_position().x == 80);
		CHECK(child_at(container, 2)->get_position().x == 160);
	}
	SUBCASE("Space evenly") {
		container->set_justify(FlexContainer::JUSTIFY_SPACE_EVENLY);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 20);
		CHECK(child_at(container, 1)->get_position().x == 80);
		CHECK(child_at(container, 2)->get_position().x == 140);
	}
	SUBCASE("Space around") {
		container->set_justify(FlexContainer::JUSTIFY_SPACE_AROUND);
		SceneTree::get_singleton()->process(0);
		// Free space 80: half a share (13.33) before the first child, a full share between children.
		CHECK(child_at(container, 0)->get_position().x == 13);
		CHECK(child_at(container, 1)->get_position().x == 80);
		CHECK(child_at(container, 2)->get_position().x == 147);
	}
	SUBCASE("Space between with one child falls back to start") {
		Control *second = child_at(container, 1);
		Control *third = child_at(container, 2);
		container->remove_child(second);
		container->remove_child(third);
		memdelete(second);
		memdelete(third);
		container->set_justify(FlexContainer::JUSTIFY_SPACE_BETWEEN);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 0);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Gap and minimum size") {
	FlexContainer *container = make_container(Size2(300, 100), 3, Size2(40, 20));
	container->set_gap(10);
	SceneTree::get_singleton()->process(0);

	CHECK(child_at(container, 1)->get_position().x == 50);
	CHECK(child_at(container, 2)->get_position().x == 100);
	CHECK(container->get_minimum_size() == Size2(140, 20));

	SUBCASE("A negative value removes the override") {
		CHECK(container->has_theme_constant_override("gap"));
		container->set_gap(-1);
		CHECK_FALSE(container->has_theme_constant_override("gap"));
		const int theme_value = container->get_gap();
		container->set_gap(theme_value + 3);
		CHECK(container->has_theme_constant_override("gap"));
		CHECK(container->get_gap() == theme_value + 3);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Grow") {
	FlexContainer *container = make_container(Size2(200, 100), 3, Size2(40, 20));

	SUBCASE("Expanding children share the free space by stretch ratio") {
		child_at(container, 0)->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		child_at(container, 1)->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_size().x == 80);
		CHECK(child_at(container, 1)->get_size().x == 80);
		CHECK(child_at(container, 2)->get_size().x == 40);
		CHECK(child_at(container, 2)->get_position().x == 160);
	}
	SUBCASE("Grow stops at the maximum size and the rest goes to the others") {
		child_at(container, 0)->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		child_at(container, 0)->set_custom_maximum_size(Size2(60, -1));
		child_at(container, 1)->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_size().x == 60);
		CHECK(child_at(container, 1)->get_size().x == 100);
	}
	SUBCASE("Justify has no effect when a child grows") {
		child_at(container, 0)->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		container->set_justify(FlexContainer::JUSTIFY_CENTER);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 0);
		CHECK(child_at(container, 2)->get_rect().get_end().x == 200);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Shrink and basis") {
	FlexContainer *container = make_container(Size2(120, 100), 3, Size2(20, 20));
	for (int i = 0; i < 3; i++) {
		child_at(container, i)->set_flex_basis(60);
	}
	SceneTree::get_singleton()->process(0);

	CHECK(child_at(container, 0)->get_size().x == 40);
	CHECK(child_at(container, 1)->get_size().x == 40);
	CHECK(child_at(container, 2)->get_size().x == 40);

	SUBCASE("A child with shrink 0 keeps its basis") {
		child_at(container, 2)->set_flex_shrink(0);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_size().x == 30);
		CHECK(child_at(container, 1)->get_size().x == 30);
		CHECK(child_at(container, 2)->get_size().x == 60);
	}
	SUBCASE("Children never shrink below their minimum size") {
		container->set_size(Size2(60, 100));
		child_at(container, 2)->set_flex_shrink(0);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_size().x == 20);
		CHECK(child_at(container, 1)->get_size().x == 20);
		CHECK(child_at(container, 2)->get_size().x == 60);
	}
	SUBCASE("Property values are clamped") {
		child_at(container, 0)->set_flex_shrink(-2);
		child_at(container, 0)->set_flex_basis(-5);
		CHECK(child_at(container, 0)->get_flex_shrink() == 0);
		CHECK(child_at(container, 0)->get_flex_basis() == -1);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Wrap") {
	FlexContainer *container = make_container(Size2(100, 200), 4, Size2(40, 20));
	container->set_gap(10);
	container->set_line_gap(5);
	container->set_wrap(FlexContainer::WRAP_WRAP);
	// Without wrap the minimum width (sum of all items) had grown the container: restore the size.
	container->set_size(Size2(100, 200));
	SceneTree::get_singleton()->process(0);

	CHECK(container->get_size() == Size2(100, 200));
	CHECK(container->get_line_count() == 2);
	CHECK(child_at(container, 0)->get_rect() == Rect2(0, 0, 40, 20));
	CHECK(child_at(container, 1)->get_rect() == Rect2(50, 0, 40, 20));
	CHECK(child_at(container, 2)->get_rect() == Rect2(0, 25, 40, 20));
	CHECK(child_at(container, 3)->get_rect() == Rect2(50, 25, 40, 20));
	CHECK(container->get_minimum_size().y == 45);

	SUBCASE("Justify applies per line") {
		container->set_justify(FlexContainer::JUSTIFY_END);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 10);
		CHECK(child_at(container, 3)->get_position().x == 60);
	}
	SUBCASE("Wrap reverse stacks lines from the cross end") {
		container->set_wrap(FlexContainer::WRAP_REVERSE);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().y == 180);
		CHECK(child_at(container, 2)->get_position().y == 155);
	}
	SUBCASE("Wrap reverse in right-to-left mirrors both axes") {
		container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		container->set_wrap(FlexContainer::WRAP_REVERSE);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position() == Point2(60, 180));
		CHECK(child_at(container, 1)->get_position() == Point2(10, 180));
	}
	SUBCASE("An item wider than the line gets its own line") {
		child_at(container, 1)->set_flex_basis(150);
		SceneTree::get_singleton()->process(0);
		CHECK(container->get_line_count() == 3);
		CHECK(child_at(container, 1)->get_size().x == 100);
	}
	SUBCASE("Without wrap a single line is used") {
		container->set_wrap(FlexContainer::WRAP_NONE);
		SceneTree::get_singleton()->process(0);
		CHECK(container->get_line_count() == 1);
		CHECK(child_at(container, 0)->get_position().y == 0);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Shrink redistributes after a minimum freeze") {
	FlexContainer *container = make_container(Size2(100, 50), 3, Size2(20, 20));
	child_at(container, 0)->set_custom_minimum_size(Size2(50, 20));
	for (int i = 0; i < 3; i++) {
		child_at(container, i)->set_flex_basis(60);
	}
	SceneTree::get_singleton()->process(0);

	// The first child freezes at its minimum, the others share the rest.
	CHECK(child_at(container, 0)->get_size().x == 50);
	CHECK(child_at(container, 1)->get_size().x == 25);
	CHECK(child_at(container, 2)->get_size().x == 25);

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Align items and align self") {
	FlexContainer *container = make_container(Size2(200, 100), 2, Size2(40, 20));

	SUBCASE("Stretch fills the cross axis") {
		CHECK(child_at(container, 0)->get_size().y == 100);
	}
	SUBCASE("Start, center, end") {
		container->set_align_items(FlexContainer::ALIGN_START);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_rect() == Rect2(0, 0, 40, 20));
		container->set_align_items(FlexContainer::ALIGN_CENTER);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_rect() == Rect2(0, 40, 40, 20));
		container->set_align_items(FlexContainer::ALIGN_END);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_rect() == Rect2(0, 80, 40, 20));
	}
	SUBCASE("align_self overrides align_items for one child") {
		container->set_align_items(FlexContainer::ALIGN_START);
		child_at(container, 1)->set_flex_align_self(Control::FLEX_ALIGN_END);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().y == 0);
		CHECK(child_at(container, 1)->get_position().y == 80);
		child_at(container, 1)->set_flex_align_self(Control::FLEX_ALIGN_STRETCH);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 1)->get_size().y == 100);
	}

	memdelete(container);
}

TEST_CASE("[SceneTree][FlexContainer] Direction") {
	FlexContainer *container = make_container(Size2(200, 100), 3, Size2(40, 20));

	SUBCASE("Row reverse starts at the right") {
		container->set_direction(FlexContainer::DIRECTION_ROW_REVERSE);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 160);
		CHECK(child_at(container, 1)->get_position().x == 120);
		CHECK(child_at(container, 2)->get_position().x == 80);
	}
	SUBCASE("Column") {
		container->set_direction(FlexContainer::DIRECTION_COLUMN);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_rect() == Rect2(0, 0, 200, 20));
		CHECK(child_at(container, 2)->get_rect() == Rect2(0, 40, 200, 20));
		container->set_justify(FlexContainer::JUSTIFY_END);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().y == 40);
	}
	SUBCASE("Column reverse starts at the bottom") {
		container->set_direction(FlexContainer::DIRECTION_COLUMN_REVERSE);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().y == 80);
		CHECK(child_at(container, 2)->get_position().y == 40);
	}
	SUBCASE("Row follows the right-to-left layout direction") {
		container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 160);
		CHECK(child_at(container, 2)->get_position().x == 80);
	}
	SUBCASE("Row reverse in right-to-left starts at the left") {
		container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		container->set_direction(FlexContainer::DIRECTION_ROW_REVERSE);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 0);
		CHECK(child_at(container, 1)->get_position().x == 40);
	}
	SUBCASE("Column mirrors the cross axis in right-to-left") {
		container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		container->set_direction(FlexContainer::DIRECTION_COLUMN);
		container->set_align_items(FlexContainer::ALIGN_START);
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position() == Point2(160, 0));
		CHECK(child_at(container, 1)->get_position() == Point2(160, 20));
	}
	SUBCASE("Hidden and non-Control children are skipped") {
		child_at(container, 1)->hide();
		container->add_child(memnew(Node));
		SceneTree::get_singleton()->process(0);
		CHECK(child_at(container, 0)->get_position().x == 0);
		CHECK(child_at(container, 2)->get_position().x == 40);
	}
	SUBCASE("Only the main axis allows expand") {
		CHECK(container->get_allowed_size_flags_horizontal().has(Control::SIZE_EXPAND));
		CHECK_FALSE(container->get_allowed_size_flags_vertical().has(Control::SIZE_EXPAND));
		container->set_direction(FlexContainer::DIRECTION_COLUMN);
		CHECK_FALSE(container->get_allowed_size_flags_horizontal().has(Control::SIZE_EXPAND));
		CHECK(container->get_allowed_size_flags_vertical().has(Control::SIZE_EXPAND));
	}

	memdelete(container);
}

} // namespace TestFlexContainer
