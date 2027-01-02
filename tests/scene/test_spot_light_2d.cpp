/**************************************************************************/
/*  test_spot_light_2d.cpp                                                */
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

TEST_FORCE_LINK(test_spot_light_2d)

#include "scene/2d/light_beam_2d.h"
#include "scene/2d/spot_light_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestSpotLight2D {

TEST_CASE("[SceneTree][SpotLight2D] The beam gets the cone inside its limits, the lamp keeps what was typed") {
	SpotLight2D *lamp = memnew(SpotLight2D);
	LightBeam2D *beam = memnew(LightBeam2D);
	lamp->add_child(beam);
	SceneTree::get_singleton()->get_root()->add_child(lamp);

	lamp->set_spot_range(100.0);
	lamp->set_spot_angle(200.0);
	const Rect2 widest = beam->get_beam_rect();
	lamp->set_spot_angle(75.0);
	CHECK(beam->get_beam_rect() == widest);
	lamp->set_spot_angle(45.0);
	CHECK(beam->get_beam_rect().is_equal_approx(Rect2(0, -100, 100, 200)));
	CHECK(beam->is_drawn());

	lamp->set_spot_range(NAN);
	CHECK_FALSE(beam->is_drawn());
	lamp->set_spot_attenuation(-5.0);
	lamp->set_spot_angle_attenuation(INFINITY);
	CHECK(lamp->get_drawn_attenuation() == Vector2());
	CHECK(lamp->get_spot_attenuation() == -5.0f);
	memdelete(lamp);
}

} // namespace TestSpotLight2D
