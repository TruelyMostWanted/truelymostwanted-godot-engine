# The numbers come from variables: a constructor with constants is calculated by the analyzer and never reaches the VM.

class Chest:
	var wait_time: TimeSpan
	var waits: Array[TimeSpan]

static var shared_time: TimeSpan
var own_time: TimeSpan
var getter_time: TimeSpan:
	get:
		return getter_time

func add_typed(a: TimeSpan, b: TimeSpan) -> TimeSpan:
	return a + b

func add_untyped(a, b):
	return a + b

func return_as_typed(value) -> TimeSpan:
	return value

func test():
	var hour := 1
	var half := 30
	var hours := 4.0

	print("Variables")
	var empty: TimeSpan
	print(empty)
	var typed: TimeSpan = TimeSpan(0, hour, half, 0, 0)
	print(typed)
	var untyped = typed
	print(untyped)
	print(typeof(untyped) == TYPE_TIME_SPAN)
	print(untyped is TimeSpan)

	print("Arguments and return values")
	print(add_typed(TimeSpan.from_hours(hour), TimeSpan.from_minutes(half)))
	print(add_untyped(TimeSpan.from_hours(hour), TimeSpan.from_minutes(half)))
	@warning_ignore("unsafe_call_argument")
	print(return_as_typed(untyped))
	@warning_ignore("redundant_await")
	print(await TimeSpan.from_hours(hours))

	print("Operators")
	print(TimeSpan.from_hours(hour) - TimeSpan.from_hours(3 * hour))
	print(-typed)
	print(typed < TimeSpan.from_hours(hours))

	print("Parts")
	print(typed.minutes)
	print(typed["hours"])
	print(typed["total_hours"])
	var chest := Chest.new()
	chest.wait_time = TimeSpan(2 * hour, 3 * hour, half, 0, 0)
	print(chest.wait_time)
	chest.wait_time.hours = 4
	print(chest.wait_time)
	chest.wait_time -= TimeSpan.from_minutes(10)
	print(chest.wait_time)
	var untyped_chest = chest
	untyped_chest.wait_time.hours = 5
	print(chest.wait_time)

	print("Methods that change the original")
	var minutes := 5.0
	var whole_minutes := 5 # An `int` for a `float` argument takes the slower call.
	typed.add_minutes(minutes)
	print(typed)
	typed.add_minutes(whole_minutes)
	print(typed)
	untyped.subtract_minutes(10)
	print(untyped)
	own_time.add_minutes(5)
	self.own_time.add_minutes(5)
	print(own_time)

	print("Methods that change only a copy")
	chest.waits = [TimeSpan.from_hours(hour)]
	@warning_ignore_start("changed_value_copy")
	chest.wait_time.add_minutes(5)
	chest.waits[0].add_minutes(5)
	shared_time.add_minutes(5)
	getter_time.add_minutes(5)
	self.getter_time.add_minutes(5)
	@warning_ignore_restore("changed_value_copy")
	print(chest.wait_time)
	print(chest.waits[0])
	print(shared_time)
	print(getter_time)

	print("Loop")
	var total := TimeSpan()
	for i in 3:
		var step: TimeSpan
		step.minutes = i * 10
		total += step + TimeSpan.from_seconds(i)
		print(total)
