# A lambda that uses `self` stays bound to its object, also after that object was freed.

class Enemy extends Node:
	func get_listener() -> Callable:
		return func(_sender: Object, _event: StringName, _payload: Variant) -> void:
			print(name)


func test():
	var enemy := Enemy.new()
	var id := enemy.get_instance_id()
	var listener := enemy.get_listener()
	print(listener.get_object_id() == id)
	print(listener.is_valid())

	enemy.free()
	print(listener.get_object_id() == id)
	print(listener.get_object() == null)
	print(listener.is_valid())

	# New objects may get the memory of the freed one, but the lambda is not theirs.
	var valid := 0
	var others: Array[Enemy] = []
	for i in 1000:
		others.append(Enemy.new())
		if listener.is_valid():
			valid += 1
	print(valid)
	for other in others:
		other.free()
