/**************************************************************************/
/*  test_texture_path_3d.cpp                                              */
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

TEST_FORCE_LINK(test_texture_path_3d)

#ifndef _3D_DISABLED

#include "core/config/engine.h"
#include "core/math/geometry_2d.h"
#include "core/math/triangle_mesh.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/3d/path_3d.h"
#include "scene/3d/texture_path_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/test_tools.h"

namespace TestTexturePath3D {

static Ref<Curve3D> make_curve(const Vector<Vector3> &p_points) {
	Ref<Curve3D> curve;
	curve.instantiate();
	for (const Vector3 &point : p_points) {
		curve->add_point(point);
	}
	return curve;
}

// 10 meters straight ahead.
static Ref<Curve3D> make_straight() {
	return make_curve({ Vector3(0, 0, 0), Vector3(0, 0, -10) });
}

// A half circle on the ground around (0, 0, 0), from (-p_radius, 0, 0) over (0, 0, -p_radius) to (p_radius, 0, 0).
static Ref<Curve3D> make_half_circle(real_t p_radius) {
	const real_t handle = p_radius * 0.5523;
	Ref<Curve3D> curve;
	curve.instantiate();
	curve->add_point(Vector3(-p_radius, 0, 0), Vector3(), Vector3(0, 0, -handle));
	curve->add_point(Vector3(0, 0, -p_radius), Vector3(-handle, 0, 0), Vector3(handle, 0, 0));
	curve->add_point(Vector3(p_radius, 0, 0), Vector3(0, 0, -handle), Vector3());
	return curve;
}

static Ref<Texture2D> make_texture(const Size2 &p_size) {
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(p_size);
	return texture;
}

struct BandArrays {
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedVector2Array uvs;
	PackedInt32Array indices;

	Vector2 get_ground_position(int p_index) const {
		const Vector3 vertex = vertices[indices[p_index]];
		return Vector2(vertex.x, vertex.z);
	}

	bool is_covered(const Vector2 &p_point) const {
		for (int i = 0; i < indices.size(); i += 3) {
			const Vector2 a = get_ground_position(i);
			const Vector2 b = get_ground_position(i + 1);
			const Vector2 c = get_ground_position(i + 2);
			if (Math::abs((b - a).cross(c - a)) > CMP_EPSILON && Geometry2D::is_point_in_triangle(p_point, a, b, c)) {
				return true;
			}
		}
		return false;
	}

	real_t get_repeats() const {
		return uvs[uvs.size() - 1].x - uvs[0].x;
	}
};

// A path in the tree with one band below it.
struct BandScene {
	Path3D *path = nullptr;
	TexturePath3D *band = nullptr;

	void draw() const {
		MessageQueue::get_singleton()->flush();
	}

	BandArrays build() const {
		BandArrays result;
		const Array arrays = band->build_arrays();
		REQUIRE(arrays.size() == Mesh::ARRAY_MAX);
		result.vertices = arrays[Mesh::ARRAY_VERTEX];
		result.normals = arrays[Mesh::ARRAY_NORMAL];
		result.colors = arrays[Mesh::ARRAY_COLOR];
		result.uvs = arrays[Mesh::ARRAY_TEX_UV];
		result.indices = arrays[Mesh::ARRAY_INDEX];
		return result;
	}

	BandScene(const Ref<Curve3D> &p_curve, float p_width = 2.0) {
		path = memnew(Path3D);
		path->set_curve(p_curve);
		band = memnew(TexturePath3D);
		band->set_width(p_width);
		path->add_child(band);
		SceneTree::get_singleton()->get_root()->add_child(path);
		draw();
	}

