/**************************************************************************/
/*  test_packed_array_capacity.cpp                                        */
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

TEST_FORCE_LINK(test_packed_array_capacity)

#include "core/variant/variant.h"
#include "core/variant/variant_setget.h"

namespace TestPackedArrayCapacity {

template <typename T>
static void check_packed_capacity(const T &p_first, const T &p_second) {
	// Vector<T> is also the packed array type.
	Vector<T> array;
	CHECK_EQ(array.capacity(), 0U);
	CHECK_EQ(array.reserve(100), OK);
	CHECK_GE(array.capacity(), 100U);
	CHECK_EQ(array.size(), 0);

	array.push_back(p_first);
	array.push_back(p_second);
	CHECK_EQ(array.size(), 2);
	CHECK_EQ(array.shrink_to_fit(), OK);
	CHECK_EQ(array.capacity(), 2U);
	CHECK_EQ(array[0], p_first);
	CHECK_EQ(array[1], p_second);

	// The setter is exact and grows only.
	packed_array_set_capacity(array, 16);
	CHECK_EQ(array.capacity(), 16U);
	CHECK_EQ(array.size(), 2);

	// Reserving less than the capacity or the size changes nothing.
	CHECK_EQ(array.reserve(8), OK);
	CHECK_EQ(array.reserve(1), OK);
	CHECK_EQ(array.capacity(), 16U);
	CHECK_EQ(array.size(), 2);

	// Trimming a shared copy forks it; the other copy keeps its capacity.
	Vector<T> copy = array;
	CHECK_EQ(copy.shrink_to_fit(), OK);
	CHECK_EQ(copy.capacity(), 2U);
	CHECK_EQ(array.capacity(), 16U);
	CHECK_EQ(copy, array);

	// Trimming an empty array with a reserved capacity frees the buffer.
	Vector<T> empty;
	CHECK_EQ(empty.reserve(32), OK);
	CHECK_GE(empty.capacity(), 32U);
	CHECK_EQ(empty.shrink_to_fit(), OK);
	CHECK_EQ(empty.capacity(), 0U);
	CHECK_EQ(empty.size(), 0);
}

#define PACKED_CAPACITY_VARIANT_CASE(m_type) \
	{ \
		Variant variant = m_type(); \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 0); \
		variant.callp("reserve", args, 1, ret, ce); \
		CHECK_EQ(ce.error, Callable::CallError::CALL_OK); \
		CHECK_EQ(ret.operator int64_t(), (int64_t)OK); \
		CHECK_GE(variant.get_named("capacity", valid).operator int64_t(), 64); \
		variant.set_named("capacity", 128, valid); \
		CHECK(valid); \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 128); \
		variant.callp("push_back", first_args, 1, ret, ce); \
		CHECK_EQ(ce.error, Callable::CallError::CALL_OK); \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 128); \
		/* A value that is not an int is refused. */ \
		variant.set_named("capacity", String("256"), valid); \
		CHECK_FALSE(valid); \
		variant.set_named("capacity", 256.0, valid); \
		CHECK_FALSE(valid); \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 128); \
		/* Out of range: the call and the setter fail, the capacity stays. */ \
		ERR_PRINT_OFF; \
		variant.callp("reserve", negative_args, 1, ret, ce); \
		CHECK_EQ(ce.error, Callable::CallError::CALL_OK); \
		CHECK_EQ(ret.operator int64_t(), (int64_t)ERR_INVALID_PARAMETER); \
		variant.callp("reserve", too_large_args, 1, ret, ce); \
		CHECK_EQ(ce.error, Callable::CallError::CALL_OK); \
		CHECK_EQ(ret.operator int64_t(), (int64_t)ERR_INVALID_PARAMETER); \
		variant.set_named("capacity", -1, valid); \
		variant.set_named("capacity", 0, valid); /* Below size(). */ \
		variant.set_named("capacity", too_large, valid); \
		ERR_PRINT_ON; \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 128); \
		CHECK_EQ(variant.call("size").operator int64_t(), 1); \
		variant.callp("trim_excess", nullptr, 0, ret, ce); \
		CHECK_EQ(ce.error, Callable::CallError::CALL_OK); \
		CHECK_EQ(ret.operator int64_t(), (int64_t)OK); \
		CHECK_EQ(variant.get_named("capacity", valid).operator int64_t(), 1); \
		CHECK_EQ(variant.call("size").operator int64_t(), 1); \
	}

