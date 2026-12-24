/**************************************************************************/
/*  test_tile_map_cell_statistics.h                                       */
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

#ifdef TOOLS_ENABLED

#include "../editor/tile_map_cell_statistics.h"
#include "../tile_map_cells.h"
#include "../tile_map_layer.h"
#include "../tile_map_path_graph.h"

#include "core/os/os.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/test_macros.h"

namespace TestTileMapCellStatistics {

static const Vector2i GRASS(0, 0);
static const Vector2i TREE(1, 0);
static const Vector2i WATER(2, 0);
static const Vector2i WALL(0, 0);

static void add_atlas_source(const Ref<TileSet> &p_tile_set, int p_source_id, const Vector2i &p_size) {
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(p_size * 16);
	Ref<TileSetAtlasSource> source;
	source.instantiate();
	source->set_texture(texture);
	source->set_texture_region_size(Vector2i(16, 16));
	for (int y = 0; y < p_size.y; y++) {
		for (int x = 0; x < p_size.x; x++) {
			source->create_tile(Vector2i(x, y));
		}
	}
	p_tile_set->add_source(source, p_source_id);
}

// forest.tres of the requirements: grass, tree and water in source 0, the wall in source 1.
static Ref<TileSet> make_forest() {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	add_atlas_source(tile_set, 0, Vector2i(3, 1));
	add_atlas_source(tile_set, 1, Vector2i(1, 1));
	return tile_set;
}

// The level of the requirements: 1,250 cells from (0, 0) to (49, 29), 12 of them with painted path exits.
static Ref<TileMapCells> make_level() {
	Ref<TileMapCells> cells;
	cells.instantiate();
	Dictionary exits;
	for (int i = 0; i < 1250; i++) {
		// The last cell stands in the corner, so that the rectangle is 50 x 30.
		const Vector2i coords = i == 1249 ? Vector2i(49, 29) : Vector2i(i % 50, i / 50);
		if (i < 500) {
			cells->set_cell(coords, 0, GRASS);
		} else if (i < 800) {
			cells->set_cell(coords, 0, TREE);
		} else if (i < 900) {
			cells->set_cell(coords, 0, WATER);
		} else {
			cells->set_cell(coords, 1, WALL);
		}
		if (i < 12) {
			exits[coords] = 11;
		}
	}
	cells->set_path_graph_neighbors(exits);
	return cells;
}

static void check_tile(const TileMapCellStatistics &p_statistics, const TileMapCellStatistics::Tile &p_tile, const Vector2i &p_atlas_coords, int p_count, double p_percent) {
	CHECK(p_tile.cell.get_atlas_coords() == p_atlas_coords);
	CHECK(p_tile.cell.alternative_tile == 0);
	CHECK(p_tile.cell_count == p_count);
	CHECK(p_statistics.get_share(p_tile.cell_count) * 100.0 == doctest::Approx(p_percent));
}

static void check_level(const TileMapCellStatistics &p_statistics) {
	CHECK(p_statistics.cell_count == 1250);
	CHECK(p_statistics.used_rect == Rect2i(0, 0, 50, 30));
	CHECK(p_statistics.get_filled_share() * 100.0 == doctest::Approx(83.3333).epsilon(0.0001));
	CHECK(p_statistics.path_exit_count == 12);
	CHECK(p_statistics.missing.is_empty());
	CHECK(p_statistics.missing_cell_count == 0);

	REQUIRE(p_statistics.sources.size() == 2);
	const TileMapCellStatistics::Source &forest = p_statistics.sources[0];
	CHECK(forest.source_id == 0);
	CHECK(forest.cell_count == 900);
	CHECK(p_statistics.get_share(forest.cell_count) * 100.0 == doctest::Approx(72.0));
	REQUIRE(forest.tiles.size() == 3);
	check_tile(p_statistics, forest.tiles[0], GRASS, 500, 40.0);
	check_tile(p_statistics, forest.tiles[1], TREE, 300, 24.0);
	check_tile(p_statistics, forest.tiles[2], WATER, 100, 8.0);

	const TileMapCellStatistics::Source &walls = p_statistics.sources[1];
	CHECK(walls.source_id == 1);
	CHECK(walls.cell_count == 350);
	CHECK(p_statistics.get_share(walls.cell_count) * 100.0 == doctest::Approx(28.0));
	REQUIRE(walls.tiles.size() == 1);
	check_tile(p_statistics, walls.tiles[0], WALL, 350, 28.0);
}

TEST_CASE("[SceneTree][TileMapCellStatistics] REQ-1, REQ-2, REQ-3, REQ-4: the level is counted for own and for shared cells") {
	const Ref<TileMapCells> cells = make_level();
	check_level(TileMapCellStatistics::count_cells(cells, make_forest()));

	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_tile_set(make_forest());
	layer->set_shared_cells(cells);
	check_level(TileMapCellStatistics::count_layer(layer));

	layer->set_shared_cells(Ref<TileMapCells>()); // Keeps cells and exits as its own.
	check_level(TileMapCellStatistics::count_layer(layer));

	// An erased cell is not counted, also before the layer has cleaned it up.
	layer->erase_cell(Vector2i(49, 29));
	const TileMapCellStatistics statistics = TileMapCellStatistics::count_layer(layer);
	CHECK(statistics.cell_count == 1249);
	CHECK(statistics.used_rect == Rect2i(0, 0, 50, 25));
	memdelete(layer);
}

TEST_CASE("[TileMapCellStatistics] REQ-1: coordinates below zero") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_cell(Vector2i(-3, -2), 0, GRASS);
	cells->set_cell(Vector2i(-1, 1), 0, GRASS);
	const TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(cells, Ref<TileSet>());
	CHECK(statistics.used_rect == Rect2i(-3, -2, 3, 4));
	CHECK(statistics.get_filled_share() == doctest::Approx(2.0 / 12.0));

