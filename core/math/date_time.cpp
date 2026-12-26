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
#include "core/math/time_span.h"
#include "core/os/os.h"
#include "core/os/time_enums.h"
#include "core/string/char_utils.h"
#include "core/string/translation_server.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

static constexpr int64_t DATE_TIME_MILLISECOND = 1000;
static constexpr int64_t DATE_TIME_SECOND = 1000 * DATE_TIME_MILLISECOND;
static constexpr int64_t DATE_TIME_MINUTE = 60 * DATE_TIME_SECOND;
static constexpr int64_t DATE_TIME_HOUR = 60 * DATE_TIME_MINUTE;
static constexpr int64_t DATE_TIME_DAY = 24 * DATE_TIME_HOUR;

// From every date a step of this size leaves the range, and the sum still fits into 64 bits.
static constexpr int64_t DATE_TIME_RANGE = DateTime::MAX_UNIX_MICROSECONDS - DateTime::MIN_UNIX_MICROSECONDS + 1;

static constexpr const char *DATE_TIME_OFFSET_ERROR = "No time zone has this offset. Use DateTime.LOCAL_TIME, DateTime.UTC or -840 to 840 minutes in steps of 15.";

#ifdef TESTS_ENABLED
static int (*_date_time_test_rule)(int64_t p_unix_time) = nullptr;
#endif // TESTS_ENABLED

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
#ifdef TESTS_ENABLED
	if (_date_time_test_rule) {
		return int64_t(p_time_is_local ? OS::find_local_offset_minutes(seconds, _date_time_test_rule) : _date_time_test_rule(seconds)) * DATE_TIME_MINUTE;
	}
#endif // TESTS_ENABLED
	return int64_t(OS::get_singleton()->get_utc_offset_minutes(seconds, p_time_is_local)) * DATE_TIME_MINUTE;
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

// The moment when the clock of the zone shows another time.
static int64_t _date_time_move_clock(int64_t p_unix_microseconds, int64_t p_clock, int64_t p_offset_minutes) {
	int64_t zone = p_offset_minutes;
	const int64_t old_clock = _date_time_to_clock(p_unix_microseconds, zone);
	// On the same day the second of two equal clock times keeps its offset, so 02:30 does not fall back into the first half.
	if (_date_time_days(old_clock) == _date_time_days(p_clock) && _date_time_from_clock(old_clock, p_offset_minutes) != p_unix_microseconds) {
		const int64_t moved = p_unix_microseconds + p_clock - old_clock;
		zone = p_offset_minutes;
		if (_date_time_is_in_range(moved) && _date_time_to_clock(moved, zone) == p_clock) {
			return moved;
		}
	}
	return _date_time_limit(_date_time_from_clock(p_clock, p_offset_minutes));
}

// Another day at the same clock time. Too large a day becomes the last one of the month.
static int64_t _date_time_move_date(int64_t p_unix_microseconds, int64_t p_year, int64_t p_month, int64_t p_day, int64_t p_offset_minutes) {
	int64_t zone = p_offset_minutes;
	const int64_t time_of_day = _date_time_time_of_day(_date_time_to_clock(p_unix_microseconds, zone));
	const int64_t day = MIN(p_day, _date_time_month_days(p_year, p_month));
	return _date_time_move_clock(p_unix_microseconds, _date_time_join(_date_time_days_from_civil(p_year, p_month, day), time_of_day), p_offset_minutes);
}

static bool _date_time_can_set(const DateTime &p_date, const char *p_part, int64_t p_number, int64_t p_min, int64_t p_max) {
	ERR_FAIL_COND_V_MSG(p_date.is_empty(), false, vformat("Cannot set the %s of an empty DateTime, it stays empty. Use change_date() first.", p_part));
	ERR_FAIL_COND_V_MSG(p_number < p_min || p_number > p_max, false, vformat("Cannot set the %s of this DateTime to %d, only %d to %d are possible. It is unchanged.", p_part, p_number, p_min, p_max));
	return true;
}

// The fraction is cut off. Every number that is too large for a part stays too large.
static bool _date_time_to_whole(double p_number, int64_t &r_whole) {
	ERR_FAIL_COND_V_MSG(Math::is_nan(p_number), false, "Cannot set a part of a DateTime to NAN, it is unchanged.");
	r_whole = int64_t(CLAMP(p_number, -1e12, 1e12));
	return true;
}

