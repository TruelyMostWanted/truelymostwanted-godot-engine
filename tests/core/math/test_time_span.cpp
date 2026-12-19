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
#include "core/variant/typed_array.h"
#include "core/variant/variant.h"

namespace TestTimeSpan {

// Counts the errors printed while it is alive and keeps them out of the console.
struct ErrorCounter {
	int count = 0;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *, const char *, bool, ErrorHandlerType) {
		static_cast<ErrorCounter *>(p_self)->count++;
	}
	ErrorCounter() {
		ERR_PRINT_OFF;
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCounter() {
		remove_error_handler(&handler);
		ERR_PRINT_ON;
	}
};

// `m_expression` prints exactly one error.
#define CHECK_ONE_ERROR(m_expression) \
	{ \
		int error_count = 0; \
		{ \
			ErrorCounter counter; \
			m_expression; \
			error_count = counter.count; \
		} \
		CHECK(error_count == 1); \
	}

static TimeSpan _usec(int64_t p_microseconds) {
	return TimeSpan::from_microseconds(p_microseconds);
}

static const TimeSpan LARGEST = TimeSpan::from_microseconds(INT64_MAX);
static const TimeSpan SMALLEST = TimeSpan::from_microseconds(INT64_MIN);

TEST_CASE("[TimeSpan] REQ-1 Create a duration") {
	CHECK(TimeSpan().total_microseconds == 0);
	CHECK(TimeSpan::from_days(1.5) == TimeSpan::from_hours(36));
	CHECK(TimeSpan::from_hours(4).total_microseconds == 14400000000);
	CHECK(TimeSpan::from_minutes(90) == TimeSpan(0, 1, 30, 0, 0));
	CHECK(TimeSpan::from_seconds(0.5) == TimeSpan::from_milliseconds(500));
	CHECK(TimeSpan::from_milliseconds(2.4).total_microseconds == 2400);
	CHECK(TimeSpan::from_microseconds(2400) == TimeSpan::from_milliseconds(2.4));
	CHECK(TimeSpan(0, 1, 30, 0, 0) == TimeSpan(0, 0, 90, 0, 0));
	CHECK(TimeSpan(2, 3, 5, 7, 42.5).total_microseconds == 183907042500);
	CHECK(TimeSpan(0, 1, -30, 0, 0) == TimeSpan::from_minutes(30));
	// A half is rounded away from zero.
	CHECK(TimeSpan::from_milliseconds(0.0005).total_microseconds == 1);
	CHECK(TimeSpan::from_milliseconds(-0.0005).total_microseconds == -1);
	CHECK(TimeSpan::from_milliseconds(0.0004).total_microseconds == 0);
}

TEST_CASE("[TimeSpan] REQ-2 and REQ-3 Add and subtract two durations") {
	CHECK(TimeSpan::from_hours(1) + TimeSpan::from_minutes(30) == TimeSpan::from_minutes(90));
	CHECK(TimeSpan::from_hours(1) - TimeSpan::from_hours(3) == TimeSpan::from_hours(-2));
	CHECK(-TimeSpan::from_hours(2) == TimeSpan::from_hours(-2));
	CHECK(-TimeSpan() == TimeSpan());
}

TEST_CASE("[TimeSpan] REQ-4 Compare two durations") {
	const TimeSpan hour = TimeSpan::from_hours(1);
	CHECK(TimeSpan::from_minutes(60) == hour);
	CHECK(TimeSpan::from_minutes(59) != hour);
	CHECK(TimeSpan::from_minutes(59) < hour);
	CHECK(TimeSpan::from_hours(-2) < TimeSpan());
	CHECK(hour <= hour);
	CHECK(hour >= hour);
	CHECK(TimeSpan::from_minutes(61) > hour);
	CHECK_FALSE(hour > hour);
}

TEST_CASE("[TimeSpan] REQ-5 and REQ-6 Read the parts and the whole duration") {
	const TimeSpan span = TimeSpan::from_minutes(90);
	CHECK(span.get_hours() == 1);
	CHECK(span.get_minutes() == 30);
	CHECK(span.get_total_minutes() == 90.0);
	CHECK(span.get_total_hours() == 1.5);
	CHECK(span.get_total_seconds() == 5400.0);
	CHECK(TimeSpan::from_hours(36).get_total_days() == 1.5);

	const TimeSpan small = TimeSpan::from_milliseconds(2.4);
	CHECK(small.get_milliseconds() == 2);
	CHECK(small.get_microseconds() == 400);
	CHECK(small.get_total_milliseconds() == 2.4);
	CHECK(small.get_total_microseconds() == 2400);

	const TimeSpan negative = TimeSpan::from_minutes(-150);
	CHECK(negative.get_hours() == -2);
	CHECK(negative.get_minutes() == -30);
	CHECK(negative.get_days() == 0);
}

TEST_CASE("[TimeSpan] REQ-7, REQ-11, REQ-14 and REQ-16 Fixed text") {
	CHECK(TimeSpan().to_text() == "00:00:00");
	CHECK(TimeSpan::from_minutes(90).to_text() == "01:30:00");
	CHECK(TimeSpan(2, 3, 30, 0, 0).to_text() == "2.03:30:00");
	CHECK(TimeSpan::from_milliseconds(2.4).to_text() == "00:00:00.002400");
	CHECK(TimeSpan::from_hours(-2).to_text() == "-02:00:00");
	CHECK(LARGEST.to_text() == "106751991.04:00:54.775807");
	CHECK(SMALLEST.to_text() == "-106751991.04:00:54.775808");
}

TEST_CASE("[TimeSpan] REQ-12 and REQ-13 Own text format") {
	const TimeSpan hours = TimeSpan::from_hours(4);
	CHECK(hours.format("hh:mm") == "04:00");
	CHECK(hours.format("hh\\:mm") == "04:00");
	CHECK(TimeSpan::from_seconds(83.456).format("mm:ss.fff") == "01:23.456");
	CHECK(TimeSpan::from_seconds(83.456).format("mm\\:ss\\.fff") == "01:23.456");
	CHECK(TimeSpan::from_hours(-2).format("hh:mm") == "-02:00");

	const TimeSpan span = TimeSpan(2, 3, 5, 7, 42);
	CHECK(span.format("d") == "2");
	CHECK(span.format("ddd") == "002");
	CHECK(span.format("dddddddd") == "00000002");
	CHECK(span.format("h hh") == "3 03");
	CHECK(span.format("m mm") == "5 05");
	CHECK(span.format("s ss") == "7 07");
	CHECK(span.format("fff") == "042");
	CHECK(span.format("fffffff") == "0420000");
	CHECK(span.format("FFF") == "042");
	CHECK(span.format("FF") == "04");
	CHECK(span.format("FFFFFFF") == "042");
	CHECK(span.format("h' h 'mm' min'") == "3 h 05 min");
	CHECK(span.format("h\" h \"mm") == "3 h 05");
	CHECK(span.format("h\\h") == "3h");
	CHECK(span.format("%h") == "3");
	CHECK(span.format("%h%") == "3%");
	CHECK(span.format("(d) [hh-mm]") == "(2) [03-05]");
	CHECK(span.format("c") == "2.03:05:07.042000");
	CHECK(span.format("") == "2.03:05:07.042000");
	CHECK(TimeSpan::from_seconds(5).format("ss.FFF") == "05.");
	// A unit without its letter is left out, and nothing is rounded.
	CHECK(TimeSpan(2, 4, 0, 0, 0).format("hh:mm") == "04:00");
	CHECK(TimeSpan::from_seconds(1.999).format("ss") == "01");
	CHECK(SMALLEST.format("d") == "-106751991");
}

TEST_CASE("[TimeSpan] REQ-17 A wrong format gives the fixed text") {
	const TimeSpan span = TimeSpan::from_hours(4);
	for (const char *format : { "hh:xx", "hhh", "mmm", "sss", "ffffffff", "FFFFFFFF", "ddddddddd", "hh 'open", "hh \"open", "hh\\", "H", "\u00e4" }) {
		String text;
		CHECK_ONE_ERROR(text = span.format(String::utf8(format)));
		CHECK_MESSAGE(text == "04:00:00", format);
	}
}

TEST_CASE("[TimeSpan] REQ-15 A duration out of range stays at the limit") {
	TimeSpan span;
	CHECK_ONE_ERROR(span = LARGEST + _usec(1));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = SMALLEST - _usec(1));
	CHECK(span == SMALLEST);
	CHECK_ONE_ERROR(span = SMALLEST + SMALLEST);
	CHECK(span == SMALLEST);
	CHECK_ONE_ERROR(span = LARGEST - SMALLEST);
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = -SMALLEST);
	CHECK(span == LARGEST);

	CHECK_ONE_ERROR(span = TimeSpan::from_days(1e9));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = TimeSpan::from_seconds(-1e300));
	CHECK(span == SMALLEST);
	CHECK_ONE_ERROR(span = TimeSpan::from_hours(Math::INF));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = TimeSpan::from_hours(-Math::INF));
	CHECK(span == SMALLEST);
	CHECK_ONE_ERROR(span = TimeSpan(INT64_MAX, INT64_MAX, 0, 0, 0));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = TimeSpan(0, INT64_MIN, 0, 0, 0));
	CHECK(span == SMALLEST);
	CHECK_ONE_ERROR(span = TimeSpan(0, 0, 0, 0, Math::INF));
	CHECK(span == LARGEST);

	CHECK_ONE_ERROR(span.add_days(1));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span.add_microseconds(1));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span.subtract_days(Math::INF));
	CHECK(span == SMALLEST);

	// Only the sum counts, not a single unit.
	CHECK(TimeSpan(106751991, 4, 0, 54, 775.807) == LARGEST);
	CHECK(TimeSpan(200000000, -2400000000, 0, 0, 0) == TimeSpan::from_days(100000000));
	CHECK(LARGEST + SMALLEST == _usec(-1));
}

