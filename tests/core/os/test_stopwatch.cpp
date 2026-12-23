/**************************************************************************/
/*  test_stopwatch.cpp                                                    */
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

TEST_FORCE_LINK(test_stopwatch)

#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/stopwatch.h"
#include "core/variant/variant.h"
#include "tests/test_tools.h"

namespace TestStopwatch {

static uint64_t now() {
	return OS::get_singleton()->get_ticks_usec();
}

// Busy waiting, so that the test does not depend on how exactly the system sleeps.
static void let_pass(uint64_t p_microseconds) {
	const uint64_t begin = now();
	while (now() - begin < p_microseconds) {
	}
}

static int64_t microseconds_of(const Ref<Stopwatch> &p_stopwatch) {
	return p_stopwatch->get_elapsed().total_microseconds;
}

TEST_CASE("[Stopwatch] REQ-1: start, stop and read") {
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();
	stopwatch->start();
	let_pass(2000);
	stopwatch->stop();

	const int64_t measured = microseconds_of(stopwatch);
	CHECK(measured >= 2000);

	let_pass(1000);
	CHECK_MESSAGE(microseconds_of(stopwatch) == measured, "A stopped stopwatch keeps its time.");
}

TEST_CASE("[Stopwatch] REQ-2: as exact as the clock of the engine") {
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();

	const uint64_t outer_begin = now();
	stopwatch->start();
	const uint64_t inner_begin = now();
	let_pass(500);
	const uint64_t inner_end = now();
	stopwatch->stop();
	const uint64_t outer_end = now();

	CHECK(microseconds_of(stopwatch) >= int64_t(inner_end - inner_begin));
	CHECK(microseconds_of(stopwatch) <= int64_t(outer_end - outer_begin));
}

TEST_CASE("[Stopwatch] REQ-3: read while it runs") {
	Ref<Stopwatch> stopwatch = Stopwatch::start_new();
	TimeSpan last = stopwatch->get_elapsed();
	bool went_back = false;
	for (int i = 0; i < 1000; i++) {
		const TimeSpan current = stopwatch->get_elapsed();
		went_back = went_back || current < last;
		last = current;
	}
	CHECK_FALSE(went_back);

	let_pass(1000);
	CHECK(stopwatch->get_elapsed() > last);
	CHECK_MESSAGE(stopwatch->is_running(), "Reading does not stop it.");
}

TEST_CASE("[Stopwatch] REQ-4: several intervals add up") {
	Ref<Stopwatch> stopwatch = Stopwatch::start_new();
	let_pass(1000);
	stopwatch->stop();
	const int64_t first = microseconds_of(stopwatch);

	let_pass(20000); // Not measured.

	const uint64_t outer_begin = now();
	stopwatch->start();
	let_pass(1000);
	stopwatch->stop();
	const uint64_t outer_end = now();

	CHECK(microseconds_of(stopwatch) >= first + 1000);
	CHECK_MESSAGE(microseconds_of(stopwatch) <= first + int64_t(outer_end - outer_begin), "The pause does not count.");
}

TEST_CASE("[Stopwatch] REQ-5: reset stops at zero") {
	Ref<Stopwatch> stopwatch = Stopwatch::start_new();
	let_pass(1000);

	SUBCASE("While it runs") {
		stopwatch->reset();
	}
	SUBCASE("After a stop") {
		stopwatch->stop();
		stopwatch->reset();
	}

	CHECK_FALSE(stopwatch->is_running());
	CHECK(microseconds_of(stopwatch) == 0);
	let_pass(100);
	CHECK(microseconds_of(stopwatch) == 0);
}

TEST_CASE("[Stopwatch] REQ-6: restart begins at zero and runs") {
	Ref<Stopwatch> stopwatch = Stopwatch::start_new();
	let_pass(20000);

	SUBCASE("While it runs") {
	}
	SUBCASE("After a stop") {
		stopwatch->stop();
	}

	const uint64_t outer_begin = now();
	stopwatch->restart();
	CHECK(stopwatch->is_running());
	let_pass(1000);
	stopwatch->stop();
	const uint64_t outer_end = now();

	CHECK(microseconds_of(stopwatch) >= 1000);
	CHECK_MESSAGE(microseconds_of(stopwatch) <= int64_t(outer_end - outer_begin), "The time before the restart is gone.");
}

TEST_CASE("[Stopwatch] REQ-7: create and start in one line") {
	Ref<Stopwatch> stopwatch = Stopwatch::start_new();
	REQUIRE(stopwatch.is_valid());
	CHECK(stopwatch->is_running());
	let_pass(1000);
	CHECK(microseconds_of(stopwatch) >= 1000);

	CHECK_MESSAGE(Stopwatch::start_new() != stopwatch, "Every call creates a new one.");
}

TEST_CASE("[Stopwatch] REQ-8: ask whether it runs") {
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();
	CHECK_FALSE(stopwatch->is_running());
	stopwatch->start();
	CHECK(stopwatch->is_running());
	stopwatch->stop();
	CHECK_FALSE(stopwatch->is_running());
	stopwatch->restart();
	CHECK(stopwatch->is_running());
	stopwatch->reset();
	CHECK_FALSE(stopwatch->is_running());
}

TEST_CASE("[Stopwatch] REQ-10: printing shows the measured time") {
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();
	CHECK(stopwatch->to_string() == "00:00:00");

	stopwatch->start();
	let_pass(1000);
	stopwatch->stop();
	CHECK(stopwatch->to_string() == stopwatch->get_elapsed().to_text());
	CHECK(Variant(stopwatch).stringify() == stopwatch->get_elapsed().to_text());
	CHECK(stopwatch->to_string() != "00:00:00");
}

TEST_CASE("[Stopwatch] REQ-13: a call too many does no harm") {
	ErrorDetector errors;
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();
	CHECK_MESSAGE(microseconds_of(stopwatch) == 0, "Zero before the first start.");
	stopwatch->stop();
	stopwatch->reset();
	CHECK_FALSE(stopwatch->is_running());
	CHECK(microseconds_of(stopwatch) == 0);

	stopwatch->start();
	let_pass(1000);
	stopwatch->start();
	CHECK_MESSAGE(microseconds_of(stopwatch) >= 1000, "The first start counts.");

	stopwatch->stop();
	const int64_t measured = microseconds_of(stopwatch);
	let_pass(1000);
	stopwatch->stop();
	CHECK_MESSAGE(microseconds_of(stopwatch) == measured, "The first stop counts.");
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[Stopwatch] REQ-14, REQ-19: elapsed is visible, read-only, not stored and has no setter") {
	PropertyInfo info;
	REQUIRE(ClassDB::get_property_info("Stopwatch", "elapsed", &info));
	CHECK(info.type == Variant::TIME_SPAN);
	CHECK((info.usage & PROPERTY_USAGE_EDITOR) != 0);
	CHECK((info.usage & PROPERTY_USAGE_READ_ONLY) != 0);
	CHECK((info.usage & PROPERTY_USAGE_STORAGE) == 0);
	CHECK(ClassDB::get_property_setter("Stopwatch", "elapsed") == StringName());
	CHECK(ClassDB::get_property_getter("Stopwatch", "elapsed") == StringName("get_elapsed"));
}

TEST_CASE("[Stopwatch] REQ-15: several do not disturb each other") {
	Ref<Stopwatch> outer = Stopwatch::start_new();
	let_pass(1000);
	Ref<Stopwatch> inner = Stopwatch::start_new();
	let_pass(1000);
	inner->stop();
	const int64_t inner_time = microseconds_of(inner);

	CHECK(outer->is_running());
	CHECK(microseconds_of(outer) >= inner_time + 1000);

	outer->reset();
	CHECK(microseconds_of(inner) == inner_time);
}

} // namespace TestStopwatch
