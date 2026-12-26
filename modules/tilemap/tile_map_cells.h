/**************************************************************************/
/*  tile_map_cells.h                                                      */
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

#include "tile_set.h"

#include "core/templates/safe_refcount.h"

class TileMapCells : public Resource {
	GDCLASS(TileMapCells, Resource);

	HashMap<Vector2i, TileMapCell> cells;
	HashMap<Vector2i, uint8_t> path_graph_neighbors;
	LocalVector<ObjectID> layers; // Layers that show these cells. IDs, so that the cells keep none alive.
	SafeFlag change_queued; // Atomic: cells can be filled in a thread while the main thread emits.

	void _cell_changed(const Vector2i &p_coords, const TileMapCell &p_cell);
	void _all_cells_changed();
	void _queue_changed();
	void _emit_queued_changed();

protected:
	static void _bind_methods();

public:
	void set_cell(const Vector2i &p_coords, int p_source_id = TileSet::INVALID_SOURCE, const Vector2i &p_atlas_coords = TileSetSource::INVALID_ATLAS_COORDS, int p_alternative_tile = 0);
	void erase_cell(const Vector2i &p_coords);
	void clear();

	int get_cell_source_id(const Vector2i &p_coords) const;
	Vector2i get_cell_atlas_coords(const Vector2i &p_coords) const;
	int get_cell_alternative_tile(const Vector2i &p_coords) const;
	TypedArray<Vector2i> get_used_cells() const;
	Rect2i get_used_rect() const;

	void set_tile_map_data_from_array(const Vector<uint8_t> &p_data);
	Vector<uint8_t> get_tile_map_data_as_array() const;

	void set_path_graph_neighbors(const Dictionary &p_value);
	Dictionary get_path_graph_neighbors() const;

	virtual bool can_reuse_for_local_scene() const override { return layers.size() <= 1; } // Other layers keep the cells of the base scene.

	// Not exposed to users.
	static bool is_tile_map_data_valid(const Vector<uint8_t> &p_data); // Prints an error if not.
	const HashMap<Vector2i, TileMapCell> &get_cells() const { return cells; }
	const LocalVector<ObjectID> &get_layers() const { return layers; }
	void add_layer(ObjectID p_layer_id);
	void remove_layer(ObjectID p_layer_id);

	TileMapCells();
};