	~BandScene() {
		memdelete(path);
	}
};

static int change_count = 0;

static void count_change() {
	change_count++;
}

TEST_CASE("[SceneTree][TexturePath3D] Defaults and hidden properties") { // REQ-24
	TexturePath3D *band = memnew(TexturePath3D);
	CHECK(band->is_class("GeometryInstance3D"));
	CHECK(band->get_width() == 1.0);
	CHECK(band->get_width_curve().is_null());
	CHECK(band->get_texture().is_null());
	CHECK(band->get_tiling_mode() == LineBase3D::TILING_MODE_STRETCH);
	CHECK(band->get_tile_length() == 0.0);
	CHECK(band->get_scroll_offset() == 0.0);
	CHECK(band->get_autoscroll() == 0.0);
	CHECK(band->get_color() == Color(1, 1, 1));
	CHECK(band->get_color_gradient().is_null());
	CHECK(band->get_mesh_alignment() == LineBase3D::MESH_ALIGNMENT_LOCAL);
	CHECK(band->is_shaded());
	CHECK(band->get_material().is_null());

#ifdef TOOLS_ENABLED
	const auto is_shown = [&](const String &p_name) {
		List<PropertyInfo> properties;
		band->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (property.name == p_name) {
				CHECK((property.usage & PROPERTY_USAGE_STORAGE) != 0);
				return (property.usage & PROPERTY_USAGE_EDITOR) != 0;
			}
		}
		return false;
	};
	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	CHECK_FALSE(is_shown("tile_length"));
	CHECK(is_shown("texture"));
	CHECK(is_shown("shaded"));
	band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);
	CHECK(is_shown("tile_length"));
	band->set_material(memnew(StandardMaterial3D));
	CHECK_FALSE(is_shown("texture"));
	CHECK_FALSE(is_shown("shaded"));
	Engine::get_singleton()->set_editor_hint(editor_hint);
#endif // TOOLS_ENABLED
	memdelete(band);
}

TEST_CASE("[SceneTree][TexturePath3D] The band has the shape of the path") { // REQ-1, REQ-5, REQ-16
	BandScene scene(make_straight());
	CHECK(scene.band->get_band_mesh()->get_surface_count() == 1);
	const BandArrays arrays = scene.build();
	const int count = arrays.vertices.size();

	// The top side of the texture is on the left, seen along the path from above.
	CHECK(arrays.vertices[0].is_equal_approx(Vector3(-1, 0, 0)));
	CHECK(arrays.vertices[1].is_equal_approx(Vector3(1, 0, 0)));
	CHECK(arrays.vertices[count - 2].is_equal_approx(Vector3(-1, 0, -10)));
	CHECK(arrays.vertices[count - 1].is_equal_approx(Vector3(1, 0, -10)));
	for (int i = 0; i < count; i++) {
		CHECK(arrays.normals[i].is_equal_approx(Vector3(0, 1, 0)));
		CHECK(arrays.uvs[i].x == doctest::Approx(-arrays.vertices[i].z / 10.0));
		CHECK(arrays.uvs[i].y == doctest::Approx(i % 2));
	}

	// The front of the triangles is on top: clockwise from above.
	const Vector3 a = arrays.vertices[arrays.indices[0]];
	const Vector3 b = arrays.vertices[arrays.indices[1]];
	const Vector3 c = arrays.vertices[arrays.indices[2]];
	CHECK((c - a).cross(b - a).y > 0.0);
}

TEST_CASE("[SceneTree][TexturePath3D] The band follows the path") { // REQ-2
	BandScene scene(make_straight());

	SUBCASE("A point is moved") {
		scene.path->get_curve()->set_point_position(1, Vector3(0, 0, -20));
		scene.draw();
		const PackedVector3Array vertices = scene.band->get_band_mesh()->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
		CHECK(vertices[vertices.size() - 1].is_equal_approx(Vector3(1, 0, -20)));
	}
	SUBCASE("Another curve is set") {
		scene.path->set_curve(make_curve({ Vector3(5, 0, 0), Vector3(5, 0, -5) }));
		scene.draw();
		const PackedVector3Array vertices = scene.band->get_band_mesh()->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
		CHECK(vertices[0].is_equal_approx(Vector3(4, 0, 0)));
	}
	SUBCASE("The curve is taken away") {
		scene.path->set_curve(Ref<Curve3D>());
		scene.draw();
		CHECK(scene.band->get_band_mesh()->get_surface_count() == 0);
	}
}

