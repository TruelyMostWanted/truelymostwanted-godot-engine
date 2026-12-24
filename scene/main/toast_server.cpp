/**************************************************************************/
/*  toast_server.cpp                                                      */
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

#include "toast_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"

ToastServer *ToastServer::singleton = nullptr;

uint32_t ToastServer::LookHasher::hash(const ToastMessage *p_toast) {
	uint32_t h = hash_murmur3_one_32(p_toast->get_title().hash());
	h = hash_murmur3_one_32(p_toast->get_text().hash(), h);
	h = hash_murmur3_one_32(p_toast->get_kind(), h);
	return hash_fmix32(h); // Icon and color are rarely the only difference, the comparator looks at them.
}

void ToastServer::_toast_changed(ToastMessage *p_toast, ToastMessage::Part p_part) {
	ToastServer *server = singleton;
	if (!server) {
		return;
	}
	MutexLock lock(server->mutex);
	ToastEntry *entry = server->entries.getptr(p_toast);
	if (!entry) {
		return;
	}
	switch (p_part) {
		case ToastMessage::PART_LOOK: {
			server->looks_outdated = true;
			server->look_changed = true;
			server->changed = server->changed || entry->shown;
		} break;
		case ToastMessage::PART_TIME: {
			server->_restart_time(*entry);
		} break;
		case ToastMessage::PART_PRIORITY: {
			server->changed = true;
		} break;
	}
}

int64_t ToastServer::_get_full_time(const Ref<ToastMessage> &p_toast) const {
	const TimeSpan duration = p_toast->get_duration();
	return duration == TimeSpan() ? default_duration.total_microseconds : duration.total_microseconds;
}

void ToastServer::_restart_time(ToastEntry &r_entry) {
	r_entry.remaining_usec = r_entry.shown ? _get_full_time(r_entry.toast) : TIME_NOT_STARTED;
}

ToastServer::ToastEntry *ToastServer::_find_equal(const Ref<ToastMessage> &p_toast) {
	if (ToastEntry *entry = entries.getptr(p_toast.ptr())) {
		return entry; // The same object.
	}
	if (looks_outdated) {
		looks.clear();
		for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
			looks.insert(kv.key); // Of two that became equal the older one stays.
		}
		looks_outdated = false;
	}
	HashSet<const ToastMessage *, LookHasher, LookComparator>::Iterator found = looks.find(p_toast.ptr());
	return found ? entries.getptr(*found) : nullptr;
}

String ToastServer::_get_name(const Ref<ToastMessage> &p_toast) {
	const String text = p_toast->get_text();
	return text.is_empty() ? p_toast->get_title() : text;
}

// The most important one, then the oldest.
Ref<ToastMessage> ToastServer::_find_next_waiting() const {
	const ToastEntry *next = nullptr;
	for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
		if (!kv.value.shown && (!next || kv.value.toast->get_priority() > next->toast->get_priority())) {
			next = &kv.value;
		}
	}
	return next ? next->toast : Ref<ToastMessage>();
}

// Sends the oldest of the least important visible toasts back to the queue. It keeps the rest of its time.
bool ToastServer::_make_room(int p_below_priority) {
	ToastEntry *least = nullptr;
	for (KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
		if (kv.value.shown && (!least || kv.value.toast->get_priority() < least->toast->get_priority())) {
			least = &kv.value;
		}
	}
	if (!least || least->toast->get_priority() >= p_below_priority) {
		return false;
	}
	least->shown = false;
	shown.erase(least->toast);
	return true;
}

bool ToastServer::_remove(const Ref<ToastMessage> &p_toast, CloseReason p_reason) {
	const ToastEntry *entry = entries.getptr(p_toast.ptr());
	if (!entry) {
		return false;
	}
	// The events keep the toast alive, so no script of it is freed under the lock.
	if (entry->repeated) {
		events.push_back({ entry->toast, Event::REPEATED, entry->repeat_count });
	}
	events.push_back({ entry->toast, Event::CLOSED, p_reason });
	if (entry->shown) {
		shown.erase(entry->toast);
	}
	entries.erase(p_toast.ptr());
	looks_outdated = true;
	changed = true;
	return true;
}

