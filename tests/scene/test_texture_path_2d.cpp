/**************************************************************************/
/*  test_texture_path_2d.cpp                                              */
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

TEST_FORCE_LINK(test_texture_path_2d)

#include "core/config/engine.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/2d/line_builder.h"
#include "scene/2d/path_2d.h"
#include "scene/2d/texture_path_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/test_tools.h"

namespace TestTexturePath2D {

static Ref<Curve2D> make_curve(const Vector<Vector2> &p_points) {
	Ref<Curve2D> curve;
	curve.instantiate();
	for (const Vector2 &point : p_points) {
		curve->add_point(point);
	}
	return curve;
}

// A half circle around (0, 0) from (-p_radius, 0) over (0, -p_radius) to (p_radius, 0).
static Ref<Curve2D> make_half_circle(real_t p_radius) {
	const real_t handle = p_radius * 0.5523;
	Ref<Curve2D> curve;
	curve.instantiate();
	curve->set_bake_interval(2.0);
	curve->add_point(Vector2(-p_radius, 0), Vector2(), Vector2(0, -handle));
	curve->add_point(Vector2(0, -p_radius), Vector2(-handle, 0), Vector2(handle, 0));
	curve->add_point(Vector2(p_radius, 0), Vector2(0, -handle), Vector2());
	return curve;
}

static Ref<Texture2D> make_texture(const Size2 &p_size) {
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(p_size);
	return texture;
}

// A path in the tree with one band below it.
struct BandScene {
	Path2D *path = nullptr;
	TexturePath2D *band = nullptr;

	void draw() const {
		MessageQueue::get_singleton()->flush();
	}

	LineBuilder build() const {
		draw();
		LineBuilder builder;
		band->build_line(builder);
		return builder;
	}

	BandScene(const Ref<Curve2D> &p_curve, float p_width = 20.0) {
		path = memnew(Path2D);
		path->set_curve(p_curve);
		band = memnew(TexturePath2D);
		band->set_width(p_width);
		path->add_child(band);
		SceneTree::get_singleton()->get_root()->add_child(path);
		draw();
	}

	~BandScene() {
		memdelete(path);
	}
};

static void get_u_range(const LineBuilder &p_builder, real_t &r_min, real_t &r_max) {
	REQUIRE(!p_builder.uvs.is_empty());
	r_min = p_builder.uvs[0].x;
	r_max = r_min;
	for (const Vector2 &uv : p_builder.uvs) {
		r_min = MIN(r_min, uv.x);
		r_max = MAX(r_max, uv.x);
	}
}

static bool is_covered(const LineBuilder &p_builder, const Vector2 &p_point) {
	for (int i = 0; i + 2 < p_builder.indices.size(); i += 3) {
		const Vector2 a = p_builder.vertices[p_builder.indices[i]];
		const Vector2 b = p_builder.vertices[p_builder.indices[i + 1]];
		const Vector2 c = p_builder.vertices[p_builder.indices[i + 2]];
		if (Math::abs((b - a).cross(c - a)) > CMP_EPSILON && Geometry2D::is_point_in_triangle(p_point, a, b, c)) {
			return true;
		}
	}
	return false;
}

// Distance of a point to the line in the middle of the band.
static real_t get_distance_to_band(const TexturePath2D *p_band, const Vector2 &p_point) {
	const Vector<Vector2> points = p_band->get_points();
	real_t distance = Math::INF;
	for (int i = 1; i < points.size(); i++) {
		distance = MIN(distance, Geometry2D::get_closest_point_to_segment(p_point, points[i - 1], points[i]).distance_to(p_point));
	}
	return distance;
}

static int draw_count = 0;

static void count_draw() {
	draw_count++;
}

TEST_CASE("[SceneTree][TexturePath2D] Defaults and hidden properties") { // REQ-24
	TexturePath2D *band = memnew(TexturePath2D);
	CHECK(band->is_class("Line2D"));
	CHECK(band->get_texture_mode() == Line2D::LINE_TEXTURE_STRETCH);
	CHECK(band->get_default_color() == Color(1, 1, 1));
	CHECK(band->get_texture_repeat() == CanvasItem::TEXTURE_REPEAT_ENABLED);
	CHECK(band->get_scroll_offset() == 0.0);
	CHECK(band->get_autoscroll() == 0.0);

	List<PropertyInfo> properties;
	band->get_property_list(&properties);
	int found = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "points" || property.name == "closed") {
			CHECK((property.usage & (PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_STORAGE)) == 0);
			found++;
		}
	}
	CHECK(found == 2);
	memdelete(band);
}

