/**************************************************************************/
/*  test_array.cpp                                                        */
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

TEST_FORCE_LINK(test_array)

#include "core/object/callable_mp.h"
#include "core/variant/array.h"
#include "core/variant/typed_array.h"
#include "tests/test_tools.h"

namespace TestArray {

TEST_CASE("[Array] initializer list") {
	Array arr = { 0, 1, "test", true, { 0.0, 1.0 } };
	CHECK(arr.size() == 5);
	CHECK(arr[0] == Variant(0));
	CHECK(arr[1] == Variant(1));
	CHECK(arr[2] == Variant("test"));
	CHECK(arr[3] == Variant(true));
	CHECK(arr[4] == Variant({ 0.0, 1.0 }));

	arr = { "reassign" };
	CHECK(arr.size() == 1);
	CHECK(arr[0] == Variant("reassign"));

	TypedArray<int> typed_arr = { 0, 1, 2 };
	CHECK(typed_arr.size() == 3);
	CHECK(typed_arr[0] == Variant(0));
	CHECK(typed_arr[1] == Variant(1));
	CHECK(typed_arr[2] == Variant(2));
}

TEST_CASE("[Array] size(), clear(), and is_empty()") {
	Array arr;
	CHECK(arr.size() == 0);
	CHECK(arr.is_empty());
	arr.push_back(1);
	CHECK(arr.size() == 1);
	arr.clear();
	CHECK(arr.is_empty());
	CHECK(arr.size() == 0);
}

TEST_CASE("[Array] fill()") {
	Array arr;
	arr.resize(5);
	arr.fill(7);
	Array expected = { 7, 7, 7, 7, 7 };
	CHECK_EQ(arr, expected);

	Array empty;
	empty.fill(7);
	Array empty_expected;
	CHECK_EQ(empty, empty_expected);
}

TEST_CASE("[Array] reverse()") {
	Array odd_sized = { 1, 2, 3 };
	odd_sized.reverse();
	Array odd_sized_expected = { 3, 2, 1 };
	CHECK_EQ(odd_sized, odd_sized_expected);

	Array even_sized = { "a", "b", "c", "d" };
	even_sized.reverse();
	Array even_sized_expected = { "d", "c", "b", "a" };
	CHECK_EQ(even_sized, even_sized_expected);

	Array empty;
	empty.reverse();
	Array empty_expected;
	CHECK_EQ(empty, empty_expected);
}

TEST_CASE("[Array] Assignment and comparison operators") {
	Array arr1;
	Array arr2;
	arr1.push_back(1);
	CHECK(arr1 != arr2);
	CHECK(arr1 > arr2);
	CHECK(arr1 >= arr2);
	arr2.push_back(2);
	CHECK(arr1 != arr2);
	CHECK(arr1 < arr2);
	CHECK(arr1 <= arr2);
	CHECK(arr2 > arr1);
	CHECK(arr2 >= arr1);
	Array arr3 = arr2;
	CHECK(arr3 == arr2);
}

TEST_CASE("[Array] append()") {
	Array arr;
	arr.append(1);
	arr.append(2);
	arr.append(3);
	arr.append("test");
	Array expected = { 1, 2, 3, "test" };
	CHECK_EQ(arr, expected);
}

TEST_CASE("[Array] append_array()") {
	Array arr1;
	Array arr2;
	arr1.push_back(1);
	arr1.append_array(arr2);
	CHECK(arr1.size() == 1);
	arr2.push_back(2);
	arr1.append_array(arr2);
	CHECK(arr1.size() == 2);
	CHECK(int(arr1[0]) == 1);
	CHECK(int(arr1[1]) == 2);
}

TEST_CASE("[Array] resize(), insert(), and erase()") {
	Array arr;
	arr.resize(2);
	CHECK(arr.size() == 2);
	arr.insert(0, 1);
	CHECK(int(arr[0]) == 1);
	arr.insert(0, 2);
	CHECK(int(arr[0]) == 2);
	arr.erase(2);
	CHECK(int(arr[0]) == 1);
	arr.resize(0);
	CHECK(arr.size() == 0);
	arr.insert(0, 8);
	CHECK(arr.size() == 1);
	arr.insert(1, 16);
	CHECK(int(arr[1]) == 16);
	arr.insert(-1, 3);
	CHECK(int(arr[1]) == 3);
}

TEST_CASE("[Array] front() and back()") {
	Array arr;
	arr.push_back(1);
	CHECK(int(arr.front()) == 1);
	CHECK(int(arr.back()) == 1);
	arr.push_back(3);
	CHECK(int(arr.front()) == 1);
	CHECK(int(arr.back()) == 3);
}

TEST_CASE("[Array] has() and count()") {
	Array arr = { 1, 1 };
	CHECK(arr.has(1));
	CHECK(!arr.has(2));
	CHECK(arr.count(1) == 2);
	CHECK(arr.count(2) == 0);
}

TEST_CASE("[Array] remove_at()") {
	Array arr = { 1, 2 };
	arr.remove_at(0);
	CHECK(arr.size() == 1);
	CHECK(int(arr[0]) == 2);
	arr.remove_at(0);
	CHECK(arr.size() == 0);

	// Negative index.
	arr.push_back(3);
	arr.push_back(4);
	arr.remove_at(-1);
	CHECK(arr.size() == 1);
	CHECK(int(arr[0]) == 3);
	arr.remove_at(-1);
	CHECK(arr.size() == 0);

	// The array is now empty; try to use `remove_at()` again.
	// Normally, this prints an error message so we silence it.
	ERR_PRINT_OFF;
	arr.remove_at(0);
	ERR_PRINT_ON;

	CHECK(arr.size() == 0);
}

TEST_CASE("[Array] get() and set()") {
	Array arr = { 1, 2, 3 };
	CHECK_EQ(int(arr.get(0)), 1);
	CHECK_EQ(int(arr.get(1)), 2);
	CHECK_EQ(int(arr.get(2)), 3);

	arr.set(1, 5);
	CHECK_EQ(int(arr.get(1)), 5);
}

TEST_CASE("[Array] sort() and bsearch()") {
	Array arr = { 3, 4, 2, 1 };
	arr.sort();
	Array expected = { 1, 2, 3, 4 };
	CHECK_EQ(arr, expected);

	CHECK_EQ(arr.bsearch(1), 0);
	CHECK_EQ(arr.bsearch(3), 2);
	CHECK_EQ(arr.bsearch(-100), 0);
	CHECK_EQ(arr.bsearch(100), 4);
}

static bool _order_descending(int p_a, int p_b) {
	return p_b < p_a;
}

TEST_CASE("[Array] sort_custom() and bsearch_custom()") {
	Array arr = { 3, 4, 2, 1 };
	arr.sort_custom(callable_mp_static(_order_descending));
	Array expected = { 4, 3, 2, 1 };
	CHECK_EQ(arr, expected);

	CHECK_EQ(arr.bsearch_custom(1, callable_mp_static(_order_descending)), 3);
	CHECK_EQ(arr.bsearch_custom(4, callable_mp_static(_order_descending)), 0);
	CHECK_EQ(arr.bsearch_custom(100, callable_mp_static(_order_descending)), 0);
	CHECK_EQ(arr.bsearch_custom(-100, callable_mp_static(_order_descending)), 4);
}

static bool _is_even(int p_num) {
	return p_num % 2 == 0;
}

static bool _is_odd(int p_num) {
	return p_num % 2 == 1;
}

TEST_CASE("[Array] filter(), any(), all()") {
	Array nums = { 1, 2, 3, 4, 5, 6, 7 };
	CHECK(nums.any(callable_mp_static(_is_odd)));
	CHECK(nums.any(callable_mp_static(_is_even)));
	CHECK(!nums.all(callable_mp_static(_is_odd)));
	CHECK(!nums.all(callable_mp_static(_is_even)));

	Array odd = nums.filter(callable_mp_static(_is_odd));
	Array odd_expected = { 1, 3, 5, 7 };
	CHECK_EQ(odd, odd_expected);

	Array even = nums.filter(callable_mp_static(_is_even));
	Array even_expected = { 2, 4, 6 };
	CHECK_EQ(even, even_expected);

	CHECK(odd.all(callable_mp_static(_is_odd)));
	CHECK(odd.any(callable_mp_static(_is_odd)));
	CHECK(!odd.all(callable_mp_static(_is_even)));
	CHECK(!odd.any(callable_mp_static(_is_even)));
}

static int _add(int p_a, int p_b) {
	return p_a + p_b;
}

TEST_CASE("[Array] map() and reduce()") {
	Array array = { 1, 2, 3, 4, 5 };
	Array mapped = array.map(callable_mp_static(_add).bind(5));
	Array mapped_expected = { 6, 7, 8, 9, 10 };
	CHECK_EQ(mapped, mapped_expected);

	Variant sum = 0;
	CHECK_EQ(int(array.reduce(callable_mp_static(_add), sum)), 15);
}

TEST_CASE("[Array] push_front(), pop_front(), pop_back()") {
	Array arr;
	arr.push_front(1);
	arr.push_front(2);
	CHECK(int(arr[0]) == 2);
	arr.pop_front();
	CHECK(int(arr[0]) == 1);
	CHECK(arr.size() == 1);
	arr.push_front(2);
	arr.push_front(3);
	arr.pop_back();
	CHECK(int(arr[1]) == 2);
	CHECK(arr.size() == 2);
}

TEST_CASE("[Array] pop_at()") {
	ErrorDetector ed;

	Array arr = { 2, 4, 6, 8, 10 };

	REQUIRE(int(arr.pop_at(2)) == 6);
	REQUIRE(arr.size() == 4);
	CHECK(int(arr[0]) == 2);
	CHECK(int(arr[1]) == 4);
	CHECK(int(arr[2]) == 8);
	CHECK(int(arr[3]) == 10);

	REQUIRE(int(arr.pop_at(2)) == 8);
	REQUIRE(arr.size() == 3);
	CHECK(int(arr[0]) == 2);
	CHECK(int(arr[1]) == 4);
	CHECK(int(arr[2]) == 10);

	// Negative index.
	REQUIRE(int(arr.pop_at(-1)) == 10);
	REQUIRE(arr.size() == 2);
	CHECK(int(arr[0]) == 2);
	CHECK(int(arr[1]) == 4);

	// Invalid pop.
	ed.clear();
	ERR_PRINT_OFF;
	const Variant ret = arr.pop_at(-15);
	ERR_PRINT_ON;
	REQUIRE(ret.is_null());
	CHECK(ed.has_error);

	REQUIRE(int(arr.pop_at(0)) == 2);
	REQUIRE(arr.size() == 1);
	CHECK(int(arr[0]) == 4);

	REQUIRE(int(arr.pop_at(0)) == 4);
	REQUIRE(arr.is_empty());

	// Pop from empty array.
	ed.clear();
	REQUIRE(arr.pop_at(24).is_null());
	CHECK_FALSE(ed.has_error);
}

TEST_CASE("[Array] max() and min()") {
	Array arr;
	arr.push_back(3);
	arr.push_front(4);
	arr.push_back(5);
	arr.push_back(2);
	int max = int(arr.max());
	int min = int(arr.min());
	CHECK(max == 5);
	CHECK(min == 2);
}

TEST_CASE("[Array] slice()") {
	Array array = { 0, 1, 2, 3, 4, 5 };

	Array slice0 = array.slice(0, 0);
	CHECK(slice0.size() == 0);

	Array slice1 = array.slice(1, 3);
	CHECK(slice1.size() == 2);
	CHECK(slice1[0] == Variant(1));
	CHECK(slice1[1] == Variant(2));

	Array slice2 = array.slice(1, -1);
	CHECK(slice2.size() == 4);
	CHECK(slice2[0] == Variant(1));
	CHECK(slice2[1] == Variant(2));
	CHECK(slice2[2] == Variant(3));
	CHECK(slice2[3] == Variant(4));

	Array slice3 = array.slice(3);
	CHECK(slice3.size() == 3);
	CHECK(slice3[0] == Variant(3));
	CHECK(slice3[1] == Variant(4));
	CHECK(slice3[2] == Variant(5));

	Array slice4 = array.slice(2, -2);
	CHECK(slice4.size() == 2);
	CHECK(slice4[0] == Variant(2));
	CHECK(slice4[1] == Variant(3));

	Array slice5 = array.slice(-2);
	CHECK(slice5.size() == 2);
	CHECK(slice5[0] == Variant(4));
	CHECK(slice5[1] == Variant(5));

	Array slice6 = array.slice(2, 42);
	CHECK(slice6.size() == 4);
	CHECK(slice6[0] == Variant(2));
	CHECK(slice6[1] == Variant(3));
	CHECK(slice6[2] == Variant(4));
	CHECK(slice6[3] == Variant(5));

	Array slice7 = array.slice(4, 0, -2);
	CHECK(slice7.size() == 2);
	CHECK(slice7[0] == Variant(4));
	CHECK(slice7[1] == Variant(2));

	Array slice8 = array.slice(5, 0, -2);
	CHECK(slice8.size() == 3);
	CHECK(slice8[0] == Variant(5));
	CHECK(slice8[1] == Variant(3));
	CHECK(slice8[2] == Variant(1));

	Array slice9 = array.slice(10, 0, -2);
	CHECK(slice9.size() == 3);
	CHECK(slice9[0] == Variant(5));
	CHECK(slice9[1] == Variant(3));
	CHECK(slice9[2] == Variant(1));

	Array slice10 = array.slice(2, -10, -1);
	CHECK(slice10.size() == 3);
	CHECK(slice10[0] == Variant(2));
	CHECK(slice10[1] == Variant(1));
	CHECK(slice10[2] == Variant(0));

	ERR_PRINT_OFF;
	Array slice11 = array.slice(4, 1);
	CHECK(slice11.size() == 0);

	Array slice12 = array.slice(3, -4);
	CHECK(slice12.size() == 0);
	ERR_PRINT_ON;

	Array slice13 = Array().slice(1);
	CHECK(slice13.size() == 0);

	Array slice14 = array.slice(6);
	CHECK(slice14.size() == 0);
}

TEST_CASE("[Array] Duplicate array") {
	// a = [1, [2, 2], {3: 3}]
	Array a = { 1, { 2, 2 }, Dictionary({ { 3, 3 } }) };

	// Deep copy
	Array deep_a = a.duplicate(true);
	CHECK_MESSAGE(deep_a.id() != a.id(), "Should create a new array");
	CHECK_MESSAGE(Array(deep_a[1]).id() != Array(a[1]).id(), "Should clone nested array");
	CHECK_MESSAGE(Dictionary(deep_a[2]).id() != Dictionary(a[2]).id(), "Should clone nested dictionary");
	CHECK_EQ(deep_a, a);
	deep_a.push_back(1);
	CHECK_NE(deep_a, a);
	deep_a.pop_back();
	Array(deep_a[1]).push_back(1);
	CHECK_NE(deep_a, a);
	Array(deep_a[1]).pop_back();
	CHECK_EQ(deep_a, a);

	// Shallow copy
	Array shallow_a = a.duplicate(false);
	CHECK_MESSAGE(shallow_a.id() != a.id(), "Should create a new array");
	CHECK_MESSAGE(Array(shallow_a[1]).id() == Array(a[1]).id(), "Should keep nested array");
	CHECK_MESSAGE(Dictionary(shallow_a[2]).id() == Dictionary(a[2]).id(), "Should keep nested dictionary");
	CHECK_EQ(shallow_a, a);
	Array(shallow_a).push_back(1);
	CHECK_NE(shallow_a, a);
}

TEST_CASE("[Array] Duplicate recursive array") {
	// Self recursive
	Array a;
	a.push_back(a);

	Array a_shallow = a.duplicate(false);
	CHECK_EQ(a, a_shallow);

	// Deep copy of recursive array ends up with recursion limit and return
	// an invalid result (multiple nested arrays), the point is we should
	// not end up with a segfault and an error log should be printed
	ERR_PRINT_OFF;
	a.duplicate(true);
	ERR_PRINT_ON;

	// Nested recursive
	Array a1;
	Array a2;
	a2.push_back(a1);
	a1.push_back(a2);

	Array a1_shallow = a1.duplicate(false);
	CHECK_EQ(a1, a1_shallow);

	// Same deep copy issue as above
	ERR_PRINT_OFF;
	a1.duplicate(true);
	ERR_PRINT_ON;

	// Break the recursivity otherwise Array teardown will leak memory
	a.clear();
	a1.clear();
	a2.clear();
}

TEST_CASE("[Array] Hash array") {
	// a = [1, [2, 2], {3: 3}]
	Array a = { 1, { 2, 2 }, Dictionary({ { 3, 3 } }) };
	uint32_t original_hash = a.hash();

	a.push_back(1);
	CHECK_NE(a.hash(), original_hash);

	a.pop_back();
	CHECK_EQ(a.hash(), original_hash);

	Array(a[1]).push_back(1);
	CHECK_NE(a.hash(), original_hash);
	Array(a[1]).pop_back();
	CHECK_EQ(a.hash(), original_hash);

	(Dictionary(a[2]))[1] = 1;
	CHECK_NE(a.hash(), original_hash);
	Dictionary(a[2]).erase(1);
	CHECK_EQ(a.hash(), original_hash);

	Array a2 = a.duplicate(true);
	CHECK_EQ(a2.hash(), a.hash());
}

TEST_CASE("[Array] Hash recursive array") {
	Array a1;
	a1.push_back(a1);

	Array a2;
	a2.push_back(a2);

	// Hash should reach recursion limit
	ERR_PRINT_OFF;
	CHECK_EQ(a1.hash(), a2.hash());
	ERR_PRINT_ON;

	// Break the recursivity otherwise Array teardown will leak memory
	a1.clear();
	a2.clear();
}

TEST_CASE("[Array] Empty comparison") {
	Array a1;
	Array a2;

	// test both operator== and operator!=
	CHECK_EQ(a1, a2);
	CHECK_FALSE(a1 != a2);
}

TEST_CASE("[Array] Flat comparison") {
	Array a1 = { 1 };
	Array a2 = { 1 };
	Array other_a = { 2 };

	// test both operator== and operator!=
	CHECK_EQ(a1, a1); // compare self
	CHECK_FALSE(a1 != a1);
	CHECK_EQ(a1, a2); // different equivalent arrays
	CHECK_FALSE(a1 != a2);
	CHECK_NE(a1, other_a); // different arrays with different content
	CHECK_FALSE(a1 == other_a);
}

TEST_CASE("[Array] Nested array comparison") {
	// a1 = [[[1], 2], 3]
	Array a1 = { { { 1 }, 2 }, 3 };

	Array a2 = a1.duplicate(true);

	// other_a = [[[1, 0], 2], 3]
	Array other_a = { { { 1, 0 }, 2 }, 3 };

	// test both operator== and operator!=
	CHECK_EQ(a1, a1); // compare self
	CHECK_FALSE(a1 != a1);
	CHECK_EQ(a1, a2); // different equivalent arrays
	CHECK_FALSE(a1 != a2);
	CHECK_NE(a1, other_a); // different arrays with different content
	CHECK_FALSE(a1 == other_a);
}

TEST_CASE("[Array] Nested dictionary comparison") {
	// a1 = [{1: 2}, 3]
	Array a1 = { Dictionary({ { 1, 2 } }), 3 };

	Array a2 = a1.duplicate(true);

	// other_a = [{1: 0}, 3]
	Array other_a = { Dictionary({ { 1, 0 } }), 3 };

	// test both operator== and operator!=
	CHECK_EQ(a1, a1); // compare self
	CHECK_FALSE(a1 != a1);
	CHECK_EQ(a1, a2); // different equivalent arrays
	CHECK_FALSE(a1 != a2);
	CHECK_NE(a1, other_a); // different arrays with different content
	CHECK_FALSE(a1 == other_a);
}

TEST_CASE("[Array] Recursive comparison") {
	Array a1;
	a1.push_back(a1);

	Array a2;
	a2.push_back(a2);

	// Comparison should reach recursion limit
	ERR_PRINT_OFF;
	CHECK_EQ(a1, a2);
	CHECK_FALSE(a1 != a2);
	ERR_PRINT_ON;

	a1.push_back(1);
	a2.push_back(1);

	// Comparison should reach recursion limit
	ERR_PRINT_OFF;
	CHECK_EQ(a1, a2);
	CHECK_FALSE(a1 != a2);
	ERR_PRINT_ON;

	a1.push_back(1);
	a2.push_back(2);

	// Comparison should reach recursion limit
	ERR_PRINT_OFF;
	CHECK_NE(a1, a2);
	CHECK_FALSE(a1 == a2);
	ERR_PRINT_ON;

	// Break the recursivity otherwise Array tearndown will leak memory
	a1.clear();
	a2.clear();
}

TEST_CASE("[Array] Recursive self comparison") {
	Array a1;
	Array a2;
	a2.push_back(a1);
	a1.push_back(a2);

	CHECK_EQ(a1, a1);
	CHECK_FALSE(a1 != a1);

	// Break the recursivity otherwise Array tearndown will leak memory
	a1.clear();
	a2.clear();
}

TEST_CASE("[Array] Iteration") {
	Array a1 = { 1, 2, 3 };
	Array a2 = { 1, 2, 3 };

	int idx = 0;
	for (Variant &E : a1) {
		CHECK_EQ(int(a2[idx]), int(E));
		idx++;
	}

	CHECK_EQ(idx, a1.size());

	idx = 0;

	for (const Variant &E : (const Array &)a1) {
		CHECK_EQ(int(a2[idx]), int(E));
		idx++;
	}

	CHECK_EQ(idx, a1.size());

	a1.clear();
}

TEST_CASE("[Array] Iteration and modification") {
	Array a1 = { 1, 2, 3 };
	Array a2 = { 2, 3, 4 };
	Array a3 = { 1, 2, 3 };
	Array a4 = { 1, 2, 3 };
	a3.make_read_only();

	int idx = 0;
	for (Variant &E : a1) {
		E = a2[idx];
		idx++;
	}

	CHECK_EQ(a1, a2);

	// Ensure read-only is respected.
	idx = 0;
	for (Variant &E : a3) {
		E = a2[idx];
	}

	CHECK_EQ(a3, a4);

	a1.clear();
	a2.clear();
	a4.clear();
}

TEST_CASE("[Array] Typed copying") {
	TypedArray<int> a1 = { 1 };
	TypedArray<double> a2 = { 1.0 };

	Array a3 = a1;
	TypedArray<int> a4 = a3;

	Array a5 = a2;
	TypedArray<int> a6 = a5;

	a3[0] = 2;
	a4[0] = 3;

	// Same typed TypedArray should be shared.
	CHECK_EQ(a1[0], Variant(3));
	CHECK_EQ(a3[0], Variant(3));
	CHECK_EQ(a4[0], Variant(3));

	a5[0] = 2.0;
	a6[0] = 3.0;

	// Different typed TypedArray should not be shared.
	CHECK_EQ(a2[0], Variant(2.0));
	CHECK_EQ(a5[0], Variant(2.0));
	CHECK_EQ(a6[0], Variant(3.0));

	a1.clear();
	a2.clear();
	a3.clear();
	a4.clear();
	a5.clear();
	a6.clear();
}

TEST_CASE("[Array] find() and rfind()") {
	Array array = { "a", "b", "c", "a", "b", "c" };

	CHECK_EQ(array.find("a"), 0);
	CHECK_EQ(array.find("c"), 2);
	CHECK_EQ(array.find("a", 1), 3);

	CHECK_EQ(array.rfind("b"), 4);
	CHECK_EQ(array.rfind("c", -2), 2);
}

static bool _find_custom_callable(const Variant &p_val) {
	return (int)p_val % 2 == 0;
}

TEST_CASE("[Array] Test find_custom") {
	Array a1 = { 1, 3, 4, 5, 8, 9 };
	// Find first even number.
	int index = a1.find_custom(callable_mp_static(_find_custom_callable));
	CHECK_EQ(index, 2);
}

TEST_CASE("[Array] Test rfind_custom") {
	Array a1 = { 1, 3, 4, 5, 8, 9 };
	// Find last even number.
	int index = a1.rfind_custom(callable_mp_static(_find_custom_callable));
	CHECK_EQ(index, 4);
}

TEST_CASE("[Array] Test typed arrays") {
	Array arr1;
	CHECK_FALSE(arr1.is_typed());

	arr1.set_typed(Variant::FLOAT, StringName(), Variant());
	CHECK(arr1.is_typed());
	CHECK_EQ(arr1.get_typed_builtin(), Variant::FLOAT);

	arr1.push_back(1);
	CHECK_EQ(arr1.size(), 1);

	ERR_PRINT_OFF;
	arr1.push_back("test wrong type");
	CHECK_EQ(arr1.size(), 1);
	ERR_PRINT_ON;

	Array arr2;
	arr2.set_typed(Variant::INT, StringName(), Variant());
	CHECK_FALSE(arr1.is_same_typed(arr2));

	Array arr3;
	arr3.set_typed(Variant::OBJECT, "Node", Variant());
	CHECK_EQ(arr3.get_typed_class_name(), "Node");
}

TEST_CASE("[Array] Capacity, reserve and trim_excess") {
	Array arr;
	CHECK_EQ(arr.capacity(), 0);
	CHECK_EQ(arr.reserve(100), OK);
	CHECK_EQ(arr.size(), 0);
	CHECK_EQ(arr.capacity(), 100);

	// reserve() grows only.
	CHECK_EQ(arr.reserve(10), OK);
	CHECK_EQ(arr.capacity(), 100);

	for (int i = 0; i < 100; i++) {
		arr.push_back(i);
	}
	CHECK_EQ(arr.capacity(), 100);
	arr.push_back(100);
	CHECK(arr.capacity() > 101);

	CHECK_EQ(arr.trim_excess(), OK);
	CHECK_EQ(arr.capacity(), 101);
	CHECK_EQ(arr.size(), 101);
	CHECK_EQ(arr[100], Variant(100));

	// The setter reserves exactly and grows only.
	CHECK_EQ(arr.set_capacity(150), OK);
	CHECK_EQ(arr.capacity(), 150);
	CHECK_EQ(arr.set_capacity(120), OK);
	CHECK_EQ(arr.capacity(), 150);

	Array empty;
	empty.reserve(8);
	CHECK_EQ(empty.trim_excess(), OK);
	CHECK_EQ(empty.capacity(), 0);
}

TEST_CASE("[Array] Capacity errors") {
	Array arr = { 1, 2, 3 };
	ERR_PRINT_OFF;
	CHECK_EQ(arr.reserve(-1), ERR_INVALID_PARAMETER);
	CHECK_EQ(arr.reserve((int64_t)INT32_MAX + 1), ERR_INVALID_PARAMETER);
	CHECK_EQ(arr.set_capacity(-1), ERR_INVALID_PARAMETER);
	CHECK_EQ(arr.set_capacity(2), ERR_INVALID_PARAMETER);
	CHECK_EQ(arr.set_capacity((int64_t)INT32_MAX + 1), ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK_EQ(arr.size(), 3);

	arr.make_read_only();
	const int64_t capacity = arr.capacity();
	ERR_PRINT_OFF;
	CHECK_EQ(arr.reserve(100), ERR_LOCKED);
	CHECK_EQ(arr.set_capacity(100), ERR_LOCKED);
	CHECK_EQ(arr.trim_excess(), ERR_LOCKED);
	ERR_PRINT_ON;
	CHECK_EQ(arr.capacity(), capacity);
}

TEST_CASE("[Array] Capacity with copy-on-write") {
	Array arr;
	arr.reserve(64);
	arr.push_back(1);
	Array copy = arr.duplicate();
	CHECK_EQ(copy.capacity(), 64);

	// The first write forks with the same capacity.
	copy.push_back(2);
	CHECK_EQ(copy.capacity(), 64);
	CHECK_EQ(arr.size(), 1);

	// trim_excess() on a shared buffer forks and leaves the other copy untouched.
	Array shared = arr.duplicate();
	CHECK_EQ(shared.trim_excess(), OK);
	CHECK_EQ(shared.capacity(), 1);
	CHECK_EQ(arr.capacity(), 64);
	CHECK_EQ(shared, arr);
}

TEST_CASE("[Array] Capacity stays as before when only the end changes") {
	Array arr;
	const int64_t capacities[] = { 2, 2, 3, 5, 5, 8, 8, 8, 12 };
	for (int i = 0; i < 9; i++) {
		arr.push_back(i);
		CHECK_EQ(arr.capacity(), capacities[i]);
	}
	// Two of twelve are less than a quarter: shrinks to 1.5 times the size.
	while (arr.size() > 3) {
		arr.pop_back();
		CHECK_EQ(arr.capacity(), 12);
	}
	arr.pop_back();
	CHECK_EQ(arr.capacity(), 3);

	// Taking the last element gives all memory back, from both ends.
	arr = { 1 };
	arr.pop_front();
	CHECK_EQ(arr.capacity(), 0);
}

TEST_CASE("[Array] A line of 100 never has more than 400 places") {
	Array line;
	for (int i = 0; i < 100; i++) {
		line.push_back(i);
	}
	int64_t max_capacity = 0;
	int wrong = 0;
	for (int i = 0; i < 1000000; i++) {
		line.push_back(i + 100);
		if (line.pop_front() != Variant(i)) {
			wrong++;
		}
		max_capacity = MAX(max_capacity, line.capacity());
	}
	CHECK_EQ(wrong, 0);
	CHECK_EQ(line.size(), 100);
	CHECK(max_capacity <= 400);

	// The other direction.
	for (int i = 0; i < 1000000; i++) {
		line.push_front(i);
		line.pop_back();
		max_capacity = MAX(max_capacity, line.capacity());
	}
	CHECK_EQ(line.front(), Variant(999999));
	CHECK_EQ(line.back(), Variant(999900));
	CHECK(max_capacity <= 400);
}

TEST_CASE("[Array] reserve() and trim_excess() with free places at the front") {
	Array arr;
	arr.reserve(100);
	for (int i = 0; i < 100; i++) {
		arr.push_back(i);
	}
	for (int i = 0; i < 10; i++) {
		arr.pop_front();
	}
	CHECK_EQ(arr.capacity(), 100);

	// After reserve() the places are free at the end: no reallocation up to 100 elements.
	CHECK_EQ(arr.reserve(100), OK);
	for (int i = 0; i < 10; i++) {
		arr.push_back(i);
	}
	CHECK_EQ(arr.capacity(), 100);

	arr.pop_front();
	CHECK_EQ(arr.trim_excess(), OK);
	CHECK_EQ(arr.capacity(), 99);
	CHECK_EQ(arr.front(), Variant(11));
	CHECK_EQ(arr.back(), Variant(9));
}

TEST_CASE("[Array] reserve() on shared memory with free places at the front") {
	Array arr;
	arr.reserve(100);
	for (int i = 0; i < 100; i++) {
		arr.push_back(i);
	}
	Array duplicate = arr.duplicate();

	// Nothing is free at the front: reserve() within the capacity keeps sharing the memory.
	const Variant *data = arr.span().ptr();
	CHECK_EQ(arr.reserve(100), OK);
	CHECK_EQ(arr.span().ptr(), data);
	duplicate = Array();

	for (int i = 0; i < 10; i++) {
		arr.pop_front();
	}
	duplicate = arr.duplicate();

	// The free places at the end reach: still shared.
	data = arr.span().ptr();
	CHECK_EQ(arr.reserve(90), OK);
	CHECK_EQ(arr.span().ptr(), data);

	CHECK_EQ(arr.reserve(100), OK);

	SUBCASE("The duplicate is released") {
		duplicate = Array();
	}
	SUBCASE("The duplicate stays") {
	}

	// Up to 100 elements, adding at the end never reallocates.
	data = arr.span().ptr();
	for (int i = 0; i < 10; i++) {
		arr.push_back(i + 100);
	}
	CHECK_EQ(arr.span().ptr(), data);
	CHECK_EQ(arr.capacity(), 100);
	CHECK_EQ(arr.size(), 100);
	CHECK_EQ(arr.front(), Variant(10));
	CHECK_EQ(arr.back(), Variant(109));
	if (!duplicate.is_empty()) {
		CHECK_EQ(duplicate.size(), 90);
		CHECK_EQ(duplicate.front(), Variant(10));
		CHECK_EQ(duplicate.back(), Variant(99));
	}
}

TEST_CASE("[Array] Shared memory with free places at the front keeps its capacity") {
	Array arr;
	arr.reserve(100);
	for (int i = 0; i < 100; i++) {
		arr.push_back(i);
	}
	for (int i = 0; i < 10; i++) {
		arr.pop_front();
	}
	const Array duplicate = arr.duplicate();

	// The end is full, but there are places for 10 more elements.
	SUBCASE("push_back()") {
		arr.push_back(100);
		CHECK_EQ(arr.back(), Variant(100));
	}
	SUBCASE("insert()") {
		arr.insert(45, 100);
		CHECK_EQ(arr[44], Variant(54));
		CHECK_EQ(arr[45], Variant(100));
		CHECK_EQ(arr[46], Variant(55));
	}
	SUBCASE("append_array()") {
		arr.append_array({ 100, 101, 102 });
		CHECK_EQ(arr.back(), Variant(102));
	}
	SUBCASE("resize()") {
		arr.resize(100);
		CHECK_EQ(arr.back(), Variant());
	}
	SUBCASE("Writing an element") {
		arr[0] = 10;
	}
	CHECK_EQ(arr.capacity(), 100);
	CHECK_EQ(arr.front(), Variant(10));
	CHECK_EQ(duplicate.size(), 90);
	CHECK_EQ(duplicate.front(), Variant(10));
	CHECK_EQ(duplicate.back(), Variant(99));
}

TEST_CASE("[Array] Front of shared and duplicated arrays") {
	Array arr = { "a", "b", "c", "d" };
	arr.pop_front();

	// The same array: both variables see every change.
	Array same = arr;
	same.push_front("x");
	same.pop_back();
	CHECK_EQ(arr, Array({ "x", "b", "c" }));
	arr.pop_front();
	CHECK_EQ(same, Array({ "b", "c" }));

	// Duplicates share the memory until the first change, here with a free place at the front.
	Array front_added = arr.duplicate();
	Array front_taken = arr.duplicate();
	Array end_added = arr.duplicate();
	Array end_taken = arr.duplicate();
	Array written = arr.duplicate();
	Array trimmed = arr.duplicate();
	front_added.push_front("y");
	front_taken.pop_front();
	end_added.append_array({ "d", "e", "f", "g" });
	end_taken.pop_back();
	written[0] = "z";
	trimmed.trim_excess();
	CHECK_EQ(arr, Array({ "b", "c" }));
	CHECK_EQ(front_added, Array({ "y", "b", "c" }));
	CHECK_EQ(front_taken, Array({ "c" }));
	CHECK_EQ(end_added, Array({ "b", "c", "d", "e", "f", "g" }));
	CHECK_EQ(end_taken, Array({ "b" }));
	CHECK_EQ(written, Array({ "z", "c" }));
	CHECK_EQ(trimmed, arr);
	CHECK_EQ(trimmed.capacity(), 2);
	CHECK_EQ(trimmed.hash(), arr.hash());
}

TEST_CASE("[Array] Mixed changes at the front, the middle and the end") {
	// Compares with a plain list that has no free places at the front.
	Array arr;
	Vector<String> expected;
	Array snapshot;
	Vector<String> expected_snapshot;
	uint32_t random = 12345;
	int wrong = 0;
	for (int step = 0; step < 20000; step++) {
		random = random * 1664525 + 1013904223;
		const int action = (random >> 16) % 16;
		const int pos = (random >> 8) % (expected.size() + 1);
		const String value = "value " + itos(step);
		// Grows for 1000 steps, then drains for 1000 steps.
		const bool grow = (step / 1000) % 2 == 0;
		if (action < 5) {
			if (grow) {
				arr.push_front(value);
				expected.insert(0, value);
			} else if (!expected.is_empty()) {
				wrong += arr.pop_front() != Variant(expected[0]);
				expected.remove_at(0);
			}
		} else if (action < 8) {
			arr.push_back(value);
			expected.push_back(value);
		} else if (action < 10) {
			if (!expected.is_empty()) {
				wrong += arr.pop_front() != Variant(expected[0]);
				expected.remove_at(0);
			}
		} else if (action == 10) {
			if (!expected.is_empty()) {
				arr.pop_back();
				expected.remove_at(expected.size() - 1);
			}
		} else if (action == 11) {
			arr.insert(pos, value);
			expected.insert(pos, value);
		} else if (action == 12) {
			if (pos < expected.size()) {
				arr.remove_at(pos);
				expected.remove_at(pos);
			}
		} else if (action == 13) {
			snapshot = arr.duplicate();
			expected_snapshot = expected;
		} else if (action == 14) {
			arr.reserve(expected.size() + 5);
			if (expected.size() < 50) {
				arr.append_array(arr);
				expected.append_array(Vector<String>(expected));
			}
		} else if (pos % 8 == 0) {
			arr.trim_excess();
			arr.resize(pos);
			expected.resize(pos);
		}

		wrong += arr.size() != expected.size() || arr.capacity() < arr.size() || snapshot.size() != expected_snapshot.size();
		for (int i = 0; i < MIN(arr.size(), (int)expected.size()); i++) {
			wrong += arr[i] != Variant(expected[i]);
		}
	}
	for (int i = 0; i < MIN(snapshot.size(), (int)expected_snapshot.size()); i++) {
		wrong += snapshot[i] != Variant(expected_snapshot[i]);
	}
	CHECK_EQ(wrong, 0);
}

TEST_CASE("[Array] Capacity of typed arrays") {
	Array arr;
	arr.set_typed(Variant::INT, StringName(), Variant());
	arr.reserve(32);
	CHECK(arr.is_typed());
	CHECK_EQ(arr.get_typed_builtin(), Variant::INT);
	CHECK_EQ(arr.capacity(), 32);
	arr.push_back(1);
	CHECK_EQ(arr.trim_excess(), OK);
	CHECK_EQ(arr.capacity(), 1);
	CHECK(arr.is_typed());
}

TEST_CASE("[Array] get_capacity and with_capacity") {
	// Capacity is a method, not a member: godot-cpp cannot generate this builtin member.
	CHECK_FALSE(Variant::has_member(Variant::ARRAY, "capacity"));
	CHECK(Variant::has_builtin_method(Variant::ARRAY, "get_capacity"));
	Variant v = Array::with_capacity(40);
	CHECK_EQ(v.call("get_capacity"), Variant(40));

	const Array untyped = Array::with_capacity(25);
	CHECK_EQ(untyped.size(), 0);
	CHECK_EQ(untyped.capacity(), 25);
	CHECK_FALSE(untyped.is_typed());

	const Array typed = Array::with_capacity_typed(25, Variant::INT, StringName(), Variant());
	CHECK_EQ(typed.size(), 0);
	CHECK_EQ(typed.capacity(), 25);
	CHECK_EQ(typed.get_typed_builtin(), Variant::INT);

	// Capacity is not part of equality.
	const Array other(Array(), Variant::INT, StringName(), Variant());
	CHECK_EQ(typed, other);
}

TEST_CASE("[Array] with_capacity through the Variant static call") {
	Callable::CallError ce;
	Variant ret;
	const Variant capacity = 12;
	const Variant *args1[1] = { &capacity };
	Variant::call_static(Variant::ARRAY, "with_capacity", args1, 1, ret, ce);
	CHECK_EQ(ce.error, Callable::CallError::CALL_OK);
	CHECK_EQ(Array(ret).capacity(), 12);

	const Variant type = (int)Variant::STRING;
	const Variant class_name = StringName();
	const Variant script;
	const Variant *args4[4] = { &capacity, &type, &class_name, &script };
	Variant::call_static(Variant::ARRAY, "with_capacity_typed", args4, 4, ret, ce);
	CHECK_EQ(ce.error, Callable::CallError::CALL_OK);
	const Array typed = ret;
	CHECK_EQ(typed.capacity(), 12);
	CHECK_EQ(typed.get_typed_builtin(), Variant::STRING);
}

TEST_CASE("[Array] with_capacity rejects invalid capacities") {
	ERR_PRINT_OFF;
	const Array negative = Array::with_capacity(-1);
	CHECK_EQ(negative.size(), 0);
	CHECK_EQ(negative.capacity(), 0);

	const Array too_big = Array::with_capacity((int64_t)INT32_MAX + 1);
	CHECK_EQ(too_big.capacity(), 0);

	const Array typed = Array::with_capacity_typed(-1, Variant::INT, StringName(), Variant());
	CHECK_EQ(typed.capacity(), 0);
	CHECK(typed.is_typed());
	ERR_PRINT_ON;
}

TEST_CASE("[Array] Numbers do not convert to Array") {
	// No Array constructor takes a number, so construct() finds no match.
	Callable::CallError ce;
	Variant ret;
	const Variant number = 5;
	const Variant *number_args[1] = { &number };
	Variant::construct(Variant::ARRAY, ret, number_args, 1, ce);
	CHECK_EQ(ce.error, Callable::CallError::CALL_ERROR_INVALID_METHOD);
	const Variant real = 5.0;
	const Variant *real_args[1] = { &real };
	Variant::construct(Variant::ARRAY, ret, real_args, 1, ce);
	CHECK_EQ(ce.error, Callable::CallError::CALL_ERROR_INVALID_METHOD);

	PackedInt32Array packed;
	packed.push_back(7);
	const Variant packed_variant = packed;
	const Variant *packed_args[1] = { &packed_variant };
	Variant::construct(Variant::ARRAY, ret, packed_args, 1, ce);
	CHECK_EQ(ce.error, Callable::CallError::CALL_OK);
	CHECK_EQ(Array(ret), Array({ 7 }));
}

TEST_CASE("[Array] No constructor takes a capacity") {
	for (int i = 0; i < Variant::get_constructor_count(Variant::ARRAY); i++) {
		for (int j = 0; j < Variant::get_constructor_argument_count(Variant::ARRAY, i); j++) {
			CHECK_NE(Variant::get_constructor_argument_name(Variant::ARRAY, i, j), String("capacity"));
		}
	}
}

TEST_CASE("[Array] copy_of") {
	Array source = { 1, 2, 3 };
	Array copy = Array::copy_of(source);
	CHECK_EQ(copy, source);
	CHECK_EQ(copy.capacity(), 4);
	CHECK_FALSE(copy.is_same_instance(source));
	copy.push_back(4);
	CHECK_EQ(source.size(), 3);
	CHECK_EQ(copy.capacity(), 4);

	Array typed;
	typed.set_typed(Variant::INT, StringName(), Variant());
	for (int i = 0; i < 5; i++) {
		typed.push_back(i);
	}
	Array typed_copy = Array::copy_of(typed);
	CHECK(typed_copy.is_typed());
	CHECK_EQ(typed_copy.get_typed_builtin(), Variant::INT);
	CHECK_EQ(typed_copy.capacity(), 8);
	CHECK_EQ(typed_copy, typed);

	CHECK_EQ(Array::copy_of(Array()).capacity(), 0);
}

// Keeps the texts of all errors, the console stays clean.
struct ErrorTexts {
	Vector<String> texts;
	ErrorHandlerList handler;

	static void _add(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		((ErrorTexts *)p_self)->texts.push_back(String::utf8(p_message && *p_message ? p_message : p_error));
	}

	// The only error since the last call, or all of them.
	String take() {
		const String text = String(" | ").join(texts);
		texts.clear();
		return text;
	}

	ErrorTexts() {
		handler.errfunc = _add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorTexts() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static const String READ_ONLY_ERROR = "Array is in read-only state.";
static const String WRONG_ORDER_ERROR = "The array is not in priority order. Call sort() once before the first dequeue_by_priority(), or sort_custom() with the same function.";

static int compare_count = 0;
static bool _larger(const Variant &p_a, const Variant &p_b) {
	compare_count++;
	return int(p_a) > int(p_b);
}
static bool _smaller(const Variant &p_a, const Variant &p_b) {
	compare_count++;
	return int(p_a) < int(p_b);
}
static int _no_bool(const Variant &p_a, const Variant &p_b) {
	return 1;
}

// The array and the variables a compare function changes while it runs.
static Array *changed_array = nullptr;
static Variant *changed_value = nullptr;
static bool _smaller_and_push(const Variant &p_a, const Variant &p_b) {
	changed_array->push_back(100);
	return int(p_a) < int(p_b);
}
static bool _smaller_and_assign(const Variant &p_a, const Variant &p_b) {
	changed_array->assign(Array({ 100 }));
	return int(p_a) < int(p_b);
}
static bool _smaller_and_lock(const Variant &p_a, const Variant &p_b) {
	changed_array->make_read_only();
	return int(p_a) < int(p_b);
}
// A compare function that uses a heap with an own order itself. Keeps the error of each `assign()`.
static Array *outer_array = nullptr;
static Array *inner_array = nullptr;
static ErrorTexts *nested_errors = nullptr;
static Vector<String> nested_results;
static void _assign_both() {
	outer_array->assign(Array({ 100 }));
	nested_results.push_back(nested_errors->take());
	inner_array->assign(Array({ 200 }));
	nested_results.push_back(nested_errors->take());
}
static bool _smaller_inner(const Variant &p_a, const Variant &p_b) {
	_assign_both();
	return int(p_a) < int(p_b);
}
static bool _smaller_outer(const Variant &p_a, const Variant &p_b) {
	inner_array->enqueue_by_priority_custom(2, callable_mp_static(&_smaller_inner));
	nested_results.push_back(nested_errors->take());
	_assign_both();
	return int(p_a) < int(p_b);
}
static bool _smaller_and_replace(const Variant &p_a, const Variant &p_b) {
	*changed_array = Array();
	*changed_value = Variant();
	return int(p_a) < int(p_b);
}

static Array _pop_all(Array &p_heap) {
	Array result;
	while (!p_heap.is_empty()) {
		result.push_back(p_heap.dequeue_by_priority());
	}
	return result;
}

TEST_CASE("[Array] enqueue() and dequeue()") {
	ErrorTexts errors;
	Array line;
	line.enqueue("Goblin");
	line.enqueue("Orc");
	CHECK_EQ(line.dequeue(), Variant("Goblin"));
	line.enqueue("Troll");
	CHECK_EQ(line.dequeue(), Variant("Orc"));
	CHECK_EQ(line.dequeue(), Variant("Troll"));
	CHECK_EQ(line.dequeue(), Variant());
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] All names for one end do the same") {
	ErrorTexts errors;
	Array line = { 2 };
	line.add_back(3);
	line.push(4);
	line.enqueue(5);
	line.add_front(1);
	CHECK_EQ(line, Array({ 1, 2, 3, 4, 5 }));

	CHECK_EQ(line.remove_front(), Variant(1));
	CHECK_EQ(line.dequeue(), Variant(2));
	CHECK_EQ(line.remove_back(), Variant(5));
	CHECK_EQ(line.pop(), Variant(4));
	CHECK_EQ(line, Array({ 3 }));

	line.clear();
	CHECK_EQ(line.remove_front(), Variant());
	CHECK_EQ(line.remove_back(), Variant());
	CHECK_EQ(line.pop(), Variant());
	CHECK_EQ(line.size(), 0);
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] peek_front() and peek_back()") {
	ErrorTexts errors;
	Array array = { 1, 2, 3 };
	CHECK_EQ(array.peek_front(), Variant(1));
	CHECK_EQ(array.peek_back(), Variant(3));
	CHECK_EQ(array, Array({ 1, 2, 3 }));

	array.make_read_only();
	CHECK_EQ(array.peek_front(), Variant(1));
	CHECK_EQ(array.peek_back(), Variant(3));

	const Array empty;
	CHECK_EQ(empty.peek_front(), Variant());
	CHECK_EQ(empty.peek_back(), Variant());
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] enqueue_by_priority(), dequeue_by_priority() and peek_by_priority()") {
	ErrorTexts errors;
	Array heap;
	for (const int number : { 5, 1, 4, 1, 3, 9, 2 }) {
		heap.enqueue_by_priority(number);
	}
	CHECK_EQ(heap.peek_by_priority(), Variant(1));
	CHECK_EQ(heap.size(), 7);
	CHECK_EQ(_pop_all(heap), Array({ 1, 1, 2, 3, 4, 5, 9 }));

	CHECK_EQ(heap.dequeue_by_priority(), Variant());
	CHECK_EQ(heap.peek_by_priority(), Variant());

	// Pushing and popping in turns, against a sorted array.
	Array sorted;
	for (int i = 0; i < 500; i++) {
		const int number = (i * 7919) % 211;
		heap.enqueue_by_priority(number);
		sorted.push_back(number);
		if (i % 3 == 0) {
			sorted.sort();
			REQUIRE_EQ(heap.dequeue_by_priority(), sorted.pop_front());
		}
	}
	sorted.sort();
	CHECK_EQ(_pop_all(heap), sorted);
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] A number in front decides the order of a heap") {
	ErrorTexts errors;
	Object *goblin = memnew(Object);
	Object *orc = memnew(Object);
	Array heap;
	heap.enqueue_by_priority(Array({ 15, orc }));
	heap.enqueue_by_priority(Array({ 12, goblin }));
	heap.enqueue_by_priority(Array({ 15, goblin }));
	CHECK_EQ(heap.dequeue_by_priority(), Variant(Array({ 12, goblin })));

