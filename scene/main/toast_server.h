/**************************************************************************/
/*  toast_server.h                                                        */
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

#include "core/math/time_span.h"
#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/toast_message.h"

// The queue of the short messages in the running game (#2569): order, counters and the time left. It draws nothing, a
// View does. Every bound method can be called from any thread: it changes the queue at once and only collects the
// signals. process() places the toasts, tells the view and emits, once per frame on the main thread.
class ToastServer : public Object {
	GDCLASS(ToastServer, Object);

public:
	enum CloseReason {
		CLOSE_REASON_EXPIRED,
		CLOSE_REASON_PLAYER,
		CLOSE_REASON_SCRIPT,
		CLOSE_REASON_DROPPED,
		CLOSE_REASON_MAX,
	};

	static constexpr const char *SETTING_DEFAULT_DURATION = "gui/toasts/default_duration";
	static constexpr const char *SETTING_MAX_WAITING_COUNT = "gui/toasts/max_waiting_count";

	// C++ only: what shows the toasts, see ToastView. Main thread only. It is added while it is visible in the scene tree.
	class View {
	public:
		// Is there room for all of them? The server asks with one more at a time. One toast always shows, without a question.
		virtual bool can_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) const = 0;
		// The toasts to show from now on, the oldest place first. Also called if only a text or a counter changed.
		virtual void update_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) = 0;
		virtual ~View() {}
	};

private:
	struct ToastEntry {
		Ref<ToastMessage> toast;
		uint64_t id = 0; // Counts up, so a smaller one is older.
		int64_t remaining_usec = TIME_NOT_STARTED;
		int32_t repeat_count = 1;
		bool shown = false; // Has a place, also while `paused` or a missing view hides it.
		bool repeated = false; // `toast_repeated` is due at the end of the frame.
	};

	struct Event {
		enum Type {
			SHOWN,
			REPEATED,
			CLOSED,
		};
		Ref<ToastMessage> toast;
		Type type = SHOWN;
		int value = 0; // The count or the reason.
	};

	// Finds a toast that looks the same.
	struct LookHasher {
		static uint32_t hash(const ToastMessage *p_toast);
	};
	struct LookComparator {
		static bool compare(const ToastMessage *p_a, const ToastMessage *p_b) { return p_a == p_b || p_a->looks_equal(*p_b); }
	};

	static constexpr int64_t TIME_NOT_STARTED = -1;
	static constexpr int64_t MAX_FRAME_USEC = 100'000; // A loading hitch does not swallow a toast.
	static constexpr int64_t NO_VIEW_WARNING_USEC = 3'000'000;

	static ToastServer *singleton;

	static inline Mutex mutex; // Guards everything down to `hidden`. Never held while a view or a signal runs.
	HashMap<const ToastMessage *, ToastEntry> entries; // Keeps the order of insertion, so the oldest comes first.
	HashSet<const ToastMessage *, LookHasher, LookComparator> looks; // Of `entries`. Only valid without `looks_outdated`.
	LocalVector<Ref<ToastMessage>> shown; // In the order of their places.
	LocalVector<Event> events; // Emitted by the next process().
	TimeSpan default_duration = TimeSpan::from_seconds(4);
	uint64_t next_id = 1;
	int max_waiting_count = 20;
	bool looks_outdated = false;
	bool look_changed = false; // A toast of the queue looks different: it could be blank now.
	bool changed = false; // The next process() places the toasts again and tells the view.
	bool any_repeated = false;
	bool hidden = false; // The property `paused`.

	// Main thread only.
	LocalVector<View *> views; // The last one shows the toasts.
	View *drawn_view = nullptr; // The one that got toasts to show.
	View *hovered_view = nullptr;
	int64_t no_view_usec = 0;
	bool no_view_warned = false;
	String unseen_name; // With `max_waiting_count` 0 a toast without a view is dropped at once, the warning still needs it.

	static void _toast_changed(ToastMessage *p_toast, ToastMessage::Part p_part);

	View *_get_active_view() const { return views.is_empty() ? nullptr : views[views.size() - 1]; }

	// These need the lock.
	int64_t _get_full_time(const Ref<ToastMessage> &p_toast) const;
	void _restart_time(ToastEntry &r_entry);
	ToastEntry *_find_equal(const Ref<ToastMessage> &p_toast);
	static String _get_name(const Ref<ToastMessage> &p_toast);
	Ref<ToastMessage> _find_next_waiting() const;
	bool _make_room(int p_below_priority);
	bool _remove(const Ref<ToastMessage> &p_toast, CloseReason p_reason);
	void _remove_blank();
	void _count_time(int64_t p_usec);
	void _drop_waiting();
	void _collect_repeated();

	// These take the lock themselves.
	void _place_toasts(const View *p_view);
	void _update_view(View *p_view, bool p_changed);
	void _emit_events();
	void _check_missing_view(int64_t p_usec);

protected:
	static void _bind_methods();

public:
	static ToastServer *get_singleton() { return singleton; }

	Ref<ToastMessage> push_text(const String &p_text, ToastMessage::Kind p_kind = ToastMessage::KIND_INFO);
	Ref<ToastMessage> push_toast(const Ref<ToastMessage> &p_toast);
	bool close_toast(const Ref<ToastMessage> &p_toast);
	void close_all_toasts();
	int get_repeat_count(const Ref<ToastMessage> &p_toast) const;
	TypedArray<ToastMessage> get_shown_toasts() const;
	TypedArray<ToastMessage> get_waiting_toasts() const;

	void set_default_duration(const TimeSpan &p_duration);
	TimeSpan get_default_duration() const;
	void set_max_waiting_count(int p_count);
	int get_max_waiting_count() const;
	void set_paused(bool p_paused);
	bool is_paused() const;

	// C++ only: ToastMessage writes its values under this lock.
	static const Mutex &get_mutex() { return mutex; }

	// C++ only, the side of a view. Main thread only.
	void add_view(View *p_view);
	void remove_view(View *p_view); // The view clears itself.
	void update_view(View *p_view); // It has more or less room now.
	void set_view_hovered(View *p_view, bool p_hovered); // While the mouse rests on a toast, no time runs.
	void close_toast_by_player(const Ref<ToastMessage> &p_toast);

	// Engine hooks, not bound. process(): the end of each frame, with the real time since the last one.
	void process(int64_t p_elapsed_usec);
	// On quit, before the script languages go: empties the queue without a signal.
	void finish();

	ToastServer();
	~ToastServer();
};

VARIANT_ENUM_CAST(ToastServer::CloseReason);
