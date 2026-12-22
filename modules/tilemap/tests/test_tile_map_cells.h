/**************************************************************************/
/*  test_tile_map_cells.h                                                 */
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

#include "../tile_map_cells.h"
#include "../tile_map_layer.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/thread.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestTileMapCells {

static const Vector2i WALL(1, 0);

// The example of the data model: walls at (0, 0) and (1, 0), source 0, atlas position (1, 0).
static Vector<uint8_t> make_wall_data() {
	return Vector<uint8_t>{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0 };
}

static Dictionary make_exits(const Vector2i &p_coords, int p_mask) {
	Dictionary exits;
	exits[p_coords] = p_mask;
	return exits;
}

static Ref<TileMapCells> make_walls() {
	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_tile_map_data_from_array(make_wall_data());
	cells->set_path_graph_neighbors(make_exits(Vector2i(1, 0), 11));
	return cells;
}

static void check_walls(const Ref<TileMapCells> &p_cells) {
	CHECK(p_cells->get_used_cells().size() == 2);
	CHECK(p_cells->get_cell_atlas_coords(Vector2i(0, 0)) == WALL);
	CHECK(p_cells->get_cell_atlas_coords(Vector2i(1, 0)) == WALL);
	CHECK(p_cells->get_tile_map_data_as_array() == make_wall_data());
	CHECK(p_cells->get_path_graph_neighbors() == make_exits(Vector2i(1, 0), 11));
}

static Array make_one_emission() {
	Array emissions;
	emissions.push_back(Array());
	return emissions;
}

TEST_CASE("[SceneTree][TileMapCells] REQ-21: cells are created in code without a layer") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	CHECK(cells->get_used_cells().is_empty());
	CHECK(cells->get_used_rect() == Rect2i());
	CHECK(cells->get_tile_map_data_as_array().is_empty());
	CHECK(cells->get_path_graph_neighbors().is_empty());

	for (int x = 0; x < 10; x++) {
		cells->set_cell(Vector2i(x, 0), 0, WALL);
	}
	CHECK(cells->get_used_cells().size() == 10);
	CHECK(cells->get_used_rect() == Rect2i(0, 0, 10, 1));
	CHECK(cells->get_cell_source_id(Vector2i(7, 0)) == 0);
	CHECK(cells->get_cell_atlas_coords(Vector2i(7, 0)) == WALL);
	CHECK(cells->get_cell_alternative_tile(Vector2i(7, 0)) == 0);

	cells->erase_cell(Vector2i(7, 0));
	CHECK(cells->get_cell_source_id(Vector2i(7, 0)) == -1);
	CHECK(cells->get_cell_atlas_coords(Vector2i(7, 0)) == Vector2i(-1, -1));
	CHECK(cells->get_cell_alternative_tile(Vector2i(7, 0)) == -1);
	CHECK(cells->get_used_cells().size() == 9);
	CHECK_FALSE(cells->get_used_cells().has(Vector2i(7, 0)));

	// A cell replaces the one from before, -1 as source or atlas position removes it.
	cells->set_cell(Vector2i(0, 0), 2, Vector2i(3, 4), 5);
	CHECK(cells->get_cell_source_id(Vector2i(0, 0)) == 2);
	CHECK(cells->get_cell_atlas_coords(Vector2i(0, 0)) == Vector2i(3, 4));
	CHECK(cells->get_cell_alternative_tile(Vector2i(0, 0)) == 5);
	cells->set_cell(Vector2i(0, 0));
	CHECK(cells->get_cell_source_id(Vector2i(0, 0)) == -1);
	cells->set_cell(Vector2i(1, 0), 0, Vector2i(-1, -1));
	CHECK(cells->get_cell_source_id(Vector2i(1, 0)) == -1);
	CHECK(cells->get_used_rect() == Rect2i(2, 0, 8, 1));

	cells->set_cell(Vector2i(-3, -2), 0, WALL);
	CHECK(cells->get_used_rect() == Rect2i(-3, -2, 13, 3));
}

