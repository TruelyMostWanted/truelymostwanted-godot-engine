/**************************************************************************/
/*  test_responsive_container.cpp                                         */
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

TEST_FORCE_LINK(test_responsive_container)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/popup.h"
#include "scene/gui/responsive_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

namespace TestResponsiveContainer {

static Ref<ResponsiveRule> make_rule(int p_min_width, float p_min_aspect_ratio = 0.0f, FlexContainer::DirectionMode p_direction = FlexContainer::DIRECTION_ROW) {
	Ref<ResponsiveRule> rule;
	rule.instantiate();
	rule->set_min_width(p_min_width);
	rule->set_min_aspect_ratio(p_min_aspect_ratio);
	rule->set_direction(p_direction);
	return rule;
}

static TypedArray<ResponsiveRule> make_list(const Vector<Ref<ResponsiveRule>> &p_rules) {
	TypedArray<ResponsiveRule> list;
	for (const Ref<ResponsiveRule> &rule : p_rules) {
		list.push_back(rule);
	}
	return list;
}

// A column without gaps with p_count children, the layout for the phone.
static ResponsiveContainer *make_column(int p_count, const Size2 &p_child_size) {
	ResponsiveContainer *container = memnew(ResponsiveContainer);
	container->set_direction(FlexContainer::DIRECTION_COLUMN);
	container->set_gap(0);
	container->set_line_gap(0);
	for (int i = 0; i < p_count; i++) {
		Control *child = memnew(Control);
		child->set_custom_minimum_size(p_child_size);
		container->add_child(child);
	}
	return container;
}

static void process_frame() {
	SceneTree::get_singleton()->process(0);
}

static void resize(Control *p_control, const Size2 &p_size) {
	p_control->set_size(p_size);
	process_frame();
}

static Rect2 child_rect(const Node *p_container, int p_index) {
	return Object::cast_to<Control>(p_container->get_child(p_index))->get_rect();
}

// The arguments of one emission of rule_changed.
static Array one_change(const Ref<ResponsiveRule> &p_rule) {
	Array arguments;
	arguments.push_back(p_rule.is_valid() ? Variant(p_rule) : Variant());
	Array emissions;
	emissions.push_back(arguments);
	return emissions;
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-1, REQ-6, REQ-11: A row when there is room, a column when not") {
	ResponsiveContainer *container = make_column(4, Size2(100, 40));
	const Ref<ResponsiveRule> wide = make_rule(600);
	container->set_rules(make_list({ wide }));
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(640, 200));
	CHECK(container->get_active_rule() == wide);
	CHECK(child_rect(container, 0) == Rect2(0, 0, 100, 200));
	CHECK(child_rect(container, 3) == Rect2(300, 0, 100, 200));
	// The own values are never overwritten.
	CHECK(container->get_direction() == FlexContainer::DIRECTION_COLUMN);

	// One pixel below the limit, at the new places after one frame.
	resize(container, Size2(599, 200));
	CHECK(container->get_active_rule().is_null());
	CHECK(child_rect(container, 0) == Rect2(0, 0, 599, 40));
	CHECK(child_rect(container, 3) == Rect2(0, 120, 599, 40));

