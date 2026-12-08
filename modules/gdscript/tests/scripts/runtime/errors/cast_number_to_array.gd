func subtest_float_as_array():
	var number: Variant = 2.5
	print(number as Array)

func subtest_bool_capacity():
	var flag: Variant = true
	print(Array(flag))

func subtest_negative_capacity():
	var capacity: Variant = -1
	print(Array(capacity))

func test():
	subtest_float_as_array()
	subtest_bool_capacity()
	subtest_negative_capacity()
