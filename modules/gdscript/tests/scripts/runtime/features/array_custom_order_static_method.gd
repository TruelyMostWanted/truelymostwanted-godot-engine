# `Callable.is_valid()` is false for these static methods, but they can be called.

class Base:
	static func smaller(a: int, b: int) -> bool:
		return a < b

class Derived extends Base:
	pass

func test():
	var native: Callable = JSON.parse_string
	print(native.is_valid())
	var empty: Array = []
	print(empty.heap_pop_custom(native))
	empty.heap_push_custom(7, native)
	print(empty)
	empty.clear()
	print(empty.insert_sorted_custom(7, native))
	print(empty)

	var derived: GDScript = Derived
	var inherited := Callable(derived, &"smaller")
	print(inherited.is_valid())
	var array: Array = [1, 3]
	array.heap_push_custom(2, inherited)
	print(array)
	print(array.heap_pop_custom(inherited))
	print(array)
	print(array.insert_sorted_custom(4, inherited))
	print(array)
