/**************************************************************************/
/*  tile_map_cell_statistics.cpp                                          */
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

#include "tile_map_cell_statistics.h"

#include "../tile_map_cells.h"
#include "../tile_map_path_graph.h"

#include "core/templates/a_hash_map.h"

static const TileMapCell &_get_tile_cell(const TileMapCell &p_cell) {
	return p_cell;
}

static const TileMapCell &_get_tile_cell(const CellData &p_data) {
	return p_data.cell;
}

struct RecentTile {
	uint64_t key = 0;
	uint32_t index = UINT32_MAX; // In the list of tiles. The maximum: the slot is empty.
};

// T: what the map TCells holds for a cell. Shared cells and the cells of a layer have different maps.
template <typename T, typename TCells>
static TileMapCellStatistics _count_tile_cells(const TCells &p_cells, const Dictionary &p_exits, const Ref<TileSet> &p_tile_set, bool p_keep_coords) {
	TileMapCellStatistics statistics;
	LocalVector<TileMapCellStatistics::Tile> tiles;
	AHashMap<uint64_t, uint32_t> tile_indices;
	Vector2i smallest(INT32_MAX, INT32_MAX);
	Vector2i largest(INT32_MIN, INT32_MIN);
	int cell_count = 0;

	// The tiles seen last, one per slot: a map has far more cells than different tiles, so nearly every cell finds its tile here
	// and saves the slower lookup in the map above. Two tiles with the same slot only take turns in it.
	constexpr int RECENT_BITS = 10;
	RecentTile recent_tiles[1 << RECENT_BITS];
	// Clears the flip and rotation bits in the whole cell at once: to write only the 16 bits of the alternative and then read
	// all 64 bits as the key makes the CPU wait in every cell.
	const TileMapCell untransform_mask(-1, Vector2i(-1, -1), TileSetAtlasSource::UNTRANSFORM_MASK);
	for (const KeyValue<Vector2i, T> &E : p_cells) {
		TileMapCell cell = _get_tile_cell(E.value);
		if (cell.source_id == TileSet::INVALID_SOURCE) {
			continue; // Erased, but not yet cleaned up by the layer.
		}
		cell._u64t &= untransform_mask._u64t;

		RecentTile &recent = recent_tiles[(cell._u64t * 0x9E3779B97F4A7C15) >> (64 - RECENT_BITS)]; // Fibonacci hashing.
		if (recent.index == UINT32_MAX || recent.key != cell._u64t) {
			recent.key = cell._u64t;
			const uint32_t *index = tile_indices.getptr(recent.key);
			if (index) {
				recent.index = *index;
			} else {
				recent.index = tiles.size();
				tile_indices.insert(recent.key, recent.index);
				TileMapCellStatistics::Tile tile;
				tile.cell = cell;
				tiles.push_back(tile);
			}
		}

		TileMapCellStatistics::Tile &tile = tiles[recent.index];
		tile.cell_count++;
		if (p_keep_coords) {
			tile.coords.push_back(E.key);
		}
		cell_count++;
		smallest = smallest.min(E.key);
		largest = largest.max(E.key);
	}
	if (cell_count == 0) {
		return statistics;
	}
	statistics.cell_count = cell_count;
	statistics.used_rect = Rect2i(smallest, largest - smallest + Vector2i(1, 1));

	// Exits stay when their cell is erased, so only those of painted cells count.
	for (const KeyValue<Variant, Variant> &E : p_exits) {
		if (E.key.get_type() != Variant::VECTOR2I) {
			continue; // The metadata of a layer can hold anything.
		}
		const typename TCells::ConstIterator F = p_cells.find(E.key);
		if (F && _get_tile_cell((*F).value).source_id != TileSet::INVALID_SOURCE) {
			statistics.path_exit_count++;
		}
	}

	HashMap<int, uint32_t> source_indices;
	for (TileMapCellStatistics::Tile &tile : tiles) {
		if (p_tile_set.is_valid() && !TileMapCellStatistics::has_tile(p_tile_set, tile.cell)) {
			statistics.missing_cell_count += tile.cell_count;
			statistics.missing.push_back(std::move(tile));
			continue;
		}
		const int source_id = tile.cell.source_id;
		if (!source_indices.has(source_id)) {
			source_indices[source_id] = statistics.sources.size();
			TileMapCellStatistics::Source source;
			source.source_id = source_id;
			statistics.sources.push_back(source);
		}
		TileMapCellStatistics::Source &source = statistics.sources[source_indices[source_id]];
		source.cell_count += tile.cell_count;
		source.tiles.push_back(std::move(tile));
	}

	statistics.missing.sort();
	statistics.sources.sort();
	for (TileMapCellStatistics::Source &source : statistics.sources) {
		source.tiles.sort();
	}
	return statistics;
}

bool TileMapCellStatistics::Tile::operator<(const Tile &p_other) const {
	return cell_count == p_other.cell_count ? cell < p_other.cell : cell_count > p_other.cell_count;
}

bool TileMapCellStatistics::Source::operator<(const Source &p_other) const {
	return cell_count == p_other.cell_count ? source_id < p_other.source_id : cell_count > p_other.cell_count;
}

double TileMapCellStatistics::get_share(int p_cell_count) const {
	return cell_count == 0 ? 0.0 : double(p_cell_count) / cell_count;
}

double TileMapCellStatistics::get_filled_share() const {
	// As double: the rectangle of two far cells has more cells than an int can hold.
	return cell_count == 0 ? 0.0 : cell_count / (double(used_rect.size.x) * used_rect.size.y);
}

bool TileMapCellStatistics::has_tile(const Ref<TileSet> &p_tile_set, const TileMapCell &p_cell) {
	if (p_tile_set.is_null() || !p_tile_set->has_source(p_cell.source_id)) {
		return false;
	}
	const Ref<TileSetSource> source = p_tile_set->get_source(p_cell.source_id);
	return source->has_tile(p_cell.get_atlas_coords()) && source->has_alternative_tile(p_cell.get_atlas_coords(), p_cell.alternative_tile);
}

TileMapCellStatistics TileMapCellStatistics::count_cells(const Ref<TileMapCells> &p_cells, const Ref<TileSet> &p_tile_set, bool p_keep_coords) {
	ERR_FAIL_COND_V(p_cells.is_null(), TileMapCellStatistics());
	return _count_tile_cells<TileMapCell>(p_cells->get_cells(), p_cells->get_path_graph_neighbors(), p_tile_set, p_keep_coords);
}

TileMapCellStatistics TileMapCellStatistics::count_layer(const TileMapLayer *p_layer, bool p_keep_coords) {
	ERR_FAIL_NULL_V(p_layer, TileMapCellStatistics());
	const Ref<TileMapCells> shared_cells = p_layer->get_shared_cells();
	if (shared_cells.is_valid()) {
		return count_cells(shared_cells, p_layer->get_tile_set(), p_keep_coords);
	}
	return _count_tile_cells<CellData>(p_layer->get_tile_map_layer_data(), TileMapPathGraph::get_painted_neighbors(p_layer), p_layer->get_tile_set(), p_keep_coords);
}
