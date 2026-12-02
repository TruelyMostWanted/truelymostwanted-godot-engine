/**************************************************************************/
/*  test_tile_map_layer_quadrants.h                                       */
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

#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

namespace TestTileMapLayerQuadrants {

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Quadrant of a cell and its rect") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_rendering_quadrant_size(16);
	layer->set_physics_quadrant_size(8);

	CHECK(layer->get_rendering_quadrant_at(Vector2i(0, 0)) == Vector2i(0, 0));
	CHECK(layer->get_rendering_quadrant_at(Vector2i(15, 16)) == Vector2i(0, 1));
	CHECK(layer->get_rendering_quadrant_at(Vector2i(-1, -16)) == Vector2i(-1, -1));
	CHECK(layer->get_rendering_quadrant_at(Vector2i(-17, 33)) == Vector2i(-2, 2));
	CHECK(layer->get_physics_quadrant_at(Vector2i(15, 16)) == Vector2i(1, 2));

	CHECK(layer->get_rendering_quadrant_rect(Vector2i(2, -1)) == Rect2i(32, -16, 16, 16));
	CHECK(layer->get_physics_quadrant_rect(Vector2i(2, -1)) == Rect2i(16, -8, 8, 8));

	// A cell is inside the rect of its quadrant.
	for (int x = -40; x < 40; x += 7) {
		for (int y = -40; y < 40; y += 5) {
			const Vector2i cell(x, y);
			CHECK(layer->get_rendering_quadrant_rect(layer->get_rendering_quadrant_at(cell)).has_point(cell));
			CHECK(layer->get_physics_quadrant_rect(layer->get_physics_quadrant_at(cell)).has_point(cell));
		}
	}
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Enable and disable") {
	TileMapLayer *layer = memnew(TileMapLayer);
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(3, 2)));
	CHECK(layer->is_physics_quadrant_enabled(Vector2i(3, 2)));

	layer->set_rendering_quadrant_enabled(Vector2i(3, 2), false);
	CHECK_FALSE(layer->is_rendering_quadrant_enabled(Vector2i(3, 2)));
	CHECK(layer->is_physics_quadrant_enabled(Vector2i(3, 2)));
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(2, 3)));

	layer->set_physics_quadrant_enabled(Vector2i(-1, 0), false);
	CHECK_FALSE(layer->is_physics_quadrant_enabled(Vector2i(-1, 0)));
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(-1, 0)));

	layer->set_rendering_quadrant_enabled(Vector2i(3, 2), true);
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(3, 2)));
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Rect of quadrants") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_rendering_quadrants_enabled(Rect2i(0, 0, 4, 4), false);
	CHECK(layer->get_disabled_rendering_quadrants().size() == 16);
	CHECK_FALSE(layer->is_rendering_quadrant_enabled(Vector2i(3, 3)));
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(4, 3)));

	layer->set_rendering_quadrants_enabled(Rect2i(1, 1, 2, 2), true);
	CHECK(layer->get_disabled_rendering_quadrants().size() == 12);
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(2, 2)));

	// A negative size is normalized.
	layer->set_physics_quadrants_enabled(Rect2i(2, 2, -2, -2), false);
	CHECK(layer->get_disabled_physics_quadrants().size() == 4);
	CHECK_FALSE(layer->is_physics_quadrant_enabled(Vector2i(0, 0)));
	CHECK(layer->is_rendering_quadrant_enabled(Vector2i(4, 4)));
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Storage properties are sorted, bound and round-trip") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_rendering_quadrant_enabled(Vector2i(2, 1), false);
	layer->set_rendering_quadrant_enabled(Vector2i(-1, 5), false);
	layer->set_rendering_quadrant_enabled(Vector2i(0, 0), false);

	TypedArray<Vector2i> stored = layer->get("disabled_rendering_quadrants");
	REQUIRE(stored.size() == 3);
	CHECK(Vector2i(stored[0]) == Vector2i(-1, 5));
	CHECK(Vector2i(stored[1]) == Vector2i(0, 0));
	CHECK(Vector2i(stored[2]) == Vector2i(2, 1));

	TileMapLayer *other = memnew(TileMapLayer);
	other->set("disabled_rendering_quadrants", stored);
	other->set("disabled_physics_quadrants", TypedArray<Vector2i>({ Vector2i(7, 7) }));
	CHECK_FALSE(other->is_rendering_quadrant_enabled(Vector2i(-1, 5)));
	CHECK_FALSE(other->is_physics_quadrant_enabled(Vector2i(7, 7)));
	CHECK(other->is_rendering_quadrant_enabled(Vector2i(7, 7)));

	// Setting the property replaces the list.
	other->set("disabled_rendering_quadrants", TypedArray<Vector2i>());
	CHECK(other->get_disabled_rendering_quadrants().is_empty());
	memdelete(other);
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Changing the quadrant size clears the matching list") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_rendering_quadrant_enabled(Vector2i(1, 1), false);
	layer->set_physics_quadrant_enabled(Vector2i(2, 2), false);

	ERR_PRINT_OFF;
	layer->set_rendering_quadrant_size(32);
	ERR_PRINT_ON;
	CHECK(layer->get_disabled_rendering_quadrants().is_empty());
	CHECK_FALSE(layer->is_physics_quadrant_enabled(Vector2i(2, 2)));

	// The same size keeps the list.
	layer->set_physics_quadrant_size(layer->get_physics_quadrant_size());
	CHECK_FALSE(layer->is_physics_quadrant_enabled(Vector2i(2, 2)));

	ERR_PRINT_OFF;
	layer->set_physics_quadrant_size(4);
	ERR_PRINT_ON;
	CHECK(layer->get_disabled_physics_quadrants().is_empty());
	memdelete(layer);
}