void ToastServer::_remove_blank() {
	LocalVector<Ref<ToastMessage>> blank;
	for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
		if (kv.value.toast->is_blank()) {
			blank.push_back(kv.value.toast);
		}
	}
	for (const Ref<ToastMessage> &toast : blank) {
		_remove(toast, CLOSE_REASON_SCRIPT);
	}
}

void ToastServer::_count_time(int64_t p_usec) {
	LocalVector<Ref<ToastMessage>> expired;
	for (const Ref<ToastMessage> &toast : shown) {
		if (toast->is_persistent()) {
			continue;
		}
		ToastEntry *entry = entries.getptr(toast.ptr());
		entry->remaining_usec -= p_usec;
		if (entry->remaining_usec <= 0) {
			expired.push_back(toast);
		}
	}
	for (const Ref<ToastMessage> &toast : expired) {
		_remove(toast, CLOSE_REASON_EXPIRED);
	}
}

// Drops the oldest of the least important waiting toasts until the rest is allowed to wait.
void ToastServer::_drop_waiting() {
	int64_t excess = int64_t(entries.size()) - int64_t(shown.size()) - max_waiting_count;
	if (excess <= 0) {
		return;
	}
	LocalVector<Ref<ToastMessage>> dropped;
	for (int priority = 0; priority < ToastMessage::PRIORITY_MAX && excess > 0; priority++) {
		for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
			if (excess > 0 && !kv.value.shown && kv.value.toast->get_priority() == priority) {
				dropped.push_back(kv.value.toast);
				excess--;
			}
		}
	}
	for (const Ref<ToastMessage> &toast : dropped) {
		_remove(toast, CLOSE_REASON_DROPPED);
	}
}

void ToastServer::_collect_repeated() {
	if (!any_repeated) {
		return;
	}
	any_repeated = false;
	for (KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
		if (kv.value.repeated) {
			kv.value.repeated = false;
			events.push_back({ kv.value.toast, Event::REPEATED, kv.value.repeat_count });
		}
	}
}

// Fills the free places. The view measures without the lock, because an own look runs a script. So each step looks at
// the queue again: another thread or that script could have changed it.
void ToastServer::_place_toasts(const View *p_view) {
	LocalVector<Ref<ToastMessage>> before;
	{
		MutexLock lock(mutex);
		before = shown;
	}

	// The view has less room than before, or a toast became taller.
	while (_get_active_view() == p_view) {
		LocalVector<Ref<ToastMessage>> toasts;
		{
			MutexLock lock(mutex);
			toasts = shown;
		}
		if (toasts.size() <= 1 || p_view->can_show_toasts(toasts)) {
			break;
		}
		MutexLock lock(mutex);
		_make_room(ToastMessage::PRIORITY_MAX);
	}

	while (_get_active_view() == p_view) {
		Ref<ToastMessage> next;
		LocalVector<Ref<ToastMessage>> toasts;
		{
			MutexLock lock(mutex);
			next = _find_next_waiting();
			toasts = shown;
		}
		if (next.is_null()) {
			break;
		}
		toasts.push_back(next);
		const bool fits = toasts.size() == 1 || p_view->can_show_toasts(toasts);

		MutexLock lock(mutex);
		ToastEntry *entry = entries.getptr(next.ptr());
		if (!entry) {
			continue; // Closed in the meantime.
		}
		if (fits) {
			entry->shown = true;
			if (entry->remaining_usec == TIME_NOT_STARTED) {
				entry->remaining_usec = _get_full_time(next);
			}
			shown.push_back(next);
		} else if (!_make_room(next->get_priority())) {
			break;
		}
	}

	MutexLock lock(mutex);
	for (const Ref<ToastMessage> &toast : shown) {
		if (!before.has(toast)) {
			events.push_back({ toast, Event::SHOWN, 0 });
		}
	}
}

