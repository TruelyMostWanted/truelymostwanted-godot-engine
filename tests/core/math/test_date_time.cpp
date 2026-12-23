/**************************************************************************/
/*  test_date_time.cpp                                                    */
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

TEST_FORCE_LINK(test_date_time)

#include "core/math/date_time.h"
#include "core/math/time_span.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/translation_server.h"
#include "core/variant/dictionary.h"
#include "tests/test_tools.h"

namespace TestDateTime {

// 24 December 2026, 18:30 in Berlin.
static constexpr int64_t EVENT = 1798133400;

static DateTime date_of(int64_t p_unix_time) {
	return DateTime::from_unix_microseconds(p_unix_time * 1000000);
}

// 01:00 UTC on the last Sunday of March or October, calculated with `Time`.
static int64_t last_sunday(int64_t p_year, int p_month) {
	Dictionary day;
	day["year"] = p_year;
	day["month"] = p_month;
	day["day"] = 31;
	day["hour"] = 1;
	const int64_t last_day = Time::get_singleton()->get_unix_time_from_datetime_dict(day);
	const int64_t weekday = Time::get_singleton()->get_datetime_dict_from_unix_time(last_day)["weekday"];
	return last_day - weekday * 24 * 60 * 60;
}

static int berlin_rule(int64_t p_unix_time) {
	const int64_t year = Time::get_singleton()->get_datetime_dict_from_unix_time(p_unix_time)["year"];
	return p_unix_time >= last_sunday(year, 3) && p_unix_time < last_sunday(year, 10) ? 120 : 60;
}

static int new_york_winter_rule(int64_t p_unix_time) {
	return -300;
}

static int tokyo_rule(int64_t p_unix_time) {
	return 540;
}

// The clock jumps from 00:00 to 01:00 on 29 March 2026.
static int midnight_jump_rule(int64_t p_unix_time) {
	return p_unix_time < 1774742400 ? 0 : 60;
}

// Replaces the time zone of this machine until the end of the scope.
struct ZoneScope {
	ZoneScope(int (*p_rule)(int64_t)) { DateTime::set_test_offset_rule(p_rule); }
	~ZoneScope() { DateTime::set_test_offset_rule(nullptr); }
};

// The expression gives the expected value and prints an error.
#define CHECK_ERROR(m_expression, m_expected) \
	{ \
		ErrorDetector detector; \
		ERR_PRINT_OFF; \
		const auto result = m_expression; \
		ERR_PRINT_ON; \
		CHECK(result == m_expected); \
		CHECK(detector.has_error); \
	}

TEST_CASE("[DateTime] REQ-1: the current date and time") {
	ErrorDetector errors;
	const double before = OS::get_singleton()->get_unix_time();
	const DateTime now = DateTime::now();
	const double after = OS::get_singleton()->get_unix_time();
	CHECK_FALSE(now.is_empty());
	CHECK(now >= DateTime::from_unix_time(before));
	CHECK(now <= DateTime::from_unix_time(after));
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-2: create from parts") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	CHECK(DateTime::from_parts(2026, 12, 24, 18, 30, 0) == date_of(EVENT));
	CHECK(DateTime::from_parts(2026, 12, 24, 18, 30, 12) == date_of(EVENT + 12));
	// Without a time it is 00:00.
	CHECK(DateTime::from_parts(2026, 12, 24) == date_of(EVENT - 18 * 3600 - 30 * 60));
	CHECK(DateTime::from_parts(1970, 1, 1, 0, 0, 0, DateTime::UTC) == date_of(0));
	CHECK(DateTime::from_parts(1, 1, 1, 0, 0, 0, DateTime::UTC) == date_of(-62135596800));
	CHECK(DateTime::from_parts(9999, 12, 31, 23, 59, 59, DateTime::UTC) == date_of(253402300799));
	CHECK(DateTime::from_parts(2028, 2, 29, 0, 0, 0, DateTime::UTC).is_set);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-3: read the parts in local time") {
	ZoneScope zone(&berlin_rule);
	const DateTime date = DateTime::from_unix_microseconds(EVENT * 1000000 + 12002400);
	CHECK(date.get_year() == 2026);
	CHECK(date.get_month() == 12);
	CHECK(date.get_day() == 24);
	CHECK(date.get_hour() == 18);
	CHECK(date.get_minute() == 30);
	CHECK(date.get_second() == 12);
	CHECK(date.get_millisecond() == 2);
	CHECK(date.get_microsecond() == 400);
	CHECK(date.get_weekday() == 4);

	const Dictionary parts = date.to_dictionary();
	CHECK(parts.size() == 9);
	CHECK(int64_t(parts["year"]) == 2026);
	CHECK(int64_t(parts["month"]) == 12);
	CHECK(int64_t(parts["day"]) == 24);
	CHECK(int64_t(parts["weekday"]) == 4);
	CHECK(int64_t(parts["hour"]) == 18);
	CHECK(int64_t(parts["minute"]) == 30);
	CHECK(int64_t(parts["second"]) == 12);
	CHECK(int64_t(parts["millisecond"]) == 2);
	CHECK(int64_t(parts["microsecond"]) == 400);
}

TEST_CASE("[DateTime] REQ-3: the calendar is the one of Time") {
	bool same = true;
	for (int64_t time = -62135596800; time <= 253402300799; time += 997 * 86400 + 3661) {
		const Dictionary parts = date_of(time).to_dictionary(DateTime::UTC);
		const Dictionary expected = Time::get_singleton()->get_datetime_dict_from_unix_time(time);
		for (const char *part : { "year", "month", "day", "weekday", "hour", "minute", "second" }) {
			same = same && int64_t(parts[part]) == int64_t(expected[part]);
		}
		same = same && Time::get_singleton()->get_unix_time_from_datetime_dict(parts) == time;
	}
	CHECK(same);

	// The change of each year, there and back.
	bool years_fit = true;
	for (int64_t year = 1; year < 9999; year++) {
		const DateTime last = DateTime::from_parts(year, 12, 31, 0, 0, 0, DateTime::UTC);
		const DateTime first = DateTime::from_parts(year + 1, 1, 1, 0, 0, 0, DateTime::UTC);
		years_fit = years_fit && first.unix_microseconds - last.unix_microseconds == 86400000000;
		years_fit = years_fit && int64_t(last.to_dictionary(DateTime::UTC)["year"]) == year;
		years_fit = years_fit && int64_t(first.to_dictionary(DateTime::UTC)["year"]) == year + 1;
	}
	CHECK(years_fit);
}

TEST_CASE("[DateTime] REQ-4: UTC and fixed offsets") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	const DateTime date = date_of(EVENT);
	CHECK(int64_t(date.to_dictionary(DateTime::UTC)["hour"]) == 17);
	CHECK(int64_t(date.to_dictionary(60)["hour"]) == 18);
	CHECK(int64_t(date.to_dictionary(540)["hour"]) == 2);
	CHECK(int64_t(date.to_dictionary(540)["day"]) == 25);
	CHECK(int64_t(date.to_dictionary(540)["weekday"]) == 5);
	CHECK(int64_t(date.to_dictionary(-210)["hour"]) == 14);
	CHECK(int64_t(date.to_dictionary(-210)["minute"]) == 0);
	CHECK(DateTime::from_parts(2026, 12, 24, 17, 30, 0, DateTime::UTC) == date);
	CHECK(DateTime::from_parts(2026, 12, 25, 2, 30, 0, 540) == date);
	CHECK(DateTime::from_parts(2026, 12, 24, 3, 30, 0, -840) == date);
	CHECK(DateTime::from_parts(2026, 12, 25, 7, 30, 0, 840) == date);
	CHECK_FALSE(errors.has_error);

