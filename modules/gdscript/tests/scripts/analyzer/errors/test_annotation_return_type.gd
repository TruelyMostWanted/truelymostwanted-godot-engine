enum OwnEnum { A, B }

class Inner:
	enum Error { OK, FAILED }

@test
func no_type():
	return true

@test("With a name")
func returns_void() -> void:
	pass

@test
func returns_int() -> int:
	return 0

@test
func returns_variant() -> Variant:
	return true

@test
func returns_own_enum() -> OwnEnum:
	return OwnEnum.A

# The name alone is not enough, it must be the global enum.
@test
func returns_inner_error() -> Inner.Error:
	return Inner.Error.OK

@test
func returns_bool() -> bool:
	return true

@test("Returns Error")
func returns_error() -> Error:
	return OK

func test():
	pass
