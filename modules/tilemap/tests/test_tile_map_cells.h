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
#include "../tile_map_path_graph.h"

#ifdef TOOLS_ENABLED
#include "../editor/tiles_editor_plugin.h"
#endif

#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/variant/typed_dictionary.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/inspector/multi_node_edit.h"
#include "servers/rendering/rendering_server.h"
#endif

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

// The bytes of these cells in the order of the map.
static Vector<uint8_t> make_data(const HashMap<Vector2i, TileMapCell> &p_cells) {
	Vector<uint8_t> data;
	if (p_cells.is_empty()) {
		return data;
	}
	data.resize(2 + p_cells.size() * 12);
	uint8_t *ptr = data.ptrw();
	encode_uint16(0, ptr);
	ptr += 2;
	for (const KeyValue<Vector2i, TileMapCell> &E : p_cells) {
		for (const int value : { E.key.x, E.key.y, int(E.value.source_id), int(E.value.coord_x), int(E.value.coord_y), int(E.value.alternative_tile) }) {
			encode_uint16(value, ptr);
			ptr += 2;
		}
	}
	return data;
}

TEST_CASE("[SceneTree][TileMapCells] The cells keep the order of adding, also after erasing (#3245)") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	HashMap<Vector2i, TileMapCell> expected; // Keeps the order of adding too. The cells were one until 0.4.0.
	RandomPCG random(3245);

	int wrong_cells = 0;
	int wrong_data = 0;
	for (int step = 0; step < 20000; step++) {
		// Parts that mostly add and parts that mostly erase, so that the table grows and shrinks.
		const bool adds = random.rand(10) < ((step / 2500) % 2 == 0 ? 9u : 1u);
		// Few coordinates, so that many are hit again. The ends of the range are among them.
		const int numbers[] = { INT16_MIN, INT16_MAX, int(random.rand(40)) - 20, int(random.rand(40)) - 20 };
		const Vector2i coords(numbers[random.rand(4)], numbers[random.rand(4)]);
		if (adds) {
			const TileMapCell cell(random.rand(2) * INT16_MAX, Vector2i(random.rand(3), INT16_MAX), random.rand(2));
			cells->set_cell(coords, cell.source_id, cell.get_atlas_coords(), cell.alternative_tile);
			expected[coords] = cell;
		} else {
			cells->erase_cell(coords);
			expected.erase(coords);
		}
		const Vector2i other(coords.y, coords.x);
		const TileMapCell *cell = expected.getptr(other);
		wrong_cells += cells->get_cell_source_id(other) != (cell ? cell->source_id : -1);
		wrong_cells += cells->get_cell_atlas_coords(other) != (cell ? cell->get_atlas_coords() : Vector2i(-1, -1));
		if (step % 100 == 0) {
			wrong_data += cells->get_tile_map_data_as_array() != make_data(expected);
		}
	}
	CHECK(wrong_cells == 0);
	CHECK(wrong_data == 0);

	// A file that is loaded and saved again has the same bytes.
	for (int i = 0; i < 1000; i++) {
		cells->set_cell(Vector2i(i * 7919 % 1000, i), 0, WALL);
		if (i % 3 == 0) {
			cells->erase_cell(Vector2i(i / 2 * 7919 % 1000, i / 2));
		}
	}
	const String path = TestUtils::get_temp_path("tile_map_cells_order.tres");
	REQUIRE(ResourceSaver::save(cells, path) == OK);
	const Vector<uint8_t> file = FileAccess::get_file_as_bytes(path);
	const Ref<TileMapCells> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	REQUIRE(ResourceSaver::save(loaded, path) == OK);
	CHECK(loaded->get_tile_map_data_as_array() == cells->get_tile_map_data_as_array());
	CHECK(FileAccess::get_file_as_bytes(path) == file);
}

