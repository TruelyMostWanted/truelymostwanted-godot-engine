/**************************************************************************/
/*  event_server.cpp                                                      */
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

#include "event_server.h"

#include "core/object/callable_server.h"
#include "core/object/class_db.h"

EventServer *EventServer::singleton = nullptr;

template <typename K>
bool EventServer::ListenerList<K>::has(const K &p_key, ObjectID p_sender_id, const Callable &p_listener) const {
	const LocalVector<EventListener> *list = entries.getptr(p_key);
	if (list) {
		for (const EventListener &entry : *list) {
			if (entry.sender_id == p_sender_id && entry.listener == p_listener) {
				return true;
			}
		}
	}
	return false;
}

template <typename K>
void EventServer::ListenerList<K>::add(const K &p_key, const EventListener &p_entry, LocalVector<Callable> &r_released) {
	entries[p_key].push_back(p_entry);
	count++;
	if (count < sweep_count) {
		return;
	}
	// The whole list counts, not one key: senders that come and go leave many keys with one entry each.
	remove_if([](const EventListener &p_stored) {
		return CallableServer::is_dead(p_stored.listener) || (p_stored.sender_id.is_valid() && ObjectDB::get_instance(p_stored.sender_id) == nullptr);
	},
			r_released);
	sweep_count = MAX(MIN_SWEEP_COUNT, count * 2);
}

template <typename K>
bool EventServer::ListenerList<K>::remove(const K &p_key, ObjectID p_sender_id, const Callable &p_listener, LocalVector<Callable> &r_released) {
	LocalVector<EventListener> *list = entries.getptr(p_key);
	if (!list) {
		return false;
	}
	for (uint32_t i = 0; i < list->size(); i++) {
		if ((*list)[i].sender_id == p_sender_id && (*list)[i].listener == p_listener) {
			r_released.push_back((*list)[i].listener);
			list->remove_at(i);
			count--;
			if (list->is_empty()) {
				entries.erase(p_key);
			}
			return true;
		}
	}
	return false;
}

template <typename K>
template <typename F>
int EventServer::ListenerList<K>::remove_if(F p_condition, LocalVector<Callable> &r_released) {
	int removed = 0;
	LocalVector<K> emptied;
	for (KeyValue<K, LocalVector<EventListener>> &kv : entries) {
		LocalVector<EventListener> &list = kv.value;
		uint32_t kept = 0;
		for (uint32_t i = 0; i < list.size(); i++) {
			if (p_condition(list[i])) {
				r_released.push_back(list[i].listener);
				removed++;
				continue;
			}
			if (kept != i) {
				list[kept] = list[i];
			}
			kept++;
		}
		list.resize(kept);
		if (kept == 0) {
			emptied.push_back(kv.key);
		}
	}
	for (const K &key : emptied) {
		entries.erase(key);
	}
	count -= removed;
	return removed;
}

template <typename K>
bool EventServer::_add(ListenerList<K> &r_list, const K &p_key, ObjectID p_sender_id, const Callable &p_listener) {
	LocalVector<Callable> released; // Before the lock, so it is destroyed after unlocking.
	MutexLock lock(mutex);
	if (r_list.has(p_key, p_sender_id, p_listener)) {
		return false;
	}
	EventListener entry;
	entry.id = ++last_id;
	entry.sender_id = p_sender_id;
	entry.listener = p_listener;
	r_list.add(p_key, entry, released);
	return true;
}

// A live object never has the ID 0, so 0 must not be taken for "every sender" or for a static listener.
// GCC and Clang may drop the write of 0 in ~Object, so ObjectDB is asked too.
// A new object in the same memory cannot be told apart.
static bool _is_freed(const Object *p_object) {
	return p_object && ObjectDB::get_instance(p_object->get_instance_id()) != p_object;
}

Error EventServer::add_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender) {
	ERR_FAIL_COND_V_MSG(p_event.is_empty(), ERR_INVALID_PARAMETER, "The event name must not be empty.");
	ERR_FAIL_COND_V_MSG(!p_listener.is_valid(), ERR_INVALID_PARAMETER, vformat("The listener for \"%s\" is not valid.", p_event));
	ERR_FAIL_COND_V_MSG(_is_freed(p_sender), ERR_INVALID_PARAMETER, vformat("The sender for \"%s\" was freed.", p_event));
	const ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
	const bool added = _add(event_listeners, p_event, sender_id, p_listener);
	ERR_FAIL_COND_V_MSG(!added, ERR_ALREADY_EXISTS, vformat("This listener was already added for \"%s\".", p_event));
	return OK;
}

