/**************************************************************************/
/*  time_server_debugger.cpp                                              */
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

#include "time_server_debugger.h"

#ifdef DEBUG_ENABLED

#include "core/debugger/engine_debugger.h"
#include "scene/main/time_server.h"
#include "scene/resources/clock_calendar.h"

namespace TimeServerDebugger {

static Array _get_clocks(const TimeServer *p_server) {
	Array clocks;
	const TypedArray<StringName> names = p_server->get_clocks();
	for (int idx = 0; idx < names.size(); idx++) {
		const StringName name = names[idx];
		Dictionary entry;
		entry["name"] = name;
		entry["kind"] = (int)p_server->clock_get_kind(name);
		entry["builtin"] = p_server->is_builtin_clock(name);
		entry["time"] = p_server->clock_get_time(name);
		const bool duration = p_server->clock_get_kind(name) == Clock::CLOCK_KIND_SESSION || p_server->clock_get_kind(name) == Clock::CLOCK_KIND_PLAY;
		// The same date text as the Inspector summary of a clock.
		entry["text"] = p_server->clock_format(name, duration ? String("{dd}:{hh}:{mm}:{ss}") : String("{day} {month_name}, year {year}, {hh}:{mm}:{ss}"));
		const Ref<ClockCalendar> calendar = p_server->clock_get_calendar(name);
		if (calendar.is_valid()) {
			// What "Set time..." needs to edit the date.
			Dictionary calendar_data;
			calendar_data["days_per_month"] = calendar->get_days_per_month();
			calendar_data["hours_per_day"] = calendar->get_hours_per_day();
			calendar_data["minutes_per_hour"] = calendar->get_minutes_per_hour();
			entry["calendar"] = calendar_data;
		}
		entry["scale"] = p_server->clock_get_time_scale(name);
		entry["paused"] = p_server->clock_is_paused(name);
		clocks.push_back(entry);
	}
	return clocks;
}

static Array _get_timers(const TimeServer *p_server, const StringName &p_clock) {
	Array timers;
	const TypedArray<RID> rids = p_server->get_timers();
	for (int idx = 0; idx < rids.size(); idx++) {
		const RID rid = rids[idx];
		if (p_server->timer_get_clock(rid) != p_clock) {
			continue;
		}
		Dictionary entry;
		entry["name"] = p_server->timer_get_name(rid);
		entry["left"] = p_server->timer_get_time_left(rid);
		entry["running"] = p_server->timer_is_running(rid);
		entry["paused"] = p_server->timer_is_paused(rid);
		timers.push_back(entry);
	}
	return timers;
}

static void _send_state(const TimeServer *p_server, const StringName &p_selected) {
	Array data;
	data.push_back(_get_clocks(p_server));
	data.push_back(p_selected);
	data.push_back(p_selected != StringName() && p_server->has_clock(p_selected) ? _get_timers(p_server, p_selected) : Array());
	EngineDebugger::get_singleton()->send_message(MESSAGE_STATE, data);
}

static Error _capture(void *p_user, const String &p_message, const Array &p_args, bool &r_captured) {
	r_captured = true;
	TimeServer *server = TimeServer::get_singleton();
	if (!server) {
		return OK;
	}
	if (p_message == "request" && p_args.size() == 1) {
		_send_state(server, p_args[0]);
	} else if (p_message == "set_paused" && p_args.size() == 2) {
		if (!server->is_builtin_clock(p_args[0])) {
			server->clock_set_paused(p_args[0], p_args[1]);
		}
	} else if (p_message == "set_speed" && p_args.size() == 2) {
		if (!server->is_builtin_clock(p_args[0]) && server->clock_get_kind(p_args[0]) != Clock::CLOCK_KIND_PLAY) {
			server->clock_set_time_scale(p_args[0], p_args[1]);
		}
	} else if (p_message == "set_time" && p_args.size() == 2) {
		if (!server->is_builtin_clock(p_args[0])) {
			server->clock_set_time(p_args[0], p_args[1]);
		}
	} else {
		r_captured = false;
	}
	return OK;
}

void register_capture() {
	EngineDebugger::register_message_capture(CAPTURE, EngineDebugger::Capture(nullptr, _capture));
}

void unregister_capture() {
	if (EngineDebugger::has_capture(CAPTURE)) {
		EngineDebugger::unregister_message_capture(CAPTURE);
	}
}

} // namespace TimeServerDebugger

#endif // DEBUG_ENABLED
