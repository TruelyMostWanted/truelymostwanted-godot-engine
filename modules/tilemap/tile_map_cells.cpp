/**************************************************************************/
/*  tile_map_cells.cpp                                                    */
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

#include "tile_map_cells.h"

#include "tile_map_layer.h"

#include "core/io/marshalls.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/a_hash_map.h"

// The saved form holds 16 bit numbers.
static bool _is_in_range(int64_t p_value) {
	return p_value >= INT16_MIN && p_value <= INT16_MAX;
}

static bool _is_in_range(const Vector2i &p_value) {
	return _is_in_range(p_value.x) && _is_in_range(p_value.y);
}

// Same rule as TileMapLayer::set_cell(): one invalid identifier makes the cell empty.
static bool _is_empty_cell(const TileMapCell &p_cell) {
	return p_cell.source_id == TileSet::INVALID_SOURCE || p_cell.get_atlas_coords() == TileSetSource::INVALID_ATLAS_COORDS || p_cell.alternative_tile == TileSetSource::INVALID_TILE_ALTERNATIVE;
}

// Returns the slot of the cell, also of an erased one, or the free slot for it. There is always a free one.
uint32_t TileMapCellTable::_find_slot(const Vector2i &p_coords, uint32_t &r_hash_bits) const {
	// The hash as a share of all slots: the whole part is the first slot, the rest tells cells with the same slot apart.
	const uint64_t place = uint64_t(hash_fmix32(uint16_t(p_coords.x) | uint32_t(uint16_t(p_coords.y)) << 16)) * slots.size();
	r_hash_bits = uint32_t(place) & ~row_mask;
	uint32_t slot = place >> 32;
	while (slots[slot] != 0) {
		if ((slots[slot] & ~row_mask) == r_hash_bits) {
			const Row &row = rows[(slots[slot] & row_mask) - 1];
			if (row.x == p_coords.x && row.y == p_coords.y) {
				break;
			}
		}
		slot++;
		if (slot == slots.size()) {
			slot = 0;
		}
	}
	return slot;
}

int64_t TileMapCellTable::_find_row(const Vector2i &p_coords) const {
	if (cell_count == 0 || !_is_in_range(p_coords)) {
		return -1;
	}
	uint32_t hash_bits;
	const uint32_t entry = slots[_find_slot(p_coords, hash_bits)];
	if (entry == 0) {
		return -1;
	}
	const uint32_t row = (entry & row_mask) - 1;
	return rows[row].source_id == TileSet::INVALID_SOURCE ? -1 : int64_t(row);
}

// Drops the erased rows and makes room for this many cells. Every slot list has a quarter of free slots.
void TileMapCellTable::_rebuild(uint32_t p_capacity) {
	slots.reset();
	LocalVector<Row> kept_rows;
	kept_rows.reserve(p_capacity);
	for (const Row &row : rows) {
		if (row.source_id != TileSet::INVALID_SOURCE) {
			kept_rows.push_back(row);
		}
	}
	rows = std::move(kept_rows);

	const uint32_t capacity = rows.get_capacity(); // A LocalVector can take more than it was asked for.
	row_mask = Math::next_power_of_2(capacity + 1u) - 1;
	slots.resize_initialized(capacity + capacity / 3 + 1);
	for (uint32_t i = 0; i < rows.size(); i++) {
		uint32_t hash_bits;
		const uint32_t slot = _find_slot(Vector2i(rows[i].x, rows[i].y), hash_bits);
		slots[slot] = hash_bits | (i + 1);
	}
}

TileMapCellTable::ConstIterator TileMapCellTable::find(const Vector2i &p_coords) const {
	const int64_t row = _find_row(p_coords);
	return row < 0 ? end() : ConstIterator(rows.ptr() + row, rows.ptr() + rows.size());
}

TileMapCell TileMapCellTable::get(const Vector2i &p_coords) const {
	const ConstIterator E = find(p_coords);
	return E ? (*E).value : TileMapCell();
}

