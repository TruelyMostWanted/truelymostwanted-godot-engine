/**************************************************************************/
/*  test_time_span.cpp                                                    */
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

TEST_FORCE_LINK(test_time_span)

#include "core/math/time_span.h"
#include "tests/test_tools.h"

namespace TestTimeSpan {

static constexpr int64_t SECOND = 1000000;
static constexpr int64_t MINUTE = 60 * SECOND;
static constexpr int64_t HOUR = 60 * MINUTE;
static constexpr int64_t DAY = 24 * HOUR;

static TimeSpan span_of(int64_t p_microseconds) {
	return TimeSpan::from_microseconds(p_microseconds);
}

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

// The call prints an error and leaves the duration at the expected number of microseconds.
#define CHECK_CHANGE_ERROR(m_start, m_call, m_expected) \
	{ \
		ErrorDetector detector; \
		TimeSpan span = span_of(m_start); \
		ERR_PRINT_OFF; \
		span.m_call; \
		ERR_PRINT_ON; \
		CHECK(span.total_microseconds == m_expected); \
		CHECK(detector.has_error); \
	}

// The call changes the duration to the expected number of microseconds without an error.
#define CHECK_CHANGE(m_start, m_call, m_expected) \
	{ \
		ErrorDetector detector; \
		TimeSpan span = span_of(m_start); \
		span.m_call; \
		CHECK(span.total_microseconds == m_expected); \
		CHECK_FALSE(detector.has_error); \
	}

TEST_CASE("[TimeSpan] REQ-1: create from units") {
	ErrorDetector errors;
	CHECK(TimeSpan().total_microseconds == 0);
	CHECK(TimeSpan(0, 1, 30, 0, 0).total_microseconds == 90 * MINUTE);
	CHECK(TimeSpan(0, 1, 30, 0, 0) == TimeSpan(0, 0, 90, 0, 0));
	CHECK(TimeSpan(2, 3, 5, 7, 42.5).total_microseconds == 2 * DAY + 3 * HOUR + 5 * MINUTE + 7 * SECOND + 42500);
	CHECK(TimeSpan(0, 1, -10, 0, 0).total_microseconds == 50 * MINUTE);
	CHECK(TimeSpan::from_days(1.5).total_microseconds == 36 * HOUR);
	CHECK(TimeSpan::from_hours(4).total_microseconds == 14400000000);
	CHECK(TimeSpan::from_minutes(90).total_microseconds == 90 * MINUTE);
	CHECK(TimeSpan::from_minutes(-10).total_microseconds == -10 * MINUTE);
	CHECK(TimeSpan::from_seconds(0.5).total_microseconds == 500000);
	CHECK(TimeSpan::from_milliseconds(2.4).total_microseconds == 2400);
	CHECK(TimeSpan::from_microseconds(2400).total_microseconds == 2400);
	// Half a microsecond is rounded away from zero, 62.5 and 7812.5 are exact as a `double`.
	CHECK(TimeSpan::from_milliseconds(0.0625).total_microseconds == 63);
	CHECK(TimeSpan::from_milliseconds(-0.0625).total_microseconds == -63);
	CHECK(TimeSpan::from_seconds(0.0078125).total_microseconds == 7813);
	CHECK(TimeSpan(0, 0, 0, 0, -0.0625).total_microseconds == -63);
	CHECK(TimeSpan::from_milliseconds(0.0004).total_microseconds == 0);
	CHECK_FALSE(errors.has_error);
	CHECK_ERROR(TimeSpan::from_minutes(Math::NaN), TimeSpan());
	CHECK_ERROR(TimeSpan(1, 0, 0, 0, Math::NaN), TimeSpan());
}

TEST_CASE("[TimeSpan] REQ-2, REQ-3, REQ-4: add, subtract, compare") {
	const TimeSpan hour = TimeSpan::from_hours(1);
	const TimeSpan late = TimeSpan::from_hours(-2);
	CHECK(hour + TimeSpan::from_minutes(30) == TimeSpan::from_minutes(90));
	CHECK(hour - TimeSpan::from_hours(3) == late);
	CHECK(-TimeSpan::from_hours(2) == late);
	CHECK(TimeSpan::from_minutes(60) == hour);
	CHECK_FALSE(TimeSpan::from_minutes(60) != hour);
	CHECK(late != hour);
	CHECK(late < TimeSpan());
	CHECK_FALSE(hour < TimeSpan::from_minutes(60));
	CHECK(hour <= TimeSpan::from_minutes(60));
	CHECK_FALSE(hour <= late);
	CHECK(hour > late);
	CHECK_FALSE(hour > TimeSpan::from_minutes(60));
	CHECK(hour >= TimeSpan::from_minutes(60));
	CHECK_FALSE(late >= hour);
}

TEST_CASE("[TimeSpan] REQ-5, REQ-6: read the parts and the whole duration") {
	const TimeSpan span(2, 3, 30, 15, 2.4);
	CHECK(span.get_days() == 2);
	CHECK(span.get_hours() == 3);
	CHECK(span.get_minutes() == 30);
	CHECK(span.get_seconds() == 15);
	CHECK(span.get_milliseconds() == 2);
	CHECK(span.get_microseconds() == 400);
	const TimeSpan late = TimeSpan::from_minutes(-150);
	CHECK(late.get_hours() == -2);
	CHECK(late.get_minutes() == -30);
	CHECK(TimeSpan::from_hours(36).get_total_days() == 1.5);
	CHECK(TimeSpan::from_minutes(90).get_total_hours() == 1.5);
	CHECK(TimeSpan::from_minutes(90).get_total_minutes() == 90.0);
	CHECK(TimeSpan::from_minutes(90).get_total_seconds() == 5400.0);
	CHECK(TimeSpan::from_milliseconds(2.4).get_total_milliseconds() == 2.4);
}

TEST_CASE("[TimeSpan] REQ-32: set one part") {
	const int64_t start = 2 * DAY + 3 * HOUR + 30 * MINUTE;
	CHECK_CHANGE(start, set_days(int64_t(4)), 4 * DAY + 3 * HOUR + 30 * MINUTE);
	CHECK_CHANGE(start, set_hours(int64_t(30)), 3 * DAY + 6 * HOUR + 30 * MINUTE);
	CHECK_CHANGE(70 * MINUTE, set_minutes(int64_t(90)), 150 * MINUTE);
	CHECK_CHANGE(70 * SECOND, set_seconds(int64_t(90)), 150 * SECOND);
	CHECK_CHANGE(2400, set_milliseconds(int64_t(1500)), 1500400);
	CHECK_CHANGE(2400, set_microseconds(int64_t(1500)), 3500);
	CHECK_CHANGE(70 * MINUTE, set_minutes(int64_t(-10)), 50 * MINUTE);
	CHECK_CHANGE(-150 * MINUTE, set_hours(int64_t(-3)), -210 * MINUTE);
	CHECK_CHANGE(-150 * MINUTE, set_hours(int64_t(3)), 150 * MINUTE);
	CHECK_CHANGE(0, set_hours(1.5), HOUR);
	CHECK_CHANGE(0, set_microseconds(-1.5), -1);
	CHECK_CHANGE(INT64_MAX, set_days(int64_t(106751991)), INT64_MAX);
	CHECK_CHANGE(INT64_MIN, set_microseconds(int64_t(-808)), INT64_MIN);
	// Around 2^63, where a `double` stops to fit into 64 bits.
	CHECK_CHANGE(0, set_microseconds(9223372036854774784.0), 9223372036854774784);
	CHECK_CHANGE(0, set_microseconds(-9223372036854775808.0), INT64_MIN);
	CHECK_CHANGE_ERROR(0, set_microseconds(9223372036854775808.0), INT64_MAX);
	CHECK_CHANGE_ERROR(start, set_hours(Math::NaN), start);
	CHECK_CHANGE_ERROR(start, set_hours(Math::INF), INT64_MAX);
	CHECK_CHANGE_ERROR(start, set_hours(-1e300), INT64_MIN);
	CHECK_CHANGE_ERROR(start, set_days(INT64_MAX), INT64_MAX);
	CHECK_CHANGE_ERROR(INT64_MAX, set_microseconds(int64_t(808)), INT64_MAX);
}

TEST_CASE("[TimeSpan] add_ and subtract_ change the duration itself") {
	CHECK_CHANGE(DAY, add_days(2), 3 * DAY);
	CHECK_CHANGE(30 * MINUTE, add_hours(1), 90 * MINUTE);
	CHECK_CHANGE(90 * MINUTE, add_minutes(10), 100 * MINUTE);
	CHECK_CHANGE(MINUTE, add_seconds(30), 90 * SECOND);
	CHECK_CHANGE(SECOND, add_milliseconds(500), 1500000);
	CHECK_CHANGE(2000, add_microseconds(400), 2400);
	CHECK_CHANGE(3 * DAY, subtract_days(2), DAY);
	CHECK_CHANGE(HOUR, subtract_hours(3), -2 * HOUR);
	CHECK_CHANGE(90 * MINUTE, subtract_minutes(10), 80 * MINUTE);
	CHECK_CHANGE(90 * SECOND, subtract_seconds(30), MINUTE);
	CHECK_CHANGE(1500000, subtract_milliseconds(500), SECOND);
	CHECK_CHANGE(2400, subtract_microseconds(400), 2000);
	CHECK_CHANGE(0, add_milliseconds(0.0625), 63);
	CHECK_CHANGE(0, subtract_milliseconds(0.0625), -63);
	CHECK_CHANGE(INT64_MAX, add_days(0), INT64_MAX);
	CHECK_CHANGE(INT64_MIN, subtract_microseconds(0), INT64_MIN);
	CHECK_CHANGE_ERROR(HOUR, add_minutes(-10), HOUR);
	CHECK_CHANGE_ERROR(HOUR, add_seconds(Math::NaN), HOUR);
	CHECK_CHANGE_ERROR(HOUR, add_microseconds(-1), HOUR);
	CHECK_CHANGE_ERROR(HOUR, subtract_minutes(-10), HOUR);
	CHECK_CHANGE_ERROR(HOUR, subtract_days(Math::NaN), HOUR);
	CHECK_CHANGE_ERROR(HOUR, subtract_microseconds(-1), HOUR);
	CHECK_CHANGE_ERROR(-2 * HOUR, add_days(Math::INF), INT64_MAX);
	CHECK_CHANGE_ERROR(2 * HOUR, subtract_days(Math::INF), INT64_MIN);
	CHECK_CHANGE_ERROR(INT64_MAX, add_microseconds(1), INT64_MAX);
	CHECK_CHANGE_ERROR(INT64_MIN, subtract_microseconds(1), INT64_MIN);
}

TEST_CASE("[TimeSpan] REQ-15: out of range stays at the largest or smallest value") {
	const TimeSpan largest = span_of(INT64_MAX);
	const TimeSpan smallest = span_of(INT64_MIN);
	const TimeSpan one = span_of(1);
	CHECK_ERROR(largest + one, largest);
	CHECK_ERROR(largest + largest, largest);
	CHECK_ERROR(smallest - one, smallest);
	CHECK_ERROR(smallest + smallest, smallest);
	CHECK_ERROR(smallest - largest, smallest);
	CHECK_ERROR(TimeSpan() - smallest, largest);
	CHECK_ERROR(-smallest, largest);
	CHECK_ERROR(TimeSpan::from_hours(Math::INF), largest);
	CHECK_ERROR(TimeSpan::from_hours(-Math::INF), smallest);
	CHECK_ERROR(TimeSpan::from_days(106751992), largest);
	CHECK_ERROR(TimeSpan::from_milliseconds(9223372036854775.808), largest); // 2^63 microseconds.
	CHECK_ERROR(TimeSpan(INT64_MAX, 0, 0, 0, 0), largest);
	CHECK_ERROR(TimeSpan(0, 0, 0, 0, -1e300), smallest);

	ErrorDetector errors;
	CHECK(-largest == span_of(-INT64_MAX));
	CHECK(span_of(-1) - smallest == largest);
	CHECK(largest + smallest == span_of(-1));
	CHECK(TimeSpan::from_days(-106751991).total_microseconds == -106751991 * DAY);
	CHECK(TimeSpan::from_milliseconds(-9223372036854775.808) == smallest);
	// Only the sum counts: these days alone are out of range.
	CHECK(TimeSpan(106751992, -24, 0, 0, 0).total_microseconds == 106751991 * DAY);
	CHECK(TimeSpan(200000000, 0, 0, 0, -17280000000000000.0) == TimeSpan());
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[TimeSpan] REQ-7, REQ-11, REQ-14, REQ-16, REQ-18: fixed text and back") {
	const struct {
		int64_t microseconds;
		const char *text;
	} samples[] = {
		{ 0, "00:00:00" },
		{ 90 * MINUTE, "01:30:00" },
		{ 2 * DAY + 3 * HOUR + 30 * MINUTE, "2.03:30:00" },
		{ 2400, "00:00:00.002400" },
		{ -2 * HOUR, "-02:00:00" },
		{ INT64_MAX, "106751991.04:00:54.775807" },
		{ INT64_MIN, "-106751991.04:00:54.775808" },
	};
	ErrorDetector errors;
	for (const auto &sample : samples) {
		CHECK(span_of(sample.microseconds).to_text() == sample.text);
		CHECK(TimeSpan::from_text(sample.text).total_microseconds == sample.microseconds);
	}
	CHECK(TimeSpan::from_text("  4:0:0 ") == TimeSpan::from_hours(4));
	CHECK(TimeSpan::from_text("00:00:00.5").total_microseconds == 500000);
	CHECK(TimeSpan::from_text("00:00:00.0000019").total_microseconds == 1);
	CHECK_FALSE(errors.has_error);

	for (const char *text : { "4 hours", "04:00", "24:00:00", "", "-", "00:60:00", "00:00:60", "001:00:00", "1.:00:00", ".01:00:00", "+01:00:00", "- 01:00:00", "01:00:00.", "01:00:00.12345678", "01:00:00x", "99999999999999999999:00:00" }) {
		INFO(text);
		CHECK_ERROR(TimeSpan::from_text(text), TimeSpan());
	}
	CHECK_ERROR(TimeSpan::from_text("106751991.04:00:54.775808"), span_of(INT64_MAX));
	CHECK_ERROR(TimeSpan::from_text("-106751991.04:00:54.775809"), span_of(INT64_MIN));
	CHECK_ERROR(TimeSpan::from_text("99999999999999999999.00:00:00"), span_of(INT64_MAX));
}

TEST_CASE("[TimeSpan] REQ-12, REQ-13, REQ-17: own format") {
	const TimeSpan span(2, 3, 5, 7, 42);
	const struct {
		TimeSpan span;
		const char *format;
		const char *text;
	} samples[] = {
		{ TimeSpan::from_hours(4), "hh:mm", "04:00" },
		{ TimeSpan(0, 0, 1, 23, 456), "mm:ss.fff", "01:23.456" },
		{ TimeSpan(0, 0, 1, 23, 456), "mm\\:ss\\.fff", "01:23.456" },
		{ TimeSpan::from_hours(-2), "hh:mm", "-02:00" },
		{ span, "d ddd h hh m mm s ss", "2 002 3 03 5 05 7 07" },
		{ span, "dddddddd", "00000002" },
		{ span, "fff fffffff", "042 0420000" },
		{ span, "FFF FF FFFFFFF", "042 04 042" },
		{ span, "h' h 'mm' min'", "3 h 05 min" },
		{ span, "h\" h \"mm\\m", "3 h 05m" },
		{ span, "%h", "3" },
		{ span, "[h]_-1", "[3]_-1" },
		{ span, "c", "2.03:05:07.042000" },
		{ span, "", "2.03:05:07.042000" },
		{ TimeSpan(2, 4, 0, 0, 0), "hh:mm", "04:00" },
		{ TimeSpan::from_seconds(1.999), "ss", "01" },
		{ span_of(INT64_MIN), "d.hh:mm:ss.ffffff", "-106751991.04:00:54.775808" },
	};
	ErrorDetector errors;
	for (const auto &sample : samples) {
		INFO(sample.format);
		CHECK(sample.span.format(sample.format) == sample.text);
	}
	CHECK_FALSE(errors.has_error);

	for (const char *format : { "hh:xx", "HH", "hhh", "mmm", "sss", "ddddddddd", "ffffffff", "FFFFFFFF", "hh 'open", "hh \"open", "hh'" }) {
		INFO(format);
		CHECK_ERROR(TimeSpan::from_hours(4).format(format), String("04:00:00"));
	}
}

} // namespace TestTimeSpan
