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

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/thread.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#include "core/os/os.h"
#include "scene/main/node.h"
#endif

EventServer *EventServer::singleton = nullptr;

static bool _can_call(const Callable &p_listener) {
	// is_dead() already asks a custom callable for is_valid(), and in a safe order. The others also need their method.
	return !CallableServer::is_dead(p_listener) && (p_listener.is_custom() || p_listener.is_valid());
}

void EventServer::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::PACKED_STRING_ARRAY, SETTING_NAMES), PackedStringArray());
}

PackedStringArray EventServer::get_declared_names() {
	const ProjectSettings *project = ProjectSettings::get_singleton();
	if (!project) {
		return PackedStringArray();
	}
	const PackedStringArray setting = project->get_setting(SETTING_NAMES, PackedStringArray());
	PackedStringArray names;
	for (const String &name : setting) {
		if (!name.is_empty()) { // A new row in the project settings starts empty.
			names.push_back(name);
		}
	}
	return names;
}

#ifdef DEBUG_ENABLED
String EventServer::_take_name_warning(const StringName &p_event) {
	const ProjectSettings *project = ProjectSettings::get_singleton();
	if (!project) {
		return String();
	}
	// The version first: a list that changes in between is read again next time.
	const uint32_t version = project->get_version();
	bool outdated = false;
	{
		MutexLock lock(mutex);
		outdated = declared_names_version != version;
		if (!outdated && (declared_names.is_empty() || declared_names.has(p_event) || warned_names.has(p_event))) {
			return String();
		}
	}
	// The project settings have a lock of their own, so they are not read under this one.
	const PackedStringArray names = outdated ? get_declared_names() : PackedStringArray();

	MutexLock lock(mutex);
	if (outdated) {
		declared_names.clear();
		for (const String &name : names) {
			declared_names.insert(name);
		}
		declared_names_version = version;
	}
	if (declared_names.is_empty() || declared_names.has(p_event) || warned_names.has(p_event)) {
		return String();
	}
	warned_names.insert(p_event);

	StringName closest_name;
	float closest_similarity = 0.0;
	for (const StringName &name : declared_names) {
		const float similarity = String(name).similarity(p_event);
		if (similarity > closest_similarity) {
			closest_name = name;
			closest_similarity = similarity;
		}
	}
	String warning = vformat("The event \"%s\" is not in %s.", p_event, SETTING_NAMES);
	if (closest_similarity >= 0.4) { // The limit of InputMap::suggest_actions().
		warning += vformat(" Did you mean \"%s\"?", closest_name);
	}
	return warning;
}

Error EventServer::_capture(void *p_user, const String &p_message, const Array &p_args, bool &r_captured) {
	r_captured = p_message == "record" && p_args.size() == 1 && p_args[0].get_type() == Variant::BOOL;
	if (r_captured) {
		// What was recorded in this frame is still sent after a stop.
		static_cast<EventServer *>(p_user)->recording = p_args[0];
	}
	return OK;
}

static String _get_sender_text(Object *p_sender) {
	if (!p_sender) {
		return String();
	}
	const Node *node = Object::cast_to<Node>(p_sender);
	if (node && node->is_inside_tree()) {
		return vformat("%s (%s)", node->get_name(), node->get_path());
	}
	return p_sender->to_string();
}

void EventServer::_record_event(Object *p_sender, ObjectID p_sender_id, const StringName &p_event, const Variant &p_payload, const LocalVector<Callable> &p_listeners) {
	if (building_record || records.size() >= MAX_FRAME_RECORDS) {
		left_out++;
		return;
	}
	EventRecord record;
	record.time_usec = OS::get_singleton()->get_ticks_usec();
	record.sender_id = p_sender_id;
	record.event = p_event;
	for (const Callable &listener : p_listeners) {
		record.listener_count += _can_call(listener) ? 1 : 0;
	}

	// Both texts may run script code: it may send events, free the sender or stop the recording.
	building_record = true;
	record.sender_text = _get_sender_text(p_sender);
	record.payload_text = p_payload.stringify().left(MAX_PAYLOAD_TEXT_LENGTH);
	building_record = false;

	if (!recording) {
		return;
	}
	if (records.size() >= MAX_FRAME_RECORDS) {
		left_out++;
		return;
	}
	records.push_back(record);
}

void EventServer::flush_records() {
	if (records.is_empty() && left_out == 0) {
		return;
	}
	LocalVector<EventRecord> frame_records;
	SWAP(frame_records, records);
	const uint32_t frame_left_out = left_out;
	left_out = 0;
	if (!EngineDebugger::is_active()) {
		return;
	}
	Array rows;
	for (const EventRecord &record : frame_records) {
		rows.push_back(Array({ record.time_usec, record.sender_id, record.event, record.sender_text, record.payload_text, record.listener_count }));
	}
	Array batch;
	batch.push_back(rows);
	batch.push_back(frame_left_out);
	EngineDebugger::get_singleton()->send_message("event_server:batch", batch);
}
#endif

