/**************************************************************************/
/*  timer_label.cpp                                                       */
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

#include "timer_label.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/time_server.h"
#include "scene/main/timer.h"

Timer *TimerLabel::_get_timer() const {
	if (!is_inside_tree() || timer.is_empty()) {
		return nullptr;
	}
	return Object::cast_to<Timer>(get_node_or_null(timer));
}

void TimerLabel::_connect_timer() {
	_disconnect_timer();
	Timer *target = _get_timer();
	if (!target) {
		return;
	}
	connected = target->get_instance_id();
	target->connect(SNAME("started"), callable_mp(this, &TimerLabel::_update_text));
	target->connect(SNAME("stopped"), callable_mp(this, &TimerLabel::_update_text));
	target->connect(SNAME("timeout"), callable_mp(this, &TimerLabel::_update_text));
	target->connect(SNAME("pause_changed"), callable_mp(this, &TimerLabel::_update_text).unbind(1));
}

void TimerLabel::_disconnect_timer() {
	Object *old = ObjectDB::get_instance(connected);
	connected = ObjectID();
	if (!old) {
		return;
	}
	old->disconnect(SNAME("started"), callable_mp(this, &TimerLabel::_update_text));
	old->disconnect(SNAME("stopped"), callable_mp(this, &TimerLabel::_update_text));
	old->disconnect(SNAME("timeout"), callable_mp(this, &TimerLabel::_update_text));
	old->disconnect(SNAME("pause_changed"), callable_mp(this, &TimerLabel::_update_text).unbind(1));
}

void TimerLabel::_update_text() {
	const Timer *target = _get_timer();
	// Every frame while the timer runs, idle otherwise (works for every Timer, no tick_interval needed).
	set_process(target && !target->is_stopped() && !target->is_paused());
	if (!target) {
		set_text(String());
		return;
	}
	const bool countdown = target->get_tick_mode() == TimerInfo::TICK_MODE_COUNTDOWN;
	set_text(TimeServer::format_time(target->get_current_time(), format, round_up && countdown));
}

void TimerLabel::_validate_property(PropertyInfo &p_property) const {
	// The text comes from the timer: neither edited nor stored in the scene.
	if (p_property.name == "text") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void TimerLabel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY:
		case NOTIFICATION_ENTER_TREE: {
			if (connected.is_null() || !ObjectDB::get_instance(connected)) {
				_connect_timer(); // The timer may be a later sibling: READY tries again.
			}
			_update_text();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_disconnect_timer();
			set_process(false);
		} break;
		case NOTIFICATION_PROCESS: {
			_update_text();
		} break;
	}
}

void TimerLabel::set_timer(const NodePath &p_timer) {
	timer = p_timer;
	if (is_inside_tree()) {
		_connect_timer();
		_update_text();
	}
}

void TimerLabel::set_format(const String &p_format) {
	format = p_format;
	if (is_inside_tree()) {
		_update_text();
	}
}

void TimerLabel::set_round_up(bool p_round_up) {
	round_up = p_round_up;
	if (is_inside_tree()) {
		_update_text();
	}
}

void TimerLabel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_timer", "timer"), &TimerLabel::set_timer);
	ClassDB::bind_method(D_METHOD("get_timer"), &TimerLabel::get_timer);
	ClassDB::bind_method(D_METHOD("set_format", "format"), &TimerLabel::set_format);
	ClassDB::bind_method(D_METHOD("get_format"), &TimerLabel::get_format);
	ClassDB::bind_method(D_METHOD("set_round_up", "round_up"), &TimerLabel::set_round_up);
	ClassDB::bind_method(D_METHOD("is_round_up"), &TimerLabel::is_round_up);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "timer", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Timer"), "set_timer", "get_timer");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "format"), "set_format", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "round_up"), "set_round_up", "is_round_up");
}