static bool _date_time_can_calculate(const DateTime &p_date, bool p_is_number_valid) {
	ERR_FAIL_COND_V_MSG(p_date.is_empty(), false, "Cannot calculate with an empty DateTime, it stays empty.");
	ERR_FAIL_COND_V_MSG(!p_is_number_valid, false, "Only a positive number can be added to a DateTime or subtracted from it, it is unchanged.");
	return true;
}

// For the steps below `p_sign` is 1 or -1. Numbers are limited before they are added, so nothing overflows.

static void _date_time_step_months(DateTime &r_date, int64_t p_count, int64_t p_unit, int64_t p_sign, int64_t p_offset_minutes) {
	if (!_date_time_can_calculate(r_date, p_count >= 0)) {
		return;
	}
	ERR_FAIL_COND_MSG(!_date_time_is_offset_valid(p_offset_minutes), DATE_TIME_OFFSET_ERROR);
	constexpr int64_t ALL_MONTHS = 9999 * 12;
	int64_t zone = p_offset_minutes;
	const DateTimeCivil civil = _date_time_civil_from_days(_date_time_days(_date_time_to_clock(r_date.unix_microseconds, zone)));
	const int64_t month = (civil.year - 1) * 12 + civil.month - 1 + p_sign * MIN(p_count, ALL_MONTHS) * p_unit;
	if (month < 0 || month >= ALL_MONTHS) {
		r_date.unix_microseconds = _date_time_limit(p_sign > 0 ? INT64_MAX : INT64_MIN);
		return;
	}
	r_date.unix_microseconds = _date_time_move_date(r_date.unix_microseconds, month / 12 + 1, month % 12 + 1, civil.day, p_offset_minutes);
}

static void _date_time_step_days(DateTime &r_date, int64_t p_days, int64_t p_sign, int64_t p_offset_minutes) {
	if (!_date_time_can_calculate(r_date, p_days >= 0)) {
		return;
	}
	ERR_FAIL_COND_MSG(!_date_time_is_offset_valid(p_offset_minutes), DATE_TIME_OFFSET_ERROR);
	int64_t zone = p_offset_minutes;
	const int64_t clock = _date_time_to_clock(r_date.unix_microseconds, zone) + p_sign * MIN(p_days, DATE_TIME_RANGE / DATE_TIME_DAY) * DATE_TIME_DAY;
	if (!_date_time_is_in_range(clock)) {
		r_date.unix_microseconds = _date_time_limit(p_sign > 0 ? INT64_MAX : INT64_MIN);
		return;
	}
	r_date.unix_microseconds = _date_time_move_clock(r_date.unix_microseconds, clock, p_offset_minutes);
}

static void _date_time_step(DateTime &r_date, int64_t p_microseconds, int64_t p_sign) {
	if (_date_time_can_calculate(r_date, p_microseconds >= 0)) {
		r_date.unix_microseconds = _date_time_limit(r_date.unix_microseconds + p_sign * MIN(p_microseconds, DATE_TIME_RANGE));
	}
}

