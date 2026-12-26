/**************************************************************************/
/*  test_environment_transition.cpp                                       */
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

TEST_FORCE_LINK(test_environment_transition)

#ifndef _3D_DISABLED

#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/environment_transition.h"
#include "scene/resources/gradient_texture.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_tools.h"

namespace TestEnvironmentTransition {

#define CHECK_NEAR(m_what, m_value, m_expected) \
	CHECK_MESSAGE(Math::abs(double(m_value) - double(m_expected)) < 0.0001, (m_what), ": ", double(m_value), ", expected ", double(m_expected))

static LocalVector<Environment *> finished; // The look of every signal.
static WorldEnvironment *next_world = nullptr; // The function that hears the signal starts one change to `next_look`.
static Ref<Environment> next_look;
static Ref<EnvironmentTransition> next_transition;

static void _on_finished(Environment *p_environment) {
	finished.push_back(p_environment);
	if (next_world) {
		WorldEnvironment *world = next_world;
		next_world = nullptr;
		world->transition_to(next_look, next_transition);
	}
}

static Ref<EnvironmentTransition> _make_transition(float p_duration, Tween::TransitionType p_curve = Tween::TRANS_LINEAR, Tween::EaseType p_ease = Tween::EASE_IN_OUT) {
	Ref<EnvironmentTransition> transition;
	transition.instantiate();
	transition->set_duration(p_duration);
	transition->set_curve(p_curve);
	transition->set_ease(p_ease);
	return transition;
}

static Ref<Environment> _make_look(float p_fog_density, float p_light_energy) {
	Ref<Environment> look;
	look.instantiate();
	look->set_fog_enabled(true);
	look->set_fog_density(p_fog_density);
	look->set_ambient_light_energy(p_light_energy);
	return look;
}

// The field outside and the city, with a node that shows the field. The time moves only by step().
struct Place {
	Ref<Environment> field = _make_look(0.08, 0.2);
	Ref<Environment> city = _make_look(0.01, 1.0);
	Ref<EnvironmentTransition> in_3s = _make_transition(3.0);
	Ref<EnvironmentTransition> out_8s = _make_transition(8.0);
	WorldEnvironment *world = memnew(WorldEnvironment);

	Place(bool p_has_look = true) {
		finished.clear();
		next_world = nullptr;
		if (p_has_look) {
			world->set_environment(field);
		}
		world->connect("transition_finished", callable_mp_static(&_on_finished));
		SceneTree::get_singleton()->get_root()->add_child(world);
	}

	~Place() {
		memdelete(world);
		next_look.unref();
		next_transition.unref();
	}