TEST_CASE("[SceneTree][TexturePath3D] A wagon on the path is on the band and leans with it") { // REQ-3, REQ-18
	Ref<Curve3D> curve = make_half_circle(8);
	curve->set_point_tilt(1, 0.5);
	BandScene scene(curve);
	PathFollow3D *wagon = memnew(PathFollow3D);
	wagon->set_cubic_interpolation_enabled(false);
	scene.path->add_child(wagon);

	const BandArrays arrays = scene.build();
	const int middle = arrays.vertices.size() / 4;
	const Vector3 center = (arrays.vertices[middle * 2] + arrays.vertices[middle * 2 + 1]) * 0.5;
	wagon->set_progress(curve->get_closest_offset(center));
	CHECK(wagon->get_position().distance_to(center) < 0.01);
	CHECK(wagon->get_basis().get_column(Vector3::AXIS_Y).dot(arrays.normals[middle * 2]) > 0.999);
	// The path leans there.
	CHECK(arrays.normals[middle * 2].y < 0.95);
}

TEST_CASE("[SceneTree][TexturePath3D] A tiled texture keeps its proportions or has a length") { // REQ-6
	BandScene scene(make_straight());
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);
	CHECK(scene.build().get_repeats() == doctest::Approx(5.0));
	scene.band->set_texture(make_texture(Size2(64, 32)));
	CHECK(scene.build().get_repeats() == doctest::Approx(2.5));
	scene.band->set_tile_length(0.5);
	CHECK(scene.build().get_repeats() == doctest::Approx(20.0));
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_STRETCH);
	CHECK(scene.build().get_repeats() == doctest::Approx(1.0));
}

TEST_CASE("[SceneTree][TexturePath3D] A closed path has no seam") { // REQ-7
	const Vector<Vector3> corners = { Vector3(0, 0, 0), Vector3(10, 0, 0), Vector3(10, 2, 10), Vector3(0, 0, 10) };
	Ref<Curve3D> curve = make_curve(corners);
	SUBCASE("The last point lies on the first") {
		curve->add_point(corners[0]);
	}
	SUBCASE("The curve is closed") {
		curve->set_closed(true);
	}

	BandScene scene(curve, 3.0);
	const BandArrays arrays = scene.build();
	const int count = arrays.vertices.size();
	CHECK(arrays.vertices[0].is_equal_approx(arrays.vertices[count - 2]));
	CHECK(arrays.vertices[1].is_equal_approx(arrays.vertices[count - 1]));
	CHECK(arrays.normals[0].is_equal_approx(arrays.normals[count - 1]));
	CHECK(arrays.get_repeats() == doctest::Approx(1.0));

	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);
	CHECK(scene.build().get_repeats() == doctest::Approx(Math::round(curve->get_baked_length() / 3.0)));
	scene.band->set_tile_length(500.0);
	CHECK(scene.build().get_repeats() == doctest::Approx(1.0));
}

TEST_CASE("[SceneTree][TexturePath3D] Width and color change along a straight path") { // REQ-8
	BandScene scene(make_straight());
	Ref<Curve> width_curve;
	width_curve.instantiate();
	width_curve->add_point(Vector2(0, 1));
	width_curve->add_point(Vector2(1, 0));
	scene.band->set_width_curve(width_curve);
	Ref<Gradient> gradient;
	gradient.instantiate();
	gradient->set_color(0, Color(1, 1, 1));
	gradient->set_color(1, Color(1, 0, 0));
	scene.band->set_color_gradient(gradient);
	scene.band->set_color(Color(0.5, 1, 1));

	const BandArrays arrays = scene.build();
	const int count = arrays.vertices.size();
	const int middle = count / 4 * 2;
	CHECK(arrays.vertices[0].distance_to(arrays.vertices[1]) == doctest::Approx(2.0));
	CHECK(arrays.vertices[middle].distance_to(arrays.vertices[middle + 1]) > 0.5);
	CHECK(arrays.vertices[middle].distance_to(arrays.vertices[middle + 1]) < 1.5);
	CHECK(arrays.vertices[count - 1].is_equal_approx(arrays.vertices[count - 2]));
	CHECK(arrays.colors[0].is_equal_approx(Color(0.5, 1, 1)));
	CHECK(arrays.colors[count - 1].is_equal_approx(Color(0.5, 0, 0)));
}

TEST_CASE("[SceneTree][TexturePath3D] A wide bend has no gap and no fold") { // REQ-10
	BandScene scene(make_half_circle(4), 4.0);
	const BandArrays arrays = scene.build();
	int positive = 0;
	for (int i = 0; i < arrays.indices.size(); i += 3) {
		const Vector2 a = arrays.get_ground_position(i);
		positive += (arrays.get_ground_position(i + 1) - a).cross(arrays.get_ground_position(i + 2) - a) > 0.0;
	}
	CHECK(positive == arrays.indices.size() / 3);
}