	// The last one would be UTC as a 32-bit number.
	for (const int64_t offset : { int64_t(1), int64_t(20), int64_t(855), int64_t(-855), int64_t(4294967296) }) {
		CHECK_ERROR(DateTime::from_parts(2026, 12, 24, 17, 30, 0, offset), DateTime());
		CHECK_ERROR(date.to_dictionary(offset).size(), 0);
		CHECK_ERROR(date.start_of_day(offset), DateTime());
	}
}

TEST_CASE("[DateTime] REQ-5: compare") {
	const DateTime early = date_of(EVENT);
	const DateTime late = DateTime::from_unix_microseconds(EVENT * 1000000 + 1);
	CHECK(early == date_of(EVENT));
	CHECK_FALSE(early == late);
	CHECK(early != late);
	CHECK_FALSE(early != date_of(EVENT));
	CHECK(early < late);
	CHECK_FALSE(late < early);
	CHECK_FALSE(early < date_of(EVENT));
	CHECK(early <= late);
	CHECK(early <= date_of(EVENT));
	CHECK_FALSE(late <= early);
	CHECK(late > early);
	CHECK_FALSE(early > date_of(EVENT));
	CHECK(late >= early);
	CHECK(early >= date_of(EVENT));
	CHECK_FALSE(early >= late);
}

TEST_CASE("[DateTime] REQ-9: the summer time of that date counts") {
	ZoneScope zone(&berlin_rule);
	CHECK(date_of(1782900000).get_hour() == 12); // 1 July 2026, 10:00 UTC.
	CHECK(date_of(EVENT).get_hour() == 18); // 24 December 2026, 17:30 UTC.
	CHECK(DateTime::from_parts(2026, 7, 1, 12) == date_of(1782900000));
}

TEST_CASE("[DateTime] REQ-10: clock times that do not exist or come twice") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	// The clock jumps from 02:00 to 03:00 at 01:00 UTC.
	const int64_t spring = 1774746000;
	const DateTime moved = DateTime::from_parts(2026, 3, 29, 2, 30);
	CHECK(moved == date_of(spring + 30 * 60));
	CHECK(moved.get_hour() == 3);
	CHECK(moved.get_minute() == 30);
	CHECK(DateTime::from_parts(2026, 3, 29, 1, 59) == date_of(spring - 60));
	CHECK(DateTime::from_parts(2026, 3, 29, 2, 0) == date_of(spring));
	CHECK(DateTime::from_parts(2026, 3, 29, 3, 0) == date_of(spring));
	CHECK(DateTime::from_parts(2026, 3, 29, 3, 30) == date_of(spring + 30 * 60));
	// The clock goes back from 03:00 to 02:00 at 01:00 UTC.
	const int64_t autumn = 1792890000;
	CHECK(DateTime::from_parts(2026, 10, 25, 1, 59) == date_of(autumn - 61 * 60));
	CHECK(DateTime::from_parts(2026, 10, 25, 2, 0) == date_of(autumn - 60 * 60));
	CHECK(DateTime::from_parts(2026, 10, 25, 2, 30) == date_of(autumn - 30 * 60));
	CHECK(DateTime::from_parts(2026, 10, 25, 3, 0) == date_of(autumn + 60 * 60));
	CHECK(date_of(autumn + 30 * 60).get_hour() == 2);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-15: an empty date") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	const DateTime empty;
	CHECK(empty.is_empty());
	CHECK_FALSE(date_of(0).is_empty());
	CHECK(empty.get_year() == 0);
	CHECK(empty.get_month() == 0);
	CHECK(empty.get_day() == 0);
	CHECK(empty.get_hour() == 0);
	CHECK(empty.get_minute() == 0);
	CHECK(empty.get_second() == 0);
	CHECK(empty.get_millisecond() == 0);
	CHECK(empty.get_microsecond() == 0);
	CHECK(empty.get_weekday() == 0);
	CHECK(empty.get_unix_time() == 0.0);
	CHECK(empty.get_unix_microseconds() == 0);
	CHECK(empty.to_dictionary().is_empty());
	CHECK(empty.start_of_day().is_empty());
	// Before every other date, also the earliest one.
	CHECK(empty == DateTime());
	CHECK(empty != date_of(0));
	CHECK(empty < DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));
	CHECK(date_of(-1) > empty);
	CHECK_FALSE(date_of(-1) < empty);
	CHECK_FALSE(empty < DateTime());
	CHECK(empty <= DateTime());
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-16: a wrong date gives an error and no date") {
	CHECK_ERROR(DateTime::from_parts(2026, 2, 30), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 2, 29), DateTime());
	CHECK_ERROR(DateTime::from_parts(1900, 2, 29), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 4, 31), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 1, 0), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 0, 1), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 13, 1), DateTime());
	CHECK_ERROR(DateTime::from_parts(0, 1, 1), DateTime());
	CHECK_ERROR(DateTime::from_parts(10000, 1, 1), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 1, 1, 24), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 1, 1, -1), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 1, 1, 0, 60), DateTime());
	CHECK_ERROR(DateTime::from_parts(2026, 1, 1, 0, 0, 60), DateTime());

	ErrorDetector errors;
	CHECK(DateTime::days_in_month(2028, 2) == 29);
	CHECK(DateTime::days_in_month(2026, 2) == 28);
	CHECK(DateTime::days_in_month(1900, 2) == 28);
	CHECK(DateTime::days_in_month(2000, 2) == 29);
	CHECK(DateTime::days_in_month(2026, 4) == 30);
	CHECK(DateTime::days_in_month(2026, 12) == 31);
	CHECK_FALSE(errors.has_error);
	CHECK_ERROR(DateTime::days_in_month(2026, 0), 0);
	CHECK_ERROR(DateTime::days_in_month(2026, 13), 0);
	CHECK_ERROR(DateTime::days_in_month(0, 1), 0);
	CHECK_ERROR(DateTime::days_in_month(10000, 1), 0);
}

