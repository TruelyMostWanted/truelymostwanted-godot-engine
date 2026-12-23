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

#include "core/io/data_layout_column.h"
#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/marshalls.h"
#include "core/io/packed_data_container.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_tree_mapper_internal.h"
#include "core/math/math_fieldwise.h"
#include "core/math/time_span.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"
#include "core/variant/typed_dictionary.h"
#include "core/variant/variant_internal.h"
#include "core/variant/variant_utility.h"
#include "scene/main/multiplayer_api.h"
#include "scene/resources/animation.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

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

// Everything below goes through `Variant`, the way scripts and extensions use a TimeSpan.

static Variant construct_span(const Array &p_arguments) {
	LocalVector<const Variant *> pointers;
	for (int i = 0; i < p_arguments.size(); i++) {
		pointers.push_back(&p_arguments[i]);
	}
	Variant result;
	Callable::CallError error;
	Variant::construct(Variant::TIME_SPAN, result, pointers.ptr(), pointers.size(), error);
	CHECK(error.error == Callable::CallError::CALL_OK);
	return result;
}

static Variant call_static(const StringName &p_method, const Variant &p_argument) {
	const Variant *arguments[] = { &p_argument };
	Variant result;
	Callable::CallError error;
	Variant::call_static(Variant::TIME_SPAN, p_method, arguments, 1, result, error);
	CHECK(error.error == Callable::CallError::CALL_OK);
	return result;
}

static Variant get_part(const Variant &p_span, const StringName &p_member) {
	bool valid = false;
	const Variant result = p_span.get_named(p_member, valid);
	CHECK(valid);
	return result;
}

static bool set_part(Variant &r_span, const StringName &p_member, const Variant &p_value) {
	bool valid = false;
	r_span.set_named(p_member, p_value, valid);
	return valid;
}

static Variant evaluate(Variant::Operator p_operator, const Variant &p_left, const Variant &p_right) {
	Variant result;
	bool valid = false;
	Variant::evaluate(p_operator, p_left, p_right, result, valid);
	CHECK(valid);
	return result;
}

TEST_CASE("[TimeSpan] Variant: type, copy, text, zero and hash") {
	const Variant hour = TimeSpan::from_hours(1);
	CHECK(hour.get_type() == Variant::TIME_SPAN);
	CHECK(Variant::get_type_name(Variant::TIME_SPAN) == "TimeSpan");
	CHECK(Variant::get_type_by_name("TimeSpan") == Variant::TIME_SPAN);
	CHECK(hour.operator TimeSpan() == TimeSpan::from_hours(1));
	CHECK(Variant(5).operator TimeSpan() == TimeSpan());
	CHECK(VariantInternal::get_opaque_pointer(&hour) == VariantInternal::get_time_span(&hour));

	Variant copy;
	copy = hour; // From another type.
	CHECK(copy.operator TimeSpan() == TimeSpan::from_hours(1));
	copy = Variant(TimeSpan::from_hours(2)); // Over another TimeSpan.
	CHECK(copy.operator TimeSpan() == TimeSpan::from_hours(2));
	CHECK(hour.operator TimeSpan() == TimeSpan::from_hours(1));
	CHECK(Variant(hour).operator TimeSpan() == TimeSpan::from_hours(1));

	CHECK(hour.stringify() == "01:00:00");
	CHECK(String(Variant(span_of(2400))) == "00:00:00.002400");
	CHECK(evaluate(Variant::OP_MODULE, "%s left", hour) == Variant("01:00:00 left"));

	CHECK(Variant(TimeSpan()).is_zero());
	CHECK_FALSE(Variant(TimeSpan()).booleanize());
	CHECK_FALSE(hour.is_zero());
	CHECK(hour.booleanize());
	CHECK(Variant(span_of(-1)).booleanize());
	copy.zero();
	CHECK(copy.get_type() == Variant::TIME_SPAN);
	CHECK(copy.is_zero());

	CHECK(hour.hash() == Variant(TimeSpan::from_minutes(60)).hash());
	CHECK(hour.hash() != Variant(TimeSpan::from_hours(2)).hash());
	CHECK(hour.hash() != 0);
	CHECK(hour.hash_compare(TimeSpan::from_minutes(60)));
	CHECK_FALSE(hour.hash_compare(TimeSpan::from_hours(2)));
}

