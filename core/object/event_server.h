/**************************************************************************/
/*  event_server.h                                                        */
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

#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// Tells everyone who listens about an event, without sender and listener knowing each other.
class EventServer : public Object {
	GDCLASS(EventServer, Object);

	static EventServer *singleton;

	struct EventListener {
		uint64_t id = 0; // Counts up from 1 over both lists: the order of the calls.
		ObjectID sender_id; // 0 if every sender counts.
		Callable listener;
	};

	// Removed callables go into r_released, which the caller destroys after unlocking:
	// the last reference to a callable may free objects and run script code.
	template <typename K>
	struct ListenerList {
		static constexpr uint32_t MIN_SWEEP_COUNT = 32;

		HashMap<K, LocalVector<EventListener>> entries;
		uint32_t count = 0; // Over all keys, with the freed ones that were not dropped yet.
		uint32_t sweep_count = MIN_SWEEP_COUNT;

		bool has(const K &p_key, ObjectID p_sender_id, const Callable &p_listener) const;
		void add(const K &p_key, const EventListener &p_entry, LocalVector<Callable> &r_released);
		bool remove(const K &p_key, ObjectID p_sender_id, const Callable &p_listener, LocalVector<Callable> &r_released);
		template <typename F>
		int remove_if(F p_condition, LocalVector<Callable> &r_released);
	};

	mutable Mutex mutex;
	ListenerList<StringName> event_listeners;
	ListenerList<ObjectID> sender_listeners;
	uint64_t last_id = 0;
	int emit_depth = 0; // Only used on the main thread.
	bool chain_stopped = false; // MAX_EMIT_DEPTH was reached: nothing is sent until the outermost event has returned. Main thread only.
#ifdef DEBUG_ENABLED
	HashSet<StringName> declared_names; // The project setting, read again only when a setting changed.
	uint32_t declared_names_version = 0; // Of the project settings. They start at 1.
	HashSet<StringName> warned_names;

	// One event as the debugger shows it. Texts, because the sender may be freed when it is read.
	struct EventRecord {
		uint64_t time_usec = 0; // Since the game started.
		ObjectID sender_id; // 0 if there was no sender.
		StringName event;
		String sender_text;
		String payload_text;
		int32_t listener_count = 0; // Without the listeners of the signal.
	};

	static constexpr uint32_t MAX_FRAME_RECORDS = 200;
	static constexpr int MAX_PAYLOAD_TEXT_LENGTH = 200;

	// Only used on the main thread, like the messages of the debugger.
	bool recording = false;
	bool building_record = false; // The texts of a record may run script code that sends events.
	LocalVector<EventRecord> records; // Of this frame.
	uint32_t left_out = 0; // Events of this frame without a record.
#endif

	// False if the same listener is there already.
	template <typename K>
	bool _add(ListenerList<K> &r_list, const K &p_key, ObjectID p_sender_id, const Callable &p_listener);
	// Sends an event of another thread. Its sender may be freed by now.
	void _emit_queued(ObjectID p_sender_id, const StringName &p_event, const Variant &p_payload);
#ifdef DEBUG_ENABLED
	// The warning for a name outside the declared names, only the first time. Otherwise empty.
	// The caller prints it: printing may run script code, which must not happen under the lock.
	String _take_name_warning(const StringName &p_event);
	// The messages of the debugger that start with "event_server:".
	static Error _capture(void *p_user, const String &p_message, const Array &p_args, bool &r_captured);
	void _record_event(Object *p_sender, ObjectID p_sender_id, const StringName &p_event, const Variant &p_payload, const LocalVector<Callable> &p_listeners);
#endif

protected:
	static void _bind_methods();

public:
	static constexpr int MAX_EMIT_DEPTH = 64;
	static constexpr const char *SETTING_NAMES = "application/events/declared_names";

	static EventServer *get_singleton() { return singleton; }
	static void register_settings();
	// The names declared in the project setting, without empty entries.
	static PackedStringArray get_declared_names();
	// Releases every listener before the script languages finish: script callables must not outlive them.
	void finish();
#ifdef DEBUG_ENABLED
	// Sends the records of this frame to the debugger, in one packet.
	void flush_records();
#endif

	Error add_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender = nullptr);
	Error add_sender_listener(Object *p_sender, const Callable &p_listener);
	void emit(Object *p_sender, const StringName &p_event, const Variant &p_payload = Variant());
	bool has_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender = nullptr) const;
	bool has_sender_listener(Object *p_sender, const Callable &p_listener) const;
	bool remove_listener(const StringName &p_event, const Callable &p_listener, Object *p_sender = nullptr);
	bool remove_sender_listener(Object *p_sender, const Callable &p_listener);
	int remove_all_listeners(Object *p_object);

	// For tests: the entries of both lists, with the freed ones that were not dropped yet.
	uint32_t get_stored_listener_count() const;

#ifdef TOOLS_ENABLED
	virtual void get_argument_options(const StringName &p_function, int p_idx, List<String> *r_options) const override;
#endif

	EventServer();
	~EventServer();
};
