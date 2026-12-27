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
#include "../editor/tile_map_cell_statistics_editor.h"
#include "../tile_map_cells.h"
#include "../tile_map_layer.h"
#include "../tile_map_path_graph.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/style_box.h"
#include "scene/resources/theme.h"
#include "scene/scene_string_names.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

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

TEST_CASE("[TileMapCellStatistics] REQ-22: 3,000 tiles that alternate are counted exactly") {
	// More tiles than the counting remembers at once, in two sources, and the tile changes with every cell.
	Ref<TileMapCells> cells;
	cells.instantiate();
	for (int i = 0; i < 12000; i++) {
		const int tile = i % 3000;
		cells->set_cell(Vector2i(i % 100, i / 100), tile % 2, Vector2i(tile / 2 % 50, tile / 100), 0);
	}
	cells->set_cell(Vector2i(-1, 0), 1, Vector2i(49, 29), TileSetAtlasSource::TRANSFORM_FLIP_H); // Turned, the same tile.

	const TileMapCellStatistics statistics = TileMapCellStatistics::count_cells(cells, Ref<TileSet>(), true);
	CHECK(statistics.cell_count == 12001);
	CHECK(statistics.used_rect == Rect2i(-1, 0, 101, 120));
	REQUIRE(statistics.sources.size() == 2);
	int wrong_tiles = 0;
	int wrong_coords = 0;
	for (const TileMapCellStatistics::Source &source : statistics.sources) {
		CHECK(source.tiles.size() == 1500);
		CHECK(source.cell_count == (source.source_id == 1 ? 6001 : 6000));
		for (const TileMapCellStatistics::Tile &tile : source.tiles) {
			const bool has_turned_cell = source.source_id == 1 && tile.cell.get_atlas_coords() == Vector2i(49, 29);
			wrong_tiles += tile.cell_count != (has_turned_cell ? 5 : 4) || tile.coords.size() != uint32_t(tile.cell_count);
			for (const Vector2i &coords : tile.coords) {
				wrong_coords += cells->get_cell_source_id(coords) != source.source_id || cells->get_cell_atlas_coords(coords) != tile.cell.get_atlas_coords();
			}
		}
	}
	CHECK(wrong_tiles == 0);
	CHECK(wrong_coords == 0);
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

static TileMapLayer *add_layer(Node *p_parent, const String &p_name, const Ref<TileMapCells> &p_cells, const Ref<TileSet> &p_tile_set) {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_name(p_name);
	layer->set_tile_set(p_tile_set);
	layer->set_shared_cells(p_cells);
	p_parent->add_child(layer);
	return layer;
}

static EditorTileMapCellStatistics *show_section(TileMapLayer *p_layer) {
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_layer(p_layer);
	SceneTree::get_singleton()->get_root()->add_child(section);
	return section;
}

static Tree *get_list(const EditorTileMapCellStatistics *p_section) {
	const TypedArray<Node> trees = p_section->find_children("*", "Tree", true, false);
	return trees.size() == 1 ? Object::cast_to<Tree>(trees[0]) : nullptr;
}

static void paint_100_cells(const Ref<TileMapCells> &p_cells, int p_row) {
	for (int i = 0; i < 100; i++) {
		p_cells->set_cell(Vector2i(i, p_row), 0, GRASS);
	}
	SceneTree::get_singleton()->process(0.0); // `changed` comes at the end of the frame.
}

TEST_CASE("[EditorTileMapCellStatistics] REQ-20: numbers have separators, a tiny share its lower limit") {
	CHECK(EditorTileMapCellStatistics::format_number(0) == "0");
	CHECK(EditorTileMapCellStatistics::format_number(999) == "999");
	CHECK(EditorTileMapCellStatistics::format_number(1000) == "1,000");
	CHECK(EditorTileMapCellStatistics::format_number(1250) == "1,250");
	CHECK(EditorTileMapCellStatistics::format_number(160000) == "160,000");
	CHECK(EditorTileMapCellStatistics::format_number(1234567) == "1,234,567");

	CHECK(EditorTileMapCellStatistics::format_share(0.4) == "40.0 %");
	CHECK(EditorTileMapCellStatistics::format_share(1250.0 / 1500.0) == "83.3 %");
	CHECK(EditorTileMapCellStatistics::format_share(1.0) == "100.0 %");
	CHECK(EditorTileMapCellStatistics::format_share(0.0) == "0.0 %");
	CHECK(EditorTileMapCellStatistics::format_share(0.0006) == "0.1 %");
	CHECK(EditorTileMapCellStatistics::format_share(0.0004) == "< 0.1 %");
}

TEST_CASE("[EditorTileMapCellStatistics] REQ-3, REQ-5, REQ-11: names of sources and tiles") {
	Ref<TileSet> tile_set = make_forest();
	const Ref<TileSetAtlasSource> forest = tile_set->get_source(0);
	forest->get_texture()->set_path("res://cell_statistics_forest.png");
	CHECK(EditorTileMapCellStatistics::get_source_name(tile_set, 0) == "cell_statistics_forest.png (ID: 0)");
	forest->set_name("Forest");
	CHECK(EditorTileMapCellStatistics::get_source_name(tile_set, 0) == "Forest (ID: 0)");
	CHECK(EditorTileMapCellStatistics::get_source_name(Ref<TileSet>(), 1) == "Source 1");

	CHECK(EditorTileMapCellStatistics::get_tile_name(tile_set, TileMapCell(0, WATER, 0)) == "(2, 0)");
	CHECK(EditorTileMapCellStatistics::get_tile_name(tile_set, TileMapCell(0, GRASS, 1)) == "(0, 0), alternative 1");
	CHECK(EditorTileMapCellStatistics::get_tile_name(Ref<TileSet>(), TileMapCell(0, TREE, 0)) == "(1, 0)");

	Node2D *house = memnew(Node2D);
	house->set_name("House");
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(house) == OK);
	memdelete(house);
	scene->set_path("res://cell_statistics_house.tscn");
	Ref<TileSetScenesCollectionSource> scenes;
	scenes.instantiate();
	scenes->create_scene_tile(scene, 1);
	tile_set->add_source(scenes, 2);
	CHECK(EditorTileMapCellStatistics::get_tile_name(tile_set, TileMapCell(2, Vector2i(0, 0), 1)) == "cell_statistics_house.tscn");
}

