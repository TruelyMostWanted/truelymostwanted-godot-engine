/**************************************************************************/
/*  test_time_server.cpp                                                  */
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

#include "core/object/class_db.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_time_server)

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/clock_set.h"
#include "tests/signal_watcher.h"

namespace TestTimeServer {

static int event_count[TimeServer::TIMER_EVENT_TIMEOUT + 1] = {};
static double event_time[TimeServer::TIMER_EVENT_TIMEOUT + 1] = {};

static void reset_events() {
	for (int idx = 0; idx <= TimeServer::TIMER_EVENT_TIMEOUT; idx++) {
		event_count[idx] = 0;
		event_time[idx] = 0.0;
	}
}

static void on_event(int p_event, double p_time) {
	event_count[p_event]++;
	event_time[p_event] = p_time;
}

static Array emissions_without_args() {
	Array emissions;
	emissions.push_back(Array());
	return emissions;
}

static Array emissions_with(const Variant &p_arg) {
	Array args;
	args.push_back(p_arg);
	Array emissions;
	emissions.push_back(args);
	return emissions;
}

static RID make_timer(double p_total, bool p_loop = false) {
	TimeServer *server = TimeServer::get_singleton();
	const RID rid = server->timer_create();
	server->timer_set_callback(rid, callable_mp_static(&on_event));
	server->timer_set_total_time(rid, p_total);
	server->timer_set_loop(rid, p_loop);
	return rid;
}

static void step(double p_delta) {
	TimeServer::get_singleton()->process(p_delta, p_delta, false, false);
}

static LocalVector<int> timeout_order;

static int signal_counts[2] = {};

static void count_signal(int p_index) {
	signal_counts[p_index]++;
}

static void on_ordered_event(int p_event, double p_time, int p_index) {
	if (p_event == TimeServer::TIMER_EVENT_TIMEOUT) {
		timeout_order.push_back(p_index);
	}
}

// Processed before the Timer that follows it in the tree: records whether the timer had already fired in this frame's
// node pass, and can start the timer during the pass.
class TimerProbe : public Node {
	GDCLASS(TimerProbe, Node);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_PROCESS && timer) {
			if (start_time > 0.0) {
				timer->start(start_time);
				start_time = 0.0;
			}
			stopped_in_pass = timer->is_stopped();
		}
	}

public:
	Timer *timer = nullptr;
	double start_time = 0.0;
	bool stopped_in_pass = false;
};

// Sets the project setting's effect for Timer nodes created in this scope, and restores the default (off).
struct TimerNodePath {
	explicit TimerNodePath(bool p_use_server) { TimeServer::get_singleton()->set_used_for_timer_nodes(p_use_server); }
	~TimerNodePath() { TimeServer::get_singleton()->set_used_for_timer_nodes(false); }
};

TEST_CASE("[TimeServer] Countdown: time left, current time and timeout") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID rid = make_timer(1.0);
	CHECK(server->timer_is_valid(rid));
	CHECK_FALSE(server->timer_is_running(rid));
	// Not started yet: the full time.
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(1.0));
	CHECK(server->timer_get_current_time(rid) == doctest::Approx(1.0));

	server->timer_start(rid);
	CHECK(event_count[TimeServer::TIMER_EVENT_STARTED] == 1);
	CHECK(server->timer_is_running(rid));
	step(0.25);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.75));
	CHECK(server->timer_get_current_time(rid) == doctest::Approx(0.75));
	CHECK(server->timer_get_elapsed_time(rid) == doctest::Approx(0.25));
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 0);

	step(0.8);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	CHECK_FALSE(server->timer_is_running(rid));
	CHECK(server->timer_get_time_left(rid) == 0.0);
	CHECK(server->timer_get_current_time(rid) == 0.0);

	step(5.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	server->free_rid(rid);
	CHECK_FALSE(server->timer_is_valid(rid));
}

TEST_CASE("[TimeServer] Loop carries the remainder over, one timeout per frame") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID rid = make_timer(1.0, true);
	server->timer_start(rid);
	step(1.25);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	CHECK(server->timer_is_running(rid));
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.75));

	step(2.5); // 2.75 s past the start of this loop: one timeout now, the next one in the next frame.
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 2);
	step(0.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 3);
	server->timer_stop(rid);
	CHECK(event_count[TimeServer::TIMER_EVENT_STOPPED] == 1);
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] Stopwatch counts up, with and without an end") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID endless = make_timer(0.0);
	server->timer_set_tick_mode(endless, TimerInfo::TICK_MODE_STOPWATCH);
	server->timer_start(endless);
	step(5.0);
	CHECK(server->timer_get_current_time(endless) == doctest::Approx(5.0));
	CHECK(server->timer_is_running(endless));
	server->timer_stop(endless);
	CHECK(server->timer_get_current_time(endless) == doctest::Approx(5.0)); // Keeps the final time.

	const RID limited = make_timer(2.0);
	server->timer_set_tick_mode(limited, TimerInfo::TICK_MODE_STOPWATCH);
	server->timer_start(limited);
	step(1.5);
	CHECK(server->timer_get_current_time(limited) == doctest::Approx(1.5));
	CHECK(server->timer_get_time_left(limited) == doctest::Approx(0.5));
	step(1.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	CHECK(event_time[TimeServer::TIMER_EVENT_TIMEOUT] == doctest::Approx(2.0));
	server->free_rid(endless);
	server->free_rid(limited);
}

TEST_CASE("[TimeServer] Pause, resume, time scale, set and add time") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID rid = make_timer(1.0);
	server->timer_start(rid);
	step(0.3);
	server->timer_set_paused(rid, true);
	CHECK(event_count[TimeServer::TIMER_EVENT_PAUSED] == 1);
	step(10.0);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.7));
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 0);
	server->timer_set_paused(rid, false);
	CHECK(event_count[TimeServer::TIMER_EVENT_RESUMED] == 1);
	step(0.2);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.5));

	server->timer_set_time_scale(rid, 2.0);
	step(0.1);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.3));
	server->timer_add_time(rid, 1.0);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(1.3));
	server->timer_set_current_time(rid, 0.2);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(0.2));
	step(0.1);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] Ticks and alerts") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID rid = make_timer(10.0);
	server->timer_set_tick_interval(rid, 1.0);
	PackedFloat64Array alerts;
	alerts.push_back(5.0);
	alerts.push_back(3.0);
	server->timer_set_alerts(rid, alerts);
	server->timer_start(rid);
	step(0.5);
	CHECK(event_count[TimeServer::TIMER_EVENT_TICKED] == 0);
	step(0.5);
	CHECK(event_count[TimeServer::TIMER_EVENT_TICKED] == 1);
	CHECK(event_time[TimeServer::TIMER_EVENT_TICKED] == doctest::Approx(9.0));
	step(4.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_ALERT_REACHED] == 1);
	CHECK(event_time[TimeServer::TIMER_EVENT_ALERT_REACHED] == doctest::Approx(5.0));
	CHECK(event_count[TimeServer::TIMER_EVENT_TICKED] == 2); // One tick per frame at most.
	step(3.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_ALERT_REACHED] == 2);
	CHECK(event_time[TimeServer::TIMER_EVENT_ALERT_REACHED] == doctest::Approx(3.0));
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] Clocks: physics, unscaled and tree pause") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	const RID physics = make_timer(1.0);
	server->timer_set_clock(physics, "physics");
	const RID unscaled = make_timer(1.0);
	server->timer_set_clock(unscaled, "game_unscaled");
	const RID always = make_timer(1.0);
	server->timer_set_clock(always, "always");
	server->timer_start(physics);
	server->timer_start(unscaled);
	server->timer_start(always);

	server->process(0.5, 0.25, false, false);
	CHECK(server->timer_get_time_left(physics) == doctest::Approx(1.0));
	CHECK(server->timer_get_time_left(unscaled) == doctest::Approx(0.75));
	CHECK(server->timer_get_time_left(always) == doctest::Approx(0.5));

	server->process(0.5, 0.5, true, false);
	CHECK(server->timer_get_time_left(physics) == doctest::Approx(0.5));

	server->process(0.25, 0.25, false, true); // Tree paused: only "always" clocks advance.
	CHECK(server->timer_get_time_left(unscaled) == doctest::Approx(0.75));
	CHECK(server->timer_get_time_left(always) == doctest::Approx(0.25));

	server->timer_set_suspended(always, true);
	server->process(1.0, 1.0, false, true);
	CHECK(server->timer_get_time_left(always) == doctest::Approx(0.25));
	server->free_rid(physics);
	server->free_rid(unscaled);
	server->free_rid(always);
}

