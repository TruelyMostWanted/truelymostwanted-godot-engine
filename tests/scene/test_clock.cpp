/**************************************************************************/
/*  test_clock.cpp                                                        */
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

TEST_FORCE_LINK(test_clock)

#include "core/object/callable_mp.h"
#include "scene/resources/clock.h"

namespace TestClock {

static int changed_count = 0;

static void count_changed() {
	changed_count++;
}

TEST_CASE("[Clock] Defaults") {
	Ref<Clock> clock;
	clock.instantiate();
	CHECK(clock->get_clock_name() == StringName());
	CHECK(clock->get_kind() == Clock::CLOCK_KIND_SESSION);
	CHECK(clock->get_start_time() == 0.0);
	CHECK(clock->get_time_scale() == 1.0);
	CHECK_FALSE(clock->is_ignoring_time_scale());
	CHECK(clock->get_process_mode() == Clock::PROCESS_MODE_PAUSABLE);
	CHECK(clock->get_process_callback() == Clock::PROCESS_CALLBACK_IDLE);
	CHECK(clock->get_notify_units() == Clock::ALL_UNITS);
	CHECK(clock->get_notify_units() == 63);
	CHECK(clock->is_pause_unfocused());
	CHECK(clock->get_calendar().is_null());
}

TEST_CASE("[Clock] Setters and getters") {
	Ref<Clock> clock;
	clock.instantiate();
	Ref<ClockCalendar> calendar;
	calendar.instantiate();

	clock->set_clock_name("world");
	clock->set_kind(Clock::CLOCK_KIND_SIMULATION);
	clock->set_start_time(-12.5);
	clock->set_time_scale(0.0);
	clock->set_ignore_time_scale(true);
	clock->set_process_mode(Clock::PROCESS_MODE_ALWAYS);
	clock->set_process_callback(Clock::PROCESS_CALLBACK_PHYSICS);
	clock->set_pause_unfocused(false);
	clock->set_calendar(calendar);

	CHECK(clock->get_clock_name() == StringName("world"));
	CHECK(clock->get_kind() == Clock::CLOCK_KIND_SIMULATION);
	CHECK(clock->get_start_time() == -12.5);
	CHECK(clock->get_time_scale() == 0.0); // Zero is a valid speed (frozen).
	CHECK(clock->is_ignoring_time_scale());
	CHECK(clock->get_process_mode() == Clock::PROCESS_MODE_ALWAYS);
	CHECK(clock->get_process_callback() == Clock::PROCESS_CALLBACK_PHYSICS);
	CHECK_FALSE(clock->is_pause_unfocused());
	CHECK(clock->get_calendar() == calendar);
}

TEST_CASE("[Clock] Invalid values are rejected and keep the old value") {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_time_scale(2.0);
	clock->set_kind(Clock::CLOCK_KIND_PLAY);

	ERR_PRINT_OFF;
	clock->set_time_scale(-1.0);
	clock->set_kind(Clock::ClockKind(99));
	clock->set_kind(Clock::ClockKind(-1));
	clock->set_process_mode(Clock::ClockProcessMode(5));
	clock->set_process_callback(Clock::ClockProcessCallback(5));
	ERR_PRINT_ON;

	CHECK(clock->get_time_scale() == 2.0);
	CHECK(clock->get_kind() == Clock::CLOCK_KIND_PLAY);
	CHECK(clock->get_process_mode() == Clock::PROCESS_MODE_PAUSABLE);
	CHECK(clock->get_process_callback() == Clock::PROCESS_CALLBACK_IDLE);
}

TEST_CASE("[Clock] notify_units keeps only the six unit bits") {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_notify_units(0);
	CHECK(clock->get_notify_units() == 0);
	clock->set_notify_units(1 << Clock::CLOCK_UNIT_MINUTE);
	CHECK(clock->get_notify_units() == 2);
	clock->set_notify_units(-1);
	CHECK(clock->get_notify_units() == Clock::ALL_UNITS);
	clock->set_notify_units(0xFFFF00);
	CHECK(clock->get_notify_units() == 0);
}

TEST_CASE("[Clock] Changes emit changed once, equal values do not") {
	Ref<Clock> clock;
	clock.instantiate();
	changed_count = 0;
	clock->connect_changed(callable_mp_static(&count_changed));
	clock->set_time_scale(1.0); // Same as the default.
	clock->set_start_time(0.0);
	clock->set_clock_name(StringName());
	CHECK(changed_count == 0);
	clock->set_time_scale(3.0);
	CHECK(changed_count == 1);
	clock->set_clock_name("a");
	CHECK(changed_count == 2);
}

TEST_CASE("[Clock] Binding: properties and enum constants") {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set("time_scale", 4.0);
	clock->set("kind", int(Clock::CLOCK_KIND_REAL));
	CHECK(double(clock->get("time_scale")) == 4.0);
	CHECK(int(clock->get("kind")) == Clock::CLOCK_KIND_REAL);
	CHECK(ClassDB::get_integer_constant("Clock", "CLOCK_KIND_SIMULATION") == int(Clock::CLOCK_KIND_SIMULATION));
	CHECK(ClassDB::get_integer_constant("Clock", "CLOCK_UNIT_YEAR") == int(Clock::CLOCK_UNIT_YEAR));
	CHECK(ClassDB::get_integer_constant("Clock", "PROCESS_CALLBACK_PHYSICS") == int(Clock::PROCESS_CALLBACK_PHYSICS));
}

} // namespace TestClock