	// The farthest cells: their rectangle has more cells than an int can hold.
	cells->set_cell(Vector2i(INT16_MIN, INT16_MIN), 0, GRASS);
	cells->set_cell(Vector2i(INT16_MAX, INT16_MAX), 0, GRASS);
	CHECK(TileMapCellStatistics::count_cells(cells, Ref<TileSet>()).get_filled_share() == doctest::Approx(4.0 / 4294967296.0));
}

TEST_CASE("[TileMapCellStatistics] REQ-2: only painted cells with exits count") {
	Ref<TileMapCells> cells = make_level();
	cells->erase_cell(Vector2i(0, 0)); // Its exits stay in the resource.
	CHECK(TileMapCellStatistics::count_cells(cells, Ref<TileSet>()).path_exit_count == 11);
	cells->set_path_graph_neighbors(Dictionary());
	CHECK(TileMapCellStatistics::count_cells(cells, Ref<TileSet>()).path_exit_count == 0);
}

TEST_CASE("[TileMapCellStatistics] REQ-4: an alternative tile has its own row, a turned tile has not") {
	Ref<TileSet> tile_set = make_forest();
	const Ref<TileSetAtlasSource> source = tile_set->get_source(0);
	REQUIRE(source->create_alternative_tile(GRASS) == 1);

	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_cell(Vector2i(0, 0), 0, GRASS);
	cells->set_cell(Vector2i(1, 0), 0, GRASS, TileSetAtlasSource::TRANSFORM_FLIP_H);
	cells->set_cell(Vector2i(2, 0), 0, GRASS, 1);
	cells->set_cell(Vector2i(3, 0), 0, GRASS, 1 | TileSetAtlasSource::TRANSFORM_TRANSPOSE);
	cells->set_cell(Vector2i(4, 0), 0, GRASS, 1);

	const TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(cells, tile_set);
	CHECK(statistics.missing.is_empty());
	REQUIRE(statistics.sources.size() == 1);
	const LocalVector<TileMapCellStatistics::Tile> &tiles = statistics.sources[0].tiles;
	REQUIRE(tiles.size() == 2);
	CHECK(tiles[0].cell == TileMapCell(0, GRASS, 1));
	CHECK(tiles[0].cell_count == 3);
	CHECK(tiles[1].cell == TileMapCell(0, GRASS, 0));
	CHECK(tiles[1].cell_count == 2);
}

