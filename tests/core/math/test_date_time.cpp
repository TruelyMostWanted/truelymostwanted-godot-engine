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
#include "core/math/math_fieldwise.h"
#include "core/math/time_span.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/translation_server.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant_internal.h"
#include "core/variant/variant_utility.h"
#include "tests/test_tools.h"

#ifdef UNIX_ENABLED
#include <cstdlib>
#include <ctime>
#endif // UNIX_ENABLED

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
// SCU builds join the tests of this folder in one unit, so each file needs its own names for macros.
#define CHECK_DATE_ERROR(m_expression, m_expected) \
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
		CHECK_DATE_ERROR(DateTime::from_parts(2026, 12, 24, 17, 30, 0, offset), DateTime());
		CHECK_DATE_ERROR(date.to_dictionary(offset).size(), 0);
		CHECK_DATE_ERROR(date.start_of_day(offset), DateTime());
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
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 2, 30), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 2, 29), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(1900, 2, 29), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 4, 31), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 1, 0), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 0, 1), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 13, 1), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(0, 1, 1), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(10000, 1, 1), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 1, 1, 24), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 1, 1, -1), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 1, 1, 0, 60), DateTime());
	CHECK_DATE_ERROR(DateTime::from_parts(2026, 1, 1, 0, 0, 60), DateTime());

	ErrorDetector errors;
	CHECK(DateTime::days_in_month(2028, 2) == 29);
	CHECK(DateTime::days_in_month(2026, 2) == 28);
	CHECK(DateTime::days_in_month(1900, 2) == 28);
	CHECK(DateTime::days_in_month(2000, 2) == 29);
	CHECK(DateTime::days_in_month(2026, 4) == 30);
	CHECK(DateTime::days_in_month(2026, 12) == 31);
	CHECK_FALSE(errors.has_error);
	CHECK_DATE_ERROR(DateTime::days_in_month(2026, 0), 0);
	CHECK_DATE_ERROR(DateTime::days_in_month(2026, 13), 0);
	CHECK_DATE_ERROR(DateTime::days_in_month(0, 1), 0);
	CHECK_DATE_ERROR(DateTime::days_in_month(10000, 1), 0);
}

TEST_CASE("[DateTime] REQ-17: out of range stays at the limit") {
	const DateTime earliest = DateTime::from_unix_microseconds(-62135596800000000);
	const DateTime latest = DateTime::from_unix_microseconds(253402300799999999);
	CHECK_DATE_ERROR(DateTime::from_unix_microseconds(-62135596800000001), earliest);
	CHECK_DATE_ERROR(DateTime::from_unix_microseconds(253402300800000000), latest);
	CHECK_DATE_ERROR(DateTime::from_unix_microseconds(INT64_MIN), earliest);
	CHECK_DATE_ERROR(DateTime::from_unix_microseconds(INT64_MAX), latest);
	CHECK_DATE_ERROR(DateTime::from_unix_time(-1e300), earliest);
	CHECK_DATE_ERROR(DateTime::from_unix_time(Math::INF), latest);
	CHECK_DATE_ERROR(DateTime::from_parts(1, 1, 1, 0, 0, 0, 60), earliest);
	CHECK_DATE_ERROR(DateTime::from_parts(9999, 12, 31, 23, 59, 59, -60), latest);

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
	CHECK_DATE_ERROR(DateTime::from_unix_time(Math::NaN), DateTime());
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

#if defined(UNIX_ENABLED) && !defined(WEB_ENABLED)
TEST_CASE("[DateTime] REQ-9: Linux and macOS know the summer time of Berlin") {
	const char *old_zone = getenv("TZ");
	const String saved_zone = old_zone ? String::utf8(old_zone) : String();
	setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); // The rule itself, so no time zone files are needed.
	tzset();
	const OS *os = OS::get_singleton();
	CHECK(os->get_utc_offset_minutes(1782900000, false) == 120); // 1 July 2026, 10:00 UTC.
	CHECK(os->get_utc_offset_minutes(EVENT, false) == 60);
	CHECK(os->get_utc_offset_minutes(1782900000 + 120 * 60, true) == 120);
	CHECK(os->get_utc_offset_minutes(EVENT + 60 * 60, true) == 60);
	CHECK(DateTime::from_parts(2026, 7, 1, 12) == date_of(1782900000));
	if (old_zone) {
		setenv("TZ", saved_zone.utf8().get_data(), 1);
	} else {
		unsetenv("TZ");
	}
	tzset();
}
#endif // defined(UNIX_ENABLED) && !defined(WEB_ENABLED)

