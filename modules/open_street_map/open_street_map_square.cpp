/**************************************************************************/
/*  open_street_map_square.cpp                                            */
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

#include "open_street_map_square.h"

#include "open_street_map_2d.h" // For the names of the categories.

#ifdef CLIPPER2_ENABLED
#include <thirdparty/clipper2/include/clipper2/clipper.h>
#include <thirdparty/misc/polypartition.h>

#include <algorithm>

using namespace Clipper2Lib;

// Shapes are cut and joined in whole millimeters from the corner of the square.
static constexpr double UNITS_PER_METER = 1000.0;
static constexpr double ARC_TOLERANCE = 0.03 * UNITS_PER_METER;
static constexpr double MITER_LIMIT = 2.0;

static Path64 _get_square_path(const OpenStreetMapData &p_data, const OpenStreetMapRing &p_ring, const Vector2i &p_square) {
	const double left = double(p_square.x) * OpenStreetMapSquareBuilder::SQUARE_SIZE;
	const double top = double(p_square.y) * OpenStreetMapSquareBuilder::SQUARE_SIZE;
	Path64 path;
	path.reserve(p_ring.point_count);
	for (int i = 0; i < p_ring.point_count; i++) {
		const Vector2 &point = p_data.points[p_ring.first_point + i];
		path.emplace_back((point.x - left) * UNITS_PER_METER, (point.y - top) * UNITS_PER_METER);
	}
	return path;
}

static void _append_paths(Paths64 &r_paths, const Paths64 &p_more) {
	r_paths.insert(r_paths.end(), p_more.begin(), p_more.end());
}

static Paths64 _inflate_paths(const Paths64 &p_paths, double p_distance, JoinType p_join, EndType p_end) {
	if (p_paths.empty() || p_distance < 1.0) {
		return Paths64();
	}
	return InflatePaths(p_paths, p_distance, p_join, p_end, MITER_LIMIT, ARC_TOLERANCE);
}

static void _add_tree_polygon(TPPLPolyList &r_polygons, const PolyPath64 &p_item) {
	TPPLPoly polygon;
	polygon.Init(p_item.Polygon().size());
	int count = 0;
	for (const Point64 &point : p_item.Polygon()) {
		polygon[count++] = Vector2(point.x / UNITS_PER_METER, point.y / UNITS_PER_METER);
	}
	polygon.SetOrientation(p_item.IsHole() ? TPPL_ORIENTATION_CW : TPPL_ORIENTATION_CCW);
	polygon.SetHole(p_item.IsHole());
	r_polygons.push_back(polygon);
}

// One border with its holes at a time, so a shape that fails takes no other with it.
static bool _triangulate_tree(const PolyPath64 &p_parent, TPPLPolyList &r_triangles) {
	bool filled = true;
	for (size_t i = 0; i < p_parent.Count(); i++) {
		const PolyPath64 &border = *p_parent[i];
		TPPLPolyList polygons;
		_add_tree_polygon(polygons, border);
		for (size_t j = 0; j < border.Count(); j++) {
			_add_tree_polygon(polygons, *border[j]);
			filled = _triangulate_tree(*border[j], r_triangles) && filled; // Islands in the hole.
		}
		TPPLPartition partition;
		TPPLPolyList triangles;
		if (!partition.Triangulate_EC(&polygons, &triangles)) {
			triangles.clear();
			if (!partition.Triangulate_MONO(&polygons, &triangles)) {
				filled = false;
				continue;
			}
		}
		for (const TPPLPoly &triangle : triangles) {
			r_triangles.push_back(triangle);
		}
	}
	return filled;
}

// What the shapes of one rule cover in one square.
struct SquareRuleShapes {
	Paths64 areas; // Borders run one way, holes the other way.
	Paths64 lines;

	void add(const OpenStreetMapData &p_data, const OpenStreetMapFeature &p_feature, const Vector2i &p_square, const Rect64 &p_cut);
	void get_parts(double p_width, double p_outline_width, Paths64 &r_fill, Paths64 &r_outline) const;
};

void SquareRuleShapes::add(const OpenStreetMapData &p_data, const OpenStreetMapFeature &p_feature, const Vector2i &p_square, const Rect64 &p_cut) {
	for (int i = 0; i < p_feature.ring_count; i++) {
		Path64 path = _get_square_path(p_data, p_data.rings[p_feature.first_ring + i], p_square);
		if (p_feature.type == OpenStreetMap::FEATURE_TYPE_LINE) {
			_append_paths(lines, RectClipLines(p_cut, path));
			continue;
		}
		for (Path64 &part : RectClip(p_cut, path)) {
			if (IsPositive(part) != (i == 0)) {
				std::reverse(part.begin(), part.end());
			}
			areas.push_back(std::move(part));
		}
	}
}