TEST_CASE("[SceneTree][TexturePath2D] The band has the shape of the path") { // REQ-1, REQ-5, REQ-16
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	const LineBuilder builder = scene.build();

	REQUIRE(builder.vertices.size() == builder.uvs.size());
	REQUIRE(builder.vertices.size() >= 4);
	CHECK(builder.vertices[0].is_equal_approx(Vector2(0, -10)));
	CHECK(builder.vertices[1].is_equal_approx(Vector2(0, 10)));
	CHECK(builder.vertices[builder.vertices.size() - 1].is_equal_approx(Vector2(100, 10)));

	// Without a texture: U from 0 to 1 along the path, V from 0 to 1 across it.
	for (int i = 0; i < builder.uvs.size(); i++) {
		CHECK(builder.uvs[i].x == doctest::Approx(builder.vertices[i].x / 100.0));
		CHECK(builder.uvs[i].y == doctest::Approx(builder.vertices[i].y / 20.0 + 0.5));
	}
}

TEST_CASE("[SceneTree][TexturePath2D] The band follows the path") { // REQ-2
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));

	SUBCASE("A point is moved") {
		scene.path->get_curve()->set_point_position(1, Vector2(0, 50));
		scene.draw();
		CHECK(scene.band->get_points()[scene.band->get_point_count() - 1].is_equal_approx(Vector2(0, 50)));
	}
	SUBCASE("Another curve is set") {
		scene.path->set_curve(make_curve({ Vector2(5, 5), Vector2(5, 80) }));
		scene.draw();
		CHECK(scene.band->get_points()[0].is_equal_approx(Vector2(5, 5)));
		CHECK(scene.band->get_points()[scene.band->get_point_count() - 1].is_equal_approx(Vector2(5, 80)));
	}
	SUBCASE("The curve is taken away") {
		scene.path->set_curve(Ref<Curve2D>());
		scene.draw();
		CHECK(scene.band->get_point_count() == 0);
	}
	SUBCASE("The band moves to another path") {
		Path2D *other = memnew(Path2D);
		other->set_curve(make_curve({ Vector2(0, 0), Vector2(0, 30) }));
		SceneTree::get_singleton()->get_root()->add_child(other);
		scene.band->reparent(other);
		scene.draw();
		CHECK(scene.band->get_points()[scene.band->get_point_count() - 1].is_equal_approx(Vector2(0, 30)));
		scene.band->reparent(scene.path);
		memdelete(other);
	}
}

TEST_CASE("[SceneTree][TexturePath2D] A box on the path is on the band") { // REQ-3
	BandScene scene(make_half_circle(80));
	PathFollow2D *box = memnew(PathFollow2D);
	scene.path->add_child(box);
	const real_t length = scene.path->get_curve()->get_baked_length();
	for (int i = 0; i <= 20; i++) {
		box->set_progress(length * i / 20.0);
		CHECK(get_distance_to_band(scene.band, box->get_position()) < 0.5);
	}
}

TEST_CASE("[SceneTree][TexturePath2D] A tiled texture keeps its proportions") { // REQ-6
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->set_texture(make_texture(Size2(40, 20)));
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	const LineBuilder builder = scene.build();
	// 40 pixels per tile at a width of 20 pixels.
	CHECK(builder.uvs[0].x == doctest::Approx(0.0));
	CHECK(builder.uvs[builder.uvs.size() - 1].x == doctest::Approx(2.5));
}