TEST_CASE("[DateTime] REQ-17: out of range stays at the limit") {
	const DateTime earliest = DateTime::from_unix_microseconds(-62135596800000000);
	const DateTime latest = DateTime::from_unix_microseconds(253402300799999999);
	CHECK_ERROR(DateTime::from_unix_microseconds(-62135596800000001), earliest);
	CHECK_ERROR(DateTime::from_unix_microseconds(253402300800000000), latest);
	CHECK_ERROR(DateTime::from_unix_microseconds(INT64_MIN), earliest);
	CHECK_ERROR(DateTime::from_unix_microseconds(INT64_MAX), latest);
	CHECK_ERROR(DateTime::from_unix_time(-1e300), earliest);
	CHECK_ERROR(DateTime::from_unix_time(Math::INF), latest);
	CHECK_ERROR(DateTime::from_parts(1, 1, 1, 0, 0, 0, 60), earliest);
	CHECK_ERROR(DateTime::from_parts(9999, 12, 31, 23, 59, 59, -60), latest);

	// Where local time would leave the range, the parts show UTC.
	ErrorDetector errors;
	{
		ZoneScope zone(&new_york_winter_rule);
		CHECK(earliest.get_year() == 1);
		CHECK(earliest.get_day() == 1);
		CHECK(earliest.get_hour() == 0);
		CHECK(latest.get_hour() == 18);
	}
	{
		ZoneScope zone(&tokyo_rule);
		CHECK(latest.get_year() == 9999);
		CHECK(latest.get_day() == 31);
		CHECK(latest.get_hour() == 23);
		CHECK(earliest.get_hour() == 9);
		// The day begins before the range.
		CHECK(earliest.start_of_day() == earliest);
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-19: the same day") {
	ErrorDetector errors;
	{
		ZoneScope zone(&berlin_rule);
		// 23:30 and 00:30 in Berlin are one day in UTC.
		const DateTime evening = DateTime::from_parts(2026, 7, 1, 23, 30);
		const DateTime night = DateTime::from_parts(2026, 7, 2, 0, 30);
		CHECK(evening.start_of_day() == DateTime::from_parts(2026, 7, 1));
		CHECK(evening.start_of_day() != night.start_of_day());
		CHECK(evening.start_of_day(DateTime::UTC) == night.start_of_day(DateTime::UTC));
		CHECK(evening.start_of_day(DateTime::UTC) == DateTime::from_parts(2026, 7, 1, 0, 0, 0, DateTime::UTC));
		// The day the clock changes has 23 hours.
		CHECK(DateTime::from_parts(2026, 3, 29, 12).start_of_day() == DateTime::from_parts(2026, 3, 28, 23, 0, 0, DateTime::UTC));
		// Before 1970 too.
		CHECK(DateTime::from_unix_microseconds(-1).start_of_day(DateTime::UTC) == date_of(-86400));
	}
	{
		// This day has no 00:00, it begins at 01:00.
		ZoneScope zone(&midnight_jump_rule);
		const DateTime start = DateTime::from_parts(2026, 3, 29, 12).start_of_day();
		CHECK(start == date_of(1774742400));
		CHECK(start.get_hour() == 1);
		CHECK(start.get_day() == 29);
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[DateTime] REQ-20: Unix time") {
	ErrorDetector errors;
	CHECK(DateTime::from_unix_time(double(EVENT)) == date_of(EVENT));
	CHECK(date_of(EVENT).get_unix_time() == 1798133400.0);
	CHECK(date_of(EVENT).get_unix_microseconds() == 1798133400000000);
	CHECK(DateTime::from_unix_time(0.0024).get_unix_microseconds() == 2400);
	CHECK(DateTime::from_unix_time(1798133400.5).get_unix_microseconds() == 1798133400500000);
	CHECK(DateTime::from_unix_microseconds(1798133400500000).get_unix_time() == 1798133400.5);
	const DateTime before_1970 = DateTime::from_unix_time(-0.25);
	CHECK(before_1970.get_unix_microseconds() == -250000);
	CHECK(before_1970.get_second() == 59);
	CHECK(before_1970.get_millisecond() == 750);
	CHECK(DateTime::from_unix_microseconds(0).is_set);
	CHECK_FALSE(errors.has_error);
	CHECK_ERROR(DateTime::from_unix_time(Math::NaN), DateTime());
}

TEST_CASE("[DateTime] REQ-30: a birthday in UTC is the same day everywhere") {
	const DateTime birthday = DateTime::from_parts(2000, 12, 24, 0, 0, 0, DateTime::UTC);
	CHECK(birthday == date_of(977616000));
	for (int (*rule)(int64_t) : { &berlin_rule, &new_york_winter_rule, &tokyo_rule }) {
		ZoneScope zone(rule);
		CHECK(DateTime::from_parts(2000, 12, 24, 0, 0, 0, DateTime::UTC) == birthday);
		CHECK(int64_t(birthday.to_dictionary(DateTime::UTC)["day"]) == 24);
		CHECK(int64_t(birthday.to_dictionary(DateTime::UTC)["month"]) == 12);
	}
	ZoneScope zone(&new_york_winter_rule);
	CHECK(birthday.get_day() == 23);
}

TEST_CASE("[DateTime] REQ-31: the system knows the offset of each moment") {
	const OS *os = OS::get_singleton();
	// The clock of this machine shows UTC plus the offset.
	const int64_t before = int64_t(Math::floor(os->get_unix_time()));
	const int64_t clock = Time::get_singleton()->get_unix_time_from_datetime_dict(Time::get_singleton()->get_datetime_dict_from_system(false));
	const int64_t after = int64_t(Math::floor(os->get_unix_time()));
	const int64_t offset = int64_t(os->get_utc_offset_minutes(before, false)) * 60;
	CHECK(clock >= before + offset);
	CHECK(clock <= after + offset);

	// Every zone: a clock time leads back to its moment, or to the first of two.
	bool leads_back = true;
	for (int64_t time = 0; time < 4102444800; time += 6 * 86400 + 3600) {
		const int64_t local = time + int64_t(os->get_utc_offset_minutes(time, false)) * 60;
		const int local_offset = os->get_utc_offset_minutes(local, true);
		const int64_t back = local - int64_t(local_offset) * 60;
		leads_back = leads_back && back <= time && os->get_utc_offset_minutes(back, false) == local_offset;
	}
	CHECK(leads_back);

	// No zone was ever 16 hours away from UTC, also at both ends of the range.
	for (const int64_t time : { int64_t(-62135596800), int64_t(-11644473600), int64_t(-5000000000), int64_t(253402300799) }) {
		CHECK(Math::abs(os->get_utc_offset_minutes(time, false)) < 16 * 60);
		CHECK(Math::abs(os->get_utc_offset_minutes(time, true)) < 16 * 60);
	}

	ErrorDetector errors;
	const DateTime date = DateTime::from_parts(2026, 12, 24, 18, 30, 12);
	CHECK(date.get_year() == 2026);
	CHECK(date.get_month() == 12);
	CHECK(date.get_day() == 24);
	CHECK(date.get_hour() == 18);
	CHECK(date.get_minute() == 30);
	CHECK(date.get_second() == 12);
	CHECK_FALSE(errors.has_error);
}

// Changing the date gives the expected value and prints no error.
#define CHECK_CHANGED(m_date, m_change, m_expected) \
	{ \
		ErrorDetector detector; \
		DateTime changed = m_date; \
		changed.m_change; \
		CHECK(changed == m_expected); \
		CHECK_FALSE(detector.has_error); \
	}

// Changing the date prints an error and gives the expected value.
#define CHECK_CHANGE_ERROR(m_date, m_change, m_expected) \
	{ \
		ErrorDetector detector; \
		DateTime changed = m_date; \
		ERR_PRINT_OFF; \
		changed.m_change; \
		ERR_PRINT_ON; \
		CHECK(changed == m_expected); \
		CHECK(detector.has_error); \
	}

TEST_CASE("[DateTime] REQ-32: change one part") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = DateTime::from_unix_microseconds(EVENT * 1000000 + 12002400); // 18:30:12.002400
	const int64_t rest = 12002400;
	const auto with_rest = [&](const DateTime &p_date) { return DateTime::from_unix_microseconds(p_date.unix_microseconds + rest); };

	CHECK_CHANGED(event, set_year(int64_t(2027)), with_rest(DateTime::from_parts(2027, 12, 24, 18, 30)));
	CHECK_CHANGED(event, set_month(int64_t(3)), with_rest(DateTime::from_parts(2026, 3, 24, 18, 30)));
	CHECK_CHANGED(event, set_day(int64_t(26)), with_rest(DateTime::from_parts(2026, 12, 26, 18, 30)));
	CHECK_CHANGED(event, set_hour(int64_t(20)), with_rest(DateTime::from_parts(2026, 12, 24, 20, 30)));
	CHECK_CHANGED(event, set_minute(int64_t(45)), with_rest(DateTime::from_parts(2026, 12, 24, 18, 45)));
	CHECK_CHANGED(event, set_second(int64_t(0)), DateTime::from_unix_microseconds(EVENT * 1000000 + 2400));
	CHECK_CHANGED(event, set_millisecond(int64_t(500)), DateTime::from_unix_microseconds(EVENT * 1000000 + 12500400));
	CHECK_CHANGED(event, set_microsecond(int64_t(0)), DateTime::from_unix_microseconds(EVENT * 1000000 + 12002000));

	// The last day of a short month.
	CHECK_CHANGED(DateTime::from_parts(2026, 1, 31, 18, 30), set_month(int64_t(2)), DateTime::from_parts(2026, 2, 28, 18, 30));
	CHECK_CHANGED(DateTime::from_parts(2028, 1, 31, 18, 30), set_month(int64_t(2)), DateTime::from_parts(2028, 2, 29, 18, 30));
	CHECK_CHANGED(DateTime::from_parts(2028, 2, 29, 18, 30), set_year(int64_t(2027)), DateTime::from_parts(2027, 2, 28, 18, 30));

	// The fraction is cut off.
	CHECK_CHANGED(date_of(EVENT), set_hour(20.9), DateTime::from_parts(2026, 12, 24, 20, 30));
	CHECK_CHANGED(date_of(EVENT), set_year(2027.5), DateTime::from_parts(2027, 12, 24, 18, 30));

	// Before 1970.
	CHECK_CHANGED(date_of(-1), set_second(int64_t(0)), date_of(-60));
	CHECK_CHANGED(DateTime::from_unix_microseconds(-1), set_microsecond(int64_t(0)), DateTime::from_unix_microseconds(-1000));
}

TEST_CASE("[DateTime] REQ-32: change one part when the clock changes") {
	ZoneScope zone(&berlin_rule);
	// 02:30 does not exist on 29 March 2026, it moves on to 03:30.
	CHECK_CHANGED(DateTime::from_parts(2026, 3, 29, 1, 30), set_hour(int64_t(2)), DateTime::from_parts(2026, 3, 29, 1, 30, 0, DateTime::UTC));
	CHECK_CHANGED(DateTime::from_parts(2026, 3, 28, 2, 30), set_day(int64_t(29)), DateTime::from_parts(2026, 3, 29, 1, 30, 0, DateTime::UTC));

	// 02:30 comes twice on 25 October 2026, at 00:30 and 01:30 UTC. A date stays in its half.
	const DateTime first = DateTime::from_parts(2026, 10, 25, 0, 30, 0, DateTime::UTC);
	const DateTime second = DateTime::from_parts(2026, 10, 25, 1, 30, 0, DateTime::UTC);
	CHECK_CHANGED(first, set_minute(int64_t(45)), DateTime::from_parts(2026, 10, 25, 0, 45, 0, DateTime::UTC));
	CHECK_CHANGED(second, set_minute(int64_t(45)), DateTime::from_parts(2026, 10, 25, 1, 45, 0, DateTime::UTC));
	CHECK_CHANGED(second, set_second(int64_t(5)), DateTime::from_parts(2026, 10, 25, 1, 30, 5, DateTime::UTC));
	// The number it already has changes nothing.
	CHECK_CHANGED(second, set_year(int64_t(2026)), second);
	CHECK_CHANGED(second, set_month(int64_t(10)), second);
	CHECK_CHANGED(second, set_day(int64_t(25)), second);
	CHECK_CHANGED(second, set_hour(int64_t(2)), second);
	CHECK_CHANGED(second, set_minute(int64_t(30)), second);
	CHECK_CHANGED(second, change_date(2026, 10, 25), second);
	// Every other way there means the first one.
	CHECK_CHANGED(DateTime::from_parts(2026, 10, 25, 4, 30), set_hour(int64_t(2)), first);
	CHECK_CHANGED(DateTime::from_parts(2026, 10, 26, 2, 30), set_day(int64_t(25)), first);
	CHECK_CHANGED(second, set_hour(int64_t(1)), DateTime::from_parts(2026, 10, 24, 23, 30, 0, DateTime::UTC));
	CHECK_CHANGED(second, set_day(int64_t(24)), DateTime::from_parts(2026, 10, 24, 0, 30, 0, DateTime::UTC));
}

TEST_CASE("[DateTime] REQ-33: a part that does not exist changes nothing") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	for (const int64_t number : { int64_t(-1), int64_t(10000), INT64_MIN, INT64_MAX }) {
		CHECK_CHANGE_ERROR(event, set_year(number), event);
		CHECK_CHANGE_ERROR(event, set_month(number), event);
		CHECK_CHANGE_ERROR(event, set_day(number), event);
		CHECK_CHANGE_ERROR(event, set_hour(number), event);
		CHECK_CHANGE_ERROR(event, set_minute(number), event);
		CHECK_CHANGE_ERROR(event, set_second(number), event);
		CHECK_CHANGE_ERROR(event, set_millisecond(number), event);
		CHECK_CHANGE_ERROR(event, set_microsecond(number), event);
	}
	for (const double number : { Math::NaN, Math::INF, -Math::INF, 1e300 }) {
		CHECK_CHANGE_ERROR(event, set_year(number), event);
		CHECK_CHANGE_ERROR(event, set_month(number), event);
		CHECK_CHANGE_ERROR(event, set_day(number), event);
		CHECK_CHANGE_ERROR(event, set_hour(number), event);
		CHECK_CHANGE_ERROR(event, set_minute(number), event);
		CHECK_CHANGE_ERROR(event, set_second(number), event);
		CHECK_CHANGE_ERROR(event, set_millisecond(number), event);
		CHECK_CHANGE_ERROR(event, set_microsecond(number), event);
	}
	CHECK_CHANGE_ERROR(event, set_year(int64_t(0)), event);
	CHECK_CHANGE_ERROR(event, set_month(int64_t(0)), event);
	CHECK_CHANGE_ERROR(event, set_month(int64_t(13)), event);
	CHECK_CHANGE_ERROR(event, set_day(int64_t(0)), event);
	CHECK_CHANGE_ERROR(event, set_day(int64_t(32)), event);
	CHECK_CHANGE_ERROR(event, set_hour(int64_t(24)), event);
	CHECK_CHANGE_ERROR(event, set_minute(int64_t(90)), event);
	CHECK_CHANGE_ERROR(event, set_second(int64_t(60)), event);
	CHECK_CHANGE_ERROR(event, set_millisecond(int64_t(1000)), event);
	CHECK_CHANGE_ERROR(event, set_microsecond(int64_t(1000)), event);
	const DateTime april = DateTime::from_parts(2026, 4, 1);
	CHECK_CHANGE_ERROR(april, set_day(int64_t(31)), april);

	// Each part of an empty date.
	CHECK_CHANGE_ERROR(DateTime(), set_year(int64_t(2026)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_month(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_day(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_hour(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_minute(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_second(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_millisecond(int64_t(1)), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), set_microsecond(int64_t(1)), DateTime());
}

TEST_CASE("[DateTime] REQ-34: change year, month and day in one step") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	CHECK_CHANGED(event, change_date(2027, 3, 31), DateTime::from_parts(2027, 3, 31, 18, 30));
	// From winter into summer time the clock stays, the distance to UTC changes.
	CHECK_CHANGED(event, change_date(2027, 3, 31), DateTime::from_parts(2027, 3, 31, 16, 30, 0, DateTime::UTC));
	CHECK_CHANGED(DateTime::from_parts(2026, 2, 15, 18, 30), change_date(2026, 3, 31), DateTime::from_parts(2026, 3, 31, 18, 30));
	// 02:30 in Tokyo is already the next day.
	CHECK_CHANGED(event, change_date(2027, 1, 1, 540), DateTime::from_parts(2027, 1, 1, 2, 30, 0, 540));
	CHECK_CHANGED(DateTime(), change_date(2026, 12, 24), DateTime::from_parts(2026, 12, 24));
	CHECK_CHANGED(DateTime(), change_date(2026, 12, 24, DateTime::UTC), DateTime::from_parts(2026, 12, 24, 0, 0, 0, DateTime::UTC));

	for (const DateTime &date : { event, DateTime() }) {
		CHECK_CHANGE_ERROR(date, change_date(2026, 2, 30), date);
		CHECK_CHANGE_ERROR(date, change_date(2026, 13, 1), date);
		CHECK_CHANGE_ERROR(date, change_date(2026, 1, 0), date);
		CHECK_CHANGE_ERROR(date, change_date(0, 1, 1), date);
		CHECK_CHANGE_ERROR(date, change_date(10000, 1, 1), date);
		CHECK_CHANGE_ERROR(date, change_date(2027, 3, 31, 1), date);
	}
}

TEST_CASE("[DateTime] REQ-6: dates and durations") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	const DateTime event = date_of(EVENT);
	CHECK(event + TimeSpan::from_minutes(45) == date_of(EVENT + 45 * 60));
	CHECK(event + TimeSpan::from_minutes(-45) == date_of(EVENT - 45 * 60));
	CHECK(event - TimeSpan::from_minutes(45) == date_of(EVENT - 45 * 60));
	CHECK(event - TimeSpan::from_microseconds(1) == DateTime::from_unix_microseconds(EVENT * 1000000 - 1));
	CHECK(DateTime::from_parts(2026, 12, 25, 18, 30) - event == TimeSpan::from_days(1));
	CHECK(event - DateTime::from_parts(2026, 12, 25, 18, 30) == TimeSpan::from_days(-1));
	CHECK(event - event == TimeSpan());
	// 24 hours are 24 hours, also when the clock changes.
	CHECK(DateTime::from_parts(2026, 3, 28, 18, 30) + TimeSpan::from_days(1) == DateTime::from_parts(2026, 3, 29, 19, 30));

	CHECK_CHANGED(event, add_hours(2), date_of(EVENT + 7200));
	CHECK_CHANGED(event, add_hours(0.5), date_of(EVENT + 1800));
	CHECK_CHANGED(event, add_minutes(90), date_of(EVENT + 5400));
	CHECK_CHANGED(event, add_seconds(30), date_of(EVENT + 30));
	CHECK_CHANGED(event, add_milliseconds(2.4), DateTime::from_unix_microseconds(EVENT * 1000000 + 2400));
	CHECK_CHANGED(event, add_microseconds(400), DateTime::from_unix_microseconds(EVENT * 1000000 + 400));
	CHECK_CHANGED(event, subtract_hours(2), date_of(EVENT - 7200));
	CHECK_CHANGED(event, subtract_minutes(45), date_of(EVENT - 2700));
	CHECK_CHANGED(event, subtract_seconds(30), date_of(EVENT - 30));
	CHECK_CHANGED(event, subtract_milliseconds(2.4), DateTime::from_unix_microseconds(EVENT * 1000000 - 2400));
	CHECK_CHANGED(event, subtract_microseconds(400), DateTime::from_unix_microseconds(EVENT * 1000000 - 400));
	CHECK_CHANGED(event, add_hours(0), event);
	CHECK_FALSE(errors.has_error);

	CHECK_ERROR(DateTime() + TimeSpan::from_days(1), DateTime());
	CHECK_ERROR(DateTime() - TimeSpan::from_days(1), DateTime());
	CHECK_ERROR(DateTime() - event, TimeSpan());
	CHECK_ERROR(event - DateTime(), TimeSpan());
	CHECK_ERROR(DateTime() - DateTime(), TimeSpan());
}

TEST_CASE("[DateTime] REQ-6: a wrong number or no date changes nothing") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	for (const int64_t number : { int64_t(-1), INT64_MIN }) {
		CHECK_CHANGE_ERROR(event, add_years(number), event);
		CHECK_CHANGE_ERROR(event, add_months(number), event);
		CHECK_CHANGE_ERROR(event, add_days(number), event);
		CHECK_CHANGE_ERROR(event, add_microseconds(number), event);
		CHECK_CHANGE_ERROR(event, subtract_years(number), event);
		CHECK_CHANGE_ERROR(event, subtract_months(number), event);
		CHECK_CHANGE_ERROR(event, subtract_days(number), event);
		CHECK_CHANGE_ERROR(event, subtract_microseconds(number), event);
	}
	for (const double number : { -1.0, -Math::INF, Math::NaN }) {
		CHECK_CHANGE_ERROR(event, add_hours(number), event);
		CHECK_CHANGE_ERROR(event, add_minutes(number), event);
		CHECK_CHANGE_ERROR(event, add_seconds(number), event);
		CHECK_CHANGE_ERROR(event, add_milliseconds(number), event);
		CHECK_CHANGE_ERROR(event, subtract_hours(number), event);
		CHECK_CHANGE_ERROR(event, subtract_minutes(number), event);
		CHECK_CHANGE_ERROR(event, subtract_seconds(number), event);
		CHECK_CHANGE_ERROR(event, subtract_milliseconds(number), event);
	}
	CHECK_CHANGE_ERROR(event, add_years(1, 1), event);
	CHECK_CHANGE_ERROR(event, add_months(1, 1), event);
	CHECK_CHANGE_ERROR(event, add_days(1, 1), event);
	CHECK_CHANGE_ERROR(event, subtract_years(1, 1), event);
	CHECK_CHANGE_ERROR(event, subtract_months(1, 1), event);
	CHECK_CHANGE_ERROR(event, subtract_days(1, 1), event);

	CHECK_CHANGE_ERROR(DateTime(), add_years(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), add_months(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), add_days(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), add_hours(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), add_microseconds(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), subtract_days(1), DateTime());
	CHECK_CHANGE_ERROR(DateTime(), subtract_seconds(1), DateTime());
}

TEST_CASE("[DateTime] REQ-7: one day or one month later keeps the clock time") {
	ZoneScope zone(&berlin_rule);
	CHECK_CHANGED(date_of(EVENT), add_days(1), DateTime::from_parts(2026, 12, 25, 18, 30));
	CHECK_CHANGED(date_of(EVENT), subtract_days(1), DateTime::from_parts(2026, 12, 23, 18, 30));
	CHECK_CHANGED(date_of(EVENT), add_days(0), date_of(EVENT));
	// The clock changes on 29 March and on 25 October 2026.
	const DateTime spring = DateTime::from_parts(2026, 3, 28, 17, 30, 0, DateTime::UTC);
	CHECK_CHANGED(spring, add_days(1), DateTime::from_parts(2026, 3, 29, 16, 30, 0, DateTime::UTC));
	CHECK_CHANGED(spring, add_months(1), DateTime::from_parts(2026, 4, 28, 16, 30, 0, DateTime::UTC));
	CHECK_CHANGED(spring, add_days(1, DateTime::UTC), DateTime::from_parts(2026, 3, 29, 17, 30, 0, DateTime::UTC));
	CHECK_CHANGED(DateTime::from_parts(2026, 10, 24, 16, 30, 0, DateTime::UTC), add_days(1), DateTime::from_parts(2026, 10, 25, 17, 30, 0, DateTime::UTC));
	CHECK_CHANGED(DateTime::from_parts(2026, 4, 28, 18, 30), subtract_months(1), spring);
	// Into a time that does not exist, and into one that comes twice.
	CHECK_CHANGED(DateTime::from_parts(2026, 3, 28, 2, 30), add_days(1), DateTime::from_parts(2026, 3, 29, 3, 30));
	const DateTime first = DateTime::from_parts(2026, 10, 25, 0, 30, 0, DateTime::UTC);
	const DateTime second = DateTime::from_parts(2026, 10, 25, 1, 30, 0, DateTime::UTC);
	CHECK_CHANGED(DateTime::from_parts(2026, 10, 24, 2, 30), add_days(1), first);
	CHECK_CHANGED(DateTime::from_parts(2026, 10, 26, 2, 30), subtract_days(1), first);
	CHECK_CHANGED(second, add_days(0), second);
}

TEST_CASE("[DateTime] REQ-8: a month that is too short") {
	ZoneScope zone(&berlin_rule);
	const DateTime january = DateTime::from_parts(2026, 1, 31, 18, 30);
	CHECK_CHANGED(january, add_months(1), DateTime::from_parts(2026, 2, 28, 18, 30));
	CHECK_CHANGED(january, add_months(2), DateTime::from_parts(2026, 3, 31, 18, 30));
	CHECK_CHANGED(DateTime::from_parts(2028, 1, 31), add_months(1), DateTime::from_parts(2028, 2, 29));
	CHECK_CHANGED(DateTime::from_parts(2026, 3, 31), subtract_months(1), DateTime::from_parts(2026, 2, 28));
	CHECK_CHANGED(DateTime::from_parts(2028, 2, 29), add_years(1), DateTime::from_parts(2029, 2, 28));
	CHECK_CHANGED(DateTime::from_parts(2028, 2, 29), subtract_years(1), DateTime::from_parts(2027, 2, 28));
	// Over the end of the year.
	CHECK_CHANGED(date_of(EVENT), add_months(1), DateTime::from_parts(2027, 1, 24, 18, 30));
	CHECK_CHANGED(date_of(EVENT), add_months(12), DateTime::from_parts(2027, 12, 24, 18, 30));
	CHECK_CHANGED(DateTime::from_parts(2027, 1, 24, 18, 30), subtract_months(13), DateTime::from_parts(2025, 12, 24, 18, 30));
	CHECK_CHANGED(date_of(EVENT), add_years(1), DateTime::from_parts(2027, 12, 24, 18, 30));
	CHECK_CHANGED(date_of(EVENT), subtract_years(1), DateTime::from_parts(2025, 12, 24, 18, 30));
}

TEST_CASE("[DateTime] REQ-17: calculating out of range stays at the limit") {
	ZoneScope zone(&berlin_rule);
	const DateTime earliest = DateTime::from_unix_microseconds(-62135596800000000);
	const DateTime latest = DateTime::from_unix_microseconds(253402300799999999);
	for (const DateTime &date : { earliest, date_of(EVENT), latest }) {
		CHECK_CHANGE_ERROR(date, add_years(INT64_MAX), latest);
		CHECK_CHANGE_ERROR(date, add_months(INT64_MAX), latest);
		CHECK_CHANGE_ERROR(date, add_days(INT64_MAX), latest);
		CHECK_CHANGE_ERROR(date, add_hours(Math::INF), latest);
		CHECK_CHANGE_ERROR(date, add_microseconds(INT64_MAX), latest);
		CHECK_CHANGE_ERROR(date, subtract_years(INT64_MAX), earliest);
		CHECK_CHANGE_ERROR(date, subtract_months(INT64_MAX), earliest);
		CHECK_CHANGE_ERROR(date, subtract_days(INT64_MAX), earliest);
		CHECK_CHANGE_ERROR(date, subtract_hours(1e300), earliest);
		CHECK_CHANGE_ERROR(date, subtract_microseconds(INT64_MAX), earliest);
		CHECK_ERROR(date + TimeSpan::from_microseconds(INT64_MAX), latest);
		CHECK_ERROR(date + TimeSpan::from_microseconds(INT64_MIN), earliest);
		CHECK_ERROR(date - TimeSpan::from_microseconds(INT64_MAX), earliest);
		CHECK_ERROR(date - TimeSpan::from_microseconds(INT64_MIN), latest);
	}
	CHECK_CHANGE_ERROR(latest, add_microseconds(1), latest);
	CHECK_CHANGE_ERROR(earliest, subtract_microseconds(1), earliest);
	CHECK_CHANGE_ERROR(latest, add_days(1, DateTime::UTC), latest);
	CHECK_CHANGE_ERROR(earliest, subtract_months(1, DateTime::UTC), earliest);
	// The whole range is one duration.
	CHECK_CHANGED(earliest, add_microseconds((latest - earliest).total_microseconds), latest);
	CHECK_CHANGED(latest, subtract_microseconds((latest - earliest).total_microseconds), earliest);
	CHECK_CHANGED(earliest, add_years(9998, DateTime::UTC), DateTime::from_parts(9999, 1, 1, 0, 0, 0, DateTime::UTC));
}

TEST_CASE("[DateTime] REQ-11: the fixed text") {
	ErrorDetector errors;
	const DateTime event = date_of(EVENT);
	{
		ZoneScope zone(&berlin_rule);
		CHECK(event.to_text() == "2026-12-24T18:30:00+01:00");
		CHECK(DateTime::from_parts(2026, 7, 1, 12).to_text() == "2026-07-01T12:00:00+02:00");
		CHECK(DateTime::from_unix_microseconds(EVENT * 1000000 + 2400).to_text() == "2026-12-24T18:30:00.002400+01:00");
		// Exactly 24 hours and one day, as in the class reference.
		DateTime daily = DateTime::from_parts(2026, 3, 28, 18, 30);
		CHECK((daily + TimeSpan::from_days(1)).to_text() == "2026-03-29T19:30:00+02:00");
		daily.add_days(1);
		CHECK(daily.to_text() == "2026-03-29T18:30:00+02:00");
		CHECK(DateTime().to_text() == "");
		CHECK(DateTime().to_text(DateTime::UTC) == "");
	}
	{
		ZoneScope zone(&new_york_winter_rule);
		CHECK(event.to_text() == "2026-12-24T12:30:00-05:00");
		// The first day shows UTC where local time would leave the range.
		CHECK(DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS).to_text() == "0001-01-01T00:00:00Z");
	}
	CHECK(event.to_text(DateTime::UTC) == "2026-12-24T17:30:00Z");
	CHECK(event.to_text(-210) == "2026-12-24T14:00:00-03:30");
	CHECK(DateTime::from_unix_microseconds(-1).to_text(DateTime::UTC) == "1969-12-31T23:59:59.999999Z");
	CHECK(DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS).to_text(DateTime::UTC) == "9999-12-31T23:59:59.999999Z");
	CHECK_FALSE(errors.has_error);

	ZoneScope zone(&berlin_rule);
	CHECK_ERROR(event.to_text(1), "2026-12-24T18:30:00+01:00");
	CHECK_ERROR(DateTime().to_text(1), "");
}