TEST_CASE("[TimeSpan] Variant: is_array() is true for the list types only") {
	CHECK_FALSE(Variant(TimeSpan()).is_array());
	CHECK_FALSE(Variant(TimeSpan::from_hours(1)).is_array());

	for (int i = 0; i < Variant::VARIANT_MAX; i++) {
		const Variant::Type type = Variant::Type(i);
		const String type_name = Variant::get_type_name(type);
		CAPTURE(type_name);
		Variant value;
		Callable::CallError error;
		Variant::construct(type, value, nullptr, 0, error);
		REQUIRE(error.error == Callable::CallError::CALL_OK);
		REQUIRE(value.get_type() == type);
		// "Array", "PackedByteArray" to "PackedVector4Array".
		CHECK(value.is_array() == type_name.ends_with("Array"));
	}
}

TEST_CASE("[TimeSpan] Variant: typeof(), type_string() and type_convert()") {
	const Variant hour = TimeSpan::from_hours(1);
	const Variant type = Variant::TIME_SPAN;
	const Variant *arguments[] = { &hour, &type };
	Variant result;
	Callable::CallError error;
	Variant::call_utility_function("typeof", &result, arguments, 1, error);
	CHECK(result == Variant(Variant::TIME_SPAN));
	Variant::call_utility_function("type_string", &result, arguments + 1, 1, error);
	CHECK(result == Variant("TimeSpan"));
	Variant::call_utility_function("type_convert", &result, arguments, 2, error);
	CHECK(result == hour);
}

TEST_CASE("[TimeSpan] Variant: REQ-1: constructors and from_ methods") {
	ErrorDetector errors;
	CHECK(Variant::get_constructor_count(Variant::TIME_SPAN) == 3);
	CHECK(construct_span(Array()) == Variant(TimeSpan()));
	CHECK(construct_span({ TimeSpan::from_hours(4) }) == Variant(TimeSpan::from_hours(4)));
	CHECK(construct_span({ 0, 1, 30, 0, 0 }) == Variant(TimeSpan::from_minutes(90)));
	CHECK(construct_span({ 2, 3, 5, 7, 42.5 }) == Variant(TimeSpan(2, 3, 5, 7, 42.5)));

	CHECK(call_static("from_days", 1.5) == Variant(TimeSpan::from_hours(36)));
	CHECK(call_static("from_hours", 4) == Variant(TimeSpan::from_hours(4)));
	CHECK(call_static("from_minutes", 90) == Variant(TimeSpan::from_minutes(90)));
	CHECK(call_static("from_seconds", 0.5) == Variant(span_of(500000)));
	CHECK(call_static("from_milliseconds", 2.4) == Variant(span_of(2400)));
	CHECK(call_static("from_microseconds", 2400) == Variant(span_of(2400)));
	CHECK(call_static("from_text", "2.03:30:00") == Variant(TimeSpan(2, 3, 30, 0, 0)));
	CHECK_FALSE(errors.has_error);
	CHECK_ERROR(call_static("from_minutes", Math::NaN), Variant(TimeSpan()));
}

TEST_CASE("[TimeSpan] Variant: REQ-2, REQ-3, REQ-4: operators") {
	const Variant hour = TimeSpan::from_hours(1);
	const Variant minutes = TimeSpan::from_minutes(30);
	const Variant late = TimeSpan::from_hours(-2);
	CHECK(evaluate(Variant::OP_ADD, hour, minutes) == Variant(TimeSpan::from_minutes(90)));
	CHECK(evaluate(Variant::OP_SUBTRACT, hour, TimeSpan::from_hours(3)) == late);
	CHECK(evaluate(Variant::OP_NEGATE, TimeSpan::from_hours(2), Variant()) == late);
	CHECK(evaluate(Variant::OP_EQUAL, hour, TimeSpan::from_minutes(60)) == Variant(true));
	CHECK(evaluate(Variant::OP_NOT_EQUAL, hour, minutes) == Variant(true));
	CHECK(evaluate(Variant::OP_LESS, late, TimeSpan()) == Variant(true));
	CHECK(evaluate(Variant::OP_LESS_EQUAL, hour, minutes) == Variant(false));
	CHECK(evaluate(Variant::OP_GREATER, hour, minutes) == Variant(true));
	CHECK(evaluate(Variant::OP_GREATER_EQUAL, late, hour) == Variant(false));
	CHECK(evaluate(Variant::OP_NOT, TimeSpan(), Variant()) == Variant(true));
	CHECK(evaluate(Variant::OP_NOT, hour, Variant()) == Variant(false));

	// Without an error, as the class page says.
	CHECK(evaluate(Variant::OP_EQUAL, hour, Variant()) == Variant(false));
	CHECK(evaluate(Variant::OP_EQUAL, Variant(), hour) == Variant(false));
	CHECK(evaluate(Variant::OP_NOT_EQUAL, hour, Variant()) == Variant(true));
	CHECK(evaluate(Variant::OP_NOT_EQUAL, Variant(), hour) == Variant(true));

	// The result may be written over an operand: `span += minutes`.
	Variant span = hour;
	bool valid = false;
	Variant::evaluate(Variant::OP_ADD, span, minutes, span, valid);
	CHECK(valid);
	CHECK(span == Variant(TimeSpan::from_minutes(90)));

	// A loose number has no unit.
	Variant result;
	Variant::evaluate(Variant::OP_ADD, hour, 5, result, valid);
	CHECK_FALSE(valid);
}

