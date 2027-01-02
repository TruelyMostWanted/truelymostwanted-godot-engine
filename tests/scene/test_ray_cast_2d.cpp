/**************************************************************************/
/*  test_ray_cast_2d.cpp                                                  */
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

TEST_FORCE_LINK(test_ray_cast_2d)

#ifndef PHYSICS_2D_DISABLED

#include "scene/2d/physics/ray_cast_2d.h"
#include "scene/resources/packed_scene.h"

namespace TestRayCast2D {

static Ref<PackedScene> pack(RayCast2D *p_node) {
	Ref<PackedScene> scene;
	scene.instantiate();
	CHECK(scene->pack(p_node) == OK);
	return scene;
}

static PackedStringArray get_saved_names(const Ref<PackedScene> &p_scene) {
	PackedStringArray names;
	const Ref<SceneState> state = p_scene->get_state();
	for (int i = 0; i < state->get_node_property_count(0); i++) {
		names.push_back(state->get_node_property_name(0, i));
	}
	return names;
}

TEST_CASE("[SceneTree][RayCast2D] one_ray_is_saved_as_before") {
	RayCast2D *node = memnew(RayCast2D);
	CHECK(get_saved_names(pack(node)).is_empty());

	node->set_target_position(Vector2(0, 6));
	const PackedStringArray expected = { "target_position" };
	CHECK(get_saved_names(pack(node)) == expected);
	memdelete(node);
}

TEST_CASE("[SceneTree][RayCast2D] several_rays_are_saved_and_loaded") {
	RayCast2D *node = memnew(RayCast2D);
	node->set_match_mode(RayCast2D::MATCH_ALL);
	node->set_cast_ray_start_position(0, Vector2(1, 2));
	node->set_target_position(Vector2(0, 6));
	node->add_cast_ray(Vector2(-16, 0), Vector2(-16, 6));
	node->add_cast_ray(Vector2(), Vector2(0, 50)); // The values of a new row.

	const Ref<PackedScene> scene = pack(node);
	memdelete(node);
	RayCast2D *loaded = Object::cast_to<RayCast2D>(scene->instantiate());
	REQUIRE(loaded);
	CHECK(loaded->get_match_mode() == RayCast2D::MATCH_ALL);
	REQUIRE(loaded->get_cast_ray_count() == 3);
	CHECK(loaded->get_cast_ray_start_position(0) == Vector2(1, 2));
	CHECK(loaded->get_target_position() == Vector2(0, 6));
	CHECK(loaded->get_cast_ray_start_position(1) == Vector2(-16, 0));
	CHECK(loaded->get_cast_ray_target_position(1) == Vector2(-16, 6));
	CHECK(loaded->get_cast_ray_start_position(2) == Vector2());
	CHECK(loaded->get_cast_ray_target_position(2) == Vector2(0, 50));
	memdelete(loaded);
}

} // namespace TestRayCast2D

#endif // PHYSICS_2D_DISABLED
