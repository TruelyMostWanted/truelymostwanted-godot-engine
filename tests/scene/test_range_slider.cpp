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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/range_slider.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"

namespace TestRangeSlider {

static bool is_standing(const Object *p_slider) {
	return Object::cast_to<VRangeSlider>(p_slider) != nullptr;
}

// A slider at the corner of the window, on which one value of 0 to 100 is 2 pixels long. Writes down its signals.
template <typename T>
class TestSlider : public T {
	void _started() { log += this->is_dragging() ? "started " : "started-too-early "; }
	void _ended(bool p_changed) { log += String(this->is_dragging() ? "ended-too-early" : "ended") + (p_changed ? "=changed " : "=same "); }

public:
	String log;

	String take_log() {
		const String taken = log.strip_edges();
		log = String();
		return taken;
	}

	// The center of a handle with this value.
	Point2 at(double p_value) const {
		const double half = this->get_theme_icon("grabber", "HSlider")->get_width() / 2.0;
		const bool vertical = is_standing(this);
		const double along = half + 2.0 * (vertical || this->is_layout_rtl() ? 100.0 - p_value : p_value);
		return vertical ? Point2(this->get_size().x / 2.0, along) : Point2(along, this->get_size().y / 2.0);
	}

	TestSlider() {
		SceneTree::get_singleton()->get_root()->add_child(this);
		const double length = 200.0 + this->get_theme_icon("grabber", "HSlider")->get_width();
		this->set_size(Size2(length, length).min(is_standing(this) ? Size2(0, length) : Size2(length, 0)));
		this->connect("drag_started", callable_mp(this, &TestSlider::_started));
		this->connect("drag_ended", callable_mp(this, &TestSlider::_ended));
		MessageQueue::get_singleton()->flush();
	}
};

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

template <typename T>
static void check_both_handles() {
	TestSlider<T> *slider = memnew(TestSlider<T>);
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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);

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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
	slider->set_values(20.0, 80.0);
	slider->set_editable(false);
	drag(slider->at(20.0), slider->at(40.0));
	wheel(slider->at(20.0), MouseButton::WHEEL_UP);
	check_values(slider, 20.0, 80.0);
	CHECK_EQ(slider->take_log(), "");
	memdelete(slider);
}

TEST_CASE("[SceneTree][RangeSlider] REQ-20: The wheel moves the nearest handle") {
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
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
	TestSlider<HRangeSlider> *slider = memnew(TestSlider<HRangeSlider>);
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
	TestSlider<HRangeSlider> *lying = memnew(TestSlider<HRangeSlider>);
	lying->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	lying->set_values(20.0, 80.0);
	drag(Point2(lying->get_size().x - 1, lying->at(0.0).y), lying->at(10.0));
	check_values(lying, 10.0, 80.0);
	lying->set_values(50.0, 50.0);
	drag(lying->at(50.0), lying->at(50.0) - Point2(20, 0));
	check_values(lying, 50.0, 60.0);
	memdelete(lying);

	TestSlider<VRangeSlider> *standing = memnew(TestSlider<VRangeSlider>);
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
