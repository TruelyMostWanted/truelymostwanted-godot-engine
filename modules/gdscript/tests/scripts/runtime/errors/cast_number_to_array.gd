func subtest_int_as_array():
	var number: Variant = 1
	print(number as Array)

func subtest_float_as_array():
	var number: Variant = 2.5
	print(number as Array)

func subtest_convert_int_to_array():
	var number: Variant = 1
	print(convert(number, TYPE_ARRAY))

func test():
	subtest_int_as_array()
	subtest_float_as_array()
	subtest_convert_int_to_array()