TEST_CASE("[TimeSpan] Variant: REQ-5, REQ-6: members") {
	const Variant span = TimeSpan(2, 3, 30, 15, 2.4);
	CHECK(get_part(span, "days") == Variant(2));
	CHECK(get_part(span, "hours") == Variant(3));
	CHECK(get_part(span, "minutes") == Variant(30));
	CHECK(get_part(span, "seconds") == Variant(15));
	CHECK(get_part(span, "milliseconds") == Variant(2));
	CHECK(get_part(span, "microseconds") == Variant(400));
	const Variant minutes = TimeSpan::from_minutes(90);
	CHECK(get_part(TimeSpan::from_hours(36), "total_days") == Variant(1.5));
	CHECK(get_part(minutes, "total_hours") == Variant(1.5));
	CHECK(get_part(minutes, "total_minutes") == Variant(90.0));
	CHECK(get_part(minutes, "total_seconds") == Variant(5400.0));
	CHECK(get_part(span_of(2400), "total_milliseconds") == Variant(2.4));
	CHECK(get_part(span_of(2400), "total_microseconds") == Variant(2400));
	CHECK(Variant::get_member_count(Variant::TIME_SPAN) == 12);
}

TEST_CASE("[TimeSpan] Variant: REQ-32: set a part, a total_ member is read-only") {
	Variant span = TimeSpan::from_minutes(70);
	CHECK(set_part(span, "minutes", 90));
	CHECK(span == Variant(TimeSpan::from_minutes(150)));
	CHECK(set_part(span, "hours", 1.5)); // The fraction is cut off.
	CHECK(span == Variant(TimeSpan::from_minutes(90)));
	CHECK_FALSE(set_part(span, "hours", "4"));
	CHECK(span == Variant(TimeSpan::from_minutes(90)));
	CHECK_ERROR(set_part(span, "hours", Math::NaN), true);
	CHECK(span == Variant(TimeSpan::from_minutes(90)));

	for (const char *member : { "total_days", "total_hours", "total_minutes", "total_seconds", "total_milliseconds", "total_microseconds" }) {
		INFO(member);
		const bool whole = Variant::get_member_type(Variant::TIME_SPAN, member) == Variant::INT;
		const Variant value = whole ? Variant(5) : Variant(5.0);
		CHECK_ERROR(set_part(span, member, value), true);

		ErrorDetector validated;
		ERR_PRINT_OFF;
		Variant::get_member_validated_setter(Variant::TIME_SPAN, member)(&span, &value);
		ERR_PRINT_ON;
		CHECK(validated.has_error);

		ErrorDetector pointer;
		ERR_PRINT_OFF;
		Variant::get_member_ptr_setter(Variant::TIME_SPAN, member)(VariantInternal::get_opaque_pointer(&span), VariantInternal::get_opaque_pointer(&value));
		ERR_PRINT_ON;
		CHECK(pointer.has_error);
		CHECK(span == Variant(TimeSpan::from_minutes(90)));
	}
}

