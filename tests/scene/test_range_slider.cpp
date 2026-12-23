/**************************************************************************/
/*  test_range_slider.cpp                                                 */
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

TEST_FORCE_LINK(test_range_slider)

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/range_slider.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/theme.h"
#include "servers/display/accessibility_server_dummy.h"
#include "tests/display_server_mock.h"

namespace TestRangeSlider {

static bool is_standing(const Object *p_slider) {
	return Object::cast_to<VRangeSlider>(p_slider) != nullptr;
}

// A slider at the corner of the window, on which one value of 0 to 100 is 2 pixels long. Writes down its signals.
template <typename T>
class TestSlider : public T {
public:
	void _started() { log += this->is_dragging() ? "started " : "started-too-early "; }
	void _ended(bool p_changed) { log += String(this->is_dragging() ? "ended-too-early" : "ended") + (p_changed ? "=changed " : "=same "); }

	String log;

	String take_log() {
		const String taken = log.strip_edges();
		log = String();
		return taken;
	}

	// The center of a handle with this value, in the window. From right to left, the slider itself is at the other side of its parent.
	Point2 at(double p_value) const {
		const double half = this->get_theme_icon("grabber", "HSlider")->get_width() / 2.0;
		const bool vertical = is_standing(this);
		const double along = half + 2.0 * (vertical || this->is_layout_rtl() ? 100.0 - p_value : p_value);
		return this->get_global_position() + (vertical ? Point2(this->get_size().x / 2.0, along) : Point2(along, this->get_size().y / 2.0));
	}
};

// Not in the constructor: there, the theme cannot be read yet.
template <typename T>
static TestSlider<T> *make_slider(Node *p_parent = SceneTree::get_singleton()->get_root()) {
	TestSlider<T> *slider = memnew(TestSlider<T>);
	p_parent->add_child(slider);
	const double length = 200.0 + slider->get_theme_icon("grabber", "HSlider")->get_width();
	slider->set_size(Size2(length, length).min(is_standing(slider) ? Size2(0, length) : Size2(length, 0)));
	slider->connect("drag_started", callable_mp(slider, &TestSlider<T>::_started));
	slider->connect("drag_ended", callable_mp(slider, &TestSlider<T>::_ended));
	MessageQueue::get_singleton()->flush();
	return slider;
}

static void check_values(const Interval *p_slider, double p_lower, double p_upper) {
	CHECK_EQ(p_slider->get_lower_value(), p_lower);
	CHECK_EQ(p_slider->get_upper_value(), p_upper);
}

static void press(const Point2 &p_position) {
	SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
}

static void move(const Point2 &p_position) {
	SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::LEFT, Key::NONE);
}

static void release(const Point2 &p_position) {
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
}

static void drag(const Point2 &p_from, const Point2 &p_to) {
	press(p_from);
	move(p_to);
	release(p_to);
}

static void wheel(const Point2 &p_position, MouseButton p_button) {
	SEND_GUI_MOUSE_BUTTON_EVENT(p_position, p_button, MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, p_button, MouseButtonMask::NONE, Key::NONE);
}