TEST_CASE("[SceneTree][EditorTileMapCellStatistics] REQ-9, REQ-10, REQ-11: the TileSets of the open scenes that show the cells") {
	const Ref<TileMapCells> cells = make_level();
	Ref<TileSet> forest = make_forest();
	forest->set_path("res://cell_statistics_forest.tres");
	Ref<TileSet> winter = make_forest();
	winter->set_path("res://cell_statistics_winter.tres");

	Node *front = memnew(Node);
	Node *group = memnew(Node);
	front->add_child(group);
	Node *other = memnew(Node);
	Node *closed = memnew(Node);
	// Shared in another order than they stand in the scene.
	add_layer(closed, "Closed", cells, make_forest());
	add_layer(other, "Other", cells, winter);
	add_layer(front, "GroundShadow", cells, forest);
	add_layer(group, "Ground", cells, forest);
	add_layer(front, "GroundWinter", cells, winter);
	add_layer(front, "NoTileSet", cells, Ref<TileSet>());

	LocalVector<EditorTileMapCellStatistics::ShownWith> entries = EditorTileMapCellStatistics::find_shown_with(cells, { front, other });
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].tile_set == forest);
	CHECK(entries[0].get_text() == "cell_statistics_forest.tres (Ground, GroundShadow)");
	CHECK(entries[1].get_text() == "cell_statistics_winter.tres (GroundWinter, Other)");

	// The other scene in front: its TileSet comes first.
	entries = EditorTileMapCellStatistics::find_shown_with(cells, { other, front });
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].get_text() == "cell_statistics_winter.tres (Other, GroundWinter)");

	CHECK(EditorTileMapCellStatistics::find_shown_with(cells, {}).is_empty());
	memdelete(front);
	memdelete(other);
	memdelete(closed);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-12: the missing tiles stand first in the list") {
	Ref<TileSet> tile_set = make_forest();
	tile_set->set_path("res://cell_statistics_missing.tres");
	Ref<TileSetAtlasSource> forest = tile_set->get_source(0);
	forest->set_name("Forest");
	forest->remove_tile(WATER);
	TileMapLayer *layer = add_layer(SceneTree::get_singleton()->get_root(), "Ground", make_level(), tile_set);
	EditorTileMapCellStatistics *section = show_section(layer);

	const Tree *list = get_list(section);
	REQUIRE(list);
	REQUIRE(list->get_root());
	REQUIRE(list->get_root()->get_child_count() == 3);
	TreeItem *missing = list->get_root()->get_child(0);
	CHECK(missing->get_text(0) == "Not in cell_statistics_missing.tres");
	CHECK(missing->get_text(1) == "100");
	CHECK(missing->get_text(2) == "8.0 %");
	REQUIRE(missing->get_child_count() == 1);
	CHECK(missing->get_child(0)->get_text(0) == "Source 0, (2, 0)");
	TreeItem *source = list->get_root()->get_child(1);
	CHECK(source->get_text(0) == "Forest (ID: 0)");
	CHECK(source->get_text(1) == "800");
	CHECK(source->get_text(2) == "64.0 %");
	REQUIRE(source->get_child_count() == 2);
	CHECK(source->get_child(0)->get_tooltip_text(0).begins_with("Forest (ID: 0), tile (0, 0)\n500 cells, 40.0 %"));

	memdelete(section);
	memdelete(layer);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-1, REQ-3, REQ-5: values and names have room in a narrow inspector") {
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_cells(make_level(), nullptr);
	SceneTree::get_singleton()->get_root()->add_child(section);
	section->set_size(Size2(268, 600)); // What an inspector 284 px wide leaves for a section.
	SceneTree::get_singleton()->process(0.0);

	const TypedArray<Node> bars = section->find_children("*", "ProgressBar", true, false);
	REQUIRE(bars.size() == 1);
	const ProgressBar *bar = Object::cast_to<ProgressBar>(bars[0]);
	const Label *filled = Object::cast_to<Label>(bar->get_child(0));
	REQUIRE(filled);
	CHECK(filled->get_text() == "83.3 % of 50 x 30");
	CHECK(bar->get_size().height >= filled->get_minimum_size().height);
	CHECK(bar->get_size().width >= filled->get_minimum_size().width);

	const Tree *list = get_list(section);
	REQUIRE(list);
	CHECK(section->get_size().width == 268);
	REQUIRE(list->get_root()->get_child_count() == 2);
	TreeItem *source = list->get_root()->get_child(0);
	const Ref<Font> font = list->get_theme_font(SceneStringName(font));
	const int font_size = list->get_theme_font_size(SceneStringName(font_size));
	const int indent = list->get_theme_constant("item_margin");
	CHECK(source->get_text(0) == "Source 0");
	// The minimum size of a cell with "..." is all but its text.
	CHECK(list->get_column_width(0) >= indent + source->get_minimum_size(0).width + source->get_custom_font(0)->get_string_size("Source 0", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width);
	TreeItem *tile = source->get_child(0);
	CHECK(tile->get_text(0) == "(0, 0)");
	CHECK(list->get_column_width(0) >= 2 * indent + tile->get_minimum_size(0).width + font->get_string_size("(0, 0)", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width);
	memdelete(section);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-3, REQ-20: numbers and shares are whole in a narrow inspector") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	for (int y = 0; y < 100; y++) {
		for (int x = 0; x < 100; x++) {
			cells->set_cell(Vector2i(x, y), 0, Vector2i(x % 20, 0)); // 20 tiles: the list scrolls too.
		}
	}
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_cells(cells, nullptr);
	SceneTree::get_singleton()->get_root()->add_child(section);
	section->set_size(Size2(260, 600)); // An inspector 284 px wide with its scrollbar.
	SceneTree::get_singleton()->process(0.0);

	const Tree *list = get_list(section);
	REQUIRE(list);
	CHECK(list->is_v_scroll_enabled());
	REQUIRE(list->get_root()->get_child_count() == 1);
	TreeItem *source = list->get_root()->get_child(0);
	CHECK(source->get_text(1) == "10,000");
	CHECK(source->get_text(2) == "100.0 %");
	const int font_size = list->get_theme_font_size(SceneStringName(font_size));
	const int margins = list->get_theme_constant("h_separation") + list->get_theme_constant("inner_item_margin_left") + list->get_theme_constant("inner_item_margin_right");
	for (int i = 1; i < 3; i++) {
		CHECK(list->get_column_width(i) >= margins + source->get_custom_font(i)->get_string_size(source->get_text(i), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width);
	}
	memdelete(section);
}

static const Label *find_label(const EditorTileMapCellStatistics *p_section, const String &p_text) {
	const TypedArray<Node> labels = p_section->find_children("*", "Label", true, false);
	for (const Variant &E : labels) {
		const Label *label = Object::cast_to<Label>(E);
		if (label->get_text() == p_text) {
			return label;
		}
	}
	return nullptr;
}

static void check_hint(const Ref<TileMapCells> &p_cells, const String &p_hint) {
	// The labels of the editor theme have a margin, those of the default theme have none.
	Ref<StyleBoxEmpty> label_style;
	label_style.instantiate();
	label_style->set_content_margin_individual(8, 4, 8, 4);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylebox("normal", "Label", label_style);

	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->set_theme(theme);
	section->edit_cells(p_cells, nullptr);
	SceneTree::get_singleton()->get_root()->add_child(section);
	section->set_size(Size2(268, 600));
	SceneTree::get_singleton()->process(0.0);

	const Label *name = find_label(section, "Cells");
	const Label *hint_text = find_label(section, p_hint);
	REQUIRE(name);
	REQUIRE(hint_text);
	// Only in the line of the hint: the popup of Shown With has two scroll hints, which are icons too.
	const TypedArray<Node> icons = hint_text->get_parent()->find_children("*", "TextureRect", true, false);
	REQUIRE(icons.size() == 1);
	const TextureRect *icon = Object::cast_to<TextureRect>(icons[0]);
	CHECK(hint_text->is_visible_in_tree());
	CHECK(name->get_self_modulate().a < 1);
	CHECK(hint_text->get_self_modulate() == name->get_self_modulate());
	CHECK(icon->get_global_position().x == name->get_global_position().x + 8);
	memdelete(section);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-11, REQ-13: the hint is dimmed and starts like the names of the values") {
	check_hint(make_level(), "No open scene shows these cells. Open one to see pictures and names.");
	Ref<TileMapCells> empty;
	empty.instantiate();
	check_hint(empty, "No painted cells.");
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-19: more than 12 rows scroll") {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	add_atlas_source(tile_set, 0, Vector2i(214, 1));
	Ref<TileMapCells> cells;
	cells.instantiate();
	for (int i = 0; i < 11; i++) {
		cells->set_cell(Vector2i(i, 0), 0, Vector2i(i, 0));
	}
	TileMapLayer *layer = add_layer(SceneTree::get_singleton()->get_root(), "Ground", cells, tile_set);
	EditorTileMapCellStatistics *section = show_section(layer);
	const Tree *list = get_list(section);
	REQUIRE(list);
	CHECK_FALSE(list->is_v_scroll_enabled()); // The source and 11 tiles.
	const real_t height = list->get_custom_minimum_size().height;
	CHECK(height > 0);
	memdelete(section);

	for (int i = 11; i < 214; i++) {
		cells->set_cell(Vector2i(i, 0), 0, Vector2i(i, 0));
	}
	section = show_section(layer);
	list = get_list(section);
	REQUIRE(list);
	CHECK(list->is_v_scroll_enabled());
	CHECK(list->get_custom_minimum_size().height == height);
	memdelete(section);
	memdelete(layer);
}

// The engine step that a timer without time scale counts is not changed by SceneTree::process().
static void process_unscaled(double p_delta) {
	SceneTree::get_singleton()->process(p_delta);
	TimeServer::get_singleton()->process(p_delta, p_delta, false, false);
}

static const Timer *get_count_timer(const EditorTileMapCellStatistics *p_section) {
	for (int i = 0; i < p_section->get_child_count(); i++) {
		if (const Timer *timer = Object::cast_to<Timer>(p_section->get_child(i))) {
			return timer;
		}
	}
	return nullptr;
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-23: counts at most twice per second, and never while folded or hidden") {
	// On the TimeServer the test can move the timer of the section, which ignores the time scale.
	TimeServer::get_singleton()->set_used_for_timer_nodes(true);
	SceneTree *scene_tree = SceneTree::get_singleton();
	const Ref<TileMapCells> cells = make_level();
	TileMapLayer *layer = add_layer(scene_tree->get_root(), "Ground", cells, make_forest());
	scene_tree->process(0.0);
	EditorTileMapCellStatistics *section = show_section(layer);
	CHECK(section->get_count_total() == 1);

	// 100 changed cells are one count, after a moment.
	paint_100_cells(cells, 40);
	CHECK(section->get_count_total() == 1);
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 2);
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 2);

	section->fold();
	paint_100_cells(cells, 41);
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 2);
	section->expand();
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 3);

	section->hide();
	paint_100_cells(cells, 42);
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 3);
	const uint64_t before_count_msec = OS::get_singleton()->get_ticks_msec();
	section->show();
	process_unscaled(0.6);
	CHECK(section->get_count_total() == 4);

	// Painted right after a count: the next one waits for the rest of the half second. The section measures the time since
	// the count with the real clock, so the rest is shorter on a slow machine.
	paint_100_cells(cells, 43);
	const double passed = (OS::get_singleton()->get_ticks_msec() - before_count_msec) / 1000.0;
	const Timer *timer = get_count_timer(section);
	REQUIRE(timer);
	const double rest = timer->get_time_left();
	CHECK(rest > 0.04); // Never at once, also when the half second is over.
	CHECK(rest < 0.501);
	CHECK(passed + rest > 0.499);
	process_unscaled(rest - 0.01);
	CHECK(section->get_count_total() == 4);
	process_unscaled(0.02);
	CHECK(section->get_count_total() == 5);

	memdelete(section);
	memdelete(layer);
	TimeServer::get_singleton()->set_used_for_timer_nodes(false);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-6: the fold state is kept in the project metadata of the editor") {
	TileMapLayer *layer = add_layer(SceneTree::get_singleton()->get_root(), "Ground", make_level(), make_forest());
	EditorTileMapCellStatistics *section = show_section(layer);
	CHECK_FALSE(section->is_folded());
	// Registered, so that already the first section of an editor session has its signal.
	CHECK(ClassDB::get_api_type("EditorTileMapCellStatistics") == ClassDB::API_EDITOR);
	section->fold();
	CHECK(bool(EditorSettings::get_singleton()->get_project_metadata("editor_metadata", "tile_cell_statistics_folded", false)));
	memdelete(section);

	section = show_section(layer);
	CHECK(section->is_folded());
	CHECK(section->get_count_total() == 0);
	section->expand();
	memdelete(section);
	memdelete(layer);
}

