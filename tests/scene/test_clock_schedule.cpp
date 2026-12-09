/**************************************************************************/
/*  test_clock_schedule.cpp                                               */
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

TEST_FORCE_LINK(test_clock_schedule)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/control.h"
#include "scene/main/clock_schedule.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/window.h"

namespace TestClockSchedule {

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

static int activated_count = 0;
static int deactivated_count = 0;

static void on_activated() {
	activated_count++;
}

static void on_deactivated() {
	deactivated_count++;
}

static ClockSchedule *make_schedule(Control *p_parent, int p_from_hour, int p_to_hour, ClockSchedule::EffectMode p_effect = ClockSchedule::EFFECT_NONE) {
	ClockSchedule *schedule = memnew(ClockSchedule);
	schedule->set_clock("world");
	schedule->set_from_hour(p_from_hour);
	schedule->set_from_minute(0);
	schedule->set_to_hour(p_to_hour);
	schedule->set_to_minute(0);
	schedule->set_effect(p_effect);
	schedule->connect("activated", callable_mp_static(&on_activated));
	schedule->connect("deactivated", callable_mp_static(&on_deactivated));
	activated_count = 0;
	deactivated_count = 0;
	p_parent->add_child(schedule);
	return schedule;
}

TEST_CASE("[SceneTree][ClockSchedule] Active between two times, switches the parent") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR + 59.0 * MINUTE + 30.0));
	Control *shop = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(shop);
	ClockSchedule *schedule = make_schedule(shop, 9, 18, ClockSchedule::EFFECT_VISIBLE);

	CHECK_FALSE(schedule->is_active());
	CHECK_FALSE(shop->is_visible());
	step(30.0); // 09:00
	CHECK(schedule->is_active());
	CHECK(shop->is_visible());
	CHECK(activated_count == 1);
	step(9.0 * HOUR - MINUTE); // 17:59
	CHECK(schedule->is_active());
	step(MINUTE); // 18:00
	CHECK_FALSE(schedule->is_active());
	CHECK_FALSE(shop->is_visible());
	CHECK(deactivated_count == 1);

	memdelete(shop);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockSchedule] Loading a save restores only the state, no replay") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 8.0 * HOUR));
	Control *shop = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(shop);
	ClockSchedule *schedule = make_schedule(shop, 9, 18);
	CHECK_FALSE(schedule->is_active());

	// The save was made at 10:00: the shop is open and `activated` comes once.
	server->clock_set_time("world", MONDAY + 10.0 * HOUR);
	CHECK(schedule->is_active());
	CHECK(activated_count == 1);
	server->clock_set_time("world", MONDAY + 11.0 * HOUR);
	CHECK(activated_count == 1);
	// A save at 20:00 closes it.
	server->clock_set_time("world", MONDAY + 20.0 * HOUR);
	CHECK_FALSE(schedule->is_active());
	CHECK(deactivated_count == 1);

	memdelete(shop);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockSchedule] Active at the start reports once, after _ready connections") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 10.0 * HOUR));
	Control *shop = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(shop);
	ClockSchedule *schedule = make_schedule(shop, 9, 18);
	CHECK(schedule->is_active());
	CHECK(activated_count == 0);
	MessageQueue::get_singleton()->flush();
	CHECK(activated_count == 1);

	memdelete(shop);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockSchedule] Weekdays, windows over midnight and process effect") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, MONDAY + 10.0 * HOUR));
	Control *shop = memnew(Control);
	shop->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	SceneTree::get_singleton()->get_root()->add_child(shop);
	ClockSchedule *schedule = make_schedule(shop, 9, 18, ClockSchedule::EFFECT_PROCESS);
	schedule->set_weekdays(0b0111110); // Monday to Friday.
	CHECK(schedule->is_active());
	CHECK(shop->get_process_mode() == Node::PROCESS_MODE_ALWAYS); // Active: the parent keeps its own mode.

	server->clock_set_time("world", MONDAY + 5 * DAY + 10.0 * HOUR); // Saturday.
	CHECK_FALSE(schedule->is_active());
	CHECK(shop->get_process_mode() == Node::PROCESS_MODE_DISABLED);
	schedule->set_effect(ClockSchedule::EFFECT_NONE);
	CHECK(shop->get_process_mode() == Node::PROCESS_MODE_ALWAYS); // Restored.

	// 22:00 to 06:00 on Mondays belongs to the weekday it starts on.
	schedule->set_from_hour(22);
	schedule->set_to_hour(6);
	schedule->set_weekdays(0b0000010);
	server->clock_set_time("world", MONDAY + 23.0 * HOUR);
	CHECK(schedule->is_active());
	server->clock_set_time("world", MONDAY + DAY + 3.0 * HOUR); // Tuesday 03:00.
	CHECK(schedule->is_active());
	server->clock_set_time("world", MONDAY + 3.0 * HOUR); // Monday 03:00 belongs to Sunday.
	CHECK_FALSE(schedule->is_active());
	server->clock_set_time("world", MONDAY + 12.0 * HOUR);
	CHECK_FALSE(schedule->is_active());

	// Equal times: the whole day.
	schedule->set_from_hour(0);
	schedule->set_to_hour(0);
	CHECK(schedule->is_active());

	memdelete(shop);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockSchedule] The week length comes from the calendar") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	PackedStringArray names;
	for (int idx = 0; idx < 10; idx++) {
		names.push_back("Day" + itos(idx));
	}
	calendar->set_weekday_names(names);
	Ref<Clock> clock = make_clock("world", Clock::CLOCK_KIND_SIMULATION, 0.0);
	clock->set_calendar(calendar);
	server->add_clock(clock);
	CHECK(server->clock_get_datetime("world")["weekday_count"] == Variant(10));

	Control *shop = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(shop);
	ClockSchedule *schedule = make_schedule(shop, 0, 0);
	// Only the last day (index 9) of a 10-day week.
	schedule->set_weekdays(1 << 9);
	server->clock_set_time("world", 9.0 * DAY + HOUR);
	CHECK(schedule->is_active());
	server->clock_set_time("world", 10.0 * DAY + HOUR); // Day 0 of the next week.
	CHECK_FALSE(schedule->is_active());
	// The default is every day of the week, whatever its length.
	schedule->set_weekdays(0x7fffffff);
	CHECK(schedule->is_active());

	memdelete(shop);
	server->remove_clock("world");

	// Gregorian: 7 days.
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, 0.0));
	CHECK(server->clock_get_datetime("world")["weekday_count"] == Variant(7));
	server->remove_clock("world");
}

} // namespace TestClockSchedule
