/**************************************************************************/
/*  time_server.cpp                                                       */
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

#include "time_server.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/thread.h"
#include "core/os/time.h"
#include "core/templates/sort_array.h"
#include "scene/main/time_server_debugger.h"
#include "scene/resources/clock_set.h"

// The heaps and the RID owner are not thread-safe.
#define TIME_SERVER_MAIN_THREAD_GUARD ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "TimeServer can only be changed from the main thread.")

TimeServer *TimeServer::singleton = nullptr;

TimeServer *TimeServer::get_singleton() {
	return singleton;
}

double TimeServer::_get_elapsed(const TimerData *p_data) const {
	if (!p_data->is_active()) {
		return p_data->base_elapsed;
	}
	return p_data->base_elapsed + (clocks[p_data->clock].now - p_data->base_now) * p_data->time_scale;
}

void TimeServer::_freeze(TimerData *p_data) {
	p_data->base_elapsed = _get_elapsed(p_data);
	p_data->base_now = clocks[p_data->clock].now;
	if (p_data->queued) {
		clocks[p_data->clock].stale++;
		p_data->queued = false;
	}
	p_data->version++;
}

void TimeServer::_schedule(const RID &p_timer, TimerData *p_data) {
	ClockState &clock = clocks[p_data->clock];
	p_data->base_now = clock.now;
	if (!p_data->is_active() || p_data->time_scale <= 0.0) {
		return;
	}

	double next = Math::INF;
	if (p_data->has_end()) {
		next = p_data->total_time;
	}
	if (p_data->tick_interval > 0.0) {
		next = MIN(next, p_data->next_tick);
	}
	if (p_data->alert_index < p_data->alert_times.size()) {
		next = MIN(next, p_data->alert_times[p_data->alert_index]);
	}
	if (next == Math::INF) {
		return; // An endless stopwatch without ticks and alerts has no event.
	}

	HeapEntry entry;
	entry.time = clock.now + MAX(next - p_data->base_elapsed, 0.0) / p_data->time_scale;
	entry.rid = p_timer;
	entry.version = p_data->version;
	entry.seq = next_seq++;
	clock.heap.push_back(entry);
	SortArray<HeapEntry, HeapEntryCompare> sorter;
	sorter.push_heap(0, clock.heap.size() - 1, 0, entry, clock.heap.ptr());
	p_data->queued = true;

	if (clock.stale > 64 && clock.stale * 2 > clock.heap.size()) {
		_compact(clock);
	}
}

void TimeServer::_schedule_started(const RID &p_timer, TimerData *p_data) {
	if (!in_node_pass[clocks[p_data->clock].physics ? 1 : 0]) {
		_schedule(p_timer, p_data);
		return;
	}
	// Started, resumed or unsuspended while SceneTree processes nodes: re-based after this frame's clock advance in
	// process(), so this frame's delta is not counted (as for a Timer node that starts processing during the node pass).
	p_data->base_now = clocks[p_data->clock].now;
	if (!p_data->pending) {
		p_data->pending = true;
		pending.push_back(p_timer);
	}
}

void TimeServer::_compact(ClockState &r_clock) {
	uint32_t kept = 0;
	for (uint32_t idx = 0; idx < r_clock.heap.size(); idx++) {
		const HeapEntry &entry = r_clock.heap[idx];
		const TimerData *data = timer_owner.get_or_null(entry.rid);
		if (data && data->queued && data->version == entry.version) {
			r_clock.heap[kept] = entry;
			kept++;
		}
	}
	r_clock.heap.resize(kept);
	r_clock.stale = 0;
	SortArray<HeapEntry, HeapEntryCompare> sorter;
	sorter.make_heap(0, kept, r_clock.heap.ptr());
}

void TimeServer::_seek(TimerData *p_data) {
	const double elapsed = p_data->base_elapsed;
	p_data->alert_index = 0;
	while (p_data->alert_index < p_data->alert_times.size() && p_data->alert_times[p_data->alert_index] <= elapsed) {
		p_data->alert_index++;
	}
	if (p_data->tick_interval > 0.0) {
		p_data->next_tick = (Math::floor(elapsed / p_data->tick_interval) + 1.0) * p_data->tick_interval;
	}
}

void TimeServer::_update_alert_times(TimerData *p_data) {
	p_data->alert_times.clear();
	for (double alert : p_data->alerts) {
		const double elapsed = p_data->to_elapsed(alert);
		if (elapsed >= 0.0) {
			p_data->alert_times.push_back(elapsed);
		}
	}
	p_data->alert_times.sort();
}

void TimeServer::_emit(const RID &p_timer, TimerEvent p_event, double p_time) {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	if (!data || !data->callback.is_valid()) {
		return;
	}
	const Callable callback = data->callback; // The callback may free the timer.
	callback.call((int)p_event, p_time);
}

void TimeServer::_process_timer(const HeapEntry &p_entry) {
	TimerData *data = timer_owner.get_or_null(p_entry.rid);
	if (!data || data->version != p_entry.version) {
		return; // Changed by a callback of an earlier event in this frame; it was scheduled again.
	}
	const RID rid = p_entry.rid;
	const uint32_t version = data->version;
	Ref<RefCounted> hold; // Released when this function returns, after the last access to the timer.
	const double elapsed = _get_elapsed(data);
	data->base_elapsed = elapsed;
	data->base_now = clocks[data->clock].now;
	// The entry was popped because its event is due; the recomputed elapsed time may be 1 ulp short of it.
	const double reached = elapsed + 1e-9 * MAX(1.0, Math::abs(elapsed));

	while (data->alert_index < data->alert_times.size() && data->alert_times[data->alert_index] <= reached) {
		const double alert = data->to_shown(data->alert_times[data->alert_index]);
		data->alert_index++;
		_emit(rid, TIMER_EVENT_ALERT_REACHED, alert);
		data = timer_owner.get_or_null(rid);
		if (!data || data->version != version) {
			return;
		}
	}

	if (data->tick_interval > 0.0 && reached >= data->next_tick) {
		data->next_tick = (Math::floor(reached / data->tick_interval) + 1.0) * data->tick_interval;
		_emit(rid, TIMER_EVENT_TICKED, data->to_shown(elapsed));
		data = timer_owner.get_or_null(rid);
		if (!data || data->version != version) {
			return;
		}
	}

	if (data->has_end() && reached >= data->total_time) {
		const double shown = data->tick_mode == TimerInfo::TICK_MODE_COUNTDOWN ? 0.0 : data->total_time;
		if (data->loop) {
			// The remainder carries over, as in Godot's Timer. On a user clock, loops missed in this frame are skipped.
			data->base_elapsed = elapsed - data->total_time;
			if (data->clock >= CLOCK_BUILTIN_MAX && data->total_time > 0.0 && data->base_elapsed >= data->total_time) {
				data->base_elapsed = Math::fmod(data->base_elapsed, data->total_time);
			}
			_seek(data);
		} else {
			data->base_elapsed = data->total_time;
			data->running = false;
			hold = data->hold;
			data->hold.unref();
		}
		_emit(rid, TIMER_EVENT_TIMEOUT, shown);
		data = timer_owner.get_or_null(rid);
		if (!data || data->version != version) {
			return;
		}
	}

	_schedule(rid, data);
}

void TimeServer::begin_node_pass(bool p_physics_frame) {
	in_node_pass[p_physics_frame ? 1 : 0] = true;
}