	resize(container, Size2(600, 200));
	CHECK(container->get_active_rule() == wide);

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-6: Without rules it is a normal FlexContainer") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	container->set_direction(FlexContainer::DIRECTION_ROW);
	container->set_gap(10);
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(300, 50));
	CHECK(container->get_active_rule().is_null());
	CHECK(container->get_combined_minimum_size() == Size2(210, 40));
	CHECK(child_rect(container, 1) == Rect2(110, 0, 100, 50));

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-2: The own width counts, also in a sidebar") {
	HBoxContainer *screen = memnew(HBoxContainer);
	screen->add_theme_constant_override("separation", 0);
	Control *map = memnew(Control);
	map->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	screen->add_child(map);
	ResponsiveContainer *tools = make_column(3, Size2(50, 40));
	tools->set_custom_minimum_size(Size2(160, 0));
	tools->set_rules(make_list({ make_rule(400) }));
	screen->add_child(tools);
	SceneTree::get_singleton()->get_root()->add_child(screen);

	resize(screen, Size2(1600, 300));
	CHECK(tools->get_size().width == 160);
	CHECK(tools->get_active_rule().is_null());

	// The player drags the sidebar wider.
	tools->set_custom_minimum_size(Size2(400, 0));
	process_frame();
	CHECK(tools->get_active_rule().is_valid());

	memdelete(screen);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-3: The aspect ratio of the window counts") {
	SubViewport *viewport = memnew(SubViewport);
	viewport->set_size(Size2i(900, 1600));
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> sideways = make_rule(0, 1.0f);
	container->set_rules(make_list({ sideways }));
	viewport->add_child(container);
	SceneTree::get_singleton()->get_root()->add_child(viewport);

	resize(container, Size2(500, 300));
	CHECK(container->get_active_rule().is_null());

	// Only the window changes, the container keeps its size.
	viewport->set_size(Size2i(900, 900));
	process_frame();
	CHECK(container->get_active_rule() == sideways);

	viewport->set_size(Size2i(899, 900));
	process_frame();
	CHECK(container->get_active_rule().is_null());

	memdelete(viewport);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-3: A new shape of the window is followed when the viewport keeps its size") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_size = root->get_size();
	const Size2i old_scale_size = root->get_content_scale_size();
	const Window::ContentScaleMode old_scale_mode = root->get_content_scale_mode();
	const Window::ContentScaleAspect old_scale_aspect = root->get_content_scale_aspect();
	root->set_content_scale_size(Size2i(400, 300));
	root->set_content_scale_mode(Window::CONTENT_SCALE_MODE_VIEWPORT);
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_IGNORE);
	root->set_size(Size2i(600, 1200));

	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> sideways = make_rule(0, 1.0f);
	container->set_rules(make_list({ sideways }));
	root->add_child(container);
	resize(container, Size2(400, 300));
	CHECK(container->get_active_rule().is_null());

	// The phone is turned, the viewport stays at 400 x 300.
	SIGNAL_WATCH(root, "size_changed");
	root->set_size(Size2i(1200, 600));
	process_frame();
	SIGNAL_CHECK_FALSE("size_changed");
	CHECK(container->get_active_rule() == sideways);

	root->set_size(Size2i(600, 1200));
	process_frame();
	CHECK(container->get_active_rule().is_null());
	SIGNAL_UNWATCH(root, "size_changed");

	memdelete(container);
	root->set_content_scale_aspect(old_scale_aspect);
	root->set_content_scale_mode(old_scale_mode);
	root->set_content_scale_size(old_scale_size);
	root->set_size(old_size);
	process_frame();
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-3: Black bars around the picture do not count") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Size2i old_size = root->get_size();
	const Size2i old_scale_size = root->get_content_scale_size();
	const Window::ContentScaleMode old_scale_mode = root->get_content_scale_mode();
	const Window::ContentScaleAspect old_scale_aspect = root->get_content_scale_aspect();
	const Window::ContentScaleStretch old_scale_stretch = root->get_content_scale_stretch();
	const float picture_ratio = 16.0f / 9.0f;
	root->set_content_scale_size(Size2i(1600, 900));
	root->set_content_scale_mode(Window::CONTENT_SCALE_MODE_CANVAS_ITEMS);
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP);
	root->set_size(Size2i(1600, 900));

	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> sideways = make_rule(0, picture_ratio);
	container->set_rules(make_list({ sideways }));
	root->add_child(container);
	resize(container, Size2(500, 300));
	CHECK(container->get_active_rule() == sideways);

	// High and narrow, with bars above and below. The height of the picture is no whole number.
	root->set_size(Size2i(601, 1200));
	process_frame();
	CHECK(container->get_active_rule() == sideways);

	// The same window without bars.
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_EXPAND);
	process_frame();
	CHECK(container->get_active_rule().is_null());

	// These two have bars on one axis only.
	root->set_size(Size2i(600, 1200));
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP_WIDTH);
	CHECK(container->get_window_aspect_ratio() == 0.5f);
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP_HEIGHT);
	CHECK(container->get_window_aspect_ratio() == picture_ratio);
	root->set_size(Size2i(2000, 500));
	CHECK(container->get_window_aspect_ratio() == 4.0f);
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP_WIDTH);
	CHECK(container->get_window_aspect_ratio() == picture_ratio);

	// Ignore has bars only if the picture grows in whole steps.
	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_IGNORE);
	CHECK(container->get_window_aspect_ratio() == 4.0f);
	root->set_content_scale_stretch(Window::CONTENT_SCALE_STRETCH_INTEGER);
	CHECK(container->get_window_aspect_ratio() == picture_ratio);

	root->set_content_scale_aspect(Window::CONTENT_SCALE_ASPECT_KEEP);
	root->set_content_scale_mode(Window::CONTENT_SCALE_MODE_DISABLED);
	CHECK(container->get_window_aspect_ratio() == 4.0f);

	memdelete(container);
	root->set_content_scale_stretch(old_scale_stretch);
	root->set_content_scale_aspect(old_scale_aspect);
	root->set_content_scale_mode(old_scale_mode);
	root->set_content_scale_size(old_scale_size);
	root->set_size(old_size);
	process_frame();
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-4: The highest limit that is reached wins, in any order") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	SceneTree::get_singleton()->get_root()->add_child(container);
	const Ref<ResponsiveRule> from_600 = make_rule(600);
	const Ref<ResponsiveRule> from_1000 = make_rule(1000);

	for (const TypedArray<ResponsiveRule> &rules : { make_list({ from_600, from_1000 }), make_list({ from_1000, from_600 }) }) {
		container->set_rules(rules);
		CHECK(container->find_rule(1200, 1.0f) == from_1000);
		CHECK(container->find_rule(1000, 1.0f) == from_1000);
		CHECK(container->find_rule(999, 1.0f) == from_600);
		CHECK(container->find_rule(599, 1.0f).is_null());
	}

	// The width counts before the aspect ratio, and both limits have to be reached.
	const Ref<ResponsiveRule> from_600_sideways = make_rule(600, 1.5f);
	const Ref<ResponsiveRule> sideways = make_rule(0, 1.7f);
	container->set_rules(make_list({ sideways, from_600, from_600_sideways }));
	CHECK(container->find_rule(700, 1.8f) == from_600_sideways);
	CHECK(container->find_rule(700, 1.4f) == from_600);
	CHECK(container->find_rule(500, 1.8f) == sideways);

	// Same limits: the upper one.
	const Ref<ResponsiveRule> same = make_rule(600);
	container->set_rules(make_list({ same, from_600 }));
	CHECK(container->find_rule(700, 1.0f) == same);

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-5: A layout without room for its content is skipped") {
	ResponsiveContainer *container = make_column(4, Size2(100, 40));
	const Ref<ResponsiveRule> row = make_rule(300);
	row->set_gap(20);
	const Ref<ResponsiveRule> lines = make_rule(200);
	lines->set_wrap(FlexContainer::WRAP_WRAP);
	container->set_rules(make_list({ row, lines }));
	SceneTree::get_singleton()->get_root()->add_child(container);

	// The row needs 4 x 100 + 3 x 20 = 460.
	resize(container, Size2(460, 300));
	CHECK(container->get_active_rule() == row);
	resize(container, Size2(459, 300));
	CHECK(container->get_active_rule() == lines);

	// A longer translation, the size stays.
	resize(container, Size2(460, 300));
	Object::cast_to<Control>(container->get_child(0))->set_custom_minimum_size(Size2(101, 40));
	process_frame();
	CHECK(container->get_active_rule() == lines);

	// A hidden child needs no room.
	Object::cast_to<Control>(container->get_child(0))->hide();
	process_frame();
	CHECK(container->get_active_rule() == row);

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-5: A layout without room is left, also after a second change in one frame") {
	ResponsiveContainer *container = make_column(3, Size2(100, 40));
	const Ref<ResponsiveRule> row = make_rule(300);
	container->set_rules(make_list({ row }));
	Control *child = Object::cast_to<Control>(container->get_child(0));
	child->set_custom_minimum_size(Size2(250, 40));
	SceneTree::get_singleton()->get_root()->add_child(container);
	resize(container, Size2(400, 200));
	process_frame();
	REQUIRE(container->get_active_rule().is_null());

	// Every flush sorts, all in the same frame.
	child->set_custom_minimum_size(Size2(100, 40));
	MessageQueue::get_singleton()->flush();
	CHECK(container->get_active_rule() == row);
	child->set_custom_minimum_size(Size2(250, 40));
	MessageQueue::get_singleton()->flush();
	CHECK(container->get_active_rule().is_null());
	CHECK(child_rect(container, 1) == Rect2(0, 40, 400, 40));

	// It was left in this frame, so it waits for a change in a later one.
	child->set_custom_minimum_size(Size2(100, 40));
	MessageQueue::get_singleton()->flush();
	CHECK(container->get_active_rule().is_null());
	process_frame();
	child->set_custom_minimum_size(Size2(90, 40));
	process_frame();
	CHECK(container->get_active_rule() == row);

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-7: The rule sets the whole layout, -1 takes the gap of the container") {
	ResponsiveContainer *container = make_column(3, Size2(100, 40));
	container->set_gap(6);
	container->set_line_gap(8);
	const Ref<ResponsiveRule> rule = make_rule(0);
	rule->set_wrap(FlexContainer::WRAP_WRAP);
	rule->set_justify(FlexContainer::JUSTIFY_END);
	rule->set_align_items(FlexContainer::ALIGN_START);
	container->set_rules(make_list({ rule }));
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(250, 200));
	CHECK(child_rect(container, 0) == Rect2(44, 0, 100, 40));
	CHECK(child_rect(container, 1) == Rect2(150, 0, 100, 40));
	CHECK(child_rect(container, 2) == Rect2(150, 48, 100, 40));

	// A change inside the rule counts in the same frame.
	rule->set_gap(20);
	rule->set_line_gap(0);
	process_frame();
	CHECK(child_rect(container, 0) == Rect2(30, 0, 100, 40));
	CHECK(child_rect(container, 2) == Rect2(150, 40, 100, 40));

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-8: The layout changes once per new size") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> wide = make_rule(600);
	container->set_rules(make_list({ wide }));
	SceneTree::get_singleton()->get_root()->add_child(container);
	resize(container, Size2(500, 100));
	SIGNAL_WATCH(container, "rule_changed");

	resize(container, Size2(600, 100));
	SIGNAL_CHECK("rule_changed", one_change(wide));
	process_frame();
	SIGNAL_CHECK_FALSE("rule_changed");

	// Dragging back and forth over the limit is no swinging.
	resize(container, Size2(592, 100));
	SIGNAL_CHECK("rule_changed", one_change(Ref<ResponsiveRule>()));
	resize(container, Size2(600, 100));
	SIGNAL_CHECK("rule_changed", one_change(wide));

	SIGNAL_UNWATCH(container, "rule_changed");
	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-8: The narrower layout stays when a scroll bar makes the width swing") {
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	// Turned round: the wide layout is the high one. It needs the bar, and with the bar its limit is not reached.
	ResponsiveContainer *container = make_column(4, Size2(100, 50));
	container->set_direction(FlexContainer::DIRECTION_ROW);
	container->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	const Ref<ResponsiveRule> high = make_rule(600, 0.0f, FlexContainer::DIRECTION_COLUMN);
	container->set_rules(make_list({ high }));
	scroll->add_child(container);
	SceneTree::get_singleton()->get_root()->add_child(scroll);

	resize(scroll, Size2(600, 120));
	CHECK(container->get_active_rule().is_null());
	process_frame();
	CHECK(container->get_active_rule().is_null());
	CHECK(container->get_size().width == 600);

	// A third width: the limit is reached with and without the bar.
	resize(scroll, Size2(700, 120));
	CHECK(container->get_active_rule() == high);
	process_frame();
	CHECK(container->get_active_rule() == high);

	memdelete(scroll);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-8: Dragged there and back over two frames is no swinging") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> wide = make_rule(600);
	container->set_rules(make_list({ wide }));
	SceneTree::get_singleton()->get_root()->add_child(container);
	resize(container, Size2(600, 100));
	resize(container, Size2(500, 100));
	REQUIRE(container->get_active_rule().is_null());

	// The next frame starts with a physics step, which sorts before process_frame.
	container->set_size(Size2(600, 100));
	SceneTree::get_singleton()->physics_process(0);
	CHECK(container->get_active_rule() == wide);
	process_frame();
	CHECK(container->get_active_rule() == wide);

	memdelete(container);
}

