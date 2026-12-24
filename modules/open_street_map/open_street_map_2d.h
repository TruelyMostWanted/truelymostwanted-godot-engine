/**************************************************************************/
/*  open_street_map_2d.h                                                  */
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

#include "open_street_map_square.h"

#include "scene/2d/node_2d.h"

// Shows a map of a real place in a 2D scene. The squares that come into view are prepared in small steps.
class OpenStreetMap2D : public Node2D {
	GDCLASS(OpenStreetMap2D, Node2D);

	static constexpr int MAX_SQUARES_PER_SIDE = 256; // 65 km in view.
	static inline Ref<OpenStreetMapStyle> default_style; // One for all nodes, made at the first use.

	Ref<OpenStreetMap> map;
	Ref<OpenStreetMapStyle> style;
	float pixels_per_meter = 1.0;

	OpenStreetMapSquareBuilder *builder = nullptr; // Null until the map is seen, and after a change.
	HashMap<Vector2i, OpenStreetMapSquare> squares;
	Rect2i near_squares; // The visible ones and those next to them.
	LocalVector<Vector2i> waiting_squares; // Not prepared yet, the next one is the last.
	LocalVector<bool> hidden_rules; // Too small on the screen, by their place in the style.
	uint32_t style_shape = 0;

	const Ref<OpenStreetMapStyle> &_get_used_style() const;
	uint32_t _get_style_shape() const;
	void _map_changed();
	void _style_changed();
	void _clear_squares();
	bool _update_hidden_rules(float p_pixels_per_meter);
	void _update_square_colors(OpenStreetMapSquare &r_square) const;
	void _draw_map();
	Transform2D _get_map_to_screen() const;
	Rect2 _get_visible_part() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// C++ only: prepares what is in view now. Called once per frame, also while the game is paused.
	void update_view();
	const HashMap<Vector2i, OpenStreetMapSquare> &get_squares() const { return squares; }
	Color get_run_color(const OpenStreetMapColorRun &p_run) const;
	static void free_default_style() { default_style.unref(); }

	void set_map(const Ref<OpenStreetMap> &p_map);
	Ref<OpenStreetMap> get_map() const { return map; }
	void set_style(const Ref<OpenStreetMapStyle> &p_style);
	Ref<OpenStreetMapStyle> get_style() const { return style; }
	void set_pixels_per_meter(float p_pixels_per_meter);
	float get_pixels_per_meter() const { return pixels_per_meter; }

	Vector2 map_to_global(const Vector2 &p_map_position) const;
	Vector2 global_to_map(const Vector2 &p_global_position) const;

	PackedStringArray get_configuration_warnings() const override;

	~OpenStreetMap2D();
};
