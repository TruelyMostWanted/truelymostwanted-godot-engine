/**************************************************************************/
/*  test_trail_2d.cpp                                                     */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_trail_2d)

#include "scene/2d/trail_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestTrail2D {

// Moves the parent by `p_step` per frame and advances the trail by `p_delta` seconds.
static void move_and_step(Node2D *p_parent, Trail2D *p_trail, int p_frames, const Vector2 &p_step, double p_delta) {
	for (int i = 0; i < p_frames; i++) {
		p_parent->set_position(p_parent->get_position() + p_step);
		p_trail->advance(p_delta);
	}
}

TEST_CASE("[SceneTree][Trail2D] Defaults and class registration") {
	Trail2D *trail = memnew(Trail2D);
	CHECK(trail->is_class("Line2D"));
	CHECK(trail->is_emitting());
	CHECK(trail->get_limit_mode() == Trail2D::LIMIT_MODE_LIFETIME);
	CHECK(trail->get_lifetime() == doctest::Approx(0.5));
	CHECK(trail->get_max_length() == doctest::Approx(200.0));
	CHECK(trail->get_min_section_length() == doctest::Approx(4.0));
	CHECK_FALSE(trail->get_local_coords());
	CHECK(trail->get_point_count() == 0);
	CHECK(trail->get_current_length() == doctest::Approx(0.0));

	trail->set_lifetime(-1.0);
	CHECK(trail->get_lifetime() == doctest::Approx(0.0));
	memdelete(trail);
}

TEST_CASE("[SceneTree][Trail2D] Lifetime keeps the recent points") {
	Node2D *parent = memnew(Node2D);
	Trail2D *trail = memnew(Trail2D);
	trail->set_min_section_length(5.0);
	trail->set_lifetime(0.5);
	parent->add_child(trail);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	move_and_step(parent, trail, 10, Vector2(10, 0), 0.1);
	CHECK(trail->get_point_count() >= 2);
	// Head is the node itself: local (0, 0), older points lie behind in -x.
	CHECK(trail->get_point_position(0).is_equal_approx(Vector2()));
	CHECK(trail->get_point_position(1).x < 0.0);
	// Lifetime 0.5 s at 100 px/s: about 50 px, never the full 100 px travelled.
	CHECK(trail->get_current_length() == doctest::Approx(50.0).epsilon(0.05));

	// Standing still lets the trail run out.
	for (int i = 0; i < 10; i++) {
		trail->advance(0.1);
	}
	CHECK(trail->get_point_count() == 0);

	memdelete(parent);
}

TEST_CASE("[SceneTree][Trail2D] Max length limits the trail") {
	Node2D *parent = memnew(Node2D);
	Trail2D *trail = memnew(Trail2D);
	trail->set_limit_mode(Trail2D::LIMIT_MODE_MAX_LENGTH);
	trail->set_max_length(30.0);
	trail->set_min_section_length(5.0);
	parent->add_child(trail);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	move_and_step(parent, trail, 20, Vector2(10, 0), 0.016);
	CHECK(trail->get_current_length() == doctest::Approx(30.0));
	CHECK(trail->get_point_count() <= 5);

	// No time limit in this mode: waiting does not shorten the trail.
	for (int i = 0; i < 100; i++) {
		trail->advance(0.1);
	}
	CHECK(trail->get_current_length() == doctest::Approx(30.0));

	memdelete(parent);
}

TEST_CASE("[SceneTree][Trail2D] Min section length skips small moves") {
	Node2D *parent = memnew(Node2D);
	Trail2D *trail = memnew(Trail2D);
	trail->set_limit_mode(Trail2D::LIMIT_MODE_MAX_LENGTH);
	trail->set_max_length(1000.0);
	trail->set_min_section_length(20.0);
	parent->add_child(trail);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	move_and_step(parent, trail, 100, Vector2(1, 0), 0.016);
	// 100 px in sections of at least 20 px: head, the last committed points; far fewer than 100.
	CHECK(trail->get_point_count() <= 8);
	CHECK(trail->get_current_length() == doctest::Approx(99.0).epsilon(0.05));

	memdelete(parent);
}

TEST_CASE("[SceneTree][Trail2D] Emitting off lets the trail run out, on clears it") {
	Node2D *parent = memnew(Node2D);
	Trail2D *trail = memnew(Trail2D);
	trail->set_lifetime(1.0);
	trail->set_min_section_length(5.0);
	parent->add_child(trail);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	move_and_step(parent, trail, 5, Vector2(20, 0), 0.1);
	CHECK(trail->get_point_count() >= 2);

	trail->set_emitting(false);
	move_and_step(parent, trail, 3, Vector2(20, 0), 0.1);
	// The head no longer follows the node: point 0 is not at the node's position.
	CHECK_FALSE(trail->get_point_position(0).is_equal_approx(Vector2()));
	for (int i = 0; i < 12; i++) {
		trail->advance(0.1);
	}
	CHECK(trail->get_point_count() == 0);

	move_and_step(parent, trail, 3, Vector2(20, 0), 0.1);
	trail->set_emitting(true);
	CHECK(trail->get_point_count() == 0);
	CHECK(trail->get_current_length() == doctest::Approx(0.0));

	memdelete(parent);
}

TEST_CASE("[SceneTree][Trail2D] Global and local points") {
	Node2D *grand = memnew(Node2D);
	Node2D *parent = memnew(Node2D);
	Trail2D *global_trail = memnew(Trail2D);
	Trail2D *local_trail = memnew(Trail2D);
	global_trail->set_lifetime(10.0);
	local_trail->set_lifetime(10.0);
	local_trail->set_local_coords(true);
	grand->add_child(parent);
	parent->add_child(global_trail);
	parent->add_child(local_trail);
	SceneTree::get_singleton()->get_root()->add_child(grand);

	// The parent stays, its parent moves: only the global trail records a path.
	for (int i = 0; i < 10; i++) {
		grand->set_position(grand->get_position() + Vector2(10, 0));
		global_trail->advance(0.016);
		local_trail->advance(0.016);
	}
	CHECK(global_trail->get_current_length() == doctest::Approx(90.0).epsilon(0.05));
	CHECK(local_trail->get_current_length() == doctest::Approx(0.0));
	// Global points trail behind the node in global space, seen from the node: -x.
	CHECK(global_trail->get_point_position(global_trail->get_point_count() - 1).x < 0.0);

	local_trail->set_local_coords(false);
	CHECK(local_trail->get_point_count() == 0);

	memdelete(grand);
}

TEST_CASE("[SceneTree][Trail2D] Clear and saved properties") {
	Node2D *parent = memnew(Node2D);
	Trail2D *trail = memnew(Trail2D);
	parent->add_child(trail);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	move_and_step(parent, trail, 5, Vector2(20, 0), 0.016);
	CHECK(trail->get_point_count() >= 2);
	trail->clear();
	CHECK(trail->get_point_count() == 0);
	CHECK(trail->get_current_length() == doctest::Approx(0.0));

	// The recorded points are rebuilt every frame and not stored.
	List<PropertyInfo> properties;
	trail->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == "points" || property.name == "closed") {
			CHECK((property.usage & PROPERTY_USAGE_STORAGE) == 0);
		}
	}

	memdelete(parent);
}

} // namespace TestTrail2D