TEST_CASE("[TimeSpan] Variant: REQ-7: methods") {
	Variant span = TimeSpan::from_minutes(90);
	CHECK(span.call("to_text") == Variant("01:30:00"));
	CHECK(span.call("format", "h' h 'mm' min'") == Variant("1 h 30 min"));

	const struct {
		const char *unit;
		int64_t microseconds;
	} units[] = { { "days", DAY }, { "hours", HOUR }, { "minutes", MINUTE }, { "seconds", SECOND }, { "milliseconds", 1000 }, { "microseconds", 1 } };
	for (const auto &unit : units) {
		INFO(unit.unit);
		for (const char *verb : { "add_", "subtract_" }) {
			const String method = String(verb) + unit.unit;
			const bool add = method.begins_with("add_");
			span = TimeSpan::from_minutes(90);
			CHECK(span.call(method, 2) == Variant());
			CHECK(span == Variant(span_of(90 * MINUTE + (add ? 2 : -2) * unit.microseconds)));
			CHECK_FALSE(Variant::is_builtin_method_const(Variant::TIME_SPAN, method));
#ifdef DEBUG_ENABLED // Else every name is `arg1`.
			CHECK(Variant::get_builtin_method_argument_name(Variant::TIME_SPAN, method, 0) == unit.unit);
#endif // DEBUG_ENABLED
		}
		const String create = String("from_") + unit.unit;
		CHECK(Variant::is_builtin_method_static(Variant::TIME_SPAN, create));
#ifdef DEBUG_ENABLED
		CHECK(Variant::get_builtin_method_argument_name(Variant::TIME_SPAN, create, 0) == unit.unit);
#endif // DEBUG_ENABLED
	}
#ifdef DEBUG_ENABLED
	CHECK(Variant::get_builtin_method_argument_name(Variant::TIME_SPAN, "from_text", 0) == "text");
	CHECK(Variant::get_builtin_method_argument_name(Variant::TIME_SPAN, "format", 0) == "format");
#endif // DEBUG_ENABLED
	CHECK(Variant::get_builtin_method_count(Variant::TIME_SPAN) == 21);
}

TEST_CASE("[TimeSpan] Variant: Dictionary and Array") {
	Dictionary prices;
	prices[TimeSpan::from_hours(1)] = 10;
	prices[TimeSpan::from_minutes(60)] = 20;
	prices[TimeSpan::from_hours(2)] = 30;
	CHECK(prices.size() == 2);
	CHECK(prices[TimeSpan::from_hours(1)] == Variant(20));
	CHECK(evaluate(Variant::OP_IN, TimeSpan::from_minutes(120), prices) == Variant(true));
	CHECK(evaluate(Variant::OP_IN, TimeSpan::from_hours(3), prices) == Variant(false));

	Array spans = { TimeSpan::from_hours(2), TimeSpan::from_hours(-1), TimeSpan::from_minutes(5) };
	CHECK(evaluate(Variant::OP_IN, TimeSpan::from_minutes(120), spans) == Variant(true));
	CHECK(evaluate(Variant::OP_IN, TimeSpan::from_hours(3), spans) == Variant(false));
	spans.sort();
	CHECK(spans == Array({ TimeSpan::from_hours(-1), TimeSpan::from_minutes(5), TimeSpan::from_hours(2) }));
}

// The number of the type in saved data, it never changes (#972).
static constexpr int STORED_TYPE = 128;

struct SavedSpan {
	int64_t microseconds;
	const char *text; // In `.tscn`, `.tres` and `var_to_str()`.
	const char *json; // `args` of `JSON.from_native()`.
};

static const SavedSpan saved_spans[] = {
	{ 0, "TimeSpan(0, 0, 0, 0, 0)", "[0,0,0,0,0.0]" },
	{ 4 * HOUR, "TimeSpan(0, 4, 0, 0, 0)", "[0,4,0,0,0.0]" },
	{ -2 * HOUR, "TimeSpan(0, -2, 0, 0, 0)", "[0,-2,0,0,0.0]" },
	{ 2400, "TimeSpan(0, 0, 0, 0, 2.4)", "[0,0,0,0,2.4]" },
	{ INT64_MAX, "TimeSpan(106751991, 4, 0, 54, 775.807)", "[106751991,4,0,54,775.807]" },
	{ INT64_MIN, "TimeSpan(-106751991, -4, 0, -54, -775.808)", "[-106751991,-4,0,-54,-775.808]" },
};

static Array saved_array() {
	Array spans;
	for (const SavedSpan &saved : saved_spans) {
		spans.push_back(span_of(saved.microseconds));
	}
	return spans;
}