TEST_CASE("[DateTime] REQ-12: read a text") {
	ZoneScope zone(&berlin_rule);
	{
		ErrorDetector errors;
		const DateTime event = date_of(EVENT);
		CHECK(DateTime::from_text("2026-12-24T18:30:00+01:00") == event);
		CHECK(DateTime::from_text("2026-12-24T17:30:00Z") == event);
		CHECK(DateTime::from_text("2026-12-24T14:00:00-03:30") == event);
		CHECK(DateTime::from_text("2026-12-24T18:30+01:00") == event);
		CHECK(DateTime::from_text("2026-12-24T18:30") == event);
		CHECK(DateTime::from_text("2026-12-24 18:30:00.5") == DateTime::from_unix_microseconds(EVENT * 1000000 + 500000));
		CHECK(DateTime::from_text("2026-12-24T18:30:00.0024009") == DateTime::from_unix_microseconds(EVENT * 1000000 + 2400));
		CHECK(DateTime::from_text("2026-12-24") == DateTime::from_parts(2026, 12, 24));
		CHECK(DateTime::from_text("").is_empty());
		// The offset counts only without one in the text.
		CHECK(DateTime::from_text("2026-12-24T17:30:00", DateTime::UTC) == event);
		CHECK(DateTime::from_text("2026-12-25 02:30", 540) == event);
		CHECK(DateTime::from_text("2026-12-24T18:30:00+01:00", DateTime::UTC) == event);
		CHECK(DateTime::from_text("2026-12-24", DateTime::UTC) == DateTime::from_parts(2026, 12, 24, 0, 0, 0, DateTime::UTC));

		// There and back, also for both halves of a night and for both ends.
		for (const int64_t time : { int64_t(1792890000 - 1800), int64_t(1792890000 + 1800), int64_t(0), int64_t(-62135596800), int64_t(253402300799) }) {
			const DateTime date = date_of(time);
			CHECK(DateTime::from_text(date.to_text()) == date);
			CHECK(DateTime::from_text(date.to_text(DateTime::UTC)) == date);
		}
		CHECK_FALSE(errors.has_error);
	}

	for (const char *text : { "24.12.2026", "2026-02-30", "2026-13-01", "2026-00-01", "2026-01-00", "0000-01-01", "2026-1-5", "2026-12", "tomorrow",
				 "2026-12-24T", "2026-12-24T18", "2026-12-24T24:00", "2026-12-24T18:60", "2026-12-24T18:30:60", "2026-12-24T18:30:00.", "2026-12-24T18:30.5",
				 "2026-12-24T18:30:00+1", "2026-12-24T18:30:00+01:60", "2026-12-24T18:30:00+24:00", "2026-12-24T18:30:00Zx", "2026-12-24T18:30:00 Z", "2026-12-24Z" }) {
		INFO(text);
		CHECK_ERROR(DateTime::from_text(text), DateTime());
	}
	CHECK_ERROR(DateTime::from_text("2026-12-24T18:30", 1), DateTime());
	// Out of range stays at the limit.
	CHECK_ERROR(DateTime::from_text("0001-01-01T00:00:00+01:00"), DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));
	CHECK_ERROR(DateTime::from_text("9999-12-31T23:59:59-01:00"), DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS));
}

