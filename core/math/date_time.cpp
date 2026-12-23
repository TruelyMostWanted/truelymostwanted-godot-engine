/**************************************************************************/
/*  date_time.cpp                                                         */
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

#include "date_time.h"

#include "core/error/error_macros.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/os/time_enums.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

static constexpr int64_t DATE_TIME_MILLISECOND = 1000;
static constexpr int64_t DATE_TIME_SECOND = 1000 * DATE_TIME_MILLISECOND;
static constexpr int64_t DATE_TIME_MINUTE = 60 * DATE_TIME_SECOND;
static constexpr int64_t DATE_TIME_HOUR = 60 * DATE_TIME_MINUTE;
static constexpr int64_t DATE_TIME_DAY = 24 * DATE_TIME_HOUR;

static constexpr const char *DATE_TIME_OFFSET_ERROR = "No time zone has this offset. Use DateTime.LOCAL_TIME, DateTime.UTC or -840 to 840 minutes in steps of 15.";

static int (*_date_time_test_rule)(int64_t p_unix_time) = nullptr;

// The calendar of `Time`, for the years 1 to 9999. Days count from 1 January of year 1, a Monday.

struct DateTimeCivil {
	int64_t year = 0;
	int64_t month = 0;
	int64_t day = 0;
};

static constexpr bool _date_time_is_leap_year(int64_t p_year) {
	return p_year % 4 == 0 && (p_year % 100 != 0 || p_year % 400 == 0);
}

static int64_t _date_time_month_days(int64_t p_year, int64_t p_month) {
	static constexpr int64_t MONTH_DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	return p_month == 2 && _date_time_is_leap_year(p_year) ? 29 : MONTH_DAYS[p_month - 1];
}

static constexpr int64_t _date_time_year_to_days(int64_t p_year) {
	const int64_t past = p_year - 1;
	return past * 365 + past / 4 - past / 100 + past / 400;
}

static int64_t _date_time_days_from_civil(int64_t p_year, int64_t p_month, int64_t p_day) {
	int64_t days = _date_time_year_to_days(p_year) + p_day - 1;
	for (int64_t month = 1; month < p_month; month++) {
		days += _date_time_month_days(p_year, month);
	}
	return days;
}

static DateTimeCivil _date_time_civil_from_days(int64_t p_days) {
	DateTimeCivil civil;
	// 400 years have 146097 days. The estimate is at most one year off.
	civil.year = p_days * 400 / 146097 + 1;
	if (_date_time_year_to_days(civil.year) > p_days) {
		civil.year--;
	} else if (_date_time_year_to_days(civil.year + 1) <= p_days) {
		civil.year++;
	}
	int64_t rest = p_days - _date_time_year_to_days(civil.year);
	civil.month = 1;
	while (rest >= _date_time_month_days(civil.year, civil.month)) {
		rest -= _date_time_month_days(civil.year, civil.month);
		civil.month++;
	}
	civil.day = rest + 1;
	return civil;
}

static int64_t _date_time_weekday(int64_t p_days) {
	return (p_days + int64_t(WEEKDAY_MONDAY)) % 7;
}

// A number of microseconds in the range, in UTC or on the clock of a zone, as whole days and the time of the day.
static int64_t _date_time_days(int64_t p_microseconds) {
	return (p_microseconds - DateTime::MIN_UNIX_MICROSECONDS) / DATE_TIME_DAY;
}

static int64_t _date_time_time_of_day(int64_t p_microseconds) {
	return (p_microseconds - DateTime::MIN_UNIX_MICROSECONDS) % DATE_TIME_DAY;
}

static int64_t _date_time_join(int64_t p_days, int64_t p_time_of_day) {
	return DateTime::MIN_UNIX_MICROSECONDS + p_days * DATE_TIME_DAY + p_time_of_day;
}

static bool _date_time_is_in_range(int64_t p_microseconds) {
	return p_microseconds >= DateTime::MIN_UNIX_MICROSECONDS && p_microseconds <= DateTime::MAX_UNIX_MICROSECONDS;
}

static int64_t _date_time_limit(int64_t p_unix_microseconds) {
	ERR_FAIL_COND_V_MSG(p_unix_microseconds < DateTime::MIN_UNIX_MICROSECONDS, DateTime::MIN_UNIX_MICROSECONDS, "The DateTime is too early, it stays at the earliest date.");
	ERR_FAIL_COND_V_MSG(p_unix_microseconds > DateTime::MAX_UNIX_MICROSECONDS, DateTime::MAX_UNIX_MICROSECONDS, "The DateTime is too late, it stays at the latest date.");
	return p_unix_microseconds;
}

