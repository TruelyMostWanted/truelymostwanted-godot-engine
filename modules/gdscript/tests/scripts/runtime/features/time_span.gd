# TimeSpan is a fork type: a duration as a value, like Vector2.

class Chest:
	var wait_time := TimeSpan.from_hours(1)
	var untyped = TimeSpan.from_hours(1)
	@warning_ignore("unused_private_class_variable")
	var _seen := 0
	var watched := TimeSpan():
		set(value):
			_seen += 1
			watched = value


const LUNCH := TimeSpan(0, 1, 10, 0, 0)

var member := TimeSpan.from_minutes(90)
var default_value: TimeSpan


func give_back(span: TimeSpan) -> TimeSpan:
	return span


func test() -> void:
	# Create, show, read.
	var span := TimeSpan(0, 1, 30, 0, 0)
	print(span)
	print(span.minutes, " ", span.total_minutes, " ", span["hours"])
	print(default_value, " ", LUNCH)
	print(TimeSpan(2, 3, 30, 0, 0).to_text(), " ", TimeSpan.from_hours(-2), " ", TimeSpan.from_milliseconds(2.4))
	print(TimeSpan.from_text("04:00:00").format("hh:mm"))
	print("%s" % span, " ", str(span))

	# Type.
	print(typeof(span) == TYPE_TIME_SPAN, " ", type_string(typeof(span)), " ", span is TimeSpan)
	var untyped: Variant = span
	@warning_ignore("unsafe_cast")
	print(untyped is TimeSpan, " ", untyped as TimeSpan, " ", type_convert(5, TYPE_TIME_SPAN))

	# Calculate and compare, typed and untyped.
	print(span + TimeSpan.from_minutes(30), " ", span - TimeSpan.from_hours(3), " ", -span)
	print(untyped + TimeSpan.from_minutes(30), " ", -untyped, " ", untyped > TimeSpan())
	print(span == TimeSpan.from_minutes(90), " ", span != TimeSpan(), " ", span < TimeSpan(), " ", span >= span)
	span += TimeSpan.from_hours(1)
	span -= TimeSpan.from_minutes(30)
	print(span)
	span = -span
	print(span)
	@warning_ignore("unsafe_call_argument")
	print(give_back(untyped))

	# Null, truth, containers.
	print(untyped == null, " ", null != untyped, " ", not span, " ", not TimeSpan())
	if TimeSpan():
		print("wrong")
	var names := { TimeSpan.from_minutes(60): "hour" }
	print(names[TimeSpan.from_hours(1)], " ", TimeSpan.from_hours(1) in names, " ", span in names)
	var list: Array[TimeSpan] = [TimeSpan.from_hours(3), TimeSpan.from_hours(1)]
	list.sort()
	print(list, " ", TimeSpan.from_hours(3) in list)

	# Set a part, every variable has its own copy.
	var copy := member
	copy.minutes = 90
	copy.hours += 1
	print(copy, " ", member)
	@warning_ignore("narrowing_conversion")
	copy.hours = 1.9
	untyped.seconds = 90.7
	print(copy, " ", untyped)

	# On another object.
	var chest := Chest.new()
	chest.wait_time.hours = 4
	chest.untyped.minutes = 5
	chest.watched.days = 2
	print(chest.wait_time, " ", chest.untyped, " ", chest.watched, " ", chest._seen)
	list[0].hours = 5
	print(list)

	# Change the duration itself.
	copy = TimeSpan.from_minutes(90)
	copy.subtract_minutes(10)
	copy.add_minutes(5)
	member.add_hours(1)
	@warning_ignore("unsafe_method_access")
	untyped.add_days(1)
	print(copy, " ", member, " ", untyped)