static void touch(const Point2 &p_position, int p_finger, bool p_pressed) {
	Ref<InputEventScreenTouch> event;
	event.instantiate();
	event->set_position(p_position);
	event->set_index(p_finger);
	event->set_pressed(p_pressed);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void touch_move(const Point2 &p_position, int p_finger) {
	Ref<InputEventScreenDrag> event;
	event.instantiate();
	event->set_position(p_position);
	event->set_index(p_finger);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void key(Key p_key) {
	SEND_GUI_KEY_EVENT(p_key);
	SEND_GUI_KEY_UP_EVENT(p_key);
}

template <typename T>
static void check_both_handles() {
	TestSlider<T> *slider = make_slider<T>();
	slider->set_values(20.0, 80.0);
	drag(slider->at(20.0), slider->at(30.0));
	check_values(slider, 30.0, 80.0);
	drag(slider->at(80.0), slider->at(60.0));
	check_values(slider, 30.0, 60.0);

	// A handle stops at the other one.
	drag(slider->at(30.0), slider->at(90.0));
	check_values(slider, 60.0, 60.0);
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-1: Two handles on one range, lying or standing") {
	CHECK_FALSE(ClassDB::can_instantiate("RangeSlider"));
	check_both_handles<HRangeSlider>();
	check_both_handles<VRangeSlider>();
}

TEST_CASE("[SceneTree][RangeSlider] REQ-6: The part between moves both, the span keeps its length") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 60.0);

	SUBCASE("Even scale") {
		drag(slider->at(40.0), slider->at(50.0));
		check_values(slider, 30.0, 70.0);
		drag(slider->at(50.0), slider->at(95.0));
		check_values(slider, 60.0, 100.0);
		drag(slider->at(80.0), slider->at(0.0));
		check_values(slider, 0.0, 40.0);
	}
	SUBCASE("The end beside the steps") {
		slider->set_step(30.0);
		slider->set_values(0.0, 60.0);
		drag(slider->at(30.0), slider->at(100.0));
		check_values(slider, 30.0, 90.0);
	}
	SUBCASE("Leaving an end beside the steps, the span may get shorter") {
		slider->set_step(30.0);
		slider->set_values(60.0, 100.0);
		drag(slider->at(80.0), slider->at(50.0));
		check_values(slider, 30.0, 60.0);
		drag(slider->at(45.0), slider->at(100.0));
		check_values(slider, 60.0, 90.0);

		slider->set_values(60.0, 100.0);
		slider->grab_focus();
		key(Key::LEFT | KeyModifierMask::SHIFT);
		check_values(slider, 30.0, 60.0);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		check_values(slider, 60.0, 90.0);
	}
	SUBCASE("Uneven scale: the distance of the values stays") {
		slider->set_exp_edit(true);
		slider->set_max_value(100000.0);
		slider->set_values(1000.0, 25000.0);
		press(slider->at(75.0));
		move(slider->at(80.0));
		CHECK_GT(slider->get_lower_value(), 1000.0);
		CHECK_EQ(slider->get_upper_value() - slider->get_lower_value(), 24000.0);
		move(slider->at(0.0));
		check_values(slider, 0.0, 24000.0);
		release(slider->at(0.0));
	}
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-7: A press beside the span brings the nearest handle") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(40.0, 60.0);
	press(slider->at(10.0));
	check_values(slider, 10.0, 60.0);
	move(slider->at(15.0));
	check_values(slider, 15.0, 60.0);
	release(slider->at(15.0));
	CHECK_EQ(slider->take_log(), "started ended=changed");

	drag(slider->at(90.0), slider->at(90.0));
	check_values(slider, 15.0, 90.0);

	// Both on one spot: the side of the press decides.
	slider->set_values(50.0, 50.0);
	drag(slider->at(80.0), slider->at(80.0));
	check_values(slider, 50.0, 80.0);
	slider->set_values(50.0, 50.0);
	drag(slider->at(20.0), slider->at(20.0));
	check_values(slider, 20.0, 50.0);
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-8: Handles on one spot can always be pulled apart") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();

	SUBCASE("In the middle, the first movement of 4 pixels decides") {
		slider->set_values(50.0, 50.0);
		press(slider->at(50.0));
		move(slider->at(51.5));
		check_values(slider, 50.0, 50.0);
		move(slider->at(52.0));
		check_values(slider, 50.0, 52.0);
		move(slider->at(30.0));
		check_values(slider, 50.0, 50.0);
		release(slider->at(30.0));

		drag(slider->at(50.0), slider->at(30.0));
		check_values(slider, 30.0, 50.0);
	}
	SUBCASE("At the ends, the one that can move is taken in any case") {
		slider->set_values(100.0, 100.0);
		press(slider->at(98.0));
		move(slider->at(100.0));
		move(slider->at(88.0));
		check_values(slider, 90.0, 100.0);
		release(slider->at(88.0));

		slider->set_values(0.0, 0.0);
		drag(slider->at(0.0), slider->at(10.0));
		check_values(slider, 0.0, 10.0);
	}
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-10: Every start of a drag gets its end") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 80.0);

	drag(slider->at(20.0), slider->at(20.0));
	CHECK_EQ(slider->take_log(), "started ended=same");

	press(slider->at(20.0));
	move(slider->at(30.0));
	CHECK(slider->is_dragging());
	SUBCASE("Let go") {
		release(slider->at(30.0));
	}
	SUBCASE("Hidden") {
		slider->hide();
	}
	SUBCASE("Locked") {
		slider->set_editable(false);
	}
	SUBCASE("The game pauses") {
		SceneTree::get_singleton()->set_pause(true);
		CHECK_FALSE(slider->is_dragging());
		SceneTree::get_singleton()->set_pause(false);
	}
	SUBCASE("Disabled") {
		slider->set_process_mode(Node::PROCESS_MODE_DISABLED);
	}
	SUBCASE("Removed from the scene") {
		SceneTree::get_singleton()->get_root()->remove_child(slider);
	}
	SUBCASE("The release got lost") {
		SEND_GUI_MOUSE_MOTION_EVENT(slider->at(40.0), MouseButtonMask::NONE, Key::NONE);
	}
	CHECK_FALSE(slider->is_dragging());
	CHECK_EQ(slider->take_log(), "started ended=changed");
	check_values(slider, 30.0, 80.0);

	release(Point2(30, 10));
	CHECK_EQ(slider->take_log(), "");
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] A locked slider ignores the player") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 80.0);
	slider->set_editable(false);
	drag(slider->at(20.0), slider->at(40.0));
	wheel(slider->at(20.0), MouseButton::WHEEL_UP);
	check_values(slider, 20.0, 80.0);
	CHECK_EQ(slider->take_log(), "");
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-20: The wheel moves the nearest handle") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 80.0);

	SUBCASE("One hundredth, or as set") {
		wheel(slider->at(30.0), MouseButton::WHEEL_UP);
		check_values(slider, 21.0, 80.0);
		slider->set_custom_arrow_step(4.5);
		wheel(slider->at(70.0), MouseButton::WHEEL_DOWN);
		check_values(slider, 21.0, 75.0);
		CHECK_EQ(slider->take_log(), "");
	}
	SUBCASE("On one spot, the direction decides") {
		slider->set_values(50.0, 50.0);
		wheel(slider->at(50.0), MouseButton::WHEEL_UP);
		check_values(slider, 50.0, 51.0);
		slider->set_values(50.0, 50.0);
		wheel(slider->at(50.0), MouseButton::WHEEL_DOWN);
		check_values(slider, 49.0, 50.0);
	}
	SUBCASE("From an end beside the steps, no step is skipped") {
		slider->set_step(30.0);
		slider->set_values(0.0, 100.0);
		wheel(slider->at(100.0), MouseButton::WHEEL_DOWN);
		check_values(slider, 0.0, 90.0);
		wheel(slider->at(100.0), MouseButton::WHEEL_UP);
		check_values(slider, 0.0, 100.0);
	}
	SUBCASE("Switched off") {
		slider->set_scrollable(false);
		wheel(slider->at(20.0), MouseButton::WHEEL_UP);
		check_values(slider, 20.0, 80.0);
	}
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-21: A larger area for touch, and a second finger changes nothing") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 80.0);
	const bool emulating = Input::get_singleton()->is_emulating_mouse_from_touch();

	SUBCASE("The area") {
		// 18 pixels beside the handle is between the two, until the area is larger.
		drag(slider->at(29.0), slider->at(34.0));
		check_values(slider, 25.0, 85.0);
		slider->set_values(20.0, 80.0);
		slider->add_theme_constant_override("grab_area_size", 44);
		CHECK_EQ(slider->get_minimum_size().height, 44.0);
		drag(slider->at(29.0), slider->at(34.0));
		check_values(slider, 25.0, 80.0);
		slider->add_theme_constant_override("grab_area_size", -5);
		CHECK_EQ(slider->get_minimum_size().height, slider->get_theme_icon("grabber", "HSlider")->get_height());
	}
	SUBCASE("Two fingers") {
		for (const bool emulate : { true, false }) {
			CAPTURE(emulate);
			Input::get_singleton()->set_emulate_mouse_from_touch(emulate);
			slider->set_values(20.0, 80.0);
			touch(slider->at(20.0), 0, true);
			touch(slider->at(80.0), 1, true);
			touch_move(slider->at(60.0), 1);
			touch_move(slider->at(30.0), 0);
			check_values(slider, 30.0, 80.0);
			touch(slider->at(60.0), 1, false);
			CHECK(slider->is_dragging());
			touch(slider->at(30.0), 0, false);
			CHECK_EQ(slider->take_log(), "started ended=changed");
		}
	}
	Input::get_singleton()->set_emulate_mouse_from_touch(emulating);
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-23: Mirrored from right to left, the small value at the bottom") {
	TestSlider<HRangeSlider> *lying = make_slider<HRangeSlider>();
	lying->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	lying->set_values(20.0, 80.0);
	drag(Point2(lying->get_global_position().x + lying->get_size().x - 1, lying->at(0.0).y), lying->at(10.0));
	check_values(lying, 10.0, 80.0);
	lying->set_values(50.0, 50.0);
	drag(lying->at(50.0), lying->at(50.0) - Point2(20, 0));
	check_values(lying, 50.0, 60.0);
	memdelete(lying);

	TestSlider<VRangeSlider> *standing = make_slider<VRangeSlider>();
	standing->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	standing->set_values(50.0, 50.0);
	drag(standing->at(50.0), standing->at(50.0) - Point2(0, 20));
	check_values(standing, 50.0, 60.0);
	memdelete(standing);
}