static Ref<TileSet> make_tile_set() {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	tile_set->set_tile_size(Size2i(16, 16));
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(Size2(32, 16));
	Ref<TileSetAtlasSource> atlas;
	atlas.instantiate();
	atlas->set_texture(texture);
	tile_set->add_source(atlas, 0);
	atlas->create_tile(Vector2i(0, 0));
	atlas->create_tile(Vector2i(1, 0));
	// The second tile is drawn one cell lower than it sits.
	atlas->get_tile_data(Vector2i(1, 0), 0)->set_y_sort_origin(16);
	return tile_set;
}

static TileMapLayer *make_layer_in_tree(bool p_y_sort) {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_tile_set(make_tile_set());
	layer->set_rendering_quadrant_size(4);
	layer->set_y_sort_enabled(p_y_sort);
	SceneTree::get_singleton()->get_root()->add_child(layer);
	return layer;
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Setting the same list does not notify") {
	TileMapLayer *layer = memnew(TileMapLayer);
	SIGNAL_WATCH(layer, "changed");

	TypedArray<Vector2i> list = { Vector2i(1, 2), Vector2i(3, 4) };
	layer->set("disabled_rendering_quadrants", list);
	{
		Array emissions;
		emissions.push_back(Array());
		SIGNAL_CHECK("changed", emissions);
	}
	SIGNAL_DISCARD("changed");

	// Same content in another order and the same list again: nothing changed.
	layer->set("disabled_rendering_quadrants", TypedArray<Vector2i>({ Vector2i(3, 4), Vector2i(1, 2) }));
	layer->set("disabled_rendering_quadrants", list);
	SIGNAL_CHECK_FALSE("changed");

	layer->set("disabled_physics_quadrants", list);
	{
		Array emissions;
		emissions.push_back(Array());
		SIGNAL_CHECK("changed", emissions);
	}
	SIGNAL_DISCARD("changed");
	layer->set("disabled_physics_quadrants", list);
	SIGNAL_CHECK_FALSE("changed");

	layer->set("disabled_rendering_quadrants", TypedArray<Vector2i>());
	{
		Array emissions;
		emissions.push_back(Array());
		SIGNAL_CHECK("changed", emissions);
	}
	SIGNAL_UNWATCH(layer, "changed");
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Y-sorted rows split while a quadrant is disabled and join again") {
	TileMapLayer *layer = make_layer_in_tree(true);
	// One row of 10 cells: 3 pieces of 4 cells while split, one quadrant while not.
	for (int x = 0; x < 10; x++) {
		layer->set_cell(Vector2i(x, 0), 0, Vector2i(0, 0));
	}
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 1);

	layer->set_rendering_quadrant_enabled(Vector2i(5, 5), false);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 3);
	CHECK(layer->get_rendering_public_coords_of_cell(Vector2i(0, 0)) == Vector2i(0, 0));
	CHECK(layer->get_rendering_public_coords_of_cell(Vector2i(9, 0)) == Vector2i(2, 0));

	layer->set_rendering_quadrant_enabled(Vector2i(5, 5), true);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 1);

	// Again, and a quadrant of cells being drawn.
	layer->set_rendering_quadrant_enabled(Vector2i(1, 0), false);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 3);
	CHECK_FALSE(layer->is_rendering_quadrant_enabled(Vector2i(1, 0)));
	layer->set_rendering_quadrant_enabled(Vector2i(1, 0), true);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 1);
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Public coordinates of a Y-sorted piece do not depend on the insert order") {
	// Cell (0,4) of tile 0 and cell (0,3) of tile 1 (y_sort_origin 16) share one row, but belong to quadrants (0,1) and (0,0).
	for (int order = 0; order < 2; order++) {
		TileMapLayer *layer = make_layer_in_tree(true);
		layer->set_rendering_quadrant_enabled(Vector2i(9, 9), false);
		if (order == 0) {
			layer->set_cell(Vector2i(0, 4), 0, Vector2i(0, 0));
			layer->set_cell(Vector2i(0, 3), 0, Vector2i(1, 0));
		} else {
			layer->set_cell(Vector2i(0, 3), 0, Vector2i(1, 0));
			layer->set_cell(Vector2i(0, 4), 0, Vector2i(0, 0));
		}
		layer->update_internals();
		CHECK(layer->get_rendering_quadrant_count() == 1);
		CHECK(layer->get_rendering_public_coords_of_cell(Vector2i(0, 4)) == Vector2i(0, 0));
		CHECK(layer->get_rendering_public_coords_of_cell(Vector2i(0, 3)) == Vector2i(0, 0));
		memdelete(layer);
	}
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] Changing the quadrant size rebuilds a Y-sorted layer") {
	TileMapLayer *layer = make_layer_in_tree(true);
	for (int x = 0; x < 10; x++) {
		layer->set_cell(Vector2i(x, 0), 0, Vector2i(0, 0));
	}
	layer->set_rendering_quadrant_enabled(Vector2i(5, 5), false);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 3);

	ERR_PRINT_OFF;
	layer->set_rendering_quadrant_size(8);
	ERR_PRINT_ON;
	layer->update_internals();
	// The list was cleared with the size: the rows are whole again.
	CHECK(layer->get_disabled_rendering_quadrants().is_empty());
	CHECK(layer->get_rendering_quadrant_count() == 1);

	layer->set_rendering_quadrant_enabled(Vector2i(5, 5), false);
	layer->update_internals();
	CHECK(layer->get_rendering_quadrant_count() == 2);
	CHECK(layer->get_rendering_public_coords_of_cell(Vector2i(9, 0)) == Vector2i(1, 0));
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Quadrants] A saved scene keeps the disabled quadrants of a Y-sorted layer") {
	TileMapLayer *layer = make_layer_in_tree(true);
	for (int x = 0; x < 10; x++) {
		layer->set_cell(Vector2i(x, 0), 0, Vector2i(0, 0));
	}
	layer->set_rendering_quadrant_enabled(Vector2i(1, 0), false);
	layer->set_physics_quadrant_enabled(Vector2i(0, 0), false);

	Ref<PackedScene> scene;
	scene.instantiate();
	// The layer is the scene root: take it out of the tree for packing.
	SceneTree::get_singleton()->get_root()->remove_child(layer);
	CHECK(scene->pack(layer) == OK);
	memdelete(layer);

	Node *instance = scene->instantiate();
	REQUIRE(instance != nullptr);
	TileMapLayer *loaded = Object::cast_to<TileMapLayer>(instance);
	REQUIRE(loaded != nullptr);
	SceneTree::get_singleton()->get_root()->add_child(loaded);
	loaded->update_internals();

	CHECK_FALSE(loaded->is_rendering_quadrant_enabled(Vector2i(1, 0)));
	CHECK(loaded->is_rendering_quadrant_enabled(Vector2i(0, 0)));
	CHECK_FALSE(loaded->is_physics_quadrant_enabled(Vector2i(0, 0)));
	CHECK(loaded->get_rendering_quadrant_count() == 3);
	CHECK(loaded->get_rendering_public_coords_of_cell(Vector2i(5, 0)) == Vector2i(1, 0));
	memdelete(loaded);
}

} // namespace TestTileMapLayerQuadrants
