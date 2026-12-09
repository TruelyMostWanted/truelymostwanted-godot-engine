/**************************************************************************/
/*  clock_label.h                                                         */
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

#include "scene/gui/label.h"
#include "scene/resources/clock.h"

// Shows one clock of TimeServer (#790) as text from `format` (`TimeServer.clock_format()` keys). Updates on the unit
// signals of the server, never per frame.
class ClockLabel : public Label {
	GDCLASS(ClockLabel, Label);

	StringName clock;
	String format = "{dd}:{hh}:{mm}:{ss}";
	Clock::ClockUnit refresh = Clock::CLOCK_UNIT_SECOND;

	void _update_text();
	void _unit_changed(const StringName &p_clock, int p_unit, int64_t p_value);
	void _clock_changed(const StringName &p_clock);

protected:
	void _validate_property(PropertyInfo &p_property) const;
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_clock(const StringName &p_clock);
	StringName get_clock() const { return clock; }
	void set_format(const String &p_format);
	String get_format() const { return format; }
	void set_refresh(Clock::ClockUnit p_unit);
	Clock::ClockUnit get_refresh() const { return refresh; }
};