bool TileMapCellTable::set(const Vector2i &p_coords, const TileMapCell &p_cell) {
	const Row new_row = { int16_t(p_coords.x), int16_t(p_coords.y), p_cell.source_id, p_cell.coord_x, p_cell.coord_y, p_cell.alternative_tile };
	uint32_t slot = 0;
	uint32_t hash_bits = 0;
	if (!slots.is_empty()) {
		slot = _find_slot(p_coords, hash_bits);
		if (slots[slot] != 0) {
			Row &row = rows[(slots[slot] & row_mask) - 1];
			if (row.source_id != TileSet::INVALID_SOURCE) {
				if (TileMapCell(row.source_id, Vector2i(row.atlas_x, row.atlas_y), row.alternative_tile) == p_cell) {
					return false;
				}
				row = new_row;
				return true;
			}
		}
	}

	if (rows.size() == rows.get_capacity()) {
		_rebuild(cell_count + MAX(cell_count / 2, 4u));
		slot = _find_slot(p_coords, hash_bits);
	}
	rows.push_back(new_row); // At the end, also when the cell was erased before.
	slots[slot] = hash_bits | rows.size();
	cell_count++;
	return true;
}

bool TileMapCellTable::erase(const Vector2i &p_coords) {
	const int64_t row = _find_row(p_coords);
	if (row < 0) {
		return false;
	}
	rows[row].source_id = TileSet::INVALID_SOURCE;
	cell_count--;
	if (cell_count == 0) {
		clear();
	} else if (rows.size() > cell_count * 2 + 16) {
		_rebuild(cell_count + MAX(cell_count / 2, 4u));
	}
	return true;
}

void TileMapCellTable::clear() {
	rows.reset();
	slots.reset();
	cell_count = 0;
}

void TileMapCellTable::reserve(uint32_t p_capacity) {
	if (p_capacity > rows.get_capacity()) {
		_rebuild(p_capacity);
	}
}

void TileMapCells::_cell_changed(const Vector2i &p_coords, const TileMapCell &p_cell) {
	for (const ObjectID &layer_id : layers) {
		TileMapLayer *layer = ObjectDB::get_instance<TileMapLayer>(layer_id);
		if (layer) {
			layer->notify_shared_cell_changed(p_coords, p_cell);
		}
	}
	_queue_changed();
}

void TileMapCells::_all_cells_changed() {
	for (const ObjectID &layer_id : layers) {
		TileMapLayer *layer = ObjectDB::get_instance<TileMapLayer>(layer_id);
		if (layer) {
			layer->notify_shared_cells_changed();
		}
	}
	_queue_changed();
}

void TileMapCells::_queue_changed() {
	if (change_queued.set_if_clear()) {
		callable_mp(this, &TileMapCells::_emit_queued_changed).call_deferred();
	}
}

void TileMapCells::_emit_queued_changed() {
	change_queued.clear();
	emit_changed();
}

void TileMapCells::set_cell(const Vector2i &p_coords, int p_source_id, const Vector2i &p_atlas_coords, int p_alternative_tile) {
	ERR_FAIL_COND_MSG(!_is_in_range(p_coords), vformat("Cannot set the cell at %s: the coordinates must be between %d and %d.", p_coords, INT16_MIN, INT16_MAX));
	ERR_FAIL_COND_MSG(!_is_in_range(p_source_id) || !_is_in_range(p_atlas_coords) || !_is_in_range(p_alternative_tile), vformat("Cannot set the cell at %s: source %d, atlas coordinates %s and alternative tile %d must be between %d and %d.", p_coords, p_source_id, p_atlas_coords, p_alternative_tile, INT16_MIN, INT16_MAX));

	const TileMapCell cell(p_source_id, p_atlas_coords, p_alternative_tile);
	if (_is_empty_cell(cell)) {
		erase_cell(p_coords);
		return;
	}

	if (cells.set(p_coords, cell)) {
		_cell_changed(p_coords, cell);
	}
}

void TileMapCells::erase_cell(const Vector2i &p_coords) {
	if (cells.erase(p_coords)) {
		_cell_changed(p_coords, TileMapCell());
	}
}

void TileMapCells::clear() {
	if (cells.is_empty()) {
		return;
	}
	cells.clear();
	_all_cells_changed();
}

int TileMapCells::get_cell_source_id(const Vector2i &p_coords) const {
	return cells.get(p_coords).source_id;
}

Vector2i TileMapCells::get_cell_atlas_coords(const Vector2i &p_coords) const {
	return cells.get(p_coords).get_atlas_coords();
}

int TileMapCells::get_cell_alternative_tile(const Vector2i &p_coords) const {
	return cells.get(p_coords).alternative_tile;
}

TypedArray<Vector2i> TileMapCells::get_used_cells() const {
	TypedArray<Vector2i> used_cells;
	used_cells.resize(cells.size());
	int i = 0;
	for (const KeyValue<Vector2i, TileMapCell> &E : cells) {
		used_cells[i++] = E.key;
	}
	return used_cells;
}

