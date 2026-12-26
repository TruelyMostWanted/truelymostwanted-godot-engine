/**************************************************************************/
/*  test_environment_transition_sky.cpp                                   */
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

TEST_FORCE_LINK(test_environment_transition_sky)

#ifndef _3D_DISABLED

#include "scene/3d/environment_blend.h"
#include "scene/3d/world_environment.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/material.h"
#include "scene/resources/sky.h"

// Without a renderer: which skies mix, and by which weight. The picture is a point of the playtest.
namespace TestEnvironmentTransitionSky {

static Ref<Environment> _make_sky_look(Sky::RadianceSize p_size = Sky::RADIANCE_SIZE_256) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(material);
	sky->set_radiance_size(p_size);
	Ref<Environment> look;
	look.instantiate();
	look->set_background(Environment::BG_SKY);
	look->set_sky(sky);
	return look;
}

static Ref<Environment> _make_color_look(const Color &p_color) {
	Ref<Environment> look;
	look.instantiate();
	look->set_background(Environment::BG_COLOR);
	look->set_bg_color(p_color);
	return look;
}

static EnvironmentTransitionTiming _seconds(float p_duration) {
	EnvironmentTransitionTiming timing;
	timing.duration = p_duration;
	return timing;
}

static void _check_mix(const EnvironmentBlend &p_blend, const String &p_when, const Ref<Environment> &p_base, const Ref<Environment> &p_over, double p_weight) {
	const EnvironmentBlend::SkyMix &mix = p_blend.get_sky_mix();
	const Ref<Sky> working_sky = p_blend.get_displayed_environment()->get_sky();
	CHECK_MESSAGE(mix.base == p_base->get_sky(), p_when, ": the sky below.");
	CHECK_MESSAGE(mix.over == p_over->get_sky(), p_when, ": the sky over it.");
	CHECK_MESSAGE(mix.weight == doctest::Approx(p_weight), p_when, ": the weight.");
	REQUIRE_MESSAGE(working_sky.is_valid(), p_when, ": a sky is shown.");
	CHECK_MESSAGE((working_sky != p_base->get_sky() && working_sky != p_over->get_sky()), p_when, ": it is no sky of the user.");
	if (p_base->get_sky().is_valid()) {
		CHECK_MESSAGE(working_sky->get_material() == p_base->get_sky()->get_material(), p_when, ": it has the material of the sky below.");
	}
}

static Color _get_shown_color(const EnvironmentBlend &p_blend) {
	const Ref<ShaderMaterial> material = p_blend.get_displayed_environment()->get_sky()->get_material();
	return material.is_valid() ? Color(material->get_shader_parameter("plain_color")) : Color(-1, -1, -1);
}

TEST_CASE("[SceneTree][EnvironmentTransition] user_files_unchanged_check") {
	const Ref<Environment> gray = _make_sky_look();
	const Ref<Environment> blue = _make_sky_look();
	const Ref<Sky> gray_sky = gray->get_sky();
	const Ref<Material> gray_material = gray_sky->get_material();
	const Ref<Material> blue_material = blue->get_sky()->get_material();

	Window *root = SceneTree::get_singleton()->get_root();
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(gray);
	root->add_child(world);
	SubViewport *second = memnew(SubViewport);
	second->set_use_own_world_3d(true);
	WorldEnvironment *second_world = memnew(WorldEnvironment);
	second_world->set_environment(gray);
	second->add_child(second_world);
	root->add_child(second);

	for (const Ref<Environment> &look : { blue, gray }) {
		world->transition_to(look);
		for (int i = 0; i < 11; i++) {
			CHECK_MESSAGE(second->find_world_3d()->get_environment() == gray, "The second world shows the gray look.");
			CHECK_MESSAGE((gray->get_sky() == gray_sky && gray_sky->get_material() == gray_material), "The gray sky is untouched.");
			SceneTree::get_singleton()->process(0.1);
		}
		CHECK_MESSAGE(root->get_world_3d()->get_environment() == look, "The look itself shows at the end.");
	}
	CHECK_MESSAGE(blue->get_sky()->get_material() == blue_material, "The blue sky is untouched.");

	memdelete(second);
	memdelete(world);
}