static void _date_time_step(DateTime &r_date, double p_number, int64_t p_unit, int64_t p_sign) {
	// NaN is not 0 or more either.
	if (_date_time_can_calculate(r_date, p_number >= 0.0)) {
		_date_time_step(r_date, int64_t(MIN(Math::round(p_number * double(p_unit)), double(DATE_TIME_RANGE))), p_sign);
	}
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

static bool _date_time_read_character(const String &p_text, int &r_position, char32_t p_character) {
	if (r_position >= p_text.length() || p_text[r_position] != p_character) {
		return false;
	}
	r_position++;
	return true;
}

// Reads exactly that many digits.
static bool _date_time_read_number(const String &p_text, int &r_position, int p_digits, int64_t &r_number) {
	r_number = 0;
	for (int i = 0; i < p_digits; i++) {
		if (r_position >= p_text.length() || !is_digit(p_text[r_position])) {
			return false;
		}
		r_number = r_number * 10 + int64_t(p_text[r_position] - '0');
		r_position++;
	}
	return true;
}

// Reads `year-month-day[Thours:minutes[:seconds[.fraction]][offset]]`. The offset of the text replaces the given one.
static bool _date_time_parse(const String &p_text, int64_t &r_clock, int64_t &r_offset_minutes) {
	int position = 0;
	DateTimeCivil civil;
	if (!_date_time_read_number(p_text, position, 4, civil.year) || !_date_time_read_character(p_text, position, '-') ||
			!_date_time_read_number(p_text, position, 2, civil.month) || !_date_time_read_character(p_text, position, '-') ||
			!_date_time_read_number(p_text, position, 2, civil.day)) {
		return false;
	}
	if (civil.year < 1 || civil.month < 1 || civil.month > 12 || civil.day < 1 || civil.day > _date_time_month_days(civil.year, civil.month)) {
		return false;
	}
	r_clock = _date_time_join(_date_time_days_from_civil(civil.year, civil.month, civil.day), 0);
	if (position == p_text.length()) {
		return true;
	}

	int64_t hours = 0;
	int64_t minutes = 0;
	if ((!_date_time_read_character(p_text, position, 'T') && !_date_time_read_character(p_text, position, ' ')) ||
			!_date_time_read_number(p_text, position, 2, hours) || !_date_time_read_character(p_text, position, ':') ||
			!_date_time_read_number(p_text, position, 2, minutes) || hours > 23 || minutes > 59) {
		return false;
	}
	r_clock += hours * DATE_TIME_HOUR + minutes * DATE_TIME_MINUTE;
	if (_date_time_read_character(p_text, position, ':')) {
		int64_t seconds = 0;
		if (!_date_time_read_number(p_text, position, 2, seconds) || seconds > 59) {
			return false;
		}
		r_clock += seconds * DATE_TIME_SECOND;
		if (_date_time_read_character(p_text, position, '.')) {
			const int start = position;
			// Digits after the sixth one are worth nothing.
			int64_t worth = DATE_TIME_SECOND / 10;
			while (position < p_text.length() && is_digit(p_text[position])) {
				r_clock += int64_t(p_text[position] - '0') * worth;
				worth /= 10;
				position++;
			}
			if (position == start) {
				return false;
			}
		}
	}

	if (_date_time_read_character(p_text, position, 'Z')) {
		r_offset_minutes = DateTime::UTC;
	} else if (position < p_text.length()) {
		// Every offset of a clock, because local time long ago was not a multiple of 15 minutes away from UTC.
		const bool negative = _date_time_read_character(p_text, position, '-');
		if ((!negative && !_date_time_read_character(p_text, position, '+')) ||
				!_date_time_read_number(p_text, position, 2, hours) || !_date_time_read_character(p_text, position, ':') ||
				!_date_time_read_number(p_text, position, 2, minutes) || hours > 23 || minutes > 59) {
			return false;
		}
		r_offset_minutes = (negative ? -1 : 1) * (hours * 60 + minutes);
	}
	return position == p_text.length();
}

DateTime DateTime::from_text(const String &p_text, int64_t p_offset_minutes) {
	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), DateTime(), DATE_TIME_OFFSET_ERROR);
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return DateTime();
	}
	int64_t clock = 0;
	int64_t offset_minutes = p_offset_minutes;
	ERR_FAIL_COND_V_MSG(!_date_time_parse(text, clock, offset_minutes), DateTime(), vformat("Cannot read \"%s\" as a DateTime, it is empty. The form is 2026-12-24T18:30:00+01:00.", p_text));
	return from_unix_microseconds(_date_time_from_clock(clock, offset_minutes));
}

bool DateTime::try_from_text(const String &p_text, DateTime &r_date) {
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		r_date = DateTime();
		return true;
	}
	int64_t clock = 0;
	int64_t offset_minutes = LOCAL_TIME;
	if (!_date_time_parse(text, clock, offset_minutes)) {
		return false;
	}
	const int64_t microseconds = _date_time_from_clock(clock, offset_minutes);
	if (!_date_time_is_in_range(microseconds)) {
		return false;
	}
	r_date = from_unix_microseconds(microseconds);
	return true;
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

void DateTime::set_year(int64_t p_year) {
	if (_date_time_can_set(*this, "year", p_year, 1, 9999)) {
		unix_microseconds = _date_time_move_date(unix_microseconds, p_year, get_month(), get_day(), LOCAL_TIME);
	}
}

void DateTime::set_year(double p_year) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_year, whole)) {
		set_year(whole);
	}
}

void DateTime::set_month(int64_t p_month) {
	if (_date_time_can_set(*this, "month", p_month, 1, 12)) {
		unix_microseconds = _date_time_move_date(unix_microseconds, get_year(), p_month, get_day(), LOCAL_TIME);
	}
}

void DateTime::set_month(double p_month) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_month, whole)) {
		set_month(whole);
	}
}