TEST_CASE("[SceneTree][TexturePath2D] A closed path has no seam") { // REQ-7
	// 400 pixels around, 13.33 tiles of 30 pixels.
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0), Vector2(100, 100), Vector2(0, 100), Vector2(0, 0) }), 30.0);
	CHECK(scene.band->is_closed());

	real_t min_u = 0.0;
	real_t max_u = 0.0;
	SUBCASE("Tile: a whole number of tiles") {
		scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
		get_u_range(scene.build(), min_u, max_u);
		CHECK(max_u - min_u == doctest::Approx(13.0).epsilon(0.0001));
	}
	SUBCASE("Tile: at least one tile") {
		scene.band->set_width(2000.0);
		scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
		get_u_range(scene.build(), min_u, max_u);
		CHECK(max_u - min_u == doctest::Approx(1.0).epsilon(0.0001));
	}
	SUBCASE("Stretch: once around") {
		get_u_range(scene.build(), min_u, max_u);
		CHECK(max_u - min_u == doctest::Approx(1.0).epsilon(0.0001));
	}
	SUBCASE("The end lies on the start") {
		const LineBuilder builder = scene.build();
		const int count = builder.indices.size();
		REQUIRE(count >= 6);
		// The last two indices are the end of the last quad. Behind it, a hard corner leaves two vertices without a triangle.
		CHECK(builder.vertices[0].is_equal_approx(builder.vertices[builder.indices[count - 2]]));
		CHECK(builder.vertices[1].is_equal_approx(builder.vertices[builder.indices[count - 1]]));
	}
	SUBCASE("An opened path opens the band") {
		scene.path->get_curve()->set_point_position(4, Vector2(0, 40));
		scene.draw();
		CHECK_FALSE(scene.band->is_closed());
	}
}

TEST_CASE("[SceneTree][TexturePath2D] The width changes along a straight path") { // REQ-8
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	Ref<Curve> width_curve;
	width_curve.instantiate();
	width_curve->add_point(Vector2(0, 1));
	width_curve->add_point(Vector2(1, 0));
	scene.band->set_curve(width_curve);
	const LineBuilder builder = scene.build();

	CHECK(builder.vertices[0].distance_to(builder.vertices[1]) == doctest::Approx(20.0));
	Vector2 middle;
	for (const Vector2 &vertex : builder.vertices) {
		if (Math::abs(vertex.x - 50.0) < Math::abs(middle.x - 50.0)) {
			middle = vertex;
		}
	}
	CHECK(Math::abs(middle.y) > 2.5);
	CHECK(Math::abs(middle.y) < 7.5);
	CHECK(builder.vertices[builder.vertices.size() - 1].is_equal_approx(Vector2(100, 0)));
}

TEST_CASE("[SceneTree][TexturePath2D] The color changes along the path") { // REQ-9
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	Ref<Gradient> gradient;
	gradient.instantiate();
	gradient->set_color(0, Color(1, 1, 1));
	gradient->set_color(1, Color(1, 0, 0));
	scene.band->set_gradient(gradient);
	const LineBuilder builder = scene.build();

	REQUIRE(builder.colors.size() == builder.vertices.size());
	CHECK(builder.colors[0].is_equal_approx(Color(1, 1, 1)));
	CHECK(builder.colors[builder.colors.size() - 1].is_equal_approx(Color(1, 0, 0)));
	for (int i = 0; i < builder.colors.size(); i++) {
		CHECK(builder.colors[i].r == doctest::Approx(1.0));
		CHECK(builder.colors[i].g == doctest::Approx(1.0 - builder.vertices[i].x / 100.0).epsilon(0.0001));
	}
}

TEST_CASE("[SceneTree][TexturePath2D] A wide bend has no gap and no fold") { // REQ-10
	BandScene scene(make_half_circle(40), 40.0);
	const LineBuilder builder = scene.build();
	// Neighbors share their edge: two corners per point, no extra triangle at a joint.
	CHECK(builder.vertices.size() == scene.band->get_point_count() * 2);
	int positive = 0;
	int negative = 0;
	for (int i = 0; i < builder.indices.size(); i += 3) {
		const Vector2 a = builder.vertices[builder.indices[i]];
		const real_t area = (builder.vertices[builder.indices[i + 1]] - a).cross(builder.vertices[builder.indices[i + 2]] - a);
		positive += area > 0.0;
		negative += area < 0.0;
	}
	CHECK(MAX(positive, negative) == builder.indices.size() / 3);
}

TEST_CASE("[SceneTree][TexturePath2D] A tight bend and a corner have no gap outside") { // REQ-11
	SUBCASE("Hard corner") {
		BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0), Vector2(100, 100) }), 40.0);
		const LineBuilder builder = scene.build();
		for (int i = 1; i < 10; i++) {
			const Vector2 outside = Vector2(0, -1).rotated(Math::PI * 0.5 * i / 10.0);
			CHECK(is_covered(builder, Vector2(100, 0) + outside * 20.0 * 0.6));
		}
	}
	SUBCASE("U-turn, tighter than half the width") {
		BandScene scene(make_half_circle(8), 40.0);
		const LineBuilder builder = scene.build();
		for (int i = 1; i < 20; i++) {
			const Vector2 outside = Vector2(-1, 0).rotated(Math::PI * i / 20.0);
			CHECK(is_covered(builder, outside * (8.0 + 20.0 * 0.8)));
		}
	}
}

