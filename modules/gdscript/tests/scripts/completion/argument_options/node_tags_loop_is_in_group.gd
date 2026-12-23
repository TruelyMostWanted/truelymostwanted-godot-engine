extends Node

func test() -> void:
	for enemy in get_tree().get_nodes_with_any_tag(3):
		enemy.is_in_group("➡")
		pass