void TimeServer::process(double p_delta, double p_unscaled_delta, bool p_physics_frame, bool p_tree_paused) {
	const int frame = p_physics_frame ? 1 : 0;
	in_node_pass[frame] = false;
	for (int idx = 0; idx < CLOCK_TICKED_MAX; idx++) {
		ClockState &clock = clocks[idx];
		clock.advanced = clock.physics == p_physics_frame && (!p_tree_paused || clock.always);
		if (clock.advanced) {
			clock.now += clock.ignore_time_scale ? p_unscaled_delta : p_delta;
		}
	}
	clocks[CLOCK_REAL].advanced = !p_physics_frame;
	if (!p_physics_frame) {
		clocks[CLOCK_REAL].now = Time::get_singleton()->get_unix_time_from_system();
	}
	const bool skip_play = skip_play_frame[frame];
	skip_play_frame[frame] = false;
	for (uint32_t idx = CLOCK_BUILTIN_MAX; idx < clocks.size(); idx++) {
		_advance_user_clock(clocks[idx], p_delta, p_unscaled_delta, p_physics_frame, p_tree_paused, skip_play);
	}

	for (const RID &rid : pending) {
		TimerData *data = timer_owner.get_or_null(rid);
		if (!data || !data->pending) {
			continue;
		}
		data->pending = false;
		if (data->queued) {
			clocks[data->clock].stale++; // Scheduled from the clock time before the advance.
			data->queued = false;
		}
		data->version++;
		_schedule(rid, data); // Starts counting from the advanced clock time.
	}
	pending.clear();

	SortArray<HeapEntry, HeapEntryCompare> sorter;
	for (ClockState &clock : clocks) {
		if (!clock.advanced) {
			continue;
		}
		while (!clock.heap.is_empty() && clock.heap[0].time <= clock.now) {
			sorter.pop_heap(0, clock.heap.size(), clock.heap.ptr());
			const HeapEntry entry = clock.heap[clock.heap.size() - 1];
			clock.heap.remove_at(clock.heap.size() - 1);
			TimerData *data = timer_owner.get_or_null(entry.rid);
			if (!data || !data->queued || data->version != entry.version) {
				if (clock.stale > 0) {
					clock.stale--;
				}
				continue;
			}
			data->queued = false;
			due.push_back(entry);
		}
	}

	// Callbacks may create, free or change timers and clocks, but only process() fills `due`.
	for (uint32_t idx = 0; idx < due.size(); idx++) {
		const HeapEntry entry = due[idx];
		_process_timer(entry);
	}
	due.clear();

	// Unit signals last, after the timer events of this frame (#790).
	for (uint32_t idx = 0; idx < clocks.size(); idx++) {
		ClockState &clock = clocks[idx];
		if (clock.advanced && clock.notify_units != 0) {
			_check_units(clock);
		}
	}
	for (uint32_t idx = 0; idx < unit_changes.size(); idx++) {
		const UnitChange change = unit_changes[idx];
		emit_signal(SNAME("clock_unit_changed"), change.clock, change.unit, change.value);
	}
	unit_changes.clear();
}

void TimeServer::_advance_user_clock(ClockState &r_clock, double p_delta, double p_unscaled_delta, bool p_physics_frame, bool p_tree_paused, bool p_skip_play) {
	r_clock.advanced = false;
	if (r_clock.name == StringName() || r_clock.physics != p_physics_frame) {
		return;
	}
	if (r_clock.kind == Clock::CLOCK_KIND_REAL) {
		r_clock.now = Time::get_singleton()->get_unix_time_from_system();
		r_clock.advanced = true;
		return;
	}
	if (r_clock.paused || (p_tree_paused && !r_clock.always)) {
		return;
	}
	double delta = 0.0;
	if (r_clock.kind == Clock::CLOCK_KIND_PLAY) {
		// Play time: unscaled, stops while the app is paused or unfocused (pause_unfocused).
		if (r_clock.pause_unfocused && (app_paused || app_unfocused || p_skip_play)) {
			return;
		}
		delta = p_unscaled_delta;
	} else {
		delta = (r_clock.ignore_time_scale ? p_unscaled_delta : p_delta) * r_clock.time_scale;
	}
	if (delta <= 0.0) {
		return;
	}
	r_clock.now += delta;
	r_clock.advanced = true;
}

RID TimeServer::timer_create() {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), RID(), "TimeServer can only be changed from the main thread.");
	const RID rid = timer_owner.make_rid();
	emit_signal(SNAME("timer_registered"), rid);
	return rid;
}

void TimeServer::free_rid(const RID &p_timer) {
	if (!Thread::is_main_thread()) {
		// For example a TimerInstance released on another thread: the RID stays valid until then.
		callable_mp(this, &TimeServer::free_rid).call_deferred(p_timer);
		return;
	}
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->queued) {
		clocks[data->clock].stale++;
	}
	Ref<RefCounted> hold = data->hold;
	timer_owner.free(p_timer);
	emit_signal(SNAME("timer_unregistered"), p_timer);
	hold.unref();
}

bool TimeServer::timer_is_valid(const RID &p_timer) const {
	return timer_owner.owns(p_timer);
}

void TimeServer::timer_set_info(const RID &p_timer, const Ref<TimerInfo> &p_info, bool p_include_clock) {
	ERR_FAIL_COND(p_info.is_null());
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (p_info->get_timer_name() != StringName()) {
		data->name = p_info->get_timer_name();
	}
	_freeze(data);
	data->tick_mode = p_info->get_tick_mode();
	data->total_time = p_info->get_total_time();
	data->loop = p_info->is_loop();
	data->tick_interval = p_info->get_tick_interval();
	data->time_scale = p_info->get_time_scale();
	data->alerts = p_info->get_alerts();
	_update_alert_times(data);
	_seek(data);
	_schedule(p_timer, data);
	if (!p_include_clock) {
		return;
	}
	// An empty TimerInfo.clock: the built-in clock of process_callback, process_mode and ignore_time_scale.
	int index = (p_info->get_process_callback() == TimerInfo::PROCESS_CALLBACK_PHYSICS ? CLOCK_PHYSICS : 0) | (p_info->get_process_mode() == TimerInfo::PROCESS_MODE_ALWAYS ? CLOCK_ALWAYS : 0) | (p_info->is_ignoring_time_scale() ? CLOCK_UNSCALED : 0);
	if (p_info->get_clock() != StringName()) {
		const int found = _find_clock(p_info->get_clock());
		if (found >= 0) {
			index = found;
		} else {
			WARN_PRINT(vformat("TimerInfo.clock: no clock named '%s'; the timer uses the clock '%s'.", p_info->get_clock(), clocks[index].name));
		}
	}
	_set_clock_index(p_timer, (uint32_t)index);
}

void TimeServer::timer_set_name(const RID &p_timer, const StringName &p_name) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	data->name = p_name;
}

StringName TimeServer::timer_get_name(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, StringName());
	return data->name;
}

void TimeServer::timer_set_object(const RID &p_timer, Object *p_object) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	data->object = p_object ? p_object->get_instance_id() : ObjectID();
}

Object *TimeServer::timer_get_object(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, nullptr);
	return ObjectDB::get_instance(data->object);
}

void TimeServer::timer_set_callback(const RID &p_timer, const Callable &p_callback) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	data->callback = p_callback;
}

void TimeServer::timer_set_tick_mode(const RID &p_timer, TimerInfo::TimerTickMode p_mode) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->tick_mode == p_mode) {
		return;
	}
	_freeze(data);
	data->tick_mode = p_mode;
	_update_alert_times(data);
	_seek(data);
	_schedule(p_timer, data);
}

TimerInfo::TimerTickMode TimeServer::timer_get_tick_mode(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, TimerInfo::TICK_MODE_COUNTDOWN);
	return data->tick_mode;
}

void TimeServer::timer_set_total_time(const RID &p_timer, double p_time) {
	ERR_FAIL_COND_MSG(p_time < 0, "Total time can't be negative.");
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->total_time == p_time) {
		return;
	}
	_freeze(data);
	data->total_time = p_time;
	_update_alert_times(data);
	_seek(data);
	_schedule(p_timer, data);
}

double TimeServer::timer_get_total_time(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, 0.0);
	return data->total_time;
}

void TimeServer::timer_set_loop(const RID &p_timer, bool p_loop) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	data->loop = p_loop; // Read when the end is reached; the schedule does not change.
}

bool TimeServer::timer_is_loop(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, false);
	return data->loop;
}

void TimeServer::timer_set_tick_interval(const RID &p_timer, double p_interval) {
	ERR_FAIL_COND_MSG(p_interval < 0, "Tick interval can't be negative.");
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	_freeze(data);
	data->tick_interval = p_interval;
	_seek(data);
	_schedule(p_timer, data);
}

void TimeServer::timer_set_alerts(const RID &p_timer, const PackedFloat64Array &p_alerts) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	_freeze(data);
	data->alerts = p_alerts;
	_update_alert_times(data);
	_seek(data);
	_schedule(p_timer, data);
}

void TimeServer::timer_set_time_scale(const RID &p_timer, double p_scale) {
	ERR_FAIL_COND_MSG(p_scale < 0, "Time scale can't be negative.");
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->time_scale == p_scale) {
		return;
	}
	_freeze(data);
	data->time_scale = p_scale;
	_schedule(p_timer, data);
}

void TimeServer::_set_clock_index(const RID &p_timer, uint32_t p_index) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->clock == p_index) {
		return;
	}
	_freeze(data);
	data->clock = (uint16_t)p_index;
	if (data->pending) {
		data->base_now = clocks[p_index].now; // Scheduled in process() after the clock advance.
		return;
	}
	_schedule(p_timer, data);
}

void TimeServer::timer_set_clock(const RID &p_timer, const StringName &p_clock) {
	const int index = _find_clock(p_clock);
	ERR_FAIL_COND_MSG(index < 0, vformat("No clock named '%s'.", p_clock));
	_set_clock_index(p_timer, (uint32_t)index);
}

