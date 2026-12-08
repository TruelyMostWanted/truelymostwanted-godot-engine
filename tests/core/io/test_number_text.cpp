/**************************************************************************/
/*  test_number_text.cpp                                                  */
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

TEST_FORCE_LINK(test_number_text)

#include "core/input/input_action.h"
#include "core/io/data_table.h"
#include "core/io/data_table_column.h"
#include "core/io/number_text.h"
#include "core/io/resource_text_serializer.h"
#include "core/string/text_insertion_values.h"
#include "tests/test_tools.h"

namespace TestNumberText {

// Number texts beyond 64 bits or beyond double: read without console output (#721).
static const char *const TOO_BIG = "99999999999999999999";
static const char *const TOO_SMALL = "-99999999999999999999";

TEST_CASE("[NumberText] to_int() reads like String::to_int() and clamps silently") {
	ErrorDetector errors;
	CHECK(NumberText::to_int("") == 0);
	CHECK(NumberText::to_int("42") == 42);
	CHECK(NumberText::to_int("-42") == -42);
	CHECK(NumberText::to_int("12.9") == 12);
	CHECK(NumberText::to_int("9223372036854775807") == INT64_MAX);
	CHECK(NumberText::to_int("-9223372036854775808") == INT64_MIN);
	CHECK(NumberText::to_int("00000000000000000000042") == 42);
	CHECK(NumberText::to_int(TOO_BIG) == INT64_MAX);
	CHECK(NumberText::to_int(TOO_SMALL) == INT64_MIN);
	CHECK(NumberText::to_int("9223372036854775808") == INT64_MAX);
	CHECK(NumberText::to_int("-9223372036854775809") == INT64_MIN);
	for (const char *text : { "0", "7", "-7", "123456789012345678", "-9223372036854775807", "x5y6", "--3" }) {
		CHECK_MESSAGE(NumberText::to_int(text) == String(text).to_int(), text);
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[NumberText] to_float() gives an infinity instead of a warning") {
	ErrorDetector errors;
	CHECK(NumberText::to_float("1.5") == doctest::Approx(1.5));
	CHECK(NumberText::to_float(" 2e3") == doctest::Approx(2000.0));
	CHECK(NumberText::to_float("1e999") == Math::INF);
	CHECK(NumberText::to_float("-1e999") == -Math::INF);
	CHECK(NumberText::to_float("0e999") == 0.0);
	CHECK(NumberText::to_float("0e400") == 0.0);
	CHECK_FALSE(std::signbit(NumberText::to_float("0e400")));
	CHECK(NumberText::to_float("-0e400") == 0.0);
	CHECK(std::signbit(NumberText::to_float("-0e400")));
	CHECK(NumberText::to_float("0.000e999") == 0.0);
	CHECK(NumberText::to_float("1e-999") == 0.0);
	double value = 0.0;
	CHECK_FALSE(NumberText::to_float(" 1e999", value));
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[NumberText] float_to_int() rejects a NaN and values beyond 64 bits") {
	int64_t value = 7;
	CHECK(NumberText::float_to_int(-3.9, value));
	CHECK(value == -3);
	CHECK(NumberText::float_to_int(-9223372036854775808.0, value));
	CHECK(value == INT64_MIN);
	value = 7;
	CHECK_FALSE(NumberText::float_to_int(9223372036854775808.0, value));
	CHECK_FALSE(NumberText::float_to_int(1e300, value));
	CHECK_FALSE(NumberText::float_to_int(-1e300, value));
	CHECK_FALSE(NumberText::float_to_int(Math::NaN, value));
	CHECK_FALSE(NumberText::float_to_int(Math::INF, value));
	CHECK(value == 7);
}

TEST_CASE("[NumberText][DataTableColumn] Enum and range hints with numbers beyond 64 bits or double") {
	ErrorDetector errors;
	Ref<DataTableColumn> column;
	column.instantiate();
	column->set_hint(PROPERTY_HINT_ENUM);
	column->set_hint_string(vformat("A:%s,B,C:%s", TOO_BIG, TOO_SMALL));
	String message;
	CHECK(column->check_hint(Variant(INT64_MAX), message) == DataTableValidation::ISSUE_KIND_MAX);
	CHECK(column->check_hint(Variant(INT64_MIN), message) == DataTableValidation::ISSUE_KIND_MAX); // B wraps around.
	CHECK(column->check_hint(Variant(int64_t(5)), message) == DataTableValidation::ISSUE_KIND_NOT_IN_ENUM);

	column->set_hint(PROPERTY_HINT_RANGE);
	column->set_hint_string("-1e999,1e999");
	CHECK(column->check_hint(Variant(1e300), message) == DataTableValidation::ISSUE_KIND_MAX);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[NumberText][ResourceTextSerializer] A float beyond 64 bits does not convert to an int property") {
	ErrorDetector errors;
	for (const Variant &number : { Variant(1e300), Variant(-1e300), Variant(Math::NaN), Variant(String("1e300")), Variant(String(TOO_BIG)) }) {
		Dictionary tree;
		tree["$type"] = "DataTableColumn";
		tree["hint"] = number;
		Ref<Resource> decoded;
		String error;
		ERR_PRINT_OFF;
		ResourceTextSerializer::decode_resource(tree, String(), decoded, error);
		ERR_PRINT_ON;
		const Ref<DataTableColumn> column = decoded;
		if (column.is_valid()) {
			CHECK(column->get_hint() == PROPERTY_HINT_NONE);
		}
	}
	errors.clear();
	Dictionary tree;
	tree["$type"] = "DataTableColumn";
	tree["hint"] = 2.0;
	Ref<Resource> decoded;
	String error;
	CHECK(ResourceTextSerializer::decode_resource(tree, String(), decoded, error) == OK);
	const Ref<DataTableColumn> column = decoded;
	REQUIRE(column.is_valid());
	CHECK(column->get_hint() == PROPERTY_HINT_ENUM);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[NumberText][InputAction] Binding texts with numbers beyond 64 bits") {
	ErrorDetector errors;
	CHECK(InputAction::text_to_event(vformat("Keyboard:#%s", TOO_BIG)).is_valid() == InputAction::text_to_event("Keyboard:#4294967295").is_valid());
	CHECK(InputAction::text_to_event(vformat("Gamepad:%s", TOO_BIG)).is_null());
	CHECK(InputAction::text_to_event("Gamepad:4294967296").is_null()); // Not button 0.
	// A device or key beyond int is not one: cut to int, 4294967296 is device 0 and 4294967297 key 1.
	CHECK(InputAction::text_to_event("Gamepad:A@2147483647").is_valid());
	CHECK(InputAction::text_to_event(vformat("Gamepad:A@%s", TOO_BIG)).is_null());
	CHECK(InputAction::text_to_event("Gamepad:A@4294967296").is_null());
	CHECK(InputAction::text_to_event("Key:#1").is_valid());
	CHECK(InputAction::text_to_event("Key:#4294967297").is_null());
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[NumberText][TextInsertionValues] Table texts beyond 64 bits or double") {
	ErrorDetector errors;
	Ref<TextInsertionValues> values;
	values.instantiate();
	values->set_value("big", TOO_BIG);
	values->set_value("huge", "1e999");
	Ref<TextInsertionValues> copy;
	copy.instantiate();
	REQUIRE(copy->set_from_data_table(values->to_data_table()) == OK);
	CHECK(copy->get_value("big").get_type() == Variant::FLOAT);
	CHECK(double(copy->get_value("big")) == doctest::Approx(1e20));
	CHECK(copy->get_value("huge") == Variant("1e999"));
	CHECK_FALSE(errors.has_error);
}

} // namespace TestNumberText