TEST_CASE("[TileMapCellStatistics] REQ-3, REQ-4: equal counts are ordered by source, atlas position and alternative") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_cell(Vector2i(0, 0), 5, WATER);
	cells->set_cell(Vector2i(1, 0), 5, GRASS, 2);
	cells->set_cell(Vector2i(2, 0), 5, GRASS, 1);
	cells->set_cell(Vector2i(3, 0), 2, TREE);
	cells->set_cell(Vector2i(4, 0), 2, TREE);
	cells->set_cell(Vector2i(5, 0), 2, GRASS);

	const TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(cells, Ref<TileSet>());
	REQUIRE(statistics.sources.size() == 2);
	CHECK(statistics.sources[0].source_id == 2);
	CHECK(statistics.sources[1].source_id == 5);
	REQUIRE(statistics.sources[0].tiles.size() == 2);
	CHECK(statistics.sources[0].tiles[0].cell == TileMapCell(2, TREE, 0));
	REQUIRE(statistics.sources[1].tiles.size() == 3);
	CHECK(statistics.sources[1].tiles[0].cell == TileMapCell(5, GRASS, 1));
	CHECK(statistics.sources[1].tiles[1].cell == TileMapCell(5, GRASS, 2));
	CHECK(statistics.sources[1].tiles[2].cell == TileMapCell(5, WATER, 0));
}

TEST_CASE("[TileMapCellStatistics] REQ-11: without a TileSet the cells are grouped by their numbers") {
	check_level(TileMapCellStatistics::count_cells(make_level(), Ref<TileSet>()));
}

TEST_CASE("[TileMapCellStatistics] REQ-12: cells whose tile is missing are listed apart") {
	Ref<TileSet> tile_set = make_forest();
	const Ref<TileSetAtlasSource> source = tile_set->get_source(0);
	source->remove_tile(WATER);

	TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(make_level(), tile_set);
	CHECK(statistics.cell_count == 1250);
	REQUIRE(statistics.missing.size() == 1);
	check_tile(statistics, statistics.missing[0], WATER, 100, 8.0);
	CHECK(statistics.missing[0].cell.source_id == 0);
	CHECK(statistics.missing_cell_count == 100);
	REQUIRE(statistics.sources.size() == 2);
	CHECK(statistics.sources[0].cell_count == 800);
	CHECK(statistics.get_share(statistics.sources[0].cell_count) * 100.0 == doctest::Approx(64.0));
	CHECK(statistics.sources[0].tiles.size() == 2);

	// A source that is gone, and an alternative tile that does not exist.
	tile_set->remove_source(1);
	Ref<TileMapCells> cells = make_level();
	cells->set_cell(Vector2i(0, 0), 0, GRASS, 7);
	statistics = TileMapCellStatistics::count_cells(cells, tile_set);
	REQUIRE(statistics.missing.size() == 3);
	CHECK(statistics.missing[0].cell == TileMapCell(1, WALL, 0));
	CHECK(statistics.missing[1].cell == TileMapCell(0, WATER, 0));
	CHECK(statistics.missing[2].cell == TileMapCell(0, GRASS, 7));
	CHECK(statistics.missing_cell_count == 451);
	CHECK(statistics.sources.size() == 1);
}

TEST_CASE("[TileMapCellStatistics] REQ-12: scene tiles exist by their ID") {
	Ref<TileSetScenesCollectionSource> source;
	source.instantiate();
	source->create_scene_tile(Ref<PackedScene>(), 1);
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	tile_set->add_source(source, 3);

	CHECK(TileMapCellStatistics::has_tile(tile_set, TileMapCell(3, Vector2i(0, 0), 1)));
	CHECK_FALSE(TileMapCellStatistics::has_tile(tile_set, TileMapCell(3, Vector2i(0, 0), 2)));
	CHECK_FALSE(TileMapCellStatistics::has_tile(tile_set, TileMapCell(3, Vector2i(1, 0), 1)));
	CHECK_FALSE(TileMapCellStatistics::has_tile(tile_set, TileMapCell(4, Vector2i(0, 0), 1)));
}

