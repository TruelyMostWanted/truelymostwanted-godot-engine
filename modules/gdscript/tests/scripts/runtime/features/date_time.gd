# The clock time of a date depends on the time zone of the device: texts are in UTC, parts are read as they were set.

class Chest:
	var opens_at: DateTime
	var dates: Array[DateTime]

const EVENT := DateTime("2026-12-24T17:30:00Z")

static var shared_date: DateTime
var own_date: DateTime
var getter_date: DateTime:
	get:
		return getter_date

func utc(date: DateTime = EVENT) -> String:
	return "[" + date.to_text(DateTime.UTC) + "]"

func add_typed(date: DateTime, duration: TimeSpan) -> DateTime:
	return date + duration

func add_untyped(date, duration):
	return date + duration

func return_as_typed(value) -> DateTime:
	return value

func test():
	var event_text := "2026-12-24T17:30:00Z"
	var hours := 2

	print("Variables")
	var empty: DateTime
	print(utc(empty))
	print(empty.is_empty())
	print(not empty)
	var event: DateTime = DateTime(event_text)
	print(utc(event))
	print(utc())
	print(event == EVENT)
	var untyped = event
	print(typeof(untyped) == TYPE_DATE_TIME)
	print(untyped is DateTime)

	print("Arguments and return values")
	print(utc(add_typed(event, TimeSpan.from_hours(hours))))
	print(add_untyped(event, TimeSpan.from_hours(hours)) == add_typed(event, TimeSpan.from_hours(hours)))
	@warning_ignore("unsafe_call_argument")
	print(utc(return_as_typed(untyped)))

	print("Compare")
	var later := event + TimeSpan.from_hours(hours)
	print(event < later)
	print(event >= later)
	print(event == DateTime.from_text("2026-12-24T18:30:00+01:00"))
	print(empty < event)
	var dates: Array[DateTime] = [later, event, empty]
	dates.sort()
	print(dates == [empty, event, later])

	print("Durations")
	print(later - event)
	print(event - later)
	print(utc(later - TimeSpan.from_minutes(30)))

	print("Parts")
	var chest := Chest.new()
	chest.opens_at = DateTime(2026, 1, 31, 18, 15 * hours, 0)
	chest.opens_at.hour = 20
	print(chest.opens_at.hour)
	print(chest.opens_at["minute"])
	chest.opens_at += TimeSpan.from_hours(hours)
	print(chest.opens_at.hour)
	chest.opens_at.month = 2
	print(chest.opens_at.month)
	print(chest.opens_at.day)
	var untyped_chest = chest
	untyped_chest.opens_at.hour = 5
	print(chest.opens_at.hour)

	print("Methods that change the original")
	var changed := event
	changed.add_days(1, DateTime.UTC)
	print(utc(changed))
	changed.add_hours(hours) # An `int` for a `float` argument takes the slower call.
	print(utc(changed))
	changed.change_date(2027, 1, 31, DateTime.UTC)
	changed.add_months(1, DateTime.UTC)
	print(utc(changed))
	untyped.subtract_minutes(10)
	print(utc(event))
	own_date.change_date(2026, 12, 24, DateTime.UTC)
	self.own_date.add_minutes(5)
	print(utc(own_date))

	print("Methods that change only a copy")
	chest.opens_at = event
	chest.dates = [event]
	shared_date = event
	getter_date = event
	@warning_ignore_start("changed_value_copy")
	chest.opens_at.add_days(1)
	chest.dates[0].change_date(2027, 1, 31)
	shared_date.add_minutes(5)
	getter_date.add_minutes(5)
	@warning_ignore_restore("changed_value_copy")
	print(chest.opens_at == event)
	print(chest.dates[0] == event)
	print(shared_date == event)
	print(getter_date == event)

	print("Loop")
	for i in 2:
		var fresh: DateTime
		print(fresh.is_empty())
		fresh = event + TimeSpan.from_seconds(i)
		print(utc(fresh))
