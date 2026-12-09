/**************************************************************************/
/*  test_clock_cycle.cpp                                                  */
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

TEST_FORCE_LINK(test_clock_cycle)

#include "scene/animation/animation_player.h"
#include "scene/main/clock_cycle.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"

namespace TestClockCycle {

static Ref<Clock> make_clock(const StringName &p_name, Clock::ClockKind p_kind, double p_start = 0.0) {
	Ref<Clock> clock;
	clock.instantiate();
	clock->set_clock_name(p_name);
	clock->set_kind(p_kind);
	clock->set_start_time(p_start);
	return clock;
}

static void step(double p_delta) {
	TimeServer::get_singleton()->process(p_delta, p_delta, false, false);
}

static const double HOUR = 3600.0;

static AnimationPlayer *make_player(Node *p_parent, double p_length) {
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(p_length);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("day", animation);
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->add_animation_library("", library);
	player->set_name("AnimationPlayer");
	p_parent->add_child(player);
	return player;
}

TEST_CASE("[SceneTree][ClockCycle] Moves the animation to the progress of the period") {
	TimeServer *server = TimeServer::get_singleton();
	server->add_clock(make_clock("world", Clock::CLOCK_KIND_SIMULATION, 6.0 * HOUR));
	Node *scene = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(scene);
	AnimationPlayer *player = make_player(scene, 2.0);
	ClockCycle *cycle = memnew(ClockCycle);
	cycle->set_clock("world");
	cycle->set_animation_player(NodePath("../AnimationPlayer"));
	cycle->set_animation("day");
	scene->add_child(cycle);
	CHECK(cycle->get_period() == Clock::CLOCK_UNIT_DAY);

	// Entering the tree seeks at once: 06:00 is a quarter of the day, the animation is 2 s long.
	CHECK(cycle->get_progress() == doctest::Approx(0.25));
	CHECK(player->get_current_animation_position() == doctest::Approx(0.5));

	// The node processes each frame and reads the progress.
	step(6.0 * HOUR);
	SceneTree::get_singleton()->process(0.01);
	CHECK(cycle->get_progress() == doctest::Approx(0.5));
	CHECK(player->get_current_animation_position() == doctest::Approx(1.0));

	// Another period.
	cycle->set_period(Clock::CLOCK_UNIT_HOUR);
	server->clock_set_time("world", 30.0 * 60.0); // 00:30.
	SceneTree::get_singleton()->process(0.01);
	CHECK(cycle->get_progress() == doctest::Approx(0.5).epsilon(0.001));
	CHECK(player->get_current_animation_position() == doctest::Approx(1.0).epsilon(0.001));

	// A missing clock or animation changes nothing and does not fail.
	cycle->set_animation("missing");
	SceneTree::get_singleton()->process(0.01);
	cycle->set_clock("missing");
	ERR_PRINT_OFF;
	SceneTree::get_singleton()->process(0.01);
	ERR_PRINT_ON;

	memdelete(scene);
	server->remove_clock("world");
}

TEST_CASE("[SceneTree][ClockCycle] preview_progress is editor only") {
	Node *scene = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(scene);
	AnimationPlayer *player = make_player(scene, 1.0);
	ClockCycle *cycle = memnew(ClockCycle);
	cycle->set_animation_player(NodePath("../AnimationPlayer"));
	cycle->set_animation("day");
	scene->add_child(cycle);

	// In the running game the property is hidden, stored nowhere and does not move the animation.
	List<PropertyInfo> list;
	cycle->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (info.name == "preview_progress") {
			CHECK((info.usage & PROPERTY_USAGE_STORAGE) == 0);
			CHECK((info.usage & PROPERTY_USAGE_EDITOR) == 0);
		}
	}
	cycle->set_preview_progress(0.75);
	CHECK(cycle->get_preview_progress() == doctest::Approx(0.75));
	CHECK(player->get_assigned_animation() == StringName());

	memdelete(scene);
}

} // namespace TestClockCycle
