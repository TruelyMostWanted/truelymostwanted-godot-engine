/**************************************************************************/
/*  test_light_beam_2d.cpp                                                */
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

TEST_FORCE_LINK(test_light_beam_2d)

#include "scene/2d/light_2d.h"
#include "scene/2d/light_beam_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/gradient_texture.h"

namespace TestLightBeam2D {

TEST_CASE("[SceneTree][LightBeam2D] A shader only gets numbers inside their limits, the node keeps what was typed") {
	LightBeam2D *beam = memnew(LightBeam2D);
	beam->set_angle(200.0);
	beam->set_length_falloff(-3.0);
	beam->set_dust_scale(0.0);
	beam->set_start_width(NAN);
	beam->set_dust_velocity(Vector2(INFINITY, 0));

	CHECK(beam->get_angle() == 200.0f);
	CHECK(float(beam->get_uniform("angle")) == 75.0f);
	CHECK(float(beam->get_uniform("length_falloff")) == 0.0f);
	CHECK(float(beam->get_uniform("dust_scale")) == 1.0f);
	CHECK(float(beam->get_uniform("start_width")) == 0.0f);
	CHECK(Vector2(beam->get_uniform("dust_velocity")) == Vector2());

	beam->set_length(INFINITY);
	CHECK_FALSE(beam->is_drawn());
	memdelete(beam);
}

TEST_CASE("[SceneTree][LightBeam2D] The beam lets go of a lamp it leaves") {
	Ref<GradientTexture2D> texture;
	texture.instantiate();
	texture->set_width(100);
	texture->set_height(60);
	PointLight2D *lamp = memnew(PointLight2D);
	lamp->set_texture(texture);
	LightBeam2D *beam = memnew(LightBeam2D);
	lamp->add_child(beam);
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(lamp);
	CHECK(beam->get_beam_rect() == Rect2(-50, -30, 100, 60));

	lamp->remove_child(beam);
	root->add_child(beam);
	memdelete(lamp);
	texture->set_width(200); // Tells the lamp, if it still listened.
	CHECK(beam->get_beam_rect() == Rect2(0, -10, 300, 20));
	memdelete(beam);
}

} // namespace TestLightBeam2D
