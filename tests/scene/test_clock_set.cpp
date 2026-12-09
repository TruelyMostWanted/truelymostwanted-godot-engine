/**************************************************************************/
/*  test_clock_set.cpp                                                    */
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

TEST_FORCE_LINK(test_clock_set)

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/main/time_server.h"
#include "scene/resources/clock_set.h"
#include "tests/test_utils.h"

namespace TestClockSet {

static Ref<Clock> make_clock(const StringName &p_name) {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_clock_name(p_name);
	clock->set_kind(Clock::CLOCK_KIND_SIMULATION);
	clock->set_notify_units(0);
	return clock;
}

TEST_CASE("[ClockSet] Empty by default, keeps the order of its clocks") {
	Ref<ClockSet> set;
	set.instantiate();
	CHECK(set->get_clocks().is_empty());

	TypedArray<Clock> list;
	list.push_back(make_clock("b"));
	list.push_back(make_clock("a"));
	set->set_clocks(list);
	REQUIRE(set->get_clocks().size() == 2);
	CHECK(Ref<Clock>(set->get_clocks()[0])->get_clock_name() == StringName("b"));
	CHECK(Ref<Clock>(set->get_clocks()[1])->get_clock_name() == StringName("a"));
}

TEST_CASE("[ClockSet] Saves and loads the clocks with calendar and values") {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	calendar->set_hours_per_day(18);
	Ref<Clock> world = make_clock("world");
	world->set_time_scale(12.0);
	world->set_start_time(3600.0);
	world->set_calendar(calendar);
	TypedArray<Clock> list;
	list.push_back(world);
	Ref<ClockSet> set;
	set.instantiate();
	set->set_clocks(list);

	const String path = TestUtils::get_temp_path("clock_set_roundtrip.tres");
	REQUIRE(ResourceSaver::save(set, path) == OK);
	const Ref<ClockSet> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_clocks().size() == 1);
	const Ref<Clock> back = loaded->get_clocks()[0];
	REQUIRE(back.is_valid());
	CHECK(back->get_clock_name() == StringName("world"));
	CHECK(back->get_kind() == Clock::CLOCK_KIND_SIMULATION);
	CHECK(back->get_time_scale() == 12.0);
	CHECK(back->get_start_time() == 3600.0);
	CHECK(back->get_notify_units() == 0);
	REQUIRE(back->get_calendar().is_valid());
	CHECK(back->get_calendar()->get_hours_per_day() == 18);
}

TEST_CASE("[ClockSet][TimeServer] A set listed in the suggestions and added clock by clock") {
	TimeServer *server = TimeServer::get_singleton();
	TypedArray<Clock> list;
	list.push_back(make_clock("set_a"));
	list.push_back(Ref<Clock>()); // A null entry in the list must not be dereferenced by the caller.
	list.push_back(make_clock("set_b"));
	Ref<ClockSet> set;
	set.instantiate();
	set->set_clocks(list);

	for (int idx = 0; idx < set->get_clocks().size(); idx++) {
		const Ref<Clock> clock = set->get_clocks()[idx];
		if (clock.is_valid()) {
			server->add_clock(clock);
		}
	}
	CHECK(server->has_clock("set_a"));
	CHECK(server->has_clock("set_b"));
	const String suggestions = TimeServer::get_clock_suggestions();
	CHECK(suggestions.contains("set_a"));
	CHECK(suggestions.contains("set_b"));
	CHECK(suggestions.contains("game"));
	server->remove_clock("set_a");
	server->remove_clock("set_b");
	CHECK_FALSE(TimeServer::get_clock_suggestions().contains("set_a"));
}

} // namespace TestClockSet