static int popup_sorts = 0;

static void count_popup_sort(Window *p_popup) {
	popup_sorts++;
	if (popup_sorts > 20) {
		p_popup->set_wrap_controls(false); // Ends an endless sort, so the test fails instead of hanging.
	}
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-8: In an open popup it comes to rest") {
	PopupPanel *popup = memnew(PopupPanel);
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	container->set_rules(make_list({ make_rule(150) }));
	popup->add_child(container);
	SceneTree::get_singleton()->get_root()->add_child(popup);
	popup_sorts = 0;
	container->connect("sort_children", callable_mp_static(&count_popup_sort).bind(popup));

	popup->popup();
	process_frame();
	REQUIRE(popup->is_visible());
	CHECK(popup_sorts > 0);
	CHECK(popup_sorts <= 10);

	popup_sorts = 0;
	process_frame();
	CHECK(popup_sorts == 0);

	// A new size still sorts, and comes to rest too.
	popup->set_size(popup->get_size() + Size2i(50, 50));
	process_frame();
	CHECK(popup_sorts > 0);
	CHECK(popup_sorts <= 10);

	memdelete(popup);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-9: It can always get as narrow as its narrowest layout") {
	ResponsiveContainer *container = make_column(4, Size2(100, 40));
	const Ref<ResponsiveRule> wide = make_rule(0);
	container->set_rules(make_list({ wide }));
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(640, 200));
	REQUIRE(container->get_active_rule() == wide);
	// The height is the one of the row.
	CHECK(container->get_combined_minimum_size() == Size2(100, 40));
	CHECK(container->get_bound_desired_size() == Size2(100, 40));

	resize(container, Size2(10, 200));
	CHECK(container->get_active_rule().is_null());
	CHECK(container->get_size().width == 100);
	CHECK(container->get_combined_minimum_size() == Size2(100, 160));

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-10: The children stay the same nodes and keep the focus") {
	ResponsiveContainer *container = make_column(0, Size2());
	container->set_rules(make_list({ make_rule(600) }));
	Button *first = memnew(Button);
	Button *second = memnew(Button);
	second->set_text("Go");
	container->add_child(first);
	container->add_child(second);
	SceneTree::get_singleton()->get_root()->add_child(container);
	resize(container, Size2(640, 200));
	second->grab_focus();
	REQUIRE(second->has_focus());

	resize(container, Size2(300, 200));
	CHECK(container->get_active_rule().is_null());
	CHECK(container->get_child(0) == first);
	CHECK(container->get_child(1) == second);
	CHECK(second->has_focus());
	CHECK(second->get_text() == "Go");

	memdelete(container);
}