TEST_CASE("[SceneTree][TileMapCells] The exits keep their order and tell what changed (#3245)") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	Dictionary exits;
	for (const Vector2i &coords : { Vector2i(5, 0), Vector2i(-32768, 32767), Vector2i(0, 0), Vector2i(3, 2) }) {
		exits[coords] = 255;
	}
	cells->set_path_graph_neighbors(exits);
	CHECK(cells->get_path_graph_neighbors() == exits);
	CHECK(cells->get_path_graph_neighbors().keys() == exits.keys());
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(*cells, "changed");

	// Another order alone is no change.
	Dictionary other_order;
	const Array keys = exits.keys();
	for (int i = keys.size() - 1; i >= 0; i--) {
		other_order[keys[i]] = 255;
	}
	cells->set_path_graph_neighbors(other_order);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE("changed");
	CHECK(cells->get_path_graph_neighbors().keys() == keys);

	// Another mask is one, and so is an exit that is gone.
	exits[Vector2i(0, 0)] = 0;
	cells->set_path_graph_neighbors(exits);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());
	CHECK(cells->get_path_graph_neighbors() == exits);
	exits.erase(Vector2i(-32768, 32767));
	cells->set_path_graph_neighbors(exits);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());
	CHECK(cells->get_path_graph_neighbors() == exits);

	// An empty dictionary removes them all without an error, whatever the type of its keys.
	ErrorDetector errors;
	cells->set_path_graph_neighbors(TypedDictionary<String, int>());
	CHECK_FALSE(errors.has_error);
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK("changed", make_one_emission());
	CHECK(cells->get_path_graph_neighbors().is_empty());
	SIGNAL_UNWATCH(*cells, "changed");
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

static const char *EXITS_META = TileMapPathGraph::PAINTED_NEIGHBORS_META;

// Source 0 with the tile WALL. It fills the terrain 0 of the terrain set 0.
static Ref<TileSet> make_tile_set() {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	tile_set->set_tile_size(Size2i(16, 16));
	tile_set->add_terrain_set();
	tile_set->add_terrain(0);

	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(Size2(32, 16));
	Ref<TileSetAtlasSource> atlas;
	atlas.instantiate();
	atlas->set_texture(texture);
	tile_set->add_source(atlas, 0);
	atlas->create_tile(WALL);
	atlas->get_tile_data(WALL, 0)->set_terrain_set(0);
	atlas->get_tile_data(WALL, 0)->set_terrain(0);
	return tile_set;
}

// Two layers, `Walls` and `WallShadow`, that share the walls and the exit of make_walls().
static Node2D *make_level() {
	Node2D *level = memnew(Node2D);
	level->set_name("Level");
	const Ref<TileMapCells> cells = make_walls();
	for (const String &name : { String("WallShadow"), String("Walls") }) {
		TileMapLayer *layer = memnew(TileMapLayer);
		layer->set_name(name);
		level->add_child(layer);
		layer->set_owner(level);
		layer->set_shared_cells(cells);
	}
	return level;
}

static TileMapLayer *get_layer(const Node *p_level, const String &p_name) {
	return Object::cast_to<TileMapLayer>(p_level->get_node(NodePath(p_name)));
}

static String save_scene(Node *p_root, const String &p_path) {
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(p_root) == OK);
	REQUIRE(ResourceSaver::save(scene, p_path) == OK);
	return FileAccess::get_file_as_string(p_path);
}