	// Equal numbers with units behind them are no error.
	heap.dequeue_by_priority();
	heap.dequeue_by_priority();
	CHECK_EQ(errors.take(), "");
	memdelete(goblin);
	memdelete(orc);
}

TEST_CASE("[Array] Heap with an own order") {
	ErrorTexts errors;
	const Callable larger = callable_mp_static(&_larger);
	Array heap;
	for (const int number : { 5, 1, 4, 9, 3 }) {
		heap.enqueue_by_priority_custom(number, larger);
	}
	Array result;
	while (!heap.is_empty()) {
		result.push_back(heap.dequeue_by_priority_custom(larger));
	}
	CHECK_EQ(result, Array({ 9, 5, 4, 3, 1 }));
	CHECK_EQ(heap.dequeue_by_priority_custom(larger), Variant());
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] insert_sorted() and insert_sorted_custom()") {
	ErrorTexts errors;
	Array scores = { 100, 250, 400 };
	CHECK_EQ(scores.insert_sorted(300), 2);
	CHECK_EQ(scores, Array({ 100, 250, 300, 400 }));
	CHECK_EQ(scores.insert_sorted(50), 0);
	CHECK_EQ(scores.insert_sorted(500), 5);
	CHECK_EQ(Array({ 100, 250, 250 }).insert_sorted(250), 3);
	CHECK_EQ(Array().insert_sorted(1), 0);

	// Behind equal values: the new one is last.
	Array mixed = { 1, 2.0, 3 };
	CHECK_EQ(mixed.insert_sorted(2), 2);
	CHECK_EQ(mixed[1].get_type(), Variant::FLOAT);
	CHECK_EQ(mixed[2].get_type(), Variant::INT);

	const Callable larger = callable_mp_static(&_larger);
	Array best = { 400, 250 };
	CHECK_EQ(best.insert_sorted_custom(300, larger), 1);
	CHECK_EQ(best.insert_sorted_custom(250, larger), 3);
	CHECK_EQ(best, Array({ 400, 300, 250, 250 }));
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] A sorted array is a heap") {
	ErrorTexts errors;
	Array numbers = { 5, 1, 3 };
	numbers.sort();
	numbers.enqueue_by_priority(2);
	CHECK_EQ(numbers.dequeue_by_priority(), Variant(1));

	// Sorting in between keeps the heap.
	numbers.sort();
	CHECK_EQ(_pop_all(numbers), Array({ 2, 3, 5 }));
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] Comparisons of a heap with 100,000 elements") {
	const Callable smaller = callable_mp_static(&_smaller);
	Array heap;
	for (int i = 1; i < 100000; i++) {
		heap.push_back(i);
	}

	// A new smallest element goes all the way to the front.
	compare_count = 0;
	heap.enqueue_by_priority_custom(0, smaller);
	CHECK_EQ(heap.size(), 100000);
	CHECK_GT(compare_count, 0);
	CHECK_LE(compare_count, 17);

	int most = 0;
	for (int i = 0; i < 1000; i++) {
		compare_count = 0;
		REQUIRE_EQ(heap.dequeue_by_priority_custom(smaller), Variant(i));
		most = MAX(most, compare_count);
	}
	CHECK_GT(most, 0);
	CHECK_LE(most, 34);
}