static Dictionary saved_dictionary() {
	Dictionary spans;
	spans["wait_time"] = span_of(2400);
	spans[span_of(4 * HOUR)] = saved_array();
	return spans;
}

static void check_typed(const Variant &p_array, const Variant &p_dictionary) {
	REQUIRE(p_array.get_type() == Variant::ARRAY);
	CHECK(Array(p_array).get_typed_builtin() == uint32_t(Variant::TIME_SPAN));
	CHECK(Array(p_array) == saved_array());
	REQUIRE(p_dictionary.get_type() == Variant::DICTIONARY);
	const Dictionary dictionary = p_dictionary;
	CHECK(dictionary.get_typed_key_builtin() == uint32_t(Variant::TIME_SPAN));
	CHECK(dictionary.get_typed_value_builtin() == uint32_t(Variant::TIME_SPAN));
	CHECK(dictionary[span_of(HOUR)] == Variant(span_of(2400)));
}

static TypedArray<TimeSpan> typed_array() {
	return TypedArray<TimeSpan>(saved_array());
}

static TypedDictionary<TimeSpan, TimeSpan> typed_dictionary() {
	TypedDictionary<TimeSpan, TimeSpan> spans;
	spans[span_of(HOUR)] = span_of(2400);
	return spans;
}

TEST_CASE("[TimeSpan] REQ-9: text of .tscn, .tres and var_to_str()") {
	for (const SavedSpan &saved : saved_spans) {
		INFO(saved.text);
		CHECK(VariantUtilityFunctions::var_to_str(span_of(saved.microseconds)) == saved.text);
		CHECK(VariantUtilityFunctions::str_to_var(saved.text) == Variant(span_of(saved.microseconds)));
	}
	CHECK(VariantUtilityFunctions::str_to_var("TimeSpan(0, 0, 90, 0, 0)") == Variant(span_of(90 * MINUTE)));

	CHECK(VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(saved_array())) == Variant(saved_array()));
	CHECK(VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(saved_dictionary())) == Variant(saved_dictionary()));
	const String array_text = VariantUtilityFunctions::var_to_str(typed_array());
	CHECK(array_text.begins_with("Array[TimeSpan]([TimeSpan(0, 0, 0, 0, 0), "));
	check_typed(VariantUtilityFunctions::str_to_var(array_text), VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(typed_dictionary())));

	ERR_PRINT_OFF;
	CHECK(VariantUtilityFunctions::str_to_var("TimeSpan(0, 4, 0, 0)") == Variant());
	CHECK(VariantUtilityFunctions::str_to_var("TimeSpan(\"04:00:00\")") == Variant());
	ERR_PRINT_ON;
}

TEST_CASE("[TimeSpan] A number too large in a .tscn stays at the largest or smallest value") {
	ERR_PRINT_OFF;
	for (const char *text : { "TimeSpan(1e300, 0, 0, 0, 0)", "TimeSpan(0, 1e30, 0, 0, 0)", "TimeSpan(0, 0, inf, 0, 0)", "TimeSpan(0, 0, 0, 1e19, 0)", "TimeSpan(0, 0, 0, 0, 1e300)" }) {
		CAPTURE(text);
		CHECK(VariantUtilityFunctions::str_to_var(text) == Variant(span_of(INT64_MAX)));
		CHECK(VariantUtilityFunctions::str_to_var(String(text).replace("1e", "-1e").replace("inf", "inf_neg")) == Variant(span_of(INT64_MIN)));
	}
	CHECK(VariantUtilityFunctions::str_to_var("TimeSpan(nan, 4, 0, 0, 0)") == Variant(TimeSpan()));
	ERR_PRINT_ON;
}

