/**************************************************************************/
/*  clock_schedule.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "scene/main/node.h"
#include "scene/resources/clock.h"

// Active between two times of day on chosen weekdays of a TimeServer clock (#790); can switch its parent on and off.
// Checks on the minute signal of the server and after a clock jump, never per frame.
class ClockSchedule : public Node {
	GDCLASS(ClockSchedule, Node);

public:
	enum EffectMode {
		EFFECT_NONE,
		EFFECT_VISIBLE,
		EFFECT_PROCESS,
	};

private:
	StringName clock;
	int from_hour = 9;
	int from_minute = 0;
	int to_hour = 18;
	int to_minute = 0;
	int weekdays = 0x7fffffff;
	EffectMode effect = EFFECT_NONE;
	bool active = false;
	ProcessMode saved_process_mode = PROCESS_MODE_INHERIT; // Of the parent, restored when the schedule is active.
	bool saved_mode_valid = false;

	bool _evaluate() const;
	void _apply_effect();
	void _restore_effect();
	void _update(bool p_emit);
	void _emit_initial();
	void _unit_changed(const StringName &p_clock, int p_unit, int64_t p_value);
	void _clock_set(const StringName &p_clock);

protected:
	void _validate_property(PropertyInfo &p_property) const;
	void _notification(int p_what);
	static void _bind_methods();

public:
	bool is_active() const { return active; }

	void set_clock(const StringName &p_clock);
	StringName get_clock() const { return clock; }
	void set_from_hour(int p_hour);
	int get_from_hour() const { return from_hour; }
	void set_from_minute(int p_minute);
	int get_from_minute() const { return from_minute; }
	void set_to_hour(int p_hour);
	int get_to_hour() const { return to_hour; }
	void set_to_minute(int p_minute);
	int get_to_minute() const { return to_minute; }
	void set_weekdays(int p_weekdays);
	int get_weekdays() const { return weekdays; }
	void set_effect(EffectMode p_effect);
	EffectMode get_effect() const { return effect; }
};

VARIANT_ENUM_CAST(ClockSchedule::EffectMode);