TEST_CASE("[SceneTree][TexturePath3D] A tight bend and a corner have no gap outside") { // REQ-11
	SUBCASE("Hard corner: longer at its outside, at most twice the width") {
		BandScene scene(make_curve({ Vector3(0, 0, 0), Vector3(10, 0, 0), Vector3(10, 0, 10) }), 4.0);
		const BandArrays arrays = scene.build();
		for (int i = 1; i < 10; i++) {
			const Vector2 outside = Vector2(0, -1).rotated(Math::PI * 0.5 * i / 10.0);
			CHECK(arrays.is_covered(Vector2(10, 0) + outside * 1.9));
		}
	}
	SUBCASE("Sharp corner") {
		BandScene scene(make_curve({ Vector3(0, 0, 0), Vector3(10, 0, 0), Vector3(0, 0, 1) }), 4.0);
		const BandArrays arrays = scene.build();
		real_t widest = 0.0;
		for (int i = 0; i < arrays.vertices.size(); i += 2) {
			widest = MAX(widest, arrays.vertices[i].distance_to(arrays.vertices[i + 1]));
		}
		CHECK(widest <= 8.001);
	}
	SUBCASE("U-turn, tighter than half the width") {
		BandScene scene(make_half_circle(0.8), 4.0);
		const BandArrays arrays = scene.build();
		for (int i = 1; i < 20; i++) {
			const Vector2 outside = Vector2(-1, 0).rotated(Math::PI * i / 20.0);
			CHECK(arrays.is_covered(outside * (0.8 + 2.0 * 0.9)));
		}
	}
}

TEST_CASE("[SceneTree][TexturePath3D] The texture moves along the path") { // REQ-12, REQ-14, REQ-15
	BandScene scene(make_straight());
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);

	SUBCASE("One value, in the unit of the progress") {
		scene.band->set_scroll_offset(0.5);
		const BandArrays arrays = scene.build();
		// 2 meters per tile: moved by a quarter of a tile.
		CHECK(arrays.uvs[0].x == doctest::Approx(-0.25));
		CHECK(arrays.uvs[arrays.uvs.size() - 1].x == doctest::Approx(4.75));
	}
	SUBCASE("Constant speed, forwards and backwards") {
		scene.band->set_autoscroll(4.0);
		SceneTree::get_singleton()->process(0.5);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(2.0));
		scene.band->set_autoscroll(-4.0);
		SceneTree::get_singleton()->process(1.0);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(-2.0));
	}
	SUBCASE("A paused game stops it") {
		scene.band->set_autoscroll(4.0);
		SceneTree::get_singleton()->set_pause(true);
		SceneTree::get_singleton()->process(1.0);
		SceneTree::get_singleton()->set_pause(false);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(0.0));
	}
	SUBCASE("Exact after 10 hours") {
		scene.band->set_scroll_offset(0.7);
		const BandArrays start = scene.build();
		scene.band->set_scroll_offset(64.0 * 3600.0 * 10.0 + 0.7); // A whole number of tiles later.
		const BandArrays later = scene.build();
		real_t difference = 0.0;
		for (int i = 0; i < start.uvs.size(); i++) {
			difference = MAX(difference, start.uvs[i].distance_to(later.uvs[i]));
		}
		CHECK(difference < 0.0001);
	}
}

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][TexturePath3D] In the editor the belt stands still") { // REQ-15
	BandScene scene(make_straight());
	Engine::get_singleton()->set_editor_hint(true);
	SUBCASE("The speed is set") {
		scene.band->set_autoscroll(4.0);
	}
	SUBCASE("A scene with a speed is opened") {
		scene.path->remove_child(scene.band);
		scene.band->set_autoscroll(4.0);
		scene.path->add_child(scene.band);
	}
	Engine::get_singleton()->set_editor_hint(false);

	SceneTree::get_singleton()->process(1.0);
	CHECK(scene.band->get_autoscroll() == 4.0);
	CHECK(scene.band->get_scroll_offset() == 0.0);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][TexturePath3D] Box and belt have the same speed") { // REQ-13
	BandScene scene(make_straight());
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);
	PathFollow3D *box = memnew(PathFollow3D);
	box->set_cubic_interpolation_enabled(false); // It would move the box a little between two baked points.
	scene.path->add_child(box);

	// 2 meters per tile. The path runs along -Z.
	box->set_progress(3.0);
	const double place_before = Math::fposmod(scene.build().uvs[0].x - box->get_position().z / 2.0, 1.0);
	scene.band->set_scroll_offset(1.7);
	box->set_progress(3.0 + scene.band->get_scroll_offset());
	const double place_after = Math::fposmod(scene.build().uvs[0].x - box->get_position().z / 2.0, 1.0);
	CHECK(box->get_position().z == doctest::Approx(-4.7));
	CHECK(place_after == doctest::Approx(place_before));
}

