/**************************************************************************/
/*  test_clock_calendar.cpp                                               */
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

TEST_FORCE_LINK(test_clock_calendar)

#include "scene/resources/clock_calendar.h"
#include "tests/signal_watcher.h"

namespace TestClockCalendar {

static Ref<ClockCalendar> make_calendar(std::initializer_list<int> p_days) {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	PackedInt32Array days;
	for (int day : p_days) {
		days.push_back(day);
	}
	calendar->set_days_per_month(days);
	return calendar;
}

TEST_CASE("[ClockCalendar] Defaults are the Gregorian layout without leap years") {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	CHECK(calendar->get_hours_per_day() == 24);
	CHECK(calendar->get_minutes_per_hour() == 60);
	CHECK(calendar->get_month_count() == 12);
	CHECK(calendar->get_days_per_year() == 365);
	CHECK(calendar->get_seconds_per_hour() == 3600);
	CHECK(calendar->get_seconds_per_day() == 86400);
	CHECK(calendar->get_weekday_count() == 7);
	CHECK(calendar->get_month_names().is_empty());
}

TEST_CASE("[ClockCalendar] Own world: hours, minutes and weekday names change the lengths") {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	calendar->set_hours_per_day(20);
	calendar->set_minutes_per_hour(50);
	CHECK(calendar->get_seconds_per_hour() == 3000);
	CHECK(calendar->get_seconds_per_day() == 60000);

	PackedStringArray weekdays;
	weekdays.push_back("A");
	weekdays.push_back("B");
	weekdays.push_back("C");
	calendar->set_weekday_names(weekdays);
	CHECK(calendar->get_weekday_count() == 3);
	calendar->set_weekday_names(PackedStringArray());
	CHECK(calendar->get_weekday_count() == 7); // Empty falls back to seven.
}

TEST_CASE("[ClockCalendar] Invalid values are rejected") {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	ERR_PRINT_OFF;
	calendar->set_hours_per_day(0);
	calendar->set_hours_per_day(-3);
	calendar->set_minutes_per_hour(0);
	calendar->set_days_per_month(PackedInt32Array());
	calendar->set_days_per_month(make_calendar({ 10 })->get_days_per_month()); // Valid, so it is applied.
	PackedInt32Array bad;
	bad.push_back(10);
	bad.push_back(0);
	calendar->set_days_per_month(bad);
	ERR_PRINT_ON;
	CHECK(calendar->get_hours_per_day() == 24);
	CHECK(calendar->get_minutes_per_hour() == 60);
	CHECK(calendar->get_month_count() == 1); // The bad array did not replace the valid one.
	CHECK(calendar->get_days_per_year() == 10);
}

TEST_CASE("[ClockCalendar] split_days at month and year borders") {
	const Ref<ClockCalendar> calendar = make_calendar({ 31, 28, 31 }); // 90 days per year.
	int64_t year;
	int month, day, weekday;

	calendar->split_days(0, year, month, day, weekday);
	CHECK(year == 1);
	CHECK(month == 1);
	CHECK(day == 1);
	CHECK(weekday == 0);

	calendar->split_days(30, year, month, day, weekday);
	CHECK(month == 1);
	CHECK(day == 31);
	calendar->split_days(31, year, month, day, weekday);
	CHECK(month == 2);
	CHECK(day == 1);
	calendar->split_days(89, year, month, day, weekday);
	CHECK(year == 1);
	CHECK(month == 3);
	CHECK(day == 31);
	calendar->split_days(90, year, month, day, weekday);
	CHECK(year == 2);
	CHECK(month == 1);
	CHECK(day == 1);
	CHECK(weekday == 90 % 7);
}

TEST_CASE("[ClockCalendar] Times before the epoch count backwards") {
	const Ref<ClockCalendar> calendar = make_calendar({ 31, 28, 31 });
	int64_t year;
	int month, day, weekday;
	calendar->split_days(-1, year, month, day, weekday);
	CHECK(year == 0);
	CHECK(month == 3);
	CHECK(day == 31);
	CHECK(weekday == 6); // Weekdays never go negative.
	calendar->split_days(-90, year, month, day, weekday);
	CHECK(year == 0);
	CHECK(month == 1);
	CHECK(day == 1);
	calendar->split_days(-91, year, month, day, weekday);
	CHECK(year == -1);
	CHECK(weekday >= 0);
	CHECK(weekday < 7);
}

TEST_CASE("[ClockCalendar] floor_div rounds toward negative infinity") {
	CHECK(ClockCalendar::floor_div(7, 2) == 3);
	CHECK(ClockCalendar::floor_div(-7, 2) == -4);
	CHECK(ClockCalendar::floor_div(-8, 2) == -4);
	CHECK(ClockCalendar::floor_div(0, 5) == 0);
	CHECK(ClockCalendar::floor_div(7, -2) == -4);
}

TEST_CASE("[ClockCalendar] days_from_date inverts split_days, also out of range dates") {
	const Ref<ClockCalendar> calendar = make_calendar({ 10, 20, 5 });
	for (int64_t index = -40; index < 100; index++) {
		int64_t year;
		int month, day, weekday;
		calendar->split_days(index, year, month, day, weekday);
		CHECK(calendar->days_from_date(year, month, day) == index);
	}
	// A month past the end does not read outside the array.
	CHECK(calendar->days_from_date(1, 99, 1) == 35);
	// One month calendar: the month never changes.
	const Ref<ClockCalendar> single = make_calendar({ 7 });
	int64_t year;
	int month, day, weekday;
	single->split_days(20, year, month, day, weekday);
	CHECK(year == 3);
	CHECK(month == 1);
	CHECK(day == 7);
}

TEST_CASE("[ClockCalendar] Changes emit changed") {
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	calendar->set_hours_per_day(24); // Unchanged: no signal.
	SIGNAL_WATCH(calendar.ptr(), "changed");
	calendar->set_hours_per_day(24);
	SIGNAL_CHECK_FALSE("changed");
	calendar->set_hours_per_day(10);
	Array args;
	args.push_back(Array());
	SIGNAL_CHECK("changed", args);
	SIGNAL_UNWATCH(calendar.ptr(), "changed");
}

} // namespace TestClockCalendar