TEST_CASE("[SceneTree][EnvironmentTransition] change_during_change_check") {
	const Ref<Environment> gray = _make_sky_look();
	const Ref<Environment> blue = _make_sky_look(Sky::RADIANCE_SIZE_128);
	const Ref<Environment> tavern = _make_sky_look();
	EnvironmentBlend blend;

	blend.start(gray, blue, _seconds(3.0));
	_check_mix(blend, "At the start", gray, blue, 0.0);
	const Ref<Sky> working_sky = blend.get_displayed_environment()->get_sky();
	CHECK_MESSAGE(working_sky->get_process_mode() == Sky::PROCESS_MODE_INCREMENTAL, "The light follows in steps.");
	CHECK_MESSAGE(working_sky->get_radiance_size() == Sky::RADIANCE_SIZE_128, "The size is the one of the sky that comes.");
	blend.advance(1.2, blue);
	_check_mix(blend, "On the way in", gray, blue, 0.4);

	// A third sky and the way back in one frame: the third one is never seen.
	blend.start(blue, tavern, _seconds(3.0));
	blend.start(tavern, gray, _seconds(8.0));
	_check_mix(blend, "Turned around", gray, blue, 0.4);
	blend.advance(4.0, gray);
	_check_mix(blend, "Halfway back", gray, blue, 0.2);
	blend.start(gray, blue, _seconds(1.0));
	blend.advance(0.75, blue);
	_check_mix(blend, "In again", gray, blue, 0.8);

	blend.start(blue, tavern, _seconds(3.0));
	_check_mix(blend, "A third sky", blue, tavern, 0.0);
	blend.advance(2.9, tavern);
	_check_mix(blend, "Its end", blue, tavern, 2.9 / 3.0);
	CHECK_MESSAGE(blend.advance(0.2, tavern), "The change ends.");
	CHECK_MESSAGE(working_sky->get_material().is_null(), "No gray or blue is left on the working sky.");

	blend.start(tavern, gray, _seconds(3.0));
	CHECK_MESSAGE(blend.get_displayed_environment()->get_sky() == working_sky, "The next change uses the same working sky.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] set_by_hand_ends_change_check") {
	const Ref<Environment> gray = _make_sky_look();
	const Ref<Environment> blue = _make_sky_look();
	Window *root = SceneTree::get_singleton()->get_root();
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(gray);
	root->add_child(world);
	world->transition_to(blue);
	SceneTree::get_singleton()->process(0.5);
	const Ref<Sky> blue_sky = blue->get_sky();
	CHECK_MESSAGE(root->get_world_3d()->get_environment()->get_sky() != blue_sky, "The working sky shows during the change.");
	world->set_environment(blue);
	CHECK_MESSAGE(root->get_world_3d()->get_environment()->get_sky() == blue_sky, "The look set by hand shows its own sky at once.");
	memdelete(world);
}

TEST_CASE("[SceneTree][EnvironmentTransition] color_to_sky_check") {
	const Ref<Environment> gray = _make_color_look(Color(0.5, 0.5, 0.5));
	const Ref<Environment> white = _make_color_look(Color(1, 1, 1));
	const Ref<Environment> blue = _make_sky_look();
	EnvironmentBlend blend;

	gray->set_ambient_light_sky_contribution(0.2);
	blend.start(gray, blue, _seconds(3.0));
	_check_mix(blend, "Color to sky", gray, blue, 0.0);
	CHECK_MESSAGE(blend.get_displayed_environment()->get_background() == Environment::BG_SKY, "The color shows as a sky.");
	CHECK_MESSAGE(_get_shown_color(blend).is_equal_approx(Color(0.5, 0.5, 0.5)), "It starts with the color that was shown.");
	CHECK_MESSAGE(blend.get_displayed_environment()->get_ambient_light_sky_contribution() == doctest::Approx(1.0), "Its light is all of the color, as before.");

	blend.advance(0.9, blue);
	blend.start(blue, white, _seconds(2.0));
	_check_mix(blend, "Back to another color", white, blue, 0.3);
	CHECK_MESSAGE(_get_shown_color(blend).is_equal_approx(Color(0.5, 0.5, 0.5)), "The color does not jump.");
	blend.advance(1.0, white);
	CHECK_MESSAGE(_get_shown_color(blend).is_equal_approx(Color(0.75, 0.75, 0.75)), "It mixes with the color that comes.");
	blend.stop();

	blend.start(gray, white, _seconds(2.0));
	CHECK_MESSAGE(blend.get_displayed_environment()->get_sky().is_null(), "Two colors need no sky.");
	blend.stop();

	const Ref<Environment> canvas = _make_sky_look();
	canvas->set_background(Environment::BG_CANVAS);
	blend.start(blue, canvas, _seconds(2.0));
	blend.advance(0.9, canvas);
	CHECK_MESSAGE(blend.get_displayed_environment()->get_sky() == blue->get_sky(), "To a canvas the sky stays until half of the time.");
	blend.advance(0.2, canvas);
	CHECK_MESSAGE(blend.get_displayed_environment()->get_background() == Environment::BG_CANVAS, "Then the canvas shows.");
	blend.stop();

	const Ref<Environment> night = _make_sky_look();
	night->get_sky()->set_material(Ref<Material>());
	blend.start(gray, night, _seconds(3.0));
	blend.advance(0.75, night);
	CHECK_MESSAGE(blend.get_displayed_environment()->get_background() == Environment::BG_COLOR, "A color shows between a color and a sky with no material.");
	CHECK_MESSAGE(blend.get_displayed_environment()->get_bg_color().is_equal_approx(Color(0.375, 0.375, 0.375)), "It mixes to black.");
	blend.stop();

	const Ref<Environment> flat = _make_sky_look();
	flat->set_background(Environment::BG_COLOR);
	flat->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	const Ref<Environment> cleared = _make_sky_look();
	cleared->set_background(Environment::BG_CLEAR_COLOR);
	cleared->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	blend.start(flat, cleared, _seconds(3.0));
	blend.advance(0.75, cleared);
	_check_mix(blend, "The light of two skies behind Color and Clear Color", flat, cleared, 0.25);
}

TEST_CASE("[SceneTree][EnvironmentTransition] change_frame_cost_check") {
	const Ref<Environment> gray = _make_sky_look();
	const Ref<Environment> foggy = _make_sky_look();
	foggy->set_sky(gray->get_sky());
	EnvironmentBlend blend;
	blend.start(gray, foggy, _seconds(3.0));
	blend.advance(1.0, foggy);
	CHECK_MESSAGE(blend.get_displayed_environment()->get_sky() == gray->get_sky(), "One sky in both looks is shown as it is.");
	CHECK_FALSE_MESSAGE(blend.get_sky_mix().is_shown, "Nothing is mixed.");
}

} // namespace TestEnvironmentTransitionSky

#endif // _3D_DISABLED