void SquareRuleShapes::get_parts(double p_width, double p_outline_width, Paths64 &r_fill, Paths64 &r_outline) const {
	const Paths64 line_fill = _inflate_paths(lines, p_width * 0.5, JoinType::Round, EndType::Round);
	r_fill = areas;
	_append_paths(r_fill, line_fill);
	r_fill = Union(r_fill, FillRule::NonZero);
	if (p_outline_width < 1.0) {
		return;
	}

	// The edge of a line lies outside of everything that is filled, so streets of one kind join without a line between them.
	r_outline = Difference(_inflate_paths(lines, p_width * 0.5 + p_outline_width, JoinType::Round, EndType::Round), r_fill, FillRule::NonZero);

	// The edge of an area lies on its border, so houses that touch keep a line between them. A street that enters an area opens it.
	Paths64 borders = _inflate_paths(areas, p_outline_width * 0.5, JoinType::Miter, EndType::Joined);
	if (!borders.empty()) {
		borders = Difference(borders, line_fill, FillRule::NonZero);
		// Cut out instead of drawn over, so a color with alpha never lies on another one of its rule.
		r_fill = Difference(r_fill, borders, FillRule::NonZero);
		_append_paths(r_outline, borders);
	}
}

// Appends the part of `p_paths` that lies in the square.
static void _add_color_run(const Paths64 &p_paths, const Rect64 &p_square_rect, const Vector2 &p_corner, const Color &p_color, OpenStreetMapColorRun p_run, OpenStreetMapSquare &r_square, PackedVector2Array &r_vertices, PackedColorArray &r_colors, PackedInt32Array &r_indices) {
	if (p_paths.empty()) {
		return;
	}
	PolyTree64 tree;
	Clipper64 clipper;
	clipper.AddSubject(p_paths);
	clipper.AddClip(Paths64{ p_square_rect.AsPath() });
	clipper.Execute(ClipType::Intersection, FillRule::NonZero, tree);

	TPPLPolyList triangles;
	if (!_triangulate_tree(tree, triangles)) {
		WARN_PRINT(vformat("A shape of the OpenStreetMap could not be filled in the square %d, %d.", r_square.x, r_square.y));
	}
	if (triangles.is_empty()) {
		return;
	}

	p_run.first_vertex = r_vertices.size();
	HashMap<Vector2, int32_t> places;
	for (const TPPLPoly &triangle : triangles) {
		for (int i = 0; i < 3; i++) {
			const Vector2 &point = triangle[i];
			int32_t *place = places.getptr(point);
			if (!place) {
				place = &places.insert(point, r_vertices.size())->value;
				r_vertices.push_back(p_corner + point);
				r_colors.push_back(p_color);
			}
			r_indices.push_back(*place);
		}
	}
	p_run.vertex_count = r_vertices.size() - p_run.first_vertex;
	r_square.color_runs.push_back(p_run);
}
#endif // CLIPPER2_ENABLED