static void press_button(const EditorTileMapCellStatistics *p_section, const String &p_name) {
	const TypedArray<Node> buttons = p_section->find_children("*", "Button", true, false);
	for (const Variant &E : buttons) {
		Button *button = Object::cast_to<Button>(E);
		if (button->get_accessibility_name() == p_name) {
			button->set_pressed(true);
			button->emit_signal(SceneStringName(pressed));
			return;
		}
	}
	FAIL("No button with this name.");
}

static Ref<Texture2D> scene_preview;
static LocalVector<Callable> preview_callbacks;

static void answer_preview_at_once(const Ref<Resource> &p_scene, const Callable &p_callback) {
	p_callback.call("ID:" + itos(p_scene->get_instance_id()), scene_preview, scene_preview);
}

static void answer_preview_later(const Ref<Resource> &p_scene, const Callable &p_callback) {
	preview_callbacks.push_back(p_callback);
}

// Two scene tiles, the first one painted twice.
static TileMapLayer *add_houses_layer() {
	Node2D *house = memnew(Node2D);
	Ref<TileSetScenesCollectionSource> scenes;
	scenes.instantiate();
	for (int i = 1; i <= 2; i++) {
		house->set_name(vformat("House%d", i));
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(house) == OK);
		scenes->create_scene_tile(scene, i);
	}
	memdelete(house);
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	tile_set->add_source(scenes, 0);
	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_cell(Vector2i(0, 0), 0, Vector2i(0, 0), 1);
	cells->set_cell(Vector2i(1, 0), 0, Vector2i(0, 0), 1);
	cells->set_cell(Vector2i(2, 0), 0, Vector2i(0, 0), 2);
	return add_layer(SceneTree::get_singleton()->get_root(), "Houses", cells, tile_set);
}