template <typename T>
static void check_theme(const StringName &p_own_type, const StringName &p_slider_type) {
	T *slider = memnew(T);
	SceneTree::get_singleton()->get_root()->add_child(slider);
	const auto thickness = [slider]() {
		MessageQueue::get_singleton()->flush();
		const Size2 size = slider->get_minimum_size();
		return is_standing(slider) ? size.width : size.height;
	};
	CHECK_EQ(thickness(), 24.0);

	Ref<PlaceholderTexture2D> icons[3];
	for (int i = 0; i < 3; i++) {
		icons[i].instantiate();
		icons[i]->set_size(Size2(40 + 10 * i, 40 + 10 * i));
	}

	Ref<Theme> theme;
	theme.instantiate();
	theme->set_icon("grabber", p_slider_type, icons[0]);
	slider->set_theme(theme);
	CHECK_EQ(thickness(), 40.0);
	theme->set_icon("grabber", p_own_type, icons[1]);
	CHECK_EQ(thickness(), 50.0);
	slider->add_theme_icon_override("grabber", icons[2]);
	CHECK_EQ(thickness(), 60.0);
	theme->set_constant("grabber_max_size", p_slider_type, 30);
	CHECK_EQ(thickness(), 30.0);
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-25: Without own styling, the theme of the normal slider counts") {
	check_theme<HRangeSlider>("HRangeSlider", "HSlider");
	check_theme<VRangeSlider>("VRangeSlider", "VSlider");
}