static Node *load_scene(const String &p_path) {
	const Ref<PackedScene> scene = ResourceLoader::load(p_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(scene.is_valid());
	Node *root = scene->instantiate();
	REQUIRE(root);
	return root;
}

static bool is_drawn(const TileMapLayer *p_layer, const Vector2i &p_coords) {
	return p_layer->get_rendering_public_coords_of_cell(p_coords) != Vector2i(INT32_MIN, INT32_MIN);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-1, REQ-3: layers show the same cells and follow every change") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	for (int x = 0; x < 10; x++) {
		cells->set_cell(Vector2i(x, 0), 0, WALL);
	}
	TileMapLayer *walls = memnew(TileMapLayer);
	TileMapLayer *shadow = memnew(TileMapLayer);
	CHECK(walls->get_shared_cells().is_null());
	walls->set_cell(Vector2i(20, 20), 0, WALL); // Own cells are replaced.
	walls->set_shared_cells(cells);
	shadow->set_shared_cells(cells);
	CHECK(walls->get_shared_cells() == cells);
	CHECK(walls->get_used_cells().size() == 10);
	CHECK(shadow->get_used_rect() == Rect2i(0, 0, 10, 1));
	CHECK(shadow->get_cell_atlas_coords(Vector2i(7, 0)) == WALL);

	// From a layer.
	walls->erase_cell(Vector2i(7, 0));
	CHECK(shadow->get_cell_source_id(Vector2i(7, 0)) == -1);
	CHECK(cells->get_cell_source_id(Vector2i(7, 0)) == -1);
	CHECK(walls->get_used_cells().size() == 9);
	shadow->set_cell(Vector2i(0, 5), 2, Vector2i(3, 4), 1);
	CHECK(walls->get_cell_source_id(Vector2i(0, 5)) == 2);
	CHECK(walls->get_cell_atlas_coords(Vector2i(0, 5)) == Vector2i(3, 4));
	CHECK(walls->get_cell_alternative_tile(Vector2i(0, 5)) == 1);
	CHECK(walls->get_used_rect() == Rect2i(0, 0, 10, 6));

	// From the cells.
	cells->set_cell(Vector2i(0, 0), 1, Vector2i(2, 2));
	CHECK(walls->get_cell_source_id(Vector2i(0, 0)) == 1);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(0, 0)) == Vector2i(2, 2));
	cells->set_tile_map_data_from_array(make_wall_data());
	CHECK(walls->get_used_cells().size() == 2);
	CHECK(shadow->get_used_cells().size() == 2);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(0, 0)) == WALL);
	CHECK(walls->get_tile_map_data_as_array() == make_wall_data());

	walls->clear();
	CHECK(cells->get_used_cells().is_empty());
	CHECK(shadow->get_used_cells().is_empty());
	CHECK(shadow->get_used_rect() == Rect2i());

	memdelete(walls);
	memdelete(shadow);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-2: a change in one layer is drawn in the others") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	TileMapLayer *shadow = get_layer(level, "WallShadow");
	walls->set_tile_set(make_tile_set());
	shadow->set_tile_set(make_tile_set());
	SceneTree::get_singleton()->get_root()->add_child(level);
	MessageQueue::get_singleton()->flush();
	CHECK(is_drawn(shadow, Vector2i(1, 0)));
	CHECK_FALSE(is_drawn(shadow, Vector2i(3, 0)));

	walls->set_cell(Vector2i(3, 0), 0, WALL);
	walls->erase_cell(Vector2i(1, 0));
	MessageQueue::get_singleton()->flush();
	for (const TileMapLayer *layer : { walls, shadow }) {
		CHECK(is_drawn(layer, Vector2i(0, 0)));
		CHECK_FALSE(is_drawn(layer, Vector2i(1, 0)));
		CHECK(is_drawn(layer, Vector2i(3, 0)));
	}
	memdelete(level);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-3: a removed layer leaves the cells and the other layers alone") {
	const Ref<TileMapCells> cells = make_walls();
	TileMapLayer *walls = memnew(TileMapLayer);
	TileMapLayer *shadow = memnew(TileMapLayer);
	walls->set_shared_cells(cells);
	shadow->set_shared_cells(cells);
	CHECK(cells->get_reference_count() == 3);

	memdelete(shadow);
	CHECK(cells->get_reference_count() == 2);
	check_walls(cells);
	CHECK(walls->get_used_cells().size() == 2);
	cells->erase_cell(Vector2i(0, 0));
	CHECK(walls->get_used_cells().size() == 1);
	memdelete(walls);
	CHECK(cells->get_used_cells().size() == 1);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-4: each layer keeps its own TileSet and properties") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	TileMapLayer *shadow = get_layer(level, "WallShadow");
	TileMapLayer *minimap = memnew(TileMapLayer); // Without a TileSet.
	level->add_child(minimap);
	minimap->set_shared_cells(walls->get_shared_cells());
	shadow->set_position(Point2(5, 5));
	shadow->set_self_modulate(Color(0, 0, 0, 0.42));
	shadow->set_collision_enabled(false);
	shadow->set_navigation_enabled(false);
	CHECK(walls->get_position() == Point2());
	CHECK(walls->get_self_modulate() == Color(1, 1, 1, 1));
	CHECK(walls->is_collision_enabled());
	CHECK(walls->is_navigation_enabled());

	const Ref<TileSet> winter = make_tile_set();
	winter->remove_source(0);
	walls->set_tile_set(make_tile_set());
	shadow->set_tile_set(winter);
	CHECK(walls->get_tile_set() != shadow->get_tile_set());

	// A cell without a tile shows nothing, stays in the list and is no error.
	ErrorDetector errors;
	SceneTree::get_singleton()->get_root()->add_child(level);
	MessageQueue::get_singleton()->flush();
	CHECK(is_drawn(walls, Vector2i(0, 0)));
	CHECK_FALSE(is_drawn(shadow, Vector2i(0, 0)));
	CHECK_FALSE(is_drawn(minimap, Vector2i(0, 0)));
	CHECK(walls->get_cell_tile_data(Vector2i(0, 0)) != nullptr);
	CHECK(shadow->get_cell_tile_data(Vector2i(0, 0)) == nullptr);
	CHECK(minimap->get_cell_tile_data(Vector2i(0, 0)) == nullptr);
	CHECK(shadow->get_used_cells().size() == 2);
	check_walls(walls->get_shared_cells());
	CHECK_FALSE(errors.has_error);
	memdelete(level);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-13: patterns, terrains and fix_invalid_tiles() change all layers") {
	Ref<TileMapCells> cells;
	cells.instantiate();
	TileMapLayer *walls = memnew(TileMapLayer);
	TileMapLayer *shadow = memnew(TileMapLayer);
	walls->set_tile_set(make_tile_set());
	walls->set_shared_cells(cells);
	shadow->set_shared_cells(cells);

	Ref<TileMapPattern> pattern;
	pattern.instantiate();
	pattern->set_cell(Vector2i(0, 0), 0, WALL);
	pattern->set_cell(Vector2i(1, 0), 0, WALL);
	walls->set_pattern(Vector2i(4, 4), pattern);
	CHECK(shadow->get_used_cells().size() == 2);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(4, 4)) == WALL);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(5, 4)) == WALL);

	TypedArray<Vector2i> connect;
	connect.push_back(Vector2i(20, 20));
	walls->set_cells_terrain_connect(connect, 0, 0);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(20, 20)) == WALL);
	TypedArray<Vector2i> path;
	path.push_back(Vector2i(-20, -20));
	walls->set_cells_terrain_path(path, 0, 0);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(-20, -20)) == WALL);
	CHECK(cells->get_used_cells().size() == 4);

	// Also a cell that only the TileSet of the calling layer does not have.
	cells->set_cell(Vector2i(0, 0), 7, WALL);
	cells->set_cell(Vector2i(1, 0), 0, Vector2i(0, 0));
	walls->fix_invalid_tiles();
	CHECK(shadow->get_cell_source_id(Vector2i(0, 0)) == -1);
	CHECK(shadow->get_cell_source_id(Vector2i(1, 0)) == -1);
	CHECK(cells->get_used_cells().size() == 4);

	memdelete(walls);
	memdelete(shadow);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-8: copy_cells() makes a layer unique") {
	TileMapLayer *walls = memnew(TileMapLayer);
	TileMapLayer *shadow = memnew(TileMapLayer);
	CHECK(walls->copy_cells().is_valid()); // Empty, never null.
	CHECK(walls->copy_cells()->get_used_cells().is_empty());

	// The painted cells and exits move along.
	walls->set_tile_map_data_from_array(make_wall_data());
	walls->set_meta(EXITS_META, make_exits(Vector2i(1, 0), 11));
	const Ref<TileMapCells> cells = walls->copy_cells();
	check_walls(cells);
	CHECK(walls->get_shared_cells().is_null());
	cells->erase_cell(Vector2i(0, 0)); // Not connected yet.
	CHECK(walls->get_cell_source_id(Vector2i(0, 0)) == 0);

	walls->set_shared_cells(walls->copy_cells());
	shadow->set_shared_cells(walls->get_shared_cells());
	check_walls(shadow->get_shared_cells());
	CHECK_FALSE(walls->has_meta(EXITS_META)); // The exits are in the cells now.

	// Make unique: later changes stay apart.
	walls->set_shared_cells(walls->copy_cells());
	CHECK(walls->get_shared_cells() != shadow->get_shared_cells());
	check_walls(walls->get_shared_cells());
	walls->erase_cell(Vector2i(0, 0));
	shadow->set_cell(Vector2i(9, 9), 0, WALL);
	CHECK(shadow->get_cell_source_id(Vector2i(0, 0)) == 0);
	CHECK(walls->get_cell_source_id(Vector2i(9, 9)) == -1);

	memdelete(walls);
	memdelete(shadow);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-9: a layer that stops sharing keeps its cells and exits") {
	const Ref<TileMapCells> cells = make_walls();
	TileMapLayer *walls = memnew(TileMapLayer);
	TileMapLayer *shadow = memnew(TileMapLayer);
	walls->set_shared_cells(cells);
	shadow->set_shared_cells(cells);

	shadow->set_shared_cells(Ref<TileMapCells>());
	CHECK(shadow->get_shared_cells().is_null());
	CHECK(shadow->get_tile_map_data_as_array() == make_wall_data());
	CHECK(Dictionary(shadow->get_meta(EXITS_META)) == make_exits(Vector2i(1, 0), 11));

	walls->erase_cell(Vector2i(0, 0));
	CHECK(shadow->get_cell_source_id(Vector2i(0, 0)) == 0);
	shadow->set_cell(Vector2i(9, 9), 0, WALL);
	CHECK(cells->get_cell_source_id(Vector2i(9, 9)) == -1);

	// Without exits there is no metadata.
	cells->set_path_graph_neighbors(Dictionary());
	walls->set_shared_cells(Ref<TileMapCells>());
	CHECK_FALSE(walls->has_meta(EXITS_META));

	memdelete(walls);
	memdelete(shadow);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-17: wrong values on a sharing layer change nothing") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	const Ref<TileMapCells> cells = walls->get_shared_cells();
	Vector<uint8_t> cut_off = make_wall_data();
	cut_off.resize(cut_off.size() - 1);
	ErrorDetector errors;

	ERR_PRINT_OFF;
	walls->set_cell(Vector2i(40000, 0), 0, WALL);
	CHECK(errors.has_error);
	CHECK(walls->get_cell_source_id(Vector2i(40000, 0)) == -1);

	// Outside and inside the scene tree.
	errors.clear();
	walls->set_tile_map_data_from_array(cut_off);
	CHECK(errors.has_error);
	CHECK(walls->get_shared_cells() == cells);
	SceneTree::get_singleton()->get_root()->add_child(level);
	errors.clear();
	walls->set_tile_map_data_from_array(cut_off);
	CHECK(errors.has_error);
	CHECK(walls->get_shared_cells() == cells);
	ERR_PRINT_ON;

	check_walls(cells);
	CHECK(walls->get_used_cells().size() == 2);
	memdelete(level);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-5: a layer without shared cells is saved as before") {
	// Six wall cells: above 64 bytes the file holds base64.
	const Vector<uint8_t> long_data = {
		0, 0,
		0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
		1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
		2, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
		3, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
		4, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
		5, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0
	};
	Node2D *level = memnew(Node2D);
	level->set_name("Level");
	TileMapLayer *walls = memnew(TileMapLayer);
	walls->set_name("Walls");
	level->add_child(walls);
	walls->set_owner(level);
	walls->set_tile_map_data_from_array(long_data);
	walls->set_meta(EXITS_META, make_exits(Vector2i(1, 0), 11));

	const String text = save_scene(level, TestUtils::get_temp_path("tile_map_cells_own.tscn"));
	CHECK(text.contains("\ntile_map_data = PackedByteArray(\"AAAAAAAAAAABAAAAAAABAAAAAAABAAAAAAACAAAAAAABAAAAAAADAAAAAAABAAAAAAAEAAAAAAABAAAAAAAFAAAAAAABAAAAAAA=\")\n"));
	CHECK(text.contains("\nmetadata/path_graph_neighbors = {\nVector2i(1, 0): 11\n}\n"));
	CHECK_FALSE(text.contains("shared_cells"));
	CHECK_FALSE(text.contains("TileMapCells"));

	// Loaded and saved again, the nodes look the same.
	Node *loaded = load_scene(TestUtils::get_temp_path("tile_map_cells_own.tscn"));
	const String again = save_scene(loaded, TestUtils::get_temp_path("tile_map_cells_own_again.tscn"));
	REQUIRE(text.contains("[node"));
	CHECK(again.substr(again.find("[node")) == text.substr(text.find("[node")));

	// Also after sharing and stopping again.
	walls->set_shared_cells(walls->copy_cells());
	walls->set_shared_cells(Ref<TileMapCells>());
	const String stopped = save_scene(level, TestUtils::get_temp_path("tile_map_cells_stopped.tscn"));
	CHECK(stopped.contains("\ntile_map_data = PackedByteArray(\"AAAAAAAAAAABAAAAAAABAAAAAAABAAAAAAACAAAAAAABAAAAAAADAAAAAAABAAAAAAAEAAAAAAABAAAAAAAFAAAAAAABAAAAAAA=\")\n"));
	CHECK(stopped.contains("\nmetadata/path_graph_neighbors = {\nVector2i(1, 0): 11\n}\n"));
	CHECK_FALSE(stopped.contains("shared_cells"));

	memdelete(level);
	memdelete(loaded);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-7, REQ-14: shared cells are saved once and copied for each start") {
	const String path = TestUtils::get_temp_path("tile_map_cells_shared.tscn");
	Node2D *level = make_level();
	const String text = save_scene(level, path);
	CHECK(text.count("[sub_resource type=\"TileMapCells\"") == 1);
	CHECK(text.count("tile_map_data = ") == 1); // Only in the resource.
	CHECK(text.count("shared_cells = SubResource(") == 2);
	CHECK_FALSE(text.contains("metadata/path_graph_neighbors"));

	// A duplicate shares the cells too.
	TileMapLayer *walls = get_layer(level, "Walls");
	TileMapLayer *copy = Object::cast_to<TileMapLayer>(walls->duplicate());
	REQUIRE(copy);
	CHECK(copy->get_shared_cells() == walls->get_shared_cells());
	walls->erase_cell(Vector2i(0, 0));
	CHECK(copy->get_cell_source_id(Vector2i(0, 0)) == -1);
	memdelete(copy);
	memdelete(level);

	const Ref<PackedScene> scene = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(scene.is_valid());
	Node *first = scene->instantiate();
	const Ref<TileMapCells> first_cells = get_layer(first, "Walls")->get_shared_cells();
	REQUIRE(first_cells.is_valid());
	CHECK(get_layer(first, "WallShadow")->get_shared_cells() == first_cells);
	check_walls(first_cells);
	get_layer(first, "Walls")->erase_cell(Vector2i(0, 0));
	CHECK(get_layer(first, "WallShadow")->get_cell_source_id(Vector2i(0, 0)) == -1);

	// The level starts again: the wall is back.
	Node *second = scene->instantiate();
	const Ref<TileMapCells> second_cells = get_layer(second, "Walls")->get_shared_cells();
	REQUIRE(second_cells.is_valid());
	CHECK(second_cells != first_cells);
	CHECK(get_layer(second, "WallShadow")->get_shared_cells() == second_cells);
	check_walls(second_cells);
	CHECK(first_cells->get_used_cells().size() == 1);

	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-5: tile_map_data ends the sharing only outside the scene tree") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	TileMapLayer *shadow = get_layer(level, "WallShadow");
	const Ref<TileMapCells> cells = walls->get_shared_cells();
	Ref<TileMapCells> other;
	other.instantiate();
	other->set_cell(Vector2i(5, 5), 0, WALL);
	ErrorDetector errors;

	ERR_PRINT_OFF;
	walls->set_tile_map_data_from_array(other->get_tile_map_data_as_array());
	ERR_PRINT_ON;
	CHECK(errors.has_error); // The warning.
	CHECK(walls->get_shared_cells().is_null());
	CHECK(walls->get_used_cells().size() == 1);
	CHECK(walls->get_cell_atlas_coords(Vector2i(5, 5)) == WALL);
	CHECK(shadow->get_shared_cells() == cells);
	check_walls(cells);

	// In the scene tree it changes the shared cells.
	walls->set_shared_cells(cells);
	SceneTree::get_singleton()->get_root()->add_child(level);
	errors.clear();
	walls->set_tile_map_data_from_array(other->get_tile_map_data_as_array());
	CHECK_FALSE(errors.has_error);
	CHECK(walls->get_shared_cells() == cells);
	CHECK(shadow->get_used_cells().size() == 1);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(5, 5)) == WALL);
	memdelete(level);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-5: own cells and exits of an inherited scene win") {
	const String base_path = TestUtils::get_temp_path("tile_map_cells_base.tscn");
	const String level_path = TestUtils::get_temp_path("tile_map_cells_level.tscn");
	Node2D *base = make_level();
	CHECK_FALSE(save_scene(base, base_path).is_empty());
	memdelete(base);
	const String header = "[gd_scene format=3]\n\n[ext_resource type=\"PackedScene\" path=\"" + base_path + "\" id=\"1\"]\n\n[node name=\"Level\" instance=ExtResource(\"1\")]\n\n[node name=\"Walls\" parent=\".\" index=\"1\"]\n";
	const String own_cells = "tile_map_data = PackedByteArray(\"AAAAAAAAAAABAAAAAAA=\")\n"; // A wall at (0, 0).
	const String own_exits = "metadata/path_graph_neighbors = {\nVector2i(0, 0): 3\n}\n";
	ErrorDetector errors;

	for (const String &own : { own_cells, own_cells + own_exits, own_exits }) {
		const Ref<FileAccess> file = FileAccess::open(level_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(header + own);
		file->close();

		errors.clear();
		ERR_PRINT_OFF;
		Node *level = load_scene(level_path);
		SceneTree::get_singleton()->get_root()->add_child(level);
		ERR_PRINT_ON;
		CHECK(errors.has_error); // The warning.

		const TileMapLayer *walls = get_layer(level, "Walls");
		CHECK(walls->get_shared_cells().is_null());
		CHECK(walls->get_used_cells().size() == (own.contains("tile_map_data") ? 1 : 2));
		CHECK(walls->get_cell_atlas_coords(Vector2i(0, 0)) == WALL);
		const Dictionary exits = own.contains("metadata") ? make_exits(Vector2i(0, 0), 3) : make_exits(Vector2i(1, 0), 11);
		CHECK(Dictionary(walls->get_meta(EXITS_META)) == exits);

		// The other layer still shows the shared cells.
		const TileMapLayer *shadow = get_layer(level, "WallShadow");
		REQUIRE(shadow->get_shared_cells().is_valid());
		check_walls(shadow->get_shared_cells());
		memdelete(level);
	}
}