TEST_CASE("[TimeSpan] NAN gives zero") {
	TimeSpan span = TimeSpan::from_hours(1);
	CHECK_ONE_ERROR(span = TimeSpan::from_minutes(Math::NaN));
	CHECK(span == TimeSpan());
	span = TimeSpan::from_hours(1);
	CHECK_ONE_ERROR(span = TimeSpan(0, 1, 0, 0, Math::NaN));
	CHECK(span == TimeSpan());
}

TEST_CASE("[TimeSpan] REQ-18 Turn the fixed text back into a duration") {
	for (const TimeSpan &span : { TimeSpan(), TimeSpan::from_hours(4), TimeSpan(2, 3, 30, 0, 0), TimeSpan::from_hours(-2), TimeSpan::from_milliseconds(2.4), LARGEST, SMALLEST }) {
		CHECK(TimeSpan::from_text(span.to_text()) == span);
	}
	CHECK(TimeSpan::from_text("4:5:6") == TimeSpan(0, 4, 5, 6, 0));
	CHECK(TimeSpan::from_text("  04:00:00 ") == TimeSpan::from_hours(4));
	CHECK(TimeSpan::from_text("00:00:00.5") == TimeSpan::from_milliseconds(500));
	CHECK(TimeSpan::from_text("00:00:00.0024009") == _usec(2400));

	for (const char *text : { "", "4 hours", "4", "04:00", "24:00:00", "23:60:00", "23:00:60", "004:00:00", "04:00:00.", "04:00:00.12345678", ".04:00:00", "2.:00:00", "+04:00:00", "--04:00:00", "- 04:00:00", "04:00:00 x", "1.2.03:00:00", "04::00" }) {
		TimeSpan span = LARGEST;
		CHECK_ONE_ERROR(span = TimeSpan::from_text(text));
		CHECK_MESSAGE(span == TimeSpan(), text);
	}

	TimeSpan span;
	CHECK_ONE_ERROR(span = TimeSpan::from_text("106751991.04:00:54.775808"));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span = TimeSpan::from_text("-999999999999999999999999.00:00:00"));
	CHECK(span == SMALLEST);
}