TEST_CASE("[DateTime] REQ-31: a 32-bit system takes the rule of an earlier year") {
	// What fits into 32 bits stays, a time before 1901 is the oldest one.
	CHECK(OS::fit_32_bit_time(0) == 0);
	CHECK(OS::fit_32_bit_time(EVENT) == EVENT);
	CHECK(OS::fit_32_bit_time(2145916799) == 2145916799);
	CHECK(OS::fit_32_bit_time(INT32_MIN) == INT32_MIN);
	CHECK(OS::fit_32_bit_time(-62135596800) == INT32_MIN);
	// 2038 begins on a Friday, as 2027 does.
	CHECK(OS::fit_32_bit_time(2145916800) == 1798761600);

	// No leap year, leap year, no leap year though 100 years are over, and the last year.
	for (const int64_t year : { 2038, 2040, 2100, 9999 }) {
		INFO(year);
		for (const int64_t month : { 1, 2, 3, 12 }) {
			const int64_t day = DateTime::days_in_month(year, month);
			INFO(month);
			const DateTime late = DateTime::from_parts(year, month, day, 23, 59, 59, DateTime::UTC);
			const int64_t fitted = OS::fit_32_bit_time(late.get_unix_microseconds() / 1000000);
			CHECK(fitted >= 0);
			CHECK(fitted < 2145916800);
			const Dictionary expected = late.to_dictionary(DateTime::UTC);
			const Dictionary parts = date_of(fitted).to_dictionary(DateTime::UTC);
			for (const char *part : { "month", "day", "weekday", "hour", "minute", "second" }) {
				INFO(part);
				CHECK(int64_t(parts[part]) == int64_t(expected[part]));
			}
			CHECK(DateTime::days_in_month(parts["year"], 2) == DateTime::days_in_month(year, 2));
		}
	}
}

// Changing the date gives the expected value and prints no error.
#define CHECK_DATE_CHANGED(m_date, m_change, m_expected) \
	{ \
		ErrorDetector detector; \
		DateTime changed = m_date; \
		changed.m_change; \
		CHECK(changed == m_expected); \
		CHECK_FALSE(detector.has_error); \
	}

// Changing the date prints an error and gives the expected value.
#define CHECK_DATE_CHANGE_ERROR(m_date, m_change, m_expected) \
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

	CHECK_DATE_CHANGED(event, set_year(int64_t(2027)), with_rest(DateTime::from_parts(2027, 12, 24, 18, 30)));
	CHECK_DATE_CHANGED(event, set_month(int64_t(3)), with_rest(DateTime::from_parts(2026, 3, 24, 18, 30)));
	CHECK_DATE_CHANGED(event, set_day(int64_t(26)), with_rest(DateTime::from_parts(2026, 12, 26, 18, 30)));
	CHECK_DATE_CHANGED(event, set_hour(int64_t(20)), with_rest(DateTime::from_parts(2026, 12, 24, 20, 30)));
	CHECK_DATE_CHANGED(event, set_minute(int64_t(45)), with_rest(DateTime::from_parts(2026, 12, 24, 18, 45)));
	CHECK_DATE_CHANGED(event, set_second(int64_t(0)), DateTime::from_unix_microseconds(EVENT * 1000000 + 2400));
	CHECK_DATE_CHANGED(event, set_millisecond(int64_t(500)), DateTime::from_unix_microseconds(EVENT * 1000000 + 12500400));
	CHECK_DATE_CHANGED(event, set_microsecond(int64_t(0)), DateTime::from_unix_microseconds(EVENT * 1000000 + 12002000));

	// The last day of a short month.
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 1, 31, 18, 30), set_month(int64_t(2)), DateTime::from_parts(2026, 2, 28, 18, 30));
	CHECK_DATE_CHANGED(DateTime::from_parts(2028, 1, 31, 18, 30), set_month(int64_t(2)), DateTime::from_parts(2028, 2, 29, 18, 30));
	CHECK_DATE_CHANGED(DateTime::from_parts(2028, 2, 29, 18, 30), set_year(int64_t(2027)), DateTime::from_parts(2027, 2, 28, 18, 30));

	// The fraction is cut off.
	CHECK_DATE_CHANGED(date_of(EVENT), set_hour(20.9), DateTime::from_parts(2026, 12, 24, 20, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), set_year(2027.5), DateTime::from_parts(2027, 12, 24, 18, 30));

	// Before 1970.
	CHECK_DATE_CHANGED(date_of(-1), set_second(int64_t(0)), date_of(-60));
	CHECK_DATE_CHANGED(DateTime::from_unix_microseconds(-1), set_microsecond(int64_t(0)), DateTime::from_unix_microseconds(-1000));
}

