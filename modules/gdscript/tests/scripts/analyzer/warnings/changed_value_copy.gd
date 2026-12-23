class Chest:
	var wait_time: TimeSpan
	var waits: Array[TimeSpan]
	var waits_by_name: Dictionary[String, TimeSpan]
	static var shared_time: TimeSpan
	var inline_time: TimeSpan:
		get:
			inline_time.add_minutes(5) # The variable itself, inside of its getter.
			return inline_time
		set(value):
			inline_time = value
			inline_time.add_minutes(5) # Warn, the setter reads through the getter.
	var named_time: TimeSpan: get = get_named_time

	func get_named_time() -> TimeSpan:
		named_time.add_minutes(5) # The variable itself, inside of its getter.
		return named_time

	func change_own() -> void:
		wait_time.add_minutes(5)
		self.wait_time.add_minutes(5)

		waits[0].add_minutes(5) # Warn.
		shared_time.add_minutes(5) # Warn.
		self.shared_time.add_minutes(5) # Warn.
		inline_time.add_minutes(5) # Warn.
		self.inline_time.add_minutes(5) # Warn.
		named_time.subtract_hours(1) # Warn.

class BigChest extends Chest:
	func change_inherited() -> void:
		wait_time.add_minutes(5)
		self.wait_time.add_minutes(5)
		named_time.add_minutes(5) # Warn.

func change_other(chest: Chest, index: int) -> void:
	chest.wait_time.subtract_minutes(10) # Warn.
	chest.waits[index].add_seconds(5) # Warn.
	chest.waits_by_name["lid"].add_days(1) # Warn.
	Chest.shared_time.add_microseconds(5) # Warn.

	chest.wait_time.hours = 4
	chest.wait_time -= TimeSpan.from_minutes(10)
	chest.waits[index] += TimeSpan.from_minutes(10)
	print(chest.wait_time.to_text())
	print(chest.wait_time.format("hh:mm"))
	var _change := chest.wait_time.add_minutes

func change_variables(parameter: TimeSpan, waits: Array[TimeSpan], untyped_chest) -> void:
	var local := TimeSpan.from_hours(4)
	local.subtract_minutes(10)
	parameter.add_minutes(5)
	for wait in waits:
		wait.add_minutes(5)
	waits[0].add_minutes(5) # Warn.
	@warning_ignore("unsafe_method_access")
	untyped_chest.wait_time.add_minutes(5) # The type is not known.

class Door:
	var opens_at: DateTime
	var dates: Array[DateTime]

	func change_own() -> void:
		opens_at.add_days(1)
		self.opens_at.change_date(2026, 12, 24)
		dates[0].add_hours(2) # Warn.

func change_dates(door: Door, index: int) -> void:
	door.opens_at.add_days(1) # Warn, `+=` has no days.
	door.opens_at.subtract_days(1) # Warn.
	door.opens_at.add_months(1) # Warn.
	door.opens_at.subtract_years(1) # Warn.
	door.opens_at.change_date(2026, 12, 24) # Warn.
	door.opens_at.subtract_minutes(5) # Warn.
	door.dates[index].add_seconds(5) # Warn.

	door.opens_at.hour = 20
	door.opens_at += TimeSpan.from_hours(2)
	print(door.opens_at.to_text())
	print(door.opens_at.start_of_day())
	var opens_at := door.opens_at
	opens_at.add_days(1)
	door.opens_at = opens_at

func test():
	pass