template <typename K>
bool EventServer::ListenerList<K>::has(const K &p_key, ObjectID p_sender_id, const Callable &p_listener) const {
	const LocalVector<EventListener> *list = entries.getptr(p_key);
	if (list) {
		for (const EventListener &entry : *list) {
			if (entry.sender_id == p_sender_id && CallableServer::is_same(entry.listener, p_listener)) {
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
		if ((*list)[i].sender_id == p_sender_id && CallableServer::is_same((*list)[i].listener, p_listener)) {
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
	ERR_FAIL_COND_V_MSG(!_can_call(p_listener), ERR_INVALID_PARAMETER, vformat("The listener for \"%s\" is not valid.", p_event));
	ERR_FAIL_COND_V_MSG(_is_freed(p_sender), ERR_INVALID_PARAMETER, vformat("The sender for \"%s\" was freed.", p_event));
	const ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
	const bool added = _add(event_listeners, p_event, sender_id, p_listener);
	ERR_FAIL_COND_V_MSG(!added, ERR_ALREADY_EXISTS, vformat("This listener was already added for \"%s\".", p_event));
#ifdef DEBUG_ENABLED
	const String warning = _take_name_warning(p_event);
	if (!warning.is_empty()) {
		WARN_PRINT(warning);
	}
#endif
	return OK;
}

Error EventServer::add_sender_listener(Object *p_sender, const Callable &p_listener) {
	ERR_FAIL_NULL_V_MSG(p_sender, ERR_INVALID_PARAMETER, "The sender must not be null. To hear all senders, use the signal \"event_emitted\".");
	ERR_FAIL_COND_V_MSG(_is_freed(p_sender), ERR_INVALID_PARAMETER, "The sender was freed.");
	ERR_FAIL_COND_V_MSG(!_can_call(p_listener), ERR_INVALID_PARAMETER, "The listener for a sender is not valid.");
	const ObjectID sender_id = p_sender->get_instance_id();
	const bool added = _add(sender_listeners, sender_id, sender_id, p_listener);
	ERR_FAIL_COND_V_MSG(!added, ERR_ALREADY_EXISTS, "This listener was already added for this sender.");
	return OK;
}

void EventServer::_emit_queued(ObjectID p_sender_id, const StringName &p_event, const Variant &p_payload) {
	emit(ObjectDB::get_instance(p_sender_id), p_event, p_payload);
}

void EventServer::emit(Object *p_sender, const StringName &p_event, const Variant &p_payload) {
	ERR_FAIL_COND_MSG(p_event.is_empty(), "The event name must not be empty.");
	// Read only once: a sender that is freed in between must not turn into "every sender".
	ObjectID sender_id = p_sender ? p_sender->get_instance_id() : ObjectID();
#ifdef DEBUG_ENABLED
	// Before the event goes to the main thread, so the stack shows who sent it.
	const String warning = _take_name_warning(p_event);
	if (!warning.is_empty()) {
		WARN_PRINT(warning);
	}
#endif
	if (!Thread::is_main_thread()) {
		// Not get_singleton(): a thread may have a queue of its own.
		CallQueue *queue = MessageQueue::get_main_singleton();
		ERR_FAIL_NULL(queue);
		queue->push_callable(callable_mp(this, &EventServer::_emit_queued), sender_id, p_event, p_payload);
		return;
	}
	if (chain_stopped) {
		return; // One error for the whole chain. The depth alone does not end it: with two listeners that send, each level doubles the calls.
	}
	if (emit_depth >= MAX_EMIT_DEPTH) {
		chain_stopped = true; // Before the error: printing may run script code that sends events.
		ERR_FAIL_MSG(vformat("The event \"%s\" was not sent: %d events are already running inside each other. Do two listeners send each other's event?", p_event, MAX_EMIT_DEPTH));
	}

	// First, so it is lowered last: releasing the copied listeners may run script code that sends events too.
	struct DepthScope {
		int &depth;
		bool &stopped;
		DepthScope(int &r_depth, bool &r_stopped) :
				depth(r_depth), stopped(r_stopped) { depth++; }
		~DepthScope() {
			depth--;
			if (depth == 0) {
				stopped = false;
			}
		}
	} depth_scope(emit_depth, chain_stopped);

	Object *sender = p_sender && ObjectDB::get_instance(sender_id) == p_sender ? p_sender : nullptr;
	// Copies: a listener may change the variables that the caller passed.
	Variant sender_value = sender;
	if (sender_value.is_null()) {
		// Freed, or another thread just dropped the last reference: only those who listen to every sender hear it.
		sender = nullptr;
		sender_id = ObjectID();
	}
	const Variant event_value = p_event;
	const Variant payload_value = p_payload;
	const Variant *args[3] = { &sender_value, &event_value, &payload_value };

	// The matching listeners are copied, then called without the lock: they may send, add and remove.
	LocalVector<Callable> listeners;
	{
		MutexLock lock(mutex);
		const LocalVector<EventListener> *by_event = event_listeners.entries.getptr(p_event);
		const LocalVector<EventListener> *by_sender = sender ? sender_listeners.entries.getptr(sender_id) : nullptr;
		const uint32_t event_count = by_event ? by_event->size() : 0;
		const uint32_t sender_count = by_sender ? by_sender->size() : 0;
		listeners.reserve(event_count + sender_count);
		// Both lists are sorted by id already.
		uint32_t i = 0;
		uint32_t j = 0;
		while (i < event_count || j < sender_count) {
			const bool event_next = j == sender_count || (i < event_count && (*by_event)[i].id < (*by_sender)[j].id);
			const EventListener &entry = event_next ? (*by_event)[i++] : (*by_sender)[j++];
			if (entry.sender_id.is_null() || entry.sender_id == sender_id) {
				listeners.push_back(entry.listener);
			}
		}
	}

#ifdef DEBUG_ENABLED
	// Before the listeners: this event stands above the events they send.
	if (unlikely(recording)) {
		_record_event(sender, sender_id, event_value, payload_value, listeners);
	}
#endif

	// A listener may free the sender: the next ones get null instead of a freed object.
	const auto drop_freed_sender = [&]() {
		if (sender && ObjectDB::get_instance(sender_id) == nullptr) {
			sender = nullptr;
			sender_value = sender;
		}
	};
	for (const Callable &listener : listeners) {
		if (!_can_call(listener)) {
			continue; // Freed, maybe by a listener before it.
		}
		drop_freed_sender();
		Variant result;
		Callable::CallError ce;
		listener.callp(args, 3, result, ce);
		if (ce.error != Callable::CallError::CALL_OK) {
			ERR_PRINT(vformat("A listener of \"%s\" failed: %s.", event_value, Variant::get_callable_error_text(listener, args, 3, ce)));
		}
	}
	drop_freed_sender();
	emit_signalp(SNAME("event_emitted"), args, 3);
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
#ifdef DEBUG_ENABLED
	warned_names.clear();
	recording = false;
	records.clear();
	left_out = 0;
#endif
}

#ifdef TOOLS_ENABLED
void EventServer::get_argument_options(const StringName &p_function, int p_idx, List<String> *r_options) const {
	const String pf = p_function;
	if ((p_idx == 0 && (pf == "add_listener" || pf == "has_listener" || pf == "remove_listener")) || (p_idx == 1 && pf == "emit")) {
		for (const String &name : get_declared_names()) {
			r_options->push_back(name.quote());
		}
	}
	Object::get_argument_options(p_function, p_idx, r_options);
}
#endif

void EventServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_listener", "event", "listener", "sender"), &EventServer::add_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("add_sender_listener", "sender", "listener"), &EventServer::add_sender_listener);
	ClassDB::bind_method(D_METHOD("emit", "sender", "event", "payload"), &EventServer::emit, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_listener", "event", "listener", "sender"), &EventServer::has_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_sender_listener", "sender", "listener"), &EventServer::has_sender_listener);
	ClassDB::bind_method(D_METHOD("remove_all_listeners", "object"), &EventServer::remove_all_listeners);
	ClassDB::bind_method(D_METHOD("remove_listener", "event", "listener", "sender"), &EventServer::remove_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("remove_sender_listener", "sender", "listener"), &EventServer::remove_sender_listener);

	ADD_SIGNAL(MethodInfo("event_emitted", PropertyInfo(Variant::OBJECT, "sender"), PropertyInfo(Variant::STRING_NAME, "event"), PropertyInfo(Variant::NIL, "payload", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT)));

	BIND_CONSTANT(MAX_EMIT_DEPTH);
}

EventServer::EventServer() {
	singleton = this;
#ifdef DEBUG_ENABLED
	EngineDebugger::register_message_capture("event_server", EngineDebugger::Capture(this, &EventServer::_capture));
#endif
}

EventServer::~EventServer() {
#ifdef DEBUG_ENABLED
	if (EngineDebugger::has_capture("event_server")) { // The debugger drops all of them when it ends.
		EngineDebugger::unregister_message_capture("event_server");
	}
#endif
	finish();
	singleton = nullptr;
}