static Vector<Rect2> places_in_signal;

static void record_place(const Ref<ResponsiveRule> &p_rule, Node *p_container) {
	places_in_signal.push_back(child_rect(p_container, 1));
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-12: A script hears and asks which rule applies") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> wide = make_rule(600, 1.0f);
	const Ref<ResponsiveRule> middle = make_rule(300);
	container->set_rules(make_list({ middle }));
	container->set_size(Size2(640, 200));
	SIGNAL_WATCH(container, "rule_changed");
	container->connect("rule_changed", callable_mp_static(&record_place).bind(container));
	places_in_signal.clear();

	SceneTree::get_singleton()->get_root()->add_child(container);
	CHECK_MESSAGE(container->get_active_rule().is_null(), "Before the end of the first frame no rule applies.");
	process_frame();
	SIGNAL_CHECK("rule_changed", one_change(middle));
	REQUIRE(places_in_signal.size() == 1);
	CHECK_MESSAGE(places_in_signal[0] == Rect2(100, 0, 100, 200), "The children have their new places.");

	SUBCASE("Not while it is hidden") {
		container->hide();
		resize(container, Size2(200, 200));
		SIGNAL_CHECK_FALSE("rule_changed");
		container->show();
		process_frame();
		SIGNAL_CHECK("rule_changed", one_change(Ref<ResponsiveRule>()));
	}

	SUBCASE("A removed rule does not apply any more") {
		container->set_rules(TypedArray<ResponsiveRule>());
		process_frame();
		CHECK(container->get_active_rule().is_null());
		SIGNAL_CHECK("rule_changed", one_change(Ref<ResponsiveRule>()));
	}

	SUBCASE("find_rule() changes nothing") {
		container->set_rules(make_list({ wide, middle }));
		process_frame();
		SIGNAL_DISCARD("rule_changed");
		const Ref<ResponsiveRule> before = container->get_active_rule();
		CHECK(container->find_rule(1152, 1.78f) == wide);
		CHECK(container->find_rule(1152, 0.45f) == middle);
		CHECK(container->find_rule(299, 1.78f).is_null());

		ERR_PRINT_OFF;
		CHECK(container->find_rule(-1, 1.0f).is_null());
		CHECK(container->find_rule(1152, -1.0f).is_null());
		CHECK(container->find_rule(1152, float(Math::NaN)).is_null());
		CHECK(container->find_rule(1152, float(Math::INF)).is_null());
		ERR_PRINT_ON;

		process_frame();
		CHECK(container->get_active_rule() == before);
		SIGNAL_CHECK_FALSE("rule_changed");
	}

	SUBCASE("The list is a copy") {
		TypedArray<ResponsiveRule> list = container->get_rules();
		list.clear();
		CHECK(container->get_rules().size() == 1);
	}

	SIGNAL_UNWATCH(container, "rule_changed");
	memdelete(container);
	places_in_signal.clear();
}

