/**************************************************************************/
/*  clock_label.cpp                                                       */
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

#include "clock_label.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/time_server.h"

// The clock does not run in the editor: the format is applied to a sample time (Saturday, 15 March 2025, 09:41:07),
// so the label can be placed and sized. The sample is not saved, the text property is not stored.
static String clock_label_sample(const String &p_format) {
	Dictionary values;
	values["year"] = 2025;
	values["month"] = 3;
	values["day"] = 15;
	values["weekday"] = 6;
	values["month_name"] = "March";
	values["weekday_name"] = "Saturday";
	values["weekday_count"] = 7;
	values["hour"] = 9;
	values["minute"] = 41;
	values["second"] = 7;
	values["d"] = 15;
	values["dd"] = "15";
	values["h"] = 9;
	values["hh"] = "09";
	values["m"] = 41;
	values["mm"] = "41";
	values["s"] = 7;
	values["ss"] = "07";
	return p_format.format(values);
}

void ClockLabel::_update_text() {
	if (Engine::get_singleton()->is_editor_hint()) {
		set_text(clock_label_sample(format));
		return;
	}
	const TimeServer *server = TimeServer::get_singleton();
	if (!server || !server->has_clock(clock)) {
		set_text(String());
		return;
	}
	set_text(server->clock_format(clock, format));
}

void ClockLabel::_unit_changed(const StringName &p_clock, int p_unit, int64_t p_value) {
	if (p_clock == clock && p_unit == (int)refresh) {
		_update_text();
	}
}

void ClockLabel::_clock_changed(const StringName &p_clock) {
	if (p_clock == clock) {
		_update_text();
	}
}

void ClockLabel::_validate_property(PropertyInfo &p_property) const {
	// The text comes from the clock: neither edited nor stored in the scene.
	if (p_property.name == "text") {
		p_property.usage = PROPERTY_USAGE_NONE;
	} else if (p_property.name == "clock") {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = TimeServer::get_clock_suggestions();
	}
}

void ClockLabel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->connect(SNAME("clock_unit_changed"), callable_mp(this, &ClockLabel::_unit_changed));
				server->connect(SNAME("clock_time_set"), callable_mp(this, &ClockLabel::_clock_changed));
				server->connect(SNAME("clock_paused_changed"), callable_mp(this, &ClockLabel::_clock_changed).unbind(1));
			}
			_update_text();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			TimeServer *server = TimeServer::get_singleton();
			if (server) {
				server->disconnect(SNAME("clock_unit_changed"), callable_mp(this, &ClockLabel::_unit_changed));
				server->disconnect(SNAME("clock_time_set"), callable_mp(this, &ClockLabel::_clock_changed));
				server->disconnect(SNAME("clock_paused_changed"), callable_mp(this, &ClockLabel::_clock_changed).unbind(1));
			}
		} break;
	}
}

void ClockLabel::set_clock(const StringName &p_clock) {
	clock = p_clock;
	if (is_inside_tree()) {
		_update_text();
	}
}

void ClockLabel::set_format(const String &p_format) {
	format = p_format;
	if (is_inside_tree()) {
		_update_text();
	}
}

void ClockLabel::set_refresh(Clock::ClockUnit p_unit) {
	ERR_FAIL_INDEX(p_unit, Clock::CLOCK_UNIT_MAX);
	refresh = p_unit;
}

void ClockLabel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_clock", "clock"), &ClockLabel::set_clock);
	ClassDB::bind_method(D_METHOD("get_clock"), &ClockLabel::get_clock);
	ClassDB::bind_method(D_METHOD("set_format", "format"), &ClockLabel::set_format);
	ClassDB::bind_method(D_METHOD("get_format"), &ClockLabel::get_format);
	ClassDB::bind_method(D_METHOD("set_refresh", "unit"), &ClockLabel::set_refresh);
	ClassDB::bind_method(D_METHOD("get_refresh"), &ClockLabel::get_refresh);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "format"), "set_format", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "refresh", PROPERTY_HINT_ENUM, "Second,Minute,Hour,Day,Month,Year"), "set_refresh", "get_refresh");
}
