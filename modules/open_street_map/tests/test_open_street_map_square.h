/**************************************************************************/
/*  test_open_street_map_square.h                                         */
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

#pragma once

#include "../open_street_map_2d.h"
#include "../open_street_map_square.h"

#include "core/math/geometry_2d.h"
#include "tests/test_macros.h"

namespace TestOpenStreetMapSquare {

static void _add_feature(OpenStreetMapData &r_data, OpenStreetMap::FeatureType p_type, const String &p_key, const String &p_value, const Vector<PackedVector2Array> &p_rings) {
	OpenStreetMapFeature feature;
	feature.type = p_type;
	feature.first_ring = r_data.rings.size();
	feature.ring_count = p_rings.size();
	feature.first_tag = r_data.tags.size();
	feature.tag_count = 1;
	for (const PackedVector2Array &points : p_rings) {
		OpenStreetMapRing ring;
		ring.first_point = r_data.points.size();
		ring.point_count = points.size();
		r_data.rings.push_back(ring);
		for (const Vector2 &point : points) {
			r_data.points.push_back(point);
		}
	}
	OpenStreetMapTag tag;
	int64_t places[2] = { r_data.strings.find(p_key), r_data.strings.find(p_value) };
	for (int i = 0; i < 2; i++) {
		if (places[i] < 0) {
			places[i] = r_data.strings.size();
			r_data.strings.push_back(i == 0 ? p_key : p_value);
		}
	}
	tag.key = places[0];
	tag.value = places[1];
	r_data.tags.push_back(tag);
	r_data.features.push_back(feature);
}

static PackedVector2Array _make_box(const Rect2 &p_rect) {
	const Vector2 end = p_rect.get_end();
	return PackedVector2Array({ p_rect.position, Vector2(end.x, p_rect.position.y), end, Vector2(p_rect.position.x, end.y) });
}

static Ref<OpenStreetMapStyleRule> _make_look(const String &p_key, const Color &p_color, float p_width = 4.0, float p_outline_width = 0.0) {
	Ref<OpenStreetMapStyleRule> rule;
	rule.instantiate();
	rule->set_tag_key(p_key);
	rule->set_color(p_color);
	rule->set_width(p_width);
	rule->set_outline_width(p_outline_width);
	return rule;
}

static OpenStreetMapSquare _build(OpenStreetMapData p_data, const TypedArray<OpenStreetMapStyleRule> &p_rules, const Vector2i &p_square = Vector2i()) {
	Ref<OpenStreetMap> map;
	map.instantiate();
	map->fill(p_data, String());
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules(p_rules);
	OpenStreetMapSquare square;
	square.x = p_square.x;
	square.y = p_square.y;
	OpenStreetMapSquareBuilder(map, style).build(square);
	return square;
}

// What is seen at a place, such as "0 fill" or "2 edge" with the place of the rule. "" = nothing.
static String _look_at(const OpenStreetMapSquare &p_square, const Vector2 &p_position) {
	if (p_square.mesh.is_null()) {
		return String();
	}
	const Array arrays = p_square.mesh->surface_get_arrays(0);
	const PackedVector2Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	int seen = -1;
	for (int i = 0; i + 2 < indices.size(); i += 3) {
		if (Geometry2D::is_point_in_triangle(p_position, vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]])) {
			seen = indices[i]; // The last triangle lies on top.
		}
	}
	for (const OpenStreetMapColorRun &run : p_square.color_runs) {
		if (seen >= run.first_vertex && seen < run.first_vertex + run.vertex_count) {
			return itos(run.rule) + (run.outline ? " edge" : " fill");
		}
	}
	return String();
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-6: a courtyard stays empty, a house in it is filled") {
	OpenStreetMapData data;
	const PackedVector2Array border = _make_box(Rect2(20, 20, 100, 100));
	PackedVector2Array hole = _make_box(Rect2(40, 40, 60, 60));
	SUBCASE("The hole runs like the border") {
	}
	SUBCASE("The hole runs the other way") {
		hole.reverse();
	}
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "building", "yes", { border, hole });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "building", "yes", { _make_box(Rect2(60, 60, 20, 20)) });
	const OpenStreetMapSquare square = _build(data, { _make_look("building", Color(1, 0, 0)) });

	CHECK(_look_at(square, Vector2(30, 70)) == "0 fill");
	CHECK(_look_at(square, Vector2(50, 50)) == "");
	CHECK(_look_at(square, Vector2(70, 71)) == "0 fill");
	CHECK(_look_at(square, Vector2(130, 70)) == "");
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-5: a rule further down in the list lies on top") {
	OpenStreetMapData data;
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { { Vector2(10, 100), Vector2(200, 100) } });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "landuse", "forest", { _make_box(Rect2(50, 50, 100, 100)) });
	const Ref<OpenStreetMapStyleRule> forest = _make_look("landuse", Color(0, 1, 0));
	const Ref<OpenStreetMapStyleRule> street = _make_look("highway", Color(1, 1, 0), 8, 1);

	const OpenStreetMapSquare street_on_top = _build(data, { forest, street });
	CHECK(_look_at(street_on_top, Vector2(100, 101)) == "1 fill");
	CHECK(_look_at(street_on_top, Vector2(100, 104.5)) == "1 edge");
	CHECK(_look_at(street_on_top, Vector2(100, 120)) == "0 fill");
	REQUIRE(street_on_top.color_runs.size() == 3);
	int next_vertex = 0;
	for (const OpenStreetMapColorRun &run : street_on_top.color_runs) {
		CHECK(run.first_vertex == next_vertex);
		// The edge of a street belongs to Road Outlines. The fills have none: their rules name no value.
		CHECK(run.category == (run.outline ? int(OpenStreetMap2D::COLOR_CATEGORY_ROAD_OUTLINES) : -1));
		next_vertex += run.vertex_count;
	}
	CHECK(next_vertex == street_on_top.mesh->surface_get_array_len(0));
	CHECK(street_on_top.color_runs[1].outline);
	CHECK_FALSE(street_on_top.color_runs[2].outline);

	const OpenStreetMapSquare forest_on_top = _build(data, { street, forest });
	CHECK(_look_at(forest_on_top, Vector2(100, 101)) == "1 fill");
	CHECK(_look_at(forest_on_top, Vector2(20, 101)) == "0 fill");
}