TEST_CASE("[SceneTree][TileMapCellStatistics] REQ-13: an empty map has 0 cells") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	Dictionary exits;
	exits[Vector2i(4, 4)] = 11;
	cells->set_path_graph_neighbors(exits);
	TileMapLayer *layer = memnew(TileMapLayer);
	const TileMapCellStatistics results[] = {
		TileMapCellStatistics::count_cells(cells, make_forest()),
		TileMapCellStatistics::count_layer(layer),
	};
	for (const TileMapCellStatistics &statistics : results) {
		CHECK(statistics.cell_count == 0);
		CHECK(statistics.used_rect == Rect2i());
		CHECK(statistics.path_exit_count == 0);
		CHECK(statistics.sources.is_empty());
		CHECK(statistics.missing.is_empty());
		CHECK(statistics.get_share(0) == 0.0);
		CHECK(statistics.get_filled_share() == 0.0);
	}
	memdelete(layer);
}

TEST_CASE("[TileMapCellStatistics] REQ-15: the coordinates of a tile are only kept when asked for") {
	const Ref<TileMapCells> cells = make_level();
	CHECK(TileMapCellStatistics::count_cells(cells, make_forest()).sources[0].tiles[2].coords.is_empty());

	const TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(cells, make_forest(), true);
	const TileMapCellStatistics::Tile &water = statistics.sources[0].tiles[2];
	CHECK(water.coords.size() == 100);
	for (const Vector2i &coords : water.coords) {
		CHECK(cells->get_cell_atlas_coords(coords) == WATER);
	}
}

TEST_CASE("[TileMapCellStatistics] REQ-22: 160,000 cells with 214 different tiles") {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	add_atlas_source(tile_set, 0, Vector2i(214, 1));
	Ref<TileMapCells> cells;
	cells.instantiate();
	for (int y = 0; y < 400; y++) {
		for (int x = 0; x < 400; x++) {
			cells->set_cell(Vector2i(x - 200, y - 200), 0, Vector2i((x + y * 400) % 214, 0));
		}
	}

	// The best of several runs: what else the machine does only makes a run longer.
	uint64_t expected = UINT64_MAX;
	uint64_t measured = UINT64_MAX;
	uint64_t measured_with_coords = UINT64_MAX;
	TileMapCellStatistics statistics;
	for (int i = 0; i < 10; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		const int used_cell_count = cells->get_used_cells().size();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		statistics = TileMapCellStatistics::count_cells(cells, tile_set);
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		TileMapCellStatistics::count_cells(cells, tile_set, true);
		const uint64_t t3 = OS::get_singleton()->get_ticks_usec();
		CHECK(used_cell_count == 160000);
		expected = MIN(expected, t1 - t0);
		measured = MIN(measured, t2 - t1);
		measured_with_coords = MIN(measured_with_coords, t3 - t2);
	}
	MESSAGE(vformat("160,000 cells: get_used_cells() %.2f ms (expected), statistics %.2f ms, with coordinates %.2f ms (measured)", expected / 1000.0, measured / 1000.0, measured_with_coords / 1000.0));

	CHECK(statistics.cell_count == 160000);
	CHECK(statistics.used_rect == Rect2i(-200, -200, 400, 400));
	CHECK(statistics.get_filled_share() == 1.0);
	REQUIRE(statistics.sources.size() == 1);
	CHECK(statistics.sources[0].tiles.size() == 214);
	double share_sum = 0.0;
	for (const TileMapCellStatistics::Tile &tile : statistics.sources[0].tiles) {
		share_sum += statistics.get_share(tile.cell_count);
	}
	CHECK(share_sum == doctest::Approx(1.0));
}

} // namespace TestTileMapCellStatistics

#endif // TOOLS_ENABLED