StringName TimeServer::timer_get_clock(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, StringName());
	return clocks[data->clock].name;
}

void TimeServer::timer_set_suspended(const RID &p_timer, bool p_suspended) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->suspended == p_suspended) {
		return;
	}
	_freeze(data);
	data->suspended = p_suspended;
	_schedule_started(p_timer, data);
}

void TimeServer::timer_start(const RID &p_timer) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	_freeze(data);
	data->running = true;
	data->was_started = true;
	data->base_elapsed = 0.0;
	if (data->hold.is_null()) {
		data->hold = Ref<RefCounted>(Object::cast_to<RefCounted>(ObjectDB::get_instance(data->object)));
	}
	_seek(data);
	_schedule_started(p_timer, data);
	_emit(p_timer, TIMER_EVENT_STARTED, data->to_shown(0.0));
}

void TimeServer::timer_stop(const RID &p_timer) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (!data->running) {
		return;
	}
	_freeze(data);
	data->running = false;
	Ref<RefCounted> hold = data->hold; // Released after the signal.
	data->hold.unref();
	_emit(p_timer, TIMER_EVENT_STOPPED, data->to_shown(data->base_elapsed));
}

void TimeServer::timer_set_paused(const RID &p_timer, bool p_paused) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	if (data->paused == p_paused) {
		return;
	}
	_freeze(data);
	data->paused = p_paused;
	_schedule_started(p_timer, data);
	_emit(p_timer, p_paused ? TIMER_EVENT_PAUSED : TIMER_EVENT_RESUMED, data->to_shown(data->base_elapsed));
}

bool TimeServer::timer_is_paused(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, false);
	return data->paused;
}

bool TimeServer::timer_is_running(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, false);
	return data->running;
}

void TimeServer::timer_set_current_time(const RID &p_timer, double p_time) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	_freeze(data);
	// A countdown may get more time left than its total; a stopwatch does not go below zero.
	data->base_elapsed = data->tick_mode == TimerInfo::TICK_MODE_COUNTDOWN ? data->total_time - p_time : MAX(p_time, 0.0);
	_seek(data);
	_schedule(p_timer, data);
}

double TimeServer::timer_get_current_time(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, 0.0);
	// A countdown that has not started yet shows its full time; after stop() or its end, none is left (Godot's Timer).
	if (!data->running && data->tick_mode == TimerInfo::TICK_MODE_COUNTDOWN && data->was_started) {
		return 0.0;
	}
	return data->to_shown(_get_elapsed(data));
}

double TimeServer::timer_get_elapsed_time(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, 0.0);
	return _get_elapsed(data);
}

double TimeServer::timer_get_time_left(const RID &p_timer) const {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL_V(data, 0.0);
	if (!data->running) {
		return !data->was_started && data->tick_mode == TimerInfo::TICK_MODE_COUNTDOWN ? data->to_shown(data->base_elapsed) : 0.0;
	}
	if (!data->has_end()) {
		return 0.0;
	}
	return MAX(data->total_time - _get_elapsed(data), 0.0);
}

void TimeServer::timer_add_time(const RID &p_timer, double p_time) {
	const TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	timer_set_current_time(p_timer, data->to_shown(_get_elapsed(data)) + p_time);
}

Ref<TimerInstance> TimeServer::create_timer(const Ref<TimerInfo> &p_info) {
	Ref<TimerInstance> instance;
	instance.instantiate();
	if (p_info.is_valid()) {
		instance->set_timer_info(p_info);
	}
	return instance;
}

TypedArray<RID> TimeServer::get_timers() const {
	TypedArray<RID> timers;
	for (const RID &rid : timer_owner.get_owned_list()) {
		timers.push_back(rid);
	}
	return timers;
}

RID TimeServer::get_timer(const StringName &p_name) const {
	for (const RID &rid : timer_owner.get_owned_list()) {
		if (timer_owner.get_or_null(rid)->name == p_name) {
			return rid;
		}
	}
	return RID();
}

int TimeServer::get_timer_count() const {
	return (int)timer_owner.get_rid_count();
}

void TimeServer::pause_all_timers() {
	for (const RID &rid : timer_owner.get_owned_list()) {
		const TimerData *data = timer_owner.get_or_null(rid);
		if (data && data->running && !data->engine_owned) {
			timer_set_paused(rid, true);
		}
	}
}

void TimeServer::resume_all_timers() {
	for (const RID &rid : timer_owner.get_owned_list()) {
		const TimerData *data = timer_owner.get_or_null(rid);
		if (data && !data->engine_owned) {
			timer_set_paused(rid, false);
		}
	}
}

void TimeServer::stop_all_timers() {
	for (const RID &rid : timer_owner.get_owned_list()) {
		const TimerData *data = timer_owner.get_or_null(rid);
		if (data && !data->engine_owned) {
			timer_stop(rid);
		}
	}
}

String TimeServer::format_time(double p_seconds, const String &p_format, bool p_round_up) {
	const bool has_d = p_format.contains("{d}") || p_format.contains("{dd}");
	const bool has_h = p_format.contains("{h}") || p_format.contains("{hh}");
	const bool has_m = p_format.contains("{m}") || p_format.contains("{mm}");
	const bool has_s = p_format.contains("{s}") || p_format.contains("{ss}");
	double unit = 0.0;
	if (p_format.contains("{ms}")) {
		unit = 0.001;
	} else if (p_format.contains("{cs}")) {
		unit = 0.01;
	} else if (p_format.contains("{ds}")) {
		unit = 0.1;
	} else if (has_s) {
		unit = 1.0;
	} else if (has_m) {
		unit = 60.0;
	} else if (has_h) {
		unit = 3600.0;
	} else if (has_d) {
		unit = 86400.0;
	}

	double seconds = MAX(p_seconds, 0.0);
	if (p_round_up && unit > 0.0) {
		seconds = Math::ceil(seconds / unit - 1e-9) * unit;
	}
	// The largest unit in the format carries the full amount (`{mm}:{ss}` shows 75:03).
	int64_t rest = (int64_t)Math::floor(seconds * 1000.0 + 1e-6);
	const int64_t days = has_d ? rest / 86400000 : 0;
	rest -= days * 86400000;
	const int64_t hours = has_h ? rest / 3600000 : 0;
	rest -= hours * 3600000;
	const int64_t minutes = has_m ? rest / 60000 : 0;
	rest -= minutes * 60000;
	const int64_t secs = has_s ? rest / 1000 : 0;
	rest -= secs * 1000;

	Dictionary values;
	values["d"] = days;
	values["dd"] = String::num_int64(days).pad_zeros(2);
	values["h"] = hours;
	values["hh"] = String::num_int64(hours).pad_zeros(2);
	values["m"] = minutes;
	values["mm"] = String::num_int64(minutes).pad_zeros(2);
	values["s"] = secs;
	values["ss"] = String::num_int64(secs).pad_zeros(2);
	values["ds"] = rest / 100;
	values["cs"] = String::num_int64(rest / 10).pad_zeros(2);
	values["ms"] = String::num_int64(rest).pad_zeros(3);
	return p_format.format(values);
}

/* Clocks (#790) */

static _FORCE_INLINE_ bool time_server_is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

// Seconds to add to the Unix time to get the local time of the system (the date of a real clock).
static int64_t time_server_local_offset() {
	return Time::get_singleton() ? (int64_t)Time::get_singleton()->get_time_zone_from_system().get("bias", 0) * 60 : 0;
}

static const char *time_server_month_names[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static const char *time_server_weekday_names[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

int TimeServer::_find_clock(const StringName &p_name) const {
	const uint32_t *index = clock_indices.getptr(p_name);
	return index ? (int)*index : -1;
}

int TimeServer::_find_user_clock(const StringName &p_name, const char *p_action) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, -1, vformat("No clock named '%s'.", p_name));
	ERR_FAIL_COND_V_MSG(index < CLOCK_BUILTIN_MAX, -1, vformat("The built-in clock '%s' can't be %s.", p_name, p_action));
	return index;
}

const ClockCalendar *TimeServer::_get_calendar(const ClockState &p_clock) const {
	// Only a simulation clock lives in an own world.
	return p_clock.kind == Clock::CLOCK_KIND_SIMULATION ? p_clock.calendar.ptr() : nullptr;
}

bool TimeServer::_has_date(const ClockState &p_clock) const {
	// Real and simulation clocks show a date; session and play clocks count durations.
	return p_clock.kind == Clock::CLOCK_KIND_REAL || p_clock.kind == Clock::CLOCK_KIND_SIMULATION;
}

