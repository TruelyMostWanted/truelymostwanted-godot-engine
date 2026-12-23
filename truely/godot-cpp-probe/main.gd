extends SceneTree


func _initialize() -> void:
	Probe.run()
	var span: TimeSpan = Probe.twice(TimeSpan.from_minutes(45.0))
	print("SCRIPT ", "PASS" if span.total_minutes == 90.0 else "FAIL")
	quit()
