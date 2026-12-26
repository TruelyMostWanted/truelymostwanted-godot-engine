/**************************************************************************/
/*  named_event.cpp                                                       */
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

#include "named_event.h"

#include "core/config/engine.h"
#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/event_server.h"

void NamedEvent::set_event_name(const StringName &p_event_name) {
	if (event_name == p_event_name) {
		return;
	}
	event_name = p_event_name;
	emit_changed();
}

StringName NamedEvent::get_event_name() const {
	return event_name;
}

void NamedEvent::set_payload(const Variant &p_payload) {
	payload = p_payload;
	emit_changed();
}

Variant NamedEvent::get_payload() const {
	return payload;
}

void NamedEvent::emit(Object *p_sender) const {
	EventServer *server = EventServer::get_singleton();
	ERR_FAIL_NULL(server);
	// Copies: a listener may change this event, or the list that it gets. A resource is the same for everyone.
	const StringName sent_name = event_name;
	const Variant sent_payload = payload.get_type() == Variant::OBJECT ? payload : payload.duplicate(true);
	server->emit(p_sender, sent_name, sent_payload);
}

void NamedEvent::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint() || p_property.name != "event_name") {
		return;
	}
	const PackedStringArray names = EventServer::get_declared_names();
	if (!names.is_empty()) {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = String(",").join(names);
	}
}

void NamedEvent::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_event_name", "event_name"), &NamedEvent::set_event_name);
	ClassDB::bind_method(D_METHOD("get_event_name"), &NamedEvent::get_event_name);
	ClassDB::bind_method(D_METHOD("set_payload", "payload"), &NamedEvent::set_payload);
	ClassDB::bind_method(D_METHOD("get_payload"), &NamedEvent::get_payload);
	ClassDB::bind_method(D_METHOD("emit", "sender"), &NamedEvent::emit, DEFVAL(Variant()));

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "event_name"), "set_event_name", "get_event_name");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "payload", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT), "set_payload", "get_payload");
}

void NamedEvents::set_events(const TypedArray<NamedEvent> &p_events) {
	const Callable changed = callable_mp((Resource *)this, &Resource::emit_changed);
	for (const Variant &old : events) {
		const Ref<NamedEvent> event = old;
		if (event.is_valid() && event->is_connected(CoreStringName(changed), changed)) {
			event->disconnect(CoreStringName(changed), changed);
		}
	}
	events = p_events;
	for (const Variant &item : events) {
		const Ref<NamedEvent> event = item;
		if (event.is_valid() && !event->is_connected(CoreStringName(changed), changed)) {
			event->connect(CoreStringName(changed), changed);
		}
	}
	emit_changed();
}

TypedArray<NamedEvent> NamedEvents::get_events() const {
	return events;
}

void NamedEvents::emit(Object *p_sender) const {
	const ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
	const Array sent = events.duplicate(); // A listener may change the list, that counts from the next time on.
	for (const Variant &item : sent) {
		const Ref<NamedEvent> event = item;
		if (event.is_valid()) {
			event->emit(ObjectDB::get_instance(sender_id)); // `null` if a listener freed the sender.
		}
	}
}

void NamedEvents::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_events", "events"), &NamedEvents::set_events);
	ClassDB::bind_method(D_METHOD("get_events"), &NamedEvents::get_events);
	ClassDB::bind_method(D_METHOD("emit", "sender"), &NamedEvents::emit, DEFVAL(Variant()));

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "events", PROPERTY_HINT_ARRAY_TYPE, NamedEvent::get_class_static()), "set_events", "get_events");
}