Rect2i TileMapCells::get_used_rect() const {
	if (cells.is_empty()) {
		return Rect2i();
	}
	Rect2i used_rect((*cells.begin()).key, Size2i());
	for (const KeyValue<Vector2i, TileMapCell> &E : cells) {
		used_rect.expand_to(E.key);
	}
	used_rect.size += Size2i(1, 1); // The last cell counts too.
	return used_rect;
}

bool TileMapCells::is_tile_map_data_valid(const Vector<uint8_t> &p_data) {
	if (p_data.is_empty()) {
		return true; // No cells.
	}
	const int header_size = 2;
	const int cell_size = 12;
	ERR_FAIL_COND_V_MSG(p_data.size() < header_size, false, "Corrupted tile map data: not enough bytes.");
	const uint16_t format = decode_uint16(p_data.ptr());
	ERR_FAIL_COND_V_MSG(format >= TileMapLayerDataFormat::TILE_MAP_LAYER_DATA_FORMAT_MAX, false, vformat("Unsupported tile map data format: %d. Expected format ID lower or equal to: %d.", format, TileMapLayerDataFormat::TILE_MAP_LAYER_DATA_FORMAT_MAX - 1));
	ERR_FAIL_COND_V_MSG((p_data.size() - header_size) % cell_size != 0, false, "Corrupted tile map data: tiles might be missing.");
	return true;
}

void TileMapCells::set_tile_map_data_from_array(const Vector<uint8_t> &p_data) {
	if (p_data.is_empty()) {
		clear();
		return;
	}

	const int header_size = 2;
	const int cell_size = 12;
	const int size = p_data.size();
	const uint8_t *ptr = p_data.ptr();

	// Check everything first, so that broken data changes nothing.
	if (!is_tile_map_data_valid(p_data)) {
		return;
	}
	if (p_data == get_tile_map_data_as_array()) {
		return; // Nothing changed.
	}

	cells.clear();
	cells.reserve((size - header_size) / cell_size);
	for (int index = header_size; index < size; index += cell_size) {
		const uint8_t *cell_ptr = &ptr[index];
		const Vector2i coords(int16_t(decode_uint16(&cell_ptr[0])), int16_t(decode_uint16(&cell_ptr[2])));
		const Vector2i atlas_coords(int16_t(decode_uint16(&cell_ptr[6])), int16_t(decode_uint16(&cell_ptr[8])));
		const TileMapCell cell(int16_t(decode_uint16(&cell_ptr[4])), atlas_coords, int16_t(decode_uint16(&cell_ptr[10])));
		if (_is_empty_cell(cell)) {
			cells.erase(coords);
		} else {
			cells.set(coords, cell);
		}
	}
	_all_cells_changed();
}

Vector<uint8_t> TileMapCells::get_tile_map_data_as_array() const {
	Vector<uint8_t> data;
	if (cells.is_empty()) {
		return data;
	}

	const int header_size = 2;
	const int cell_size = 12;
	data.resize(header_size + cells.size() * cell_size);
	uint8_t *ptr = data.ptrw();

	encode_uint16(TileMapLayerDataFormat::TILE_MAP_LAYER_DATA_FORMAT_MAX - 1, ptr);
	ptr += header_size;

	for (const KeyValue<Vector2i, TileMapCell> &E : cells) {
		encode_uint16(E.key.x, &ptr[0]);
		encode_uint16(E.key.y, &ptr[2]);
		encode_uint16(E.value.source_id, &ptr[4]);
		encode_uint16(E.value.coord_x, &ptr[6]);
		encode_uint16(E.value.coord_y, &ptr[8]);
		encode_uint16(E.value.alternative_tile, &ptr[10]);
		ptr += cell_size;
	}
	return data;
}

