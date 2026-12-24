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

template <typename T>
static TileMapCellStatistics _count_tile_cells(const HashMap<Vector2i, T> &p_cells, const Dictionary &p_exits, const Ref<TileSet> &p_tile_set, bool p_keep_coords) {
	TileMapCellStatistics statistics;
	LocalVector<TileMapCellStatistics::Tile> tiles;
	AHashMap<uint64_t, uint32_t> tile_indices;
	Vector2i smallest(INT32_MAX, INT32_MAX);
	Vector2i largest(INT32_MIN, INT32_MIN);

	// Neighbors in the map are often the same tile: only look it up when it changes.
	uint64_t last_key = 0;
	uint32_t last_index = UINT32_MAX;
	for (const KeyValue<Vector2i, T> &E : p_cells) {
		TileMapCell cell = _get_tile_cell(E.value);
		if (cell.source_id == TileSet::INVALID_SOURCE) {
			continue; // Erased, but not yet cleaned up by the layer.
		}
		cell.alternative_tile = TileSetAtlasSource::alternative_no_transform(cell.alternative_tile);

		if (last_index == UINT32_MAX || cell._u64t != last_key) {
			last_key = cell._u64t;
			const uint32_t *index = tile_indices.getptr(last_key);
			if (index) {
				last_index = *index;
			} else {
				last_index = tiles.size();
				tile_indices.insert(last_key, last_index);
				TileMapCellStatistics::Tile tile;
				tile.cell = cell;
				tiles.push_back(tile);
			}
		}

		TileMapCellStatistics::Tile &tile = tiles[last_index];
		tile.cell_count++;
		if (p_keep_coords) {
			tile.coords.push_back(E.key);
		}
		statistics.cell_count++;
		smallest = smallest.min(E.key);
		largest = largest.max(E.key);
	}
	if (statistics.cell_count == 0) {
		return statistics;
	}
	statistics.used_rect = Rect2i(smallest, largest - smallest + Vector2i(1, 1));

	// Exits stay when their cell is erased, so only those of painted cells count.
	for (const KeyValue<Variant, Variant> &E : p_exits) {
		if (E.key.get_type() != Variant::VECTOR2I) {
			continue; // The metadata of a layer can hold anything.
		}
		const typename HashMap<Vector2i, T>::ConstIterator F = p_cells.find(E.key);
		if (F && _get_tile_cell(F->value).source_id != TileSet::INVALID_SOURCE) {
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
	return _count_tile_cells(p_cells->get_cells(), p_cells->get_path_graph_neighbors(), p_tile_set, p_keep_coords);
}

TileMapCellStatistics TileMapCellStatistics::count_layer(const TileMapLayer *p_layer, bool p_keep_coords) {
	ERR_FAIL_NULL_V(p_layer, TileMapCellStatistics());
	const Ref<TileMapCells> shared_cells = p_layer->get_shared_cells();
	if (shared_cells.is_valid()) {
		return count_cells(shared_cells, p_layer->get_tile_set(), p_keep_coords);
	}
	return _count_tile_cells(p_layer->get_tile_map_layer_data(), TileMapPathGraph::get_painted_neighbors(p_layer), p_layer->get_tile_set(), p_keep_coords);
}