void TimeServer::_get_spans(const ClockState &p_clock, int64_t &r_minute, int64_t &r_hour, int64_t &r_day) const {
	const ClockCalendar *calendar = _get_calendar(p_clock);
	r_minute = 60;
	r_hour = calendar ? calendar->get_seconds_per_hour() : 3600;
	r_day = calendar ? calendar->get_seconds_per_day() : 86400;
}

void TimeServer::_get_date(const ClockState &p_clock, int64_t p_days, int64_t &r_year, int &r_month, int &r_day, int &r_weekday) const {
	const ClockCalendar *calendar = _get_calendar(p_clock);
	if (calendar) {
		calendar->split_days(p_days, r_year, r_month, r_day, r_weekday);
		return;
	}
	const Dictionary date = Time::get_singleton()->get_datetime_dict_from_unix_time(p_days * 86400);
	r_year = date["year"];
	r_month = date["month"];
	r_day = date["day"];
	r_weekday = date["weekday"];
}

void TimeServer::_sync_units(ClockState &r_clock) const {
	r_clock.utc_offset = r_clock.kind == Clock::CLOCK_KIND_REAL ? time_server_local_offset() : 0;
	const int64_t sec = (int64_t)Math::floor(r_clock.now) + r_clock.utc_offset;
	int64_t minute_span, hour_span, day_span;
	_get_spans(r_clock, minute_span, hour_span, day_span);
	r_clock.last[Clock::CLOCK_UNIT_SECOND] = sec;
	r_clock.last[Clock::CLOCK_UNIT_MINUTE] = ClockCalendar::floor_div(sec, minute_span);
	r_clock.last[Clock::CLOCK_UNIT_HOUR] = ClockCalendar::floor_div(sec, hour_span);
	const int64_t days = ClockCalendar::floor_div(sec, day_span);
	r_clock.last[Clock::CLOCK_UNIT_DAY] = days;
	r_clock.last[Clock::CLOCK_UNIT_MONTH] = 0;
	r_clock.last[Clock::CLOCK_UNIT_YEAR] = 0;
	if (_has_date(r_clock)) {
		int64_t year;
		int month, day, weekday;
		_get_date(r_clock, days, year, month, day, weekday);
		const ClockCalendar *calendar = _get_calendar(r_clock);
		const int months = calendar ? calendar->get_month_count() : 12;
		r_clock.last[Clock::CLOCK_UNIT_MONTH] = year * months + month - 1;
		r_clock.last[Clock::CLOCK_UNIT_YEAR] = year;
	}
}

// One change per unit and frame with the newest value; the date is only built when the day changes.
void TimeServer::_check_units(ClockState &r_clock) {
	int64_t sec = (int64_t)Math::floor(r_clock.now) + r_clock.utc_offset;
	if (sec == r_clock.last[Clock::CLOCK_UNIT_SECOND]) {
		return;
	}
	if (r_clock.kind == Clock::CLOCK_KIND_REAL) {
		r_clock.utc_offset = time_server_local_offset(); // Read once per second, not per frame; follows summer time.
		sec = (int64_t)Math::floor(r_clock.now) + r_clock.utc_offset;
	}
	const bool has_date = _has_date(r_clock);
	const ClockCalendar *calendar = _get_calendar(r_clock);
	const int minutes_per_hour = calendar ? calendar->get_minutes_per_hour() : 60;
	const int hours_per_day = calendar ? calendar->get_hours_per_day() : 24;
	int64_t minute_span, hour_span, day_span;
	_get_spans(r_clock, minute_span, hour_span, day_span);

	int64_t current[Clock::CLOCK_UNIT_MAX];
	int64_t value[Clock::CLOCK_UNIT_MAX];
	current[Clock::CLOCK_UNIT_SECOND] = sec;
	current[Clock::CLOCK_UNIT_MINUTE] = ClockCalendar::floor_div(sec, minute_span);
	current[Clock::CLOCK_UNIT_HOUR] = ClockCalendar::floor_div(sec, hour_span);
	current[Clock::CLOCK_UNIT_DAY] = ClockCalendar::floor_div(sec, day_span);
	current[Clock::CLOCK_UNIT_MONTH] = r_clock.last[Clock::CLOCK_UNIT_MONTH];
	current[Clock::CLOCK_UNIT_YEAR] = r_clock.last[Clock::CLOCK_UNIT_YEAR];
	value[Clock::CLOCK_UNIT_SECOND] = sec - current[Clock::CLOCK_UNIT_MINUTE] * minute_span;
	value[Clock::CLOCK_UNIT_MINUTE] = current[Clock::CLOCK_UNIT_MINUTE] - ClockCalendar::floor_div(current[Clock::CLOCK_UNIT_MINUTE], minutes_per_hour) * minutes_per_hour;
	value[Clock::CLOCK_UNIT_HOUR] = current[Clock::CLOCK_UNIT_HOUR] - ClockCalendar::floor_div(current[Clock::CLOCK_UNIT_HOUR], hours_per_day) * hours_per_day;
	value[Clock::CLOCK_UNIT_DAY] = current[Clock::CLOCK_UNIT_DAY]; // Session and play clocks count the days passed.
	value[Clock::CLOCK_UNIT_MONTH] = 0;
	value[Clock::CLOCK_UNIT_YEAR] = 0;

	if (has_date && current[Clock::CLOCK_UNIT_DAY] != r_clock.last[Clock::CLOCK_UNIT_DAY]) {
		int64_t year;
		int month, day, weekday;
		_get_date(r_clock, current[Clock::CLOCK_UNIT_DAY], year, month, day, weekday);
		const int months = calendar ? calendar->get_month_count() : 12;
		current[Clock::CLOCK_UNIT_MONTH] = year * months + month - 1;
		current[Clock::CLOCK_UNIT_YEAR] = year;
		value[Clock::CLOCK_UNIT_DAY] = day;
		value[Clock::CLOCK_UNIT_MONTH] = month;
		value[Clock::CLOCK_UNIT_YEAR] = year;
	}

	const int unit_count = has_date ? (int)Clock::CLOCK_UNIT_MAX : (int)Clock::CLOCK_UNIT_MONTH;
	for (int unit = 0; unit < unit_count; unit++) {
		if (current[unit] == r_clock.last[unit]) {
			continue;
		}
		r_clock.last[unit] = current[unit];
		if (r_clock.notify_units & (1 << unit)) {
			UnitChange change;
			change.clock = r_clock.name;
			change.unit = unit;
			change.value = value[unit];
			unit_changes.push_back(change);
		}
	}
}

// Timers on the clock keep their elapsed time: nothing fires for the jump.
void TimeServer::_jump(uint32_t p_index, double p_time) {
	LocalVector<RID> moved;
	for (const RID &rid : timer_owner.get_owned_list()) {
		TimerData *data = timer_owner.get_or_null(rid);
		if (data->clock != p_index) {
			continue;
		}
		data->base_elapsed = _get_elapsed(data);
		data->queued = false;
		data->version++;
		moved.push_back(rid);
	}
	ClockState &clock = clocks[p_index];
	clock.heap.clear();
	clock.stale = 0;
	clock.now = p_time;
	for (const RID &rid : moved) {
		TimerData *data = timer_owner.get_or_null(rid);
		if (data->pending) {
			data->base_now = clock.now; // Scheduled in process() after the clock advance.
		} else {
			_schedule(rid, data);
		}
	}
	_sync_units(clocks[p_index]);
}

void TimeServer::start() {
	const String path = GLOBAL_GET("time/clocks");
	if (path.is_empty()) {
		return;
	}
	const Ref<ClockSet> set = ResourceLoader::load(path);
	ERR_FAIL_COND_MSG(set.is_null(), vformat("Project setting 'time/clocks': '%s' is not a ClockSet resource.", path));
	const TypedArray<Clock> list = set->get_clocks();
	for (int idx = 0; idx < list.size(); idx++) {
		const Ref<Clock> clock = list[idx];
		if (clock.is_valid() && has_clock(clock->get_clock_name())) {
			continue; // Started twice.
		}
		add_clock(clock);
	}
}

void TimeServer::set_application_paused(bool p_paused) {
	if (app_paused == p_paused) {
		return;
	}
	app_paused = p_paused;
	skip_play_frame[0] = skip_play_frame[1] = !app_paused && !app_unfocused;
}

void TimeServer::set_application_unfocused(bool p_unfocused) {
	if (app_unfocused == p_unfocused) {
		return;
	}
	app_unfocused = p_unfocused;
	skip_play_frame[0] = skip_play_frame[1] = !app_paused && !app_unfocused;
}