static bool _date_time_is_offset_valid(int64_t p_offset_minutes) {
	return p_offset_minutes == DateTime::LOCAL_TIME || (p_offset_minutes >= -840 && p_offset_minutes <= 840 && p_offset_minutes % 15 == 0);
}

// The distance of the zone to UTC in microseconds, at a moment or at a time on the clock of that zone.
static int64_t _date_time_offset(int64_t p_microseconds, int64_t p_offset_minutes, bool p_time_is_local) {
	if (p_offset_minutes != DateTime::LOCAL_TIME) {
		return p_offset_minutes * DATE_TIME_MINUTE;
	}
	// Whole seconds, rounded down also before 1970.
	const int64_t seconds = (p_microseconds - DateTime::MIN_UNIX_MICROSECONDS) / DATE_TIME_SECOND + DateTime::MIN_UNIX_MICROSECONDS / DATE_TIME_SECOND;
	int minutes = 0;
	if (_date_time_test_rule) {
		minutes = p_time_is_local ? OS::find_local_offset_minutes(seconds, _date_time_test_rule) : _date_time_test_rule(seconds);
	} else {
		minutes = OS::get_singleton()->get_utc_offset_minutes(seconds, p_time_is_local);
	}
	return int64_t(minutes) * DATE_TIME_MINUTE;
}

// The clock of the zone at that moment. Where it would leave the range the zone becomes UTC.
static int64_t _date_time_to_clock(int64_t p_unix_microseconds, int64_t &r_offset_minutes) {
	const int64_t clock = p_unix_microseconds + _date_time_offset(p_unix_microseconds, r_offset_minutes, false);
	if (_date_time_is_in_range(clock)) {
		return clock;
	}
	r_offset_minutes = DateTime::UTC;
	return p_unix_microseconds;
}

// The moment of a time on the clock of the zone, maybe out of range. A time that does not exist moves on, one that comes
// twice is the first.
static int64_t _date_time_from_clock(int64_t p_clock, int64_t p_offset_minutes) {
	return p_clock - _date_time_offset(p_clock, p_offset_minutes, true);
}

static int64_t _date_time_local_clock(const DateTime &p_date) {
	int64_t offset_minutes = DateTime::LOCAL_TIME;
	return _date_time_to_clock(p_date.unix_microseconds, offset_minutes);
}

DateTime DateTime::from_parts(int64_t p_year, int64_t p_month, int64_t p_day, int64_t p_hour, int64_t p_minute, int64_t p_second, int64_t p_offset_minutes) {
	ERR_FAIL_COND_V_MSG(p_year < 1 || p_year > 9999, DateTime(), vformat("Cannot create a DateTime with year %d, only 1 to 9999 are possible. It is empty.", p_year));
	ERR_FAIL_COND_V_MSG(p_month < 1 || p_month > 12, DateTime(), vformat("Cannot create a DateTime with month %d, only 1 to 12 are possible. It is empty.", p_month));
	const int64_t month_days = _date_time_month_days(p_year, p_month);
	ERR_FAIL_COND_V_MSG(p_day < 1 || p_day > month_days, DateTime(), vformat("Cannot create a DateTime with day %d, this month has the days 1 to %d. It is empty.", p_day, month_days));
	ERR_FAIL_COND_V_MSG(p_hour < 0 || p_hour > 23, DateTime(), vformat("Cannot create a DateTime with hour %d, only 0 to 23 are possible. It is empty.", p_hour));
	ERR_FAIL_COND_V_MSG(p_minute < 0 || p_minute > 59, DateTime(), vformat("Cannot create a DateTime with minute %d, only 0 to 59 are possible. It is empty.", p_minute));
	ERR_FAIL_COND_V_MSG(p_second < 0 || p_second > 59, DateTime(), vformat("Cannot create a DateTime with second %d, only 0 to 59 are possible. It is empty.", p_second));
	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), DateTime(), DATE_TIME_OFFSET_ERROR);

	const int64_t time_of_day = p_hour * DATE_TIME_HOUR + p_minute * DATE_TIME_MINUTE + p_second * DATE_TIME_SECOND;
	const int64_t clock = _date_time_join(_date_time_days_from_civil(p_year, p_month, p_day), time_of_day);
	return from_unix_microseconds(_date_time_from_clock(clock, p_offset_minutes));
}