static void check_houses(const EditorTileMapCellStatistics *p_section) {
	const Tree *list = get_list(p_section);
	REQUIRE(list);
	REQUIRE(list->get_root());
	REQUIRE(list->get_root()->get_child_count() == 1);
	TreeItem *source = list->get_root()->get_child(0);
	CHECK(source->get_text(1) == "3");
	REQUIRE(source->get_child_count() == 2);
	CHECK(source->get_child(0)->get_text(1) == "2");
	CHECK(source->get_child(1)->get_text(1) == "1");
	for (int i = 0; i < 2; i++) {
		CHECK(p_section->get_row_picture(source->get_child(i)->get_metadata(0)) == scene_preview);
	}
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-4, REQ-5: a cached preview of a scene tile answers while the list is built") {
	Ref<PlaceholderTexture2D> preview;
	preview.instantiate();
	preview->set_size(Size2(64, 64));
	scene_preview = preview;
	TileMapLayer *layer = add_houses_layer();
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_layer(layer);
	section->set_preview_request(callable_mp_static(&answer_preview_at_once));
	SceneTree::get_singleton()->get_root()->add_child(section);
	CHECK(section->get_count_total() == 1);
	check_houses(section);

	memdelete(section);
	memdelete(layer);
	scene_preview.unref();
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-4: a scene tile shows its preview as soon as it is made") {
	Ref<PlaceholderTexture2D> preview;
	preview.instantiate();
	preview->set_size(Size2(64, 64));
	TileMapLayer *layer = add_houses_layer();
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_layer(layer);
	section->set_preview_request(callable_mp_static(&answer_preview_later));
	SceneTree::get_singleton()->get_root()->add_child(section);

	REQUIRE(preview_callbacks.size() == 2); // Each scene is asked for once.
	const Tree *list = get_list(section);
	REQUIRE(list);
	const Ref<Texture2D> icon = section->get_row_picture(list->get_root()->get_child(0)->get_child(0)->get_metadata(0));
	CHECK(icon.is_valid());
	CHECK(icon != preview);
	scene_preview = preview;
	for (const Callable &callback : preview_callbacks) {
		callback.call("ID", preview, preview);
	}
	check_houses(section);
	CHECK(preview_callbacks.size() == 2);

	preview_callbacks.reset();
	memdelete(section);
	memdelete(layer);
	scene_preview.unref();
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-5, REQ-14: the switch waits for the next count after a tile was removed") {
	TimeServer::get_singleton()->set_used_for_timer_nodes(true);
	Ref<TileSet> tile_set = make_forest();
	TileMapLayer *layer = add_layer(SceneTree::get_singleton()->get_root(), "Ground", make_level(), tile_set);
	SceneTree::get_singleton()->process(0.0);
	EditorTileMapCellStatistics *section = show_section(layer);
	press_button(section, "Show tiles as names");
	const Tree *list = get_list(section);
	REQUIRE(list);
	REQUIRE(list->get_root()->get_child_count() == 2);
	CHECK(list->get_root()->get_child(0)->get_child(2)->get_text(0) == "(2, 0)");

	const Ref<TileSetAtlasSource> forest = tile_set->get_source(0);
	forest->remove_tile(WATER);
	{
		ErrorDetector errors;
		press_button(section, "Show tiles as pictures");
		CHECK_FALSE(errors.has_error);
	}
	CHECK(section->get_count_total() == 1);

	process_unscaled(0.6);
	CHECK(section->get_count_total() == 2);
	REQUIRE(list->get_root()->get_child_count() == 3);
	CHECK(list->get_root()->get_child(0)->get_child(0)->get_text(0) == "Source 0, (2, 0)");
	TreeItem *grass = list->get_root()->get_child(1)->get_child(0);
	CHECK(grass->get_text(0).is_empty());
	CHECK(section->get_row_picture(grass->get_metadata(0)) == forest->get_texture());

	memdelete(section);
	memdelete(layer);
	TimeServer::get_singleton()->set_used_for_timer_nodes(false);
}

