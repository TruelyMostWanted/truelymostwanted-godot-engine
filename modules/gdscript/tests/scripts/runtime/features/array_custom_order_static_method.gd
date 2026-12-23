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
	print(empty.dequeue_by_priority_custom(native))
	empty.enqueue_by_priority_custom(7, native)
	print(empty)
	empty.clear()
	print(empty.insert_sorted_custom(7, native))
	print(empty)

	var derived: GDScript = Derived
	var inherited := Callable(derived, &"smaller")
	print(inherited.is_valid())
	var array: Array = [1, 3]
	array.enqueue_by_priority_custom(2, inherited)
	print(array)
	print(array.dequeue_by_priority_custom(inherited))
	print(array)
	print(array.insert_sorted_custom(4, inherited))
	print(array)