void DateTime::set_day(int64_t p_day) {
	const int64_t month_days = is_set ? _date_time_month_days(get_year(), get_month()) : 0;
	if (_date_time_can_set(*this, "day", p_day, 1, month_days)) {
		unix_microseconds = _date_time_move_date(unix_microseconds, get_year(), get_month(), p_day, LOCAL_TIME);
	}
}

void DateTime::set_day(double p_day) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_day, whole)) {
		set_day(whole);
	}
}

void DateTime::set_hour(int64_t p_hour) {
	if (_date_time_can_set(*this, "hour", p_hour, 0, 23)) {
		const int64_t clock = _date_time_local_clock(*this) + (p_hour - get_hour()) * DATE_TIME_HOUR;
		unix_microseconds = _date_time_move_clock(unix_microseconds, clock, LOCAL_TIME);
	}
}

void DateTime::set_hour(double p_hour) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_hour, whole)) {
		set_hour(whole);
	}
}

void DateTime::set_minute(int64_t p_minute) {
	if (_date_time_can_set(*this, "minute", p_minute, 0, 59)) {
		const int64_t clock = _date_time_local_clock(*this) + (p_minute - get_minute()) * DATE_TIME_MINUTE;
		unix_microseconds = _date_time_move_clock(unix_microseconds, clock, LOCAL_TIME);
	}
}

void DateTime::set_minute(double p_minute) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_minute, whole)) {
		set_minute(whole);
	}
}

// These parts are the same in every zone, and the result stays in the same minute.
void DateTime::set_second(int64_t p_second) {
	if (_date_time_can_set(*this, "second", p_second, 0, 59)) {
		unix_microseconds += (p_second - get_second()) * DATE_TIME_SECOND;
	}
}

void DateTime::set_second(double p_second) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_second, whole)) {
		set_second(whole);
	}
}

void DateTime::set_millisecond(int64_t p_millisecond) {
	if (_date_time_can_set(*this, "millisecond", p_millisecond, 0, 999)) {
		unix_microseconds += (p_millisecond - get_millisecond()) * DATE_TIME_MILLISECOND;
	}
}

void DateTime::set_millisecond(double p_millisecond) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_millisecond, whole)) {
		set_millisecond(whole);
	}
}

void DateTime::set_microsecond(int64_t p_microsecond) {
	if (_date_time_can_set(*this, "microsecond", p_microsecond, 0, 999)) {
		unix_microseconds += p_microsecond - get_microsecond();
	}
}

void DateTime::set_microsecond(double p_microsecond) {
	int64_t whole = 0;
	if (_date_time_to_whole(p_microsecond, whole)) {
		set_microsecond(whole);
	}
}

void DateTime::change_date(int64_t p_year, int64_t p_month, int64_t p_day, int64_t p_offset_minutes) {
	const int64_t month_days = days_in_month(p_year, p_month);
	if (month_days == 0) {
		return; // The error is printed.
	}
	ERR_FAIL_COND_MSG(p_day < 1 || p_day > month_days, vformat("Cannot change a DateTime to day %d, this month has the days 1 to %d. It is unchanged.", p_day, month_days));
	ERR_FAIL_COND_MSG(!_date_time_is_offset_valid(p_offset_minutes), DATE_TIME_OFFSET_ERROR);
	if (is_set) {
		unix_microseconds = _date_time_move_date(unix_microseconds, p_year, p_month, p_day, p_offset_minutes);
	} else {
		*this = from_parts(p_year, p_month, p_day, 0, 0, 0, p_offset_minutes);
	}
}

void DateTime::add_years(int64_t p_years, int64_t p_offset_minutes) {
	_date_time_step_months(*this, p_years, 12, 1, p_offset_minutes);
}

void DateTime::add_months(int64_t p_months, int64_t p_offset_minutes) {
	_date_time_step_months(*this, p_months, 1, 1, p_offset_minutes);
}

void DateTime::add_days(int64_t p_days, int64_t p_offset_minutes) {
	_date_time_step_days(*this, p_days, 1, p_offset_minutes);
}

void DateTime::add_hours(double p_hours) {
	_date_time_step(*this, p_hours, DATE_TIME_HOUR, 1);
}

void DateTime::add_minutes(double p_minutes) {
	_date_time_step(*this, p_minutes, DATE_TIME_MINUTE, 1);
}

