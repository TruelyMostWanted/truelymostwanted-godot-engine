/**************************************************************************/
/*  test_open_street_map_2d_colors.h                                      */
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

#include "test_open_street_map_2d.h"

namespace TestOpenStreetMap2D {

static bool _is_saved(const OpenStreetMap2D *p_node, const String &p_property) {
	List<PropertyInfo> properties;
	p_node->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_property) {
			return property.usage & PROPERTY_USAGE_STORAGE;
		}
	}
	FAIL("There is no property ", p_property);
	return false;
}

static int _get_category(const String &p_key, const PackedStringArray &p_values) {
	const Ref<OpenStreetMapStyleRule> rule = _make_street(p_values, 5);
	rule->set_tag_key(p_key);
	return OpenStreetMapStyle::get_rule_category(rule);
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-28: a property changes the color of one kind of thing, off means that the style decides") {
	Screen screen;
	screen.node->set_map(_make_map());
	screen.show();
	const Color of_style = screen.get_color(16); // Main roads.
	const Color of_buildings = screen.get_color(17);
	CHECK(screen.node->get("color_overrides/main_roads") == Variant());
	CHECK_FALSE(_is_saved(screen.node, "color_overrides/main_roads"));

	screen.node->set("color_overrides/main_roads", Color(0, 0, 1));
	CHECK(screen.get_color(16) == Color(0, 0, 1));
	CHECK(screen.get_color(17) == of_buildings);
	CHECK(screen.node->get("color_overrides/main_roads") == Variant(Color(0, 0, 1)));
	CHECK(screen.node->has_color_override(OpenStreetMap2D::COLOR_CATEGORY_MAIN_ROADS));
	CHECK(_is_saved(screen.node, "color_overrides/main_roads"));
	CHECK_FALSE(_is_saved(screen.node, "color_overrides/buildings"));

	bool valid = true;
	screen.node->set("color_overrides/main_roads", 5, &valid);
	CHECK_FALSE(valid);
	CHECK(screen.get_color(16) == Color(0, 0, 1));

	screen.node->set("color_overrides/main_roads", Variant());
	CHECK(screen.get_color(16) == of_style);
	CHECK_FALSE(screen.node->has_color_override(OpenStreetMap2D::COLOR_CATEGORY_MAIN_ROADS));
	CHECK_FALSE(_is_saved(screen.node, "color_overrides/main_roads"));
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-28: the first known value of a rule names its category") {
	CHECK(_get_category("highway", { "raceway", "service", "primary" }) == OpenStreetMap2D::COLOR_CATEGORY_SIDE_STREETS);
	CHECK(_get_category("landuse", { "cemetery" }) == OpenStreetMap2D::COLOR_CATEGORY_GRASS);
	CHECK(_get_category("landuse", { "basin" }) == OpenStreetMap2D::COLOR_CATEGORY_WATER);
	CHECK(_get_category("building", { "church" }) == OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS);
	CHECK(_get_category("building", {}) == OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS);
	CHECK(_get_category("highway", {}) == -1);
	CHECK(_get_category("highway", { "raceway" }) == -1);
	CHECK(_get_category("amenity", { "grass" }) == -1);

	// The color shown for a category is that of its first rule. An edge counts only if there is one.
	const Ref<OpenStreetMapStyleRule> path = _make_street({ "path" }, 2);
	path->set_outline_color(Color(1, 0, 0));
	const Ref<OpenStreetMapStyleRule> street = _make_street({ "primary" }, 8);
	street->set_color(Color(0, 1, 0));
	street->set_outline_color(Color(0, 0, 1));
	street->set_outline_width(1);
	const Ref<OpenStreetMapStyleRule> exception = _make_street({ "motorway" }, 8);
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules({ Variant(), path, street, exception });
	style->set_background_color(Color(1, 1, 0));
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	node->set_style(style);
	CHECK(node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_BACKGROUND) == Color(1, 1, 0));
	CHECK(node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_MAIN_ROADS) == Color(0, 1, 0));
	CHECK(node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_ROAD_OUTLINES) == Color(0, 0, 1));
	CHECK(node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_WATER) == Color(1, 1, 1, 0));
	memdelete(node);
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-30: an override wins over every style and changes only the color, only at its node") {
	const Ref<OpenStreetMapStyleRule> street = _make_street({ "primary" }, 8);
	street->set_color(Color(0, 1, 0));
	street->set_outline_color(Color(1, 1, 0));
	street->set_outline_width(1);
	const Ref<OpenStreetMapStyleRule> footway = _make_street({ "footway" }, 2);
	footway->set_min_pixels_per_meter(2);
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules({ street, footway });
	Screen screen;
	Screen other;
	for (OpenStreetMap2D *node : { screen.node, other.node }) {
		node->set_style(style);
		node->set_map(_make_map());
	}
	screen.show();
	other.show();
	const OpenStreetMapSquare before = screen.node->get_squares()[Vector2i(0, 0)];
	const Array triangles = before.mesh->surface_get_arrays(0);

	screen.node->set_color_override(OpenStreetMap2D::COLOR_CATEGORY_MAIN_ROADS, Color(0, 0, 1));
	screen.node->set_color_override(OpenStreetMap2D::COLOR_CATEGORY_PATHS, Color(0, 0, 1));
	CHECK(screen.get_color(0) == Color(0, 0, 1));
	CHECK(screen.get_color(1).a == 0.0f); // Too small on the screen, as before.
	const OpenStreetMapSquare &after = screen.node->get_squares()[Vector2i(0, 0)];
	CHECK(after.mesh == before.mesh);
	const Array new_triangles = after.mesh->surface_get_arrays(0);
	CHECK(new_triangles[Mesh::ARRAY_VERTEX] == triangles[Mesh::ARRAY_VERTEX]);
	CHECK(new_triangles[Mesh::ARRAY_INDEX] == triangles[Mesh::ARRAY_INDEX]);
	for (const OpenStreetMapColorRun &run : after.color_runs) {
		if (run.outline) {
			CHECK(screen.node->get_run_color(run) == Color(1, 1, 0));
		}
	}

	CHECK(other.get_color(0) == Color(0, 1, 0));
	CHECK(street->get_color() == Color(0, 1, 0));

	screen.node->set_style(nullptr);
	screen.show();
	CHECK(screen.get_color(16) == Color(0, 0, 1)); // Main roads of the built-in look.
}

