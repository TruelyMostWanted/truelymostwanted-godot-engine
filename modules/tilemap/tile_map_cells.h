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

#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"

// Coordinates and tiles of 16 bits, in the order of adding like a HashMap, but with about 17 instead of 50 to 61 bytes per cell.
// A cell is only returned by value, so nothing outside points into the table.
class TileMapCellTable {
	struct Row {
		int16_t x;
		int16_t y;
		int16_t source_id; // Invalid: erased, the row goes with the next _rebuild().
		int16_t atlas_x;
		int16_t atlas_y;
		int16_t alternative_tile;
	};
	static_assert(sizeof(Row) == 12);

	LocalVector<Row> rows;
	LocalVector<uint32_t> slots; // Hash table: the number of the row + 1 in the low bits, bits of the hash above them. 0 is free.
	uint32_t row_mask = 0; // The low bits.
	uint32_t cell_count = 0; // Without the erased ones.

	uint32_t _find_slot(const Vector2i &p_coords, uint32_t &r_hash_bits) const;
	int64_t _find_row(const Vector2i &p_coords) const;
	void _rebuild(uint32_t p_capacity);

public:
	struct ConstIterator {
		KeyValue<Vector2i, TileMapCell> operator*() const {
			return KeyValue<Vector2i, TileMapCell>(Vector2i(row->x, row->y), TileMapCell(row->source_id, Vector2i(row->atlas_x, row->atlas_y), row->alternative_tile));
		}
		ConstIterator &operator++() {
			row++;
			_skip_erased();
			return *this;
		}
		bool operator!=(const ConstIterator &p_other) const { return row != p_other.row; }
		explicit operator bool() const { return row != end; }

		ConstIterator(const Row *p_row, const Row *p_end) :
				row(p_row), end(p_end) {
			_skip_erased();
		}

	private:
		const Row *row = nullptr;
		const Row *end = nullptr;

		void _skip_erased() {
			while (row != end && row->source_id == TileSet::INVALID_SOURCE) {
				row++;
			}
		}
	};

	ConstIterator begin() const { return ConstIterator(rows.ptr(), rows.ptr() + rows.size()); }
	ConstIterator end() const { return ConstIterator(rows.ptr() + rows.size(), rows.ptr() + rows.size()); }
	ConstIterator find(const Vector2i &p_coords) const;

	uint32_t size() const { return cell_count; }
	bool is_empty() const { return cell_count == 0; }
	bool has(const Vector2i &p_coords) const { return _find_row(p_coords) >= 0; }
	TileMapCell get(const Vector2i &p_coords) const; // An empty cell if there is none.

	// The coordinates must fit 16 bits and the cell must have a source. Returns false if nothing changed.
	bool set(const Vector2i &p_coords, const TileMapCell &p_cell);
	bool erase(const Vector2i &p_coords);
	void clear(); // Frees the memory too.
	void reserve(uint32_t p_capacity);
};

class TileMapCells : public Resource {
	GDCLASS(TileMapCells, Resource);

	// The exits of one cell.
	struct PathGraphNeighbors {
		int16_t x;
		int16_t y;
		uint8_t mask;
	};

	TileMapCellTable cells;
	LocalVector<PathGraphNeighbors> path_graph_neighbors; // Only replaced as a whole, so a list is enough.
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
	const TileMapCellTable &get_cells() const { return cells; }
	const LocalVector<ObjectID> &get_layers() const { return layers; }
	void add_layer(ObjectID p_layer_id);
	void remove_layer(ObjectID p_layer_id);

	TileMapCells();
};