TEST_CASE("[TimeSpan] REQ-9: var_to_bytes() stores the number 128 and 8 bytes") {
	for (const SavedSpan &saved : saved_spans) {
		INFO(saved.text);
		const PackedByteArray bytes = VariantUtilityFunctions::var_to_bytes(span_of(saved.microseconds));
		REQUIRE(bytes.size() == 12);
		CHECK(decode_uint32(bytes.ptr()) == uint32_t(STORED_TYPE));
		CHECK(int64_t(decode_uint64(bytes.ptr() + 4)) == saved.microseconds);
		CHECK(VariantUtilityFunctions::bytes_to_var(bytes) == Variant(span_of(saved.microseconds)));
	}
	CHECK(VariantUtilityFunctions::bytes_to_var(VariantUtilityFunctions::var_to_bytes(saved_array())) == Variant(saved_array()));
	CHECK(VariantUtilityFunctions::bytes_to_var(VariantUtilityFunctions::var_to_bytes(saved_dictionary())) == Variant(saved_dictionary()));

	PackedByteArray array_bytes = VariantUtilityFunctions::var_to_bytes(typed_array());
	const PackedByteArray dictionary_bytes = VariantUtilityFunctions::var_to_bytes(typed_dictionary());
	CHECK(decode_uint32(array_bytes.ptr() + 4) == uint32_t(STORED_TYPE));
	CHECK(decode_uint32(dictionary_bytes.ptr() + 4) == uint32_t(STORED_TYPE));
	CHECK(decode_uint32(dictionary_bytes.ptr() + 8) == uint32_t(STORED_TYPE));
	check_typed(VariantUtilityFunctions::bytes_to_var(array_bytes), VariantUtilityFunctions::bytes_to_var(dictionary_bytes));

	// The number inside the engine can change, so it is refused in saved data, as every unknown number.
	// The next number after 128 is the one of `DateTime`.
	PackedByteArray bytes = VariantUtilityFunctions::var_to_bytes(span_of(4 * HOUR));
	Variant result;
	ERR_PRINT_OFF;
	CHECK(decode_variant(result, bytes.ptr(), bytes.size() - 1) == ERR_INVALID_DATA);
	for (int number : { int(Variant::TIME_SPAN), int(Variant::VARIANT_MAX), STORED_TYPE - 1, STORED_TYPE + 2 }) {
		INFO(number);
		encode_uint32(number, bytes.ptrw());
		CHECK(decode_variant(result, bytes.ptr(), bytes.size()) == ERR_INVALID_DATA);
		encode_uint32(number, array_bytes.ptrw() + 4);
		CHECK(decode_variant(result, array_bytes.ptr(), array_bytes.size()) == ERR_INVALID_DATA);
	}
	ERR_PRINT_ON;
}

TEST_CASE("[TimeSpan] REQ-9: saved resources have the same duration after loading") {
	Ref<Resource> chest;
	chest.instantiate();
	for (int i = 0; i < int(std_size(saved_spans)); i++) {
		chest->set_meta("span_" + itos(i), span_of(saved_spans[i].microseconds));
	}
	chest->set_meta("list", saved_array());
	chest->set_meta("dictionary", saved_dictionary());

	const String text_path = TestUtils::get_temp_path("time_span_2081.tres");
	const String binary_path = TestUtils::get_temp_path("time_span_2081.res");
	for (const String &path : { text_path, binary_path }) {
		INFO(path);
		REQUIRE(ResourceSaver::save(chest, path) == OK);
		const Ref<Resource> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		for (int i = 0; i < int(std_size(saved_spans)); i++) {
			CHECK(loaded->get_meta("span_" + itos(i)) == Variant(span_of(saved_spans[i].microseconds)));
		}
		CHECK(loaded->get_meta("list") == Variant(saved_array()));
		CHECK(loaded->get_meta("dictionary") == Variant(saved_dictionary()));
	}
	CHECK(FileAccess::get_file_as_string(text_path).contains("metadata/span_1 = TimeSpan(0, 4, 0, 0, 0)\n"));

	// The number 128, then 4 hours.
	const PackedByteArray expected = VariantUtilityFunctions::var_to_bytes(span_of(4 * HOUR));
	const PackedByteArray file = FileAccess::get_file_as_bytes(binary_path);
	bool found = false;
	for (int64_t i = 0; i + expected.size() <= file.size() && !found; i++) {
		found = memcmp(file.ptr() + i, expected.ptr(), expected.size()) == 0;
	}
	CHECK(found);
}

TEST_CASE("[TimeSpan] JSON.from_native() and JSON.to_native()") {
	for (const SavedSpan &saved : saved_spans) {
		INFO(saved.text);
		const String text = JSON::stringify(JSON::from_native(span_of(saved.microseconds)), "", false);
		CHECK(text == vformat(R"({"type":"TimeSpan","args":%s})", saved.json));
		CHECK(JSON::to_native(JSON::parse_string(text)) == Variant(span_of(saved.microseconds)));
	}
	CHECK(JSON::to_native(JSON::from_native(saved_array())) == Variant(saved_array()));
	CHECK(JSON::to_native(JSON::from_native(saved_dictionary())) == Variant(saved_dictionary()));
	check_typed(JSON::to_native(JSON::from_native(typed_array())), JSON::to_native(JSON::from_native(typed_dictionary())));

	ERR_PRINT_OFF;
	CHECK(JSON::to_native(JSON::parse_string(R"({"type":"TimeSpan","args":[0,4,0,0]})")) == Variant());
	ERR_PRINT_ON;
}