Error EventServer::add_sender_listener(Object *p_sender, const Callable &p_listener) {
	ERR_FAIL_NULL_V_MSG(p_sender, ERR_INVALID_PARAMETER, "The sender must not be null. To hear all senders, use the signal \"event_emitted\".");
	ERR_FAIL_COND_V_MSG(_is_freed(p_sender), ERR_INVALID_PARAMETER, "The sender was freed.");
	ERR_FAIL_COND_V_MSG(!p_listener.is_valid(), ERR_INVALID_PARAMETER, "The listener for a sender is not valid.");
	const ObjectID sender_id = p_sender->get_instance_id();
	const bool added = _add(sender_listeners, sender_id, sender_id, p_listener);
	ERR_FAIL_COND_V_MSG(!added, ERR_ALREADY_EXISTS, "This listener was already added for this sender.");
	return OK;
}

bool EventServer::has_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender) const {
	if (_is_freed(p_sender) || CallableServer::is_dead(p_listener)) {
		return false; // Its entry may still be stored.
	}
	const ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
	MutexLock lock(mutex);
	return event_listeners.has(p_event, sender_id, p_listener);
}

bool EventServer::has_sender_listener(Object *p_sender, const Callable &p_listener) const {
	if (!p_sender || _is_freed(p_sender) || CallableServer::is_dead(p_listener)) {
		return false;
	}
	const ObjectID sender_id = p_sender->get_instance_id();
	MutexLock lock(mutex);
	return sender_listeners.has(sender_id, sender_id, p_listener);
}

bool EventServer::remove_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender) {
	if (_is_freed(p_sender) || CallableServer::is_dead(p_listener)) {
		return false; // Its entry is dropped later, with all freed ones.
	}
	const ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
	LocalVector<Callable> released;
	MutexLock lock(mutex);
	return event_listeners.remove(p_event, sender_id, p_listener, released);
}

bool EventServer::remove_sender_listener(Object *p_sender, const Callable &p_listener) {
	if (!p_sender || _is_freed(p_sender) || CallableServer::is_dead(p_listener)) {
		return false;
	}
	const ObjectID sender_id = p_sender->get_instance_id();
	LocalVector<Callable> released;
	MutexLock lock(mutex);
	return sender_listeners.remove(sender_id, sender_id, p_listener, released);
}

int EventServer::remove_all_listeners(Object *p_object) {
	ERR_FAIL_NULL_V_MSG(p_object, 0, "The object must not be null.");
	ERR_FAIL_COND_V_MSG(_is_freed(p_object), 0, "The object was freed.");
	const ObjectID object_id = p_object->get_instance_id();
	const auto is_of_object = [object_id](const EventListener &p_stored) {
		return p_stored.listener.get_object_id() == object_id;
	};
	LocalVector<Callable> released;
	MutexLock lock(mutex);
	return event_listeners.remove_if(is_of_object, released) + sender_listeners.remove_if(is_of_object, released);
}

uint32_t EventServer::get_stored_listener_count() const {
	MutexLock lock(mutex);
	return event_listeners.count + sender_listeners.count;
}

void EventServer::finish() {
	const auto all = [](const EventListener &) { return true; };
	LocalVector<Callable> released;
	MutexLock lock(mutex);
	event_listeners.remove_if(all, released);
	sender_listeners.remove_if(all, released);
	event_listeners.sweep_count = event_listeners.MIN_SWEEP_COUNT;
	sender_listeners.sweep_count = sender_listeners.MIN_SWEEP_COUNT;
}

void EventServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_listener", "event", "listener", "sender"), &EventServer::add_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("add_sender_listener", "sender", "listener"), &EventServer::add_sender_listener);
	ClassDB::bind_method(D_METHOD("has_listener", "event", "listener", "sender"), &EventServer::has_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_sender_listener", "sender", "listener"), &EventServer::has_sender_listener);
	ClassDB::bind_method(D_METHOD("remove_all_listeners", "object"), &EventServer::remove_all_listeners);
	ClassDB::bind_method(D_METHOD("remove_listener", "event", "listener", "sender"), &EventServer::remove_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("remove_sender_listener", "sender", "listener"), &EventServer::remove_sender_listener);
}

EventServer::EventServer() {
	singleton = this;
}

EventServer::~EventServer() {
	finish();
	singleton = nullptr;
}