TEST_CASE("[SceneTree][OpenStreetMap] A category that does not exist or a wrong color gives an error and changes nothing") {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	node->set_color_override(OpenStreetMap2D::COLOR_CATEGORY_WATER, Color(0, 0, 1));
	ERR_PRINT_OFF;
	for (int wrong : { -1, int(OpenStreetMap2D::COLOR_CATEGORY_MAX) }) {
		const OpenStreetMap2D::ColorCategory category = OpenStreetMap2D::ColorCategory(wrong);
		ErrorDetector detector;
		node->set_color_override(category, Color(1, 0, 0));
		CHECK(detector.has_error);
		detector.clear();
		node->clear_color_override(category);
		CHECK(detector.has_error);
		detector.clear();
		CHECK_FALSE(node->has_color_override(category));
		CHECK(detector.has_error);
		detector.clear();
		CHECK(node->get_category_color(category) == Color(1, 1, 1, 0));
		CHECK(detector.has_error);
	}
	{
		ErrorDetector detector;
		node->set_color_override(OpenStreetMap2D::COLOR_CATEGORY_WATER, Color(0, Math::NaN, 0));
		CHECK(detector.has_error);
	}
	ERR_PRINT_ON;
	CHECK(node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_WATER) == Color(0, 0, 1));
	memdelete(node);
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-15: the credit is in the lower right corner of the visible part without any setting") {
	Screen screen;
	screen.node->set_map(_make_map());
	screen.node->update_view();
	const Rect2 credit = screen.node->get_credit_rect();
	REQUIRE(credit.has_area());
	CHECK(credit.get_end().is_equal_approx(Vector2(400, 400)));

	SUBCASE("The camera moves and zooms") {
		screen.viewport->set_canvas_transform(Transform2D(0.5, Vector2(-300, 20)).scaled(Vector2(3, 3)));
		screen.node->update_view();
		CHECK(screen.node->get_credit_rect().is_equal_approx(credit));
	}
	SUBCASE("The zoom of the 2D editor") {
		screen.viewport->set_global_canvas_transform(Transform2D(0, Vector2(50, 0)).scaled(Vector2(3, 3)));
		screen.node->update_view();
		CHECK(screen.node->get_credit_rect().is_equal_approx(credit));
	}
	SUBCASE("A small window needs more lines") {
		screen.viewport->set_size(Vector2i(60, 100));
		screen.node->update_view();
		const Rect2 small = screen.node->get_credit_rect();
		CHECK(small.get_end().is_equal_approx(Vector2(60, 100)));
		CHECK(small.position.x >= 0);
		CHECK(small.size.y > credit.size.y);
	}
	SUBCASE("The same text is shown once, by the larger map") {
		Control *panel = memnew(Control);
		panel->set_position(Vector2(100, 100));
		panel->set_size(Vector2(200, 150));
		panel->set_clip_contents(true);
		screen.viewport->add_child(panel);
		OpenStreetMap2D *minimap = memnew(OpenStreetMap2D);
		minimap->set_map(_make_map());
		panel->add_child(minimap);
		minimap->update_view();
		screen.node->update_view();
		CHECK_FALSE(minimap->get_credit_rect().has_area());
		CHECK(screen.node->get_credit_rect().is_equal_approx(credit));

		screen.node->hide();
		minimap->update_view();
		screen.node->update_view();
		CHECK_FALSE(screen.node->get_credit_rect().has_area());
		CHECK(minimap->get_credit_rect().get_end().is_equal_approx(Vector2(300, 250)));
	}
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-16: only the property hides the credit, a script still gets its text") {
	Screen screen;
	screen.node->set_map(_make_map());
	CHECK(screen.node->is_attribution_visible());
	screen.node->set_attribution_visible(false);
	screen.node->update_view();
	CHECK_FALSE(screen.node->get_credit_rect().has_area());
	CHECK(screen.node->get_map()->get_attribution() == "The town office");

	screen.node->set_attribution_visible(true);
	screen.node->update_view();
	CHECK(screen.node->get_credit_rect().has_area());
}

} // namespace TestOpenStreetMap2D
