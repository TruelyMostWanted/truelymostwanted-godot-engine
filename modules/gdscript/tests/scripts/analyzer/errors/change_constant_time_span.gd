const WAIT := TimeSpan(0, 1, 0, 0, 0)

func test():
	const LOCAL_WAIT := TimeSpan(0, 2, 0, 0, 0)

	WAIT.hours = 4
	WAIT.add_minutes(5)
	LOCAL_WAIT.subtract_minutes(5)
	TimeSpan(0, 1, 0, 0, 0).add_minutes(5)
	print(WAIT.to_text())
