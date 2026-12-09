/**************************************************************************/
/*  tile_map_path_graph_style.h                                           */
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
#include "core/math/vector2.h"
#include "scene/main/canvas_item.h"

// truely-godot-engine: one look for the path graph in the TileMap editor overlay and the TileSet paint view (#785).
// Green is walkable, red is blocked: for cells, exits and corners. Every shape has a 1 px black outline.
namespace TileMapPathGraphStyle {

inline Color get_walkable_color() {
	return Color(0.1, 0.85, 0.2);
}

inline Color get_blocked_color() {
	return Color(0.95, 0.1, 0.1);
}

inline Color get_outline_color() {
	return Color(0, 0, 0);
}

// The width of exit stems; bars are 1.5 times as wide.
inline real_t get_line_width(real_t p_scale) {
	return 3.5 * p_scale;
}

inline real_t get_outline_width(real_t p_scale) {
	return 1 * p_scale;
}

// An exit from p_from to p_to (screen space): an arrow for an open exit, a stem with a bar across the edge for a closed one.
inline void draw_exit(CanvasItem *p_canvas_item, const Vector2 &p_from, const Vector2 &p_to, bool p_open, real_t p_scale) {
	const real_t width = get_line_width(p_scale);
	const real_t outline = get_outline_width(p_scale);
	const Vector2 direction = (p_to - p_from).normalized();
	const Color color = p_open ? get_walkable_color() : get_blocked_color();
	// Each pass draws all lines of the exit: first the black ones, wider by the outline on each side, then the colored ones.
	for (int pass = 0; pass < 2; pass++) {
		const bool is_outline = pass == 0;
		const Color line_color = is_outline ? get_outline_color() : color;
		const real_t extra = is_outline ? 2 * outline : 0;
		if (p_open) {
			const Vector2 head = -direction * 6 * p_scale;
			p_canvas_item->draw_line(p_from, p_to, line_color, width + extra);
			p_canvas_item->draw_line(p_to, p_to + head.rotated(real_t(Math::PI / 6)), line_color, width + extra);
			p_canvas_item->draw_line(p_to, p_to + head.rotated(real_t(-Math::PI / 6)), line_color, width + extra);
		} else {
			const Vector2 bar = direction.orthogonal() * 5 * p_scale;
			p_canvas_item->draw_line(p_from, p_to, line_color, width + extra);
			p_canvas_item->draw_line(p_to - bar, p_to + bar, line_color, width * 1.5f + extra);
		}
	}
}

} // namespace TileMapPathGraphStyle