TEST_CASE("[Array] Heap and sorted insert on a read-only array") {
	ErrorTexts errors;
	const Callable larger = callable_mp_static(&_larger);
	Array array = { 1, 2, 3 };
	array.make_read_only();

	array.enqueue(4);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.dequeue(), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	array.add_back(4);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	array.add_front(0);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	array.push(4);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.remove_front(), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.remove_back(), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.pop(), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	array.enqueue_by_priority(0);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	array.enqueue_by_priority_custom(0, larger);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.dequeue_by_priority(), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.dequeue_by_priority_custom(larger), Variant());
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.insert_sorted(0), -1);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array.insert_sorted_custom(0, larger), -1);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);

	CHECK_EQ(array.peek_by_priority(), Variant(1));
	CHECK_EQ(errors.take(), "");
	CHECK(array.is_read_only());
	CHECK_EQ(array, Array({ 1, 2, 3 }));
}

TEST_CASE("[Array] Heap and sorted insert on a typed array") {
	ErrorTexts errors;
	const Callable larger = callable_mp_static(&_larger);
	TypedArray<int> array = { 1, 2, 3 };
	array.enqueue("4");
	CHECK_NE(errors.take(), "");
	array.add_back("4");
	CHECK_NE(errors.take(), "");
	array.add_front("0");
	CHECK_NE(errors.take(), "");
	array.push("4");
	CHECK_NE(errors.take(), "");
	array.enqueue_by_priority("0");
	CHECK_NE(errors.take(), "");
	array.enqueue_by_priority_custom("0", larger);
	CHECK_NE(errors.take(), "");
	CHECK_EQ(array.insert_sorted("0"), -1);
	CHECK_NE(errors.take(), "");
	CHECK_EQ(array.insert_sorted_custom("0", larger), -1);
	CHECK_NE(errors.take(), "");
	CHECK_EQ(array, Array({ 1, 2, 3 }));

	// Values that fit are converted, as with push_back().
	array.enqueue_by_priority(0.0);
	CHECK_EQ(array[0].get_type(), Variant::INT);
	CHECK_EQ(array.insert_sorted(7.0), 4);
	CHECK_EQ(array[4].get_type(), Variant::INT);
	CHECK_EQ(errors.take(), "");
}