static int toggle_count = 0;

// The worst script: with the rule it adds something that has no room, without the rule it takes it away.
static void toggle_child(const Ref<ResponsiveRule> &p_rule, Control *p_child) {
	toggle_count++;
	p_child->set_visible(p_rule.is_valid());
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-8, REQ-12: A script that changes the children gets one more check, not a loop") {
	ResponsiveContainer *container = make_column(3, Size2(100, 40));
	container->set_rules(make_list({ make_rule(300) }));
	Control *extra = Object::cast_to<Control>(container->get_child(2));
	extra->set_custom_minimum_size(Size2(250, 40));
	extra->hide();
	toggle_count = 0;
	container->connect("rule_changed", callable_mp_static(&toggle_child).bind(extra));
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(400, 200));
	CHECK(toggle_count == 2);
	CHECK(container->get_active_rule().is_null());
	process_frame();
	CHECK(toggle_count == 2);

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-13: A change of a shared rule reaches every container in the same frame") {
	const Ref<ResponsiveRule> shared = make_rule(600);
	ResponsiveContainer *containers[2];
	for (ResponsiveContainer *&container : containers) {
		container = make_column(2, Size2(100, 40));
		container->set_rules(make_list({ shared }));
		SceneTree::get_singleton()->get_root()->add_child(container);
		container->set_size(Size2(500, 100));
	}
	process_frame();
	CHECK(containers[0]->get_active_rule().is_null());
	CHECK(containers[1]->get_active_rule().is_null());

	shared->set_min_width(500);
	process_frame();
	CHECK(containers[0]->get_active_rule() == shared);
	CHECK(containers[1]->get_active_rule() == shared);

	memdelete(containers[0]);
	memdelete(containers[1]);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-21: Wrong use gives a warning in the scene dock") {
	VBoxContainer *parent = memnew(VBoxContainer);
	ResponsiveContainer *container = make_column(1, Size2(100, 40));
	parent->add_child(container);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	CHECK(container->get_configuration_warnings().is_empty());

	container->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
	CHECK_MESSAGE(container->get_configuration_warnings().is_empty(), "Without rules it needs no room to grow.");

	container->set_rules(make_list({ make_rule(600), make_rule(600), Ref<ResponsiveRule>() }));
	const PackedStringArray warnings = container->get_configuration_warnings();
	REQUIRE(warnings.size() == 3);
	CHECK(warnings[0] == "Rules 0 and 1 have the same limits. Only rule 0 can apply.");
	CHECK(warnings[1] == "Rule 2 is empty.");
	CHECK(warnings[2] == "This container is as narrow as its content, so a wider layout can never apply. Set its horizontal size to Fill.");

	// An empty rule is skipped, also while the game runs.
	CHECK(container->find_rule(700, 1.0f) == Ref<ResponsiveRule>(container->get_rules()[0]));

	container->set_h_size_flags(Control::SIZE_FILL);
	container->set_rules(make_list({ make_rule(600), make_rule(600, 1.0f) }));
	CHECK(container->get_configuration_warnings().is_empty());

	memdelete(parent);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-22: A row of a rule starts on the right in a language that is read from right to left") {
	ResponsiveContainer *container = make_column(2, Size2(100, 40));
	container->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	container->set_rules(make_list({ make_rule(300) }));
	SceneTree::get_singleton()->get_root()->add_child(container);

	resize(container, Size2(400, 100));
	CHECK(child_rect(container, 0) == Rect2(300, 0, 100, 100));
	CHECK(child_rect(container, 1) == Rect2(200, 0, 100, 100));

	memdelete(container);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-26: One inside another, each by its own width and in the same frame") {
	// Like the inventory of the guide: cards and details.
	ResponsiveContainer *layout = make_column(0, Size2());
	const Ref<ResponsiveRule> beside = make_rule(800);
	layout->set_rules(make_list({ beside }));
	FlexContainer *cards = memnew(FlexContainer);
	Control *card = memnew(Control);
	card->set_custom_minimum_size(Size2(100, 40));
	cards->add_child(card);
	cards->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	layout->add_child(cards);
	ResponsiveContainer *details = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> row = make_rule(420);
	details->set_rules(make_list({ row }));
	details->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	layout->add_child(details);
	SceneTree::get_singleton()->get_root()->add_child(layout);

	resize(layout, Size2(1000, 400));
	CHECK(layout->get_active_rule() == beside);
	CHECK(details->get_size().width == 500);
	CHECK(details->get_active_rule() == row);

	// Side by side, but each half is too narrow for the inner row.
	resize(layout, Size2(800, 400));
	CHECK(layout->get_active_rule() == beside);
	CHECK(details->get_size().width == 400);
	CHECK(details->get_active_rule().is_null());

	// Both change at once: below each other, the details get the whole width.
	resize(layout, Size2(700, 400));
	CHECK(layout->get_active_rule().is_null());
	CHECK(details->get_size().width == 700);
	CHECK(details->get_active_rule() == row);

	resize(layout, Size2(400, 400));
	CHECK(layout->get_active_rule().is_null());
	CHECK(details->get_active_rule().is_null());

	// The outer one asks only for the narrowest width of the inner one.
	CHECK(layout->get_combined_minimum_size().width == 100);

	memdelete(layout);
}