TEST_CASE("[DateTime] REQ-13: my own format") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	const String fixed = "2026-12-24T18:30:00+01:00";
	{
		ErrorDetector errors;
		CHECK(event.format("d MMMM yyyy, HH:mm") == "24 December 2026, 18:30");
		CHECK(event.format("dddd, h:mm tt") == "Thursday, 6:30 PM");
		CHECK(event.format("d.M.yyyy, HH 'Uhr'") == "24.12.2026, 18 Uhr");
		CHECK(event.format("HH \\U\\h\\r") == "18 Uhr");
		CHECK(event.format("yy MMM MM ddd dd hh ss s zzz") == "26 Dec 12 Thu 24 06 00 0 +01:00");
		CHECK(event.format("d") == "24");
		CHECK(event.format("HH:mm", DateTime::UTC) == "17:30");
		CHECK(event.format("d HH:mm zzz", 540) == "25 02:30 +09:00");

		const DateTime early = DateTime::from_unix_microseconds(DateTime::from_parts(2026, 3, 4, 5, 6, 7).unix_microseconds + 512345);
		CHECK(early.format("d dd M MM H HH h hh m mm s ss") == "4 04 3 03 5 05 5 05 6 06 7 07");
		CHECK(early.format("f ff fff ffff fffff ffffff") == "5 51 512 5123 51234 512345");
		CHECK(DateTime::from_parts(5, 1, 1, 0, 0, 0, DateTime::UTC).format("yyyy yy", DateTime::UTC) == "0005 05");
		// Midnight and noon on a clock with 12 hours.
		CHECK(DateTime::from_parts(2026, 1, 1, 0).format("h tt") == "12 AM");
		CHECK(DateTime::from_parts(2026, 1, 1, 11).format("h tt") == "11 AM");
		CHECK(DateTime::from_parts(2026, 1, 1, 12).format("h tt") == "12 PM");
		CHECK(DateTime::from_parts(2026, 1, 1, 13).format("h tt") == "1 PM");

		CHECK(DateTime().format("yyyy") == "");
		CHECK_FALSE(errors.has_error);
	}
	for (const char *format : { "HH:xx", "y", "yyy", "yyyyy", "MMMMM", "ddddd", "HHH", "hhh", "mmm", "sss", "t", "fffffff", "z", "zz", "HH 'Uhr" }) {
		INFO(format);
		CHECK_ERROR(event.format(format), fixed);
	}
	CHECK_ERROR(event.format("HH:mm", 1), fixed);
}