TEST_CASE("[Array] Values that cannot be compared") {
	ErrorTexts errors;
	Object *goblin = memnew(Object);
	Object *orc = memnew(Object);
	const String start = "Cannot compare 'Object' with 'Object'. Put a number in front, such as [priority, value], or use ";

	// The first value is compared with nothing.
	Array units;
	units.enqueue_by_priority(goblin);
	CHECK_EQ(errors.take(), "");
	units.enqueue_by_priority(orc);
	CHECK_EQ(errors.take(), start + "enqueue_by_priority_custom(). Leaving the array untouched.");
	CHECK_EQ(units.insert_sorted(orc), -1);
	CHECK_EQ(errors.take(), start + "insert_sorted_custom(). Leaving the array untouched.");
	CHECK_EQ(units, Array({ goblin }));

	// Taking still removes the first one, with one error per call. A loop ends.
	units = { goblin, orc, goblin, orc };
	CHECK_EQ(units.dequeue_by_priority(), Variant(goblin));
	CHECK_EQ(errors.take(), start + "dequeue_by_priority_custom(). Treating them as equal.");
	int count = 0;
	while (!units.is_empty()) {
		units.dequeue_by_priority();
		count++;
	}
	CHECK_EQ(count, 3);

	memdelete(goblin);
	memdelete(orc);
}

