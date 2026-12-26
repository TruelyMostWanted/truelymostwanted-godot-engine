/**************************************************************************/
/*  tile_map_cell_statistics.h                                            */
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

class TileMapCells;

// Counts painted tile cells per source and per tile (#2729). Lives in memory only, nothing of it is saved.
class TileMapCellStatistics {
public:
	struct Tile {
		TileMapCell cell; // Without the flip and rotation bits: a turned tile is the same tile.
		int cell_count = 0;
		LocalVector<Vector2i> coords; // Only filled when asked for.

		bool operator<(const Tile &p_other) const;
	};

	struct Source {
		int source_id = TileSet::INVALID_SOURCE;
		int cell_count = 0;
		LocalVector<Tile> tiles;

		bool operator<(const Source &p_other) const;
	};

	int cell_count = 0;
	Rect2i used_rect;
	int path_exit_count = 0; // Painted cells that have painted path exits.
	// Most cells first. Equal counts: by source ID, atlas position and alternative.
	LocalVector<Source> sources;
	LocalVector<Tile> missing; // Tiles that the TileSet does not have. They are in no source.
	int missing_cell_count = 0;

	double get_share(int p_cell_count) const; // Of all painted cells, from 0.0 to 1.0.
	double get_filled_share() const; // Painted cells against all cells of the used rectangle.

	static bool has_tile(const Ref<TileSet> &p_tile_set, const TileMapCell &p_cell);

	// Without a TileSet no tile counts as missing. `p_keep_coords` also collects the coordinates of each tile.
	static TileMapCellStatistics count_cells(const Ref<TileMapCells> &p_cells, const Ref<TileSet> &p_tile_set, bool p_keep_coords = false);
	static TileMapCellStatistics count_layer(const TileMapLayer *p_layer, bool p_keep_coords = false);
};