void ToastServer::_update_view(View *p_view, bool p_changed) {
	if (drawn_view && drawn_view != p_view) {
		View *previous = drawn_view;
		drawn_view = nullptr;
		previous->update_toasts(LocalVector<Ref<ToastMessage>>());
	}
	// The script of an own look could have removed the view.
	if (!p_view || p_view != _get_active_view() || (!p_changed && drawn_view == p_view)) {
		return;
	}
	LocalVector<Ref<ToastMessage>> toasts;
	{
		MutexLock lock(mutex);
		toasts = shown;
	}
	drawn_view = p_view;
	p_view->update_toasts(toasts);
}

void ToastServer::_emit_events() {
	LocalVector<Event> due;
	{
		MutexLock lock(mutex);
		SWAP(due, events); // What the listeners send comes at the end of the next frame.
	}
	for (const Event &event : due) {
		switch (event.type) {
			case Event::SHOWN: {
				emit_signal(SNAME("toast_shown"), event.toast);
			} break;
			case Event::REPEATED: {
				emit_signal(SNAME("toast_repeated"), event.toast, event.value);
			} break;
			case Event::CLOSED: {
				emit_signal(SNAME("toast_closed"), event.toast, event.value);
			} break;
		}
	}
}

void ToastServer::_check_missing_view(int64_t p_usec) {
	if (no_view_warned || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	String name;
	{
		MutexLock lock(mutex);
		if (!hidden && views.is_empty()) {
			const Ref<ToastMessage> waiting = _find_next_waiting();
			name = waiting.is_valid() ? _get_name(waiting) : unseen_name;
		}
	}
	if (name.is_empty()) {
		no_view_usec = 0;
		unseen_name = String();
		return;
	}
	no_view_usec += p_usec;
	if (no_view_usec >= NO_VIEW_WARNING_USEC) {
		no_view_warned = true;
		unseen_name = String();
		WARN_PRINT(vformat("The toast \"%s\" waits for 3 seconds, but no visible ToastView is in the scene tree. Add one to your HUD.", name));
	}
}

void ToastServer::process(int64_t p_elapsed_usec) {
	const int64_t usec = CLAMP(p_elapsed_usec, int64_t(0), MAX_FRAME_USEC);
	View *view = nullptr;
	bool update = false;
	{
		MutexLock lock(mutex);
		if (entries.is_empty() && events.is_empty() && !changed && unseen_name.is_empty()) {
			no_view_usec = 0;
			return;
		}
		view = hidden ? nullptr : _get_active_view();
		if (look_changed) {
			look_changed = false;
			_remove_blank();
		}
		if (view && hovered_view != view) {
			_count_time(usec);
		}
		update = changed;
		changed = false;
	}

	if (view && update) {
		_place_toasts(view);
	}
	{
		MutexLock lock(mutex);
		// Dropping and the counters change nothing for the next frame.
		const bool changed_meanwhile = changed;
		if (!view && !hidden && max_waiting_count == 0 && !no_view_warned && !Engine::get_singleton()->is_editor_hint()) {
			const Ref<ToastMessage> unseen = _find_next_waiting();
			unseen_name = unseen.is_valid() ? _get_name(unseen) : unseen_name;
		}
		_drop_waiting();
		changed = changed_meanwhile;
		update = update || any_repeated;
		_collect_repeated();
	}
	_update_view(view, update);
	_emit_events();
	_check_missing_view(usec);
}

void ToastServer::finish() {
	HashMap<const ToastMessage *, ToastEntry> old_entries;
	LocalVector<Event> old_events;
	{
		MutexLock lock(mutex);
		SWAP(old_entries, entries);
		SWAP(old_events, events);
		shown.clear();
		looks.clear();
		looks_outdated = false;
		look_changed = false;
		any_repeated = false;
		changed = true;
	}
	no_view_usec = 0;
	no_view_warned = false;
	unseen_name = String();
}

Ref<ToastMessage> ToastServer::push_text(const String &p_text, ToastMessage::Kind p_kind) {
	ERR_FAIL_COND_V_MSG(p_text.is_empty(), Ref<ToastMessage>(), "A toast needs a text or a title. Nothing is shown.");
	ERR_FAIL_INDEX_V_MSG(p_kind, ToastMessage::KIND_MAX, Ref<ToastMessage>(), vformat("Unknown kind of a toast: %d. Nothing is shown.", int(p_kind)));
	Ref<ToastMessage> toast;
	toast.instantiate();
	toast->set_text(p_text);
	toast->set_kind(p_kind);
	return push_toast(toast);
}

Ref<ToastMessage> ToastServer::push_toast(const Ref<ToastMessage> &p_toast) {
	ERR_FAIL_COND_V_MSG(p_toast.is_null(), Ref<ToastMessage>(), "The toast is null. Nothing is shown.");
	bool blank = false;
	{
		MutexLock lock(mutex); // The main thread could change the same toast.
		blank = p_toast->is_blank();
	}
	ERR_FAIL_COND_V_MSG(blank, Ref<ToastMessage>(), "A toast needs a text or a title. Nothing is shown.");

	MutexLock lock(mutex);
	if (ToastEntry *entry = _find_equal(p_toast)) {
		entry->repeat_count++;
		entry->repeated = true;
		any_repeated = true;
		_restart_time(*entry);
		return entry->toast;
	}
	ToastEntry entry;
	entry.toast = p_toast;
	entry.id = next_id++;
	entries.insert(p_toast.ptr(), entry);
	looks.insert(p_toast.ptr());
	changed = true;
	return p_toast;
}

bool ToastServer::close_toast(const Ref<ToastMessage> &p_toast) {
	MutexLock lock(mutex);
	return _remove(p_toast, CLOSE_REASON_SCRIPT);
}

void ToastServer::close_all_toasts() {
	MutexLock lock(mutex);
	LocalVector<Ref<ToastMessage>> toasts;
	for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
		toasts.push_back(kv.value.toast);
	}
	for (const Ref<ToastMessage> &toast : toasts) {
		_remove(toast, CLOSE_REASON_SCRIPT);
	}
}