TEST_CASE("[SceneTree][TexturePath3D] The built-in material and an own one") { // REQ-19
	BandScene scene(make_straight());
	const Ref<ArrayMesh> mesh = scene.band->get_band_mesh();
	const Ref<Texture2D> texture = make_texture(Size2(8, 8));
	scene.band->set_texture(texture);
	scene.draw();
	const Ref<ShaderMaterial> lit = mesh->surface_get_material(0);
	REQUIRE(lit.is_valid());
	CHECK(Ref<Texture2D>(lit->get_shader_parameter("texture_albedo")) == texture);
	CHECK_FALSE(lit->get_shader()->get_code().contains("unshaded"));

	// Moving keeps the material.
	scene.band->set_scroll_offset(1.0);
	scene.draw();
	CHECK(mesh->surface_get_material(0) == lit);

	scene.band->set_shaded(false);
	scene.draw();
	const Ref<ShaderMaterial> bright = mesh->surface_get_material(0);
	REQUIRE(bright.is_valid());
	CHECK(bright->get_shader()->get_code().contains("unshaded"));

	const Ref<Material> own = memnew(StandardMaterial3D);
	scene.band->set_material(own);
	scene.draw();
	CHECK(mesh->surface_get_material(0) == own);
	scene.band->set_material(Ref<Material>());
	scene.draw();
	CHECK(mesh->surface_get_material(0) == bright);
}

TEST_CASE("[SceneTree][TexturePath3D] Scrolling moves the texture without a new mesh") {
	BandScene scene(make_straight());
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE); // 2 meters per tile.
	scene.band->set_scroll_offset(0.5);
	scene.draw();
	const Ref<ArrayMesh> mesh = scene.band->get_band_mesh();
	const Ref<ShaderMaterial> built_in = mesh->surface_get_material(0);
	REQUIRE(built_in.is_valid());
	const auto get_mesh_u = [&]() {
		const PackedVector2Array uvs = mesh->surface_get_arrays(0)[Mesh::ARRAY_TEX_UV];
		return uvs[0].x;
	};
	CHECK(get_mesh_u() == doctest::Approx(-0.25));
	CHECK(double(built_in->get_shader_parameter("scroll")) == doctest::Approx(0.0));

	mesh->connect_changed(callable_mp_static(&count_change));
	change_count = 0;
	scene.band->set_scroll_offset(1.3);
	scene.draw();
	CHECK(change_count == 0);
	CHECK(double(built_in->get_shader_parameter("scroll")) == doctest::Approx(0.4));

	// An own material reads the UVs of the mesh. They hold the whole scroll, before and after it.
	const Ref<Material> own = memnew(StandardMaterial3D);
	SUBCASE("Material") {
		scene.band->set_material(own);
		scene.draw();
		CHECK(get_mesh_u() == doctest::Approx(-0.65));
		scene.band->set_scroll_offset(1.5);
		scene.draw();
		CHECK(get_mesh_u() == doctest::Approx(-0.75));
		scene.band->set_material(Ref<Material>());
	}
	SUBCASE("Material override") {
		scene.band->set_material_override(own);
		scene.draw();
		CHECK(get_mesh_u() == doctest::Approx(-0.65));
		scene.band->set_scroll_offset(1.5);
		scene.draw();
		CHECK(get_mesh_u() == doctest::Approx(-0.75));
		scene.band->set_material_override(Ref<Material>());
	}
	scene.draw();
	CHECK(mesh->surface_get_material(0) == built_in);
	CHECK(get_mesh_u() == doctest::Approx(-0.75));
	CHECK(double(built_in->get_shader_parameter("scroll")) == doctest::Approx(0.0));
}