TEST_CASE("[TimeSpan] Add and subtract one unit") {
	TimeSpan span = TimeSpan::from_minutes(90);
	span.subtract_minutes(10);
	CHECK(span == TimeSpan::from_minutes(80));
	span.add_minutes(5);
	CHECK(span == TimeSpan::from_minutes(85));
	span = TimeSpan::from_days(1);
	span.add_days(2);
	span.add_hours(1);
	span.add_seconds(30);
	span.add_milliseconds(2.4);
	span.add_microseconds(400);
	CHECK(span == TimeSpan(3, 1, 0, 30, 2.8));
	span.subtract_days(2);
	span.subtract_hours(3);
	span.subtract_seconds(30);
	span.subtract_milliseconds(2);
	span.subtract_microseconds(800);
	CHECK(span == TimeSpan::from_hours(22));
	span.add_hours(0);
	span.subtract_microseconds(0);
	CHECK(span == TimeSpan::from_hours(22));

	CHECK_ONE_ERROR(span.add_minutes(-10));
	CHECK_ONE_ERROR(span.add_minutes(Math::NaN));
	CHECK_ONE_ERROR(span.add_microseconds(-1));
	CHECK_ONE_ERROR(span.subtract_minutes(-10));
	CHECK_ONE_ERROR(span.subtract_minutes(Math::NaN));
	CHECK_ONE_ERROR(span.subtract_microseconds(-1));
	CHECK(span == TimeSpan::from_hours(22));
}