TEST_CASE("[SceneTree][TileMapCells] REQ-8: own cells of one layer in an inherited scene stay in this layer") {
	const String base_path = TestUtils::get_temp_path("tile_map_cells_unique_base.tscn");
	const String level_path = TestUtils::get_temp_path("tile_map_cells_unique_level.tscn");
	Node2D *base = make_level();
	CHECK_FALSE(save_scene(base, base_path).is_empty());
	memdelete(base);
	const String header = "[gd_scene format=3]\n\n[ext_resource type=\"PackedScene\" path=\"" + base_path + "\" id=\"1\"]\n\n[sub_resource type=\"TileMapCells\" id=\"2\"]\ntile_map_data = PackedByteArray(\"AAAAAAAAAAABAAAAAAA=\")\n\n[node name=\"Level\" instance=ExtResource(\"1\")]\n"; // A wall at (0, 0).
	const String own_walls = "\n[node name=\"Walls\" parent=\".\" index=\"1\"]\nshared_cells = SubResource(\"2\")\n";
	const String own_shadow = "\n[node name=\"WallShadow\" parent=\".\" index=\"0\"]\nshared_cells = SubResource(\"2\")\n";

	for (const bool both : { false, true }) {
		const Ref<FileAccess> file = FileAccess::open(level_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(header + (both ? own_shadow : String()) + own_walls);
		file->close();

		Node *level = load_scene(level_path);
		const Ref<TileMapCells> walls_cells = get_layer(level, "Walls")->get_shared_cells();
		const Ref<TileMapCells> shadow_cells = get_layer(level, "WallShadow")->get_shared_cells();
		REQUIRE(walls_cells.is_valid());
		REQUIRE(shadow_cells.is_valid());
		CHECK(walls_cells->get_used_cells().size() == 1);
		CHECK(get_layer(level, "Walls")->get_cell_atlas_coords(Vector2i(0, 0)) == WALL);
		CHECK((walls_cells == shadow_cells) == both);
		if (!both) {
			check_walls(shadow_cells);
			CHECK(get_layer(level, "WallShadow")->get_cell_atlas_coords(Vector2i(1, 0)) == WALL);
		}
		memdelete(level);
	}
}

TEST_CASE("[SceneTree][TileMapCells] REQ-18: one conversion moves shared cells and exits once") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	const TileMapLayer *shadow = get_layer(level, "WallShadow");
	const Ref<TileMapCells> cells = walls->get_shared_cells();
	const Ref<TileSet> tile_set = make_tile_set();
	for (const String &name : { String("WallShadow"), String("Walls") }) {
		get_layer(level, name)->set_tile_set(tile_set);
	}
	cells->set_cell(Vector2i(2, 5), 3, Vector2i(4, 6), 7);
	Dictionary exits = make_exits(Vector2i(1, 0), 11);
	exits[Vector2i(2, 5)] = 6;
	cells->set_path_graph_neighbors(exits);
	const Vector2 wall_position = tile_set->map_to_local(Vector2i(1, 0));
	const Vector2 other_position = tile_set->map_to_local(Vector2i(2, 5));

	// X and Y change places, then X counts the other way: (x, y) becomes (-y, x).
	tile_set->set_swap_x_and_y_axis(true);
	tile_set->set_flip_x(true);
	walls->convert_cell_coordinates(tile_set->get_tile_layout());

	Dictionary converted_exits = make_exits(Vector2i(0, 1), 11);
	converted_exits[Vector2i(-5, 2)] = 6;
	CHECK(cells->get_path_graph_neighbors() == converted_exits);
	CHECK(walls->get_shared_cells() == cells);
	CHECK(shadow->get_shared_cells() == cells);
	for (const TileMapLayer *layer : { (const TileMapLayer *)walls, shadow }) {
		CHECK(layer->get_used_cells().size() == 3);
		CHECK(layer->get_cell_atlas_coords(Vector2i(0, 0)) == WALL);
		CHECK(layer->get_cell_atlas_coords(Vector2i(0, 1)) == WALL);
		CHECK(layer->get_cell_source_id(Vector2i(-5, 2)) == 3);
		CHECK(layer->get_cell_atlas_coords(Vector2i(-5, 2)) == Vector2i(4, 6));
		CHECK(layer->get_cell_alternative_tile(Vector2i(-5, 2)) == 7);
	}

	// The map keeps its look.
	CHECK(tile_set->map_to_local(Vector2i(0, 1)).is_equal_approx(wall_position));
	CHECK(tile_set->map_to_local(Vector2i(-5, 2)).is_equal_approx(other_position));
	memdelete(level);
}