TEST_CASE("[SceneTree][TimeServer] Physics tick counts one physics step on unscaled clocks (#898)") {
	SceneTree *tree = SceneTree::get_singleton();
	TimeServer *server = TimeServer::get_singleton();
	const double step = 1.0 / Engine::get_singleton()->get_user_physics_ticks_per_second();
	const RID unscaled = make_timer(10.0);
	server->timer_set_clock(unscaled, "physics_unscaled");
	const RID always = make_timer(10.0);
	server->timer_set_clock(always, "physics_always_unscaled");
	server->timer_start(unscaled);
	server->timer_start(always);
	tree->physics_process(step);
	tree->physics_process(step);
	CHECK(server->timer_get_time_left(unscaled) == doctest::Approx(10.0 - 2 * step));
	CHECK(server->timer_get_time_left(always) == doctest::Approx(10.0 - 2 * step));
	server->free_rid(unscaled);
	server->free_rid(always);
}

TEST_CASE("[TimeServer] Many timers: heap order and stale entries") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	LocalVector<RID> rids;
	for (int idx = 0; idx < 100; idx++) {
		const RID rid = make_timer((idx + 1) * 0.01);
		server->timer_start(rid);
		rids.push_back(rid);
	}
	for (int idx = 0; idx < 300; idx++) {
		server->timer_set_paused(rids[idx % 100], true);
		server->timer_set_paused(rids[idx % 100], false);
	}
	step(0.505);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 50);
	step(0.5);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 100);
	for (const RID &rid : rids) {
		server->free_rid(rid);
	}
}

TEST_CASE("[TimeServer] Idle timers cost nothing per frame") {
	// 100000 running code timers that do not fire: a frame compares only the heap tops with the clocks.
	TimeServer *server = TimeServer::get_singleton();
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_total_time(1000.0);
	info->set_loop(true);
	LocalVector<Ref<TimerInstance>> instances;
	for (int idx = 0; idx < 100000; idx++) {
		instances.push_back(server->create_timer(info));
		instances[idx]->start();
	}
	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	for (int idx = 0; idx < 1000; idx++) {
		step(1.0 / 60.0);
	}
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - begin;
	MESSAGE("1000 frames with 100000 idle timers: ", usec, " µs.");
	CHECK_DURATION_BELOW(usec, 2000.0); // Idle timers must not be visited per frame.
	for (const Ref<TimerInstance> &instance : instances) {
		instance->stop();
	}
}

TEST_CASE("[TimeServer] TimerInstance, TimerInfo, lookup and pause_all") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_timer_name("round");
	info->set_total_time(2.0);
	const int count = server->get_timer_count();
	Ref<TimerInstance> instance = server->create_timer(info);
	CHECK(server->get_timer_count() == count + 1);
	CHECK(server->get_timer("round") == instance->get_rid());
	CHECK(server->timer_get_object(instance->get_rid()) == instance.ptr());

	SIGNAL_WATCH(instance.ptr(), SNAME("timeout"));
	SIGNAL_WATCH(instance.ptr(), SNAME("pause_changed"));
	instance->start();
	step(0.5);
	server->pause_all_timers();
	CHECK(instance->is_paused());
	SIGNAL_CHECK(SNAME("pause_changed"), emissions_with(true));
	server->resume_all_timers();
	CHECK_FALSE(instance->is_paused());
	CHECK(instance->get_time_text() == "00:02");

	info->set_total_time(0.5); // Applies live: 0.5 s have passed, so the timer ends in the next frame.
	step(0.0);
	SIGNAL_CHECK(SNAME("timeout"), emissions_without_args());
	CHECK(instance->is_stopped());
	SIGNAL_UNWATCH(instance.ptr(), SNAME("timeout"));
	SIGNAL_UNWATCH(instance.ptr(), SNAME("pause_changed"));

	const RID rid = instance->get_rid();
	instance.unref();
	CHECK_FALSE(server->timer_is_valid(rid));
}

TEST_CASE("[TimeServer] A running TimerInstance stays alive until it ends") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_total_time(1.0);
	RID rid;
	{
		Ref<TimerInstance> instance = server->create_timer(info);
		rid = instance->get_rid();
		instance->start();
	}
	CHECK(server->timer_is_valid(rid));
	step(1.5);
	CHECK_FALSE(server->timer_is_valid(rid));
}

TEST_CASE("[TimeServer] A dropped TimerInstance with connected signals is freed after it ends") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_total_time(0.5);
	signal_counts[0] = 0;
	signal_counts[1] = 0;
	RID rid;
	{
		Ref<TimerInstance> instance = server->create_timer(info);
		rid = instance->get_rid();
		instance->connect(SNAME("started"), callable_mp_static(&count_signal).bind(0));
		instance->connect(SNAME("timeout"), callable_mp_static(&count_signal).bind(1));
		server->begin_node_pass(false); // Started during the node pass, as from a script's _process().
		instance->start();
	}
	CHECK(signal_counts[0] == 1);
	step(0.25);
	CHECK(server->timer_is_valid(rid));
	step(0.5);
	CHECK(signal_counts[1] == 1);
	CHECK_FALSE(server->timer_is_valid(rid));
}

TEST_CASE("[TimeServer] TimerInstance before the first start, after stop and after the end") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_total_time(2.0);
	Ref<TimerInstance> instance = server->create_timer(info);
	CHECK(instance->is_stopped());
	CHECK(instance->get_time_left() == doctest::Approx(2.0));
	CHECK(instance->get_current_time() == doctest::Approx(2.0));
	CHECK(instance->get_time_text() == "00:02");
	info->set_total_time(3.0);
	CHECK(instance->get_time_text() == "00:03");
	instance->start();
	step(1.0);
	CHECK(instance->get_time_left() == doctest::Approx(2.0));
	instance->stop();
	CHECK(instance->get_time_left() == 0.0);
	CHECK(instance->get_current_time() == 0.0);
	CHECK(instance->get_time_text() == "00:00");
	instance->start();
	step(5.0);
	CHECK(instance->is_stopped());
	CHECK(instance->get_time_left() == 0.0);

	Ref<TimerInfo> stopwatch_info;
	stopwatch_info.instantiate();
	stopwatch_info->set_total_time(2.0);
	stopwatch_info->set_tick_mode(TimerInfo::TICK_MODE_STOPWATCH);
	Ref<TimerInstance> stopwatch = server->create_timer(stopwatch_info);
	CHECK(stopwatch->get_current_time() == 0.0); // A stopwatch starts at zero.
	CHECK(stopwatch->get_time_left() == 0.0);
}