StringName TimeServer::get_builtin_clock(bool p_physics, bool p_always, bool p_unscaled) const {
	return clocks[(p_physics ? CLOCK_PHYSICS : 0) | (p_always ? CLOCK_ALWAYS : 0) | (p_unscaled ? CLOCK_UNSCALED : 0)].name;
}

int TimeServer::get_builtin_clock_bits(const StringName &p_clock) const {
	const int index = _find_clock(p_clock);
	return index >= 0 && index < CLOCK_TICKED_MAX ? index : -1;
}

void TimeServer::add_clock(const Ref<Clock> &p_clock) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(p_clock.is_null(), "Can't add a null clock.");
	const StringName name = p_clock->get_clock_name();
	ERR_FAIL_COND_MSG(name == StringName(), "A clock needs a name.");
	ERR_FAIL_COND_MSG(clock_indices.has(name), vformat("A clock named '%s' exists already.", name));

	uint32_t index = CLOCK_BUILTIN_MAX;
	while (index < clocks.size() && clocks[index].name != StringName()) {
		index++; // Reuses the slot of a removed clock.
	}
	ERR_FAIL_COND_MSG(index > UINT16_MAX, "Too many clocks.");
	if (index == clocks.size()) {
		clocks.resize(index + 1);
	}
	ClockState &clock = clocks[index];
	clock = ClockState();
	clock.name = name;
	clock.kind = p_clock->get_kind();
	clock.now = clock.kind == Clock::CLOCK_KIND_REAL ? Time::get_singleton()->get_unix_time_from_system() : p_clock->get_start_time();
	clock.time_scale = clock.kind == Clock::CLOCK_KIND_SIMULATION || clock.kind == Clock::CLOCK_KIND_SESSION ? p_clock->get_time_scale() : 1.0;
	if (p_clock->get_calendar().is_valid()) {
		clock.calendar = p_clock->get_calendar()->duplicate(); // Later edits of the resource do not reach the server.
	}
	clock.notify_units = p_clock->get_notify_units();
	clock.physics = p_clock->get_process_callback() == Clock::PROCESS_CALLBACK_PHYSICS;
	clock.always = p_clock->get_process_mode() == Clock::PROCESS_MODE_ALWAYS;
	clock.ignore_time_scale = p_clock->is_ignoring_time_scale();
	clock.pause_unfocused = p_clock->is_pause_unfocused();
	_sync_units(clock);
	clock_indices[name] = index;
}

void TimeServer::remove_clock(const StringName &p_name) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	const int index = _find_user_clock(p_name, "removed");
	if (index < 0) {
		return;
	}
	LocalVector<RID> moved;
	for (const RID &rid : timer_owner.get_owned_list()) {
		if (timer_owner.get_or_null(rid)->clock == (uint32_t)index) {
			moved.push_back(rid);
		}
	}
	for (const RID &rid : moved) {
		if (timer_owner.owns(rid)) {
			timer_stop(rid); // Emits `stopped`; the callback may free the timer.
		}
	}
	for (const RID &rid : moved) {
		if (timer_owner.owns(rid)) {
			_set_clock_index(rid, CLOCK_GAME);
		}
	}
	if (!moved.is_empty()) {
		WARN_PRINT(vformat("Clock '%s' removed: %d timers on it were stopped and moved to the clock 'game'.", p_name, (int)moved.size()));
	}
	clock_indices.erase(p_name);
	clocks[index] = ClockState();
}

bool TimeServer::has_clock(const StringName &p_name) const {
	return clock_indices.has(p_name);
}

bool TimeServer::is_builtin_clock(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	return index >= 0 && index < CLOCK_BUILTIN_MAX;
}

TypedArray<StringName> TimeServer::get_clocks() const {
	TypedArray<StringName> names;
	for (const ClockState &clock : clocks) {
		if (clock.name != StringName()) {
			names.push_back(clock.name);
		}
	}
	return names;
}

Clock::ClockKind TimeServer::clock_get_kind(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, Clock::CLOCK_KIND_SESSION, vformat("No clock named '%s'.", p_name));
	return clocks[index].kind;
}

Ref<ClockCalendar> TimeServer::clock_get_calendar(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, Ref<ClockCalendar>(), vformat("No clock named '%s'.", p_name));
	return clocks[index].kind == Clock::CLOCK_KIND_SIMULATION ? clocks[index].calendar : Ref<ClockCalendar>();
}

double TimeServer::clock_get_time(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, 0.0, vformat("No clock named '%s'.", p_name));
	if (clocks[index].kind == Clock::CLOCK_KIND_REAL) {
		return Time::get_singleton()->get_unix_time_from_system();
	}
	return clocks[index].now;
}

void TimeServer::clock_set_time(const StringName &p_name, double p_time) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	const int index = _find_user_clock(p_name, "set");
	if (index < 0) {
		return;
	}
	ERR_FAIL_COND_MSG(clocks[index].kind == Clock::CLOCK_KIND_REAL, "The time of a real clock can't be set.");
	_jump((uint32_t)index, p_time);
	emit_signal(SNAME("clock_time_set"), p_name);
}

Dictionary TimeServer::clock_get_datetime(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, Dictionary(), vformat("No clock named '%s'.", p_name));
	return clock_get_datetime_at(p_name, clock_get_time(p_name));
}

Dictionary TimeServer::clock_get_datetime_at(const StringName &p_name, double p_time) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, Dictionary(), vformat("No clock named '%s'.", p_name));
	const ClockState &clock = clocks[index];
	int64_t sec = (int64_t)Math::floor(p_time);
	if (clock.kind == Clock::CLOCK_KIND_REAL) {
		sec += time_server_local_offset(); // The date is local time.
	}
	int64_t minute_span, hour_span, day_span;
	_get_spans(clock, minute_span, hour_span, day_span);
	const int64_t days = ClockCalendar::floor_div(sec, day_span);
	const int64_t second_of_day = sec - days * day_span;
	const ClockCalendar *calendar = _get_calendar(clock);

	Dictionary result;
	if (_has_date(clock)) {
		int64_t year;
		int month, day, weekday;
		_get_date(clock, days, year, month, day, weekday);
		result["year"] = year;
		result["month"] = month;
		result["day"] = day;
		result["weekday"] = weekday;
		String month_name;
		String weekday_name;
		if (calendar) {
			const PackedStringArray months = calendar->get_month_names();
			const PackedStringArray weekdays = calendar->get_weekday_names();
			month_name = month - 1 < months.size() ? months[month - 1] : String();
			weekday_name = weekday < weekdays.size() ? weekdays[weekday] : String();
		} else {
			month_name = time_server_month_names[CLAMP(month - 1, 0, 11)];
			weekday_name = time_server_weekday_names[CLAMP(weekday, 0, 6)];
		}
		result["month_name"] = month_name;
		result["weekday_name"] = weekday_name;
		result["weekday_count"] = calendar ? calendar->get_weekday_count() : 7;
	} else {
		// A session or play clock has no date: `day` counts the days passed.
		result["year"] = 0;
		result["month"] = 0;
		result["day"] = days;
		result["weekday"] = 0;
		result["month_name"] = String();
		result["weekday_name"] = String();
		result["weekday_count"] = 7;
	}
	result["hour"] = second_of_day / hour_span;
	result["minute"] = (second_of_day % hour_span) / minute_span;
	result["second"] = second_of_day % minute_span;
	return result;
}

static bool time_server_is_leap_year(int64_t p_year) {
	return (p_year % 4 == 0 && p_year % 100 != 0) || p_year % 400 == 0;
}

