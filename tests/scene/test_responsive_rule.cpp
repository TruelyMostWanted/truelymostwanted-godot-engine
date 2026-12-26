/**************************************************************************/
/*  test_responsive_rule.cpp                                              */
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

TEST_FORCE_LINK(test_responsive_rule)

#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/responsive_rule.h"
#include "tests/signal_watcher.h"

namespace TestResponsiveRule {

TEST_CASE("[ResponsiveRule] Defaults") {
	Ref<ResponsiveRule> rule;
	rule.instantiate();

	CHECK(ClassDB::class_exists("ResponsiveRule"));
	CHECK(rule->get_min_width() == 0);
	CHECK(rule->get_min_aspect_ratio() == 0.0f);
	CHECK(rule->get_direction() == FlexContainer::DIRECTION_ROW);
	CHECK(rule->get_wrap() == FlexContainer::WRAP_NONE);
	CHECK(rule->get_justify() == FlexContainer::JUSTIFY_START);
	CHECK(rule->get_align_items() == FlexContainer::ALIGN_STRETCH);
	CHECK(rule->get_gap() == -1);
	CHECK(rule->get_line_gap() == -1);
}

TEST_CASE("[ResponsiveRule] REQ-7: It holds a whole layout and tells every change once") {
	Ref<ResponsiveRule> rule;
	rule.instantiate();
	SIGNAL_WATCH(rule.ptr(), CoreStringName(changed));

	struct Value {
		const char *name;
		Variant value;
	};
	const Value values[] = {
		{ "min_width", 600 },
		{ "min_aspect_ratio", 1.5 },
		{ "direction", FlexContainer::DIRECTION_COLUMN_REVERSE },
		{ "wrap", FlexContainer::WRAP_REVERSE },
		{ "justify", FlexContainer::JUSTIFY_SPACE_EVENLY },
		{ "align_items", FlexContainer::ALIGN_START },
		{ "gap", 16 },
		{ "line_gap", 8 },
	};
	for (const Value &value : values) {
		CAPTURE(value.name);
		rule->set(value.name, value.value);
		CHECK(rule->get(value.name) == value.value);
		SIGNAL_CHECK(CoreStringName(changed), { {} });

		rule->set(value.name, value.value);
		SIGNAL_CHECK_FALSE(CoreStringName(changed));
	}

	SIGNAL_UNWATCH(rule.ptr(), CoreStringName(changed));
}

TEST_CASE("[ResponsiveRule] REQ-7: Every negative gap means the gap of the container") {
	Ref<ResponsiveRule> rule;
	rule.instantiate();
	rule->set_gap(4);
	rule->set_line_gap(4);

	rule->set_gap(-20);
	rule->set_line_gap(-1);
	CHECK(rule->get_gap() == -1);
	CHECK(rule->get_line_gap() == -1);

	rule->set_gap(0);
	CHECK(rule->get_gap() == 0);
}

TEST_CASE("[ResponsiveRule] REQ-21: A wrong number changes nothing") {
	Ref<ResponsiveRule> rule;
	rule.instantiate();
	rule->set_min_width(600);
	rule->set_min_aspect_ratio(1.5f);
	rule->set_direction(FlexContainer::DIRECTION_COLUMN);
	rule->set_wrap(FlexContainer::WRAP_WRAP);
	rule->set_justify(FlexContainer::JUSTIFY_CENTER);
	rule->set_align_items(FlexContainer::ALIGN_END);
	SIGNAL_WATCH(rule.ptr(), CoreStringName(changed));

	ERR_PRINT_OFF;
	rule->set_min_width(-600);
	rule->set_min_aspect_ratio(-1.0f);
	rule->set_min_aspect_ratio(float(Math::NaN));
	rule->set_min_aspect_ratio(float(Math::INF));
	// By name, as a script does it.
	for (const char *name : { "direction", "wrap", "justify", "align_items" }) {
		rule->set(name, -1);
		rule->set(name, 6);
	}
	ERR_PRINT_ON;

	CHECK(rule->get_min_width() == 600);
	CHECK(rule->get_min_aspect_ratio() == 1.5f);
	CHECK(rule->get_direction() == FlexContainer::DIRECTION_COLUMN);
	CHECK(rule->get_wrap() == FlexContainer::WRAP_WRAP);
	CHECK(rule->get_justify() == FlexContainer::JUSTIFY_CENTER);
	CHECK(rule->get_align_items() == FlexContainer::ALIGN_END);
	SIGNAL_CHECK_FALSE(CoreStringName(changed));

	SIGNAL_UNWATCH(rule.ptr(), CoreStringName(changed));
}

// Hands in a layout that is not made of its own properties.
class OtherLayoutContainer : public FlexContainer {
	GDSOFTCLASS(OtherLayoutContainer, FlexContainer);

protected:
	virtual FlexLayout _get_used_layout() const override {
		FlexLayout layout;
		layout.direction = DIRECTION_COLUMN;
		layout.gap = 10;
		return layout;
	}
};

TEST_CASE("[SceneTree][ResponsiveRule] REQ-7: FlexContainer places and measures with a layout that is not its own") {
	OtherLayoutContainer *container = memnew(OtherLayoutContainer);
	SceneTree::get_singleton()->get_root()->add_child(container);
	for (int i = 0; i < 2; i++) {
		Control *child = memnew(Control);
		child->set_custom_minimum_size(Size2(40, 20));
		container->add_child(child);
	}
	container->set_size(Size2(200, 100));
	SceneTree::get_singleton()->process(0);

	CHECK(container->get_direction() == FlexContainer::DIRECTION_ROW);
	CHECK(container->get_combined_minimum_size() == Size2(40, 50));
	CHECK(Object::cast_to<Control>(container->get_child(0))->get_rect() == Rect2(0, 0, 200, 20));
	CHECK(Object::cast_to<Control>(container->get_child(1))->get_rect() == Rect2(0, 30, 200, 20));

	memdelete(container);
}

} // namespace TestResponsiveRule
