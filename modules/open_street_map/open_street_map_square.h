/**************************************************************************/
/*  open_street_map_square.h                                              */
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

#include "open_street_map.h"
#include "open_street_map_style.h"

#include "core/templates/hash_map.h"
#include "scene/resources/mesh.h"

// The points of a mesh that share one color: the fill or the edge of one rule.
struct OpenStreetMapColorRun {
	int32_t first_vertex = 0;
	int32_t vertex_count = 0;
	int32_t rule = 0; // The place in the list of the style.
	int8_t category = -1; // An OpenStreetMap2D::ColorCategory, -1 = none.
	bool outline = false;
};

// 256 m of a map, ready to draw. The positions of the mesh are meters from the center of the map.
struct OpenStreetMapSquare {
	int32_t x = 0;
	int32_t y = 0;
	Ref<ArrayMesh> mesh; // Null if nothing is drawn here.
	LocalVector<OpenStreetMapColorRun> color_runs; // From bottom to top.

	// One color per run. Only the colors of the mesh are written, its triangles stay.
	void set_colors(const LocalVector<Color> &p_colors);
};

// Makes the meshes of the squares of one map with one style. Knows no node.
// Sorted once when it is made: make a new one after the map or the style has changed.
class OpenStreetMapSquareBuilder {
	struct Shape {
		int32_t feature = 0;
		int32_t rule = 0;
		Rect2 bounds; // With the edge.

		bool operator<(const Shape &p_other) const { return rule == p_other.rule ? feature < p_other.feature : rule < p_other.rule; }
	};

	Ref<OpenStreetMap> map;
	Ref<OpenStreetMapStyle> style;
	LocalVector<Shape> shapes;
	LocalVector<int8_t> categories; // Of the fill and the edge of each rule, in turn.
	HashMap<Vector2i, LocalVector<int32_t>> squares; // The shapes that touch a square.
	Rect2 bounds;
	LocalVector<int32_t> large_shapes; // These touch so many squares that each square looks for itself.

public:
	static constexpr int SQUARE_SIZE = 256; // Meters.

	static Vector2i get_square_at(const Vector2 &p_position);
	static Rect2 get_square_rect(const Vector2i &p_square);
	// The category of the fill or of the edge of a rule, -1 = none.
	static int get_category(const Ref<OpenStreetMapStyleRule> &p_rule, bool p_outline);

	// Only for a style with the same tags and widths, in the same order.
	void set_style(const Ref<OpenStreetMapStyle> &p_style) { style = p_style; }

	const Rect2 &get_bounds() const { return bounds; } // Of everything that is drawn, in meters.

	// Fills the mesh and the runs of the square at `x` and `y`.
	void build(OpenStreetMapSquare &r_square) const;

	OpenStreetMapSquareBuilder(const Ref<OpenStreetMap> &p_map, const Ref<OpenStreetMapStyle> &p_style);
};