void DateTime::add_seconds(double p_seconds) {
	_date_time_step(*this, p_seconds, DATE_TIME_SECOND, 1);
}

void DateTime::add_milliseconds(double p_milliseconds) {
	_date_time_step(*this, p_milliseconds, DATE_TIME_MILLISECOND, 1);
}

void DateTime::add_microseconds(int64_t p_microseconds) {
	_date_time_step(*this, p_microseconds, 1);
}

void DateTime::subtract_years(int64_t p_years, int64_t p_offset_minutes) {
	_date_time_step_months(*this, p_years, 12, -1, p_offset_minutes);
}

void DateTime::subtract_months(int64_t p_months, int64_t p_offset_minutes) {
	_date_time_step_months(*this, p_months, 1, -1, p_offset_minutes);
}

void DateTime::subtract_days(int64_t p_days, int64_t p_offset_minutes) {
	_date_time_step_days(*this, p_days, -1, p_offset_minutes);
}

void DateTime::subtract_hours(double p_hours) {
	_date_time_step(*this, p_hours, DATE_TIME_HOUR, -1);
}

void DateTime::subtract_minutes(double p_minutes) {
	_date_time_step(*this, p_minutes, DATE_TIME_MINUTE, -1);
}

void DateTime::subtract_seconds(double p_seconds) {
	_date_time_step(*this, p_seconds, DATE_TIME_SECOND, -1);
}

void DateTime::subtract_milliseconds(double p_milliseconds) {
	_date_time_step(*this, p_milliseconds, DATE_TIME_MILLISECOND, -1);
}

void DateTime::subtract_microseconds(int64_t p_microseconds) {
	_date_time_step(*this, p_microseconds, -1);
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

static String _date_time_digits(int64_t p_number, int p_digits) {
	return String::num_int64(p_number).pad_zeros(p_digits);
}

static String _date_time_offset_text(int64_t p_offset_microseconds) {
	const int64_t minutes = Math::abs(p_offset_microseconds) / DATE_TIME_MINUTE;
	return (p_offset_microseconds < 0 ? "-" : "+") + _date_time_digits(minutes / 60, 2) + ":" + _date_time_digits(minutes % 60, 2);
}

String DateTime::to_text(int64_t p_offset_minutes) const {
	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), to_text(), DATE_TIME_OFFSET_ERROR);
	if (!is_set) {
		return String();
	}
	const int64_t clock = _date_time_to_clock(unix_microseconds, p_offset_minutes);
	const int64_t time_of_day = _date_time_time_of_day(clock);
	const DateTimeCivil civil = _date_time_civil_from_days(_date_time_days(clock));
	const int64_t fraction = time_of_day % DATE_TIME_SECOND;

	String text = _date_time_digits(civil.year, 4) + "-" + _date_time_digits(civil.month, 2) + "-" + _date_time_digits(civil.day, 2);
	text += "T" + _date_time_digits(time_of_day / DATE_TIME_HOUR, 2);
	text += ":" + _date_time_digits(time_of_day / DATE_TIME_MINUTE % 60, 2);
	text += ":" + _date_time_digits(time_of_day / DATE_TIME_SECOND % 60, 2);
	if (fraction > 0) {
		text += "." + _date_time_digits(fraction, 6);
	}
	// Local time that is 0 minutes away from UTC is still local time: +00:00.
	return text + (p_offset_minutes == UTC ? String("Z") : _date_time_offset_text(clock - unix_microseconds));
}

// In the language of the game. Without a translation the English word stays.
static String _date_time_translate(const char *p_word) {
	return TranslationServer::get_singleton()->translate(p_word);
}

static bool _date_time_is_letter(char32_t p_character) {
	return p_character != '_' && is_unicode_identifier_start(p_character);
}