TEST_CASE("[SceneTree][TexturePath3D] Another size of the picture in the texture gives other tiles") {
	BandScene scene(make_straight());
	Ref<PlaceholderTexture2D> texture = make_texture(Size2(32, 32));
	scene.band->set_texture(texture);
	scene.band->set_tiling_mode(LineBase3D::TILING_MODE_TILE);
	scene.draw();
	const Ref<ArrayMesh> mesh = scene.band->get_band_mesh();
	mesh->connect_changed(callable_mp_static(&count_change));

	// 2 meters per tile: only the proportions count.
	change_count = 0;
	texture->set_size(Size2(64, 64));
	scene.draw();
	CHECK(change_count == 0);

	texture->set_size(Size2(64, 32));
	SUBCASE("The band stands still") {
	}
	SUBCASE("The band scrolls") {
		scene.band->set_scroll_offset(8.0); // A whole number of tiles.
	}
	scene.draw();
	CHECK(change_count > 0);
	const PackedVector2Array uvs = mesh->surface_get_arrays(0)[Mesh::ARRAY_TEX_UV];
	CHECK(uvs[uvs.size() - 1].x == doctest::Approx(2.5));
}

TEST_CASE("[SceneTree][TexturePath3D] Flat or facing the camera") { // REQ-18
	BandScene scene(make_straight());
	const Ref<ArrayMesh> mesh = scene.band->get_band_mesh();
	const uint64_t custom_mask = uint64_t(Mesh::ARRAY_FORMAT_CUSTOM0);
	CHECK(scene.band->build_arrays()[Mesh::ARRAY_CUSTOM0].get_type() == Variant::NIL);
	CHECK((uint64_t(mesh->surface_get_format(0)) & custom_mask) == 0);
	CHECK(scene.band->get_aabb().position.distance_to(Vector3(-1, 0, -10)) < 0.001);
	CHECK(scene.band->get_aabb().size.distance_to(Vector3(2, 0, 10)) < 0.001);

	scene.band->set_mesh_alignment(LineBase3D::MESH_ALIGNMENT_BILLBOARD);
	scene.draw();
	const BandArrays arrays = scene.build();
	const PackedFloat32Array direction_and_side = scene.band->build_arrays()[Mesh::ARRAY_CUSTOM0];
	const int count = arrays.vertices.size();
	REQUIRE(direction_and_side.size() == count * 4);
	bool on_path = true;
	bool along_path = true;
	bool full_width = true;
	for (int i = 0; i < count; i++) {
		const float *custom = direction_and_side.ptr() + i * 4;
		on_path = on_path && Math::is_zero_approx(arrays.vertices[i].x) && Math::is_zero_approx(arrays.vertices[i].y);
		along_path = along_path && Vector3(custom[0], custom[1], custom[2]).is_equal_approx(Vector3(0, 0, -1));
		full_width = full_width && Math::is_equal_approx(custom[3], i % 2 == 0 ? -1.0f : 1.0f);
	}
	CHECK(on_path);
	CHECK(along_path);
	CHECK(full_width);
	CHECK((uint64_t(mesh->surface_get_format(0)) & custom_mask) != 0);

	// The band is as large as it can get from any side.
	CHECK(scene.band->get_aabb().position.distance_to(Vector3(-1, -1, -11)) < 0.001);
	CHECK(scene.band->get_aabb().size.distance_to(Vector3(2, 2, 12)) < 0.001);

	const Ref<ShaderMaterial> built_in = mesh->surface_get_material(0);
	REQUIRE(built_in.is_valid());
	CHECK(built_in->get_shader()->get_code().contains("CUSTOM0"));

	// Without a line nothing is left of its size.
	scene.path->set_curve(Ref<Curve3D>());
	scene.draw();
	CHECK_FALSE(scene.band->get_aabb().has_surface());
}

TEST_CASE("[SceneTree][TexturePath3D] An own material that cannot face the camera gives a warning") { // REQ-18
	BandScene scene(make_straight());
	scene.band->set_material(memnew(StandardMaterial3D));
	CHECK(scene.band->get_configuration_warnings().is_empty());
	scene.band->set_mesh_alignment(LineBase3D::MESH_ALIGNMENT_BILLBOARD);
	CHECK(scene.band->get_configuration_warnings().size() == 1);
	scene.band->set_material(memnew(ShaderMaterial));
	CHECK(scene.band->get_configuration_warnings().is_empty());
}