DateTime DateTime::from_unix_time(double p_unix_time) {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_unix_time), DateTime(), "Cannot create a DateTime from NAN, it is empty.");
	// Far outside of the range, so the limit below prints the error and the conversion is safe.
	const double seconds = CLAMP(p_unix_time, -1e12, 1e12);
	// The fraction on its own, so a large number of seconds does not blur it.
	const double whole = Math::floor(seconds);
	return from_unix_microseconds(int64_t(whole) * DATE_TIME_SECOND + int64_t(Math::round((seconds - whole) * double(DATE_TIME_SECOND))));
}

DateTime DateTime::from_unix_microseconds(int64_t p_unix_microseconds) {
	DateTime date;
	date.unix_microseconds = _date_time_limit(p_unix_microseconds);
	date.is_set = true;
	return date;
}

DateTime DateTime::now() {
	return from_unix_time(OS::get_singleton()->get_unix_time());
}

int64_t DateTime::days_in_month(int64_t p_year, int64_t p_month) {
	ERR_FAIL_COND_V_MSG(p_year < 1 || p_year > 9999, 0, vformat("A DateTime has no year %d, only 1 to 9999.", p_year));
	ERR_FAIL_COND_V_MSG(p_month < 1 || p_month > 12, 0, vformat("A DateTime has no month %d, only 1 to 12.", p_month));
	return _date_time_month_days(p_year, p_month);
}

int64_t DateTime::get_year() const {
	return is_set ? _date_time_civil_from_days(_date_time_days(_date_time_local_clock(*this))).year : 0;
}

int64_t DateTime::get_month() const {
	return is_set ? _date_time_civil_from_days(_date_time_days(_date_time_local_clock(*this))).month : 0;
}

int64_t DateTime::get_day() const {
	return is_set ? _date_time_civil_from_days(_date_time_days(_date_time_local_clock(*this))).day : 0;
}

int64_t DateTime::get_hour() const {
	return is_set ? _date_time_time_of_day(_date_time_local_clock(*this)) / DATE_TIME_HOUR : 0;
}

int64_t DateTime::get_minute() const {
	return is_set ? _date_time_time_of_day(_date_time_local_clock(*this)) / DATE_TIME_MINUTE % 60 : 0;
}

// Offsets are whole minutes, so the parts below a minute are the same in every zone.
int64_t DateTime::get_second() const {
	return is_set ? _date_time_time_of_day(unix_microseconds) / DATE_TIME_SECOND % 60 : 0;
}

int64_t DateTime::get_millisecond() const {
	return is_set ? _date_time_time_of_day(unix_microseconds) / DATE_TIME_MILLISECOND % 1000 : 0;
}

int64_t DateTime::get_microsecond() const {
	return is_set ? _date_time_time_of_day(unix_microseconds) % 1000 : 0;
}

int64_t DateTime::get_weekday() const {
	return is_set ? _date_time_weekday(_date_time_days(_date_time_local_clock(*this))) : 0;
}

double DateTime::get_unix_time() const {
	return double(unix_microseconds) / double(DATE_TIME_SECOND);
}

Dictionary DateTime::to_dictionary(int64_t p_offset_minutes) const {
	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), Dictionary(), DATE_TIME_OFFSET_ERROR);
	Dictionary parts;
	if (!is_set) {
		return parts;
	}
	const int64_t clock = _date_time_to_clock(unix_microseconds, p_offset_minutes);
	const int64_t days = _date_time_days(clock);
	const int64_t time_of_day = _date_time_time_of_day(clock);
	const DateTimeCivil civil = _date_time_civil_from_days(days);
	parts["year"] = civil.year;
	parts["month"] = civil.month;
	parts["day"] = civil.day;
	parts["weekday"] = _date_time_weekday(days);
	parts["hour"] = time_of_day / DATE_TIME_HOUR;
	parts["minute"] = time_of_day / DATE_TIME_MINUTE % 60;
	parts["second"] = time_of_day / DATE_TIME_SECOND % 60;
	parts["millisecond"] = time_of_day / DATE_TIME_MILLISECOND % 1000;
	parts["microsecond"] = time_of_day % 1000;
	return parts;
}

DateTime DateTime::start_of_day(int64_t p_offset_minutes) const {
	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), DateTime(), DATE_TIME_OFFSET_ERROR);
	if (!is_set) {
		return DateTime();
	}
	const int64_t clock = _date_time_to_clock(unix_microseconds, p_offset_minutes);
	const int64_t start = _date_time_from_clock(_date_time_join(_date_time_days(clock), 0), p_offset_minutes);
	// East of UTC the first day begins before the range.
	return from_unix_microseconds(MAX(start, MIN_UNIX_MICROSECONDS));
}

void DateTime::set_test_offset_rule(int (*p_utc_rule)(int64_t p_unix_time)) {
	_date_time_test_rule = p_utc_rule;
}