TEST_CASE("[Array] dequeue_by_priority() on an array in the wrong order") {
	ErrorTexts errors;
	Array numbers = { 5, 1, 3 };
	CHECK_EQ(numbers.dequeue_by_priority(), Variant(5));
#ifdef DEBUG_ENABLED
	CHECK_EQ(errors.take(), WRONG_ORDER_ERROR);
#else
	CHECK_EQ(errors.take(), "");
#endif

	// A heap in the other order.
	numbers = { 1, 2, 3 };
	CHECK_EQ(numbers.dequeue_by_priority_custom(callable_mp_static(&_larger)), Variant(1));
#ifdef DEBUG_ENABLED
	CHECK_EQ(errors.take(), WRONG_ORDER_ERROR);
#else
	CHECK_EQ(errors.take(), "");
#endif
}

TEST_CASE("[Array] A compare function that gives no bool or cannot be called") {
	ErrorTexts errors;
	const Callable no_bool = callable_mp_static(&_no_bool);
	const String end = "': Return type of callable must be boolean.";
	Array array = { 1, 2, 3 };
	array.enqueue_by_priority_custom(0, no_bool);
	CHECK_EQ(errors.take(), "Error calling method from 'enqueue_by_priority_custom" + end);
	CHECK_EQ(array.insert_sorted_custom(0, no_bool), -1);
	CHECK_EQ(errors.take(), "Error calling method from 'insert_sorted_custom" + end);
	CHECK_EQ(array, Array({ 1, 2, 3 }));
	CHECK_EQ(array.dequeue_by_priority_custom(no_bool), Variant(1));
	CHECK_EQ(errors.take(), "Error calling method from 'dequeue_by_priority_custom" + end);
	CHECK_EQ(array.size(), 2);

	array = { 1, 2, 3 };
	array.enqueue_by_priority_custom(0, Callable());
	CHECK(errors.take().begins_with("Error calling method from 'enqueue_by_priority_custom': "));
	CHECK_EQ(array.insert_sorted_custom(0, Callable()), -1);
	CHECK(errors.take().begins_with("Error calling method from 'insert_sorted_custom': "));
	CHECK_EQ(array, Array({ 1, 2, 3 }));
	CHECK_EQ(array.dequeue_by_priority_custom(Callable()), Variant(1));
	CHECK(errors.take().begins_with("Error calling method from 'dequeue_by_priority_custom': "));
	CHECK_EQ(array.size(), 2);

	// Not locked after an error.
	CHECK_FALSE(array.is_read_only());
}

