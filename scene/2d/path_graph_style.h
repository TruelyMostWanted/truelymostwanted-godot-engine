/**************************************************************************/
/*  path_graph_style.h                                                    */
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

#include "core/math/color.h"
#include "core/math/math_funcs.h"
#include "core/math/transform_2d.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "scene/main/canvas_item.h"

// truely-godot-engine: one look for the path graph in the TileMap editor overlay and the TileSet paint view (#785),
// and for PathGraph2D (#933).
// Green is walkable, red is blocked: for cells, exits and corners. Every shape has a 1 px black outline.
namespace TileMapPathGraphStyle {

inline Color get_walkable_color() {
	return Color(0.1, 0.85, 0.2);
}

// Walkable, but it costs more: a point of PathGraph2D with a weight above 1.
inline Color get_slow_color() {
	return Color(0.04, 0.49, 0.11);
}

inline Color get_blocked_color() {
	return Color(0.95, 0.1, 0.1);
}

inline Color get_outline_color() {
	return Color(0, 0, 0);
}

// All sizes follow the tile as it is on screen (tile size times editor zoom, p_tile_px), each between a readable
// minimum and maximum, so exits fit a 16 px tile and do not get lost on a 64 px one or at 200 % zoom (#785).
inline real_t get_size_for_tile(real_t p_tile_px, real_t p_factor, real_t p_min, real_t p_max, real_t p_scale) {
	return CLAMP(p_tile_px * p_factor, p_min, p_max) * p_scale;
}

// The width of exit stems; bars are 1.25 times as wide.
inline real_t get_line_width(real_t p_tile_px, real_t p_scale) {
	return get_size_for_tile(p_tile_px, 0.05, 1.5, 4, p_scale);
}

// The outline stays 1 px (editor scale) at every zoom.
inline real_t get_outline_width(real_t p_scale) {
	return 1 * p_scale;
}

// How the exits of a cell are drawn. The value is the editor setting editors/tiles_editor/path_graph_exit_style.
enum ExitStyle {
	EXIT_STYLE_ARROWS, // An arrow for an open exit, a stem with a bar for a closed one.
	EXIT_STYLE_EDGES, // The border towards the neighbor: green if open, red if closed.
	EXIT_STYLE_POINTS, // One dot per direction: green if open, red if closed.
	EXIT_STYLE_MAX,
};

inline const char *get_exit_style_setting() {
	return "editors/tiles_editor/path_graph_exit_style";
}

inline ExitStyle get_exit_style_from_value(int p_value) {
	return (p_value >= 0 && p_value < EXIT_STYLE_MAX) ? ExitStyle(p_value) : EXIT_STYLE_ARROWS;
}

// Arrows and bars merge into blobs on tiles smaller than this on screen, so the Arrows style draws no exits there.
// Edges and Points stay readable at any size (#785).
inline constexpr real_t ARROWS_MIN_TILE_PX = 12;

inline bool is_exit_drawn(ExitStyle p_style, real_t p_tile_px) {
	return p_style != EXIT_STYLE_ARROWS || p_tile_px >= ARROWS_MIN_TILE_PX;
}

// The tile as it is on screen: the TileSet tile size times the scale of the transform, the smaller side.
// The size is converted to float first: Vector2i * Vector2 would truncate a 0.5 zoom to 0 (#785).
inline real_t get_tile_px(const Vector2i &p_tile_size, const Transform2D &p_transform) {
	const Vector2 tile_size = Vector2(p_tile_size) * p_transform.get_scale().abs();
	return MIN(tile_size.x, tile_size.y);
}

// The Edges segment of a cell towards one neighbor, a little inside the cell, in the space of p_center. Straight neighbors
// get a segment along the border, diagonal ones (both axes of the direction used) a short tick at the corner, so it
// never leaves the cell.
inline void get_edge_segment(const Vector2 &p_center, const Vector2 &p_to_neighbor, Vector2 &r_from, Vector2 &r_to) {
	const real_t length = p_to_neighbor.length();
	const Vector2 abs_direction = p_to_neighbor.abs();
	const bool is_diagonal = abs_direction.x > length * 0.2f && abs_direction.y > length * 0.2f;
	const Vector2 middle = p_center + p_to_neighbor * (is_diagonal ? 0.38f : 0.45f);
	const Vector2 half = p_to_neighbor.normalized().orthogonal() * (length * (is_diagonal ? 0.1f : 0.3f));
	r_from = middle - half;
	r_to = middle + half;
}

// The exit of a cell towards one neighbor, in screen space. p_center is the cell center and p_to_neighbor the vector
// from there to the neighbor's center. Arrows run from p_arrow_from to p_arrow_to times p_to_neighbor.
inline void draw_exit(CanvasItem *p_canvas_item, ExitStyle p_style, const Vector2 &p_center, const Vector2 &p_to_neighbor, bool p_open, real_t p_tile_px, real_t p_scale, real_t p_arrow_from = 0.15, real_t p_arrow_to = 0.45) {
	if (!is_exit_drawn(p_style, p_tile_px)) {
		return;
	}
	const real_t width = get_line_width(p_tile_px, p_scale);
	const real_t outline = get_outline_width(p_scale);
	const Vector2 direction = p_to_neighbor.normalized();
	const Color color = p_open ? get_walkable_color() : get_blocked_color();

	if (p_style == EXIT_STYLE_POINTS) {
		const Vector2 point = p_center + p_to_neighbor * 0.35f;
		const real_t radius = get_size_for_tile(p_tile_px, 0.06, 1.5, 4, p_scale);
		p_canvas_item->draw_circle(point, radius + outline, get_outline_color());
		p_canvas_item->draw_circle(point, radius, color);
		return;
	}
	if (p_style == EXIT_STYLE_EDGES) {
		// A segment on the edge, a little inside the cell; the neighbor draws its own on its side.
		Vector2 segment_from;
		Vector2 segment_to;
		get_edge_segment(p_center, p_to_neighbor, segment_from, segment_to);
		p_canvas_item->draw_line(segment_from, segment_to, get_outline_color(), width + 2 * outline);
		p_canvas_item->draw_line(segment_from, segment_to, color, width);
		return;
	}

	const Vector2 from = p_center + p_to_neighbor * p_arrow_from;
	const Vector2 to = p_center + p_to_neighbor * p_arrow_to;
	const real_t head_length = get_size_for_tile(p_tile_px, 0.1, 3, 8, p_scale);
	const real_t bar_half_length = get_size_for_tile(p_tile_px, 0.07, 2.5, 6, p_scale);
	// Each pass draws all lines of the exit: first the black ones, wider by the outline on each side, then the colored ones.
	for (int pass = 0; pass < 2; pass++) {
		const bool is_outline = pass == 0;
		const Color line_color = is_outline ? get_outline_color() : color;
		const real_t extra = is_outline ? 2 * outline : 0;
		if (p_open) {
			const Vector2 head = -direction * head_length;
			p_canvas_item->draw_line(from, to, line_color, width + extra);
			p_canvas_item->draw_line(to, to + head.rotated(real_t(Math::PI / 6)), line_color, width + extra);
			p_canvas_item->draw_line(to, to + head.rotated(real_t(-Math::PI / 6)), line_color, width + extra);
		} else {
			const Vector2 bar = direction.orthogonal() * bar_half_length;
			p_canvas_item->draw_line(from, to, line_color, width + extra);
			p_canvas_item->draw_line(to - bar, to + bar, line_color, width * 1.25f + extra);
		}
	}
}

} // namespace TileMapPathGraphStyle