double TimeServer::clock_get_progress(const StringName &p_name, Clock::ClockUnit p_unit) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, 0.0, vformat("No clock named '%s'.", p_name));
	ERR_FAIL_INDEX_V(p_unit, Clock::CLOCK_UNIT_MAX, 0.0);
	const ClockState &clock = clocks[index];
	double now = clock_get_time(p_name);
	if (clock.kind == Clock::CLOCK_KIND_REAL) {
		now += time_server_local_offset();
	}
	int64_t minute_span, hour_span, day_span;
	_get_spans(clock, minute_span, hour_span, day_span);
	switch (p_unit) {
		case Clock::CLOCK_UNIT_SECOND:
			return now - Math::floor(now);
		case Clock::CLOCK_UNIT_MINUTE:
			return Math::fposmod(now, (double)minute_span) / (double)minute_span;
		case Clock::CLOCK_UNIT_HOUR:
			return Math::fposmod(now, (double)hour_span) / (double)hour_span;
		case Clock::CLOCK_UNIT_DAY:
			return Math::fposmod(now, (double)day_span) / (double)day_span;
		default:
			break;
	}
	if (!_has_date(clock)) {
		return 0.0; // A session or play clock has no months and years.
	}
	const double day_fraction = Math::fposmod(now, (double)day_span) / (double)day_span;
	int64_t year;
	int month, day, weekday;
	_get_date(clock, ClockCalendar::floor_div((int64_t)Math::floor(now), day_span), year, month, day, weekday);
	const ClockCalendar *calendar = _get_calendar(clock);
	static const int gregorian_days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	const PackedInt32Array calendar_days = calendar ? calendar->get_days_per_month() : PackedInt32Array();
	const int month_count = calendar ? calendar->get_month_count() : 12;
	const bool leap = !calendar && time_server_is_leap_year(year);
	int days_before = 0;
	int days_in_month = 1;
	int days_in_year = 0;
	for (int idx = 0; idx < month_count; idx++) {
		const int length = calendar ? calendar_days[idx] : gregorian_days[idx] + (idx == 1 && leap ? 1 : 0);
		if (idx < month - 1) {
			days_before += length;
		} else if (idx == month - 1) {
			days_in_month = length;
		}
		days_in_year += length;
	}
	if (p_unit == Clock::CLOCK_UNIT_MONTH) {
		return days_in_month > 0 ? CLAMP(((day - 1) + day_fraction) / days_in_month, 0.0, 1.0) : 0.0;
	}
	return days_in_year > 0 ? CLAMP((days_before + (day - 1) + day_fraction) / days_in_year, 0.0, 1.0) : 0.0;
}

String TimeServer::get_clock_suggestions() {
	// The built-in clocks first, then the clocks of `time/clocks` and the clocks added from code.
	Vector<String> names;
	static const char *builtin_names[CLOCK_BUILTIN_MAX] = { "game", "physics", "always", "physics_always", "game_unscaled", "physics_unscaled", "always_unscaled", "physics_always_unscaled", "real" };
	for (int idx = 0; idx < CLOCK_BUILTIN_MAX; idx++) {
		names.push_back(builtin_names[idx]);
	}
	if (ProjectSettings::get_singleton()->has_setting("time/clocks")) {
		const String path = GLOBAL_GET("time/clocks");
		if (!path.is_empty() && ResourceLoader::exists(path)) {
			const Ref<ClockSet> set = ResourceLoader::load(path);
			if (set.is_valid()) {
				const TypedArray<Clock> list = set->get_clocks();
				for (int idx = 0; idx < list.size(); idx++) {
					const Ref<Clock> clock = list[idx];
					if (clock.is_valid() && clock->get_clock_name() != StringName() && !names.has(String(clock->get_clock_name()))) {
						names.push_back(clock->get_clock_name());
					}
				}
			}
		}
	}
	if (singleton) {
		for (uint32_t idx = CLOCK_BUILTIN_MAX; idx < singleton->clocks.size(); idx++) {
			const String name = singleton->clocks[idx].name;
			if (!name.is_empty() && !names.has(name)) {
				names.push_back(name);
			}
		}
	}
	return String(",").join(names);
}

String TimeServer::clock_format(const StringName &p_name, const String &p_format) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, String(), vformat("No clock named '%s'.", p_name));
	if (!_has_date(clocks[index])) {
		return format_time(clocks[index].now, p_format);
	}
	// A date: the keys of clock_get_datetime(), plus the short keys of format_time() for day, hour, minute, second.
	Dictionary values = clock_get_datetime(p_name);
	const int64_t day = values["day"];
	const int64_t hour = values["hour"];
	const int64_t minute = values["minute"];
	const int64_t second = values["second"];
	values["d"] = day;
	values["dd"] = String::num_int64(day).pad_zeros(2);
	values["h"] = hour;
	values["hh"] = String::num_int64(hour).pad_zeros(2);
	values["m"] = minute;
	values["mm"] = String::num_int64(minute).pad_zeros(2);
	values["s"] = second;
	values["ss"] = String::num_int64(second).pad_zeros(2);
	return p_format.format(values);
}

void TimeServer::clock_set_paused(const StringName &p_name, bool p_paused) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	const int index = _find_user_clock(p_name, "paused");
	if (index < 0) {
		return;
	}
	ClockState &clock = clocks[index];
	ERR_FAIL_COND_MSG(clock.kind == Clock::CLOCK_KIND_REAL, "A real clock can't be paused.");
	if (clock.paused == p_paused) {
		return;
	}
	clock.paused = p_paused;
	emit_signal(SNAME("clock_paused_changed"), p_name, p_paused);
}

bool TimeServer::clock_is_paused(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, false, vformat("No clock named '%s'.", p_name));
	return clocks[index].paused;
}

void TimeServer::clock_set_time_scale(const StringName &p_name, double p_scale) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(p_scale < 0, "Time scale can't be negative.");
	const int index = _find_user_clock(p_name, "scaled");
	if (index < 0) {
		return;
	}
	ClockState &clock = clocks[index];
	ERR_FAIL_COND_MSG(clock.kind == Clock::CLOCK_KIND_REAL || clock.kind == Clock::CLOCK_KIND_PLAY, vformat("The clock '%s' runs at real speed; its time scale can't be changed.", p_name));
	clock.time_scale = p_scale; // Timers keep their schedule: they are relative to the clock time.
}

double TimeServer::clock_get_time_scale(const StringName &p_name) const {
	const int index = _find_clock(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, 1.0, vformat("No clock named '%s'.", p_name));
	return clocks[index].time_scale;
}

Dictionary TimeServer::get_state() const {
	Dictionary saved;
	for (uint32_t idx = CLOCK_BUILTIN_MAX; idx < clocks.size(); idx++) {
		const ClockState &clock = clocks[idx];
		if (clock.name == StringName() || (clock.kind != Clock::CLOCK_KIND_PLAY && clock.kind != Clock::CLOCK_KIND_SIMULATION)) {
			continue; // Real and session clocks are never saved.
		}
		Dictionary entry;
		entry["time"] = clock.now;
		entry["paused"] = clock.paused;
		if (clock.kind == Clock::CLOCK_KIND_SIMULATION) {
			entry["time_scale"] = clock.time_scale;
		}
		saved[String(clock.name)] = entry;
	}
	Dictionary state;
	state["version"] = 1;
	state["clocks"] = saved;
	return state;
}

void TimeServer::set_state(const Dictionary &p_state) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	const Variant version = p_state.get("version", Variant());
	ERR_FAIL_COND_MSG(!time_server_is_number(version) || (int)version != 1, "Unsupported time state: 'version' must be 1.");
	const Variant saved_variant = p_state.get("clocks", Variant());
	ERR_FAIL_COND_MSG(saved_variant.get_type() != Variant::DICTIONARY, "Unsupported time state: 'clocks' must be a Dictionary.");
	const Dictionary saved = saved_variant;

	LocalVector<StringName> time_set;
	LocalVector<StringName> paused_changed;
	const Array names = saved.keys();
	for (int i = 0; i < names.size(); i++) {
		const StringName name = names[i];
		const int index = _find_clock(name);
		if (index < CLOCK_BUILTIN_MAX || (clocks[index].kind != Clock::CLOCK_KIND_PLAY && clocks[index].kind != Clock::CLOCK_KIND_SIMULATION)) {
			WARN_PRINT(vformat("Time state: no play or simulation clock named '%s', skipped.", name));
			continue;
		}
		const Variant entry_variant = saved[names[i]];
		if (entry_variant.get_type() != Variant::DICTIONARY) {
			WARN_PRINT(vformat("Time state: the entry of '%s' is not a Dictionary, skipped.", name));
			continue;
		}
		const Dictionary entry = entry_variant;
		const Variant time = entry.get("time", Variant());
		if (time_server_is_number(time)) {
			_jump((uint32_t)index, time);
			time_set.push_back(name);
		}
		const Variant paused = entry.get("paused", Variant());
		if (paused.get_type() == Variant::BOOL && clocks[index].paused != (bool)paused) {
			clocks[index].paused = paused;
			paused_changed.push_back(name);
		}
		const Variant time_scale = entry.get("time_scale", Variant());
		if (clocks[index].kind == Clock::CLOCK_KIND_SIMULATION && time_server_is_number(time_scale) && (double)time_scale >= 0.0) {
			clocks[index].time_scale = time_scale;
		}
	}
	// Signals after all clocks are restored: a handler may read the other clocks.
	for (const StringName &name : paused_changed) {
		const int index = _find_clock(name);
		if (index >= 0) {
			emit_signal(SNAME("clock_paused_changed"), name, clocks[index].paused);
		}
	}
	for (const StringName &name : time_set) {
		emit_signal(SNAME("clock_time_set"), name);
	}
}

void TimeServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("timer_create"), &TimeServer::timer_create);
	ClassDB::bind_method(D_METHOD("free_rid", "timer"), &TimeServer::free_rid);
	ClassDB::bind_method(D_METHOD("timer_is_valid", "timer"), &TimeServer::timer_is_valid);
	ClassDB::bind_method(D_METHOD("timer_set_info", "timer", "info", "include_clock"), &TimeServer::timer_set_info, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("timer_set_name", "timer", "name"), &TimeServer::timer_set_name);
	ClassDB::bind_method(D_METHOD("timer_get_name", "timer"), &TimeServer::timer_get_name);
	ClassDB::bind_method(D_METHOD("timer_set_object", "timer", "object"), &TimeServer::timer_set_object);
	ClassDB::bind_method(D_METHOD("timer_get_object", "timer"), &TimeServer::timer_get_object);
	ClassDB::bind_method(D_METHOD("timer_set_callback", "timer", "callback"), &TimeServer::timer_set_callback);
	ClassDB::bind_method(D_METHOD("timer_set_tick_mode", "timer", "mode"), &TimeServer::timer_set_tick_mode);
	ClassDB::bind_method(D_METHOD("timer_get_tick_mode", "timer"), &TimeServer::timer_get_tick_mode);
	ClassDB::bind_method(D_METHOD("timer_set_total_time", "timer", "time_sec"), &TimeServer::timer_set_total_time);
	ClassDB::bind_method(D_METHOD("timer_get_total_time", "timer"), &TimeServer::timer_get_total_time);
	ClassDB::bind_method(D_METHOD("timer_set_loop", "timer", "enable"), &TimeServer::timer_set_loop);
	ClassDB::bind_method(D_METHOD("timer_is_loop", "timer"), &TimeServer::timer_is_loop);
	ClassDB::bind_method(D_METHOD("timer_set_tick_interval", "timer", "interval_sec"), &TimeServer::timer_set_tick_interval);
	ClassDB::bind_method(D_METHOD("timer_set_alerts", "timer", "alerts"), &TimeServer::timer_set_alerts);
	ClassDB::bind_method(D_METHOD("timer_set_time_scale", "timer", "scale"), &TimeServer::timer_set_time_scale);
	ClassDB::bind_method(D_METHOD("timer_set_clock", "timer", "clock"), &TimeServer::timer_set_clock);
	ClassDB::bind_method(D_METHOD("timer_get_clock", "timer"), &TimeServer::timer_get_clock);
	ClassDB::bind_method(D_METHOD("timer_set_suspended", "timer", "suspended"), &TimeServer::timer_set_suspended);
	ClassDB::bind_method(D_METHOD("timer_start", "timer"), &TimeServer::timer_start);
	ClassDB::bind_method(D_METHOD("timer_stop", "timer"), &TimeServer::timer_stop);
	ClassDB::bind_method(D_METHOD("timer_set_paused", "timer", "paused"), &TimeServer::timer_set_paused);
	ClassDB::bind_method(D_METHOD("timer_is_paused", "timer"), &TimeServer::timer_is_paused);
	ClassDB::bind_method(D_METHOD("timer_is_running", "timer"), &TimeServer::timer_is_running);
	ClassDB::bind_method(D_METHOD("timer_set_current_time", "timer", "time_sec"), &TimeServer::timer_set_current_time);
	ClassDB::bind_method(D_METHOD("timer_get_current_time", "timer"), &TimeServer::timer_get_current_time);
	ClassDB::bind_method(D_METHOD("timer_get_elapsed_time", "timer"), &TimeServer::timer_get_elapsed_time);
	ClassDB::bind_method(D_METHOD("timer_get_time_left", "timer"), &TimeServer::timer_get_time_left);
	ClassDB::bind_method(D_METHOD("timer_add_time", "timer", "time_sec"), &TimeServer::timer_add_time);

	ClassDB::bind_method(D_METHOD("create_timer", "info"), &TimeServer::create_timer, DEFVAL(Ref<TimerInfo>()));
	ClassDB::bind_method(D_METHOD("get_timers"), &TimeServer::get_timers);
	ClassDB::bind_method(D_METHOD("get_timer", "name"), &TimeServer::get_timer);
	ClassDB::bind_method(D_METHOD("get_timer_count"), &TimeServer::get_timer_count);
	ClassDB::bind_method(D_METHOD("pause_all_timers"), &TimeServer::pause_all_timers);
	ClassDB::bind_method(D_METHOD("resume_all_timers"), &TimeServer::resume_all_timers);
	ClassDB::bind_method(D_METHOD("stop_all_timers"), &TimeServer::stop_all_timers);

	ClassDB::bind_method(D_METHOD("add_clock", "clock"), &TimeServer::add_clock);
	ClassDB::bind_method(D_METHOD("remove_clock", "name"), &TimeServer::remove_clock);
	ClassDB::bind_method(D_METHOD("has_clock", "name"), &TimeServer::has_clock);
	ClassDB::bind_method(D_METHOD("get_clocks"), &TimeServer::get_clocks);
	ClassDB::bind_method(D_METHOD("clock_get_kind", "name"), &TimeServer::clock_get_kind);
	ClassDB::bind_method(D_METHOD("clock_get_time", "name"), &TimeServer::clock_get_time);
	ClassDB::bind_method(D_METHOD("clock_set_time", "name", "time_sec"), &TimeServer::clock_set_time);
	ClassDB::bind_method(D_METHOD("clock_get_datetime", "name"), &TimeServer::clock_get_datetime);
	ClassDB::bind_method(D_METHOD("clock_format", "name", "format"), &TimeServer::clock_format, DEFVAL("{dd}:{hh}:{mm}:{ss}"));
	ClassDB::bind_method(D_METHOD("clock_get_datetime_at", "name", "time"), &TimeServer::clock_get_datetime_at);
	ClassDB::bind_method(D_METHOD("clock_get_progress", "name", "unit"), &TimeServer::clock_get_progress);
	ClassDB::bind_method(D_METHOD("clock_set_paused", "name", "paused"), &TimeServer::clock_set_paused);
	ClassDB::bind_method(D_METHOD("clock_is_paused", "name"), &TimeServer::clock_is_paused);
	ClassDB::bind_method(D_METHOD("clock_set_time_scale", "name", "scale"), &TimeServer::clock_set_time_scale);
	ClassDB::bind_method(D_METHOD("clock_get_time_scale", "name"), &TimeServer::clock_get_time_scale);
	ClassDB::bind_method(D_METHOD("get_state"), &TimeServer::get_state);
	ClassDB::bind_method(D_METHOD("set_state", "state"), &TimeServer::set_state);
	ClassDB::bind_static_method("TimeServer", D_METHOD("format_time", "seconds", "format", "round_up"), &TimeServer::format_time, DEFVAL("{mm}:{ss}"), DEFVAL(false));

	ADD_SIGNAL(MethodInfo("timer_registered", PropertyInfo(Variant::RID, "timer")));
	ADD_SIGNAL(MethodInfo("timer_unregistered", PropertyInfo(Variant::RID, "timer")));
	ADD_SIGNAL(MethodInfo("clock_unit_changed", PropertyInfo(Variant::STRING_NAME, "clock"), PropertyInfo(Variant::INT, "unit", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Clock.ClockUnit"), PropertyInfo(Variant::INT, "value")));
	ADD_SIGNAL(MethodInfo("clock_paused_changed", PropertyInfo(Variant::STRING_NAME, "clock"), PropertyInfo(Variant::BOOL, "paused")));
	ADD_SIGNAL(MethodInfo("clock_time_set", PropertyInfo(Variant::STRING_NAME, "clock")));

	BIND_ENUM_CONSTANT(TIMER_EVENT_STARTED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_STOPPED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_PAUSED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_RESUMED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_TICKED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_ALERT_REACHED);
	BIND_ENUM_CONSTANT(TIMER_EVENT_TIMEOUT);
}

void TimeServer::set_used_for_timer_nodes(bool p_enable) {
	used_for_timer_nodes = p_enable;
}

bool TimeServer::is_used_for_timer_nodes() const {
	return used_for_timer_nodes;
}

void TimeServer::timer_set_engine_owned(const RID &p_timer, bool p_engine_owned) {
	TIME_SERVER_MAIN_THREAD_GUARD;
	TimerData *data = timer_owner.get_or_null(p_timer);
	ERR_FAIL_NULL(data);
	data->engine_owned = p_engine_owned;
}

TimeServer::TimeServer() {
	singleton = this;
#ifdef DEBUG_ENABLED
	TimeServerDebugger::register_capture();
#endif
	// Opt-in: off, Timer nodes keep Godot's own code path (internal processing).
	used_for_timer_nodes = GLOBAL_DEF_RST("application/run/timer_nodes_use_time_server", false);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, "time/clocks", PROPERTY_HINT_FILE, "*.tres,*.res"), "");

	// Built-in clocks: indices 0..7 keep the bit layout of the 8 former anonymous buckets, then `real`.
	static const char *builtin_names[CLOCK_BUILTIN_MAX] = { "game", "physics", "always", "physics_always", "game_unscaled", "physics_unscaled", "always_unscaled", "physics_always_unscaled", "real" };
	clocks.resize(CLOCK_BUILTIN_MAX);
	for (uint32_t idx = 0; idx < CLOCK_BUILTIN_MAX; idx++) {
		ClockState &clock = clocks[idx];
		clock.name = StringName(builtin_names[idx]);
		clock.notify_units = Clock::ALL_UNITS; // For ClockLabel and ClockAlarm on a built-in clock.
		clock_indices[clock.name] = idx;
		if (idx == CLOCK_REAL) {
			clock.kind = Clock::CLOCK_KIND_REAL;
			clock.always = true;
			clock.now = Time::get_singleton() ? Time::get_singleton()->get_unix_time_from_system() : 0.0;
			continue;
		}
		clock.physics = (idx & CLOCK_PHYSICS) != 0;
		clock.always = (idx & CLOCK_ALWAYS) != 0;
		clock.ignore_time_scale = (idx & CLOCK_UNSCALED) != 0;
	}
	for (ClockState &clock : clocks) {
		_sync_units(clock);
	}
}