void TileMapCells::set_path_graph_neighbors(const Dictionary &p_value) {
	// Check everything first, so that a broken dictionary changes nothing.
	LocalVector<PathGraphNeighbors> neighbors;
	neighbors.reserve(p_value.size());
	for (const KeyValue<Variant, Variant> &E : p_value) {
		ERR_FAIL_COND_MSG(E.key.get_type() != Variant::VECTOR2I, vformat("Cannot set the exits of the cells: the key %s must be a Vector2i, not %s.", E.key, Variant::get_type_name(E.key.get_type())));
		ERR_FAIL_COND_MSG(E.value.get_type() != Variant::INT, vformat("Cannot set the exits of the cell at %s: the mask must be an int, not %s.", E.key, Variant::get_type_name(E.value.get_type())));
		const Vector2i coords = E.key;
		const int64_t mask = E.value;
		ERR_FAIL_COND_MSG(!_is_in_range(coords), vformat("Cannot set the exits of the cell at %s: the coordinates must be between %d and %d.", coords, INT16_MIN, INT16_MAX));
		ERR_FAIL_COND_MSG(mask < 0 || mask > UINT8_MAX, vformat("Cannot set the exits of the cell at %s: the mask %d must be between 0 and %d.", coords, mask, UINT8_MAX));
		neighbors.push_back({ int16_t(coords.x), int16_t(coords.y), uint8_t(mask) });
	}

	// The cells whose exits are new, different or gone, for the path graphs of the layers.
	AHashMap<Vector2i, uint8_t> old_masks;
	old_masks.reserve(path_graph_neighbors.size());
	for (const PathGraphNeighbors &E : path_graph_neighbors) {
		old_masks.insert(Vector2i(E.x, E.y), E.mask);
	}
	TypedArray<Vector2i> changed_cells;
	for (const PathGraphNeighbors &E : neighbors) {
		const Vector2i coords(E.x, E.y);
		const uint8_t *mask = old_masks.getptr(coords);
		if (!mask || *mask != E.mask) {
			changed_cells.push_back(coords);
		}
		old_masks.erase(coords); // What is left at the end is gone.
	}
	for (const PathGraphNeighbors &E : path_graph_neighbors) {
		const Vector2i coords(E.x, E.y);
		if (old_masks.has(coords)) {
			changed_cells.push_back(coords);
		}
	}
	if (changed_cells.is_empty()) {
		return; // Nothing changed.
	}

	path_graph_neighbors = std::move(neighbors);
	for (const ObjectID &layer_id : layers) {
		TileMapLayer *layer = ObjectDB::get_instance<TileMapLayer>(layer_id);
		if (layer) {
			layer->notify_shared_exits_changed(changed_cells);
		}
	}
	_queue_changed();
}

Dictionary TileMapCells::get_path_graph_neighbors() const {
	Dictionary value;
	for (const PathGraphNeighbors &E : path_graph_neighbors) {
		value[Vector2i(E.x, E.y)] = E.mask;
	}
	return value;
}

void TileMapCells::add_layer(ObjectID p_layer_id) {
	if (!layers.has(p_layer_id)) {
		layers.push_back(p_layer_id);
	}
}

void TileMapCells::remove_layer(ObjectID p_layer_id) {
	layers.erase(p_layer_id);
}

void TileMapCells::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cell", "coords", "source_id", "atlas_coords", "alternative_tile"), &TileMapCells::set_cell, DEFVAL(TileSet::INVALID_SOURCE), DEFVAL(TileSetSource::INVALID_ATLAS_COORDS), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("erase_cell", "coords"), &TileMapCells::erase_cell);
	ClassDB::bind_method(D_METHOD("clear"), &TileMapCells::clear);

	ClassDB::bind_method(D_METHOD("get_cell_source_id", "coords"), &TileMapCells::get_cell_source_id);
	ClassDB::bind_method(D_METHOD("get_cell_atlas_coords", "coords"), &TileMapCells::get_cell_atlas_coords);
	ClassDB::bind_method(D_METHOD("get_cell_alternative_tile", "coords"), &TileMapCells::get_cell_alternative_tile);
	ClassDB::bind_method(D_METHOD("get_used_cells"), &TileMapCells::get_used_cells);
	ClassDB::bind_method(D_METHOD("get_used_rect"), &TileMapCells::get_used_rect);

	ClassDB::bind_method(D_METHOD("set_tile_map_data_from_array", "tile_map_layer_data"), &TileMapCells::set_tile_map_data_from_array);
	ClassDB::bind_method(D_METHOD("get_tile_map_data_as_array"), &TileMapCells::get_tile_map_data_as_array);
	ClassDB::bind_method(D_METHOD("set_path_graph_neighbors", "value"), &TileMapCells::set_path_graph_neighbors);
	ClassDB::bind_method(D_METHOD("get_path_graph_neighbors"), &TileMapCells::get_path_graph_neighbors);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "tile_map_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_tile_map_data_from_array", "get_tile_map_data_as_array");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "path_graph_neighbors", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_path_graph_neighbors", "get_path_graph_neighbors");
}

TileMapCells::TileMapCells() {
	set_local_to_scene(true);
}