static void pad_button(JoyButton p_button, bool p_pressed) {
	Ref<InputEventJoypadButton> event;
	event.instantiate();
	event->set_button_index(p_button);
	event->set_pressed(p_pressed);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void pad_stick(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> event;
	event.instantiate();
	event->set_axis(p_axis);
	event->set_axis_value(p_value);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

// The next control after the slider, below it.
static Control *add_neighbor(Node *p_parent = SceneTree::get_singleton()->get_root()) {
	Control *neighbor = memnew(Control);
	neighbor->set_focus_mode(Control::FOCUS_ALL);
	neighbor->set_position(Point2(0, 100));
	neighbor->set_size(Size2(200, 20));
	p_parent->add_child(neighbor);
	return neighbor;
}

// Arrows only find controls with a common parent control, as in the menu of a game. Tab does not need one.
static Control *add_page() {
	Control *page = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(page);
	return page;
}

// The tests start with the keys only, as the editor does. This adds the gamepad events that every game has by default.
class DefaultGamepadEvents {
	LocalVector<Pair<StringName, Ref<InputEvent>>> added;

public:
	DefaultGamepadEvents() {
		InputMap *input_map = InputMap::get_singleton();
		for (const KeyValue<String, List<Ref<InputEvent>>> &E : input_map->get_builtins_with_feature_overrides_applied()) {
			for (const Ref<InputEvent> &event : E.value) {
				const Ref<InputEventKey> key_event = event;
				if (key_event.is_null() && !input_map->action_has_event(E.key, event)) {
					input_map->action_add_event(E.key, event);
					added.push_back(Pair<StringName, Ref<InputEvent>>(E.key, event));
				}
			}
		}
	}
	~DefaultGamepadEvents() {
		for (const Pair<StringName, Ref<InputEvent>> &entry : added) {
			InputMap::get_singleton()->action_erase_event(entry.first, entry.second);
		}
	}
};

TEST_CASE("[SceneTree][RangeSlider] REQ-17: The keyboard moves each handle and the whole span") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_values(20.0, 80.0);
	slider->grab_focus();

	SUBCASE("Arrows, Home and End move the handle with the focus") {
		key(Key::RIGHT);
		check_values(slider, 21.0, 80.0);
		key(Key::END);
		check_values(slider, 80.0, 80.0);
		key(Key::HOME);
		check_values(slider, 0.0, 80.0);
		key(Key::TAB);
		key(Key::LEFT);
		check_values(slider, 0.0, 79.0);
		key(Key::END);
		check_values(slider, 0.0, 100.0);
		key(Key::HOME);
		check_values(slider, 0.0, 0.0);
		CHECK_EQ(slider->take_log(), "");
	}
	SUBCASE("Shift and an arrow moves both, the span keeps its length") {
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		check_values(slider, 21.0, 81.0);
		slider->set_custom_arrow_step(15.0);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		check_values(slider, 36.0, 96.0);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		check_values(slider, 40.0, 100.0);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		check_values(slider, 40.0, 100.0);
	}
	SUBCASE("Enter and Space switch the handle") {
		key(Key::ENTER);
		key(Key::RIGHT);
		check_values(slider, 20.0, 81.0);
		key(Key::SPACE);
		key(Key::RIGHT);
		check_values(slider, 21.0, 81.0);
	}
	SUBCASE("A pressed handle gets the focus") {
		drag(slider->at(80.0), slider->at(70.0));
		key(Key::LEFT);
		check_values(slider, 20.0, 69.0);
		wheel(slider->at(20.0), MouseButton::WHEEL_UP);
		key(Key::RIGHT);
		check_values(slider, 22.0, 69.0);
		slider->set_values(50.0, 50.0);
		drag(slider->at(50.0), slider->at(60.0));
		key(Key::RIGHT);
		check_values(slider, 50.0, 61.0);
	}
	SUBCASE("From right to left, a handle goes where the arrow points") {
		slider->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		key(Key::LEFT);
		check_values(slider, 21.0, 80.0);
	}
	SUBCASE("During a drag, keys do not move the handles") {
		press(slider->at(20.0));
		move(slider->at(30.0));
		key(Key::RIGHT);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		key(Key::END);
		key(Key::ENTER);
		CHECK(slider->is_dragging());
		check_values(slider, 30.0, 80.0);
		release(slider->at(30.0));
		CHECK_EQ(slider->take_log(), "started ended=changed");
		key(Key::RIGHT);
		check_values(slider, 31.0, 80.0);
	}
	SUBCASE("Locked, Tab and Enter still switch the handle") {
		slider->set_editable(false);
		key(Key::TAB);
		CHECK(slider->has_focus());
		slider->set_editable(true);
		key(Key::RIGHT);
		check_values(slider, 20.0, 81.0);
		slider->set_editable(false);
		key(Key::ENTER);
		slider->set_editable(true);
		key(Key::RIGHT);
		check_values(slider, 21.0, 81.0);
	}
	SUBCASE("Locked") {
		slider->set_editable(false);
		key(Key::RIGHT);
		key(Key::RIGHT | KeyModifierMask::SHIFT);
		key(Key::END);
		check_values(slider, 20.0, 80.0);
	}
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-17: A standing slider takes the arrows up and down") {
	TestSlider<VRangeSlider> *slider = make_slider<VRangeSlider>();
	slider->set_values(20.0, 80.0);
	slider->grab_focus();
	key(Key::UP);
	check_values(slider, 21.0, 80.0);
	key(Key::DOWN | KeyModifierMask::SHIFT);
	check_values(slider, 20.0, 79.0);
	key(Key::RIGHT);
	check_values(slider, 20.0, 79.0);
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-17: Tab stops at both handles and never gets stuck") {
	Control *page = add_page();
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>(page);
	slider->set_values(20.0, 80.0);
	slider->grab_focus();

	SUBCASE("On to the next control, and back") {
		Control *neighbor = add_neighbor(page);
		key(Key::TAB);
		CHECK(slider->has_focus());
		key(Key::TAB);
		CHECK(neighbor->has_focus());

		key(Key::TAB | KeyModifierMask::SHIFT);
		CHECK(slider->has_focus());
		key(Key::RIGHT);
		check_values(slider, 20.0, 81.0);
		key(Key::TAB | KeyModifierMask::SHIFT);
		CHECK(slider->has_focus());
		key(Key::RIGHT);
		check_values(slider, 21.0, 81.0);
		key(Key::TAB | KeyModifierMask::SHIFT);
		CHECK(neighbor->has_focus());

		// Tab always comes to the lower handle, whichever was used last.
		slider->grab_focus();
		key(Key::TAB);
		key(Key::TAB);
		CHECK(neighbor->has_focus());
		key(Key::TAB);
		key(Key::RIGHT);
		check_values(slider, 22.0, 81.0);

		key(Key::DOWN);
		CHECK(neighbor->has_focus());
		memdelete(neighbor);
	}
	SUBCASE("Without another control, it starts again") {
		key(Key::TAB);
		key(Key::TAB);
		key(Key::RIGHT);
		check_values(slider, 21.0, 80.0);
	}
	memdelete(page);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-18: A gamepad reaches and moves both handles") {
	const DefaultGamepadEvents gamepad_events;
	Control *page = add_page();
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>(page);
	slider->set_values(20.0, 80.0);
	slider->grab_focus();

	SUBCASE("D-pad and A") {
		pad_button(JoyButton::DPAD_RIGHT, true);
		pad_button(JoyButton::DPAD_RIGHT, false);
		check_values(slider, 21.0, 80.0);
		pad_button(JoyButton::A, true);
		pad_button(JoyButton::A, false);
		pad_button(JoyButton::DPAD_LEFT, true);
		pad_button(JoyButton::DPAD_LEFT, false);
		check_values(slider, 21.0, 79.0);
	}
	SUBCASE("A held stick counts once, and leaves across the slider") {
		Control *neighbor = add_neighbor(page);
		pad_stick(JoyAxis::LEFT_X, 0.9);
		pad_stick(JoyAxis::LEFT_X, 1.0);
		pad_stick(JoyAxis::LEFT_X, 0.0);
		check_values(slider, 21.0, 80.0);
		pad_stick(JoyAxis::LEFT_Y, 1.0);
		pad_stick(JoyAxis::LEFT_Y, 0.0);
		CHECK(neighbor->has_focus());
		check_values(slider, 21.0, 80.0);
		memdelete(neighbor);
	}
	SUBCASE("A held direction repeats") {
		pad_button(JoyButton::DPAD_RIGHT, true);
		SceneTree::get_singleton()->process(0.4);
		check_values(slider, 21.0, 80.0);
		SceneTree::get_singleton()->process(0.2);
		check_values(slider, 22.0, 80.0);
		SceneTree::get_singleton()->process(0.06);
		check_values(slider, 23.0, 80.0);
		pad_button(JoyButton::DPAD_RIGHT, false);
		SceneTree::get_singleton()->process(1.0);
		check_values(slider, 23.0, 80.0);
	}
	memdelete(page);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-19: At most 100 key presses cross any range") {
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->grab_focus();

	SUBCASE("Presses") {
		for (const bool uneven : { false, true }) {
			for (const double maximum : { 7.0, 100.0, 12345.0, 1e9 }) {
				CAPTURE(uneven);
				CAPTURE(maximum);
				slider->set_exp_edit(uneven);
				slider->set_max_value(maximum);
				slider->set_values(0.0, maximum);
				int presses = 0;
				while (slider->get_lower_value() < maximum && presses <= 100) {
					key(Key::RIGHT);
					presses++;
				}
				CHECK_LE(presses, 100);
				CHECK_EQ(slider->get_lower_value(), maximum);
			}
		}
	}
	SUBCASE("As far as set") {
		slider->set_max_value(100000.0);
		slider->set_values(0.0, 100000.0);
		key(Key::RIGHT);
		check_values(slider, 1000.0, 100000.0);
		slider->set_custom_arrow_step(100.0);
		key(Key::RIGHT);
		check_values(slider, 1100.0, 100000.0);
	}
	memdelete(slider);
}

TEST_CASE("[SceneTree][Audio][RangeSlider] REQ-25: The focus sound of the normal slider also comes from another control") {
	Ref<AudioStreamWAV> sound;
	sound.instantiate();
	Vector<uint8_t> silence;
	silence.resize_initialized(1000);
	sound->set_data(silence);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_theme_item(Theme::DATA_TYPE_SOUND, "focus_sound", "HSlider", sound);

	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_theme(theme);
	MessageQueue::get_singleton()->flush();
	Control *neighbor = add_neighbor();
	neighbor->grab_focus();
	key(Key::TAB);
	CHECK(slider->has_focus());

	int sounds = 0;
	Window *root = SceneTree::get_singleton()->get_root();
	for (int i = root->get_child_count() - 1; i >= 0; i--) {
		AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(root->get_child(i));
		if (player) {
			CHECK(player->get_stream() == sound);
			sounds++;
			memdelete(player);
		}
	}
	CHECK_EQ(sounds, 1);
	memdelete(neighbor);
	memdelete(slider);
}

// Writes down what a screen reader would get. Takes the place of the server while it exists.
class ScreenReader : public AccessibilityServerDummy {
	AccessibilityServer *server_before = nullptr;
	uint64_t last_id = 0;

public:
	struct Element {
		RID id;
		String name;
		double value = 0.0;
		double minimum = 0.0;
		double maximum = 0.0;
		double step = 0.0;
		bool read_only = false;
		HashMap<int, Callable> actions;
	};
	LocalVector<Element> handles;

	virtual RID create_element(DisplayServerEnums::WindowID p_window_id, AccessibilityServerEnums::AccessibilityRole p_role) override {
		return RID::from_uint64(++last_id);
	}
	virtual RID create_sub_element(const RID &p_parent_rid, AccessibilityServerEnums::AccessibilityRole p_role, int p_insert_pos = -1) override {
		CHECK_EQ(p_role, AccessibilityServerEnums::AccessibilityRole::ROLE_SLIDER);
		Element element;
		element.id = RID::from_uint64(++last_id);
		handles.push_back(element);
		return element.id;
	}
	virtual void update_set_name(const RID &p_id, const String &p_name) override {
		if (Element *element = find(p_id)) {
			element->name = p_name;
		}
	}
	virtual void update_set_num_value(const RID &p_id, double p_position) override {
		if (Element *element = find(p_id)) {
			element->value = p_position;
		}
	}
	virtual void update_set_num_range(const RID &p_id, double p_min, double p_max) override {
		if (Element *element = find(p_id)) {
			element->minimum = p_min;
			element->maximum = p_max;
		}
	}
	virtual void update_set_num_step(const RID &p_id, double p_step) override {
		if (Element *element = find(p_id)) {
			element->step = p_step;
		}
	}
	virtual void update_set_flag(const RID &p_id, AccessibilityServerEnums::AccessibilityFlags p_flag, bool p_value) override {
		Element *element = find(p_id);
		if (element && p_flag == AccessibilityServerEnums::AccessibilityFlags::FLAG_READONLY) {
			element->read_only = p_value;
		}
	}
	virtual void update_add_action(const RID &p_id, AccessibilityServerEnums::AccessibilityAction p_action, const Callable &p_callable) override {
		if (Element *element = find(p_id)) {
			element->actions[int(p_action)] = p_callable;
		}
	}

	Element *find(const RID &p_id) {
		for (Element &element : handles) {
			if (element.id == p_id) {
				return &element;
			}
		}
		return nullptr;
	}
	// Each update names the actions again.
	void update(Control *p_control) {
		for (Element &element : handles) {
			element.actions.clear();
		}
		p_control->notification(Node::NOTIFICATION_ACCESSIBILITY_UPDATE);
	}
	void act(int p_handle, AccessibilityServerEnums::AccessibilityAction p_action, const Variant &p_data = Variant()) {
		const Callable *action = handles[p_handle].actions.getptr(int(p_action));
		REQUIRE(action);
		action->call(p_data);
	}
	void check(int p_handle, const String &p_name, double p_value, double p_minimum, double p_maximum) const {
		const Element &element = handles[p_handle];
		CHECK_EQ(element.name, p_name);
		CHECK_EQ(element.value, p_value);
		CHECK_EQ(element.minimum, p_minimum);
		CHECK_EQ(element.maximum, p_maximum);
	}

	static ScreenReader *start() {
		AccessibilityServer *before = singleton;
		ScreenReader *reader = memnew(ScreenReader);
		reader->server_before = before;
		return reader;
	}
	void stop() {
		AccessibilityServer *before = server_before;
		memdelete(this);
		singleton = before;
	}
};

TEST_CASE("[SceneTree][RangeSlider] REQ-26: A screen reader reads and changes each handle") {
	ScreenReader *reader = ScreenReader::start();
	TestSlider<HRangeSlider> *slider = make_slider<HRangeSlider>();
	slider->set_min_distance(10.0);
	slider->set_values(20.0, 80.0);
	slider->notification(Node::NOTIFICATION_ACCESSIBILITY_UPDATE);
	REQUIRE_EQ(reader->handles.size(), 2u);

	SUBCASE("Name, value and limits") {
		reader->check(0, "Lower value", 20.0, 0.0, 70.0);
		reader->check(1, "Upper value", 80.0, 30.0, 100.0);
	}
	SUBCASE("A distance beside the steps counts as the next larger step") {
		slider->set_step(10.0);
		slider->set_min_distance(12.0);
		reader->update(slider);
		reader->check(0, "Lower value", 20.0, 0.0, 60.0);
		reader->check(1, "Upper value", 80.0, 40.0, 100.0);
		reader->act(0, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, 68.0);
		check_values(slider, 60.0, 80.0);
	}
	SUBCASE("The end beside the steps") {
		slider->set_step(30.0);
		slider->set_min_distance(30.0);
		slider->set_values(30.0, 100.0);
		reader->update(slider);
		reader->check(0, "Lower value", 30.0, 0.0, 60.0);
		reader->act(0, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, 100.0);
		check_values(slider, 60.0, 100.0);
	}
	SUBCASE("The step is the distance of one arrow press") {
		slider->set_min_distance(0.0);
		slider->grab_focus();
		const auto check_step = [&](double p_expected) {
			reader->update(slider);
			CHECK_EQ(reader->handles[0].step, doctest::Approx(p_expected));
			const double before = slider->get_lower_value();
			key(Key::RIGHT);
			CHECK_EQ(slider->get_lower_value() - before, doctest::Approx(p_expected));
		};
		check_step(1.0);
		slider->set_max_value(100000.0);
		slider->set_values(0.0, 100000.0);
		check_step(1000.0);
		slider->set_custom_arrow_step(250.0);
		check_step(250.0);
		slider->set_custom_arrow_step(0.0);
		slider->set_step(0.0);
		slider->set_max_value(1.0);
		slider->set_values(0.0, 1.0);
		check_step(0.01);
		// At the end, the way back counts.
		CHECK_EQ(reader->handles[1].step, doctest::Approx(0.01));
	}
	SUBCASE("The names are translated by the game") {
		Ref<Translation> translation;
		translation.instantiate();
		translation->set_locale(TranslationServer::get_singleton()->get_locale());
		translation->add_message("Lower value", "Von");
		TranslationServer::get_singleton()->get_or_add_domain("test_range_slider")->add_translation(translation);
		slider->set_translation_domain("test_range_slider");
		slider->notification(Node::NOTIFICATION_ACCESSIBILITY_UPDATE);
		CHECK_EQ(reader->handles[0].name, "Von");
		TranslationServer::get_singleton()->remove_domain("test_range_slider");
	}
	SUBCASE("Changes") {
		reader->act(0, AccessibilityServerEnums::AccessibilityAction::ACTION_INCREMENT);
		reader->act(1, AccessibilityServerEnums::AccessibilityAction::ACTION_DECREMENT);
		check_values(slider, 21.0, 79.0);
		reader->act(0, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, 40.0);
		reader->act(1, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, 500.0);
		check_values(slider, 40.0, 100.0);
		slider->notification(Node::NOTIFICATION_ACCESSIBILITY_UPDATE);
		CHECK_EQ(reader->handles.size(), 2u);
		reader->check(0, "Lower value", 40.0, 0.0, 90.0);
	}
	SUBCASE("The focus goes to a handle") {
		reader->act(1, AccessibilityServerEnums::AccessibilityAction::ACTION_FOCUS);
		CHECK(slider->has_focus());
		CHECK_EQ(slider->get_focused_accessibility_element(), reader->handles[1].id);
		key(Key::ENTER);
		CHECK_EQ(slider->get_focused_accessibility_element(), reader->handles[0].id);
	}
	SUBCASE("Locked") {
		slider->set_editable(false);
		// Requests that were already on their way change nothing.
		reader->act(0, AccessibilityServerEnums::AccessibilityAction::ACTION_INCREMENT);
		reader->act(1, AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE, 50.0);
		check_values(slider, 20.0, 80.0);

		reader->update(slider);
		for (const ScreenReader::Element &handle : reader->handles) {
			CHECK(handle.read_only);
			CHECK_FALSE(handle.actions.has(int(AccessibilityServerEnums::AccessibilityAction::ACTION_DECREMENT)));
			CHECK_FALSE(handle.actions.has(int(AccessibilityServerEnums::AccessibilityAction::ACTION_INCREMENT)));
			CHECK_FALSE(handle.actions.has(int(AccessibilityServerEnums::AccessibilityAction::ACTION_SET_VALUE)));
		}
	}
	memdelete(slider);
	reader->stop();
}

TEST_CASE("[SceneTree][RangeSlider] Wrong input") {
	HRangeSlider *slider = memnew(HRangeSlider);
	slider->set_custom_arrow_step(-1.0);
	CHECK_EQ(slider->get_custom_arrow_step(), 0.0);
	slider->set_ticks_position(Slider::TICK_POSITION_BOTH);
	ERR_PRINT_OFF;
	slider->set_ticks_position(Slider::TickPosition(4));
	ERR_PRINT_ON;
	CHECK_EQ(slider->get_ticks_position(), Slider::TICK_POSITION_BOTH);
	memdelete(slider);
}

} // namespace TestRangeSlider