TEST_CASE("[SceneTree][TileMapCells] REQ-21: painted exits stay when cells are removed") {
	const Ref<TileMapCells> cells = make_walls();
	const Dictionary exits = make_exits(Vector2i(1, 0), 11);

	cells->erase_cell(Vector2i(1, 0));
	CHECK(cells->get_path_graph_neighbors() == exits);
	cells->clear();
	CHECK(cells->get_used_cells().is_empty());
	CHECK(cells->get_path_graph_neighbors() == exits);
	cells->set_tile_map_data_from_array(make_wall_data());
	CHECK(cells->get_path_graph_neighbors() == exits);
	cells->set_tile_map_data_from_array(Vector<uint8_t>());
	CHECK(cells->get_used_cells().is_empty());
	CHECK(cells->get_path_graph_neighbors() == exits);

	// The getter returns a copy.
	Dictionary copy = cells->get_path_graph_neighbors();
	copy[Vector2i(0, 0)] = 255;
	CHECK(cells->get_path_graph_neighbors() == exits);
	cells->set_path_graph_neighbors(copy);
	CHECK(cells->get_path_graph_neighbors() == copy);
	cells->set_path_graph_neighbors(Dictionary());
	CHECK(cells->get_path_graph_neighbors().is_empty());
}

TEST_CASE("[SceneTree][TileMapCells] REQ-21: changed comes once at the end of the frame") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	SIGNAL_WATCH(*cells, "changed");

	for (int x = 0; x < 100; x++) {
		cells->set_cell(Vector2i(x, 0), 0, WALL);
	}
	cells->erase_cell(Vector2i(5, 0));
	cells->set_path_graph_neighbors(make_exits(Vector2i(1, 0), 11));
	SIGNAL_CHECK_FALSE("changed");
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());

	// The next frame has its own signal.
	cells->clear();
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());

	cells->set_tile_map_data_from_array(make_wall_data());
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());

	// Nothing changes, no signal.
	cells->set_cell(Vector2i(0, 0), 0, WALL);
	cells->erase_cell(Vector2i(50, 50));
	cells->set_tile_map_data_from_array(make_wall_data());
	cells->set_path_graph_neighbors(make_exits(Vector2i(1, 0), 11));
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");

	SIGNAL_UNWATCH(*cells, "changed");
}

static void build_map(void *p_cells) {
	TileMapCells *cells = static_cast<TileMapCells *>(p_cells);
	for (int x = 0; x < 100; x++) {
		cells->set_cell(Vector2i(x, 0), 0, WALL);
	}
}

TEST_CASE("[SceneTree][TileMapCells] REQ-21: cells are filled in a thread") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	SIGNAL_WATCH(*cells, "changed");

	Thread thread;
	thread.start(&build_map, cells.ptr());
	thread.wait_to_finish();
	CHECK(cells->get_used_cells().size() == 100);
	CHECK(cells->get_used_rect() == Rect2i(0, 0, 100, 1));

	SIGNAL_CHECK_FALSE("changed");
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());
	SIGNAL_UNWATCH(*cells, "changed");
}

TEST_CASE("[SceneTree][TileMapCells] REQ-15: the bytes are those of TileMapLayer") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	cells->set_tile_map_data_from_array(make_wall_data());
	const TypedArray<Vector2i> used_cells = cells->get_used_cells();
	REQUIRE(used_cells.size() == 2);
	CHECK(used_cells.has(Vector2i(0, 0)));
	CHECK(used_cells.has(Vector2i(1, 0)));
	CHECK(cells->get_cell_source_id(Vector2i(1, 0)) == 0);
	CHECK(cells->get_cell_atlas_coords(Vector2i(1, 0)) == WALL);
	CHECK(cells->get_cell_alternative_tile(Vector2i(1, 0)) == 0);
	CHECK(cells->get_tile_map_data_as_array() == make_wall_data());

	// Both ends of the range survive, and a layer writes and reads the same bytes.
	cells->set_cell(Vector2i(-32768, 32767), 32767, Vector2i(32767, 0), 32767);
	const Vector<uint8_t> data = cells->get_tile_map_data_as_array();
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_tile_map_data_from_array(data);
	CHECK(layer->get_cell_source_id(Vector2i(-32768, 32767)) == 32767);
	CHECK(layer->get_tile_map_data_as_array() == data);

	Ref<TileMapCells> copy;
	copy.instantiate();
	copy->set_tile_map_data_from_array(layer->get_tile_map_data_as_array());
	CHECK(copy->get_cell_source_id(Vector2i(-32768, 32767)) == 32767);
	CHECK(copy->get_cell_atlas_coords(Vector2i(-32768, 32767)) == Vector2i(32767, 0));
	CHECK(copy->get_cell_alternative_tile(Vector2i(-32768, 32767)) == 32767);
	CHECK(copy->get_tile_map_data_as_array() == data);
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-15: saved and loaded, cells and exits are the same") {
	const Ref<TileMapCells> cells = make_walls();
	for (const String &file : { String("tile_map_cells.tres"), String("tile_map_cells.res") }) {
		const String path = TestUtils::get_temp_path(file);
		REQUIRE(ResourceSaver::save(cells, path) == OK);
		const Ref<TileMapCells> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		check_walls(loaded);
		CHECK(loaded->is_local_to_scene());
	}
	check_walls(cells->duplicate());
}