TEST_CASE("[TimeSpan] REQ-32 Set one part") {
	TimeSpan span = TimeSpan(0, 1, 10, 0, 0);
	span.set_minutes(90);
	CHECK(span == TimeSpan::from_minutes(150));
	span = TimeSpan(2, 3, 30, 0, 0);
	span.set_days(4);
	CHECK(span == TimeSpan(4, 3, 30, 0, 0));
	span = TimeSpan(2, 3, 30, 0, 0);
	span.set_hours(30);
	CHECK(span == TimeSpan(3, 6, 30, 0, 0));
	span = TimeSpan(0, 0, 1, 10, 0);
	span.set_seconds(90);
	CHECK(span == TimeSpan::from_seconds(150));
	span = TimeSpan::from_milliseconds(2.4);
	span.set_milliseconds(1500);
	CHECK(span == _usec(1500400));
	span = TimeSpan::from_milliseconds(2.4);
	span.set_microseconds(1500);
	CHECK(span == _usec(3500));

	// A negative part counts backwards.
	span = TimeSpan(0, 1, 10, 0, 0);
	span.set_minutes(span.get_minutes() - 20);
	CHECK(span == TimeSpan::from_minutes(50));
	span = TimeSpan::from_minutes(-150);
	span.set_hours(-3);
	CHECK(span == TimeSpan::from_minutes(-210));
	span.set_hours(3);
	CHECK(span == TimeSpan::from_minutes(150));

	CHECK_ONE_ERROR(span.set_days(INT64_MAX));
	CHECK(span == LARGEST);
	CHECK_ONE_ERROR(span.set_hours(INT64_MIN));
	CHECK(span == SMALLEST);
}