TEST_CASE("[DateTime] REQ-32: change one part when the clock changes") {
	ZoneScope zone(&berlin_rule);
	// 02:30 does not exist on 29 March 2026, it moves on to 03:30.
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 3, 29, 1, 30), set_hour(int64_t(2)), DateTime::from_parts(2026, 3, 29, 1, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 3, 28, 2, 30), set_day(int64_t(29)), DateTime::from_parts(2026, 3, 29, 1, 30, 0, DateTime::UTC));

	// 02:30 comes twice on 25 October 2026, at 00:30 and 01:30 UTC. A date stays in its half.
	const DateTime first = DateTime::from_parts(2026, 10, 25, 0, 30, 0, DateTime::UTC);
	const DateTime second = DateTime::from_parts(2026, 10, 25, 1, 30, 0, DateTime::UTC);
	CHECK_DATE_CHANGED(first, set_minute(int64_t(45)), DateTime::from_parts(2026, 10, 25, 0, 45, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(second, set_minute(int64_t(45)), DateTime::from_parts(2026, 10, 25, 1, 45, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(second, set_second(int64_t(5)), DateTime::from_parts(2026, 10, 25, 1, 30, 5, DateTime::UTC));
	// The number it already has changes nothing.
	CHECK_DATE_CHANGED(second, set_year(int64_t(2026)), second);
	CHECK_DATE_CHANGED(second, set_month(int64_t(10)), second);
	CHECK_DATE_CHANGED(second, set_day(int64_t(25)), second);
	CHECK_DATE_CHANGED(second, set_hour(int64_t(2)), second);
	CHECK_DATE_CHANGED(second, set_minute(int64_t(30)), second);
	CHECK_DATE_CHANGED(second, change_date(2026, 10, 25), second);
	// Every other way there means the first one.
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 10, 25, 4, 30), set_hour(int64_t(2)), first);
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 10, 26, 2, 30), set_day(int64_t(25)), first);
	CHECK_DATE_CHANGED(second, set_hour(int64_t(1)), DateTime::from_parts(2026, 10, 24, 23, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(second, set_day(int64_t(24)), DateTime::from_parts(2026, 10, 24, 0, 30, 0, DateTime::UTC));
}

TEST_CASE("[DateTime] REQ-33: a part that does not exist changes nothing") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	for (const int64_t number : { int64_t(-1), int64_t(10000), INT64_MIN, INT64_MAX }) {
		CHECK_DATE_CHANGE_ERROR(event, set_year(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_month(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_day(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_hour(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_minute(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_second(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_millisecond(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_microsecond(number), event);
	}
	for (const double number : { Math::NaN, Math::INF, -Math::INF, 1e300 }) {
		CHECK_DATE_CHANGE_ERROR(event, set_year(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_month(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_day(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_hour(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_minute(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_second(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_millisecond(number), event);
		CHECK_DATE_CHANGE_ERROR(event, set_microsecond(number), event);
	}
	CHECK_DATE_CHANGE_ERROR(event, set_year(int64_t(0)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_month(int64_t(0)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_month(int64_t(13)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_day(int64_t(0)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_day(int64_t(32)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_hour(int64_t(24)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_minute(int64_t(90)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_second(int64_t(60)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_millisecond(int64_t(1000)), event);
	CHECK_DATE_CHANGE_ERROR(event, set_microsecond(int64_t(1000)), event);
	const DateTime april = DateTime::from_parts(2026, 4, 1);
	CHECK_DATE_CHANGE_ERROR(april, set_day(int64_t(31)), april);

	// Each part of an empty date.
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_year(int64_t(2026)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_month(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_day(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_hour(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_minute(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_second(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_millisecond(int64_t(1)), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), set_microsecond(int64_t(1)), DateTime());
}

TEST_CASE("[DateTime] REQ-34: change year, month and day in one step") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	CHECK_DATE_CHANGED(event, change_date(2027, 3, 31), DateTime::from_parts(2027, 3, 31, 18, 30));
	// From winter into summer time the clock stays, the distance to UTC changes.
	CHECK_DATE_CHANGED(event, change_date(2027, 3, 31), DateTime::from_parts(2027, 3, 31, 16, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 2, 15, 18, 30), change_date(2026, 3, 31), DateTime::from_parts(2026, 3, 31, 18, 30));
	// 02:30 in Tokyo is already the next day.
	CHECK_DATE_CHANGED(event, change_date(2027, 1, 1, 540), DateTime::from_parts(2027, 1, 1, 2, 30, 0, 540));
	CHECK_DATE_CHANGED(DateTime(), change_date(2026, 12, 24), DateTime::from_parts(2026, 12, 24));
	CHECK_DATE_CHANGED(DateTime(), change_date(2026, 12, 24, DateTime::UTC), DateTime::from_parts(2026, 12, 24, 0, 0, 0, DateTime::UTC));

	for (const DateTime &date : { event, DateTime() }) {
		CHECK_DATE_CHANGE_ERROR(date, change_date(2026, 2, 30), date);
		CHECK_DATE_CHANGE_ERROR(date, change_date(2026, 13, 1), date);
		CHECK_DATE_CHANGE_ERROR(date, change_date(2026, 1, 0), date);
		CHECK_DATE_CHANGE_ERROR(date, change_date(0, 1, 1), date);
		CHECK_DATE_CHANGE_ERROR(date, change_date(10000, 1, 1), date);
		CHECK_DATE_CHANGE_ERROR(date, change_date(2027, 3, 31, 1), date);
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

	CHECK_DATE_CHANGED(event, add_hours(2), date_of(EVENT + 7200));
	CHECK_DATE_CHANGED(event, add_hours(0.5), date_of(EVENT + 1800));
	CHECK_DATE_CHANGED(event, add_minutes(90), date_of(EVENT + 5400));
	CHECK_DATE_CHANGED(event, add_seconds(30), date_of(EVENT + 30));
	CHECK_DATE_CHANGED(event, add_milliseconds(2.4), DateTime::from_unix_microseconds(EVENT * 1000000 + 2400));
	CHECK_DATE_CHANGED(event, add_microseconds(400), DateTime::from_unix_microseconds(EVENT * 1000000 + 400));
	CHECK_DATE_CHANGED(event, subtract_hours(2), date_of(EVENT - 7200));
	CHECK_DATE_CHANGED(event, subtract_minutes(45), date_of(EVENT - 2700));
	CHECK_DATE_CHANGED(event, subtract_seconds(30), date_of(EVENT - 30));
	CHECK_DATE_CHANGED(event, subtract_milliseconds(2.4), DateTime::from_unix_microseconds(EVENT * 1000000 - 2400));
	CHECK_DATE_CHANGED(event, subtract_microseconds(400), DateTime::from_unix_microseconds(EVENT * 1000000 - 400));
	CHECK_DATE_CHANGED(event, add_hours(0), event);
	CHECK_FALSE(errors.has_error);

	CHECK_DATE_ERROR(DateTime() + TimeSpan::from_days(1), DateTime());
	CHECK_DATE_ERROR(DateTime() - TimeSpan::from_days(1), DateTime());
	CHECK_DATE_ERROR(DateTime() - event, TimeSpan());
	CHECK_DATE_ERROR(event - DateTime(), TimeSpan());
	CHECK_DATE_ERROR(DateTime() - DateTime(), TimeSpan());
}

TEST_CASE("[DateTime] REQ-6: a wrong number or no date changes nothing") {
	ZoneScope zone(&berlin_rule);
	const DateTime event = date_of(EVENT);
	for (const int64_t number : { int64_t(-1), INT64_MIN }) {
		CHECK_DATE_CHANGE_ERROR(event, add_years(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_months(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_days(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_microseconds(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_years(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_months(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_days(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_microseconds(number), event);
	}
	for (const double number : { -1.0, -Math::INF, Math::NaN }) {
		CHECK_DATE_CHANGE_ERROR(event, add_hours(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_minutes(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_seconds(number), event);
		CHECK_DATE_CHANGE_ERROR(event, add_milliseconds(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_hours(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_minutes(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_seconds(number), event);
		CHECK_DATE_CHANGE_ERROR(event, subtract_milliseconds(number), event);
	}
	CHECK_DATE_CHANGE_ERROR(event, add_years(1, 1), event);
	CHECK_DATE_CHANGE_ERROR(event, add_months(1, 1), event);
	CHECK_DATE_CHANGE_ERROR(event, add_days(1, 1), event);
	CHECK_DATE_CHANGE_ERROR(event, subtract_years(1, 1), event);
	CHECK_DATE_CHANGE_ERROR(event, subtract_months(1, 1), event);
	CHECK_DATE_CHANGE_ERROR(event, subtract_days(1, 1), event);

	CHECK_DATE_CHANGE_ERROR(DateTime(), add_years(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), add_months(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), add_days(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), add_hours(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), add_microseconds(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), subtract_days(1), DateTime());
	CHECK_DATE_CHANGE_ERROR(DateTime(), subtract_seconds(1), DateTime());
}

TEST_CASE("[DateTime] REQ-7: one day or one month later keeps the clock time") {
	ZoneScope zone(&berlin_rule);
	CHECK_DATE_CHANGED(date_of(EVENT), add_days(1), DateTime::from_parts(2026, 12, 25, 18, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), subtract_days(1), DateTime::from_parts(2026, 12, 23, 18, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), add_days(0), date_of(EVENT));
	// The clock changes on 29 March and on 25 October 2026.
	const DateTime spring = DateTime::from_parts(2026, 3, 28, 17, 30, 0, DateTime::UTC);
	CHECK_DATE_CHANGED(spring, add_days(1), DateTime::from_parts(2026, 3, 29, 16, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(spring, add_months(1), DateTime::from_parts(2026, 4, 28, 16, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(spring, add_days(1, DateTime::UTC), DateTime::from_parts(2026, 3, 29, 17, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 10, 24, 16, 30, 0, DateTime::UTC), add_days(1), DateTime::from_parts(2026, 10, 25, 17, 30, 0, DateTime::UTC));
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 4, 28, 18, 30), subtract_months(1), spring);
	// Into a time that does not exist, and into one that comes twice.
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 3, 28, 2, 30), add_days(1), DateTime::from_parts(2026, 3, 29, 3, 30));
	const DateTime first = DateTime::from_parts(2026, 10, 25, 0, 30, 0, DateTime::UTC);
	const DateTime second = DateTime::from_parts(2026, 10, 25, 1, 30, 0, DateTime::UTC);
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 10, 24, 2, 30), add_days(1), first);
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 10, 26, 2, 30), subtract_days(1), first);
	CHECK_DATE_CHANGED(second, add_days(0), second);
}

TEST_CASE("[DateTime] REQ-8: a month that is too short") {
	ZoneScope zone(&berlin_rule);
	const DateTime january = DateTime::from_parts(2026, 1, 31, 18, 30);
	CHECK_DATE_CHANGED(january, add_months(1), DateTime::from_parts(2026, 2, 28, 18, 30));
	CHECK_DATE_CHANGED(january, add_months(2), DateTime::from_parts(2026, 3, 31, 18, 30));
	CHECK_DATE_CHANGED(DateTime::from_parts(2028, 1, 31), add_months(1), DateTime::from_parts(2028, 2, 29));
	CHECK_DATE_CHANGED(DateTime::from_parts(2026, 3, 31), subtract_months(1), DateTime::from_parts(2026, 2, 28));
	CHECK_DATE_CHANGED(DateTime::from_parts(2028, 2, 29), add_years(1), DateTime::from_parts(2029, 2, 28));
	CHECK_DATE_CHANGED(DateTime::from_parts(2028, 2, 29), subtract_years(1), DateTime::from_parts(2027, 2, 28));
	// Over the end of the year.
	CHECK_DATE_CHANGED(date_of(EVENT), add_months(1), DateTime::from_parts(2027, 1, 24, 18, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), add_months(12), DateTime::from_parts(2027, 12, 24, 18, 30));
	CHECK_DATE_CHANGED(DateTime::from_parts(2027, 1, 24, 18, 30), subtract_months(13), DateTime::from_parts(2025, 12, 24, 18, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), add_years(1), DateTime::from_parts(2027, 12, 24, 18, 30));
	CHECK_DATE_CHANGED(date_of(EVENT), subtract_years(1), DateTime::from_parts(2025, 12, 24, 18, 30));
}

TEST_CASE("[DateTime] REQ-17: calculating out of range stays at the limit") {
	ZoneScope zone(&berlin_rule);
	const DateTime earliest = DateTime::from_unix_microseconds(-62135596800000000);
	const DateTime latest = DateTime::from_unix_microseconds(253402300799999999);
	for (const DateTime &date : { earliest, date_of(EVENT), latest }) {
		CHECK_DATE_CHANGE_ERROR(date, add_years(INT64_MAX), latest);
		CHECK_DATE_CHANGE_ERROR(date, add_months(INT64_MAX), latest);
		CHECK_DATE_CHANGE_ERROR(date, add_days(INT64_MAX), latest);
		CHECK_DATE_CHANGE_ERROR(date, add_hours(Math::INF), latest);
		CHECK_DATE_CHANGE_ERROR(date, add_microseconds(INT64_MAX), latest);
		CHECK_DATE_CHANGE_ERROR(date, subtract_years(INT64_MAX), earliest);
		CHECK_DATE_CHANGE_ERROR(date, subtract_months(INT64_MAX), earliest);
		CHECK_DATE_CHANGE_ERROR(date, subtract_days(INT64_MAX), earliest);
		CHECK_DATE_CHANGE_ERROR(date, subtract_hours(1e300), earliest);
		CHECK_DATE_CHANGE_ERROR(date, subtract_microseconds(INT64_MAX), earliest);
		CHECK_DATE_ERROR(date + TimeSpan::from_microseconds(INT64_MAX), latest);
		CHECK_DATE_ERROR(date + TimeSpan::from_microseconds(INT64_MIN), earliest);
		CHECK_DATE_ERROR(date - TimeSpan::from_microseconds(INT64_MAX), earliest);
		CHECK_DATE_ERROR(date - TimeSpan::from_microseconds(INT64_MIN), latest);
	}
	CHECK_DATE_CHANGE_ERROR(latest, add_microseconds(1), latest);
	CHECK_DATE_CHANGE_ERROR(earliest, subtract_microseconds(1), earliest);
	CHECK_DATE_CHANGE_ERROR(latest, add_days(1, DateTime::UTC), latest);
	CHECK_DATE_CHANGE_ERROR(earliest, subtract_months(1, DateTime::UTC), earliest);
	// The whole range is one duration.
	CHECK_DATE_CHANGED(earliest, add_microseconds((latest - earliest).total_microseconds), latest);
	CHECK_DATE_CHANGED(latest, subtract_microseconds((latest - earliest).total_microseconds), earliest);
	CHECK_DATE_CHANGED(earliest, add_years(9998, DateTime::UTC), DateTime::from_parts(9999, 1, 1, 0, 0, 0, DateTime::UTC));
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
	CHECK_DATE_ERROR(event.to_text(1), "2026-12-24T18:30:00+01:00");
	CHECK_DATE_ERROR(DateTime().to_text(1), "");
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
		CHECK_DATE_ERROR(DateTime::from_text(text), DateTime());
	}
	CHECK_DATE_ERROR(DateTime::from_text("2026-12-24T18:30", 1), DateTime());
	// Out of range stays at the limit.
	CHECK_DATE_ERROR(DateTime::from_text("0001-01-01T00:00:00+01:00"), DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS));
	CHECK_DATE_ERROR(DateTime::from_text("9999-12-31T23:59:59-01:00"), DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS));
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
		CHECK_DATE_ERROR(event.format(format), fixed);
	}
	CHECK_DATE_ERROR(event.format("HH:mm", 1), fixed);
	// A wrong format keeps the zone.
	CHECK_DATE_ERROR(event.format("HH:xx", DateTime::UTC), "2026-12-24T17:30:00Z");
	CHECK_DATE_ERROR(event.format("HH 'Uhr", 540), "2026-12-25T02:30:00+09:00");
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

static Variant construct_date(const Array &p_arguments) {
	LocalVector<const Variant *> pointers;
	for (int i = 0; i < p_arguments.size(); i++) {
		pointers.push_back(&p_arguments[i]);
	}
	Variant result;
	Callable::CallError error;
	Variant::construct(Variant::DATE_TIME, result, pointers.ptr(), pointers.size(), error);
	CHECK(error.error == Callable::CallError::CALL_OK);
	return result;
}

static Variant call_static(const StringName &p_method, const Array &p_arguments) {
	LocalVector<const Variant *> pointers;
	for (int i = 0; i < p_arguments.size(); i++) {
		pointers.push_back(&p_arguments[i]);
	}
	Variant result;
	Callable::CallError error;
	Variant::call_static(Variant::DATE_TIME, p_method, pointers.ptr(), pointers.size(), result, error);
	CHECK(error.error == Callable::CallError::CALL_OK);
	return result;
}

static bool set_part(Variant &r_date, const StringName &p_member, const Variant &p_value) {
	bool valid = false;
	r_date.set_named(p_member, p_value, valid);
	return valid;
}

static Variant evaluate(Variant::Operator p_operator, const Variant &p_left, const Variant &p_right) {
	Variant result;
	bool valid = false;
	Variant::evaluate(p_operator, p_left, p_right, result, valid);
	CHECK(valid);
	return result;
}

TEST_CASE("[DateTime] Variant: type, copy, text and hash") {
	ZoneScope zone(&berlin_rule);
	const Variant event = date_of(EVENT);
	CHECK(event.get_type() == Variant::DATE_TIME);
	CHECK(Variant::get_type_name(Variant::DATE_TIME) == "DateTime");
	CHECK(Variant::get_type_by_name("DateTime") == Variant::DATE_TIME);
	CHECK_FALSE(event.is_array());
	CHECK(event.operator DateTime() == date_of(EVENT));
	CHECK(Variant(5).operator DateTime() == DateTime());
	CHECK(VariantInternal::get_opaque_pointer(&event) == VariantInternal::get_date_time(&event));

	Variant copy;
	copy = event; // From another type.
	CHECK(copy == event);
	copy = Variant(date_of(5)); // Over another DateTime.
	CHECK(copy.operator DateTime() == date_of(5));
	CHECK(event.operator DateTime() == date_of(EVENT));

	CHECK(event.stringify() == "2026-12-24T18:30:00+01:00");
	CHECK(Variant(DateTime()).stringify() == "");
	CHECK(evaluate(Variant::OP_MODULE, "at %s", event) == Variant("at 2026-12-24T18:30:00+01:00"));

	const Variant type = Variant::DATE_TIME;
	const Variant *arguments[] = { &event, &type };
	Variant result;
	Callable::CallError error;
	Variant::call_utility_function("type_convert", &result, arguments, 2, error);
	CHECK(result == event);

	CHECK(event.hash() == Variant(date_of(EVENT)).hash());
	CHECK(event.hash() != Variant(date_of(EVENT + 1)).hash());
	CHECK(Variant(DateTime()).hash() != Variant(date_of(0)).hash());
	Dictionary names;
	names[DateTime()] = "nobody";
	names[date_of(0)] = "start";
	names[date_of(EVENT)] = "event";
	CHECK(names.size() == 3);
	CHECK(names[event] == Variant("event"));
	CHECK(evaluate(Variant::OP_IN, date_of(0), names) == Variant(true));
	CHECK(evaluate(Variant::OP_IN, date_of(1), names) == Variant(false));
}

TEST_CASE("[DateTime] Variant: REQ-2: constructors, static methods and constants") {
	ZoneScope zone(&berlin_rule);
	ErrorDetector errors;
	const Variant event = date_of(EVENT);
	CHECK(Variant::get_constructor_count(Variant::DATE_TIME) == 5);
	CHECK(construct_date(Array()) == Variant(DateTime()));
	CHECK(construct_date({ date_of(EVENT) }) == event);
	CHECK(construct_date({ "2026-12-24T17:30:00Z" }) == event);
	CHECK(construct_date({ 2026, 12, 24 }) == Variant(date_of(EVENT - 18 * 3600 - 30 * 60)));
	CHECK(construct_date({ 2026, 12, 24, 18, 30, 0 }) == event);

	CHECK(call_static("from_parts", { 2026, 12, 24, 18, 30 }) == event);
	CHECK(call_static("from_parts", { 2026, 12, 24, 17, 30, 0, 0 }) == event);
	CHECK(call_static("from_text", { "2026-12-24 18:30" }) == event);
	CHECK(call_static("from_unix_time", { EVENT }) == event);
	CHECK(call_static("from_unix_microseconds", { EVENT * 1000000 }) == event);
	CHECK(call_static("days_in_month", { 2028, 2 }) == Variant(29));
	CHECK(call_static("now", Array()).booleanize());

	CHECK(Variant::has_constant(Variant::DATE_TIME, "LOCAL_TIME"));
	CHECK(Variant::get_constant_value(Variant::DATE_TIME, "LOCAL_TIME") == Variant(int64_t(-2147483648LL)));
	CHECK(Variant::has_constant(Variant::DATE_TIME, "UTC"));
	CHECK(Variant::get_constant_value(Variant::DATE_TIME, "UTC") == Variant(0));
	CHECK_FALSE(errors.has_error);

	CHECK_DATE_ERROR(construct_date({ 2026, 2, 30 }), Variant(DateTime()));
	CHECK_DATE_ERROR(construct_date({ 2026, 12, 24, 25, 0, 0 }), Variant(DateTime()));
	CHECK_DATE_ERROR(construct_date({ "24.12.2026" }), Variant(DateTime()));
}

TEST_CASE("[DateTime] Variant: methods and their arguments") {
	ZoneScope zone(&berlin_rule);
	Variant date = date_of(EVENT);
	CHECK(date.call("to_text", DateTime::UTC) == Variant("2026-12-24T17:30:00Z"));
	CHECK(date.call("format", "d MMMM yyyy, HH:mm") == Variant("24 December 2026, 18:30"));
	CHECK(Dictionary(date.call("to_dictionary"))["hour"] == Variant(18));
	CHECK(date.call("start_of_day").operator DateTime() == date_of(EVENT - 18 * 3600 - 30 * 60));
	CHECK(date.call("is_empty") == Variant(false));

	const struct {
		const char *unit;
		const char *later;
		const char *earlier;
	} steps[] = {
		{ "years", "2028-12-24 18:30", "2024-12-24 18:30" },
		{ "months", "2027-02-24 18:30", "2026-10-24 18:30" },
		{ "days", "2026-12-26 18:30", "2026-12-22 18:30" },
		{ "hours", "2026-12-24 20:30", "2026-12-24 16:30" },
		{ "minutes", "2026-12-24 18:32", "2026-12-24 18:28" },
		{ "seconds", "2026-12-24 18:30:02", "2026-12-24 18:29:58" },
		{ "milliseconds", "2026-12-24 18:30:00.002", "2026-12-24 18:29:59.998" },
		{ "microseconds", "2026-12-24 18:30:00.000002", "2026-12-24 18:29:59.999998" },
	};
	for (const auto &step : steps) {
		INFO(step.unit);
		for (const char *verb : { "add_", "subtract_" }) {
			const String method = String(verb) + step.unit;
			date = date_of(EVENT);
			CHECK(date.call(method, 2) == Variant());
			CHECK(date == Variant(DateTime::from_text(method.begins_with("add_") ? step.later : step.earlier)));
			CHECK_FALSE(Variant::is_builtin_method_const(Variant::DATE_TIME, method));
#ifdef DEBUG_ENABLED // Else every name is `arg1`.
			CHECK(Variant::get_builtin_method_argument_name(Variant::DATE_TIME, method, 0) == step.unit);
#endif // DEBUG_ENABLED
		}
	}
	date = date_of(EVENT);
	date.call("change_date", 2027, 3, 31);
	CHECK(date == Variant(DateTime::from_parts(2027, 3, 31, 18, 30)));

	for (const char *method : { "now", "from_parts", "from_text", "from_unix_time", "from_unix_microseconds", "days_in_month" }) {
		INFO(method);
		CHECK(Variant::is_builtin_method_static(Variant::DATE_TIME, method));
	}
	CHECK(Variant::get_builtin_method_count(Variant::DATE_TIME) == 28);
	CHECK(Variant::get_member_count(Variant::DATE_TIME) == 11);
}

TEST_CASE("[DateTime] Variant: REQ-5, REQ-6: operators") {
	const Variant event = date_of(EVENT);
	const Variant later = date_of(EVENT + 3600);
	const Variant hour = TimeSpan::from_hours(1);
	CHECK(evaluate(Variant::OP_ADD, event, hour) == later);
	CHECK(evaluate(Variant::OP_SUBTRACT, later, hour) == event);
	CHECK(evaluate(Variant::OP_SUBTRACT, later, event) == hour);
	CHECK(evaluate(Variant::OP_SUBTRACT, event, later) == Variant(TimeSpan::from_hours(-1)));
	CHECK(evaluate(Variant::OP_EQUAL, event, date_of(EVENT)) == Variant(true));
	CHECK(evaluate(Variant::OP_NOT_EQUAL, event, later) == Variant(true));
	CHECK(evaluate(Variant::OP_LESS, event, later) == Variant(true));
	CHECK(evaluate(Variant::OP_LESS_EQUAL, later, event) == Variant(false));
	CHECK(evaluate(Variant::OP_GREATER, later, event) == Variant(true));
	CHECK(evaluate(Variant::OP_GREATER_EQUAL, event, later) == Variant(false));
	CHECK(evaluate(Variant::OP_EQUAL, event, Variant()) == Variant(false));
	CHECK(evaluate(Variant::OP_NOT_EQUAL, Variant(), event) == Variant(true));

	Array dates = { later, DateTime(), event };
	CHECK(evaluate(Variant::OP_IN, event, dates) == Variant(true));
	dates.sort();
	CHECK(dates == Array({ DateTime(), event, later }));

	// The result may be written over an operand: `date += hour`, and `date -= event` changes the type.
	Variant date = event;
	bool valid = false;
	Variant::evaluate(Variant::OP_ADD, date, hour, date, valid);
	CHECK(valid);
	CHECK(date == later);
	Variant::evaluate(Variant::OP_SUBTRACT, date, event, date, valid);
	CHECK(valid);
	CHECK(date == hour);
	date = event; // The right operand.
	Variant::evaluate(Variant::OP_SUBTRACT, later, date, date, valid);
	CHECK(valid);
	CHECK(date == hour);

	// Two dates have no sum, and a loose number has no unit.
	Variant result;
	Variant::evaluate(Variant::OP_ADD, event, later, result, valid);
	CHECK_FALSE(valid);
	Variant::evaluate(Variant::OP_ADD, event, 5, result, valid);
	CHECK_FALSE(valid);
}

TEST_CASE("[DateTime] Variant: REQ-15: an empty date") {
	Variant date = DateTime();
	CHECK(date.is_zero());
	CHECK_FALSE(date.booleanize());
	CHECK(evaluate(Variant::OP_NOT, date, Variant()) == Variant(true));
	CHECK(date.call("is_empty") == Variant(true));
	bool valid = false;
	CHECK(date.get_named("year", valid) == Variant(0));
	CHECK(valid);
	// The start of 1970 is a date.
	date = date_of(0);
	CHECK_FALSE(date.is_zero());
	CHECK(date.booleanize());
	date.zero();
	CHECK(date.get_type() == Variant::DATE_TIME);
	CHECK(date.is_zero());
}

TEST_CASE("[DateTime] Variant: REQ-32, REQ-33: set a part") {
	ZoneScope zone(&berlin_rule);
	Variant date = date_of(EVENT);
	CHECK(set_part(date, "hour", 20));
	CHECK(set_part(date, "minute", 45.9)); // The fraction is cut off.
	CHECK(date == Variant(DateTime::from_parts(2026, 12, 24, 20, 45)));
	date = DateTime::from_parts(2026, 1, 31, 18, 30);
	CHECK(set_part(date, "month", 2));
	const Variant february = DateTime::from_parts(2026, 2, 28, 18, 30);
	CHECK(date == february);

	CHECK_FALSE(set_part(date, "hour", "4"));
	CHECK_DATE_ERROR(set_part(date, "month", 13), true);
	CHECK_DATE_ERROR(set_part(date, "day", 31), true);
	CHECK_DATE_ERROR(set_part(date, "hour", Math::NaN), true);
	CHECK_DATE_ERROR(set_part(date, "hour", Math::INF), true);
	CHECK(date == february);

	for (const char *member : { "weekday", "unix_time", "unix_microseconds" }) {
		INFO(member);
		const Variant number = Variant::get_member_type(Variant::DATE_TIME, member) == Variant::INT ? Variant(5) : Variant(5.0);
		CHECK_DATE_ERROR(set_part(date, member, number), true);
		CHECK(date == february);
	}
	bool valid = false;
	CHECK(date.get_named("weekday", valid) == Variant(6)); // Saturday.
	CHECK(date_of(EVENT).get_unix_time() == double(Variant(date_of(EVENT)).get_named("unix_time", valid)));
	CHECK(Variant(date_of(EVENT)).get_named("unix_microseconds", valid) == Variant(EVENT * 1000000));

#ifdef DEBUG_ENABLED
	// One part for several nodes in the inspector.
	CHECK(fieldwise_assign(date_of(EVENT), february, "month") == Variant(DateTime::from_parts(2026, 2, 24, 18, 30)));
	CHECK(fieldwise_assign(date_of(EVENT), DateTime(), "month") == Variant(date_of(EVENT)));
#endif // DEBUG_ENABLED
}

TEST_CASE("[DateTime] REQ-18: the text of a scene is the same moment in every time zone") {
	const struct {
		DateTime date;
		const char *text;
	} saved_dates[] = {
		{ DateTime(), "DateTime()" },
		{ date_of(0), "DateTime(\"1970-01-01T00:00:00Z\")" },
		{ date_of(EVENT), "DateTime(\"2026-12-24T17:30:00Z\")" },
		{ DateTime::from_unix_microseconds(EVENT * 1000000 + 2400), "DateTime(\"2026-12-24T17:30:00.002400Z\")" },
		{ DateTime::from_unix_microseconds(DateTime::MIN_UNIX_MICROSECONDS), "DateTime(\"0001-01-01T00:00:00Z\")" },
		{ DateTime::from_unix_microseconds(DateTime::MAX_UNIX_MICROSECONDS), "DateTime(\"9999-12-31T23:59:59.999999Z\")" },
	};
	for (const auto &saved : saved_dates) {
		INFO(saved.text);
		{
			ZoneScope zone(&berlin_rule);
			CHECK(VariantUtilityFunctions::var_to_str(saved.date) == saved.text);
		}
		ZoneScope zone(&tokyo_rule);
		CHECK(VariantUtilityFunctions::str_to_var(saved.text) == Variant(saved.date));
	}

	const Array dates = { date_of(EVENT), DateTime(), 5 };
	CHECK(VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(dates)) == Variant(dates));

	// A wrong text gives no date, the rest is still read.
	CHECK_DATE_ERROR(VariantUtilityFunctions::str_to_var("[DateTime(\"2026-02-30\"), 5]"), Variant(Array({ DateTime(), 5 })));
	ERR_PRINT_OFF;
	CHECK(VariantUtilityFunctions::str_to_var("DateTime(5)") == Variant());
	CHECK(VariantUtilityFunctions::str_to_var("DateTime(\"2026-12-24\", 5)") == Variant());
	ERR_PRINT_ON;
}

} // namespace TestDateTime