TEST_CASE("[Array] A compare function that cannot be called is an error with nothing to compare") {
	ErrorTexts errors;
	Object *object = memnew(Object);
	const Callable missing_method(object, "missing_method");
	Object *freed = memnew(Object);
	const Callable freed_object(freed, "get_class");
	memdelete(freed);

	const String start = "Error calling method from '";
	for (const Callable &func : { Callable(), missing_method, freed_object, missing_method.unbind(1) }) {
		const String reason = func.get_object() ? "Method not found" : "null";
		Array array;
		array.enqueue_by_priority_custom(7, func);
		String error = errors.take();
		CHECK_MESSAGE(error.begins_with(start + "enqueue_by_priority_custom': "), error);
		CHECK_MESSAGE(error.contains(reason), error);
		CHECK_FALSE(error.contains(" | ")); // One error per call.
		CHECK_EQ(array.insert_sorted_custom(7, func), -1);
		CHECK(errors.take().begins_with(start + "insert_sorted_custom': "));
		CHECK(array.is_empty());
		CHECK_EQ(array.dequeue_by_priority_custom(func), Variant());
		CHECK(errors.take().begins_with(start + "dequeue_by_priority_custom': "));

		// The first element is still removed and returned.
		array = { 7 };
		CHECK_EQ(array.dequeue_by_priority_custom(func), Variant(7));
		error = errors.take();
		CHECK_MESSAGE(error.begins_with(start + "dequeue_by_priority_custom': "), error);
		CHECK_FALSE(error.contains(" | "));
		CHECK(array.is_empty());
		CHECK_FALSE(array.is_read_only());
	}
	memdelete(object);

	// A wrong return type is found at the first comparison, not before.
	const Callable no_bool = callable_mp_static(&_no_bool);
	Array array;
	CHECK_EQ(array.dequeue_by_priority_custom(no_bool), Variant());
	array.enqueue_by_priority_custom(7, no_bool);
	CHECK_EQ(errors.take(), "");
	CHECK_EQ(array, Array({ 7 }));
	array.enqueue_by_priority_custom(8, no_bool);
	CHECK_EQ(errors.take(), "Error calling method from 'enqueue_by_priority_custom': Return type of callable must be boolean.");
	CHECK_EQ(array, Array({ 7 }));
}