TEST_CASE("[TimeServer] format_time") {
	CHECK(TimeServer::format_time(75.4) == "01:15");
	CHECK(TimeServer::format_time(4503.25) == "75:03");
	CHECK(TimeServer::format_time(3723.456, "{h}:{mm}:{ss}.{cs}") == "1:02:03.45");
	CHECK(TimeServer::format_time(3723.456, "{s}.{ms}") == "3723.456");
	CHECK(TimeServer::format_time(59.99, "{mm}:{ss}") == "00:59");
	CHECK(TimeServer::format_time(59.01, "{mm}:{ss}", true) == "01:00");
	CHECK(TimeServer::format_time(0.2, "{s}", true) == "1");
	CHECK(TimeServer::format_time(-3.0, "{s}") == "0");
}

TEST_CASE("[TimeServer] Equal end times fire in start order") {
	TimeServer *server = TimeServer::get_singleton();
	timeout_order.clear();
	LocalVector<RID> rids;
	for (int idx = 0; idx < 16; idx++) {
		const RID rid = server->timer_create();
		server->timer_set_callback(rid, callable_mp_static(&on_ordered_event).bind(idx));
		server->timer_set_total_time(rid, 1.0);
		server->timer_start(rid);
		rids.push_back(rid);
	}
	step(1.0);
	REQUIRE(timeout_order.size() == 16);
	for (int idx = 0; idx < 16; idx++) {
		CHECK(timeout_order[idx] == idx);
	}
	for (const RID &rid : rids) {
		server->free_rid(rid);
	}
}

TEST_CASE("[TimeServer] Engine-owned timers are skipped by pause_all, resume_all and stop_all") {
	TimeServer *server = TimeServer::get_singleton();
	const RID own = make_timer(1.0);
	server->timer_set_engine_owned(own, true);
	server->timer_start(own);
	server->pause_all_timers();
	CHECK_FALSE(server->timer_is_paused(own));
	server->stop_all_timers();
	CHECK(server->timer_is_running(own));
	server->timer_set_paused(own, true);
	server->resume_all_timers();
	CHECK(server->timer_is_paused(own));
	server->free_rid(own);
}

// Timer node behavior shared by both paths: the project setting off (Godot's code path) and on (TimeServer).
static void check_common_timer_node_behavior(bool p_use_server) {
	GDREGISTER_CLASS(TimerProbe);
	TimerNodePath path(p_use_server);
	SceneTree *tree = SceneTree::get_singleton();
	TimerProbe *probe = memnew(TimerProbe);
	Timer *timer = memnew(Timer);
	probe->timer = timer;
	probe->set_process(true);
	tree->get_root()->add_child(probe);
	tree->get_root()->add_child(timer);
	CHECK(timer->get_timer_rid().is_valid() == p_use_server);

	SUBCASE("A timer started during the node pass skips this frame's delta") {
		probe->start_time = 1.0;
		tree->process(0.5);
		CHECK_FALSE(timer->is_stopped());
		CHECK(timer->get_time_left() == doctest::Approx(1.0));
		tree->process(0.5);
		CHECK(timer->get_time_left() == doctest::Approx(0.5));
	}

	SUBCASE("A timer started between frames counts the next frame") {
		timer->start(1.0);
		tree->process(0.25);
		CHECK(timer->get_time_left() == doctest::Approx(0.75));
	}

	SUBCASE("Changing wait_time keeps the time left of the running cycle") {
		timer->start(1.0);
		tree->process(0.25);
		timer->set_wait_time(0.5);
		CHECK(timer->get_time_left() == doctest::Approx(0.75));
		CHECK(timer->get_wait_time() == doctest::Approx(0.5));
		tree->process(1.0);
		CHECK(timer->get_time_left() == doctest::Approx(0.25)); // 0.25 s into the next cycle, which uses the new wait_time.
	}

	SUBCASE("New members: signals, pause, resume, restart, current time") {
		SIGNAL_WATCH(timer, SNAME("started"));
		SIGNAL_WATCH(timer, SNAME("stopped"));
		SIGNAL_WATCH(timer, SNAME("pause_changed"));
		timer->start(2.0);
		SIGNAL_CHECK(SNAME("started"), emissions_without_args());
		tree->process(0.5);
		CHECK(timer->get_current_time() == doctest::Approx(1.5));
		timer->add_time(1.0);
		CHECK(timer->get_time_left() == doctest::Approx(2.5));
		timer->set_current_time(1.0);
		CHECK(timer->get_time_left() == doctest::Approx(1.0));
		CHECK(timer->get_time_text("{s}.{ds}") == "1.0");
		timer->pause();
		SIGNAL_CHECK(SNAME("pause_changed"), emissions_with(true));
		tree->process(5.0);
		CHECK(timer->get_time_left() == doctest::Approx(1.0));
		timer->resume();
		SIGNAL_CHECK(SNAME("pause_changed"), emissions_with(false));
		timer->restart();
		CHECK(timer->get_time_left() == doctest::Approx(2.0));
		timer->stop();
		SIGNAL_CHECK(SNAME("stopped"), emissions_without_args());
		CHECK(timer->is_stopped());
		CHECK(timer->get_current_time() == 0.0);
		SIGNAL_UNWATCH(timer, SNAME("started"));
		SIGNAL_UNWATCH(timer, SNAME("stopped"));
		SIGNAL_UNWATCH(timer, SNAME("pause_changed"));
	}

	SUBCASE("A stopwatch with wait_time 0 counts up without an end") {
		SIGNAL_WATCH(timer, SNAME("timeout"));
		ERR_PRINT_OFF;
		timer->set_wait_time(0.0); // A countdown keeps Godot's check.
		ERR_PRINT_ON;
		CHECK(timer->get_wait_time() == doctest::Approx(1.0));
		timer->set_tick_mode(TimerInfo::TICK_MODE_STOPWATCH);
		timer->set_wait_time(0.0);
		CHECK(timer->get_wait_time() == 0.0);
		CHECK(timer->get_configuration_warnings().is_empty());
		timer->start();
		CHECK_FALSE(timer->is_stopped());
		tree->process(0.5);
		tree->process(2.0);
		CHECK(timer->get_current_time() == doctest::Approx(2.5));
		CHECK(timer->get_time_left() == 0.0);
		CHECK_FALSE(timer->is_stopped());
		SIGNAL_CHECK_FALSE(SNAME("timeout"));
		timer->set_current_time(10.0);
		CHECK(timer->get_current_time() == doctest::Approx(10.0));
		timer->stop();
		CHECK(timer->is_stopped());
		SIGNAL_UNWATCH(timer, SNAME("timeout"));
	}

	SUBCASE("Before the first start, a countdown with timer_info shows its full time") {
		CHECK(timer->get_time_left() == 0.0); // Without timer_info, as in Godot.
		CHECK(timer->get_current_time() == 0.0);
		Ref<TimerInfo> info;
		info.instantiate();
		info->set_total_time(2.0);
		timer->set_timer_info(info);
		CHECK(timer->is_stopped());
		CHECK(timer->get_time_left() == doctest::Approx(2.0));
		CHECK(timer->get_current_time() == doctest::Approx(2.0));
		CHECK(timer->get_time_text() == "00:02");
		timer->start();
		tree->process(0.5);
		CHECK(timer->get_time_left() == doctest::Approx(1.5));
		timer->stop();
		CHECK(timer->is_stopped());
		CHECK(timer->get_time_left() == 0.0);
		CHECK(timer->get_current_time() == 0.0);
		timer->set_timer_info(Ref<TimerInfo>());
	}

	SUBCASE("A one-shot end emits timeout without stopped") {
		SIGNAL_WATCH(timer, SNAME("timeout"));
		SIGNAL_WATCH(timer, SNAME("stopped"));
		timer->set_one_shot(true);
		timer->start(0.5);
		tree->process(0.75);
		SIGNAL_CHECK(SNAME("timeout"), emissions_without_args());
		SIGNAL_CHECK_FALSE(SNAME("stopped"));
		CHECK(timer->is_stopped());
		SIGNAL_UNWATCH(timer, SNAME("timeout"));
		SIGNAL_UNWATCH(timer, SNAME("stopped"));
	}

	memdelete(timer);
	memdelete(probe);
}