TEST_CASE("[TimeSpan] A remote call sends one byte for the type and 8 bytes") {
	for (const SavedSpan &saved : saved_spans) {
		INFO(saved.text);
		int length = 0;
		REQUIRE(MultiplayerAPI::encode_and_compress_variant(span_of(saved.microseconds), nullptr, length, false) == OK);
		REQUIRE(length == 9);
		uint8_t bytes[9] = {};
		REQUIRE(MultiplayerAPI::encode_and_compress_variant(span_of(saved.microseconds), bytes, length, false) == OK);
		Variant result;
		int read = 0;
		CHECK(MultiplayerAPI::decode_and_decompress_variant(result, bytes, length, &read, false) == OK);
		CHECK(read == 9);
		CHECK(result == Variant(span_of(saved.microseconds)));
		ERR_PRINT_OFF;
		CHECK(MultiplayerAPI::decode_and_decompress_variant(result, bytes, 8, &read, false) == ERR_INVALID_DATA);
		ERR_PRINT_ON;
	}

	// Several arguments in a row, also a duration inside of a list.
	const Variant arguments[] = { 1, span_of(-2 * HOUR), "chest", saved_array(), span_of(2400), true };
	const int count = int(std_size(arguments));
	LocalVector<const Variant *> pointers;
	for (const Variant &argument : arguments) {
		pointers.push_back(&argument);
	}
	int length = 0;
	REQUIRE(MultiplayerAPI::encode_and_compress_variants(pointers.ptr(), count, nullptr, length) == OK);
	PackedByteArray bytes;
	bytes.resize(length);
	REQUIRE(MultiplayerAPI::encode_and_compress_variants(pointers.ptr(), count, bytes.ptrw(), length) == OK);
	Vector<Variant> results;
	results.resize(count);
	int read = 0;
	REQUIRE(MultiplayerAPI::decode_and_decompress_variants(results, bytes.ptr(), bytes.size(), read) == OK);
	CHECK(read == length);
	for (int i = 0; i < count; i++) {
		INFO(i);
		CHECK(results[i] == arguments[i]);
	}
}

TEST_CASE("[TimeSpan] PackedDataContainer keeps a duration") {
	Dictionary values;
	values["first"] = 1;
	values["wait_time"] = span_of(-2 * HOUR);
	values[span_of(4 * HOUR)] = "chest";
	Ref<PackedDataContainer> container;
	container.instantiate();
	REQUIRE(container->pack(values) == OK);
	CHECK(container->getvar("wait_time") == Variant(span_of(-2 * HOUR)));
	CHECK(container->getvar(span_of(4 * HOUR)) == Variant("chest"));
}

TEST_CASE("[TimeSpan] A duration is one value, not a list") {
	const Variant span = span_of(4 * HOUR);

	Variant result;
	CHECK(DataTable::value_to_text(span) == "TimeSpan(0, 4, 0, 0, 0)");
	CHECK(DataTable::text_to_type(Variant::TIME_SPAN, "TimeSpan(0, 4, 0, 0, 0)", result));
	CHECK(result == span);
	CHECK_FALSE(DataTable::coerce(Variant::ARRAY, span, result));
	CHECK_FALSE(DataTable::coerce(Variant::TIME_SPAN, Array({ 1, 2 }), result));
	CHECK(DataTable::coerce(Variant::ARRAY, PackedVector4Array({ Vector4(1, 2, 3, 4) }), result));

	CHECK_FALSE(ResourceTreeMapperInternal::is_packed_type(Variant::TIME_SPAN));
	CHECK(ResourceTreeMapperInternal::is_packed_type(Variant::PACKED_BYTE_ARRAY));
	CHECK(ResourceTreeMapperInternal::is_packed_type(Variant::PACKED_VECTOR4_ARRAY));

	CHECK(DataMapper::get_singleton()->try_to_values(span)->get_value().get_type() != Variant::ARRAY);
	CHECK(DataMapper::get_singleton()->try_to_values(PackedVector4Array({ Vector4(1, 2, 3, 4) }))->get_value().get_type() == Variant::ARRAY);

	CHECK_FALSE(Animation::is_variant_interpolatable(span));
	CHECK(Animation::is_variant_interpolatable(PackedVector4Array()));
	CHECK(Animation::is_variant_interpolatable(PackedInt32Array()));
}