TimeServer::~TimeServer() {
#ifdef DEBUG_ENABLED
	TimeServerDebugger::unregister_capture();
#endif
	// Free what is left (code timers still referenced at exit); objects held while running die after the singleton is gone.
	LocalVector<Ref<RefCounted>> holds;
	for (const RID &rid : timer_owner.get_owned_list()) {
		TimerData *data = timer_owner.get_or_null(rid);
		holds.push_back(data->hold);
		timer_owner.free(rid);
	}
	singleton = nullptr;
	holds.clear();
}

/* TimerInstance */

void TimerInstance::_on_event(int p_event, double p_time) {
	switch (p_event) {
		case TimeServer::TIMER_EVENT_STARTED:
			emit_signal(SNAME("started"));
			break;
		case TimeServer::TIMER_EVENT_STOPPED:
			emit_signal(SNAME("stopped"));
			break;
		case TimeServer::TIMER_EVENT_PAUSED:
			emit_signal(SNAME("pause_changed"), true);
			break;
		case TimeServer::TIMER_EVENT_RESUMED:
			emit_signal(SNAME("pause_changed"), false);
			break;
		case TimeServer::TIMER_EVENT_TICKED:
			emit_signal(SNAME("ticked"), p_time);
			break;
		case TimeServer::TIMER_EVENT_ALERT_REACHED:
			emit_signal(SNAME("alert_reached"), p_time);
			break;
		case TimeServer::TIMER_EVENT_TIMEOUT:
			emit_signal(SNAME("timeout"));
			break;
	}
}

void TimerInstance::_on_info_changed() {
	TimeServer::get_singleton()->timer_set_info(timer, timer_info);
}

RID TimerInstance::get_rid() const {
	return timer;
}

void TimerInstance::set_timer_info(const Ref<TimerInfo> &p_info) {
	if (timer_info == p_info) {
		return;
	}
	const Callable changed = callable_mp(this, &TimerInstance::_on_info_changed);
	if (timer_info.is_valid()) {
		timer_info->disconnect_changed(changed);
	}
	timer_info = p_info;
	if (timer_info.is_valid()) {
		timer_info->connect_changed(changed);
		_on_info_changed();
	}
}

Ref<TimerInfo> TimerInstance::get_timer_info() const {
	return timer_info;
}

void TimerInstance::start() {
	TimeServer::get_singleton()->timer_start(timer);
}

void TimerInstance::stop() {
	TimeServer::get_singleton()->timer_stop(timer);
}

void TimerInstance::pause() {
	set_paused(true);
}

void TimerInstance::resume() {
	set_paused(false);
}

void TimerInstance::restart() {
	TimeServer::get_singleton()->timer_set_paused(timer, false);
	TimeServer::get_singleton()->timer_start(timer);
}

void TimerInstance::set_paused(bool p_paused) {
	TimeServer::get_singleton()->timer_set_paused(timer, p_paused);
}

bool TimerInstance::is_paused() const {
	return TimeServer::get_singleton()->timer_is_paused(timer);
}

bool TimerInstance::is_running() const {
	return TimeServer::get_singleton()->timer_is_running(timer);
}

bool TimerInstance::is_stopped() const {
	return !is_running();
}

void TimerInstance::set_current_time(double p_time) {
	TimeServer::get_singleton()->timer_set_current_time(timer, p_time);
}

double TimerInstance::get_current_time() const {
	return TimeServer::get_singleton()->timer_get_current_time(timer);
}

double TimerInstance::get_elapsed_time() const {
	return TimeServer::get_singleton()->timer_get_elapsed_time(timer);
}

double TimerInstance::get_time_left() const {
	return TimeServer::get_singleton()->timer_get_time_left(timer);
}

void TimerInstance::add_time(double p_time) {
	TimeServer::get_singleton()->timer_add_time(timer, p_time);
}

String TimerInstance::get_time_text(const String &p_format) const {
	const bool countdown = TimeServer::get_singleton()->timer_get_tick_mode(timer) == TimerInfo::TICK_MODE_COUNTDOWN;
	return TimeServer::format_time(get_current_time(), p_format, countdown);
}

void TimerInstance::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_rid"), &TimerInstance::get_rid);
	ClassDB::bind_method(D_METHOD("set_timer_info", "info"), &TimerInstance::set_timer_info);
	ClassDB::bind_method(D_METHOD("get_timer_info"), &TimerInstance::get_timer_info);
	ClassDB::bind_method(D_METHOD("start"), &TimerInstance::start);
	ClassDB::bind_method(D_METHOD("stop"), &TimerInstance::stop);
	ClassDB::bind_method(D_METHOD("pause"), &TimerInstance::pause);
	ClassDB::bind_method(D_METHOD("resume"), &TimerInstance::resume);
	ClassDB::bind_method(D_METHOD("restart"), &TimerInstance::restart);
	ClassDB::bind_method(D_METHOD("set_paused", "paused"), &TimerInstance::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &TimerInstance::is_paused);
	ClassDB::bind_method(D_METHOD("is_running"), &TimerInstance::is_running);
	ClassDB::bind_method(D_METHOD("is_stopped"), &TimerInstance::is_stopped);
	ClassDB::bind_method(D_METHOD("set_current_time", "time_sec"), &TimerInstance::set_current_time);
	ClassDB::bind_method(D_METHOD("get_current_time"), &TimerInstance::get_current_time);
	ClassDB::bind_method(D_METHOD("get_elapsed_time"), &TimerInstance::get_elapsed_time);
	ClassDB::bind_method(D_METHOD("get_time_left"), &TimerInstance::get_time_left);
	ClassDB::bind_method(D_METHOD("add_time", "time_sec"), &TimerInstance::add_time);
	ClassDB::bind_method(D_METHOD("get_time_text", "format"), &TimerInstance::get_time_text, DEFVAL("{mm}:{ss}"));

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "timer_info", PROPERTY_HINT_RESOURCE_TYPE, "TimerInfo"), "set_timer_info", "get_timer_info");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_paused", "is_paused");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "current_time", PROPERTY_HINT_NONE, "suffix:s", PROPERTY_USAGE_NONE), "set_current_time", "get_current_time");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("stopped"));
	ADD_SIGNAL(MethodInfo("pause_changed", PropertyInfo(Variant::BOOL, "paused")));
	ADD_SIGNAL(MethodInfo("ticked", PropertyInfo(Variant::FLOAT, "time")));
	ADD_SIGNAL(MethodInfo("alert_reached", PropertyInfo(Variant::FLOAT, "time")));
	ADD_SIGNAL(MethodInfo("timeout"));
}

TimerInstance::TimerInstance() {
	TimeServer *server = TimeServer::get_singleton();
	if (!server) {
		return; // ClassDB default instances before the server exists.
	}
	timer = server->timer_create();
	server->timer_set_object(timer, this);
	server->timer_set_callback(timer, callable_mp(this, &TimerInstance::_on_event));
}

TimerInstance::~TimerInstance() {
	if (timer_info.is_valid()) {
		timer_info->disconnect_changed(callable_mp(this, &TimerInstance::_on_info_changed));
	}
	TimeServer *server = TimeServer::get_singleton();
	if (server && timer.is_valid() && server->timer_is_valid(timer)) {
		server->free_rid(timer);
	}
}