TEST_CASE("[SceneTree][TimeServer] Timer node, setting off: common behavior on Godot's code path") {
	check_common_timer_node_behavior(false);
}

TEST_CASE("[SceneTree][TimeServer] Timer node, setting on: common behavior on TimeServer") {
	check_common_timer_node_behavior(true);
}

TEST_CASE("[TimeServer] Timer binds tick_mode before wait_time") {
	// A saved scene sets properties in this order: a stopwatch's wait_time 0 loads after its tick mode.
	List<PropertyInfo> properties;
	ClassDB::get_property_list("Timer", &properties, true);
	int tick_mode_index = -1;
	int wait_time_index = -1;
	int index = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "tick_mode") {
			tick_mode_index = index;
		} else if (property.name == "wait_time") {
			wait_time_index = index;
		}
		index++;
	}
	CHECK(tick_mode_index >= 0);
	CHECK(tick_mode_index < wait_time_index);
}

TEST_CASE("[SceneTree][TimeServer] Timer node, setting off: upstream timeout point and comparison") {
	GDREGISTER_CLASS(TimerProbe);
	SceneTree *tree = SceneTree::get_singleton();
	Timer *timer = memnew(Timer);
	TimerProbe *probe = memnew(TimerProbe); // After the timer: processed after it in the node pass.
	probe->timer = timer;
	probe->set_process(true);
	tree->get_root()->add_child(timer);
	tree->get_root()->add_child(probe);
	CHECK_FALSE(timer->get_timer_rid().is_valid());

	timer->set_one_shot(true);
	timer->start(1.0);
	CHECK(timer->is_processing_internal());
	SIGNAL_WATCH(timer, SNAME("timeout"));
	tree->process(0.5);
	tree->process(0.5);
	SIGNAL_CHECK_FALSE(SNAME("timeout")); // Fires once time_left < 0, not at 0 (is_stopped() is already true at 0, as upstream).
	tree->process(0.25);
	Array signal_args = { {} };
	SIGNAL_CHECK(SNAME("timeout"), signal_args);
	SIGNAL_UNWATCH(timer, SNAME("timeout"));
	CHECK(timer->is_stopped());
	CHECK(probe->stopped_in_pass); // timeout fired during the node pass, before the next node.

	memdelete(probe);
	memdelete(timer);
}

TEST_CASE("[SceneTree][TimeServer] Timer node, setting on: timeout after the node pass, at <=, internal timers") {
	GDREGISTER_CLASS(TimerProbe);
	TimerNodePath path(true);
	TimeServer *server = TimeServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	Timer *timer = memnew(Timer);
	TimerProbe *probe = memnew(TimerProbe);
	probe->timer = timer;
	probe->set_process(true);
	tree->get_root()->add_child(timer);
	tree->get_root()->add_child(probe);

	timer->set_one_shot(true);
	timer->start(1.0);
	CHECK_FALSE(timer->is_processing_internal());
	tree->process(0.5);
	tree->process(0.5);
	CHECK(timer->is_stopped()); // Fires once the end is reached.
	CHECK_FALSE(probe->stopped_in_pass); // timeout fired after all nodes were processed.

	Timer *internal = memnew(Timer);
	tree->get_root()->add_child(internal, false, Node::INTERNAL_MODE_FRONT);
	internal->start(1.0);
	server->pause_all_timers();
	CHECK_FALSE(internal->is_paused());
	server->stop_all_timers();
	CHECK_FALSE(internal->is_stopped());

	memdelete(internal);
	memdelete(probe);
	memdelete(timer);
}

TEST_CASE("[SceneTree][TimeServer] Timer node: tree pause, process mode, TimerInfo and new API") {
	TimerNodePath path(true);
	TimeServer *server = TimeServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	Timer *timer = memnew(Timer);
	CHECK_FALSE(timer->get_timer_rid().is_valid());
	tree->get_root()->add_child(timer);
	const RID rid = timer->get_timer_rid();
	CHECK(rid.is_valid());
	CHECK(server->timer_get_object(rid) == timer);

	SUBCASE("Tree pause and process_mode") {
		SIGNAL_WATCH(timer, SNAME("timeout"));
		timer->start(1.0);
		tree->set_pause(true);
		tree->process(2.0);
		SIGNAL_CHECK_FALSE(SNAME("timeout"));
		CHECK(timer->get_time_left() == doctest::Approx(1.0));
		timer->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		tree->process(2.0);
		SIGNAL_CHECK(SNAME("timeout"), emissions_without_args());
		tree->set_pause(false);
		SIGNAL_UNWATCH(timer, SNAME("timeout"));
	}

	SUBCASE("pause_all acts on Timer nodes") {
		SIGNAL_WATCH(timer, SNAME("pause_changed"));
		timer->start(1.0);
		server->pause_all_timers();
		CHECK(timer->is_paused());
		SIGNAL_CHECK(SNAME("pause_changed"), emissions_with(true));
		server->stop_all_timers();
		CHECK(timer->is_stopped());
		timer->resume();
		SIGNAL_UNWATCH(timer, SNAME("pause_changed"));
	}

	SUBCASE("TimerInfo applies to the node") {
		Ref<TimerInfo> info;
		info.instantiate();
		info->set_total_time(3.0);
		info->set_loop(true);
		info->set_tick_mode(TimerInfo::TICK_MODE_STOPWATCH);
		timer->set_timer_info(info);
		CHECK(timer->get_wait_time() == doctest::Approx(3.0));
		CHECK_FALSE(timer->is_one_shot());
		CHECK(timer->get_tick_mode() == TimerInfo::TICK_MODE_STOPWATCH);
		timer->start();
		tree->process(1.25);
		CHECK(timer->get_current_time() == doctest::Approx(1.25));
		CHECK(timer->get_time_text("{s}.{cs}") == "1.25");
		timer->add_time(1.0);
		CHECK(timer->get_current_time() == doctest::Approx(2.25));
		timer->stop();
		timer->set_timer_info(Ref<TimerInfo>());
	}

	SUBCASE("State survives reparenting") {
		timer->start(5.0);
		tree->process(1.0);
		tree->get_root()->remove_child(timer);
		tree->process(1.0);
		tree->get_root()->add_child(timer);
		CHECK(timer->get_time_left() == doctest::Approx(4.0));
		CHECK(timer->get_timer_rid() == rid);
		timer->stop();
	}

	memdelete(timer);
	CHECK_FALSE(server->timer_is_valid(rid));
}

