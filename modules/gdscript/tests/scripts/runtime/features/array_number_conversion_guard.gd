# A number never converts to an Array: setting a number on an Array
# property must keep failing instead of giving an empty array.

static var static_values: Array = [3, 4]

var values: Array = [1, 2]

func test():
	set("values", 5)
	print(values)
	set("values", 2.5)
	print(values)
	set("static_values", 5)
	print(static_values)
	var script: GDScript = get_script()
	script.set("static_values", 7)
	print(static_values)
	var copy := Array.copy_of(values)
	print(copy)
	print(copy.get_capacity())
	print(is_same(copy, values))
	var typed: Array[int] = [1, 2, 3]
	var typed_copy := Array.copy_of(typed)
	print(typed_copy.is_typed())
	print(typed_copy.get_typed_builtin() == TYPE_INT)
	print(typed_copy.get_capacity())
	print(Array.copy_of([]).get_capacity())
