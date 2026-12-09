/**************************************************************************/
/*  test_clock_label.cpp                                                  */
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

#include "core/object/class_db.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_clock_label)

#include "core/object/callable_mp.h"
#include "scene/gui/clock_label.h"
#include "scene/gui/timer_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"

namespace TestClockLabel {

static Ref<Clock> make_clock(const StringName &p_name, Clock::ClockKind p_kind, double p_start = 0.0) {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_clock_name(p_name);
	clock->set_kind(p_kind);
	clock->set_start_time(p_start);
	return clock;
}

static void step(double p_delta) {
	TimeServer::get_singleton()->process(p_delta, p_delta, false, false);
}

static const double MINUTE = 60.0;
static const double HOUR = 3600.0;

static bool has_property(Object *p_object, const String &p_name, PropertyHint p_hint = PROPERTY_HINT_NONE, String *r_hint_string = nullptr) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (info.name == p_name && (info.usage & PROPERTY_USAGE_EDITOR)) {
			if (r_hint_string) {
				*r_hint_string = info.hint_string;
			}
			return p_hint == PROPERTY_HINT_NONE || info.hint == p_hint;
		}
	}
	return false;
}

#ifndef ADVANCED_GUI_DISABLED
TEST_CASE("[SceneTree][ClockLabel] Shows the clock and follows the refresh unit") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, 9.0 * HOUR));

	ClockLabel *label = memnew(ClockLabel);
	label->set_clock("world");
	label->set_format("{hh}:{mm}");
	label->set_refresh(Clock::CLOCK_UNIT_MINUTE);
	SceneTree::get_singleton()->get_root()->add_child(label);
	CHECK(label->get_text() == "09:00");
	step(30.0);
	CHECK(label->get_text() == "09:00");
	step(30.0);
	CHECK(label->get_text() == "09:01");

	// A coarser refresh unit leaves the text unchanged until that unit changes.
	label->set_refresh(Clock::CLOCK_UNIT_HOUR);
	step(2.0 * MINUTE);
	CHECK(label->get_text() == "09:01");
	step(HOUR);
	CHECK(label->get_text() == "10:03");

	// A jump updates at once, a missing clock shows nothing.
	server->clock_set_time("world", 20.0 * HOUR + 5.0 * MINUTE);
	CHECK(label->get_text() == "20:05");
	label->set_clock("missing");
	CHECK(label->get_text() == "");
	label->set_clock("world");
	CHECK(label->get_text() == "20:05");

	// The text is not an editable or stored property; the clock offers the known names.
	CHECK_FALSE(has_property(label, "text"));
	String names;
	CHECK(has_property(label, "clock", PROPERTY_HINT_ENUM_SUGGESTION, &names));
	CHECK(names.begins_with("game,physics,always"));
	CHECK(names.contains("real"));
	CHECK(names.contains("world"));

	memdelete(label);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockLabel] Built-in clocks send unit signals") {
	TimeServer *server = TimeServer::get_singleton();
	ClockLabel *label = memnew(ClockLabel);
	label->set_clock("game");
	label->set_format("{s}");
	SceneTree::get_singleton()->get_root()->add_child(label);
	const String before = label->get_text();
	step(1.0);
	CHECK(label->get_text() != before);
	CHECK(label->get_text() == server->clock_format("game", "{s}"));
	memdelete(label);
}

// One frame of the scene: the server advances, then the label processes.
static void frame(TimerLabel *p_label, double p_delta) {
	step(p_delta);
	p_label->notification(Node::NOTIFICATION_PROCESS);
}

TEST_CASE("[SceneTree][TimerLabel] Shows the time of a Timer") {
	TimeServer *server = TimeServer::get_singleton();
	server->set_used_for_timer_nodes(true);
	Window *root = SceneTree::get_singleton()->get_root();

	Timer *timer = memnew(Timer);
	timer->set_name("RoundTimer");
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_total_time(10.0);
	timer->set_timer_info(info);
	root->add_child(timer);

	TimerLabel *label = memnew(TimerLabel);
	label->set_timer(NodePath("../RoundTimer"));
	root->add_child(label);
	CHECK(label->get_text() == "00:10");
	CHECK_FALSE(label->is_processing()); // Idle timer: idle label.
	timer->start();
	CHECK(label->is_processing());
	frame(label, 1.0);
	CHECK(label->get_text() == "00:09");
	frame(label, 8.5);
	CHECK(label->get_text() == "00:00"); // 0.5 s left, shown rounded down.
	label->set_round_up(true);
	CHECK(label->get_text() == "00:01");
	frame(label, 1.0);
	CHECK(label->get_text() == "00:00"); // Timeout.
	CHECK_FALSE(label->is_processing());
	label->set_format("{s}s");
	timer->start(5.0);
	CHECK(label->get_text() == "5s");

	// No Timer at the path: empty text. A path to another node type is no Timer either.
	label->set_timer(NodePath("../Missing"));
	CHECK(label->get_text() == "");
	label->set_timer(NodePath("../RoundTimer"));
	CHECK(label->get_text() == "5s");
	CHECK_FALSE(has_property(label, "text"));

	// A paused timer stops the refresh.
	timer->set_paused(true);
	CHECK_FALSE(label->is_processing());
	timer->set_paused(false);
	CHECK(label->is_processing());

	memdelete(label);
	memdelete(timer);
	server->set_used_for_timer_nodes(false);
}

TEST_CASE("[SceneTree][TimerLabel] Works with a Timer without tick_interval and without TimeServer") {
	TimeServer *server = TimeServer::get_singleton();
	server->set_used_for_timer_nodes(false);
	Window *root = SceneTree::get_singleton()->get_root();

	Timer *timer = memnew(Timer);
	timer->set_name("LegacyTimer");
	timer->set_wait_time(5.0);
	root->add_child(timer);
	TimerLabel *label = memnew(TimerLabel);
	label->set_timer(NodePath("../LegacyTimer"));
	root->add_child(label);
	CHECK_FALSE(label->is_processing());
	timer->start();
	CHECK(label->is_processing());
	CHECK(label->get_text() == "00:05");
	label->notification(Node::NOTIFICATION_PROCESS);
	CHECK(label->get_text() == "00:05"); // No time passed in the test.
	timer->stop();
	CHECK_FALSE(label->is_processing());

	memdelete(label);
	memdelete(timer);
}
#endif // ADVANCED_GUI_DISABLED

} // namespace TestClockLabel