/* Named clocks (#790) */

static Ref<Clock> make_clock(const StringName &p_name, Clock::ClockKind p_kind, double p_start = 0.0) {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_clock_name(p_name);
	clock->set_kind(p_kind);
	clock->set_start_time(p_start);
	clock->set_notify_units(0);
	return clock;
}

TEST_CASE("[TimeServer] Built-in clocks keep the bit layout") {
	TimeServer *server = TimeServer::get_singleton();
	const TypedArray<StringName> names = server->get_clocks();
	REQUIRE(names.size() >= 9);
	CHECK(StringName(names[0]) == StringName("game"));
	CHECK(StringName(names[1]) == StringName("physics"));
	CHECK(StringName(names[2]) == StringName("always"));
	CHECK(StringName(names[3]) == StringName("physics_always"));
	CHECK(StringName(names[4]) == StringName("game_unscaled"));
	CHECK(StringName(names[5]) == StringName("physics_unscaled"));
	CHECK(StringName(names[6]) == StringName("always_unscaled"));
	CHECK(StringName(names[7]) == StringName("physics_always_unscaled"));
	CHECK(StringName(names[8]) == StringName("real"));
	CHECK(server->get_builtin_clock(true, true, true) == StringName("physics_always_unscaled"));
	CHECK(server->get_builtin_clock_bits("always_unscaled") == 6);
	CHECK(server->get_builtin_clock_bits("real") == -1);
	CHECK(server->clock_get_kind("game") == Clock::CLOCK_KIND_SESSION);
	CHECK(server->clock_get_kind("real") == Clock::CLOCK_KIND_REAL);

	const RID rid = make_timer(1.0);
	CHECK(server->timer_get_clock(rid) == StringName("game"));
	Ref<TimerInfo> info;
	info.instantiate();
	info->set_process_callback(TimerInfo::PROCESS_CALLBACK_PHYSICS);
	info->set_ignore_time_scale(true);
	server->timer_set_info(rid, info);
	CHECK(server->timer_get_clock(rid) == StringName("physics_unscaled"));

	ERR_PRINT_OFF;
	server->clock_set_paused("game", true); // Built-in clocks can't be changed.
	server->remove_clock("game");
	ERR_PRINT_ON;
	CHECK_FALSE(server->clock_is_paused("game"));
	CHECK(server->has_clock("game"));
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] User clocks: speed, pause, tree pause and timers") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	Ref<Clock> fast = make_clock("fast", Clock::CLOCK_KIND_SIMULATION, 100.0);
	fast->set_time_scale(10.0);
	server->add_clock(fast);
	REQUIRE(server->has_clock("fast"));
	fast->set_time_scale(1.0); // Later edits do not reach the server.
	CHECK(server->clock_get_time_scale("fast") == doctest::Approx(10.0));

	const RID rid = make_timer(30.0);
	server->timer_set_clock(rid, "fast");
	CHECK(server->timer_get_clock(rid) == StringName("fast"));
	server->timer_start(rid);
	step(1.0);
	CHECK(server->clock_get_time("fast") == doctest::Approx(110.0));
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(20.0));

	server->clock_set_paused("fast", true);
	step(1.0);
	CHECK(server->clock_is_paused("fast"));
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(20.0));
	CHECK(server->timer_is_running(rid));
	CHECK_FALSE(server->timer_is_paused(rid));
	server->clock_set_paused("fast", false);

	server->process(1.0, 1.0, false, true); // Tree paused: a pausable clock stops.
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(20.0));

	step(2.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	server->free_rid(rid);
	server->remove_clock("fast");
	CHECK_FALSE(server->has_clock("fast"));
}

TEST_CASE("[TimeServer] Clock jumps rebase timers; remove_clock moves them to game") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION));
	const RID rid = make_timer(10.0);
	server->timer_set_clock(rid, "world");
	server->timer_start(rid);
	step(4.0);

	SIGNAL_WATCH(server, SNAME("clock_time_set"));
	server->clock_set_time("world", 1000000.0);
	Array args;
	args.push_back(StringName("world"));
	Array emissions;
	emissions.push_back(args);
	SIGNAL_CHECK(SNAME("clock_time_set"), emissions);
	SIGNAL_UNWATCH(server, SNAME("clock_time_set"));
	step(1.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 0);
	CHECK(server->timer_get_time_left(rid) == doctest::Approx(5.0));

	ERR_PRINT_OFF; // One warning: the timer on the removed clock.
	server->remove_clock("world");
	ERR_PRINT_ON;
	CHECK(event_count[TimeServer::TIMER_EVENT_STOPPED] == 1);
	CHECK_FALSE(server->timer_is_running(rid));
	CHECK(server->timer_get_clock(rid) == StringName("game"));
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] Loops shorter than a frame: skipped on user clocks, carried on built-in clocks") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	Ref<Clock> fast = make_clock("fast", Clock::CLOCK_KIND_SESSION);
	fast->set_time_scale(10.0);
	server->add_clock(fast);
	const RID user = make_timer(1.0, true);
	server->timer_set_clock(user, "fast");
	server->timer_start(user);
	step(0.35); // 3.5 seconds of the clock.
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 1);
	CHECK(server->timer_get_time_left(user) == doctest::Approx(0.5));
	server->free_rid(user);
	server->remove_clock("fast");

	reset_events();
	const RID builtin = make_timer(1.0, true);
	server->timer_start(builtin);
	step(3.5);
	step(0.0);
	CHECK(event_count[TimeServer::TIMER_EVENT_TIMEOUT] == 2); // One per frame; the rest is carried over.
	server->free_rid(builtin);
}

TEST_CASE("[TimeServer] Play clocks stop while the app is unfocused") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("play", Clock::CLOCK_KIND_PLAY));
	server->process(1.0, 2.0, false, false);
	CHECK(server->clock_get_time("play") == doctest::Approx(2.0)); // Unscaled.
	server->set_application_unfocused(true);
	step(1.0);
	CHECK(server->clock_get_time("play") == doctest::Approx(2.0));
	server->set_application_unfocused(false);
	step(1.0); // The first frame after focus is skipped.
	step(1.0);
	CHECK(server->clock_get_time("play") == doctest::Approx(3.0));
	server->remove_clock("play");
}

static int world_unit_count = 0;
static int world_unit = -1;
static int64_t world_value = -1;

static void on_world_unit_changed(const StringName &p_clock, int p_unit, int64_t p_value) {
	if (p_clock == StringName("world")) { // The built-in clocks send their own signals.
		world_unit_count++;
		world_unit = p_unit;
		world_value = p_value;
	}
}

