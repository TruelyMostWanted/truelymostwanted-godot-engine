# The EventServer does not give the lambda of a freed object to a new object in the same memory.

class Enemy extends Node:
	func get_listener() -> Callable:
		return func(_sender: Object, _event: StringName, _payload: Variant) -> void:
			print(name)


func test():
	var sender := Node.new()
	var enemy := Enemy.new()
	var listener := enemy.get_listener()
	print(EventServer.add_listener(&"test/freed_lambda", listener) == OK)
	print(EventServer.add_sender_listener(sender, listener) == OK)
	print(EventServer.has_listener(&"test/freed_lambda", listener))
	print(EventServer.has_sender_listener(sender, listener))

	enemy.free()
	print(EventServer.has_listener(&"test/freed_lambda", listener))
	print(EventServer.has_sender_listener(sender, listener))

	var found := 0
	var removed := 0
	var others: Array[Enemy] = []
	for i in 1000:
		var other := Enemy.new()
		others.append(other)
		if EventServer.has_listener(&"test/freed_lambda", listener):
			found += 1
		removed += EventServer.remove_all_listeners(other)
	print(found)
	print(removed)

	# A list that grows drops the freed entries, so nothing stays behind.
	for i in 40:
		var filler := others[0].get_listener()
		if EventServer.add_listener(&"test/filler", filler) != OK or EventServer.add_sender_listener(sender, filler) != OK:
			print("Could not add a listener.")
	print(EventServer.remove_all_listeners(others[0]))

	for other in others:
		other.free()
	sender.free()