TEST_CASE("[SceneTree][OpenStreetMap] A line has its width and its edge in meters, with round ends and corners") {
	OpenStreetMapData data;
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { { Vector2(20, 100), Vector2(200, 100), Vector2(200, 200) } });
	const OpenStreetMapSquare square = _build(data, { _make_look("highway", Color(1, 1, 0), 8, 2) });

	for (float side : { -1.0f, 1.0f }) {
		CHECK(_look_at(square, Vector2(100, 100 + side * 3.9f)) == "0 fill");
		CHECK(_look_at(square, Vector2(100, 100 + side * 4.1f)) == "0 edge");
		CHECK(_look_at(square, Vector2(100, 100 + side * 5.9f)) == "0 edge");
		CHECK(_look_at(square, Vector2(100, 100 + side * 6.1f)) == "");
	}
	// The end: a half circle, 4 m and 6 m around the last point.
	CHECK(_look_at(square, Vector2(16.2, 100.1)) == "0 fill");
	CHECK(_look_at(square, Vector2(14.2, 100.1)) == "0 edge");
	CHECK(_look_at(square, Vector2(16.5, 96.5)) == "0 edge");
	CHECK(_look_at(square, Vector2(15.5, 95.5)) == "");
	// The outer corner.
	CHECK(_look_at(square, Vector2(202.6, 97.4)) == "0 fill");
	CHECK(_look_at(square, Vector2(203.5, 96.5)) == "0 edge");
	CHECK(_look_at(square, Vector2(204.5, 95.5)) == "");
}

TEST_CASE("[SceneTree][OpenStreetMap] Streets of one rule join, houses that touch keep a line between them") {
	OpenStreetMapData data;
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { { Vector2(20, 100), Vector2(200, 100) } });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { { Vector2(100, 20), Vector2(100, 200) } });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "highway", "pedestrian", { _make_box(Rect2(150, 90, 40, 20)) });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "building", "yes", { _make_box(Rect2(20, 20, 20, 20)) });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "building", "yes", { _make_box(Rect2(40, 20, 20, 20)) });
	const OpenStreetMapSquare square = _build(data, { _make_look("highway", Color(1, 1, 0), 8, 1), _make_look("building", Color(1, 0, 0), 4, 1) });

	for (float distance : { 3.9f, 4.1f, 4.5f, 5.1f }) {
		CHECK(_look_at(square, Vector2(100 + distance, 100.1)) == "0 fill");
		CHECK(_look_at(square, Vector2(100.1, 100 - distance)) == "0 fill");
	}
	// The street opens the edge of the square it enters.
	CHECK(_look_at(square, Vector2(150.1, 101)) == "0 fill");
	CHECK(_look_at(square, Vector2(150.1, 107)) == "0 edge");
	CHECK(_look_at(square, Vector2(170, 104.5)) == "0 fill");

	CHECK(_look_at(square, Vector2(40.1, 30)) == "1 edge");
	CHECK(_look_at(square, Vector2(39.6, 30)) == "1 edge");
	CHECK(_look_at(square, Vector2(39.4, 30)) == "1 fill");
	CHECK(_look_at(square, Vector2(60.4, 30)) == "1 edge");
	CHECK(_look_at(square, Vector2(60.6, 30)) == "");
}

