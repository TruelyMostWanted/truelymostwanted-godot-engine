/**************************************************************************/
/*  test_tile_map_layer_path_debug.h                                      */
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

#include "../tile_map_layer.h"

#ifdef TOOLS_ENABLED
#include "../editor/tile_map_path_graph_style.h"
#endif

#include "scene/resources/packed_scene.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

namespace TestTileMapLayerPathDebug {

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] The overlay toggles are off by default and bound") {
	TileMapLayer *layer = memnew(TileMapLayer);
	CHECK_FALSE(layer->is_debug_show_path());
	CHECK_FALSE(layer->is_debug_show_neighbors());

	layer->set("debug_show_path", true);
	layer->set("debug_show_neighbors", true);
	CHECK(layer->is_debug_show_path());
	CHECK(layer->is_debug_show_neighbors());
	CHECK(bool(layer->get("debug_show_path")));
	CHECK(bool(layer->get("debug_show_neighbors")));

	// Each toggle is stored and shown in the Inspector.
	bool found_path = false;
	bool found_neighbors = false;
	List<PropertyInfo> properties;
	layer->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		const bool stored = (info.usage & PROPERTY_USAGE_STORAGE) && (info.usage & PROPERTY_USAGE_EDITOR);
		found_path = found_path || (info.name == "debug_show_path" && stored);
		found_neighbors = found_neighbors || (info.name == "debug_show_neighbors" && stored);
	}
	CHECK(found_path);
	CHECK(found_neighbors);
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] The toggles are independent per layer") {
	TileMapLayer *first = memnew(TileMapLayer);
	TileMapLayer *second = memnew(TileMapLayer);
	first->set_debug_show_path(true);
	second->set_debug_show_neighbors(true);
	CHECK(first->is_debug_show_path());
	CHECK_FALSE(first->is_debug_show_neighbors());
	CHECK_FALSE(second->is_debug_show_path());
	CHECK(second->is_debug_show_neighbors());
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] Changing a toggle notifies, setting the same value does not") {
	TileMapLayer *layer = memnew(TileMapLayer);
	SIGNAL_WATCH(layer, "changed");
	layer->set_debug_show_path(false);
	SIGNAL_CHECK_FALSE("changed");
	layer->set_debug_show_path(true);
	{
		Array emissions;
		emissions.push_back(Array());
		SIGNAL_CHECK("changed", emissions);
	}
	SIGNAL_DISCARD("changed");
	layer->set_debug_show_path(true);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(layer, "changed");
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] A saved scene keeps the toggles") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_debug_show_neighbors(true);

	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(layer) == OK);
	memdelete(layer);

	Node *restored = scene->instantiate();
	TileMapLayer *restored_layer = Object::cast_to<TileMapLayer>(restored);
	REQUIRE(restored_layer != nullptr);
	CHECK(restored_layer->is_debug_show_neighbors());
	CHECK_FALSE(restored_layer->is_debug_show_path());
	memdelete(restored);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[TileMapLayer][PathDebug] Exit sizes follow the tile on screen within a minimum and a maximum") {
	using namespace TileMapPathGraphStyle;
	// 16 px tile at 50 % zoom, 16 px, 32 px, 64 px at 100 %, 64 px at 200 %.
	const real_t tile_px[] = { 8, 16, 32, 64, 128 };
	real_t previous = 0;
	for (real_t px : tile_px) {
		const real_t width = get_line_width(px, 1);
		CHECK(width >= 1.5);
		CHECK(width <= 4);
		CHECK(width >= previous);
		previous = width;
	}
	CHECK(get_line_width(8, 1) == doctest::Approx(1.5)); // Minimum at a tiny tile.
	CHECK(get_line_width(32, 1) == doctest::Approx(1.6)); // The playtest case: thinner than the former 3.5 px.
	CHECK(get_line_width(1000, 1) == doctest::Approx(4)); // Maximum at a huge tile.
	CHECK(get_line_width(32, 2) == doctest::Approx(2 * get_line_width(32, 1))); // The editor scale applies on top.
	CHECK(get_outline_width(1) == doctest::Approx(1)); // The outline does not follow the zoom.
}

TEST_CASE("[TileMapLayer][PathDebug] Arrows are hidden on small tiles, Edges and Points are not") {
	using namespace TileMapPathGraphStyle;
	CHECK_FALSE(is_exit_drawn(EXIT_STYLE_ARROWS, 8)); // 16 px tile at 50 % zoom.
	CHECK_FALSE(is_exit_drawn(EXIT_STYLE_ARROWS, 11.9));
	CHECK(is_exit_drawn(EXIT_STYLE_ARROWS, ARROWS_MIN_TILE_PX));
	CHECK(is_exit_drawn(EXIT_STYLE_ARROWS, 64));
	CHECK(is_exit_drawn(EXIT_STYLE_EDGES, 4));
	CHECK(is_exit_drawn(EXIT_STYLE_POINTS, 4));
}

TEST_CASE("[TileMapLayer][PathDebug] The tile on screen keeps fractional zoom") {
	using namespace TileMapPathGraphStyle;
	Transform2D half_zoom;
	half_zoom.scale(Size2(0.5, 0.5));
	// A 64 px tile at 50 % zoom is 32 px; an integer product truncated it to 0 and hid the Arrows (#785).
	CHECK(get_tile_px(Vector2i(64, 64), half_zoom) == doctest::Approx(32));
	CHECK(is_exit_drawn(EXIT_STYLE_ARROWS, get_tile_px(Vector2i(64, 64), half_zoom)));
	CHECK(get_tile_px(Vector2i(16, 32), half_zoom) == doctest::Approx(8));
	Transform2D double_zoom;
	double_zoom.scale(Size2(2, 2));
	CHECK(get_tile_px(Vector2i(16, 16), double_zoom) == doctest::Approx(32));
}

TEST_CASE("[TileMapLayer][PathDebug] Edge segments stay inside the cell, also towards diagonal neighbors") {
	using namespace TileMapPathGraphStyle;
	const Vector2 center(100, 100);
	const Vector2 neighbors[] = { Vector2(64, 0), Vector2(-64, 0), Vector2(0, 64), Vector2(0, -64), Vector2(64, 64), Vector2(-64, 64), Vector2(64, -64), Vector2(-64, -64) };
	const Rect2 cell(center - Vector2(32, 32), Vector2(64, 64));
	for (const Vector2 &to_neighbor : neighbors) {
		Vector2 from;
		Vector2 to;
		get_edge_segment(center, to_neighbor, from, to);
		CHECK(cell.has_point(from));
		CHECK(cell.has_point(to));
		CHECK(cell.has_point((from + to) / 2));
	}
}

TEST_CASE("[TileMapLayer][PathDebug] The exit style value maps to the enum, a wrong value falls back to Arrows") {
	using namespace TileMapPathGraphStyle;
	CHECK(get_exit_style_from_value(0) == EXIT_STYLE_ARROWS);
	CHECK(get_exit_style_from_value(1) == EXIT_STYLE_EDGES);
	CHECK(get_exit_style_from_value(2) == EXIT_STYLE_POINTS);
	CHECK(get_exit_style_from_value(3) == EXIT_STYLE_ARROWS);
	CHECK(get_exit_style_from_value(-1) == EXIT_STYLE_ARROWS);
	CHECK(String(get_exit_style_setting()) == "editors/tiles_editor/path_graph_exit_style");
}
#endif // TOOLS_ENABLED

} // namespace TestTileMapLayerPathDebug