TEST_CASE("[SceneTree][TexturePath2D] The texture moves along the path") { // REQ-12, REQ-15
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);

	SUBCASE("One value") {
		scene.band->set_scroll_offset(5.0);
		const LineBuilder builder = scene.build();
		// 20 pixels per tile: moved by a quarter of a tile.
		CHECK(builder.uvs[0].x == doctest::Approx(-0.25));
		CHECK(builder.uvs[builder.uvs.size() - 1].x == doctest::Approx(4.75));
		CHECK(builder.vertices[0].is_equal_approx(Vector2(0, -10)));
	}
	SUBCASE("Constant speed, forwards and backwards") {
		scene.band->set_autoscroll(64.0);
		SceneTree::get_singleton()->process(0.5);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(32.0));
		scene.band->set_autoscroll(-64.0);
		SceneTree::get_singleton()->process(1.0);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(-32.0));
		scene.band->set_autoscroll(0.0);
		SceneTree::get_singleton()->process(1.0);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(-32.0));
	}
	SUBCASE("It goes on while the band is hidden") {
		scene.band->set_autoscroll(10.0);
		scene.band->hide();
		SceneTree::get_singleton()->process(1.0);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(10.0));
	}
	SUBCASE("A paused game stops it") {
		scene.band->set_autoscroll(10.0);
		SceneTree::get_singleton()->set_pause(true);
		SceneTree::get_singleton()->process(1.0);
		SceneTree::get_singleton()->set_pause(false);
		CHECK(scene.band->get_scroll_offset() == doctest::Approx(0.0));
	}
}

TEST_CASE("[SceneTree][TexturePath2D] A scrolling band keeps its triangles and moves only the texture") {
	const Ref<Curve2D> curve = make_curve({ Vector2(0, 0), Vector2(100, 0), Vector2(100, 100), Vector2(0, 100), Vector2(0, 0) });
	BandScene scene(curve, 30.0);
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	scene.draw();
	CHECK(scene.band->get_scrolled_uvs().is_empty());

	// Over the end of a tile and back.
	for (const double offset : { 20.0, 35.0, -4.0 }) {
		scene.band->set_scroll_offset(offset);
		scene.draw();
	}
	BandScene fresh(curve, 30.0);
	fresh.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	fresh.band->set_scroll_offset(-4.0);
	const LineBuilder expected = fresh.build();
	const Vector<Vector2> uvs = scene.band->get_scrolled_uvs();
	REQUIRE(uvs.size() == expected.uvs.size());
	real_t difference = 0.0;
	for (int i = 0; i < uvs.size(); i++) {
		difference = MAX(difference, uvs[i].distance_to(expected.uvs[i]));
	}
	CHECK(difference < 0.0001);

	// Another shape shows at once, also when the band scrolls in the same frame.
	scene.band->set_width(40.0);
	scene.band->set_scroll_offset(5.0);
	CHECK(scene.build().vertices[0].distance_to(expected.vertices[0]) > 1.0);
	CHECK(scene.band->get_scrolled_uvs().is_empty());
}