TEST_CASE("[PackedArray] capacity helpers on all ten element types") {
	check_packed_capacity<uint8_t>(1, 2);
	check_packed_capacity<int32_t>(1, 2);
	check_packed_capacity<int64_t>(1, 2);
	check_packed_capacity<float>(1.5f, 2.5f);
	check_packed_capacity<double>(1.5, 2.5);
	check_packed_capacity<String>("a", "b");
	check_packed_capacity<Vector2>(Vector2(1, 2), Vector2(3, 4));
	check_packed_capacity<Vector3>(Vector3(1, 2, 3), Vector3(4, 5, 6));
	check_packed_capacity<Color>(Color(1, 0, 0), Color(0, 1, 0));
	check_packed_capacity<Vector4>(Vector4(1, 2, 3, 4), Vector4(5, 6, 7, 8));
}

TEST_CASE("[PackedArray] capacity member, reserve and trim_excess through Variant") {
	bool valid = false;
	Variant ret;
	Callable::CallError ce;
	Variant capacity = 64;
	const Variant *args[1] = { &capacity };
	Variant negative = -1;
	const Variant *negative_args[1] = { &negative };
	Variant too_large = (int64_t)INT32_MAX + 1;
	const Variant *too_large_args[1] = { &too_large };
	Variant one_int = 1;
	Variant one_float = 1.5;
	Variant one_string = String("a");
	Variant one_vector2 = Vector2(1, 2);
	Variant one_vector3 = Vector3(1, 2, 3);
	Variant one_color = Color(1, 0, 0);
	Variant one_vector4 = Vector4(1, 2, 3, 4);
	const Variant *first_args[1];

	first_args[0] = &one_int;
	PACKED_CAPACITY_VARIANT_CASE(PackedByteArray)
	PACKED_CAPACITY_VARIANT_CASE(PackedInt32Array)
	PACKED_CAPACITY_VARIANT_CASE(PackedInt64Array)
	first_args[0] = &one_float;
	PACKED_CAPACITY_VARIANT_CASE(PackedFloat32Array)
	PACKED_CAPACITY_VARIANT_CASE(PackedFloat64Array)
	first_args[0] = &one_string;
	PACKED_CAPACITY_VARIANT_CASE(PackedStringArray)
	first_args[0] = &one_vector2;
	PACKED_CAPACITY_VARIANT_CASE(PackedVector2Array)
	first_args[0] = &one_vector3;
	PACKED_CAPACITY_VARIANT_CASE(PackedVector3Array)
	first_args[0] = &one_color;
	PACKED_CAPACITY_VARIANT_CASE(PackedColorArray)
	first_args[0] = &one_vector4;
	PACKED_CAPACITY_VARIANT_CASE(PackedVector4Array)
}

#undef PACKED_CAPACITY_VARIANT_CASE

TEST_CASE("[PackedArray] invalid capacity is an error") {
	PackedInt64Array array;
	array.push_back(1);
	array.push_back(2);
	const uint64_t capacity_before = array.capacity();

	ERR_PRINT_OFF;
	packed_array_set_capacity(array, 1); // Below size().
	packed_array_set_capacity(array, -5);
	packed_array_set_capacity(array, (int64_t)INT32_MAX + 1);
	ERR_PRINT_ON;

	CHECK_EQ(array.size(), 2);
	CHECK_EQ(array.capacity(), capacity_before);
	CHECK_EQ(array[1], 2);
}

TEST_CASE("[PackedArray] capacity of a shared copy stays independent") {
	PackedInt32Array a;
	a.reserve(8);
	a.push_back(7);
	PackedInt32Array b = a;
	packed_array_set_capacity(b, 32);
	CHECK_EQ(b.capacity(), 32U);
	CHECK_EQ(a.capacity(), 8U);
	CHECK_EQ(a, b);
}

} // namespace TestPackedArrayCapacity