TEST_CASE("[SceneTree][TileMapCells] REQ-18: a conversion that leaves the range changes nothing") {
	Node2D *level = make_level();
	TileMapLayer *walls = get_layer(level, "Walls");
	const TileMapLayer *shadow = get_layer(level, "WallShadow");
	const Ref<TileMapCells> cells = walls->get_shared_cells();
	const Ref<TileSet> tile_set = make_tile_set();
	walls->set_tile_set(tile_set);
	tile_set->set_flip_x(true); // -32768 would become 32768.
	ErrorDetector errors;

	// A cell.
	cells->set_cell(Vector2i(-32768, 0), 0, WALL);
	const Vector<uint8_t> data = cells->get_tile_map_data_as_array();
	ERR_PRINT_OFF;
	walls->convert_cell_coordinates(tile_set->get_tile_layout());
	ERR_PRINT_ON;
	CHECK(errors.has_error);
	CHECK(cells->get_tile_map_data_as_array() == data);
	CHECK(cells->get_path_graph_neighbors() == make_exits(Vector2i(1, 0), 11));
	CHECK(shadow->get_used_cells().size() == 3);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(1, 0)) == WALL);

	// An exit whose cell was removed.
	cells->erase_cell(Vector2i(-32768, 0));
	Dictionary exits = make_exits(Vector2i(1, 0), 11);
	exits[Vector2i(-32768, 0)] = 3;
	cells->set_path_graph_neighbors(exits);
	errors.clear();
	ERR_PRINT_OFF;
	walls->convert_cell_coordinates(tile_set->get_tile_layout());
	ERR_PRINT_ON;
	CHECK(errors.has_error);
	CHECK(cells->get_tile_map_data_as_array() == make_wall_data());
	CHECK(cells->get_path_graph_neighbors() == exits);

	// Without them the same conversion works.
	cells->set_path_graph_neighbors(make_exits(Vector2i(1, 0), 11));
	errors.clear();
	walls->convert_cell_coordinates(tile_set->get_tile_layout());
	CHECK_FALSE(errors.has_error);
	CHECK(shadow->get_cell_atlas_coords(Vector2i(-1, 0)) == WALL);
	CHECK(shadow->get_cell_source_id(Vector2i(1, 0)) == -1);
	CHECK(cells->get_path_graph_neighbors() == make_exits(Vector2i(-1, 0), 11));
	memdelete(level);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[TileMapCells][Editor] Several selected layers have no Shared Cells field, their other properties stay") {
	Ref<EditorInspectorPluginTileMapCells> plugin;
	plugin.instantiate();
	Ref<MultiNodeEdit> selection;
	selection.instantiate();
	REQUIRE(plugin->can_handle(selection.ptr()));

	// "true" keeps the inspector from asking the next plugin, which would add Godot's own field.
	CHECK(plugin->parse_property(selection.ptr(), Variant::OBJECT, "shared_cells", PROPERTY_HINT_RESOURCE_TYPE, "TileMapCells", PROPERTY_USAGE_DEFAULT));
	CHECK(plugin->added_editors.is_empty());

	CHECK_FALSE(plugin->parse_property(selection.ptr(), Variant::OBJECT, "tile_set", PROPERTY_HINT_RESOURCE_TYPE, "TileSet", PROPERTY_USAGE_DEFAULT));
	CHECK_FALSE(plugin->parse_property(selection.ptr(), Variant::BOOL, "enabled", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT));
	CHECK(plugin->added_editors.is_empty());
}

TEST_CASE("[TileMapCells][Editor] The preview of a pattern whose cells have no tile is skipped") {
	Ref<TileSet> tile_set;
	tile_set.instantiate();
	Ref<TileMapPattern> pattern;
	pattern.instantiate();
	// No tile. Scripts get this alternative tile by default, in C++ the default is 0.
	pattern->set_cell(Vector2i(0, 0), 0, Vector2i(0, 0), TileSetSource::INVALID_TILE_ALTERNATIVE);
	REQUIRE_FALSE(pattern->is_empty());

	// The preview thread crashed here. It gives the pattern back when it is done.
	TilesEditorUtils *utils = memnew(TilesEditorUtils);
	utils->queue_pattern_preview(tile_set, pattern, Callable());
	for (int i = 0; i < 500 && pattern->get_reference_count() > 1; i++) {
		OS::get_singleton()->delay_usec(10000);
		RenderingServer::get_singleton()->sync(); // The thread waits for the main thread when it creates the viewport.
	}
	CHECK(pattern->get_reference_count() == 1);
	memdelete(utils);
	SceneTree::get_singleton()->process(0); // Frees the nodes of the skipped preview.
}
#endif // TOOLS_ENABLED

} // namespace TestTileMapCells
