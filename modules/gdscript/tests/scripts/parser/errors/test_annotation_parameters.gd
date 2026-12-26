@abstract
extends RefCounted

class Inner:
	@test
	func in_inner_class() -> bool:
		return true

@test
func _init():
	pass

@test
static func _static_init():
	pass

@test
func with_parameter(a: int) -> bool:
	return a == 0

@test
func with_default_value(a := 1) -> bool:
	return a == 1

@test
func with_rest_parameter(...args: Array) -> bool:
	return args.is_empty()

@abstract
@test
func abstract_above() -> bool

@test
@abstract
func abstract_below() -> bool

@test
@test
func marked_twice() -> bool:
	return true

@test
@test
func marked_twice_with_parameter(a: int) -> bool:
	return a == 0

@test
func correct() -> bool:
	return true

func test():
	pass