TEST_CASE("[TimeSpan] Type, members and texts of the Variant") {
	const Variant value = TimeSpan::from_minutes(90);
	CHECK(value.get_type() == Variant::TIME_SPAN);
	CHECK(int(Variant::TIME_SPAN) == int(Variant::VARIANT_MAX) - 1);
	CHECK(Variant::get_type_name(Variant::TIME_SPAN) == "TimeSpan");
	CHECK(Variant::get_type_by_name("TimeSpan") == Variant::TIME_SPAN);
	CHECK(value.stringify() == "01:30:00");
	CHECK(String(value) == "01:30:00");
	CHECK(TimeSpan(value) == TimeSpan::from_minutes(90));
	CHECK(TimeSpan(Variant(5)) == TimeSpan());
	CHECK_FALSE(value.is_array());
	CHECK_FALSE(value.is_shared());

	CHECK(Variant::get_member_count(Variant::TIME_SPAN) == 12);
	bool valid = false;
	CHECK(value.get_named("minutes", valid) == Variant(30));
	CHECK(valid);
	CHECK(value.get_named("total_minutes", valid) == Variant(90.0));
	CHECK(valid);
	CHECK(Variant::get_member_type(Variant::TIME_SPAN, "total_microseconds") == Variant::INT);
	CHECK(Variant::get_member_type(Variant::TIME_SPAN, "total_seconds") == Variant::FLOAT);

	// A copy is its own duration.
	Variant copy = value;
	copy.set_named("hours", 4, valid);
	CHECK(valid);
	CHECK(copy == Variant(TimeSpan::from_minutes(270)));
	CHECK(value == Variant(TimeSpan::from_minutes(90)));
}

TEST_CASE("[TimeSpan] Set a part of the Variant from a float") {
	Variant value = TimeSpan::from_minutes(10);
	bool valid = false;
	value.set_named("hours", 1.9, valid); // Cut off, as in an integer vector.
	CHECK(valid);
	CHECK(value == Variant(TimeSpan::from_minutes(70)));
	value.set_named("hours", -1.9, valid);
	CHECK(value == Variant(TimeSpan::from_minutes(-50)));

	CHECK_ONE_ERROR(value.set_named("hours", Math::NaN, valid));
	CHECK(value == Variant(TimeSpan::from_minutes(-50)));
	CHECK_ONE_ERROR(value.set_named("microseconds", Math::INF, valid));
	CHECK(value == Variant(LARGEST));
	CHECK_ONE_ERROR(value.set_named("hours", -1e30, valid));
	CHECK(value == Variant(SMALLEST));
	value.set_named("hours", "4", valid);
	CHECK_FALSE(valid);
	CHECK(value == Variant(SMALLEST));
}

TEST_CASE("[TimeSpan] A total is read-only") {
	for (const char *member : { "total_days", "total_hours", "total_minutes", "total_seconds", "total_milliseconds", "total_microseconds" }) {
		Variant value = TimeSpan::from_minutes(90);
		bool valid = false;
		CHECK_ONE_ERROR(value.set_named(member, 5, valid));
		CHECK_MESSAGE(valid, "The script goes on.");

		const Variant number = 5.0;
		CHECK_ONE_ERROR(Variant::get_member_validated_setter(Variant::TIME_SPAN, member)(&value, &number));
		TimeSpan span = value;
		CHECK_ONE_ERROR(Variant::get_member_ptr_setter(Variant::TIME_SPAN, member)(&span, &number));
		CHECK(span == TimeSpan::from_minutes(90));
		CHECK(value == Variant(TimeSpan::from_minutes(90)));
	}
}

