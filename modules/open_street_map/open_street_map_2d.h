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
#include "scene/resources/text_paragraph.h"

class CanvasLayer;

// A color that wins over the style, at one node.
struct OpenStreetMapColorOverride {
	uint8_t category = 0;
	Color color;
};

// Shows a map of a real place in a 2D scene. The squares that come into view are prepared in small steps.
class OpenStreetMap2D : public Node2D {
	GDCLASS(OpenStreetMap2D, Node2D);

public:
	enum ColorCategory {
		COLOR_CATEGORY_BACKGROUND,
		COLOR_CATEGORY_MAIN_ROADS,
		COLOR_CATEGORY_SIDE_STREETS,
		COLOR_CATEGORY_PATHS,
		COLOR_CATEGORY_ROAD_OUTLINES,
		COLOR_CATEGORY_BUILDINGS,
		COLOR_CATEGORY_BUILDING_OUTLINES,
		COLOR_CATEGORY_RAILS,
		COLOR_CATEGORY_WATER,
		COLOR_CATEGORY_RIVERS,
		COLOR_CATEGORY_GRASS,
		COLOR_CATEGORY_FOREST,
		COLOR_CATEGORY_FARMLAND,
		COLOR_CATEGORY_SAND,
		COLOR_CATEGORY_BUILT_UP_AREA,
		COLOR_CATEGORY_MAX,
	};

private:
	static constexpr int MAX_SQUARES_PER_SIDE = 256; // 65 km in view.
	static inline Ref<OpenStreetMapStyle> default_style; // One for all nodes, made at the first use.

	Ref<OpenStreetMap> map;
	Ref<OpenStreetMapStyle> style;
	LocalVector<OpenStreetMapColorOverride> color_overrides; // At most one per category.
	float pixels_per_meter = 1.0;
	bool attribution_visible = true;

	OpenStreetMapSquareBuilder *builder = nullptr; // Null until the map is seen, and after a change.
	HashMap<Vector2i, OpenStreetMapSquare> squares; // These are drawn.
	HashMap<Vector2i, OpenStreetMapSquare> next_squares; // After a change, until all that are near are ready.
	bool outdated = false; // `squares` are from before the change, so their rules may not exist any more.
	Rect2i drawn_squares; // `near_squares`, but as the next two it belongs to `squares`.
	Rect2 drawn_bounds;
	Color drawn_background;
	Rect2i near_squares; // The visible ones and those next to them.
	LocalVector<Vector2i> waiting_squares; // Not prepared yet, the next one is the last.
	LocalVector<bool> hidden_rules; // Too small on the screen, by their place in the style.
	uint32_t style_shape = 0;

	CanvasLayer *credit_layer = nullptr; // Made when the credit is shown for the first time.
	Node2D *credit_item = nullptr;
	Ref<TextParagraph> credit_lines;
	String credit_text;
	Rect2 credit_part; // The visible part it was made for. This and the next one in the units of the layer.
	Rect2 credit_rect;
	float credit_scale = 1.0; // Pixels of the viewport per unit of the layer.

	const Ref<OpenStreetMapStyle> &_get_used_style() const;
	uint32_t _get_style_shape() const;
	void _map_changed();
	void _style_changed();
	void _clear_squares();
	void _replace_squares();
	HashMap<Vector2i, OpenStreetMapSquare> &_get_new_squares() { return outdated ? next_squares : squares; }
	bool _update_hidden_rules(float p_pixels_per_meter);
	void _update_square_colors(OpenStreetMapSquare &r_square) const;
	const Color *_find_color_override(int p_category) const;
	void _category_changed(int p_category);
	void _draw_map();
	Transform2D _get_map_to_screen() const;
	Rect2 _get_visible_part() const;

	String _get_credit_text() const;
	bool _is_credit_shown_by_another(const Rect2 &p_part) const;
	void _update_credit();
	void _draw_credit();

protected:
	void _notification(int p_what);
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	static void _bind_methods();

public:
	// C++ only: prepares what is in view now. Called once per frame, also while the game is paused.
	void update_view();
	// The ones that are drawn. After a change these are the old ones, until the new ones are ready.
	const HashMap<Vector2i, OpenStreetMapSquare> &get_squares() const { return squares; }
	Color get_run_color(const OpenStreetMapColorRun &p_run) const;
	// In pixels of the viewport, as of the last update_view(). Empty if this node shows no credit.
	Rect2 get_credit_rect() const { return Rect2(credit_rect.position * credit_scale, credit_rect.size * credit_scale); }
	static void free_default_style() { default_style.unref(); }

	void set_map(const Ref<OpenStreetMap> &p_map);
	Ref<OpenStreetMap> get_map() const { return map; }
	void set_style(const Ref<OpenStreetMapStyle> &p_style);
	Ref<OpenStreetMapStyle> get_style() const { return style; }
	void set_pixels_per_meter(float p_pixels_per_meter);
	float get_pixels_per_meter() const { return pixels_per_meter; }
	void set_attribution_visible(bool p_attribution_visible) { attribution_visible = p_attribution_visible; }
	bool is_attribution_visible() const { return attribution_visible; }

	void set_color_override(ColorCategory p_category, const Color &p_color);
	void clear_color_override(ColorCategory p_category);
	bool has_color_override(ColorCategory p_category) const;
	Color get_category_color(ColorCategory p_category) const;

	Vector2 map_to_global(const Vector2 &p_map_position) const;
	Vector2 global_to_map(const Vector2 &p_global_position) const;

	PackedStringArray get_configuration_warnings() const override;

	~OpenStreetMap2D();
};

VARIANT_ENUM_CAST(OpenStreetMap2D::ColorCategory);
