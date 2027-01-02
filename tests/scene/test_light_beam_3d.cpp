/**************************************************************************/
/*  test_light_beam_3d.cpp                                                */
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

TEST_FORCE_LINK(test_light_beam_3d)

#ifndef _3D_DISABLED

#include "core/object/message_queue.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/light_beam_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/curve.h"
#include "servers/rendering/rendering_server.h"

namespace TestLightBeam3D {

// A lamp in the tree with one beam below it.
struct BeamScene {
	SpotLight3D *light = nullptr;
	LightBeam3D *beam = nullptr;

	BeamScene() {
		light = memnew(SpotLight3D);
		light->set_param(Light3D::PARAM_RANGE, 12.0);
		light->set_param(Light3D::PARAM_SPOT_ANGLE, 20.0);
		beam = memnew(LightBeam3D);
		light->add_child(beam);
		SceneTree::get_singleton()->get_root()->add_child(light);
		draw();
	}

	void draw() const {
		MessageQueue::get_singleton()->flush();
	}

	~BeamScene() {
		memdelete(light);
	}
};

TEST_CASE("[SceneTree][LightBeam3D] Numbers outside their range are limited only while drawing") {
	BeamScene scene;
	LightBeam3D *beam = scene.beam;

	beam->set_length(30.0);
	CHECK(beam->get_length() == doctest::Approx(30.0));
	CHECK(float(beam->get_uniform("length")) == doctest::Approx(12.0));
	scene.light->set_param(Light3D::PARAM_RANGE, 40.0);
	CHECK(float(beam->get_uniform("length")) == doctest::Approx(30.0));

	beam->set_dust_amount(3.0);
	beam->set_dust_scale(0.0);
	beam->set_radial_falloff(-1.0);
	beam->set_length_falloff(20.0);
	beam->set_start_radius(-2.0);
	beam->set_wall_fade_distance(Math::NaN);
	scene.draw();
	CHECK(beam->get_dust_amount() == doctest::Approx(3.0));
	CHECK(beam->get_length_falloff() == doctest::Approx(20.0));
	CHECK(float(beam->get_uniform("dust_amount")) == doctest::Approx(1.0));
	CHECK(float(beam->get_uniform("dust_scale")) == doctest::Approx(0.01));
	CHECK(float(beam->get_uniform("radial_falloff")) == doctest::Approx(0.0));
	CHECK(float(beam->get_uniform("length_falloff")) == doctest::Approx(8.0));
	CHECK(float(beam->get_uniform("start_radius")) == doctest::Approx(0.0));
	CHECK(float(beam->get_uniform("wall_fade_distance")) == doctest::Approx(0.0));
}

TEST_CASE("[SceneTree][LightBeam3D] An unknown quality is an error and changes nothing") {
	LightBeam3D *beam = memnew(LightBeam3D);
	beam->set_quality(LightBeam3D::PATTERN_QUALITY_HIGH);
	ERR_PRINT_OFF;
	beam->set("quality", 7);
	beam->set("quality", -1);
	ERR_PRINT_ON;
	CHECK(beam->get_quality() == LightBeam3D::PATTERN_QUALITY_HIGH);
	memdelete(beam);
}

TEST_CASE("[SceneTree][LightBeam3D] Only a shining spotlight directly above makes a beam") {
	BeamScene scene;
	LightBeam3D *beam = scene.beam;
	CHECK(beam->is_drawn());
	CHECK(beam->get_base().is_valid());
	CHECK(beam->get_configuration_warnings().is_empty());

	// Without a warning.
	scene.light->set_negative(true);
	CHECK_FALSE(beam->is_drawn());
	scene.draw();
	CHECK_FALSE(beam->get_base().is_valid());
	scene.light->set_negative(false);
	scene.light->set_param(Light3D::PARAM_ENERGY, 0.0);
	CHECK_FALSE(beam->is_drawn());
	scene.light->set_param(Light3D::PARAM_ENERGY, 1.0);
	scene.light->set_editor_only(true);
	CHECK_FALSE(beam->is_drawn());
	scene.light->set_editor_only(false);
	beam->set_density(0.0);
	CHECK_FALSE(beam->is_drawn());
	CHECK(beam->get_configuration_warnings().is_empty());
	beam->set_density(0.3);
	CHECK(beam->is_drawn());

	scene.light->set_param(Light3D::PARAM_SPOT_ANGLE, 90.0);
	CHECK_FALSE(beam->is_drawn());
	REQUIRE(beam->get_configuration_warnings().size() == 1);
	CHECK(beam->get_configuration_warnings()[0] == "LightBeam3D needs a light with an angle below 90 degrees.");
	scene.light->set_param(Light3D::PARAM_SPOT_ANGLE, 89.0);
	CHECK(beam->is_drawn());

	Node3D *between = memnew(Node3D);
	scene.light->add_child(between);
	beam->reparent(between);
	scene.draw();
	CHECK_FALSE(beam->is_drawn());
	CHECK_FALSE(beam->get_base().is_valid());
	REQUIRE(beam->get_configuration_warnings().size() == 1);
	CHECK(beam->get_configuration_warnings()[0] == "LightBeam3D only works as a child of a SpotLight3D.");
}

TEST_CASE("[SceneTree][LightBeam3D] The drawn shape is closed and holds the whole beam") {
	BeamScene scene;
	for (const float angle : { 1.0f, 20.0f, 60.0f, 89.0f }) {
		scene.light->set_param(Light3D::PARAM_SPOT_ANGLE, angle);
		const Array arrays = scene.beam->build_arrays();
		REQUIRE(arrays.size() == RSE::ARRAY_MAX);
		const PackedVector3Array vertices = arrays[RSE::ARRAY_VERTEX];
		const PackedInt32Array indices = arrays[RSE::ARRAY_INDEX];

		// The light goes straight from the lamp, up to its range.
		LocalVector<Vector3> lit_points;
		for (int i = 0; i < 16; i++) {
			const float turn = Math::TAU * i / 16;
			for (const float part : { 0.0f, 0.5f, 1.0f }) {
				const float side_angle = Math::deg_to_rad(angle) * part;
				for (const float distance : { 0.1f, 6.0f, 12.0f }) {
					const float radius = Math::sin(side_angle) * distance;
					lit_points.push_back(Vector3(Math::cos(turn) * radius, Math::sin(turn) * radius, -Math::cos(side_angle) * distance));
				}
			}
		}

		Vector3 area; // Zero if there is no hole.
		int wrong_side_count = 0;
		for (int i = 0; i < indices.size(); i += 3) {
			const Vector3 a = vertices[indices[i]];
			const Vector3 b = vertices[indices[i + 1]];
			const Vector3 c = vertices[indices[i + 2]];
			const Vector3 cross = (c - a).cross(b - a); // Out of the shape, as front faces are clockwise.
			area += cross;
			if (cross.length() < 0.00001) {
				continue;
			}
			for (const Vector3 &point : lit_points) {
				wrong_side_count += cross.normalized().dot(point - a) > 0.001 ? 1 : 0;
			}
		}
		CHECK(area.length() < 0.1);
		CHECK(wrong_side_count == 0);
	}
}

TEST_CASE("[SceneTree][LightBeam3D] Beams share an own material without changing it") {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type spatial;\nuniform float density = 0.1;\nuniform float ring_distance = 0.5;\nvoid fragment() {\n\tALBEDO = vec3(density * ring_distance);\n}\n");
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	material->set_shader_parameter("density", 0.9);
	{
		BeamScene first;
		BeamScene second;
		first.beam->set_density(0.4);
		first.beam->set_material(material);
		second.beam->set_material(material);
		first.draw();
		RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
		CHECK(float(first.beam->get_uniform("density")) == doctest::Approx(0.4));
		CHECK(float(second.beam->get_uniform("density")) == doctest::Approx(0.3));
		CHECK(float(material->get_shader_parameter("density")) == doctest::Approx(0.9));
		CHECK(material->get_shader_parameter("light_color").get_type() == Variant::NIL);

		// An own shader can multiply the number and the curve: only one of them counts.
		Ref<Curve> curve;
		curve.instantiate();
		first.beam->set_length_falloff(3.0);
		first.beam->set_length_falloff_curve(curve);
		CHECK(float(first.beam->get_uniform("length_falloff")) == doctest::Approx(3.0)); // No points, as if empty.
		curve->add_point(Vector2(0.0, 1.0));
		curve->add_point(Vector2(1.0, 0.0));
		first.draw();
		CHECK(first.beam->get_length_falloff() == doctest::Approx(3.0));
		CHECK(float(first.beam->get_uniform("length_falloff")) == doctest::Approx(0.0));
		CHECK(first.beam->get_uniform("length_falloff_curve").get_type() == Variant::RID);
		CHECK(float(first.beam->get_uniform("radial_falloff")) == doctest::Approx(0.5));
		first.beam->set_length_falloff_curve(Ref<Curve>());
		first.draw();
		CHECK(float(first.beam->get_uniform("length_falloff")) == doctest::Approx(3.0));
		CHECK(first.beam->get_uniform("length_falloff_curve").get_type() == Variant::NIL);

		// The shader is taken away, one beam leaves, the other one goes on.
		material->set_shader(Ref<Shader>());
		RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
		first.beam->set_material(Ref<ShaderMaterial>());
		material->set_shader(shader);
		RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
		CHECK(second.beam->get_base().is_valid());
	}
	CHECK(material->get_reference_count() == 1); // Nobody holds it any more.
}

} // namespace TestLightBeam3D

#endif // _3D_DISABLED