TEST_CASE("[TimeSpan] The type of a column is written as a name and read back") {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	column->set_name("wait_time");
	column->set_value_type(Variant::TIME_SPAN);
	const Dictionary values = DataMapper::get_singleton()->try_to_values(column)->get_value();
	CHECK(values["value_type"] == "time_span");
	const Ref<DataLayoutColumn> back = DataMapper::get_singleton()->try_from_values(values, "DataLayoutColumn")->get_value();
	REQUIRE(back.is_valid());
	CHECK(back->get_value_type() == Variant::TIME_SPAN);
}

#ifdef DEBUG_ENABLED
static TimeSpan type_part(const TimeSpan &p_target, const String &p_field) {
	return fieldwise_assign(p_target, TimeSpan(), p_field);
}

TEST_CASE("[TimeSpan] REQ-20: a number typed for several nodes replaces one part of each") {
	// 90 minutes for 0 h 10, 1 h 10 and 2 h 10.
	CHECK(type_part(TimeSpan(0, 0, 10, 0, 0), "minutes=90") == TimeSpan(0, 1, 30, 0, 0));
	CHECK(type_part(TimeSpan(0, 1, 10, 0, 0), "minutes=90") == TimeSpan(0, 2, 30, 0, 0));
	CHECK(type_part(TimeSpan(0, 2, 10, 0, 0), "minutes=90") == TimeSpan(0, 3, 30, 0, 0));

	const TimeSpan span(2, 3, 30, 15, 2.4);
	CHECK(type_part(span, "days=4") == TimeSpan(4, 3, 30, 15, 2.4));
	CHECK(type_part(span, "hours=30") == TimeSpan(3, 6, 30, 15, 2.4));
	CHECK(type_part(span, "seconds=90") == TimeSpan(2, 3, 31, 30, 2.4));
	CHECK(type_part(span, "minutes=0.0") == TimeSpan(2, 3, 0, 15, 2.4));

	// The field shows milliseconds with their fraction, so the microseconds belong to the old part.
	CHECK(type_part(span, "milliseconds=0") == TimeSpan(2, 3, 30, 15, 0));
	CHECK(type_part(span, "milliseconds=1500.5") == TimeSpan(2, 3, 30, 16, 500.5));

	// A negative number counts backwards.
	CHECK(type_part(TimeSpan(0, 1, 10, 0, 0), "minutes=-10") == TimeSpan(0, 0, 50, 0, 0));
	CHECK(type_part(TimeSpan(0, -2, -30, 0, 0), "minutes=0") == TimeSpan(0, -2, 0, 0, 0));
}

TEST_CASE("[TimeSpan] A field without a known part or a number changes nothing") {
	const TimeSpan span(0, 1, 10, 0, 0);
	CHECK(type_part(span, "minutes") == span);
	CHECK(type_part(span, "minutes=") == span);
	CHECK(type_part(span, "minutes=abc") == span);
	CHECK(type_part(span, "minutes=nan") == span);
	CHECK(type_part(span, "weeks=2") == span);
	CHECK(type_part(span, "x") == span);
}

TEST_CASE("[TimeSpan] REQ-15: a huge typed number stays at the largest or smallest value") {
	ERR_PRINT_OFF;
	CHECK(type_part(TimeSpan(), "days=1000000000000000000000.0").total_microseconds == INT64_MAX);
	CHECK(type_part(TimeSpan(), "days=-1000000000000000000000.0").total_microseconds == INT64_MIN);
	CHECK(type_part(TimeSpan(0, -2, 0, 0, 0), "days=1000000000000000000000.0").total_microseconds == INT64_MAX);
	CHECK(type_part(TimeSpan(0, 2, 0, 0, 0), "days=-1000000000000000000000.0").total_microseconds == INT64_MIN);
	ERR_PRINT_ON;
}
#endif // DEBUG_ENABLED

} // namespace TestTimeSpan