TEST_CASE("[TimeServer] Unit signals: one per unit and frame, newest value") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<Clock> world = make_clock("world", Clock::CLOCK_KIND_SIMULATION);
	world->set_notify_units(1 << Clock::CLOCK_UNIT_HOUR);
	server->add_clock(world);
	world_unit_count = 0;
	const Callable callable = callable_mp_static(&on_world_unit_changed);
	server->connect("clock_unit_changed", callable);
	step(3.0 * 3600.0 + 1.0);
	CHECK(world_unit_count == 1);
	CHECK(world_unit == Clock::CLOCK_UNIT_HOUR);
	CHECK(world_value == 3);
	step(1.0);
	CHECK(world_unit_count == 1);
	server->disconnect("clock_unit_changed", callable);
	server->remove_clock("world");
}

TEST_CASE("[TimeServer] Dates, calendars and formatting") {
	TimeServer *server = TimeServer::get_singleton();
	CHECK(TimeServer::format_time(90061.0, "{d}:{hh}:{mm}:{ss}") == "1:01:01:01");
	CHECK(TimeServer::format_time(90061.0, "{dd} {hh}") == "01 01");

	server->add_clock(make_clock("gregorian", Clock::CLOCK_KIND_SIMULATION, 86400.0 + 3600.0 * 14.0 + 5.0 * 60.0));
	const Dictionary date = server->clock_get_datetime("gregorian");
	CHECK(int(date["year"]) == 1970);
	CHECK(int(date["month"]) == 1);
	CHECK(int(date["day"]) == 2);
	CHECK(String(date["month_name"]) == "January");
	CHECK(String(date["weekday_name"]) == "Friday");
	CHECK(server->clock_format("gregorian", "{d}. {month_name} {year}, {hh}:{mm}") == "2. January 1970, 14:05");
	server->remove_clock("gregorian");

	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	calendar->set_hours_per_day(20);
	PackedInt32Array days;
	days.push_back(30);
	days.push_back(30);
	calendar->set_days_per_month(days);
	PackedStringArray months;
	months.push_back("Frostfall");
	months.push_back("Seedmoon");
	calendar->set_month_names(months);
	Ref<Clock> elder = make_clock("elder", Clock::CLOCK_KIND_SIMULATION, 61.0 * 20.0 * 3600.0 + 3.0 * 3600.0); // Day 61: year 2.
	elder->set_calendar(calendar);
	server->add_clock(elder);
	const Dictionary elder_date = server->clock_get_datetime("elder");
	CHECK(int(elder_date["year"]) == 2);
	CHECK(int(elder_date["month"]) == 1);
	CHECK(int(elder_date["day"]) == 2);
	CHECK(int(elder_date["hour"]) == 3);
	CHECK(String(elder_date["month_name"]) == "Frostfall");
	server->remove_clock("elder");

	server->add_clock(make_clock("session", Clock::CLOCK_KIND_SESSION, 90061.0));
	CHECK(server->clock_format("session") == "01:01:01:01");
	CHECK(int(server->clock_get_datetime("session")["day"]) == 1);
	server->remove_clock("session");
}

TEST_CASE("[TimeServer] get_state and set_state") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("play", Clock::CLOCK_KIND_PLAY, 45296.5));
	Ref<Clock> world = make_clock("world", Clock::CLOCK_KIND_SIMULATION, 1000.0);
	world->set_time_scale(60.0);
	server->add_clock(world);
	server->add_clock(make_clock("session", Clock::CLOCK_KIND_SESSION, 5.0));

	const Dictionary state = server->get_state();
	CHECK(int(state["version"]) == 1);
	const Dictionary clocks = state["clocks"];
	CHECK(clocks.size() == 2); // Session, real and built-in clocks are never saved.
	CHECK(double(Dictionary(clocks["play"])["time"]) == doctest::Approx(45296.5));
	CHECK(double(Dictionary(clocks["world"])["time_scale"]) == doctest::Approx(60.0));

	server->clock_set_time("play", 0.0);
	server->clock_set_time_scale("world", 1.0);
	server->set_state(state);
	CHECK(server->clock_get_time("play") == doctest::Approx(45296.5));
	CHECK(server->clock_get_time_scale("world") == doctest::Approx(60.0));

	Dictionary future = state.duplicate(true);
	future["version"] = 2;
	server->clock_set_time("play", 7.0);
	ERR_PRINT_OFF;
	server->set_state(future);
	ERR_PRINT_ON;
	CHECK(server->clock_get_time("play") == doctest::Approx(7.0)); // Unchanged.

	server->remove_clock("play");
	server->remove_clock("world");
	server->remove_clock("session");
}

TEST_CASE("[TimeServer] TimerInfo.clock and clocks from a ClockSet resource") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<ClockSet> set;
	set.instantiate();
	TypedArray<Clock> list;
	list.push_back(make_clock("world", Clock::CLOCK_KIND_SIMULATION));
	set->set_clocks(list);
	CHECK(set->get_clocks().size() == 1);
	server->add_clock(set->get_clocks()[0]);

	Ref<TimerInfo> info;
	info.instantiate();
	info->set_clock("world");
	Ref<TimerInstance> instance = server->create_timer(info);
	CHECK(server->timer_get_clock(instance->get_rid()) == StringName("world"));
	ERR_PRINT_OFF; // One warning: the timer on the removed clock.
	server->remove_clock("world");
	ERR_PRINT_ON;
	CHECK(server->timer_get_clock(instance->get_rid()) == StringName("game"));
}

TEST_CASE("[TimeServer] A real clock shows local time while clock_get_time stays Unix time") {
	TimeServer *server = TimeServer::get_singleton();
	const double before = Time::get_singleton()->get_unix_time_from_system();
	const double unix_time = server->clock_get_time("real");
	const Dictionary date = server->clock_get_datetime("real");
	const double after = Time::get_singleton()->get_unix_time_from_system();
	CHECK(unix_time >= before);
	CHECK(unix_time <= after);
	CHECK(unix_time > 1.7e9);
	const int64_t bias = (int64_t)Time::get_singleton()->get_time_zone_from_system()["bias"] * 60;
	// The second may turn between the reads: the date matches one of the two local times.
	const Dictionary local_before = Time::get_singleton()->get_datetime_dict_from_unix_time((int64_t)Math::floor(before) + bias);
	const Dictionary local_after = Time::get_singleton()->get_datetime_dict_from_unix_time((int64_t)Math::floor(after) + bias);
	const bool matches_before = int(date["hour"]) == int(local_before["hour"]) && int(date["day"]) == int(local_before["day"]);
	const bool matches_after = int(date["hour"]) == int(local_after["hour"]) && int(date["day"]) == int(local_after["day"]);
	CHECK((matches_before || matches_after));
	CHECK(int(date["weekday"]) >= 0);
	CHECK(server->clock_format("real", "{hh}").length() == 2);
}