TEST_CASE("[SceneTree][TexturePath2D] Another size of the picture in the texture gives other tiles") {
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	Ref<PlaceholderTexture2D> texture = make_texture(Size2(20, 20));
	scene.band->set_texture(texture);
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	scene.draw();
	scene.band->connect("draw", callable_mp_static(&count_draw));

	// 20 pixels per tile: only the proportions count.
	draw_count = 0;
	texture->set_size(Size2(40, 40));
	scene.draw();
	CHECK(draw_count == 0);

	SUBCASE("The band stands still") {
		texture->set_size(Size2(40, 20));
		scene.draw();
		CHECK(draw_count == 1);
	}
	SUBCASE("The band scrolls") {
		for (int i = 1; i <= 3; i++) {
			scene.band->set_scroll_offset(i);
			scene.draw();
		}
		CHECK_FALSE(scene.band->get_scrolled_uvs().is_empty());
		texture->set_size(Size2(40, 20));
		scene.band->set_scroll_offset(4.0);
		scene.draw();
		CHECK(scene.band->get_scrolled_uvs().is_empty());
	}
}

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][TexturePath2D] In the editor the belt stands still") { // REQ-15
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	Engine::get_singleton()->set_editor_hint(true);
	SUBCASE("The speed is set") {
		scene.band->set_autoscroll(10.0);
	}
	SUBCASE("A scene with a speed is opened") {
		scene.path->remove_child(scene.band);
		scene.band->set_autoscroll(10.0);
		scene.path->add_child(scene.band);
	}
	Engine::get_singleton()->set_editor_hint(false);

	SceneTree::get_singleton()->process(1.0);
	CHECK(scene.band->get_autoscroll() == 10.0);
	CHECK(scene.band->get_scroll_offset() == 0.0);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][TexturePath2D] Box and belt have the same speed") { // REQ-13
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	PathFollow2D *box = memnew(PathFollow2D);
	box->set_cubic_interpolation_enabled(false); // It would move the box a little between two baked points.
	scene.path->add_child(box);

	box->set_progress(30.0);
	const double place_before = Math::fposmod(scene.build().uvs[0].x + box->get_position().x / 20.0, 1.0);
	scene.band->set_scroll_offset(17.0);
	box->set_progress(30.0 + scene.band->get_scroll_offset());
	const double place_after = Math::fposmod(scene.build().uvs[0].x + box->get_position().x / 20.0, 1.0);
	CHECK(place_after == doctest::Approx(place_before));
}

TEST_CASE("[SceneTree][TexturePath2D] The belt is exact after 10 hours") { // REQ-14
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	scene.band->set_scroll_offset(7.0);
	const LineBuilder start = scene.build();
	scene.band->set_scroll_offset(64.0 * 3600.0 * 10.0 + 7.0); // A whole number of tiles later.
	const LineBuilder later = scene.build();

	REQUIRE(start.uvs.size() == later.uvs.size());
	real_t difference = 0.0;
	for (int i = 0; i < start.uvs.size(); i++) {
		difference = MAX(difference, start.uvs[i].distance_to(later.uvs[i]));
	}
	CHECK(difference < 0.0001);
}

TEST_CASE("[SceneTree][TexturePath2D] Without a line nothing is drawn and a warning tells why") { // REQ-21
	ErrorDetector errors;
	BandScene scene(Ref<Curve2D>{});

	SUBCASE("No curve") {
	}
	SUBCASE("One point") {
		scene.path->set_curve(make_curve({ Vector2(10, 10) }));
	}
	SUBCASE("No length") {
		scene.path->set_curve(make_curve({ Vector2(10, 10), Vector2(10, 10) }));
	}
	SUBCASE("The parent is no path") {
		scene.path->set_curve(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
		CHECK(scene.band->get_configuration_warnings().is_empty());
		scene.band->reparent(SceneTree::get_singleton()->get_root());
	}

	scene.draw();
	LineBuilder builder;
	CHECK_FALSE(scene.band->build_line(builder));
	CHECK(scene.band->get_configuration_warnings().size() == 1);
	CHECK_FALSE(errors.has_error);
	if (scene.band->get_parent() != scene.path) {
		scene.band->reparent(scene.path);
	}
}

#ifdef TOOLS_ENABLED
static int warning_count = 0;

static void count_warning(Node *p_node) {
	warning_count += Object::cast_to<TexturePath2D>(p_node) != nullptr;
}

TEST_CASE("[SceneTree][TexturePath2D] A hidden band renews its warning in the Scene dock") { // REQ-21, REQ-30
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	SceneTree *tree = SceneTree::get_singleton();
	tree->set_edited_scene_root(scene.path);
	scene.band->hide();
	scene.draw();
	CHECK(scene.band->get_configuration_warnings().is_empty());
	tree->connect("node_configuration_warning_changed", callable_mp_static(&count_warning));
	warning_count = 0;

	SUBCASE("The curve is taken away") {
		scene.path->set_curve(Ref<Curve2D>());
	}
	SUBCASE("A point is taken away") {
		scene.path->get_curve()->remove_point(1);
	}
	SUBCASE("The texture is a part of an atlas") {
		Ref<AtlasTexture> part;
		part.instantiate();
		scene.band->set("texture", part); // As the Inspector does it.
	}

	scene.draw();
	CHECK(warning_count > 0);
	CHECK(scene.band->get_configuration_warnings().size() == 1);
	tree->disconnect("node_configuration_warning_changed", callable_mp_static(&count_warning));
	tree->set_edited_scene_root(nullptr);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][TexturePath2D] A number that is not finite changes nothing") { // REQ-22
	TexturePath2D *band = memnew(TexturePath2D);
	band->set_scroll_offset(3.0);
	band->set_autoscroll(4.0);
	band->set_width(-5.0);
	CHECK(band->get_width() == 0.0);

	for (const double value : { Math::NaN, Math::INF, -Math::INF }) {
		ErrorDetector errors;
		ERR_PRINT_OFF;
		band->set_scroll_offset(value);
		CHECK(errors.has_error);
		errors.clear();
		band->set_autoscroll(value);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
	}
	CHECK(band->get_scroll_offset() == 3.0);
	CHECK(band->get_autoscroll() == 4.0);
	memdelete(band);
}