TEST_CASE("[SceneTree][OpenStreetMap] A feature without a rule and a place are not drawn") {
	OpenStreetMapData data;
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "landuse", "forest", { _make_box(Rect2(50, 50, 100, 100)) });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_POINT, "amenity", "cafe", { { Vector2(100, 100) } });
	const OpenStreetMapSquare square = _build(data, { Ref<OpenStreetMapStyleRule>(), _make_look("amenity", Color(1, 0, 0), 4, 1), _make_look("building", Color(1, 0, 0)) });
	CHECK(square.mesh.is_null());
	CHECK(square.color_runs.is_empty());
}

TEST_CASE("[SceneTree][OpenStreetMap] A rule that is transparent hides what a general rule would draw") {
	OpenStreetMapData data;
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "landuse", "forest", { _make_box(Rect2(20, 20, 50, 50)) });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "landuse", "cemetery", { _make_box(Rect2(100, 20, 50, 50)) });
	const Ref<OpenStreetMapStyleRule> exception = _make_look("landuse", Color(1, 1, 1, 0));
	exception->set_tag_values({ "cemetery" });
	const OpenStreetMapSquare square = _build(data, { _make_look("landuse", Color(0, 1, 0)), exception });

	CHECK(_look_at(square, Vector2(40, 41)) == "0 fill");
	CHECK(_look_at(square, Vector2(120, 41)) == "1 fill");
	const PackedColorArray colors = square.mesh->surface_get_arrays(0)[Mesh::ARRAY_COLOR];
	REQUIRE(square.color_runs.size() == 2);
	CHECK(colors[square.color_runs[0].first_vertex].is_equal_approx(Color(0, 1, 0)));
	for (int i = 0; i < square.color_runs[1].vertex_count; i++) {
		CHECK(colors[square.color_runs[1].first_vertex + i].a == 0.0f);
	}
}

TEST_CASE("[SceneTree][OpenStreetMap] Every square has its part of a long street and of a large forest, in the right order") {
	OpenStreetMapData data;
	// The middle of both lies in other squares than most of what is seen of them.
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { { Vector2(-200, 100), Vector2(900, 100) } });
	_add_feature(data, OpenStreetMap::FEATURE_TYPE_AREA, "landuse", "forest", { _make_box(Rect2(-5000, -5000, 11000, 11000)) });
	const TypedArray<OpenStreetMapStyleRule> rules = { _make_look("landuse", Color(0, 1, 0), 4, 1), _make_look("highway", Color(1, 1, 0), 8, 1) };

	for (int x = -1; x <= 3; x++) {
		const OpenStreetMapSquare square = _build(data, rules, Vector2i(x, 0));
		const Rect2 rect = OpenStreetMapSquareBuilder::get_square_rect(Vector2i(x, 0));
		CHECK(_look_at(square, rect.position + Vector2(100, 101)) == "1 fill");
		CHECK(_look_at(square, rect.position + Vector2(100, 201)) == "0 fill");
		// No edge where the shapes are cut.
		CHECK(_look_at(square, rect.position + Vector2(0.1, 201)) == "0 fill");
		CHECK(_look_at(square, rect.position + Vector2(0.1, 101)) == (x == -1 ? "0 fill" : "1 fill"));
		REQUIRE(square.mesh.is_valid());
		for (const Vector2 &vertex : PackedVector2Array(square.mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX])) {
			CHECK(rect.grow(0.01).has_point(vertex));
		}
	}
	CHECK(_build(data, rules, Vector2i(30, 0)).mesh.is_null());
}

TEST_CASE("[OpenStreetMap] A position belongs to one square of 256 m") {
	CHECK(OpenStreetMapSquareBuilder::get_square_at(Vector2(0, 255.9)) == Vector2i(0, 0));
	CHECK(OpenStreetMapSquareBuilder::get_square_at(Vector2(256, -0.1)) == Vector2i(1, -1));
	CHECK(OpenStreetMapSquareBuilder::get_square_rect(Vector2i(1, -1)) == Rect2(256, -256, 256, 256));
}

} // namespace TestOpenStreetMapSquare