TEST_CASE("[SceneTree][TexturePath3D] A click hits the band") { // REQ-23
	BandScene scene(make_straight());
	Vector3 position;
	Vector3 normal;

	const Ref<TriangleMesh> flat = scene.band->generate_triangle_mesh();
	REQUIRE(flat.is_valid());
	CHECK(flat->intersect_ray(Vector3(0.9, 5, -5), Vector3(0, -1, 0), position, normal));
	CHECK_FALSE(flat->intersect_ray(Vector3(1.1, 5, -5), Vector3(0, -1, 0), position, normal));
	CHECK_FALSE(flat->intersect_ray(Vector3(5, 0.5, -5), Vector3(-1, 0, 0), position, normal));

	// Facing the camera, it has its width from above and from the side.
	scene.band->set_mesh_alignment(LineBase3D::MESH_ALIGNMENT_BILLBOARD);
	const Ref<TriangleMesh> facing = scene.band->generate_triangle_mesh();
	REQUIRE(facing.is_valid());
	CHECK(facing->intersect_ray(Vector3(0.8, 5, -5), Vector3(0, -1, 0), position, normal));
	CHECK(facing->intersect_ray(Vector3(5, 0.8, -5), Vector3(-1, 0, 0), position, normal));
	CHECK_FALSE(facing->intersect_ray(Vector3(1.1, 5, -5), Vector3(0, -1, 0), position, normal));
	CHECK_FALSE(facing->intersect_ray(Vector3(5, 1.1, -5), Vector3(-1, 0, 0), position, normal));

	scene.path->set_curve(Ref<Curve3D>());
	CHECK(scene.band->generate_triangle_mesh().is_null());
}

TEST_CASE("[SceneTree][TexturePath3D] Without up directions the Y axis is up") { // REQ-20
	Ref<Curve3D> curve = make_curve({ Vector3(0, 0, 0), Vector3(0, 0, -10), Vector3(0, 10, -10) });
	curve->set_up_vector_enabled(false);
	BandScene scene(curve);
	CHECK(scene.band->get_configuration_warnings().size() == 1);

	const BandArrays arrays = scene.build();
	CHECK(arrays.normals[0].is_equal_approx(Vector3(0, 1, 0)));
	bool finite = true;
	bool wide = true;
	for (int i = 0; i < arrays.vertices.size(); i += 2) {
		finite = finite && arrays.vertices[i].is_finite() && arrays.normals[i].is_finite();
		wide = wide && Math::is_equal_approx(arrays.vertices[i].distance_to(arrays.vertices[i + 1]), (real_t)2.0, (real_t)0.001);
	}
	CHECK(finite);
	CHECK(wide); // Also where the path goes straight up.

	curve->set_up_vector_enabled(true);
	CHECK(scene.band->get_configuration_warnings().is_empty());
}

TEST_CASE("[SceneTree][TexturePath3D] Without a line nothing is drawn and a warning tells why") { // REQ-21
	ErrorDetector errors;
	BandScene scene(Ref<Curve3D>{});

	SUBCASE("No curve") {
	}
	SUBCASE("One point") {
		scene.path->set_curve(make_curve({ Vector3(1, 1, 1) }));
	}
	SUBCASE("No length") {
		scene.path->set_curve(make_curve({ Vector3(1, 1, 1), Vector3(1, 1, 1) }));
	}
	SUBCASE("The parent is no path") {
		scene.path->set_curve(make_straight());
		CHECK(scene.band->get_configuration_warnings().is_empty());
		scene.band->reparent(SceneTree::get_singleton()->get_root());
	}

	scene.draw();
	CHECK(scene.band->build_arrays().is_empty());
	CHECK(scene.band->get_band_mesh()->get_surface_count() == 0);
	CHECK(scene.band->get_configuration_warnings().size() == 1);
	CHECK_FALSE(errors.has_error);
	if (scene.band->get_parent() != scene.path) {
		scene.band->reparent(scene.path);
	}
}