TEST_CASE("[TimeServer] clock_get_progress through second, minute, hour, day, month and year") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, 12.0 * 3600.0));
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_DAY) == doctest::Approx(0.5));
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_HOUR) == doctest::Approx(0.0));
	server->clock_set_time("world", 12.0 * 3600.0 + 15.0 * 60.0 + 30.5);
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_HOUR) == doctest::Approx(930.5 / 3600.0));
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_MINUTE) == doctest::Approx(30.5 / 60.0));
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_SECOND) == doctest::Approx(0.5));
	server->clock_set_time("world", 15.0 * 86400.0); // 1970-01-16, 31 days in the month.
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_MONTH) == doctest::Approx(15.0 / 31.0));
	CHECK(server->clock_get_progress("world", Clock::CLOCK_UNIT_YEAR) == doctest::Approx(15.0 / 365.0));
	server->remove_clock("world");

	// A calendar of 2 months of 30 days and 20-hour days.
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	calendar->set_hours_per_day(20);
	PackedInt32Array days;
	days.push_back(30);
	days.push_back(30);
	calendar->set_days_per_month(days);
	Ref<Clock> elder = make_clock("elder", Clock::CLOCK_KIND_SIMULATION, 35.0 * 20.0 * 3600.0 + 10.0 * 3600.0); // Day 36: month 2, day 6, 10:00.
	elder->set_calendar(calendar);
	server->add_clock(elder);
	CHECK(server->clock_get_progress("elder", Clock::CLOCK_UNIT_DAY) == doctest::Approx(0.5));
	CHECK(server->clock_get_progress("elder", Clock::CLOCK_UNIT_MONTH) == doctest::Approx((5.0 + 0.5) / 30.0));
	CHECK(server->clock_get_progress("elder", Clock::CLOCK_UNIT_YEAR) == doctest::Approx((30.0 + 5.0 + 0.5) / 60.0));
	server->remove_clock("elder");

	// A session clock has no months and years.
	server->add_clock(make_clock("session", Clock::CLOCK_KIND_SESSION, 90.0));
	CHECK(server->clock_get_progress("session", Clock::CLOCK_UNIT_MINUTE) == doctest::Approx(0.5));
	CHECK(server->clock_get_progress("session", Clock::CLOCK_UNIT_YEAR) == 0.0);
	server->remove_clock("session");
	ERR_PRINT_OFF;
	CHECK(server->clock_get_progress("missing", Clock::CLOCK_UNIT_DAY) == 0.0);
	ERR_PRINT_ON;
}

static bool game_second_changed = false;

static void on_unit_changed(const StringName &p_clock, int p_unit, int64_t p_value) {
	game_second_changed = game_second_changed || (p_clock == StringName("game") && p_unit == Clock::CLOCK_UNIT_SECOND);
}

TEST_CASE("[TimeServer] Built-in clocks send unit signals") {
	TimeServer *server = TimeServer::get_singleton();
	game_second_changed = false;
	const Callable callable = callable_mp_static(&on_unit_changed);
	server->connect("clock_unit_changed", callable);
	step(1.0);
	CHECK(game_second_changed);
	server->disconnect("clock_unit_changed", callable);
}

TEST_CASE("[SceneTree][TimeServer] Timer node: a user clock in TimerInfo.clock runs on the server without the setting") {
	TimeServer *server = TimeServer::get_singleton();
	CHECK_FALSE(server->is_used_for_timer_nodes());
	Ref<Clock> fast = make_clock("fast", Clock::CLOCK_KIND_SESSION);
	fast->set_time_scale(10.0);
	server->add_clock(fast);
	SceneTree *tree = SceneTree::get_singleton();

	Ref<TimerInfo> info;
	info.instantiate();
	info->set_clock("fast");
	info->set_total_time(10.0);

	Timer *timer = memnew(Timer);
	timer->set_timer_info(info);
	tree->get_root()->add_child(timer);
	CHECK(timer->get_timer_rid().is_valid());
	CHECK(server->timer_get_clock(timer->get_timer_rid()) == StringName("fast"));
	timer->start();
	tree->process(0.5);
	CHECK(timer->get_time_left() == doctest::Approx(5.0));
	tree->process(0.5);
	CHECK(timer->is_stopped());

	// A built-in clock keeps Godot's own code path while the setting is off, as does a node without TimerInfo.
	Timer *builtin = memnew(Timer);
	Ref<TimerInfo> builtin_info;
	builtin_info.instantiate();
	builtin_info->set_clock("always");
	builtin->set_timer_info(builtin_info);
	tree->get_root()->add_child(builtin);
	CHECK_FALSE(builtin->get_timer_rid().is_valid());

	// Setting the clock on a node that is in the tree and not running moves it to the server.
	builtin_info->set_clock("fast");
	CHECK(builtin->get_timer_rid().is_valid());
	CHECK(server->timer_get_clock(builtin->get_timer_rid()) == StringName("fast"));

	// An unknown clock falls back to the built-in clock; no server timer is created.
	Timer *unknown = memnew(Timer);
	Ref<TimerInfo> unknown_info;
	unknown_info.instantiate();
	unknown_info->set_clock("nowhere");
	ERR_PRINT_OFF; // One warning: no clock named 'nowhere'.
	unknown->set_timer_info(unknown_info);
	tree->get_root()->add_child(unknown);
	ERR_PRINT_ON;
	CHECK_FALSE(unknown->get_timer_rid().is_valid());

	memdelete(unknown);
	memdelete(builtin);
	memdelete(timer);
	server->remove_clock("fast");
}

TEST_CASE("[SceneTree][TimeServer] Date of another time and days from a date") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<ClockCalendar> calendar;
	calendar.instantiate();
	PackedInt32Array days;
	days.push_back(30);
	days.push_back(40);
	calendar->set_days_per_month(days);
	// The inverse of split_days(): every day of three years comes back as itself.
	for (int64_t day_index = -5; day_index < 3 * 70; day_index++) {
		int64_t year;
		int month, day, weekday;
		calendar->split_days(day_index, year, month, day, weekday);
		CHECK(calendar->days_from_date(year, month, day) == day_index);
	}
	CHECK(calendar->days_from_date(1, 1, 1) == 0);
	CHECK(calendar->days_from_date(2, 2, 1) == 70 + 30);

	Ref<Clock> world = make_clock("dated", Clock::CLOCK_KIND_SIMULATION, 0.0);
	world->set_calendar(calendar);
	server->add_clock(world);
	// clock_get_datetime_at() looks at another time, the clock itself does not move.
	const Dictionary later = server->clock_get_datetime_at("dated", 31.0 * 86400.0);
	CHECK(int(later["month"]) == 2);
	CHECK(int(later["day"]) == 2);
	CHECK(int(later["weekday_count"]) == 7);
	CHECK(int(server->clock_get_datetime("dated")["month"]) == 1);
	server->remove_clock("dated");
}

TEST_CASE("[TimeServer] add_clock rejects null, unnamed and duplicate clocks") {
	TimeServer *server = TimeServer::get_singleton();
	const int before = server->get_clocks().size();
	ERR_PRINT_OFF;
	server->add_clock(Ref<Clock>());
	server->add_clock(make_clock(StringName(), Clock::CLOCK_KIND_SESSION));
	server->add_clock(make_clock("game", Clock::CLOCK_KIND_SESSION)); // Built-in name.
	ERR_PRINT_ON;
	CHECK(server->get_clocks().size() == before);

	server->add_clock(make_clock("twice", Clock::CLOCK_KIND_SESSION, 5.0));
	ERR_PRINT_OFF;
	server->add_clock(make_clock("twice", Clock::CLOCK_KIND_SESSION, 9.0));
	ERR_PRINT_ON;
	CHECK(server->get_clocks().size() == before + 1);
	CHECK(server->clock_get_time("twice") == doctest::Approx(5.0)); // The first one stays.
	server->remove_clock("twice");
	CHECK(server->get_clocks().size() == before);
}