void OpenStreetMapSquare::set_colors(const LocalVector<Color> &p_colors) {
	ERR_FAIL_COND(p_colors.size() != color_runs.size());
	if (mesh.is_null()) {
		return;
	}
	// The color is the only attribute of these meshes: 4 bytes for each point, as RenderingServer packs them.
	Vector<uint8_t> bytes;
	bytes.resize(mesh->surface_get_array_len(0) * 4);
	uint8_t *write = bytes.ptrw();
	for (uint32_t i = 0; i < color_runs.size(); i++) {
		const Color &color = p_colors[i];
		const uint8_t packed[4] = {
			uint8_t(CLAMP(color.r * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(color.g * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(color.b * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(color.a * 255.0, 0.0, 255.0)),
		};
		for (int j = 0; j < color_runs[i].vertex_count; j++) {
			memcpy(write + (color_runs[i].first_vertex + j) * 4, packed, 4);
		}
	}
	mesh->surface_update_attribute_region(0, 0, bytes);
}

Vector2i OpenStreetMapSquareBuilder::get_square_at(const Vector2 &p_position) {
	return Vector2i((p_position / SQUARE_SIZE).floor());
}

Rect2 OpenStreetMapSquareBuilder::get_square_rect(const Vector2i &p_square) {
	return Rect2(Vector2(p_square) * SQUARE_SIZE, Vector2(SQUARE_SIZE, SQUARE_SIZE));
}

int OpenStreetMapSquareBuilder::get_category(const Ref<OpenStreetMapStyleRule> &p_rule, bool p_outline) {
	if (!p_outline) {
		return OpenStreetMapStyle::get_rule_category(p_rule);
	}
	if (p_rule->get_tag_key() == "highway") {
		return OpenStreetMap2D::COLOR_CATEGORY_ROAD_OUTLINES;
	}
	return p_rule->get_tag_key() == "building" ? int(OpenStreetMap2D::COLOR_CATEGORY_BUILDING_OUTLINES) : -1;
}

void OpenStreetMapSquareBuilder::build(OpenStreetMapSquare &r_square) const {
	r_square.mesh.unref();
	r_square.color_runs.clear();
#ifdef CLIPPER2_ENABLED
	const Vector2i place(r_square.x, r_square.y);
	const Rect2 square_rect = get_square_rect(place);
	LocalVector<Shape> found;
	const LocalVector<int32_t> *touching = squares.getptr(place);
	if (touching) {
		for (int32_t index : *touching) {
			found.push_back(shapes[index]);
		}
	}
	for (int32_t index : large_shapes) {
		if (shapes[index].bounds.intersects(square_rect, true)) {
			found.push_back(shapes[index]);
		}
	}
	found.sort();

	const OpenStreetMapData &data = map->get_map_data();
	const int64_t size = SQUARE_SIZE * UNITS_PER_METER;
	const Rect64 rect(0, 0, size, size);
	PackedVector2Array vertices;
	PackedColorArray colors;
	PackedInt32Array indices;
	for (uint32_t i = 0; i < found.size();) {
		OpenStreetMapColorRun run;
		run.rule = found[i].rule;
		const Ref<OpenStreetMapStyleRule> &rule = style->get_rule_list()[run.rule];
		const double width = rule->get_width() * UNITS_PER_METER;
		const double outline_width = rule->get_outline_width() * UNITS_PER_METER;

		// Cut so far outside that the new ends and borders, with their edge, are not seen in the square.
		const int64_t margin = width * 0.5 + outline_width + UNITS_PER_METER;
		const Rect64 cut(-margin, -margin, size + margin, size + margin);
		SquareRuleShapes rule_shapes;
		for (; i < found.size() && found[i].rule == run.rule; i++) {
			rule_shapes.add(data, data.features[found[i].feature], place, cut);
		}
		Paths64 fill;
		Paths64 outline;
		rule_shapes.get_parts(width, outline_width, fill, outline);

		run.outline = true;
		run.category = categories[run.rule * 2 + 1];
		_add_color_run(outline, rect, square_rect.position, rule->get_outline_color(), run, r_square, vertices, colors, indices);
		run.outline = false;
		run.category = categories[run.rule * 2];
		_add_color_run(fill, rect, square_rect.position, rule->get_color(), run, r_square, vertices, colors, indices);
	}
	if (indices.is_empty()) {
		return;
	}

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = indices;
	r_square.mesh.instantiate();
	r_square.mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
#else
	ERR_FAIL_MSG("An OpenStreetMap can only be drawn by a build with Clipper2.");
#endif // CLIPPER2_ENABLED
}

OpenStreetMapSquareBuilder::OpenStreetMapSquareBuilder(const Ref<OpenStreetMap> &p_map, const Ref<OpenStreetMapStyle> &p_style) :
		map(p_map), style(p_style) {
	constexpr real_t MAX_SQUARES = 64;
	constexpr real_t MAX_DISTANCE = 1e8; // Meters, more than twice around the earth. Damaged data can hold any number.

	for (const Ref<OpenStreetMapStyleRule> &rule : style->get_rule_list()) {
		categories.push_back(rule.is_valid() ? get_category(rule, false) : -1);
		categories.push_back(rule.is_valid() ? get_category(rule, true) : -1);
	}

	const OpenStreetMapData &data = map->get_map_data();
	const OpenStreetMapStyle::Matcher matcher(**style, data);
	for (uint32_t i = 0; i < data.features.size(); i++) {
		const OpenStreetMapFeature &feature = data.features[i];
		if (feature.type == OpenStreetMap::FEATURE_TYPE_POINT) {
			continue;
		}
		Shape shape;
		shape.feature = i;
		shape.rule = matcher.get_rule(data, feature);
		if (shape.rule < 0) {
			continue;
		}
		const OpenStreetMapRing &ring = data.rings[feature.first_ring]; // Holes lie inside of it.
		shape.bounds.position = data.points[ring.first_point];
		for (int j = 1; j < ring.point_count; j++) {
			shape.bounds.expand_to(data.points[ring.first_point + j]);
		}
		const Ref<OpenStreetMapStyleRule> &rule = style->get_rule_list()[shape.rule];
		const real_t line_width = feature.type == OpenStreetMap::FEATURE_TYPE_LINE ? rule->get_width() * 0.5f : 0.0f;
		shape.bounds = shape.bounds.grow(line_width + rule->get_outline_width());
		const Vector2 end = shape.bounds.get_end();
		if (!(MIN(shape.bounds.position.x, shape.bounds.position.y) > -MAX_DISTANCE && MAX(end.x, end.y) < MAX_DISTANCE)) {
			continue;
		}

		const int32_t index = shapes.size();
		bounds = index == 0 ? shape.bounds : bounds.merge(shape.bounds);
		shapes.push_back(shape);
		const Vector2i first = get_square_at(shape.bounds.position);
		const Vector2i last = get_square_at(end);
		if (real_t(last.x - first.x + 1) * real_t(last.y - first.y + 1) > MAX_SQUARES) {
			large_shapes.push_back(index);
			continue;
		}
		for (int y = first.y; y <= last.y; y++) {
			for (int x = first.x; x <= last.x; x++) {
				squares[Vector2i(x, y)].push_back(index);
			}
		}
	}
}
