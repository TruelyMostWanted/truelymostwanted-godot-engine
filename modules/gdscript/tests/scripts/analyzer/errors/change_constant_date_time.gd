const OPENING := DateTime("2026-12-24T17:30:00Z")

func test():
	const LOCAL_OPENING := DateTime("2026-12-25T17:30:00Z")

	OPENING.hour = 20
	OPENING.add_days(1)
	LOCAL_OPENING.change_date(2027, 1, 31)
	DateTime("2026-12-24T17:30:00Z").subtract_hours(1)
	print(OPENING.to_text())