void ToastServer::close_toast_by_player(const Ref<ToastMessage> &p_toast) {
	MutexLock lock(mutex);
	_remove(p_toast, CLOSE_REASON_PLAYER);
}

int ToastServer::get_repeat_count(const Ref<ToastMessage> &p_toast) const {
	MutexLock lock(mutex);
	const ToastEntry *entry = entries.getptr(p_toast.ptr());
	return entry ? entry->repeat_count : 0;
}

TypedArray<ToastMessage> ToastServer::get_shown_toasts() const {
	MutexLock lock(mutex);
	TypedArray<ToastMessage> toasts;
	for (const Ref<ToastMessage> &toast : shown) {
		toasts.push_back(toast);
	}
	return toasts;
}

TypedArray<ToastMessage> ToastServer::get_waiting_toasts() const {
	MutexLock lock(mutex);
	TypedArray<ToastMessage> toasts;
	for (int priority = ToastMessage::PRIORITY_MAX - 1; priority >= 0; priority--) {
		for (const KeyValue<const ToastMessage *, ToastEntry> &kv : entries) {
			if (!kv.value.shown && kv.value.toast->get_priority() == priority) {
				toasts.push_back(kv.value.toast);
			}
		}
	}
	return toasts;
}

void ToastServer::set_default_duration(const TimeSpan &p_duration) {
	ERR_FAIL_COND_MSG(p_duration <= TimeSpan(), vformat("The default duration of a toast must be longer than 0: %s s. Nothing changed.", String::num(p_duration.get_total_seconds())));
	MutexLock lock(mutex);
	default_duration = p_duration;
}

TimeSpan ToastServer::get_default_duration() const {
	MutexLock lock(mutex);
	return default_duration;
}

void ToastServer::set_max_waiting_count(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 0, vformat("The number of waiting toasts cannot be negative: %d. Nothing changed.", p_count));
	MutexLock lock(mutex);
	max_waiting_count = p_count;
	if (!changed) { // Otherwise a new toast could still find a free place, process() drops the rest.
		_drop_waiting();
	}
}

int ToastServer::get_max_waiting_count() const {
	MutexLock lock(mutex);
	return max_waiting_count;
}

void ToastServer::set_paused(bool p_paused) {
	MutexLock lock(mutex);
	if (hidden == p_paused) {
		return;
	}
	hidden = p_paused;
	changed = true;
}