TEST_CASE("[DateTime] REQ-14: names in the language of the game") {
	TranslationServer *server = TranslationServer::get_singleton();
	const String old_locale = server->get_locale();
	Ref<Translation> spanish;
	spanish.instantiate();
	spanish->set_locale("es");
	spanish->add_message("December", "diciembre");
	spanish->add_message("Dec", "dic");
	spanish->add_message("Thursday", "jueves");
	spanish->add_message("Thu", "jue");
	spanish->add_message("PM", "p. m.");
	server->add_translation(spanish);
	server->set_locale("es");

	const DateTime event = date_of(EVENT);
	CHECK(event.format("dddd, d MMMM", DateTime::UTC) == "jueves, 24 diciembre");
	CHECK(event.format("ddd MMM h tt", DateTime::UTC) == "jue dic 5 p. m.");
	// Without a translation the English word stays.
	CHECK(DateTime::from_parts(2026, 1, 2, 0, 0, 0, DateTime::UTC).format("dddd MMMM tt", DateTime::UTC) == "Friday January AM");
	// The fixed text and quoted words are never translated.
	CHECK(event.format("'December'", DateTime::UTC) == "December");

	server->remove_translation(spanish);
	server->set_locale(old_locale);
	CHECK(event.format("MMMM", DateTime::UTC) == "December");
}

TEST_CASE("[DateTime] REQ-30: a birthday in UTC is shown, saved and changed as the same day") {
	for (int (*rule)(int64_t) : { &berlin_rule, &new_york_winter_rule, &tokyo_rule }) {
		ZoneScope zone(rule);
		DateTime birthday = DateTime::from_parts(2000, 12, 24, 0, 0, 0, DateTime::UTC);
		CHECK(birthday.format("d MMMM", DateTime::UTC) == "24 December");
		CHECK(birthday.to_text(DateTime::UTC) == "2000-12-24T00:00:00Z");
		CHECK(DateTime::from_text("2000-12-24", DateTime::UTC) == birthday);
		birthday.change_date(2000, 12, 25, DateTime::UTC);
		CHECK(birthday == date_of(977616000 + 86400));
		birthday.add_years(1, DateTime::UTC);
		CHECK(birthday.to_text(DateTime::UTC) == "2001-12-25T00:00:00Z");
	}
}

} // namespace TestDateTime
