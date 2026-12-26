/**************************************************************************/
/*  event_pad.h                                                           */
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

#include "core/object/named_event.h"
#include "scene/gui/pad.h"

// A pad that sends named events through the EventServer when it is pressed, and others when it goes off (#1239).
class EventPad : public Pad {
	GDCLASS(EventPad, Pad);

	Ref<NamedEvents> events;
	Ref<NamedEvents> events_when_off;

	void _events_changed();
	void _set_events(Ref<NamedEvents> &r_events, const Ref<NamedEvents> &p_new_events);
	void _send(const Ref<NamedEvents> &p_events);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void pressed() override;
	virtual void toggled(bool p_pressed) override;

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_events(const Ref<NamedEvents> &p_events);
	Ref<NamedEvents> get_events() const { return events; }
	void set_events_when_off(const Ref<NamedEvents> &p_events_when_off);
	Ref<NamedEvents> get_events_when_off() const { return events_when_off; }
};