TEST_CASE("[SceneTree][TexturePath3D] A wrong number changes nothing, a negative width counts as 0") { // REQ-22
	BandScene scene(make_straight());
	TexturePath3D *band = scene.band;
	band->set_tile_length(3.0);
	band->set_scroll_offset(4.0);
	band->set_autoscroll(5.0);

	ERR_PRINT_OFF;
	for (const double value : { Math::NaN, Math::INF, -Math::INF }) {
		ErrorDetector errors;
		band->set_width(value);
		CHECK(errors.has_error);
		errors.clear();
		band->set_tile_length(value);
		CHECK(errors.has_error);
		errors.clear();
		band->set_scroll_offset(value);
		CHECK(errors.has_error);
		errors.clear();
		band->set_autoscroll(value);
		CHECK(errors.has_error);
		errors.clear();
		band->set_color(Color(1, value, 1));
		CHECK(errors.has_error);
	}
	band->set_tiling_mode(LineBase3D::TILING_MAX);
	band->set_mesh_alignment(LineBase3D::MESH_ALIGNMENT_MAX);
	ERR_PRINT_ON;
	CHECK(band->get_width() == 2.0);
	CHECK(band->get_tile_length() == 3.0);
	CHECK(band->get_scroll_offset() == 4.0);
	CHECK(band->get_autoscroll() == 5.0);
	CHECK(band->get_color() == Color(1, 1, 1));
	CHECK(band->get_tiling_mode() == LineBase3D::TILING_MODE_STRETCH);
	CHECK(band->get_mesh_alignment() == LineBase3D::MESH_ALIGNMENT_LOCAL);

	band->set_tile_length(-1.0);
	CHECK(band->get_tile_length() == 0.0);
	band->set_width(-1.0);
	CHECK(band->get_width() == 0.0);
	scene.draw();
	CHECK(band->get_band_mesh()->get_surface_count() == 0);
}

TEST_CASE("[SceneTree][TexturePath3D] Many changes build the band once, a hidden band is not built") { // REQ-25
	BandScene scene(make_straight());
	const Ref<Curve3D> curve = scene.path->get_curve();
	scene.band->get_band_mesh()->connect_changed(callable_mp_static(&count_change));

	change_count = 0;
	curve->set_point_position(1, Vector3(0, 0, -11));
	scene.draw();
	const int changes_per_build = change_count;
	CHECK(changes_per_build > 0);

	change_count = 0;
	for (int i = 0; i < 10; i++) {
		curve->set_point_position(1, Vector3(0, 0, -12 - i));
		scene.band->set_scroll_offset(i);
	}
	scene.draw();
	CHECK(change_count == changes_per_build);

	change_count = 0;
	scene.band->hide();
	curve->set_point_position(1, Vector3(0, 0, -5));
	scene.draw();
	CHECK(change_count == 0);
	scene.band->show();
	scene.draw();
	CHECK(change_count == changes_per_build);
}

TEST_CASE("[SceneTree][TexturePath3D] A path of 10 km") { // REQ-27
	Ref<Curve3D> curve;
	curve.instantiate();
	for (int i = 0; i <= 100; i++) {
		curve->add_point(Vector3(i * 100, 0, 0));
	}
	BandScene scene(curve);
	const BandArrays arrays = scene.build();
	const int count = arrays.vertices.size();
	CHECK(count > 65535);
	CHECK(arrays.indices[arrays.indices.size() - 1] == count - 1);
	CHECK(arrays.vertices[count - 1].is_equal_approx(Vector3(10000, 0, 1)));

	REQUIRE(scene.band->get_band_mesh()->get_surface_count() == 1);
	const PackedInt32Array indices = scene.band->get_band_mesh()->surface_get_arrays(0)[Mesh::ARRAY_INDEX];
	CHECK(indices == arrays.indices);
}

TEST_CASE("[SceneTree][TexturePath3D] A part of an atlas gives a warning") { // REQ-30
	BandScene scene(make_straight());
	Ref<AtlasTexture> part;
	part.instantiate();
	part->set_atlas(make_texture(Size2(64, 64)));
	part->set_region(Rect2(0, 0, 16, 16));
	scene.band->set_texture(part);
	CHECK(scene.band->get_configuration_warnings().size() == 1);
}

} // namespace TestTexturePath3D

#endif // _3D_DISABLED