	void step(double p_seconds) { SceneTree::get_singleton()->process(p_seconds); }
	Ref<Environment> shown() const { return world->get_displayed_environment(); }
	float fog() const { return shown()->get_fog_density(); }
	Ref<Environment> shown_by_world() const { return SceneTree::get_singleton()->get_root()->get_world_3d()->get_environment(); }
};

TEST_CASE("[SceneTree][EnvironmentTransition] enter_starts_change_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	CHECK_MESSAGE(place.world->get_environment() == place.city, "The target counts from the call on.");
	CHECK_MESSAGE(place.shown_by_world() == place.shown(), "The world shows the copy.");
	CHECK_NEAR("Fog at the start", place.fog(), 0.08);

	place.step(2.96);
	CHECK_MESSAGE(place.world->is_transitioning(), "The way in still runs just before 3 s.");
	place.step(0.05);
	CHECK_MESSAGE(place.shown_by_world() == place.city, "The city itself shows after 3 s.");
	CHECK_NEAR("Light energy in the city", place.shown()->get_ambient_light_energy(), 1.0);

	place.world->transition_to(place.field, place.out_8s);
	place.step(7.96);
	CHECK_MESSAGE(place.world->is_transitioning(), "The way out still runs just before 8 s.");
	place.step(0.05);
	CHECK_MESSAGE(place.shown_by_world() == place.field, "The field itself shows after 8 s.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] halfway_value_check") {
	Place place;
	place.field->set_sky_rotation(Vector3(0, Math::deg_to_rad(350.0), 0));
	place.city->set_sky_rotation(Vector3(0, Math::deg_to_rad(10.0), 0));
	place.field->set_ssr_max_steps(32);
	place.city->set_ssr_max_steps(64);
	place.field->set_fog_light_color(Color(0, 0, 0));
	place.city->set_fog_light_color(Color(1, 0.5, 0));
	place.field->set_background(Environment::BG_COLOR);
	place.field->set_bg_color(Color(0.5, 0.5, 0.5));
	place.city->set_background(Environment::BG_CLEAR_COLOR);
	const Color clear_color = RS::get_singleton()->get_default_clear_color();
	RS::get_singleton()->set_default_clear_color(Color(0.3, 0.3, 0.3));

	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	CHECK_NEAR("Fog density", place.fog(), 0.045);
	CHECK_NEAR("Light energy", place.shown()->get_ambient_light_energy(), 0.6);
	CHECK_NEAR("Sky rotation", place.shown()->get_sky_rotation().y, 0.0);
	CHECK_NEAR("Reflection steps", place.shown()->get_ssr_max_steps(), 48);
	CHECK_NEAR("Fog color, red", place.shown()->get_fog_light_color().r, 0.5);
	CHECK_NEAR("Fog color, green", place.shown()->get_fog_light_color().g, 0.25);
	CHECK_MESSAGE(place.shown()->get_background() == Environment::BG_COLOR, "A color shows between Color and Clear Color.");
	CHECK_NEAR("Color to Clear Color", place.shown()->get_bg_color().r, 0.4);

	RS::get_singleton()->set_default_clear_color(clear_color);

	// A 0 is the value of the camera. With no camera there is nothing to mix with.
	place.city->set_sky_custom_fov(70.0);
	place.field->set_fog_mode(Environment::FOG_MODE_DEPTH);
	place.city->set_fog_mode(Environment::FOG_MODE_DEPTH);
	place.field->set_fog_depth_end(0.0);
	place.city->set_fog_depth_end(100.0);
	Camera3D *camera = memnew(Camera3D);
	camera->set_perspective(75.0, 0.05, 4000.0);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->make_current();
	for (const bool has_camera : { true, false }) {
		if (!has_camera) {
			memdelete(camera);
		}
		place.world->set_environment(place.field);
		place.world->transition_to(place.city, place.in_3s);
		place.step(0.1);
		CHECK_NEAR("Field of view of the sky at 0.1 s", place.shown()->get_sky_custom_fov(), has_camera ? 75.0 - 5.0 * 0.1 / 3.0 : 0.0);
		CHECK_MESSAGE(place.shown()->get_fog_depth_end() == doctest::Approx(has_camera ? 3870.0 : 0.0), "Fog end at 0.1 s.");
		place.step(1.5);
		CHECK_NEAR("Field of view of the sky at 1.6 s", place.shown()->get_sky_custom_fov(), has_camera ? 75.0 - 5.0 * 1.6 / 3.0 : 70.0);
		CHECK_MESSAGE(place.shown()->get_fog_depth_end() == doctest::Approx(has_camera ? 1920.0 : 100.0), "Fog end at 1.6 s.");
	}
}

TEST_CASE("[SceneTree][EnvironmentTransition] curve_shapes_change_check") {
	Place place;
	place.city->set_tonemapper(Environment::TONE_MAPPER_ACES);
	place.world->transition_to(place.city, _make_transition(3.0, Tween::TRANS_QUAD, Tween::EASE_IN));
	place.step(1.4);
	CHECK_MESSAGE(place.shown()->get_tonemapper() == Environment::TONE_MAPPER_LINEAR, "The tonemapper waits for half of the time.");
	place.step(0.1);
	CHECK_NEAR("Fog density with Quad and In", place.fog(), 0.0625);
	CHECK_MESSAGE(place.shown()->get_tonemapper() == Environment::TONE_MAPPER_ACES, "The tonemapper switches at half of the time, not of the weight.");

	const Tween::TransitionType curves[] = { Tween::TRANS_ELASTIC, Tween::TRANS_BACK, Tween::TRANS_SPRING };
	for (const Tween::TransitionType curve : curves) {
		place.world->set_environment(place.field);
		place.world->transition_to(place.city, _make_transition(3.0, curve));
		float lowest = 1.0;
		float highest = 0.0;
		for (int i = 0; i < 29; i++) {
			place.step(0.1);
			lowest = MIN(lowest, place.fog());
			highest = MAX(highest, place.fog());
		}
		CHECK_MESSAGE((lowest > 0.00999 && highest < 0.08001), "Curve ", int(curve), " stays between the looks: ", lowest, " to ", highest);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransition] switch_values_check") {
	Place place;
	place.city->set_tonemapper(Environment::TONE_MAPPER_FILMIC);
	place.city->set_ssr_enabled(true);
	place.field->set_sdfgi_min_cell_size(0.2);
	place.city->set_sdfgi_min_cell_size(0.4);
	place.city->set_canvas_max_layer(4);
	place.field->set_camera_feed_id(1);
	place.city->set_camera_feed_id(3);
	place.city->set_sdfgi_enabled(true);
	place.field->set_sdfgi_energy(1.0);
	place.city->set_sdfgi_energy(3.0);

	const char *names[] = { "tonemap_mode", "ssr_enabled", "sdfgi_min_cell_size", "background_canvas_max_layer", "background_camera_feed_id" };
	place.world->transition_to(place.city, place.in_3s);
	double now = 0.0;
	for (const double second : { 0.0, 1.4, 1.6, 2.9 }) {
		place.step(second - now);
		now = second;
		const Ref<Environment> expected = second < 1.5 ? place.field : place.city;
		for (const char *name : names) {
			CHECK_MESSAGE(place.shown()->get(name) == expected->get(name), name, " at ", second, " s.");
		}
		CHECK_NEAR("Energy of the SDFGI that comes", place.shown()->get_sdfgi_energy(), 3.0);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransition] effect_fades_out_check") {
	Place place;
	place.city->set_fog_enabled(false);
	place.field->set_fog_mode(Environment::FOG_MODE_DEPTH);
	place.field->set_fog_density(0.08);
	place.field->set_fog_height_density(0.4);
	place.field->set_fog_sky_affect(1.0);
	place.field->set_glow_enabled(true);
	place.city->set_glow_enabled(true);
	Ref<GradientTexture1D> map;
	map.instantiate();
	place.city->set_glow_map(map);
	place.city->set_glow_map_strength(0.8);
	place.city->set_ssao_enabled(true);
	place.city->set_ssao_intensity(2.0);

	place.world->transition_to(place.city, place.in_3s);
	CHECK_MESSAGE(place.shown()->is_ssao_enabled(), "An effect that comes is on at once.");
	CHECK_NEAR("Its strength at the start", place.shown()->get_ssao_intensity(), 0.0);
	CHECK_MESSAGE(place.shown()->get_glow_map() == map, "A glow map that comes is set at once.");
	CHECK_NEAR("Its strength at the start", place.shown()->get_glow_map_strength(), 0.0);
	place.step(2.7);
	CHECK_MESSAGE(place.shown()->is_fog_enabled(), "The fog that goes is still on.");
	CHECK_MESSAGE(place.shown()->get_fog_mode() == Environment::FOG_MODE_DEPTH, "It keeps the mode of its look.");
	CHECK_NEAR("Fog density", place.fog(), 0.008);
	CHECK_NEAR("Height fog density", place.shown()->get_fog_height_density(), 0.04);
	CHECK_NEAR("Fog on the sky", place.shown()->get_fog_sky_affect(), 0.1);
	place.step(0.4);
	CHECK_MESSAGE(!place.shown()->is_fog_enabled(), "The fog is off at the end.");

	place.world->transition_to(place.field, place.out_8s);
	CHECK_MESSAGE(place.shown()->is_fog_enabled(), "The fog that comes is on at once.");
	CHECK_NEAR("Fog density at the start", place.fog(), 0.0);
	place.step(6.0);
	CHECK_MESSAGE(place.shown()->get_glow_map() == map, "A glow map that goes stays while its strength falls.");
	CHECK_NEAR("Strength of the map that goes", place.shown()->get_glow_map_strength(), 0.2);

	// Glow in the mode Replace would be a black screen at strength 0.
	place.world->set_environment(place.city);
	place.field->set_glow_enabled(false);
	place.city->set_glow_blend_mode(Environment::GLOW_BLEND_MODE_REPLACE);
	place.world->transition_to(place.field, place.in_3s);
	place.step(1.4);
	CHECK_MESSAGE(place.shown()->is_glow_enabled(), "Glow with Replace is on before the half.");
	CHECK_NEAR("Its intensity", place.shown()->get_glow_intensity(), place.city->get_glow_intensity());
	place.step(0.2);
	CHECK_MESSAGE(!place.shown()->is_glow_enabled(), "Glow with Replace is off after the half.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] user_files_unchanged_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	place.step(2.0);
	place.world->transition_to(place.field, place.out_8s);
	place.step(4.0);
	place.step(5.0);
	CHECK_NEAR("Fog density of the field file", place.field->get_fog_density(), 0.08);
	CHECK_NEAR("Fog density of the city file", place.city->get_fog_density(), 0.01);
	CHECK_NEAR("Light energy of the field file", place.field->get_ambient_light_energy(), 0.2);
	CHECK_NEAR("Light energy of the city file", place.city->get_ambient_light_energy(), 1.0);
}

TEST_CASE("[SceneTree][EnvironmentTransition] change_during_change_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	place.world->transition_to(place.field, place.out_8s);
	CHECK_NEAR("Fog at the start of the way back", place.fog(), 0.045);
	place.step(4.0);
	CHECK_NEAR("Fog halfway back", place.fog(), 0.0625);
	place.step(4.0);
	CHECK_MESSAGE(place.shown_by_world() == place.field, "The way back ends after its own 8 s.");

	for (int i = 0; i < 10; i++) {
		const float before = place.fog();
		place.world->transition_to(i % 2 == 0 ? place.city : place.field, i % 2 == 0 ? place.in_3s : place.out_8s);
		CHECK_NEAR("Fog at crossing " + itos(i), place.fog(), before);
		place.step(0.1);
	}
	place.step(8.0);
	CHECK_MESSAGE(place.shown_by_world() == place.field, "The last of 10 crossings wins.");

	// Two calls in one frame: the first is never seen, not even by the fog mode of its look.
	place.field->set_fog_enabled(false);
	place.city->set_fog_mode(Environment::FOG_MODE_DEPTH);
	const Ref<Environment> forest = _make_look(0.05, 0.5);
	place.world->transition_to(place.city, place.in_3s);
	place.world->transition_to(forest, place.in_3s);
	CHECK_MESSAGE(place.shown()->get_fog_mode() == Environment::FOG_MODE_EXPONENTIAL, "The second call starts at the look of the first.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] zero_duration_check") {
	Place place;
	place.world->transition_to(place.city, _make_transition(0.0));
	CHECK_MESSAGE(place.shown_by_world() == place.city, "A cut shows at once.");
	CHECK_FALSE_MESSAGE(place.world->is_transitioning(), "A cut is no running change.");

	place.world->transition_to(place.field);
	place.step(0.5);
	CHECK_NEAR("Fog halfway with no transition", place.fog(), 0.045);
	place.step(0.5);
	CHECK_MESSAGE(place.shown_by_world() == place.field, "No transition takes 1 s.");

	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	ERR_PRINT_OFF;
	for (const float duration : { -1.0f, float(Math::NaN) }) {
		ErrorDetector errors;
		place.in_3s->set_duration(duration);
		CHECK_MESSAGE(errors.has_error, "Duration ", duration, " gives an error.");
		CHECK_NEAR("The duration after it", place.in_3s->get_duration(), 3.0);
	}
	{
		ErrorDetector errors;
		place.world->transition_to(Ref<Environment>(), place.in_3s);
		CHECK_MESSAGE(errors.has_error, "No environment gives an error.");
	}
	{
		WorldEnvironment *outside = memnew(WorldEnvironment);
		ErrorDetector errors;
		outside->transition_to(place.city, place.in_3s);
		CHECK_MESSAGE(errors.has_error, "A node outside the tree gives an error.");
		CHECK_MESSAGE(outside->get_environment().is_null(), "It changes nothing.");
		memdelete(outside);
	}
	ERR_PRINT_ON;
	place.step(1.5);
	CHECK_MESSAGE(place.shown_by_world() == place.city, "The running change went on.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] same_environment_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	place.world->transition_to(place.city, place.out_8s);
	CHECK_NEAR("Fog after the second call", place.fog(), 0.045);
	place.step(1.5);
	CHECK_MESSAGE(place.shown_by_world() == place.city, "The look that is coming still arrives at 3 s.");
	place.world->transition_to(place.city, place.in_3s);
	CHECK_FALSE_MESSAGE(place.world->is_transitioning(), "The look that is shown starts nothing.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] area_removed_check") {
	Place place;
	{
		const Ref<EnvironmentTransition> gone = _make_transition(3.0);
		place.world->transition_to(place.city, gone);
	}
	place.step(1.5);
	CHECK_NEAR("Fog when the caller and its transition are gone", place.fog(), 0.045);

	// A scene change: the old node leaves, the new one brings its own look.
	Window *root = SceneTree::get_singleton()->get_root();
	root->remove_child(place.world);
	const Ref<Environment> forest = _make_look(0.05, 0.5);
	WorldEnvironment *next_scene = memnew(WorldEnvironment);
	next_scene->set_environment(forest);
	root->add_child(next_scene);
	CHECK_MESSAGE(place.shown_by_world() == forest, "The new scene shows its own look at once.");
	place.step(1.5);
	CHECK_MESSAGE(place.shown_by_world() == forest, "No value of the old change comes later.");
	memdelete(next_scene);
}

TEST_CASE("[SceneTree][EnvironmentTransition] pause_holds_change_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	SceneTree::get_singleton()->set_pause(true);
	place.step(5.0);
	CHECK_NEAR("Fog in the pause", place.fog(), 0.045);
	CHECK_MESSAGE(place.world->is_transitioning(), "The change still counts as running.");
	SceneTree::get_singleton()->set_pause(false);
	place.step(0.75);
	CHECK_NEAR("Fog after the pause", place.fog(), 0.0275);
}

TEST_CASE("[SceneTree][EnvironmentTransition] no_active_environment_check") {
	const Ref<World3D> world_3d = SceneTree::get_singleton()->get_root()->get_world_3d();
	const Ref<Environment> fallback = world_3d->get_fallback_environment();
	for (const bool has_default : { false, true }) {
		Place place(false);
		world_3d->set_fallback_environment(has_default ? place.field : Ref<Environment>());
		ErrorDetector errors;
		place.world->transition_to(place.city, place.in_3s);
		CHECK_MESSAGE(place.shown_by_world() == place.shown(), "The world shows the copy, project default: ", has_default);
		if (has_default) {
			CHECK_NEAR("Fog at the start", place.fog(), 0.08);
		}
		place.step(3.0);
		CHECK_MESSAGE(place.shown_by_world() == place.city, "The city arrives after 3 s, project default: ", has_default);
		CHECK_FALSE_MESSAGE(errors.has_error, "No error, project default: ", has_default);
	}
	world_3d->set_fallback_environment(fallback);
}

TEST_CASE("[SceneTree][EnvironmentTransition] set_by_hand_ends_change_check") {
	Place place;
	const Ref<Environment> forest = _make_look(0.05, 0.5);
	for (const Ref<Environment> &look : { forest, place.city }) {
		const String name = look == forest ? "forest" : "city";
		place.world->set_environment(place.field);
		place.world->transition_to(place.city, place.in_3s);
		place.step(1.5);
		place.world->set_environment(look);
		CHECK_MESSAGE(place.shown_by_world() == look, "Shows in the same frame: ", name);
		CHECK_FALSE_MESSAGE(place.world->is_transitioning(), "Ends the change: ", name);
		place.step(1.0);
		CHECK_MESSAGE(place.shown_by_world() == look, "Still shows later: ", name);
	}
}

TEST_CASE("[SceneTree][EnvironmentTransition] transition_edited_midway_check") {
	Place place;
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.5);
	place.in_3s->set_duration(10.0);
	place.city->set_fog_density(0.02);
	place.field->set_fog_density(0.5);
	place.step(0.0);
	CHECK_NEAR("Fog after the edit of both looks", place.fog(), 0.05);
	place.step(1.5);
	CHECK_MESSAGE(place.shown_by_world() == place.city, "This change still takes 3 s.");
	place.world->transition_to(place.field, place.in_3s);
	place.step(9.9);
	CHECK_MESSAGE(place.world->is_transitioning(), "The next one takes 10 s.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] change_end_signal_check") {
	Place place;
	const Ref<Environment> forest = _make_look(0.05, 0.5);

	place.world->transition_to(place.city, place.in_3s);
	place.world->transition_to(place.city, place.in_3s);
	place.step(2.9);
	CHECK_MESSAGE(finished.is_empty(), "No signal before the end.");
	place.step(0.2);
	REQUIRE_MESSAGE(finished.size() == 1, "One signal at the end.");
	CHECK_MESSAGE(finished[0] == place.city.ptr(), "It brings the city.");

	finished.clear();
	place.world->transition_to(place.field, _make_transition(0.0));
	CHECK_MESSAGE(finished.is_empty(), "A cut sends nothing inside the call.");
	place.step(0.1);
	place.step(0.1);
	CHECK_MESSAGE(finished.size() == 1, "A cut sends once, one frame later.");

	finished.clear();
	place.world->transition_to(place.city, place.in_3s);
	place.step(1.0);
	place.world->transition_to(place.field, place.in_3s);
	place.step(1.0);
	CHECK_MESSAGE(finished.is_empty(), "A change taken over sends nothing.");
	place.world->set_environment(forest);
	REQUIRE_MESSAGE(finished.size() == 1, "A look set by hand sends inside the setter.");
	CHECK_MESSAGE(finished[0] == forest.ptr(), "It brings the look that was set.");

	finished.clear();
	next_world = place.world;
	next_look = place.field;
	next_transition = place.out_8s;
	place.world->transition_to(place.city, place.in_3s);
	place.step(3.0);
	CHECK_MESSAGE(finished.size() == 1, "The next change sends nothing at its start.");
	CHECK_MESSAGE(place.world->is_transitioning(), "A change started from the signal runs.");
	place.step(4.0);
	CHECK_NEAR("Fog halfway through it", place.fog(), 0.045);
	place.step(4.0);
	REQUIRE_MESSAGE(finished.size() == 2, "It sends its own signal after 8 s.");
	CHECK_MESSAGE(finished[1] == place.field.ptr(), "It brings the field.");
}

TEST_CASE("[SceneTree][EnvironmentTransition] canvas_glow_change_check") {
	Place place;
	place.field->set_background(Environment::BG_CANVAS);
	place.city->set_background(Environment::BG_CANVAS);
	place.city->set_glow_enabled(true);
	place.city->set_glow_intensity(0.8);
	place.city->set_adjustment_enabled(true);
	place.city->set_adjustment_brightness(1.4);
	place.world->transition_to(place.city, place.in_3s);
	CHECK_NEAR("Brightness at the start", place.shown()->get_adjustment_brightness(), 1.0);
	place.step(1.5);
	CHECK_MESSAGE(place.shown()->get_background() == Environment::BG_CANVAS, "The background stays Canvas.");
	CHECK_NEAR("Glow intensity halfway", place.shown()->get_glow_intensity(), 0.4);
	CHECK_NEAR("Brightness halfway", place.shown()->get_adjustment_brightness(), 1.2);
}

TEST_CASE("[SceneTree][EnvironmentTransition] change_frame_cost_check") {
	Place place;
	CHECK_FALSE_MESSAGE(place.world->is_processing_internal(), "A node that never changed runs no code per frame.");
	place.world->transition_to(place.city, place.in_3s);
	CHECK_MESSAGE(place.world->is_processing_internal(), "A change runs per frame.");
	place.step(3.0);
	CHECK_FALSE_MESSAGE(place.world->is_processing_internal(), "Nothing runs after its end.");
	place.world->transition_to(place.field, _make_transition(0.0));
	place.step(0.1);
	CHECK_FALSE_MESSAGE(place.world->is_processing_internal(), "Nothing runs after a cut.");
}

} // namespace TestEnvironmentTransition

#endif // _3D_DISABLED