TEST_CASE("[SceneTree][ResponsiveContainer] REQ-26: Inside a FlexContainer") {
	FlexContainer *outer = memnew(FlexContainer);
	ResponsiveContainer *inner = make_column(2, Size2(100, 40));
	const Ref<ResponsiveRule> row = make_rule(300);
	inner->set_rules(make_list({ row }));
	outer->add_child(inner);
	SceneTree::get_singleton()->get_root()->add_child(outer);

	resize(outer, Size2(600, 200));
	CHECK_MESSAGE(inner->get_size().width == 100, "Without Expand it gets the width of its narrowest layout.");
	CHECK(inner->get_active_rule().is_null());

	inner->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	process_frame();
	CHECK(inner->get_size().width == 600);
	CHECK(inner->get_active_rule() == row);

	memdelete(outer);
}

TEST_CASE("[SceneTree][ResponsiveContainer] Expand is offered for every direction in use") {
	ResponsiveContainer *container = memnew(ResponsiveContainer);
	container->set_direction(FlexContainer::DIRECTION_COLUMN);
	CHECK_FALSE(container->get_allowed_size_flags_horizontal().has(Control::SIZE_EXPAND));
	CHECK(container->get_allowed_size_flags_vertical().has(Control::SIZE_EXPAND));

	container->set_rules(make_list({ make_rule(600), Ref<ResponsiveRule>() }));
	CHECK(container->get_allowed_size_flags_horizontal().has(Control::SIZE_EXPAND));
	CHECK(container->get_allowed_size_flags_vertical().has(Control::SIZE_EXPAND));

	memdelete(container);
}

} // namespace TestResponsiveContainer