TEST_CASE("[Array] A compare function cannot change the array") {
	ErrorTexts errors;
	Array array = { 1, 3 };
	changed_array = &array;

	const Callable push = callable_mp_static(&_smaller_and_push);
	array.enqueue_by_priority_custom(2, push);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_EQ(array, Array({ 1, 3, 2 }));
	CHECK_EQ(array.dequeue_by_priority_custom(push), Variant(1));
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_EQ(array, Array({ 2, 3 }));
	CHECK_EQ(array.insert_sorted_custom(4, push), 2);
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_EQ(array, Array({ 2, 3, 4 }));
	CHECK_FALSE(array.is_read_only());

	const Callable assign = callable_mp_static(&_smaller_and_assign);
	array.enqueue_by_priority_custom(1, assign);
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_EQ(array, Array({ 1, 2, 4, 3 }));
	CHECK_EQ(array.dequeue_by_priority_custom(assign), Variant(1));
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_EQ(array, Array({ 2, 3, 4 }));
	CHECK_EQ(array.insert_sorted_custom(5, assign), 3);
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_EQ(array, Array({ 2, 3, 4, 5 }));
	changed_array = nullptr;

	// Only while the function runs: afterwards `assign()` works again, also after an error.
	array.assign(Array({ 1, 2 }));
	CHECK_EQ(errors.take(), "");
	CHECK_EQ(array, Array({ 1, 2 }));
	array.enqueue_by_priority_custom(0, Callable());
	CHECK_NE(errors.take(), "");
	array.assign(Array({ 3, 4 }));
	CHECK_EQ(errors.take(), "");
	CHECK_EQ(array, Array({ 3, 4 }));

	// On any other read-only array `assign()` stays as it always was.
	array.make_read_only();
	array.assign(Array({ 5, 6 }));
	CHECK_EQ(errors.take(), "");
	CHECK_EQ(array, Array({ 5, 6 }));
}