String DateTime::format(const String &p_format, int64_t p_offset_minutes) const {
	static constexpr const char *MONTHS[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
	static constexpr const char *SHORT_MONTHS[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	static constexpr const char *WEEKDAYS[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
	static constexpr const char *SHORT_WEEKDAYS[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

	ERR_FAIL_COND_V_MSG(!_date_time_is_offset_valid(p_offset_minutes), to_text(), DATE_TIME_OFFSET_ERROR);
	if (!is_set || p_format.is_empty()) {
		return to_text(p_offset_minutes);
	}

	const int64_t clock = _date_time_to_clock(unix_microseconds, p_offset_minutes);
	const int64_t days = _date_time_days(clock);
	const int64_t time_of_day = _date_time_time_of_day(clock);
	const DateTimeCivil civil = _date_time_civil_from_days(days);
	const int64_t hour = time_of_day / DATE_TIME_HOUR;

	const int length = p_format.length();
	String text;
	int position = 0;
	while (position < length) {
		const char32_t character = p_format[position];

		if (character == '\'' || character == '"') {
			const int end = p_format.find_char(character, position + 1);
			ERR_FAIL_COND_V_MSG(end < 0, to_text(p_offset_minutes), vformat("The DateTime format \"%s\" has an open quote, the fixed text is used.", p_format));
			text += p_format.substr(position + 1, end - position - 1);
			position = end + 1;
			continue;
		}
		if (character == '\\' && position + 1 < length) {
			text += p_format[position + 1];
			position += 2;
			continue;
		}
		if (!_date_time_is_letter(character)) {
			text += character;
			position++;
			continue;
		}

		int count = 1;
		while (position + count < length && p_format[position + count] == character) {
			count++;
		}
		position += count;

		bool known = false;
		switch (character) {
			case 'y': {
				known = count == 2 || count == 4;
				text += _date_time_digits(count == 2 ? civil.year % 100 : civil.year, count);
			} break;
			case 'M': {
				known = count <= 4;
				if (count <= 2) {
					text += _date_time_digits(civil.month, count);
				} else {
					text += _date_time_translate(count == 3 ? SHORT_MONTHS[civil.month - 1] : MONTHS[civil.month - 1]);
				}
			} break;
			case 'd': {
				known = count <= 4;
				if (count <= 2) {
					text += _date_time_digits(civil.day, count);
				} else {
					text += _date_time_translate(count == 3 ? SHORT_WEEKDAYS[_date_time_weekday(days)] : WEEKDAYS[_date_time_weekday(days)]);
				}
			} break;
			case 'H': {
				known = count <= 2;
				text += _date_time_digits(hour, count);
			} break;
			case 'h': {
				known = count <= 2;
				text += _date_time_digits((hour + 11) % 12 + 1, count);
			} break;
			case 't': {
				known = count == 2;
				text += _date_time_translate(hour < 12 ? "AM" : "PM");
			} break;
			case 'm': {
				known = count <= 2;
				text += _date_time_digits(time_of_day / DATE_TIME_MINUTE % 60, count);
			} break;
			case 's': {
				known = count <= 2;
				text += _date_time_digits(time_of_day / DATE_TIME_SECOND % 60, count);
			} break;
			case 'f': {
				known = count <= 6;
				text += _date_time_digits(time_of_day % DATE_TIME_SECOND, 6).left(count);
			} break;
			case 'z': {
				known = count == 3;
				text += _date_time_offset_text(clock - unix_microseconds);
			} break;
			default:
				break;
		}
		ERR_FAIL_COND_V_MSG(!known, to_text(p_offset_minutes), vformat("The DateTime format \"%s\" has an unknown letter or a wrong number of \"%s\", the fixed text is used.", p_format, String::chr(character)));
	}
	return text;
}

DateTime DateTime::operator+(const TimeSpan &p_right) const {
	ERR_FAIL_COND_V_MSG(!is_set, DateTime(), "Cannot add a TimeSpan to an empty DateTime, it stays empty.");
	return from_unix_microseconds(unix_microseconds + CLAMP(p_right.total_microseconds, -DATE_TIME_RANGE, DATE_TIME_RANGE));
}

DateTime DateTime::operator-(const TimeSpan &p_right) const {
	ERR_FAIL_COND_V_MSG(!is_set, DateTime(), "Cannot subtract a TimeSpan from an empty DateTime, it stays empty.");
	return from_unix_microseconds(unix_microseconds - CLAMP(p_right.total_microseconds, -DATE_TIME_RANGE, DATE_TIME_RANGE));
}

TimeSpan DateTime::operator-(const DateTime &p_right) const {
	ERR_FAIL_COND_V_MSG(!is_set || !p_right.is_set, TimeSpan(), "There is no duration to an empty DateTime, it is zero.");
	return TimeSpan::from_microseconds(unix_microseconds - p_right.unix_microseconds);
}

#ifdef TESTS_ENABLED
void DateTime::set_test_offset_rule(int (*p_utc_rule)(int64_t p_unix_time)) {
	_date_time_test_rule = p_utc_rule;
}
#endif // TESTS_ENABLED