TEST_CASE("[SceneTree][TexturePath2D] A width that is not finite changes nothing") { // REQ-22
	TexturePath2D *band = memnew(TexturePath2D);
	band->set_width(30.0);

	for (const double value : { Math::NaN, Math::INF, -Math::INF }) {
		ErrorDetector errors;
		ERR_PRINT_OFF;
		band->set("width", value); // As a script does it, through the binding of Line2D.
		ERR_PRINT_ON;
		CHECK(errors.has_error);
	}
	CHECK(band->get_width() == 30.0);
	memdelete(band);
}

TEST_CASE("[SceneTree][TexturePath2D] Many changes build the band once, a hidden band is not built") { // REQ-25
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->connect("draw", callable_mp_static(&count_draw));
	const Ref<Curve2D> curve = scene.path->get_curve();

	draw_count = 0;
	for (int i = 0; i < 10; i++) {
		curve->set_point_position(1, Vector2(100, i));
		scene.band->set_scroll_offset(i);
	}
	scene.draw();
	CHECK(draw_count == 1);

	draw_count = 0;
	scene.band->hide();
	curve->set_point_position(1, Vector2(50, 0));
	scene.draw();
	CHECK(draw_count == 0);
	CHECK(scene.band->get_points()[scene.band->get_point_count() - 1].is_equal_approx(Vector2(100, 9)));

	scene.band->show();
	scene.draw();
	CHECK(draw_count == 1);
	CHECK(scene.band->get_points()[scene.band->get_point_count() - 1].is_equal_approx(Vector2(50, 0)));
}

TEST_CASE("[SceneTree][TexturePath2D] A Line2D keeps its texture coordinates") { // REQ-29
	Line2D *line = memnew(Line2D);
	line->set_width(30.0);
	line->set_texture_mode(Line2D::LINE_TEXTURE_TILE);
	line->set_points({ Vector2(0, 0), Vector2(100, 0), Vector2(100, 100), Vector2(0, 100) });
	line->set_closed(true);

	LineBuilder builder;
	REQUIRE(line->build_line(builder));
	real_t min_u = 0.0;
	real_t max_u = 0.0;
	get_u_range(builder, min_u, max_u);
	CHECK(min_u == doctest::Approx(0.0));
	// Not a whole number: a line does not fit its tiles.
	CHECK(max_u == doctest::Approx(400.0 / 30.0).epsilon(0.0001));
	memdelete(line);
}

TEST_CASE("[SceneTree][TexturePath2D] A part of an atlas gives a warning") { // REQ-30
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	scene.band->set_texture(make_texture(Size2(16, 16)));
	CHECK(scene.band->get_configuration_warnings().is_empty());

	Ref<AtlasTexture> part;
	part.instantiate();
	part->set_atlas(make_texture(Size2(64, 64)));
	part->set_region(Rect2(0, 0, 16, 16));
	scene.band->set_texture(part);
	CHECK(scene.band->get_configuration_warnings().size() == 1);
}

#ifdef DEBUG_ENABLED
TEST_CASE("[SceneTree][TexturePath2D] A click on the band selects it") { // REQ-23
	BandScene scene(make_curve({ Vector2(0, 0), Vector2(100, 0) }));
	CHECK(scene.band->_edit_is_selected_on_click(Vector2(50, 9), 0.0));
	CHECK_FALSE(scene.band->_edit_is_selected_on_click(Vector2(50, 15), 0.0));
}
#endif // DEBUG_ENABLED

} // namespace TestTexturePath2D
