# Every line prints an error and the script goes on.

func test() -> void:
	var span := TimeSpan.from_minutes(90)
	span.total_minutes = 5
	span.total_microseconds = 5
	var untyped: Variant = span
	untyped.total_hours = 5
	print(span, " ", untyped)

	span.add_minutes(-10)
	untyped.hours = NAN
	print(span, " ", untyped)

	print(TimeSpan.from_minutes(NAN))
	print(span.format("hh:xx"))
	print(TimeSpan.from_text("4 hours"))
	print(TimeSpan.from_days(1e9))