TEST_CASE("[TimeServer] Unknown clock names fail softly") {
	TimeServer *server = TimeServer::get_singleton();
	CHECK_FALSE(server->has_clock("nope"));
	ERR_PRINT_OFF;
	CHECK(server->clock_get_time("nope") == 0.0);
	CHECK(server->clock_get_time_scale("nope") == 1.0);
	CHECK_FALSE(server->clock_is_paused("nope"));
	CHECK(server->clock_get_progress("nope", Clock::CLOCK_UNIT_SECOND) == 0.0);
	CHECK(server->clock_format("nope") == String());
	CHECK(server->clock_get_datetime("nope").is_empty());
	CHECK(server->clock_get_datetime_at("nope", 1.0).is_empty());
	server->clock_set_time("nope", 1.0);
	server->clock_set_paused("nope", true);
	server->clock_set_time_scale("nope", 2.0);
	server->remove_clock("nope");
	const RID rid = make_timer(1.0);
	server->timer_set_clock(rid, "nope");
	ERR_PRINT_ON;
	CHECK(server->timer_get_clock(rid) == StringName("game")); // Unchanged.
	server->free_rid(rid);
}

TEST_CASE("[TimeServer] Real and play clocks reject what does not fit them") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("my_play", Clock::CLOCK_KIND_PLAY, 10.0));
	server->add_clock(make_clock("my_real", Clock::CLOCK_KIND_REAL));

	ERR_PRINT_OFF;
	server->clock_set_time_scale("my_play", 5.0);
	server->clock_set_time_scale("my_real", 5.0);
	server->clock_set_paused("my_real", true);
	server->clock_set_time("my_real", 5.0);
	ERR_PRINT_ON;
	CHECK(server->clock_get_time_scale("my_play") == 1.0);
	CHECK(server->clock_get_time_scale("my_real") == 1.0);
	CHECK_FALSE(server->clock_is_paused("my_real"));
	CHECK(server->clock_get_time("my_real") > 1.0e9); // Still Unix time.

	// A play clock can be paused and set.
	server->clock_set_paused("my_play", true);
	CHECK(server->clock_is_paused("my_play"));
	server->clock_set_time("my_play", 42.0);
	CHECK(server->clock_get_time("my_play") == doctest::Approx(42.0));
	server->remove_clock("my_play");
	server->remove_clock("my_real");
}

TEST_CASE("[TimeServer] clock_set_time_scale: negative is refused, zero freezes, built-ins are frozen") {
	TimeServer *server = TimeServer::get_singleton();
	Ref<Clock> world = make_clock("scaled", Clock::CLOCK_KIND_SIMULATION, 0.0);
	server->add_clock(world);
	ERR_PRINT_OFF;
	server->clock_set_time_scale("scaled", -2.0);
	server->clock_set_time_scale("game", 2.0);
	ERR_PRINT_ON;
	CHECK(server->clock_get_time_scale("scaled") == 1.0);
	CHECK(server->clock_get_time_scale("game") == 1.0);
	server->clock_set_time_scale("scaled", 0.0);
	step(5.0);
	CHECK(server->clock_get_time("scaled") == doctest::Approx(0.0));
	server->clock_set_time_scale("scaled", 2.0);
	step(5.0);
	CHECK(server->clock_get_time("scaled") == doctest::Approx(10.0));
	server->remove_clock("scaled");
}

TEST_CASE("[TimeServer] A removed clock slot is reused and an old timer does not leak onto the new clock") {
	TimeServer *server = TimeServer::get_singleton();
	reset_events();
	server->add_clock(make_clock("first", Clock::CLOCK_KIND_SESSION, 0.0));
	const RID rid = make_timer(3.0);
	server->timer_set_clock(rid, "first");
	server->timer_start(rid);
	ERR_PRINT_OFF; // Warns that the timer moved.
	server->remove_clock("first");
	ERR_PRINT_ON;
	CHECK(server->timer_get_clock(rid) == StringName("game"));

	server->add_clock(make_clock("second", Clock::CLOCK_KIND_SESSION, 100.0));
	CHECK(server->has_clock("second"));
	CHECK_FALSE(server->has_clock("first"));
	CHECK(server->clock_get_time("second") == doctest::Approx(100.0));
	server->clock_set_time("second", 500.0);
	CHECK_FALSE(server->timer_is_running(rid)); // Moved to game and stopped by remove_clock.
	server->free_rid(rid);
	server->remove_clock("second");
}

TEST_CASE("[TimeServer] Pause signal fires on change only") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("sig", Clock::CLOCK_KIND_SESSION));
	SIGNAL_WATCH(server, "clock_paused_changed");
	server->clock_set_paused("sig", false); // Already running.
	SIGNAL_CHECK_FALSE("clock_paused_changed");
	server->clock_set_paused("sig", true);
	Array args;
	args.push_back(StringName("sig"));
	args.push_back(true);
	Array emissions;
	emissions.push_back(args);
	SIGNAL_CHECK("clock_paused_changed", emissions);
	server->clock_set_paused("sig", true);
	SIGNAL_CHECK_FALSE("clock_paused_changed");
	SIGNAL_UNWATCH(server, "clock_paused_changed");
	server->remove_clock("sig");
}

TEST_CASE("[TimeServer] clock_get_progress: bad unit, negative time and paused clock") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("prog", Clock::CLOCK_KIND_SESSION, -30.0));
	// -30 s is second 30 of the minute before the epoch: half a minute.
	CHECK(server->clock_get_progress("prog", Clock::CLOCK_UNIT_MINUTE) == doctest::Approx(0.5));
	const double value = server->clock_get_progress("prog", Clock::CLOCK_UNIT_SECOND);
	CHECK(value >= 0.0);
	CHECK(value < 1.0);
	ERR_PRINT_OFF;
	CHECK(server->clock_get_progress("prog", Clock::ClockUnit(99)) == 0.0);
	CHECK(server->clock_get_progress("prog", Clock::ClockUnit(-1)) == 0.0);
	ERR_PRINT_ON;
	server->remove_clock("prog");
}

TEST_CASE("[TimeServer] get_clock_suggestions lists the built-ins first and each name once") {
	const String suggestions = TimeServer::get_clock_suggestions();
	const PackedStringArray parts = suggestions.split(",");
	REQUIRE(parts.size() >= 9);
	CHECK(parts[0] == "game");
	CHECK(parts[8] == "real");
	CHECK(parts.count("game") == 1);
}

TEST_CASE("[TimeServer] set_state ignores unknown clocks and malformed entries") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("saved", Clock::CLOCK_KIND_SIMULATION, 10.0));
	Dictionary entry;
	entry["time"] = 99.0;
	Dictionary clocks;
	clocks["saved"] = entry;
	clocks["ghost"] = entry; // Not in the server.
	Dictionary state;
	state["version"] = 1;
	state["clocks"] = clocks;
	ERR_PRINT_OFF;
	server->set_state(state);
	ERR_PRINT_ON;
	CHECK(server->clock_get_time("saved") == doctest::Approx(99.0));
	CHECK_FALSE(server->has_clock("ghost"));

	Dictionary bad;
	bad["version"] = 1;
	bad["clocks"] = 5;
	ERR_PRINT_OFF;
	server->set_state(bad);
	server->set_state(Dictionary());
	ERR_PRINT_ON;
	CHECK(server->clock_get_time("saved") == doctest::Approx(99.0));
	server->remove_clock("saved");
}

} // namespace TestTimeServer
