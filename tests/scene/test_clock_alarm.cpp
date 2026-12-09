/**************************************************************************/
/*  test_clock_alarm.cpp                                                  */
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

TEST_FORCE_LINK(test_clock_alarm)

#include "core/object/callable_mp.h"
#include "scene/main/clock_alarm.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/window.h"

namespace TestClockAlarm {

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
static const double DAY = 86400.0;
// 1970-01-05 is a Monday.
static const double MONDAY = 4 * DAY;

static int triggered_count = 0;

static void on_triggered() {
	triggered_count++;
}

static ClockAlarm *make_alarm(ClockAlarm::RepeatMode p_repeat, int p_day, int p_hour, int p_minute) {
	ClockAlarm *alarm = memnew(ClockAlarm);
	alarm->set_clock("world");
	alarm->set_repeat(p_repeat);
	alarm->set_day(p_day);
	alarm->set_hour(p_hour);
	alarm->set_minute(p_minute);
	alarm->connect("triggered", callable_mp_static(&on_triggered));
	triggered_count = 0;
	SceneTree::get_singleton()->get_root()->add_child(alarm);
	return alarm;
}

TEST_CASE("[SceneTree][ClockAlarm] Every day at a time, and a jump triggers nothing") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR + 59.0 * MINUTE));
	ClockAlarm *alarm = make_alarm(ClockAlarm::REPEAT_EVERY_DAY, -1, 9, 0);

	step(30.0);
	CHECK(triggered_count == 0);
	step(30.0); // 09:00
	CHECK(triggered_count == 1);
	step(30.0);
	CHECK(triggered_count == 1);
	step(DAY - 30.0); // Next day 09:00
	CHECK(triggered_count == 2);

	// Loading a save: the clock jumps over and onto the moment, nothing fires for it.
	server->clock_set_time("world", MONDAY + 8.0 * HOUR);
	server->clock_set_time("world", MONDAY + 3 * DAY + 9.0 * HOUR);
	CHECK(triggered_count == 2);
	step(HOUR);
	CHECK(triggered_count == 2);

	memdelete(alarm);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockAlarm] A fast clock never misses the moment") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR + 59.0 * MINUTE));
	ClockAlarm *alarm = make_alarm(ClockAlarm::REPEAT_EVERY_DAY, -1, 9, 30);

	step(3.0 * HOUR); // One frame: 08:59 to 11:59, 09:30 lies inside.
	CHECK(triggered_count == 1);
	step(DAY); // 11:59 to 11:59: exactly one more.
	CHECK(triggered_count == 2);
	step(3.0 * DAY); // Three matches in one frame: one signal.
	CHECK(triggered_count == 3);

	// A moment already behind the last check does not fire again.
	step(MINUTE);
	CHECK(triggered_count == 3);

	memdelete(alarm);
	ClockAlarm *hourly = make_alarm(ClockAlarm::REPEAT_EVERY_HOUR, -1, -1, 0);
	step(5.0 * HOUR + 10.0 * MINUTE);
	CHECK(triggered_count == 1); // Several hours in one frame: one signal.
	memdelete(hourly);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockAlarm] Once triggers once until the node enters the tree again") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR + 59.0 * MINUTE));
	ClockAlarm *alarm = make_alarm(ClockAlarm::REPEAT_ONCE, 5, 9, 0); // Day 5 of the month, 09:00.

	step(MINUTE);
	CHECK(triggered_count == 1);
	server->clock_set_time("world", MONDAY + 8.0 * HOUR + 59.0 * MINUTE);
	step(MINUTE);
	CHECK(triggered_count == 1);

	SceneTree::get_singleton()->get_root()->remove_child(alarm);
	SceneTree::get_singleton()->get_root()->add_child(alarm);
	server->clock_set_time("world", MONDAY + 8.0 * HOUR + 59.0 * MINUTE);
	step(MINUTE);
	CHECK(triggered_count == 2);

	memdelete(alarm);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockAlarm] Every hour, week and month") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR + 29.0 * MINUTE + 30.0));

	ClockAlarm *hourly = make_alarm(ClockAlarm::REPEAT_EVERY_HOUR, -1, -1, 30);
	step(MINUTE); // 08:30:30
	CHECK(triggered_count == 1);
	step(HOUR);
	CHECK(triggered_count == 2);
	memdelete(hourly);

	server->clock_set_time("world", MONDAY + 8.0 * HOUR + 59.0 * MINUTE); // Monday 08:59.
	ClockAlarm *weekly = make_alarm(ClockAlarm::REPEAT_EVERY_WEEK, 1, 9, 0); // Monday, weekday 1.
	step(MINUTE);
	CHECK(triggered_count == 1);
	step(DAY); // Tuesday 09:00.
	CHECK(triggered_count == 1);
	step(6.0 * DAY); // Monday 09:00.
	CHECK(triggered_count == 2);
	memdelete(weekly);

	server->clock_set_time("world", MONDAY + 8.0 * HOUR + 59.0 * MINUTE);
	ClockAlarm *monthly = make_alarm(ClockAlarm::REPEAT_EVERY_MONTH, 5, 9, 0);
	step(MINUTE);
	CHECK(triggered_count == 1);
	step(31.0 * DAY); // February 5.
	CHECK(triggered_count == 2);
	// The properties are plain values; a negative value other than -1 is clamped.
	monthly->set_day(-7);
	CHECK(monthly->get_day() == -1);
	memdelete(monthly);

	server->remove_clock("world");
}

} // namespace TestClockAlarm
