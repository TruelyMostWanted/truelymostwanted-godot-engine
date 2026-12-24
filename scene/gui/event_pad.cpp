/**************************************************************************/
/*  event_pad.cpp                                                         */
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

#include "event_pad.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/event_server.h"

void EventPad::_notification(int p_what) {
	// The warnings depend on the declared names in the project settings, as in `CallablePad`.
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Callable changed = callable_mp(this, &EventPad::_events_changed);
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (settings && !settings->is_connected(SNAME("settings_changed"), changed)) {
				settings->connect(SNAME("settings_changed"), changed);
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (settings && settings->is_connected(SNAME("settings_changed"), changed)) {
				settings->disconnect(SNAME("settings_changed"), changed);
			}
		} break;
	}
}

void EventPad::_events_changed() {
	update_configuration_warnings();
}

void EventPad::_send(const Ref<NamedEvents> &p_events) {
	const Ref<NamedEvents> sent = p_events; // A listener may give the pad other events.
	if (sent.is_null() || !is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	sent->emit(this);
}

void EventPad::pressed() {
	if (!is_toggle_mode()) {
		_send(events);
	}
}

void EventPad::toggled(bool p_pressed) {
	if (!p_pressed) {
		_send(events_when_off);
	} else if (!_is_press_repeated()) { // A lit pad of a group that is pressed again stays lit.
		_send(events);
	}
}

void EventPad::_set_events(Ref<NamedEvents> &r_events, const Ref<NamedEvents> &p_new_events) {
	if (r_events == p_new_events) {
		return;
	}
	// Counted, because both properties can have the same file.
	const Callable changed = callable_mp(this, &EventPad::_events_changed);
	if (r_events.is_valid()) {
		r_events->disconnect_changed(changed);
	}
	r_events = p_new_events;
	if (r_events.is_valid()) {
		r_events->connect_changed(changed, CONNECT_REFERENCE_COUNTED);
	}
	update_configuration_warnings();
}

void EventPad::set_events(const Ref<NamedEvents> &p_events) {
	_set_events(events, p_events);
}

void EventPad::set_events_when_off(const Ref<NamedEvents> &p_events_when_off) {
	_set_events(events_when_off, p_events_when_off);
}

PackedStringArray EventPad::get_configuration_warnings() const {
	PackedStringArray warnings = Pad::get_configuration_warnings();

	const bool has_events = events.is_valid() && !events->get_events().is_empty();
	const bool has_events_when_off = events_when_off.is_valid() && !events_when_off->get_events().is_empty();
	if (!has_events && !(is_toggle_mode() && has_events_when_off)) {
		warnings.push_back(RTR("No events are set: pressing this pad does nothing. Add a NamedEvent to \"events\"."));
	}
	if (has_events_when_off && !is_toggle_mode()) {
		warnings.push_back(RTR("\"events_when_off\" is never sent. Turn on \"toggle_mode\"."));
	}

	const PackedStringArray declared = EventServer::get_declared_names();
	for (const Ref<NamedEvents> &file : { events, events_when_off }) {
		if (file.is_null()) {
			continue;
		}
		for (const Variant &item : file->get_events()) {
			const Ref<NamedEvent> event = item;
			String warning;
			if (event.is_null() || event->get_event_name().is_empty()) {
				warning = RTR("An event has no name. Set \"event_name\".");
			} else if (!declared.is_empty() && !declared.has(event->get_event_name())) {
				warning = vformat(RTR("The event name \"%s\" is not declared in the project setting \"%s\"."), event->get_event_name(), EventServer::SETTING_NAMES);
			}
			// The same event can be there twice, one warning is enough.
			if (!warning.is_empty() && !warnings.has(warning)) {
				warnings.push_back(warning);
			}
		}
	}
	return warnings;
}

void EventPad::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_events", "events"), &EventPad::set_events);
	ClassDB::bind_method(D_METHOD("get_events"), &EventPad::get_events);
	ClassDB::bind_method(D_METHOD("set_events_when_off", "events_when_off"), &EventPad::set_events_when_off);
	ClassDB::bind_method(D_METHOD("get_events_when_off"), &EventPad::get_events_when_off);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "events", PROPERTY_HINT_RESOURCE_TYPE, NamedEvents::get_class_static()), "set_events", "get_events");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "events_when_off", PROPERTY_HINT_RESOURCE_TYPE, NamedEvents::get_class_static()), "set_events_when_off", "get_events_when_off");
}