static LocalVector<TypedArray<Vector2i>> selected_cells;

static void record_selected_cells(const TypedArray<Vector2i> &p_cells) {
	selected_cells.push_back(p_cells);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-15, REQ-16, REQ-18, REQ-21: a row gives its cells to the TileMap editor") {
	Ref<TileSet> tile_set = make_forest();
	const Ref<TileSetAtlasSource> forest = tile_set->get_source(0);
	forest->set_name("Forest");
	forest->remove_tile(TREE);
	const Ref<TileMapCells> cells = make_level();
	TileMapLayer *layer = add_layer(SceneTree::get_singleton()->get_root(), "Ground", cells, tile_set);
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_layer(layer);
	section->set_select_callback(callable_mp_static(&record_selected_cells));
	SceneTree::get_singleton()->get_root()->add_child(section);

	Tree *list = get_list(section);
	REQUIRE(list);
	REQUIRE(list->get_root()->get_child_count() == 3);
	TreeItem *missing = list->get_root()->get_child(0);
	TreeItem *source = list->get_root()->get_child(1);
	REQUIRE(source->get_child_count() == 2);
	TreeItem *water = source->get_child(1);
	CHECK(water->get_tooltip_text(0) == "Forest (ID: 0), tile (2, 0)\n100 cells, 8.0 %\nClick to select these cells in the map.");

	// Enter on the row of the water, of its source and of the missing tiles.
	selected_cells.clear();
	for (TreeItem *item : { water, source, missing }) {
		item->select(0);
		SceneTree::get_singleton()->process(0.0);
		list->emit_signal("item_activated");
		SceneTree::get_singleton()->process(0.0);
	}
	REQUIRE(selected_cells.size() == 3); // Only Enter gives cells, not the selection of a row.
	const TypedArray<Vector2i> water_cells = selected_cells[0];
	CHECK(water_cells.size() == 100);
	for (const Variant &coords : water_cells) {
		CHECK(cells->get_cell_atlas_coords(coords) == WATER);
	}
	CHECK(selected_cells[1].size() == 600);
	const TypedArray<Vector2i> missing_cells = selected_cells[2];
	CHECK(missing_cells.size() == 300);
	for (const Variant &coords : missing_cells) {
		CHECK(cells->get_cell_atlas_coords(coords) == TREE);
	}

	selected_cells.reset();
	memdelete(section);
	memdelete(layer);
}

TEST_CASE("[Editor][EditorTileMapCellStatistics] REQ-11, REQ-17: in a cells file opened alone a row selects nothing") {
	EditorTileMapCellStatistics *section = memnew(EditorTileMapCellStatistics);
	section->edit_cells(make_level(), nullptr);
	SceneTree::get_singleton()->get_root()->add_child(section);

	Tree *list = get_list(section);
	REQUIRE(list);
	REQUIRE(list->get_root()->get_child_count() == 2);
	TreeItem *source = list->get_root()->get_child(0);
	CHECK(source->get_text(0) == "Source 0");
	REQUIRE(source->get_child_count() == 3);
	TreeItem *water = source->get_child(2);
	CHECK(water->get_text(0) == "(2, 0)");
	CHECK(water->get_tooltip_text(0) == "Source 0, tile (2, 0)\n100 cells, 8.0 %");
	CHECK(section->get_row_cells(water->get_metadata(0)).is_empty());

	water->select(0);
	list->emit_signal("item_activated"); // Nothing happens.
	memdelete(section);
}

} // namespace TestTileMapCellStatistics

#endif // TOOLS_ENABLED