TEST_CASE("[TimeSpan] Operators of the Variant") {
	const Variant hour = TimeSpan::from_hours(1);
	const Variant half = TimeSpan::from_minutes(30);
	bool valid = false;
	Variant result;
	Variant::evaluate(Variant::OP_ADD, hour, half, result, valid);
	CHECK(valid);
	CHECK(result == Variant(TimeSpan::from_minutes(90)));
	Variant::evaluate(Variant::OP_SUBTRACT, half, hour, result, valid);
	CHECK(result == Variant(TimeSpan::from_minutes(-30)));
	Variant::evaluate(Variant::OP_NEGATE, hour, Variant(), result, valid);
	CHECK(result == Variant(TimeSpan::from_hours(-1)));
	Variant::evaluate(Variant::OP_LESS, half, hour, result, valid);
	CHECK(result == Variant(true));
	Variant::evaluate(Variant::OP_GREATER_EQUAL, half, hour, result, valid);
	CHECK(result == Variant(false));
	Variant::evaluate(Variant::OP_EQUAL, hour, Variant(), result, valid);
	CHECK(valid);
	CHECK(result == Variant(false));
	Variant::evaluate(Variant::OP_NOT_EQUAL, Variant(), hour, result, valid);
	CHECK(valid);
	CHECK(result == Variant(true));
	Variant::evaluate(Variant::OP_MULTIPLY, hour, 2, result, valid);
	CHECK_FALSE(valid);

	// The result may stand in the operand.
	Variant same = TimeSpan::from_hours(2);
	Variant::get_validated_operator_evaluator(Variant::OP_NEGATE, Variant::TIME_SPAN, Variant::NIL)(&same, nullptr, &same);
	CHECK(same == Variant(TimeSpan::from_hours(-2)));

	CHECK(hour.booleanize());
	CHECK_FALSE(Variant(TimeSpan()).booleanize());
}

TEST_CASE("[TimeSpan] In a Dictionary and an Array") {
	Dictionary dictionary;
	dictionary[TimeSpan::from_minutes(60)] = "hour";
	CHECK(dictionary.has(TimeSpan::from_hours(1)));
	CHECK(Variant(TimeSpan::from_minutes(60)).hash() == Variant(TimeSpan::from_hours(1)).hash());
	CHECK_FALSE(dictionary.has(TimeSpan::from_hours(2)));
	CHECK_FALSE(dictionary.has(3600000000));

	TypedArray<TimeSpan> array;
	array.push_back(TimeSpan::from_hours(3));
	array.push_back(TimeSpan::from_hours(-1));
	CHECK(array.has(TimeSpan::from_minutes(180)));
	array.sort();
	CHECK(array[0] == Variant(TimeSpan::from_hours(-1)));
}

TEST_CASE("[TimeSpan] Constructors and methods of the Variant") {
	CHECK(Variant::get_constructor_count(Variant::TIME_SPAN) == 3);
	Callable::CallError error;
	const Variant args[5] = { 0, 1, 30, 0, 0 };
	const Variant *arg_pointers[5] = { &args[0], &args[1], &args[2], &args[3], &args[4] };
	Variant value;
	Variant::construct(Variant::TIME_SPAN, value, arg_pointers, 5, error);
	CHECK(error.error == Callable::CallError::CALL_OK);
	CHECK(value == Variant(TimeSpan::from_minutes(90)));

	value.call("subtract_minutes", 30);
	CHECK(value == Variant(TimeSpan::from_hours(1)));
	CHECK(value.call("format", "hh:mm") == Variant("01:00"));
	CHECK(value.call("to_text") == Variant("01:00:00"));
	CHECK(Variant::is_builtin_method_static(Variant::TIME_SPAN, "from_text"));
	CHECK(Variant::is_builtin_method_const(Variant::TIME_SPAN, "format"));
	CHECK_FALSE(Variant::is_builtin_method_const(Variant::TIME_SPAN, "add_hours"));
}

TEST_CASE("[TimeSpan] The text of a script constant is the constructor") {
	CHECK(Variant(TimeSpan::from_hours(4)).get_construct_string() == "TimeSpan(0, 4, 0, 0, 0)");
	CHECK(Variant(TimeSpan::from_milliseconds(2.4)).get_construct_string() == "TimeSpan(0, 0, 0, 0, 2.4)");
	CHECK(Variant(SMALLEST).get_construct_string() == "TimeSpan(-106751991, -4, 0, -54, -775.808)");
}

} // namespace TestTimeSpan