bool ToastServer::is_paused() const {
	MutexLock lock(mutex);
	return hidden;
}

void ToastServer::add_view(View *p_view) {
	ERR_FAIL_NULL(p_view);
	ERR_FAIL_COND(views.has(p_view));
	views.push_back(p_view);
	MutexLock lock(mutex);
	changed = true;
}

void ToastServer::remove_view(View *p_view) {
	if (!views.erase(p_view)) {
		return;
	}
	if (drawn_view == p_view) {
		drawn_view = nullptr;
	}
	if (hovered_view == p_view) {
		hovered_view = nullptr;
	}
	MutexLock lock(mutex);
	changed = true;
}

void ToastServer::update_view(View *p_view) {
	if (p_view == _get_active_view()) {
		MutexLock lock(mutex);
		changed = true;
	}
}

void ToastServer::set_view_hovered(View *p_view, bool p_hovered) {
	if (p_hovered) {
		hovered_view = p_view;
	} else if (hovered_view == p_view) {
		hovered_view = nullptr;
	}
}

void ToastServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("push_text", "text", "kind"), &ToastServer::push_text, DEFVAL(ToastMessage::KIND_INFO));
	ClassDB::bind_method(D_METHOD("push_toast", "toast"), &ToastServer::push_toast);
	ClassDB::bind_method(D_METHOD("close_toast", "toast"), &ToastServer::close_toast);
	ClassDB::bind_method(D_METHOD("close_all_toasts"), &ToastServer::close_all_toasts);
	ClassDB::bind_method(D_METHOD("get_repeat_count", "toast"), &ToastServer::get_repeat_count);
	ClassDB::bind_method(D_METHOD("get_shown_toasts"), &ToastServer::get_shown_toasts);
	ClassDB::bind_method(D_METHOD("get_waiting_toasts"), &ToastServer::get_waiting_toasts);
	ClassDB::bind_method(D_METHOD("set_default_duration", "value"), &ToastServer::set_default_duration);
	ClassDB::bind_method(D_METHOD("get_default_duration"), &ToastServer::get_default_duration);
	ClassDB::bind_method(D_METHOD("set_max_waiting_count", "value"), &ToastServer::set_max_waiting_count);
	ClassDB::bind_method(D_METHOD("get_max_waiting_count"), &ToastServer::get_max_waiting_count);
	ClassDB::bind_method(D_METHOD("set_paused", "value"), &ToastServer::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &ToastServer::is_paused);

	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "default_duration"), "set_default_duration", "get_default_duration");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_waiting_count", PROPERTY_HINT_RANGE, "0,100,1,or_greater"), "set_max_waiting_count", "get_max_waiting_count");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused"), "set_paused", "is_paused");

	const PropertyInfo toast(Variant::OBJECT, "toast", PROPERTY_HINT_RESOURCE_TYPE, ToastMessage::get_class_static());
	ADD_SIGNAL(MethodInfo("toast_shown", toast));
	ADD_SIGNAL(MethodInfo("toast_repeated", toast, PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("toast_closed", toast, PropertyInfo(Variant::INT, "reason", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "ToastServer.CloseReason")));

	BIND_ENUM_CONSTANT(CLOSE_REASON_EXPIRED);
	BIND_ENUM_CONSTANT(CLOSE_REASON_PLAYER);
	BIND_ENUM_CONSTANT(CLOSE_REASON_SCRIPT);
	BIND_ENUM_CONSTANT(CLOSE_REASON_DROPPED);
	BIND_ENUM_CONSTANT(CLOSE_REASON_MAX);
}

ToastServer::ToastServer() {
	singleton = this;
	set_default_duration(GLOBAL_DEF_BASIC(SETTING_DEFAULT_DURATION, default_duration));
	set_max_waiting_count(GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_MAX_WAITING_COUNT, PROPERTY_HINT_RANGE, "0,100,1,or_greater"), max_waiting_count));
	ToastMessage::part_changed_callback = &ToastServer::_toast_changed;
}

ToastServer::~ToastServer() {
	ToastMessage::part_changed_callback = nullptr;
	singleton = nullptr;
}