TEST_CASE("[SceneTree][TileMapCells] REQ-15: resource_local_to_scene is on and only saved when off") {
	const Ref<TileMapCells> cells = make_walls();
	CHECK(cells->is_local_to_scene());
	CHECK(ClassDB::class_get_default_property_value("TileMapCells", "resource_local_to_scene") == Variant(true));

	const String path = TestUtils::get_temp_path("tile_map_cells_local.tres");
	REQUIRE(ResourceSaver::save(cells, path) == OK);
	CHECK_FALSE(FileAccess::get_file_as_string(path).contains("resource_local_to_scene"));

	cells->set_local_to_scene(false);
	REQUIRE(ResourceSaver::save(cells, path) == OK);
	CHECK(FileAccess::get_file_as_string(path).contains("resource_local_to_scene = false"));
	const Ref<TileMapCells> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK_FALSE(loaded->is_local_to_scene());
}

TEST_CASE("[SceneTree][TileMapCells] REQ-17: a number out of range changes nothing") {
	const Ref<TileMapCells> cells = make_walls();
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(*cells, "changed");
	ErrorDetector errors;

	ERR_PRINT_OFF;
	for (const Vector2i &coords : { Vector2i(40000, 0), Vector2i(0, 32768), Vector2i(-32769, 0), Vector2i(0, -32769) }) {
		errors.clear();
		cells->set_cell(coords, 0, WALL);
		CHECK(errors.has_error);
	}
	errors.clear();
	cells->set_cell(Vector2i(0, 0), 32768, WALL);
	CHECK(errors.has_error);
	errors.clear();
	cells->set_cell(Vector2i(0, 0), 0, Vector2i(32768, 0));
	CHECK(errors.has_error);
	errors.clear();
	cells->set_cell(Vector2i(0, 0), 0, WALL, 32768);
	CHECK(errors.has_error);
	ERR_PRINT_ON;

	// Only set_cell() reports it.
	errors.clear();
	cells->erase_cell(Vector2i(40000, 0));
	CHECK(cells->get_cell_source_id(Vector2i(40000, 0)) == -1);
	CHECK(cells->get_cell_atlas_coords(Vector2i(40000, 0)) == Vector2i(-1, -1));
	CHECK(cells->get_cell_alternative_tile(Vector2i(40000, 0)) == -1);
	CHECK_FALSE(errors.has_error);

	check_walls(cells);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*cells, "changed");
}

TEST_CASE("[SceneTree][TileMapCells] REQ-17: broken data changes nothing") {
	const Ref<TileMapCells> cells = make_walls();
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(*cells, "changed");
	ErrorDetector errors;

	Vector<uint8_t> cut_off = make_wall_data();
	cut_off.resize(cut_off.size() - 1);
	Vector<uint8_t> unknown_format = make_wall_data();
	unknown_format.set(0, 1);
	const Vector<uint8_t> no_format = { 0 };

	ERR_PRINT_OFF;
	for (const Vector<uint8_t> &data : { cut_off, unknown_format, no_format }) {
		errors.clear();
		cells->set_tile_map_data_from_array(data);
		CHECK(errors.has_error);
	}

	// One wrong entry refuses the whole dictionary.
	Dictionary exits = make_exits(Vector2i(0, 0), 3);
	exits[Vector2i(1, 0)] = 256;
	errors.clear();
	cells->set_path_graph_neighbors(exits);
	CHECK(errors.has_error);
	exits[Vector2i(1, 0)] = -1;
	errors.clear();
	cells->set_path_graph_neighbors(exits);
	CHECK(errors.has_error);
	errors.clear();
	cells->set_path_graph_neighbors(make_exits(Vector2i(40000, 0), 3));
	CHECK(errors.has_error);

	// So does a key that is no Vector2i or a value that is no int, also next to a good entry.
	Dictionary wrong_key;
	wrong_key["a"] = 1;
	Dictionary wrong_value;
	wrong_value[Vector2i(0, 0)] = "x";
	Dictionary second_wrong = make_exits(Vector2i(0, 0), 3);
	second_wrong[Vector2(1, 0)] = 3;
	for (const Dictionary &value : { wrong_key, wrong_value, second_wrong }) {
		errors.clear();
		cells->set_path_graph_neighbors(value);
		CHECK(errors.has_error);
		CHECK(cells->get_path_graph_neighbors() == make_exits(Vector2i(1, 0), 11));
	}
	ERR_PRINT_ON;

	check_walls(cells);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*cells, "changed");
}

} // namespace TestTileMapCells