TEST_CASE("[Array] A compare function cannot lock the array with make_read_only()") {
	ErrorTexts errors;
	const Callable lock = callable_mp_static(&_smaller_and_lock);
	Array array = { 1, 3 };
	changed_array = &array;

	array.enqueue_by_priority_custom(2, lock);
	CHECK_EQ(errors.take(), READ_ONLY_ERROR);
	CHECK_FALSE(array.is_read_only());
	CHECK_EQ(array, Array({ 1, 3, 2 }));
	CHECK_EQ(array.dequeue_by_priority_custom(lock), Variant(1));
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_FALSE(array.is_read_only());
	CHECK_EQ(array.insert_sorted_custom(4, lock), 2);
	CHECK(errors.take().begins_with(READ_ONLY_ERROR));
	CHECK_FALSE(array.is_read_only());
	CHECK_EQ(array, Array({ 2, 3, 4 }));

	// Another array is free to be locked, and stays so.
	Array other = { 1 };
	changed_array = &other;
	array.enqueue_by_priority_custom(5, lock);
	CHECK_EQ(errors.take(), "");
	CHECK(other.is_read_only());
	CHECK_FALSE(array.is_read_only());
	changed_array = nullptr;

	// Outside of a comparison it works, also twice.
	array.make_read_only();
	array.make_read_only();
	CHECK_EQ(errors.take(), "");
	CHECK(array.is_read_only());
}

TEST_CASE("[Array] A compare function calls enqueue_by_priority_custom() on another array") {
	ErrorTexts errors;
	Array outer = { 1 };
	Array inner = { 1 };
	outer_array = &outer;
	inner_array = &inner;
	nested_errors = &errors;
	nested_results.clear();

	// One comparison each.
	outer.enqueue_by_priority_custom(2, callable_mp_static(&_smaller_outer));
	CHECK_EQ(errors.take(), "");
	REQUIRE_EQ(nested_results.size(), 5);
	// While both functions run.
	CHECK_EQ(nested_results[0], READ_ONLY_ERROR);
	CHECK_EQ(nested_results[1], READ_ONLY_ERROR);
	CHECK_EQ(nested_results[2], "");
	// The inner call has ended, the outer one still compares.
	CHECK_EQ(nested_results[3], READ_ONLY_ERROR);
	CHECK_EQ(nested_results[4], "");
	CHECK_EQ(outer, Array({ 1, 2 }));
	CHECK_EQ(inner, Array({ 200 }));

	// Both calls have ended.
	nested_results.clear();
	_assign_both();
	CHECK_EQ(nested_results, Vector<String>({ "", "" }));
	CHECK_EQ(outer, Array({ 100 }));
	CHECK_EQ(inner, Array({ 200 }));

	outer_array = nullptr;
	inner_array = nullptr;
	nested_errors = nullptr;
	nested_results.clear();
}

TEST_CASE("[Array] A compare function replaces the variables of the call") {
	ErrorTexts errors;
	const Callable replace = callable_mp_static(&_smaller_and_replace);
	Array variable = { 2, 3, 4 };
	Array array = variable;
	Variant value = 1;
	changed_array = &variable;
	changed_value = &value;

	variable.enqueue_by_priority_custom(value, replace);
	CHECK_EQ(array, Array({ 1, 2, 4, 3 }));
	variable = array;
	CHECK_EQ(variable.dequeue_by_priority_custom(replace), Variant(1));
	CHECK_EQ(array, Array({ 2, 3, 4 }));
	variable = array;
	value = 5;
	CHECK_EQ(variable.insert_sorted_custom(value, replace), 3);
	CHECK_EQ(array, Array({ 2, 3, 4, 5 }));

	CHECK(variable.is_empty());
	CHECK_FALSE(array.is_read_only());
	CHECK_EQ(errors.take(), "");
	changed_array = nullptr;
	changed_value = nullptr;
}

TEST_CASE("[Array] Heap of shared and duplicated arrays") {
	Array heap = { 1, 2, 3 };
	Array same = heap;
	Array copy = heap.duplicate();
	heap.enqueue_by_priority(0);
	heap.insert_sorted(9);
	CHECK_EQ(heap.dequeue_by_priority(), Variant(0));
	CHECK_EQ(same, heap);
	CHECK_EQ(copy, Array({ 1, 2, 3 }));
	CHECK_EQ(copy.dequeue_by_priority(), Variant(1));
	CHECK_EQ(heap.size(), 4);
}

TEST_CASE("[Array] Queue and heap methods through Variant calls") {
#ifdef DEBUG_ENABLED // Else every name is `arg1`.
	const Vector<String> with_value = { "add_back", "add_front", "enqueue", "enqueue_by_priority", "insert_sorted", "push" };
	for (const String &method : with_value) {
		CHECK_EQ(Variant::get_builtin_method_argument_name(Variant::ARRAY, method, 0), "value");
	}
	const Vector<String> with_func = { "enqueue_by_priority_custom", "insert_sorted_custom" };
	for (const String &method : with_func) {
		CHECK_EQ(Variant::get_builtin_method_argument_name(Variant::ARRAY, method, 0), "value");
		CHECK_EQ(Variant::get_builtin_method_argument_name(Variant::ARRAY, method, 1), "func");
	}
	CHECK_EQ(Variant::get_builtin_method_argument_name(Variant::ARRAY, "dequeue_by_priority_custom", 0), "func");
#endif // DEBUG_ENABLED
	const Vector<String> only_look = { "peek_back", "peek_by_priority", "peek_front" };
	for (const String &method : only_look) {
		CHECK(Variant::is_builtin_method_const(Variant::ARRAY, method));
	}

	Variant heap = Array();
	heap.call("enqueue_by_priority", 2);
	heap.call("enqueue_by_priority", 1);
	CHECK_EQ(heap.call("peek_by_priority"), Variant(1));
	CHECK_EQ(heap.call("dequeue_by_priority"), Variant(1));
	CHECK_EQ(heap.call("dequeue"), Variant(2));

	Variant line = Array();
	line.call("add_back", 2);
	line.call("push", 3);
	line.call("add_front", 1);
	CHECK_EQ(line, Variant(Array({ 1, 2, 3 })));
	CHECK_EQ(line.call("peek_front"), Variant(1));
	CHECK_EQ(line.call("peek_back"), Variant(3));
	CHECK_EQ(line.call("remove_front"), Variant(1));
	CHECK_EQ(line.call("remove_back"), Variant(3));
	CHECK_EQ(line.call("pop"), Variant(2));
}

TEST_CASE("[Vector] shrink_to_fit on a non-Variant type") {
	Vector<int> vector;
	vector.reserve(32);
	vector.push_back(1);
	vector.push_back(2);
	CHECK_EQ(vector.shrink_to_fit(), OK);
	CHECK_EQ(vector.capacity(), 2U);
	CHECK_EQ(vector[1], 2);

	// A shared buffer forks; the other copy keeps its capacity.
	Vector<int> shared = vector;
	shared.reserve(16);
	Vector<int> other = shared;
	CHECK_EQ(other.shrink_to_fit(), OK);
	CHECK_EQ(other.capacity(), 2U);
	CHECK_EQ(shared.capacity(), 16U);
	CHECK_EQ(other, shared);

	vector.clear();
	CHECK_EQ(vector.shrink_to_fit(), OK);
	CHECK_EQ(vector.capacity(), 0U);
}

} // namespace TestArray
